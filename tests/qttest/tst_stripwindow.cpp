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
#include "TerminalStrip/UndoCommand/groupterminalscommand.h"
#include "TerminalStrip/physicalterminal.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/ui/terminalstripeditor.h"
#include "TerminalStrip/ui/terminalstripmodel.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/terminalelement.h"
#include "qetproject.h"
#include "qetresult.h"
#include "utils/qetsettings.h"

#include <QComboBox>
#include <QDialog>
#include <QDomDocument>
#include <QPushButton>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>
#include <QUndoStack>
#include <QUuid>

/**
	What the terminal block manager offers with its own settings: the
	terminals of a strip moved by hand.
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

private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
	}

	void init()
	{
		QetSettings::setStripTerminalsMovedByHand(true);
	}

	void cleanup()
	{
		QetSettings::setStripTerminalsMovedByHand(false);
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
};

QET_APP_TEST_MAIN(tst_stripwindow)
#include "tst_stripwindow.moc"
