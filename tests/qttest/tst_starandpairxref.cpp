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
#include "diagram.h"
#include "diagramcontext.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/reportelement.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "qetresult.h"
#include "undocommand/reportstarcommand.h"

#include <QDomDocument>
#include <QTemporaryDir>
#include <QUndoStack>

/**
	Cross-references as EPLAN draws them: a star folio report is linked
	to every free report of the other kind with its name on the other
	folios, not only to one. It is kept in the project file as an
	attribute an element without it never writes, so older projects
	load and save as before.
*/
class tst_starandpairxref : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

	/// Two free reports going to the next folio on folio One and one
	/// coming from the previous folio on folio Two
	static QString reportsFixture()
	{
		return QFINDTESTDATA("fixtures/free_reports.qet");
	}

	static Element *byUuid(QETProject &project, const QString &uuid)
	{
		const QUuid id(uuid);
		for (Diagram *diagram : project.diagrams())
			for (Element *element : diagram->elements())
				if (element->uuid() == id)
					return element;
		return nullptr;
	}

	static void setLabel(Element *element, const QString &label)
	{
		DiagramContext infos = element->elementInformations();
		infos.addValue(QStringLiteral("label"), label);
		element->setElementInformations(infos);
	}

	static ReportElement *coming(QETProject &project)
	{
		return dynamic_cast<ReportElement *>(byUuid(
				project, QStringLiteral("{f85d9f0e-0068-460e-a241-8da7ef1ae4e9}")));
	}

	static Element *goingA(QETProject &project)
	{
		return byUuid(project, QStringLiteral("{139e1748-290b-4bfa-aa31-2d092f4aeb14}"));
	}

	static Element *goingB(QETProject &project)
	{
		return byUuid(project, QStringLiteral("{2b833a53-8066-433a-b1a1-93997bfdfaf5}"));
	}

	/// Give the three reports of the reports fixture one name and make
	/// the report on folio Two a star
	static ReportElement *makeStar(QETProject &project)
	{
		ReportElement *star = coming(project);
		Element *a = goingA(project), *b = goingB(project);
		if (!star || !a || !b) return nullptr;
		setLabel(star, QStringLiteral("24V"));
		setLabel(a, QStringLiteral("24V"));
		setLabel(b, QStringLiteral("24V"));
		QUndoCommand *command = ReportStar::command(star, true);
		if (!command) return nullptr;
		project.undoStack()->push(command);
		return star;
	}

	private slots:
		/// An element read from a project without the new attributes is
		/// neither a star nor a pair cross-reference, and writes neither
		void oldProjectsStayUnchanged()
		{
			QETProject project(reportsFixture());
			QCOMPARE(project.state(), QETProject::Ok);
			QDomDocument document;
			QHash<Terminal *, int> terminals;
			for (Diagram *diagram : project.diagrams())
				for (Element *element : diagram->elements()) {
					QVERIFY(!element->isReportStar());
					const QDomElement xml = element->toXml(document, terminals);
					QVERIFY(!xml.hasAttribute(QStringLiteral("reportStar")));
				}
		}

		/// A star takes every free report of its name on the other
		/// folios, in one undo step
		void starLinksEveryReportOfItsName()
		{
			QETProject project(reportsFixture());
			ReportElement *star = makeStar(project);
			QVERIFY(star);
			QVERIFY(star->isReportStar());
			QCOMPARE(star->linkedElements().size(), 2);
			QVERIFY(star->linkedElements().contains(goingA(project)));
			QVERIFY(star->linkedElements().contains(goingB(project)));
			QCOMPARE(goingA(project)->linkedElements(),
					 QList<Element *>() << star);
			QCOMPARE(goingB(project)->linkedElements(),
					 QList<Element *>() << star);

			project.undoStack()->undo();
			QVERIFY(!star->isReportStar());
			QVERIFY(star->isFree());
			QVERIFY(goingA(project)->isFree());
			QVERIFY(goingB(project)->isFree());

			project.undoStack()->redo();
			QVERIFY(star->isReportStar());
			QCOMPARE(star->linkedElements().size(), 2);
		}

		/// A report that stops being a star keeps its first link only
		void starOffKeepsOneLink()
		{
			QETProject project(reportsFixture());
			ReportElement *star = makeStar(project);
			QVERIFY(star);
			QUndoCommand *command = ReportStar::command(star, false);
			QVERIFY(command);
			project.undoStack()->push(command);
			QVERIFY(!star->isReportStar());
			QCOMPARE(star->linkedElements().size(), 1);
			project.undoStack()->undo();
			QVERIFY(star->isReportStar());
			QCOMPARE(star->linkedElements().size(), 2);
		}

		/// A report with a name no report of the other kind has is
		/// made a star with nothing linked to it
		void starWithoutNameTakesNothing()
		{
			QETProject project(reportsFixture());
			ReportElement *star = coming(project);
			QVERIFY(star);
			QVERIFY(project.starReportCandidates(star).isEmpty());
		}

		/// The star and its links are kept with the project
		void starSurvivesSaveAndLoad()
		{
			const QString path = m_dir.filePath(QStringLiteral("star.qet"));
			{
				QETProject project(reportsFixture());
				QVERIFY(makeStar(project));
				project.setFilePath(path);
				QVERIFY(project.write().isOk());
			}
			QETProject project(path);
			QCOMPARE(project.state(), QETProject::Ok);
			ReportElement *star = coming(project);
			QVERIFY(star);
			QVERIFY(star->isReportStar());
			QCOMPARE(star->linkedElements().size(), 2);
			QVERIFY(!goingA(project)->isReportStar());
		}
};

QET_APP_TEST_MAIN(tst_starandpairxref)
#include "tst_starandpairxref.moc"
