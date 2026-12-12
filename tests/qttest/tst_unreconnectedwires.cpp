/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech.  If not, see <http://www.gnu.org/licenses/>.
*/
/*
	A folio keeps the wires it could not join to a terminal and saves them
	back unchanged (F127, F128), so that they join again once the element's
	definition has their terminals where they were. The fixture's definition
	hands out a terminal uuid no wire ends on, so three of its four wires
	cannot be joined and are kept: the wires ProjectView::cleanProject() can
	delete with RemoveUnreconnectedWiresCommand.
*/
#include "qetapptest.h"

#include "diagram.h"
#include "qetproject.h"
#include "undocommand/removeunreconnectedwirescommand.h"

#include <QHash>
#include <QSet>
#include <QTemporaryDir>
#include <QUndoStack>
#include <QUuid>

class tst_unreconnectedwires : public QObject
{
	Q_OBJECT

	private:
		QETProject *m_project = nullptr;

		///the wires each folio of @p project keeps, folio to wire uuids
		static QHash<Diagram *, QSet<QUuid>> keptWires(QETProject *project)
		{
			QHash<Diagram *, QSet<QUuid>> wires;
				//Builds the folios that are not built yet: only a built folio
				//knows what it could not load
			for (Diagram *folio : project->diagrams()) {
				const QSet<QUuid> kept = folio->keptWireUuids();
				if (!kept.isEmpty()) wires.insert(folio, kept);
			}
			return wires;
		}

		QHash<Diagram *, QSet<QUuid>> keptWires() const {return keptWires(m_project);}

		///every kept wire of the project, however many folios hold them
		static int wireCount(const QHash<Diagram *, QSet<QUuid>> &wires)
		{
			int count = 0;
			for (auto it = wires.constBegin() ; it != wires.constEnd() ; ++it)
				count += it.value().size();
			return count;
		}

	private slots:
		void init()
		{
			const QString fixture = QFINDTESTDATA("fixtures/unreconnected_wire.qet");
			QVERIFY2(!fixture.isEmpty(), "fixture project not found");
			m_project = new QETProject(fixture);
			QCOMPARE(m_project->state(), QETProject::Ok);
		}

		void cleanup()
		{
			delete m_project;
			m_project = nullptr;
		}

		///Three of the fixture's four wires end on a terminal its
		///definition no longer has, so the folio keeps them
		void theFolioKeepsTheWiresItCouldNotJoin()
		{
			const auto wires = keptWires();
			QCOMPARE(wireCount(wires), 3);
		}

		///What the command takes is no longer kept, so the folio no longer
		///saves it back
		void theCommandTakesThem()
		{
			const auto wires = keptWires();
			QCOMPARE(wireCount(wires), 3);

			RemoveUnreconnectedWiresCommand command(wires);
			command.redo();

			QCOMPARE(wireCount(keptWires()), 0);
		}

		///Putting them back gives the folio the very wires it held, so
		///they are saved again
		void undoingGivesThemBack()
		{
			const auto wires = keptWires();
			QCOMPARE(wireCount(wires), 3);

			RemoveUnreconnectedWiresCommand command(wires);
			command.redo();
			QCOMPARE(wireCount(keptWires()), 0);

			command.undo();
			QCOMPARE(wireCount(keptWires()), 3);
		}

		///A command put on the project's stack takes the wires on redo
		///and gives them back on undo, like the dialog's caller does
		void onTheProjectStack()
		{
			const auto wires = keptWires();
			QCOMPARE(wireCount(wires), 3);

			m_project->undoStack()->push(new RemoveUnreconnectedWiresCommand(wires));
			QCOMPARE(wireCount(keptWires()), 0);

			m_project->undoStack()->undo();
			QCOMPARE(wireCount(keptWires()), 3);

			m_project->undoStack()->redo();
			QCOMPARE(wireCount(keptWires()), 0);
		}

		///What a file written after the command holds: opening it again
		///finds no wire to keep, while the wire the folio could join to a
		///terminal is still drawn
		void theWrittenFileNoLongerHoldsThem()
		{
			const auto wires = keptWires();
			QCOMPARE(wireCount(wires), 3);

			RemoveUnreconnectedWiresCommand command(wires);
			command.redo();

			QTemporaryDir dir;
			QVERIFY(dir.isValid());
			const QString path = dir.filePath(QStringLiteral("cleaned.qetz"));
			QString error;
			QVERIFY2(m_project->writeContainerFile(path, &error), qPrintable(error));

			QETProject *fresh = new QETProject(path);
			QCOMPARE(fresh->state(), QETProject::Ok);
			QCOMPARE(wireCount(keptWires(fresh)), 0);
			int drawn = 0;
			for (Diagram *folio : fresh->diagrams())
				drawn += folio->conductors().size();
			QCOMPARE(drawn, 1);

			delete fresh;
		}
};

QET_APP_TEST_MAIN(tst_unreconnectedwires)

#include "tst_unreconnectedwires.moc"
