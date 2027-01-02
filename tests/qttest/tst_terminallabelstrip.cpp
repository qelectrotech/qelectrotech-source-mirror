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
/*
	QetSettings::terminalLabelNamesStrip(): the label of a terminal and the
	strip it is in stay the same. X1:2 relabelled X2:2 goes in X2; moved to
	X2, or its strip renamed X2, it is relabelled X2:2. Each is one undo
	step. Without the setting nothing follows, as before.
*/
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "TerminalStrip/UndoCommand/addterminaltostripcommand.h"
#include "TerminalStrip/UndoCommand/changeterminalstripdata.h"
#include "TerminalStrip/physicalterminal.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/terminalstripautoimport.h"
#include "TerminalStrip/terminalstripbridge.h"
#include "TerminalStrip/ui/jointerminaldialog.h"
#include "TerminalStrip/ui/terminalstripeditor.h"
#include "TerminalStrip/ui/terminalstripmodel.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "qetapptest.h"
#include "qetgraphicsitem/terminalelement.h"
#include "qetproject.h"
#include "undocommand/changeelementdatacommand.h"
#include "undocommand/changeelementinformationcommand.h"
#include "utils/qetsettings.h"

#include <QDomDocument>
#include <QLineEdit>
#include <QScopeGuard>
#include <QTableView>
#include <QUndoStack>
#include <QUuid>

class tst_terminallabelstrip : public QObject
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

		/// "X1: X1:1 X1:2" for every strip, sorted by name
	static QStringList strips(const QETProject &project)
	{
		QStringList result;
		for (TerminalStrip *strip : project.terminalStrip()) {
			QString line = strip->name() + QLatin1Char('|');
			for (const auto &real : strip->realTerminals())
				line += QLatin1Char(' ') + real->label();
			result << line;
		}
		result.sort();
		return result;
	}

	static void relabel(Element *element, const QString &label)
	{
		const DiagramContext before = element->elementInformations();
		DiagramContext after = before;
		after.addValue(QStringLiteral("label"), label);
		element->diagram()->project()->undoStack()->push(
					new ChangeElementInformationCommand(element, before, after));
	}

	static TerminalStrip *strip(const QETProject &project, const QString &name)
	{
		for (TerminalStrip *strip : project.terminalStrip())
			if (strip->name() == name) return strip;
		return nullptr;
	}

		/// X1 with X1:1, X1:2, X1:3
	struct Drawing
	{
		QETProject project;
		QList<TerminalElement *> terminals;
		Drawing()
		{
			Diagram *folio = project.addNewDiagram();
			for (int i = 1 ; i < 4 ; ++i)
				terminals << terminal(folio, QStringLiteral("X1:%1").arg(i), 100 * i);
			TerminalStripAutoImport::importFreeTerminals(&project);
			project.undoStack()->clear();
		}
	};
	const QString m_x1 = QStringLiteral("X1| X1:1 X1:2 X1:3");

	private slots:
		void init() {QetSettings::setTerminalLabelNamesStrip(true);}
		void cleanup() {QetSettings::setTerminalLabelNamesStrip(false);}

			/// With the terminals joining their strip when placed, the
			/// strip -X1 is the one of X1:4, and the label stays as typed
		void signAndCaseAreTheSameStrip()
		{
			QetSettings::setTerminalsJoinStripOfLabel(true);
			const auto off = qScopeGuard([]() {
				QetSettings::setTerminalsJoinStripOfLabel(false);});
			QETProject project;
			Diagram *folio = project.addNewDiagram();
			project.newTerminalStrip(QString(), QString(), QStringLiteral("-X1"));
			terminal(folio, QStringLiteral("X1:1"), 100);
			TerminalElement *other = terminal(folio, QStringLiteral("X2:1"), 200);
			TerminalStripAutoImport::importFreeTerminals(&project);
			QCOMPARE(strips(project), (QStringList{QStringLiteral("-X1| X1:1"),
												   QStringLiteral("X2| X2:1")}));
			relabel(other, QStringLiteral("x1:4"));
			QCOMPARE(strips(project), (QStringList{QStringLiteral("-X1| X1:1 x1:4"),
												   QStringLiteral("X2|")}));
			project.undoStack()->undo();
			QCOMPARE(strips(project), (QStringList{QStringLiteral("-X1| X1:1"),
												   QStringLiteral("X2| X2:1")}));
		}

		void nothingFollowsWithoutTheSetting()
		{
			QSettings().remove(QStringLiteral("diagrameditor/terminal_label_names_strip"));
			QVERIFY(!QetSettings::terminalLabelNamesStrip());
			Drawing d;
			QCOMPARE(strips(d.project), QStringList(m_x1));
			relabel(d.terminals.at(1), QStringLiteral("X2:2"));
			QCOMPARE(strips(d.project), QStringList(QStringLiteral("X1| X1:1 X2:2 X1:3")));
			d.project.undoStack()->undo();
			TerminalStrip *x1 = strip(d.project, QStringLiteral("X1"));
			TerminalStrip *x5 = d.project.newTerminalStrip(QString(), QString(), QStringLiteral("X5"));
			d.project.undoStack()->push(new MoveTerminalCommand(
					d.terminals.at(0)->realTerminal()->physicalTerminal(), x1, x5));
			QCOMPARE(d.terminals.at(0)->actualLabel(), QStringLiteral("X1:1"));
		}

		void relabelledTerminalGoesToItsStrip()
		{
			Drawing d;
			relabel(d.terminals.at(1), QStringLiteral("X2:2"));
			const QStringList moved{QStringLiteral("X1| X1:1 X1:3"), QStringLiteral("X2| X2:2")};
			QCOMPARE(strips(d.project), moved);
			QCOMPARE(d.project.undoStack()->count(), 1);
				//Back in its place, and the strip made for it gone
			d.project.undoStack()->undo();
			QCOMPARE(strips(d.project), QStringList(m_x1));
			d.project.undoStack()->redo();
			QCOMPARE(strips(d.project), moved);

				//The strip is there now; a new number alone moves nothing
			relabel(d.terminals.at(2), QStringLiteral("X2:2"));
			QCOMPARE(strips(d.project), QStringList({QStringLiteral("X1| X1:1"), QStringLiteral("X2| X2:2 X2:2")}));
			relabel(d.terminals.at(0), QStringLiteral("X1:9"));
			QCOMPARE(strips(d.project).first(), QStringLiteral("X1| X1:9"));
				//No strip is named: it stays where it is
			relabel(d.terminals.at(0), QStringLiteral("9"));
			QCOMPARE(strips(d.project).first(), QStringLiteral("X1| 9"));
		}

			/// Several in one step go in by number, also on a computer
			/// without a language set
		void nineComesBeforeTen()
		{
			const QLocale language;
			const auto back = qScopeGuard([&language]() {QLocale::setDefault(language);});
			QLocale::setDefault(QLocale::c());
			Drawing d;
			QMap<QPointer<Element>, QPair<DiagramContext, DiagramContext>> changes;
			const QStringList labels{"X2:10", "X2:9", "X2:11"};
			for (int i = 0 ; i < 3 ; ++i) {
				const DiagramContext before = d.terminals.at(i)->elementInformations();
				DiagramContext after = before;
				after.addValue(QStringLiteral("label"), labels.at(i));
				changes.insert(d.terminals.at(i), qMakePair(before, after));
			}
			d.project.undoStack()->push(new ChangeElementInformationCommand(changes));
			QCOMPARE(strips(d.project).last(), QStringLiteral("X2| X2:9 X2:10 X2:11"));
		}

			/// The sign before some of the labels does not put 10 before 9
		void theSignDoesNotCount_data()
		{
			QTest::addColumn<bool>("strip_is_there");
			QTest::newRow("new strip") << false;
			QTest::newRow("strip which is there") << true;
		}
		void theSignDoesNotCount()
		{
			QFETCH(bool, strip_is_there);
			QetSettings::setTerminalsJoinStripOfLabel(true);
			const auto off = qScopeGuard([]() {
				QetSettings::setTerminalsJoinStripOfLabel(false);});
			Drawing d;
			if (strip_is_there)
				d.project.newTerminalStrip(QString(), QString(), QStringLiteral("X2"));
			QMap<QPointer<Element>, QPair<DiagramContext, DiagramContext>> changes;
			const QStringList labels{"-X2:10", "X2:9", "-X2:11"};
			for (int i = 0 ; i < 3 ; ++i) {
				const DiagramContext before = d.terminals.at(i)->elementInformations();
				DiagramContext after = before;
				after.addValue(QStringLiteral("label"), labels.at(i));
				changes.insert(d.terminals.at(i), qMakePair(before, after));
			}
			d.project.undoStack()->push(new ChangeElementInformationCommand(changes));
			QCOMPARE(strips(d.project), QStringList({QStringLiteral("X1|"),
							QStringLiteral("X2| X2:9 -X2:10 -X2:11")}));
			d.project.undoStack()->undo();
			QCOMPARE(strips(d.project).first(), m_x1);
		}

			/// The properties panel changes the label at every letter
		void typedLetterByLetter()
		{
			Drawing d;
			for (const char *text : {"X:2", "X4:2", "X42:2"})
				relabel(d.terminals.at(1), QString::fromLatin1(text));
			QCOMPARE(d.project.undoStack()->count(), 1);
			QCOMPARE(strips(d.project), QStringList({QStringLiteral("X1| X1:1 X1:3"), QStringLiteral("X42| X42:2")}));
			d.project.undoStack()->undo();
			QCOMPARE(strips(d.project), QStringList(m_x1));
			d.project.undoStack()->redo();
			for (const char *text : {"X4:2", "X:2", "X1:2"})
				relabel(d.terminals.at(1), QString::fromLatin1(text));
				//Typed back: in its strip, in its place
			QCOMPARE(strips(d.project), QStringList(m_x1));
		}

		void labelFromTheStripEditorsTable()
		{
			Drawing d;
			ElementData data = d.terminals.at(0)->elementData();
			data.m_informations.addValue(QStringLiteral("label"), QStringLiteral("X3:1"));
			d.project.undoStack()->push(new ChangeElementDataCommand(d.terminals.at(0), data));
			QCOMPARE(strips(d.project), QStringList({QStringLiteral("X1| X1:2 X1:3"), QStringLiteral("X3| X3:1")}));
			d.project.undoStack()->undo();
			QCOMPARE(strips(d.project), QStringList(m_x1));
		}

		void movedTerminalIsRelabelled()
		{
			Drawing d;
			TerminalStrip *x1 = strip(d.project, QStringLiteral("X1"));
			TerminalStrip *x5 = d.project.newTerminalStrip(QString(), QString(), QStringLiteral("X5"));
			d.project.undoStack()->push(new MoveTerminalCommand(
					d.terminals.at(2)->realTerminal()->physicalTerminal(), x1, x5));
			QCOMPARE(strips(d.project), QStringList({QStringLiteral("X1| X1:1 X1:2"), QStringLiteral("X5| X5:3")}));
			d.project.undoStack()->undo();
			QCOMPARE(strips(d.project), QStringList({m_x1, QStringLiteral("X5|")}));
			d.project.undoStack()->redo();
			QCOMPARE(d.terminals.at(2)->actualLabel(), QStringLiteral("X5:3"));

				//Taken out of its strip it keeps its label; put in another
				//one it gets that one's name
			d.project.undoStack()->push(new RemoveTerminalFromStripCommand(
					d.terminals.at(2)->realTerminal()->physicalTerminal(), x5));
			QCOMPARE(d.terminals.at(2)->actualLabel(), QStringLiteral("X5:3"));
			d.project.undoStack()->push(new AddTerminalToStripCommand(
					d.terminals.at(2)->realTerminal(), x1));
			QCOMPARE(strips(d.project), QStringList({m_x1, QStringLiteral("X5|")}));
		}

		void renamedStripRelabelsItsTerminals()
		{
			Drawing d;
				//Put there by hand, not named after the strip
			relabel(d.terminals.at(0), QStringLiteral("PE"));
			TerminalStrip *x1 = strip(d.project, QStringLiteral("X1"));
			TerminalStrip renamed(QString(), QString(), QStringLiteral("X7"), &d.project);
			d.project.undoStack()->push(new ChangeTerminalStripData(x1, renamed.data()));
			QCOMPARE(strips(d.project), QStringList(QStringLiteral("X7| PE X7:2 X7:3")));
			d.project.undoStack()->undo();
			QCOMPARE(strips(d.project), QStringList(QStringLiteral("X1| PE X1:2 X1:3")));
		}

			/// The strip's name typed in its editor, with a label of the
			/// table edited in the same go: the others follow the name
		void editorRenamesTheStrip()
		{
			Drawing d;
			TerminalStripEditor editor(&d.project);
			editor.setCurrentStrip(strip(d.project, QStringLiteral("X1")));
			auto *name = editor.findChild<QLineEdit *>(QStringLiteral("m_name_le"));
			QVERIFY(name);
			name->setText(QStringLiteral("X8"));
			editor.apply();
			QCOMPARE(strips(d.project), QStringList(QStringLiteral("X8| X8:1 X8:2 X8:3")));
			QCOMPARE(d.project.undoStack()->count(), 1);
			d.project.undoStack()->undo();
			QCOMPARE(strips(d.project), QStringList(m_x1));
		}

			/// Renamed in its editor and a label of its table edited in the
			/// same go, still with the old name
		void editedWhileRenamed()
		{
			Drawing d;
			TerminalStripEditor editor(&d.project);
			editor.setCurrentStrip(strip(d.project, QStringLiteral("X1")));
			auto *name = editor.findChild<QLineEdit *>(QStringLiteral("m_name_le"));
			auto *table = editor.findChild<QTableView *>(QStringLiteral("m_table_widget"));
			QVERIFY(name && table);
			name->setText(QStringLiteral("X8"));
			bool found = false;
			for (int row = 0 ; row < table->model()->rowCount() ; ++row) {
				const QModelIndex cell = table->model()->index(row, TerminalStripModel::Label);
				if (cell.data().toString() != QLatin1String("X1:3")) continue;
				found = table->model()->setData(cell, QStringLiteral("X1:30"));
			}
			QVERIFY(found);
			editor.apply();
			QCOMPARE(strips(d.project), QStringList(QStringLiteral("X8| X8:1 X8:2 X8:30")));
		}

			/// The strip -X1 holds X1:1 and x1:4: they follow its name too
		void signedStripRenamed()
		{
			QetSettings::setTerminalsJoinStripOfLabel(true);
			const auto off = qScopeGuard([]() {
				QetSettings::setTerminalsJoinStripOfLabel(false);});
			QETProject project;
			Diagram *folio = project.addNewDiagram();
			auto *x1 = project.newTerminalStrip(QString(), QString(), QStringLiteral("-X1"));
			terminal(folio, QStringLiteral("X1:1"), 100);
			terminal(folio, QStringLiteral("x1:4"), 200);
			TerminalStripAutoImport::importFreeTerminals(&project);
			TerminalStrip renamed(QString(), QString(), QStringLiteral("-X5"), &project);
			project.undoStack()->push(new ChangeTerminalStripData(x1, renamed.data()));
			QCOMPARE(strips(project), QStringList(QStringLiteral("-X5| X5:1 X5:4")));
			project.undoStack()->undo();
			QCOMPARE(strips(project), QStringList(QStringLiteral("-X1| X1:1 x1:4")));
		}

			/// X1:2 moved to X2 gets the label X2:2, and is not the X2:2 there
		void movedIsNotTheOneWithItsNumber()
		{
			Drawing d;
			d.project.setTerminalsJoinByLabel(true);
			auto *there = terminal(d.terminals.first()->diagram(), QStringLiteral("X2:2"), 500);
			TerminalStripAutoImport::importFreeTerminals(&d.project);
			TerminalStrip *x1 = strip(d.project, QStringLiteral("X1")), *x2 = strip(d.project, QStringLiteral("X2"));
			QVERIFY(x1 && x2);
			const auto moved = d.terminals.at(1)->realTerminal();
			d.project.undoStack()->push(new MoveTerminalCommand(moved->physicalTerminal(), x1, x2));
			QCOMPARE(moved->label(), QStringLiteral("X2:2"));
			QCOMPARE(x2->physicalTerminal().size(), 2);
			QVERIFY(there->realTerminal()->physicalTerminal()->joinedDrawings().isEmpty());
			d.project.undoStack()->undo();
			d.project.undoStack()->redo();
			QCOMPARE(x2->physicalTerminal().size(), 2);
		}

			/// Several put in X2 at once: the two drawings of X1:2 are one
			/// terminal there too, and the X2:2 put in with them another
		void addedTogetherJoinTheirOwn()
		{
			Drawing d;
			d.project.setTerminalsJoinByLabel(true);
			Diagram *folio = d.terminals.first()->diagram();
			auto *x2 = d.project.newTerminalStrip(QString(), QString(), QStringLiteral("X2"));
			QVector<QSharedPointer<RealTerminal>> added;
			for (const char *label : {"X1:7", "X1:7", "X2:7"})
				added << terminal(folio, QLatin1String(label), 500 + 50 * added.size())->realTerminal();
			d.project.undoStack()->push(new AddTerminalToStripCommand(added, x2));
			for (const auto &one : std::as_const(added)) QCOMPARE(one->label(), QStringLiteral("X2:7"));
			QCOMPARE(x2->physicalTerminal().size(), 2);
			QCOMPARE(added.at(0)->physicalTerminal()->joinedDrawings().size(), 1);
			QVERIFY(added.at(2)->physicalTerminal()->joinedDrawings().isEmpty());
			d.project.undoStack()->undo();
			QCOMPARE(added.at(1)->label(), QStringLiteral("X1:7"));
			QVERIFY(x2->physicalTerminal().isEmpty());
			d.project.undoStack()->redo();
			QCOMPARE(x2->physicalTerminal().size(), 2);
		}

			/// Joined by hand to a block of a strip its label does not name
		void joinedStaysInTheStripOfTheBlock()
		{
			Drawing d;
			TerminalStrip *x5 = d.project.newTerminalStrip(QString(), QString(), QStringLiteral("X5"));
			TerminalStrip *x1 = strip(d.project, QStringLiteral("X1"));
			QetSettings::setTerminalLabelNamesStrip(false);
			const auto head = d.terminals.at(1)->realTerminal();
			d.project.undoStack()->push(new MoveTerminalCommand(head->physicalTerminal(), x1, x5));
			QetSettings::setTerminalLabelNamesStrip(true);
			auto *symbol = terminal(d.terminals.first()->diagram(), QStringLiteral("9"), 600);
			auto *join = JoinTerminalDialog::join(symbol, head, QString(), true);
			QVERIFY(join);
			d.project.undoStack()->push(join);
			QCOMPARE(symbol->actualLabel(), QStringLiteral("X1:2"));
			QCOMPARE(head->physicalTerminal()->joinedDrawings().size(), 1);
			QCOMPARE(x1->realTerminals().size(), 2);
			d.project.undoStack()->undo();
			QCOMPARE(symbol->actualLabel(), QStringLiteral("9"));
			QVERIFY(head->physicalTerminal()->joinedDrawings().isEmpty());
		}

			/// A bridge loses the terminal which leaves; left with one it
			/// goes, and the undo brings it back
		void bridgesComeBack()
		{
			Drawing d;
			TerminalStrip *x1 = strip(d.project, QStringLiteral("X1"));
			const auto first = d.terminals.at(0)->realTerminal();
			const auto second = d.terminals.at(1)->realTerminal();
			QVERIFY(x1->setBridge({first, second}));
			const auto bridge = x1->isBridged(first);
			QVERIFY(bridge);
			relabel(d.terminals.at(1), QStringLiteral("X2:2"));
			QVERIFY(!x1->isBridged(first));
			QCOMPARE(strips(d.project).size(), 2);
			d.project.undoStack()->undo();
			QCOMPARE(x1->isBridged(first), bridge);
			QCOMPARE(bridge->realTerminals(), QVector<QSharedPointer<RealTerminal>>({first, second}));
			QCOMPARE(strips(d.project), QStringList(m_x1));
		}
};

QET_APP_TEST_MAIN(tst_terminallabelstrip)
#include "tst_terminallabelstrip.moc"
