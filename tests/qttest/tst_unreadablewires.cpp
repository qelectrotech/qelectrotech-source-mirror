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
	A wire whose ends cannot be read is kept as it was read (F128), with no
	uuid given to it (Diagram::fromXml() takes the as_read path, which never
	derives one). Two such wires in one folio therefore carry the same --
	null -- uuid: naming them by uuid would let only one of them be taken,
	and the other would be written back with the folio.
*/
#include "qetapptest.h"

#include "diagram.h"
#include "qetproject.h"
#include "undocommand/removeunreconnectedwirescommand.h"

#include <QUndoStack>

class tst_unreadablewires : public QObject
{
	Q_OBJECT

	private:
		QETProject *m_project = nullptr;

		///how many wires the folios of @p project keep
		static int keptCount(QETProject *project)
		{
			int count = 0;
			for (Diagram *folio : project->diagrams())
				count += folio->keptWireCount();
			return count;
		}

	private slots:
		void init()
		{
			const QString fixture = QFINDTESTDATA("fixtures/unreadable_wires.qet");
			QVERIFY2(!fixture.isEmpty(), "fixture project not found");
			m_project = new QETProject(fixture);
			QCOMPARE(m_project->state(), QETProject::Ok);
		}

		void cleanup()
		{
			delete m_project;
			m_project = nullptr;
		}

		///Both unreadable wires are kept: the folio holds two wires, and
		///neither of them can be named by a uuid
		void bothUnreadableWiresAreKept()
		{
			QCOMPARE(keptCount(m_project), 2);
		}

		///The command takes every wire a folio keeps, however many of them
		///share a uuid -- or have none -- so that none is written back
		void theCommandTakesBoth()
		{
			QCOMPARE(keptCount(m_project), 2);

			RemoveUnreconnectedWiresCommand command(m_project);
			command.redo();

			QCOMPARE(keptCount(m_project), 0);
		}

		///Undo gives back every wire the command took, both of them
		void undoingGivesBothBack()
		{
			QCOMPARE(keptCount(m_project), 2);

			RemoveUnreconnectedWiresCommand command(m_project);
			command.redo();
			QCOMPARE(keptCount(m_project), 0);

			command.undo();
			QCOMPARE(keptCount(m_project), 2);
		}

		///What the folio reports of what it could not load: the wires whose
		///ends cannot be read join nothing at all, so they are kept without
		///being listed among the wires that would join again -- the report
		///names those whose terminal is merely not in the definition
		void theReportLeavesThemOut()
		{
			int reported = 0;
			for (Diagram *folio : m_project->diagrams())
				reported += folio->wiresNotReconnected().size();
			QCOMPARE(reported, 0);
		}
};

QET_APP_TEST_MAIN(tst_unreadablewires)

#include "tst_unreadablewires.moc"
