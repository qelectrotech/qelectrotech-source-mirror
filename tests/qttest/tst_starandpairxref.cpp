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
#include "properties/xrefproperties.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/reportelement.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "qetresult.h"
#include "undocommand/linkelementcommand.h"
#include "undocommand/pairrepresentation.h"
#include "undocommand/reportstarcommand.h"

#include <QDomDocument>
#include <QGraphicsTextItem>
#include <QTemporaryDir>
#include <QUndoStack>
#include <QUuid>

/**
	Cross-references as EPLAN draws them:
	- a star folio report is linked to every free report of the other
	  kind with its name on the other folios, not only to one;
	- a pair cross-reference is a contact drawn once more on another
	  place, linked to the same master but left out of its contact
	  mirror, and pointing at the contact it shows.
	Both are kept in the project file as attributes an element without
	them never writes, so older projects load and save as before.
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

	/// A coil and a contact on one folio, the contact linked to the coil
	static QString coilFixture()
	{
		return QFINDTESTDATA("fixtures/coil_contact_wired.qet");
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
					QVERIFY(!element->isPairRepresentation());
					const QDomElement xml = element->toXml(document, terminals);
					QVERIFY(!xml.hasAttribute(QStringLiteral("reportStar")));
					QVERIFY(!xml.hasAttribute(QStringLiteral("pairOf")));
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

		/// A pair cross-reference is linked to the master of the contact
		/// it shows, but left out of the master's linked elements; the
		/// two point at each other, and it is one undo step
		void pairRepresentationOfAContact()
		{
			QETProject project(coilFixture());
			QCOMPARE(project.state(), QETProject::Ok);
			Element *coil = byUuid(project, QStringLiteral("{ee860e7c-eaf3-404a-9c71-5ae4b296bdde}"));
			Element *contact = byUuid(project, QStringLiteral("{8f8831dc-ebbe-48e0-8916-c014c9dd31eb}"));
			QVERIFY(coil && contact);
			auto *link = new LinkElementCommand(contact);
			link->setLink(coil);
			project.undoStack()->push(link);
			QCOMPARE(PairRepresentation::masterOf(contact), coil);

			QString problem;
			Element *rep = PairRepresentation::create(
					contact, contact->diagram(), QPointF(600, 200), &problem);
			QVERIFY2(rep, qPrintable(problem));
			QVERIFY(rep->isPairRepresentation());
			QCOMPARE(rep->pairOf(), contact->uuid());
			QCOMPARE(PairRepresentation::realOf(rep), contact);
			QCOMPARE(PairRepresentation::representationsOf(contact),
					 QList<Element *>() << rep);
			QCOMPARE(PairRepresentation::masterOf(rep), coil);
			QCOMPARE(coil->linkedElements(), QList<Element *>() << contact);

			project.undoStack()->undo();
			QVERIFY(PairRepresentation::representationsOf(contact).isEmpty());
			QCOMPARE(coil->linkedElements(), QList<Element *>() << contact);
		}

		/// A coil or a contact without a master cannot get a pair
		/// cross-reference
		void pairNeedsALinkedContact()
		{
			QETProject project(coilFixture());
			Element *coil = byUuid(project, QStringLiteral("{ee860e7c-eaf3-404a-9c71-5ae4b296bdde}"));
			Element *contact = byUuid(project, QStringLiteral("{8f8831dc-ebbe-48e0-8916-c014c9dd31eb}"));
			QVERIFY(coil && contact);
			QString problem;
			QVERIFY(!PairRepresentation::create(coil, coil->diagram(),
												QPointF(600, 200), &problem));
			QVERIFY(!problem.isEmpty());
			problem.clear();
			auto *unlink = new LinkElementCommand(contact);
			unlink->unlinkAll();
			project.undoStack()->push(unlink);
			QVERIFY(contact->isFree());
			QVERIFY(!PairRepresentation::create(contact, contact->diagram(),
												QPointF(600, 200), &problem));
			QVERIFY(!problem.isEmpty());
		}

		/// The pair cross-reference is kept with the project
		void pairSurvivesSaveAndLoad()
		{
			const QString path = m_dir.filePath(QStringLiteral("pair.qet"));
			QUuid rep_uuid;
			{
				QETProject project(coilFixture());
				Element *coil = byUuid(project, QStringLiteral("{ee860e7c-eaf3-404a-9c71-5ae4b296bdde}"));
				Element *contact = byUuid(project, QStringLiteral("{8f8831dc-ebbe-48e0-8916-c014c9dd31eb}"));
				QVERIFY(coil && contact);
				auto *link = new LinkElementCommand(contact);
				link->setLink(coil);
				project.undoStack()->push(link);
					//In contact group 1 of the coil: the copy is put in it too
				coil->setGroupIndexForElement(contact, 1);
				Element *rep = PairRepresentation::create(
						contact, contact->diagram(), QPointF(600, 200));
				QVERIFY(rep);
				QCOMPARE(coil->groupIndexForElement(rep), 1);
				rep_uuid = rep->uuid();
				project.setFilePath(path);
				QVERIFY(project.write().isOk());
			}
			QETProject project(path);
			QCOMPARE(project.state(), QETProject::Ok);
			Element *coil = byUuid(project, QStringLiteral("{ee860e7c-eaf3-404a-9c71-5ae4b296bdde}"));
			Element *contact = byUuid(project, QStringLiteral("{8f8831dc-ebbe-48e0-8916-c014c9dd31eb}"));
			Element *rep = byUuid(project, rep_uuid.toString());
			QVERIFY(coil && contact && rep);
			QCOMPARE(PairRepresentation::realOf(rep), contact);
			QCOMPARE(coil->linkedElements(), QList<Element *>() << contact);
				//The copy keeps its contact group, and with it the terminal
				//names of the contact
			QCOMPARE(coil->groupIndexForElement(contact), 1);
			QCOMPARE(coil->groupIndexForElement(rep), 1);
			QStringList real_names, rep_names;
			for (Terminal *terminal : contact->terminals()) real_names << terminal->name();
			for (Terminal *terminal : rep->terminals()) rep_names << terminal->name();
			QCOMPARE(rep_names, real_names);
		}

		/// A pair cross-reference whose real contact is gone can be made
		/// an ordinary contact again, one undo step
		void orphanPairBecomesAContact()
		{
			QETProject project(coilFixture());
			Element *coil = byUuid(project, QStringLiteral("{ee860e7c-eaf3-404a-9c71-5ae4b296bdde}"));
			Element *contact = byUuid(project, QStringLiteral("{8f8831dc-ebbe-48e0-8916-c014c9dd31eb}"));
			QVERIFY(coil && contact);
			auto *link = new LinkElementCommand(contact);
			link->setLink(coil);
			project.undoStack()->push(link);
			Element *rep = PairRepresentation::create(
					contact, contact->diagram(), QPointF(600, 200));
			QVERIFY(rep);
			QVERIFY(!PairRepresentation::release(rep));
				//Its real contact gone: it names one the project has not
			const QString gone = QUuid::createUuid().toString();
			rep->setPairOfText(gone);
			QVERIFY(!PairRepresentation::realOf(rep));
			QUndoCommand *undo = PairRepresentation::release(rep);
			QVERIFY(undo);
			project.undoStack()->push(undo);
			QVERIFY(!rep->isPairRepresentation());
			QVERIFY(coil->linkedElements().contains(rep));
			project.undoStack()->undo();
			QCOMPARE(rep->pairOfText(), gone);
			QVERIFY(!coil->linkedElements().contains(rep));
		}

		/// A pair cross-reference is a drawing only: no wire goes to it
		void pairTakesNoWire()
		{
			QETProject project(coilFixture());
			Element *coil = byUuid(project, QStringLiteral("{ee860e7c-eaf3-404a-9c71-5ae4b296bdde}"));
			Element *contact = byUuid(project, QStringLiteral("{8f8831dc-ebbe-48e0-8916-c014c9dd31eb}"));
			QVERIFY(coil && contact);
			auto *link = new LinkElementCommand(contact);
			link->setLink(coil);
			project.undoStack()->push(link);
			Element *rep = PairRepresentation::create(
					contact, contact->diagram(), QPointF(600, 200));
			QVERIFY(rep && !rep->terminals().isEmpty() && !coil->terminals().isEmpty());
			Terminal *coil_terminal = coil->terminals().first();
			QVERIFY(!rep->terminals().first()->canBeLinkedTo(coil_terminal));
			QVERIFY(!coil_terminal->canBeLinkedTo(rep->terminals().first()));
		}

		/// With the IEC labels (%sf), a pair cross-reference on the folio
		/// of its contact leaves the folio out, as every other cross
		/// reference does
		void pairOnTheSameFolioLeavesTheFolioOut()
		{
			QETProject project(coilFixture());
			QHash<QString, XRefProperties> xrefs = project.defaultXRefProperties();
			for (auto it = xrefs.begin(); it != xrefs.end(); ++it)
				it.value().setSlaveLabel(XRefProperties::iecSlaveLabel());
			project.setDefaultXRefProperties(xrefs);
			Element *coil = byUuid(project, QStringLiteral("{ee860e7c-eaf3-404a-9c71-5ae4b296bdde}"));
			Element *contact = byUuid(project, QStringLiteral("{8f8831dc-ebbe-48e0-8916-c014c9dd31eb}"));
			QVERIFY(coil && contact);
			auto *link = new LinkElementCommand(contact);
			link->setLink(coil);
			project.undoStack()->push(link);
			Element *rep = PairRepresentation::create(
					contact, contact->diagram(), QPointF(600, 200));
			QVERIFY(rep);
				//The cross reference is drawn under the label of the
				//contact, as a text item of its own
			QStringList texts;
			QList<QGraphicsItem *> pending = rep->childItems();
			while (!pending.isEmpty()) {
				QGraphicsItem *item = pending.takeFirst();
				if (auto *text = dynamic_cast<QGraphicsTextItem *>(item))
					texts << text->toPlainText();
				pending << item->childItems();
			}
			texts << rep->elementInformations().value(QStringLiteral("xref")).toString();
			const QString all = texts.join(QLatin1Char('|'));
			QVERIFY2(all.contains(QStringLiteral("(/.")), qPrintable(all));
			QVERIFY2(!all.contains(QStringLiteral("(/1.")), qPrintable(all));
		}
};

QET_APP_TEST_MAIN(tst_starandpairxref)
#include "tst_starandpairxref.moc"
