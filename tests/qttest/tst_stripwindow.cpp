/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech.  If not, see <http://www.gnu.org/licenses/>.
*/
#include "qetapptest.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "TerminalStrip/UndoCommand/addterminaltostripcommand.h"
#include "TerminalStrip/UndoCommand/groupterminalscommand.h"
#include "TerminalStrip/physicalterminal.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/ui/terminalstripeditor.h"
#include "TerminalStrip/ui/terminalstripmodel.h"
#include "TerminalStrip/ui/terminalstriptreedockwidget.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "materiallist/findpartdialog.h"
#include "materiallist/materiallist.h"
#include "qetinformation.h"
#include "qetgraphicsitem/terminalelement.h"
#include "qetproject.h"
#include "qetresult.h"
#include "utils/qetsettings.h"

#include <QComboBox>
#include <QDialog>
#include <QDomDocument>
#include <QLineEdit>
#include <QPushButton>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidgetItemIterator>
#include <QUndoStack>
#include <QUuid>

/**
	What the terminal block manager offers with its own settings: the
	terminals of a strip moved by hand, and given a part number; the list
	of the strips narrowed.
*/
class tst_stripwindow : public QObject
{
	Q_OBJECT

	static TerminalElement *terminal(Diagram *diagram, const QString &label, qreal x)
	{
		auto *collection = diagram->project()->embeddedElementCollection();
		if (!collection->exist(QStringLiteral("import/terminal.elmt")))
		{
			QDomDocument definition;
			definition.setContent(
				QString(R"(<definition type="element" link_type="terminal" uuid="%1" width="20" height="20" hotspot_x="10" hotspot_y="10">
<names><name lang="en">Terminal</name></names>
<description><ellipse x="-2.5" y="-2.5" width="5" height="5"/>
<terminal x="0" y="-10" orientation="n" uuid="%2"/><terminal x="0" y="10" orientation="s" uuid="%3"/>
</description></definition>)")
					.arg(QUuid::createUuid().toString(),
						 QUuid::createUuid().toString(),
						 QUuid::createUuid().toString()));
			if (!collection->addElementDefinition(
					QStringLiteral("import"), QStringLiteral("terminal"),
					definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/terminal.elmt"),
							 diagram->project()),
			nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(x, 200);
		DiagramContext info = element->elementInformations();
		info.addValue(QStringLiteral("label"), label);
		element->setElementInformations(info);
		return qobject_cast<TerminalElement *>(element);
	}

		/// A project with the strip X1, 1 to 5, and its window
	struct Strip
	{
		QETProject project;
		TerminalStrip *strip = nullptr;
		QList<TerminalElement *> terminals;
		QScopedPointer<TerminalStripEditor> window;

		Strip()
		{
			Diagram *folio = project.addNewDiagram();
			strip = project.newTerminalStrip(QString(), QString(),
											 QStringLiteral("X1"));
			for (int i = 1 ; i <= 5 ; ++i) {
				terminals << terminal(folio, QStringLiteral("X1:%1").arg(i),
									  100 + 40 * i);
				strip->addTerminal(terminals.last()->realTerminal());
			}
			window.reset(new TerminalStripEditor(&project));
			window->setCurrentStrip(strip);
		}

		QTableView *table() const
		{return window->findChild<QTableView *>(QStringLiteral("m_table_widget"));}
		QPushButton *button(const char *name) const
		{return window->findChild<QPushButton *>(QLatin1String(name));}

			/// "12345", the numbers of the terminals in their order
		QString order() const
		{
			QString result;
			for (const auto &phy : strip->physicalTerminal())
				for (const auto &real : phy->realTerminals())
					result += real->label().section(QLatin1Char(':'), 1);
			return result;
		}

			/// The labels selected in the table, "24"
		QString selected() const
		{
			QMap<int, QString> rows;
			for (const auto &index : table()->selectionModel()->selectedIndexes())
				rows.insert(index.row(), index.siblingAtColumn(
								TerminalStripModel::Label).data().toString()
							.section(QLatin1Char(':'), 1));
			return QStringList(rows.values()).join(QString());
		}

		void select(const QString &numbers)
		{
			auto *model = table()->model();
			table()->clearSelection();
			for (int row = 0 ; row < model->rowCount() ; ++row)
				if (numbers.contains(model->index(row, TerminalStripModel::Label)
						.data().toString().section(QLatin1Char(':'), 1)))
					table()->selectionModel()->select(
						model->index(row, TerminalStripModel::Label),
						QItemSelectionModel::Select);
		}
	};

		/// The part number of terminal @p real
	static QString partOf(const QSharedPointer<RealTerminal> &real)
	{
		return real->terminalData().m_informations
				.value(QETInformation::ELMT_MANUFACTURER_REF).toString();
	}

		/// Click "Part number..." and take the part @p number
	static void givePart(Strip &s, const QString &number)
	{
		QTimer::singleShot(0, &s.project, [number]() {
			auto *dialog = qobject_cast<FindPartDialog *>(
						QApplication::activeModalWidget());
			if (!dialog) return;
			dialog->setSuits(false);
			dialog->setSearchText(number);
			dialog->partNumber() == number ? dialog->accept()
										   : dialog->reject();
		});
		s.button("stripPart")->click();
	}

		/// The names of the items listed in @p dock, without the project
		/// and the independent terminals
	static QString listed(TerminalStripTreeDockWidget &dock)
	{
		QStringList names;
		auto *tree = dock.findChild<QTreeWidget *>(QStringLiteral("m_tree_view"));
		for (QTreeWidgetItemIterator it(tree, QTreeWidgetItemIterator::NotHidden) ;
			 *it ; ++it)
			if ((*it)->parent()) names << (*it)->text(0);
		return names.join(QLatin1Char(' '));
	}

	QTemporaryDir m_dir;

private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
		QFile file(m_dir.filePath(QStringLiteral("parts.csv")));
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write("manufacturer;manufacturer_reference;description\n"
				   "Acme;T-25;Terminal 2.5 mm2\n"
				   "Acme;T-40;Terminal 4 mm2\n");
		file.close();
		MaterialList::setConfiguredPath(file.fileName());
	}

	void init()
	{
		QetSettings::setStripTerminalsMovedByHand(true);
		QetSettings::setStripTerminalsGivenPart(true);
		QetSettings::setStripListFiltered(true);
	}

	void cleanup()
	{
		QetSettings::setStripListFiltered(false);
		QetSettings::setStripTerminalsMovedByHand(false);
		QetSettings::setStripTerminalsGivenPart(false);
	}

	void offThereAreNoMoveButtons()
	{
		QetSettings::setStripTerminalsMovedByHand(false);
		Strip s;
		for (const char *name : {"stripMoveUp", "stripMoveDown", "stripMoveAfter"})
			QVERIFY(s.button(name)->isHidden());
		QetSettings::setStripTerminalsMovedByHand(true);
		Strip on;
		for (const char *name : {"stripMoveUp", "stripMoveDown", "stripMoveAfter"})
			QVERIFY(!on.button(name)->isHidden());
	}

		/// A group moves together, stays selected, stops at the end; each
		/// click is one undo step
	void upAndDown()
	{
		Strip s;
		QVERIFY(!s.button("stripMoveUp")->isEnabled());
		s.select(QStringLiteral("34"));
		const int steps = s.project.undoStack()->index();
		s.button("stripMoveUp")->click();
		QCOMPARE(s.order(), QStringLiteral("13425"));
		QCOMPARE(s.selected(), QStringLiteral("34"));
		QCOMPARE(s.project.undoStack()->index(), steps + 1);
		s.button("stripMoveUp")->click();
		QCOMPARE(s.order(), QStringLiteral("34125"));
		QVERIFY(!s.button("stripMoveUp")->isEnabled());
		s.button("stripMoveDown")->click();
		QCOMPARE(s.order(), QStringLiteral("13425"));

		s.select(QStringLiteral("15"));
		s.button("stripMoveDown")->click();
		QCOMPARE(s.order(), QStringLiteral("31425"));
		while (s.project.undoStack()->index() > steps)
			s.project.undoStack()->undo();
		QCOMPARE(s.order(), QStringLiteral("12345"));
	}

		/// The two selected go together after the one chosen
	void afterAnotherTerminal()
	{
		Strip s;
		const auto choose = [&s](int entry) {
			QTimer::singleShot(0, &s.project, [entry]() {
				auto *dialog = qobject_cast<QDialog *>(
							QApplication::activeModalWidget());
				if (!dialog) return;
				dialog->findChild<QComboBox *>(QStringLiteral("stripMoveTarget"))
						->setCurrentIndex(entry);
				dialog->accept();
			});
			s.button("stripMoveAfter")->click();
		};
		s.select(QStringLiteral("14"));
		choose(3);	// 2, 3, 5: after the 5
		QCOMPARE(s.order(), QStringLiteral("23514"));
		QCOMPARE(s.selected(), QStringLiteral("14"));
		choose(0);
		QCOMPARE(s.order(), QStringLiteral("14235"));
	}

		/// A terminal of two levels moves whole
	void levelsStayTogether()
	{
		Strip s;
		s.project.undoStack()->push(new GroupTerminalsCommand(
				s.strip, s.strip->physicalTerminal(1),
				{s.terminals.at(2)->realTerminal()}));
		s.window->reload();
		const QString before = s.order();
		s.select(QStringLiteral("3"));
		s.button("stripMoveDown")->click();
		QCOMPARE(s.strip->pos(s.terminals.at(1)->realTerminal()->physicalTerminal()), 2);
		QCOMPARE(s.terminals.at(1)->realTerminal()->physicalTerminal(),
				 s.terminals.at(2)->realTerminal()->physicalTerminal());
		s.project.undoStack()->undo();
		QCOMPARE(s.order(), before);
	}

		/// What was typed in the table and not applied is not lost
	void editsAreKept()
	{
		Strip s;
		auto *model = s.table()->model();
		QVERIFY(model->setData(model->index(4, TerminalStripModel::Label),
							   QStringLiteral("X1:9"), Qt::EditRole));
		s.select(QStringLiteral("1"));
		s.button("stripMoveDown")->click();
		QCOMPARE(s.order(), QStringLiteral("21349"));
			//One undo step, the edit with the move
		s.project.undoStack()->undo();
		QCOMPARE(s.order(), QStringLiteral("12345"));
	}

		/// Nor what was typed above the table, by a move or by a part
	void editsAboveTheTableAreKept()
	{
		Strip s;
		const int steps = s.project.undoStack()->index();
		const auto type = [&s](const char *comment) {
			s.window->findChild<QLineEdit *>(QStringLiteral("m_comment_le"))
					->setText(QLatin1String(comment));
		};
		type("one");
		s.select(QStringLiteral("1"));
		s.button("stripMoveDown")->click();
		QCOMPARE(s.strip->comment(), QStringLiteral("one"));
		QCOMPARE(s.project.undoStack()->index(), steps + 1);
		type("two");
		givePart(s, QStringLiteral("T-25"));
		QCOMPARE(s.strip->comment(), QStringLiteral("two"));
		QCOMPARE(s.project.undoStack()->index(), steps + 2);
	}

		/// What was applied and undone is not taken for typed: the next move
		/// leaves it undone. What is being typed stays over an undo.
	void whatWasUndoneStaysUndone()
	{
		Strip s;
		auto *comment = s.window->findChild<QLineEdit *>(QStringLiteral("m_comment_le"));
		auto *name = s.window->findChild<QLineEdit *>(QStringLiteral("m_name_le"));
		comment->setText(QStringLiteral("one"));
		s.window->apply();
		QCOMPARE(s.strip->comment(), QStringLiteral("one"));
		name->setText(QStringLiteral("X7"));
		s.project.undoStack()->undo();
		QCOMPARE(comment->text(), QString());
		QCOMPARE(name->text(), QStringLiteral("X7"));
		name->setText(QStringLiteral("X1"));
		const int steps = s.project.undoStack()->index();
		s.select(QStringLiteral("1"));
		s.button("stripMoveDown")->click();
		QCOMPARE(s.strip->comment(), QString());
		QCOMPARE(s.project.undoStack()->index(), steps + 1);

			//A comment that went along with a move, undone with it
		comment->setText(QStringLiteral("two"));
		s.select(QStringLiteral("1"));
		s.button("stripMoveDown")->click();
		QCOMPARE(s.strip->comment(), QStringLiteral("two"));
		s.project.undoStack()->undo();
		QCOMPARE(comment->text(), QString());
	}

		/// Nor is a manufacturer that was undone written again
	void theManufacturerFollowsAnUndo()
	{
		Strip s;
		auto *box = s.window->findChild<QComboBox *>(QStringLiteral("m_manufacturer_cb"));
		box->setCurrentIndex(1);
		s.window->apply();
		QVERIFY(!s.strip->manufacturer().isEmpty());
		s.project.undoStack()->undo();
		QCOMPARE(box->currentIndex(), 0);
		s.window->findChild<QLineEdit *>(QStringLiteral("m_comment_le"))
				->setText(QStringLiteral("typed"));
		s.select(QStringLiteral("1"));
		s.button("stripMoveDown")->click();
		QCOMPARE(s.strip->comment(), QStringLiteral("typed"));
		QCOMPARE(s.strip->manufacturer(), QString());
	}

		/// "Move after..." closed with Cancel changes nothing
	void cancelAppliesNothing()
	{
		Strip s;
		auto *model = s.table()->model();
		model->setData(model->index(4, TerminalStripModel::Label),
					   QStringLiteral("X1:9"), Qt::EditRole);
		s.select(QStringLiteral("1"));
		const int steps = s.project.undoStack()->index();
		QStringList offered;
		QTimer::singleShot(0, &s.project, [&offered]() {
			auto *dialog = qobject_cast<QDialog *>(
						QApplication::activeModalWidget());
			if (!dialog) return;
			auto *box = dialog->findChild<QComboBox *>(QStringLiteral("stripMoveTarget"));
			for (int i = 0 ; i < box->count() ; ++i) offered << box->itemText(i);
			dialog->reject();
		});
		s.button("stripMoveAfter")->click();
		QCOMPARE(s.project.undoStack()->index(), steps);
		QCOMPARE(s.order(), QStringLiteral("12345"));
		QVERIFY(offered.join(QLatin1Char(' ')).contains(QLatin1String("X1:9")));
		QCOMPARE(model->index(4, TerminalStripModel::Label).data().toString(),
				 QStringLiteral("X1:9"));
	}

		/// Past the next terminal in sight, not one the filter hides
	void hiddenTerminalsAreMovedPast()
	{
		Strip s;
		auto *table = s.table();
		for (int row : {1, 2, 3}) table->setRowHidden(row, true);
		s.select(QStringLiteral("5"));
		s.button("stripMoveUp")->click();
		QCOMPARE(s.order(), QStringLiteral("51234"));
	}

		/// The order is there again when the project is opened
	void theOrderIsSaved()
	{
		Strip s;
		s.select(QStringLiteral("5"));
		s.button("stripMoveUp")->click();
		QCOMPARE(s.order(), QStringLiteral("12354"));
		QTemporaryDir dir;
		const QString file = dir.filePath(QStringLiteral("strip.qet"));
		s.project.setFilePath(file);
		QVERIFY(s.project.write().isOk());
		QETProject again(file);
		again.buildFolios(again.folios());
		QCOMPARE(again.terminalStrip().size(), 1);
		QStringList labels;
		for (const auto &real : again.terminalStrip().first()->realTerminals())
			labels << real->label().section(QLatin1Char(':'), 1);
		QCOMPARE(labels.join(QString()), QStringLiteral("12354"));
	}

	void offThereIsNoPartNumber()
	{
		QetSettings::setStripTerminalsGivenPart(false);
		Strip s;
		QVERIFY(s.button("stripPart")->isHidden());
		QCOMPARE(s.table()->model()->columnCount(),
				 int(TerminalStripModel::PartNumber));
	}

		/// One part for all the selected, one undo step; the others and
		/// the labels stay as they are
	void onePartForSeveral()
	{
		Strip s;
		QVERIFY(!s.button("stripPart")->isEnabled());
		s.select(QStringLiteral("135"));
		const int steps = s.project.undoStack()->index();
		givePart(s, QStringLiteral("T-25"));
		QStringList parts;
		for (auto *element : std::as_const(s.terminals))
			parts << partOf(element->realTerminal());
		QCOMPARE(parts.join(QLatin1Char(',')), QStringLiteral("T-25,,T-25,,T-25"));
		QCOMPARE(s.order(), QStringLiteral("12345"));
		QCOMPARE(s.selected(), QStringLiteral("135"));
		QCOMPARE(s.table()->model()->index(2, TerminalStripModel::PartNumber)
				 .data().toString(), QStringLiteral("T-25"));
		QCOMPARE(s.project.undoStack()->index(), steps + 1);
			//The same part again changes nothing
		givePart(s, QStringLiteral("T-25"));
		QCOMPARE(s.project.undoStack()->index(), steps + 1);
		s.project.undoStack()->undo();
		QCOMPARE(partOf(s.terminals.first()->realTerminal()), QString());
			//The table says so too
		QCOMPARE(s.table()->model()->index(0, TerminalStripModel::PartNumber)
				 .data().toString(), QString());
		s.project.undoStack()->redo();
		QCOMPARE(s.table()->model()->index(0, TerminalStripModel::PartNumber)
				 .data().toString(), QStringLiteral("T-25"));
	}

		/// A terminal on no folio takes the part too
	void aSpareTakesThePart()
	{
		Strip s;
		ElementData data;
		data.m_informations.addValue(QStringLiteral("label"), QStringLiteral("X1:8"));
		const auto spare = RealTerminal::createSpare(data);
		s.project.undoStack()->push(new AddSpareTerminalsCommand(
				s.strip, 5, {spare}));
		s.window->reload();
		s.select(QStringLiteral("58"));
		givePart(s, QStringLiteral("T-40"));
		QCOMPARE(partOf(s.strip->physicalTerminal(5)->realTerminals().first()),
				 QStringLiteral("T-40"));
		QCOMPARE(partOf(s.terminals.at(4)->realTerminal()), QStringLiteral("T-40"));
		s.project.undoStack()->undo();
		QCOMPARE(partOf(s.strip->physicalTerminal(5)->realTerminals().first()),
				 QString());
	}

		/// Two levels are one part to order
	void aTerminalOfTwoLevelsTakesOnePart()
	{
		Strip s;
		s.project.undoStack()->push(new GroupTerminalsCommand(
				s.strip, s.strip->physicalTerminal(1),
				{s.terminals.at(2)->realTerminal()}));
		s.window->reload();
		s.select(QStringLiteral("23"));
		givePart(s, QStringLiteral("T-25"));
		const auto levels = s.strip->physicalTerminal(1)->realTerminals();
		QCOMPARE(levels.size(), 2);
		QCOMPARE(partOf(levels.at(0)), QStringLiteral("T-25"));
		QCOMPARE(partOf(levels.at(1)), QString());
	}

		/// The part a second level had goes: it would be ordered as well
	void thePartOfASecondLevelGoes()
	{
		Strip s;
		s.select(QStringLiteral("3"));
		givePart(s, QStringLiteral("T-40"));
		s.project.undoStack()->push(new GroupTerminalsCommand(
				s.strip, s.strip->physicalTerminal(1),
				{s.terminals.at(2)->realTerminal()}));
		s.window->reload();
		s.select(QStringLiteral("2"));
		givePart(s, QStringLiteral("T-25"));
		QCOMPARE(partOf(s.terminals.at(1)->realTerminal()), QStringLiteral("T-25"));
		QCOMPARE(partOf(s.terminals.at(2)->realTerminal()), QString());
		QCOMPARE(s.terminals.at(2)->realTerminal()->label(), QStringLiteral("X1:3"));
		s.project.undoStack()->undo();
		QCOMPARE(partOf(s.terminals.at(2)->realTerminal()), QStringLiteral("T-40"));
	}

		/// The terminal chosen in the Width column goes when a part is given,
		/// on a folio or not: it would write its reference again
	void thePartReplacesTheWidthColumnsTerminal()
	{
		Strip s;
		ElementData data;
		data.m_informations.addValue(QStringLiteral("label"), QStringLiteral("X1:8"));
		data.m_informations.addValue(RealTerminal::catalogEntryInfoKey(), QStringLiteral("some"));
		s.project.undoStack()->push(new AddSpareTerminalsCommand(
				s.strip, 5, {RealTerminal::createSpare(data)}));
		DiagramContext info = s.terminals.at(1)->elementInformations();
		info.addValue(RealTerminal::catalogEntryInfoKey(), QStringLiteral("some"));
		s.terminals.at(1)->setElementInformations(info);
		s.window->reload();
		s.select(QStringLiteral("28"));
		const int steps = s.project.undoStack()->index();
		givePart(s, QStringLiteral("T-25"));
		QCOMPARE(s.project.undoStack()->index(), steps + 1);
		for (const auto &real : {s.terminals.at(1)->realTerminal(),
				s.strip->physicalTerminal(5)->realTerminals().first()}) {
			QCOMPARE(partOf(real), QStringLiteral("T-25"));
			QVERIFY(!real->terminalData().m_informations
					.contains(RealTerminal::catalogEntryInfoKey()));
		}
	}

		/// A part known by its article number only goes too, with the
		/// terminal of the Width column and the device type; a description
		/// typed for a level without a part stays
	void allOfThePartOfASecondLevelGoes()
	{
		const auto has = [](TerminalElement *e, const QString &key) {
			return !e->elementInformations().value(key).toString().isEmpty();
		};
		for (const bool part : {true, false})
		{
			Strip s;
			TerminalElement *second = s.terminals.at(2);
			DiagramContext info = second->elementInformations();
			info.addValue(QETInformation::ELMT_DESCRIPTION, QStringLiteral("spare"));
			if (part) {
				info.addValue(QETInformation::ELMT_DESIGNATION, QStringLiteral("123"));
				info.addValue(RealTerminal::catalogEntryInfoKey(), QStringLiteral("some"));
				info.addValue(QETInformation::ELMT_DEVICE_TYPE, QStringLiteral("old"));
			}
			second->setElementInformations(info);
			s.project.undoStack()->push(new GroupTerminalsCommand(
					s.strip, s.strip->physicalTerminal(1),
					{second->realTerminal()}));
			s.window->reload();
			s.select(QStringLiteral("2"));
			givePart(s, QStringLiteral("T-25"));
			QVERIFY(!has(second, QETInformation::ELMT_DESIGNATION));
			QVERIFY(!has(second, RealTerminal::catalogEntryInfoKey()));
			QVERIFY(!has(second, QETInformation::ELMT_DEVICE_TYPE));
			QCOMPARE(has(second, QETInformation::ELMT_DESCRIPTION), !part);
		}
	}

	void theStripsListedAreNarrowed()
	{
		QETProject project;
		const auto strip = [&project](const char *plant, const char *location,
									  const char *name) {
			return project.newTerminalStrip(QLatin1String(plant),
					QLatin1String(location), QLatin1String(name));
		};
		TerminalStrip *x1 = strip("A1", "C1", "X1");
		strip("A1", "C2", "X12");
		strip("B1", "C1", "X20");
		TerminalStripTreeDockWidget dock(&project);
		const QString all = listed(dock);
		dock.setSelectedStrip(x1);
		const auto type = [&dock](const char *field, const char *text) {
			dock.findChild<QLineEdit *>(QLatin1String(field))
					->setText(QLatin1String(text));
		};
		type("stripPlantFilter", "a1");
		QCOMPARE(listed(dock), QStringLiteral("A1 C1 X1 C2 X12"));
		type("stripNameFilter", "x*2");
		QCOMPARE(listed(dock), QStringLiteral("A1 C2 X12"));
			//The strip being edited is still the current one
		QCOMPARE(dock.currentStrip(), x1);
		dock.reload();
		QCOMPARE(listed(dock), QStringLiteral("A1 C2 X12"));
		QCOMPARE(dock.currentStrip(), x1);
		type("stripPlantFilter", "");
		type("stripLocationFilter", "C1");
		QCOMPARE(listed(dock), QStringLiteral("B1 C1 X20"));
		type("stripNameFilter", "(");
		QCOMPARE(listed(dock), QString());
			//A strip chosen elsewhere shows
		dock.setSelectedStrip(x1);
		QCOMPARE(listed(dock), all);

		QetSettings::setStripListFiltered(false);
		TerminalStripTreeDockWidget off(&project);
		QVERIFY(off.findChild<QLineEdit *>(QStringLiteral("stripNameFilter"))->isHidden());
	}

		/// Clearing the search folds again what was folded before it
	void aSearchLeavesTheFolding()
	{
		QETProject project;
		for (const char *plant : {"A1", "B1"})
			project.newTerminalStrip(QLatin1String(plant), QStringLiteral("C1"),
									 QStringLiteral("X1"));
		TerminalStripTreeDockWidget dock(&project);
		auto *tree = dock.findChild<QTreeWidget *>(QStringLiteral("m_tree_view"));
		const auto plant = [tree](const char *name) {
			return tree->findItems(QLatin1String(name),
								   Qt::MatchExactly | Qt::MatchRecursive).value(0);
		};
		QVERIFY(plant("A1") && plant("B1"));
		plant("A1")->setExpanded(false);
		auto *name = dock.findChild<QLineEdit *>(QStringLiteral("stripNameFilter"));
		name->setText(QStringLiteral("x"));
		name->setText(QStringLiteral("x1"));
		QVERIFY(plant("A1")->isExpanded());
		dock.reload();
		name->clear();
		QVERIFY(!plant("A1")->isExpanded());
		QVERIFY(plant("B1")->isExpanded());
	}

		/// Another project does not take over the search of the one before
	void aSearchIsOfOneProject()
	{
		QETProject one, two;
		for (QETProject *project : {&one, &two})
			project->newTerminalStrip(QStringLiteral("A1"), QStringLiteral("C1"),
									  QStringLiteral("X1"));
		TerminalStripTreeDockWidget dock(&one);
		auto *name = dock.findChild<QLineEdit *>(QStringLiteral("stripNameFilter"));
		name->setText(QStringLiteral("x9"));
		dock.setProject(&two);
		QCOMPARE(name->text(), QString());
			//Its cross goes with it, when it has faded
		QTRY_COMPARE(name->findChild<QToolButton *>()->property("opacity").toDouble(), 0.0);
		QCOMPARE(listed(dock), QStringLiteral("A1 C1 X1"));
		auto *tree = dock.findChild<QTreeWidget *>(QStringLiteral("m_tree_view"));
		name->setText(QStringLiteral("x"));
		name->clear();
		QVERIFY(tree->topLevelItem(0)->isExpanded());
	}

		/// The window is kept: the settings changed meanwhile count when it
		/// is opened again
	void theSettingsCountWhenOpenedAgain()
	{
		QetSettings::setStripTerminalsMovedByHand(false);
		QetSettings::setStripTerminalsGivenPart(false);
		QetSettings::setStripListFiltered(false);
		Strip s;
		TerminalStripTreeDockWidget dock(&s.project);
		auto *field = dock.findChild<QLineEdit *>(QStringLiteral("stripNameFilter"));
		for (const bool on : {true, false}) {
			QetSettings::setStripTerminalsMovedByHand(on);
			QetSettings::setStripTerminalsGivenPart(on);
			QetSettings::setStripListFiltered(on);
			s.window->setProject(&s.project);
			dock.setProject(&s.project);
			for (const char *name : {"stripMoveUp", "stripMoveDown",
					"stripMoveAfter", "stripPart"})
				QCOMPARE(s.button(name)->isHidden(), !on);
			QCOMPARE(field->isHidden(), !on);
		}
	}
};

QET_APP_TEST_MAIN(tst_stripwindow)
#include "tst_stripwindow.moc"
