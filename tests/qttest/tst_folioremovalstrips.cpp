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
	A folio deleted from the project takes its terminals out of their terminal
	strips, as deleting the symbols does. The undo puts the order, the levels
	and the bridges back.
*/
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "TerminalStrip/physicalterminal.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/terminalstripautoimport.h"
#include "TerminalStrip/terminalstripbridge.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "qetapptest.h"
#include "qetgraphicsitem/terminalelement.h"
#include "qetproject.h"
#include "undocommand/removediagramcommand.h"

#include <QDomDocument>
#include <QUndoStack>
#include <QUuid>

class tst_folioremovalstrips : public QObject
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

		/// X1:1 on the first folio, X1:2 and X1:3 on the second, X1:4 on
		/// the third
	struct Drawing
	{
		QETProject project;
		Diagram *first = project.addNewDiagram();
		Diagram *second = project.addNewDiagram();
		Diagram *third = project.addNewDiagram();
		QList<QSharedPointer<RealTerminal>> terminals;
		TerminalStrip *strip = nullptr;
		Drawing()
		{
			const QList<TerminalElement *> drawn{
				terminal(first, QStringLiteral("X1:1"), 100),
				terminal(second, QStringLiteral("X1:2"), 100),
				terminal(second, QStringLiteral("X1:3"), 200),
				terminal(third, QStringLiteral("X1:4"), 100)};
			TerminalStripAutoImport::importFreeTerminals(&project);
			for (TerminalElement *element : drawn)
				terminals << element->realTerminal();
			strip = project.terminalStrip().value(0);
			project.undoStack()->clear();
		}
		void removeSecond()
		{
			project.undoStack()->push(new RemoveDiagramCommand(&project, second));
		}
	};
	const QStringList m_all{QStringLiteral("X1| X1:1 X1:2 X1:3 X1:4")};
	const QStringList m_left{QStringLiteral("X1| X1:1 X1:4")};

	private slots:
		void terminalsLeaveWithTheirFolio()
		{
			Drawing d;
			QCOMPARE(strips(d.project), m_all);
			d.removeSecond();
			QCOMPARE(strips(d.project), m_left);
			QCOMPARE(d.project.undoStack()->count(), 1);
			for (int i = 0 ; i < 2 ; ++i) {
				d.project.undoStack()->undo();
				QCOMPARE(strips(d.project), m_all);
				d.project.undoStack()->redo();
				QCOMPARE(strips(d.project), m_left);
			}
		}

		void savedProjectHasNoneOfThem()
		{
			Drawing d;
			d.removeSecond();
			const QDomNodeList saved = d.project.toXml().elementsByTagName(QStringLiteral("real_terminal"));
			QCOMPARE(int(saved.size()), 2);
		}

		void bridgesComeBack()
		{
			Drawing d;
			QVERIFY(d.strip->setBridge(d.terminals));
			const auto bridge = d.strip->bridgesOf(d.terminals.at(0)).value(0);
			const auto members = bridge->realTerminals();
			QCOMPARE(int(members.size()), 4);
			d.removeSecond();
			QCOMPARE(bridge->realTerminals(), (QVector<QSharedPointer<RealTerminal>>{
							d.terminals.at(0), d.terminals.at(3)}));
			d.project.undoStack()->undo();
			QCOMPARE(bridge->realTerminals(), members);
			QCOMPARE(d.strip->bridgesOf(d.terminals.at(1)).value(0), bridge);
		}

			/// Left with one terminal it is no bridge any more
		void bridgeOfTwoGoes()
		{
			Drawing d;
			QVERIFY(d.strip->setBridge({d.terminals.at(0), d.terminals.at(1)}));
			const auto bridge = d.strip->bridgesOf(d.terminals.at(0)).value(0);
			d.removeSecond();
			QVERIFY(d.strip->bridgesOf(d.terminals.at(0)).isEmpty());
			d.project.undoStack()->undo();
			QCOMPARE(d.strip->bridgesOf(d.terminals.at(0)).value(0), bridge);
			QCOMPARE(int(bridge->realTerminals().size()), 2);
		}

			/// The block stays, with the levels drawn on other folios
		void levelOfABlockLeaves()
		{
			Drawing d;
			const auto block = d.terminals.at(0)->physicalTerminal();
			QVERIFY(d.strip->groupTerminals(block, {d.terminals.at(1)}));
			QCOMPARE(block->realTerminalCount(), 2);
			d.removeSecond();
			QCOMPARE(block->realTerminalCount(), 1);
			QCOMPARE(strips(d.project), m_left);
			d.project.undoStack()->undo();
			QCOMPARE(block->realTerminalCount(), 2);
			QCOMPARE(d.terminals.at(1)->physicalTerminal(), block);
		}

			/// A terminal drawn on both folios stays, drawn by the other
		void drawnOnAnotherFolioToo()
		{
			Drawing d;
			QVERIFY(d.strip->joinTerminals(d.terminals.at(1), {d.terminals.at(0)}));
			const auto block = d.terminals.at(1)->physicalTerminal();
			d.removeSecond();
			QCOMPARE(d.terminals.at(0)->parentStrip(), d.strip);
			QCOMPARE(block->realTerminals(), QVector<QSharedPointer<RealTerminal>>{d.terminals.at(0)});
			d.project.undoStack()->undo();
			QCOMPARE(block->realTerminals(), QVector<QSharedPointer<RealTerminal>>{d.terminals.at(1)});
			QVERIFY(block->isJoinedDrawing(d.terminals.at(0)));
		}
};

QET_APP_TEST_MAIN(tst_folioremovalstrips)
#include "tst_folioremovalstrips.moc"
