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
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "diagram.h"
#include "diagramevent/diagrameventaddelement.h"
#include "factory/elementfactory.h"
#include "projectcheck.h"
#include "projectcheck/checksettings.h"
#include "projectcheck/contactdirection.h"
#include "qetapp.h"
#include "qetapptest.h"
#include "qetgraphicsitem/element.h"
#include "qetproject.h"
#include "qetresult.h"
#include "ui/configpage/projectconfigpages.h"
#include "undocommand/linkelementcommand.h"
#include "undocommand/rotateselectioncommand.h"

#include <QCheckBox>
#include <QDomDocument>
#include <QKeyEvent>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QUuid>
#include <QUndoStack>
#include <QtTest>

/**
	IEC 61082-1, 7.4.4.4: a contact operates from left to right on a
	vertical line and from bottom to top on a horizontal one. A check
	(Contact direction, off until switched on) lists the contacts that
	operate the other way; a project setting (off by default) makes Space
	switch a contact being placed between the two IEC ways.
*/
class tst_contactdirection : public QObject
{
	Q_OBJECT

	using Kind = ProjectCheck::Kind;
	using Step = QPoint;

		/// A contact with its terminals above and below (vertical), or on
		/// its sides; a coil; a PLC channel
	static bool define(QETProject &project, const QString &name)
	{
		auto *collection = project.embeddedElementCollection();
		if (collection->exist(QStringLiteral("import/%1.elmt").arg(name))) return true;
		QString link = QStringLiteral("slave"), kind, terminals;
		const QString north_south = QStringLiteral(
			R"(<terminal x="0" y="-20" orientation="n" uuid="%1"/><terminal x="0" y="20" orientation="s" uuid="%2"/>)")
			.arg(QUuid::createUuid().toString(), QUuid::createUuid().toString());
		if (name == QLatin1String("contact")) {
			kind = QStringLiteral("<kindInformation name=\"type\">simple</kindInformation><kindInformation name=\"state\">NO</kindInformation>");
			terminals = north_south;
		} else if (name == QLatin1String("sideways")) {
			kind = QStringLiteral("<kindInformation name=\"type\">simple</kindInformation><kindInformation name=\"state\">NC</kindInformation>");
			terminals = QStringLiteral(
				R"(<terminal x="-20" y="0" orientation="w" uuid="%1"/><terminal x="20" y="0" orientation="e" uuid="%2"/>)")
				.arg(QUuid::createUuid().toString(), QUuid::createUuid().toString());
		} else if (name == QLatin1String("coil")) {
			link = QStringLiteral("master");
			kind = QStringLiteral("<kindInformation name=\"type\">coil</kindInformation>");
			terminals = north_south;
		} else if (name == QLatin1String("single")) {
				// One terminal: an input, not a contact
			kind = QStringLiteral("<kindInformation name=\"type\">simple</kindInformation><kindInformation name=\"state\">NO</kindInformation>");
			terminals = QStringLiteral(R"(<terminal x="0" y="-20" orientation="n" uuid="%1"/>)")
					.arg(QUuid::createUuid().toString());
		} else if (name == QLatin1String("stateless")) {
				// A slave whose file gives no state
			kind = QStringLiteral("<kindInformation name=\"type\">simple</kindInformation>");
			terminals = north_south;
		} else {
				// A PLC channel, even with a state NO
			kind = QStringLiteral("<kindInformation name=\"type\">plc</kindInformation><kindInformation name=\"state\">NO</kindInformation>");
			terminals = north_south;
		}
		QDomDocument definition;
		definition.setContent(QString(
			R"(<definition type="element" link_type="%1" uuid="%2" width="40" height="40" hotspot_x="20" hotspot_y="20">
<names><name lang="en">%3</name></names>
<kindInformations>%4</kindInformations>
<description><line x1="0" y1="-10" x2="5" y2="10"/>%5</description></definition>)")
			.arg(link, QUuid::createUuid().toString(), name, kind, terminals));
		return collection->addElementDefinition(QStringLiteral("import"), name,
												definition.documentElement());
	}

	static Element *place(Diagram *diagram, const QString &name, qreal rotation = 0,
						  bool mirror = false)
	{
		if (!define(*diagram->project(), name)) return nullptr;
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(name),
							 diagram->project()), nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setRotation(rotation);
		if (mirror) element->setHorizontalMirror(true);
		return element;
	}

private slots:
	void initTestCase() { QETApp::instance(); }

	void theWayAContactOperates()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		const Step right(1, 0), left(-1, 0), up(0, -1), down(0, 1);
		QCOMPARE(ContactDirection::operatesTo(place(diagram, QStringLiteral("contact"), 0)), right);
		QCOMPARE(ContactDirection::operatesTo(place(diagram, QStringLiteral("contact"), 90)), down);
		QCOMPARE(ContactDirection::operatesTo(place(diagram, QStringLiteral("contact"), 180)), left);
		QCOMPARE(ContactDirection::operatesTo(place(diagram, QStringLiteral("contact"), 270)), up);
			// A horizontal mirror swaps left and right before the turn
		QCOMPARE(ContactDirection::operatesTo(place(diagram, QStringLiteral("contact"), 90, true)), up);
		QCOMPARE(ContactDirection::operatesTo(place(diagram, QStringLiteral("contact"), 180, true)), right);
			// One drawn on its side operates upwards as it is
		QCOMPARE(ContactDirection::operatesTo(place(diagram, QStringLiteral("sideways"), 0)), up);
		QCOMPARE(ContactDirection::operatesTo(place(diagram, QStringLiteral("sideways"), 90)), right);
			// No contact
		QCOMPARE(ContactDirection::operatesTo(place(diagram, QStringLiteral("coil"), 90)), Step());
		QCOMPARE(ContactDirection::operatesTo(place(diagram, QStringLiteral("plc"), 90)), Step());
		QCOMPARE(ContactDirection::operatesTo(place(diagram, QStringLiteral("single"), 90)), Step());
		QCOMPARE(ContactDirection::operatesTo(place(diagram, QStringLiteral("stateless"), 90)), Step());
	}

	void wrongWaysAreMisplaced()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		QVERIFY(!ContactDirection::misplaced(place(diagram, QStringLiteral("contact"), 0)));
		QVERIFY(ContactDirection::misplaced(place(diagram, QStringLiteral("contact"), 90)));
		QVERIFY(ContactDirection::misplaced(place(diagram, QStringLiteral("contact"), 180)));
		QVERIFY(!ContactDirection::misplaced(place(diagram, QStringLiteral("contact"), 270)));
		QVERIFY(!ContactDirection::misplaced(place(diagram, QStringLiteral("contact"), 90, true)));
		QVERIFY(!ContactDirection::misplaced(place(diagram, QStringLiteral("coil"), 90)));
	}

		/// The IEC turns: vertical to horizontal upwards, and back
	void theIecTurns()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Element *contact = place(diagram, QStringLiteral("contact"));
		Element *sideways = place(diagram, QStringLiteral("sideways"));
		QVERIFY(contact && sideways);
		QCOMPARE(ContactDirection::nextIecRotation(contact, 0), 270.0);
		QCOMPARE(ContactDirection::nextIecRotation(contact, 270), 0.0);
		QCOMPARE(ContactDirection::nextIecRotation(contact, 90), 0.0);
		QCOMPARE(ContactDirection::nextIecRotation(sideways, 0), 90.0);
		QCOMPARE(ContactDirection::nextIecRotation(sideways, 90), 0.0);

			// A mirrored contact: the turn chosen is one the check accepts
		Element *mirrored = place(diagram, QStringLiteral("contact"), 0, true);
		QVERIFY(mirrored);
		for (qreal from : {0.0, 90.0, 180.0, 270.0}) {
			mirrored->setRotation(ContactDirection::nextIecRotation(mirrored, from));
			QVERIFY2(!ContactDirection::misplaced(mirrored),
					 qPrintable(QString::number(mirrored->rotation())));
		}
	}

		/// Space on a contact already placed, alone in the selection
	void spaceOnAPlacedContact()
	{
		for (bool iec : {false, true}) {
			QETProject project;
			project.setContactsIecWay(iec);
			Diagram *diagram = project.addNewDiagram();
			Element *contact = place(diagram, QStringLiteral("contact"));
			QVERIFY(contact);
			contact->setSelected(true);
			const qreal before = contact->rotation();
			diagram->undoStack().push(new RotateSelectionCommand(diagram, 90));
				// A quarter turn either way, never three
			QCOMPARE(qAbs(contact->rotation() - before), 90.0);
			QCOMPARE(QET::correctAngle(contact->rotation(), true), iec ? 270.0 : 90.0);
			QVERIFY(ContactDirection::misplaced(contact) != iec);
			diagram->undoStack().undo();
			QCOMPARE(QET::correctAngle(contact->rotation(), true), 0.0);
		}
	}

		/// Space while placing: a quarter clockwise as before, the IEC
		/// turns when the project asks for them
	void spaceWhilePlacing()
	{
		for (bool iec : {false, true}) {
			QETProject project;
			project.setContactsIecWay(iec);
			Diagram *diagram = project.addNewDiagram();
			QVERIFY(define(project, QStringLiteral("contact")));
			QVERIFY(define(project, QStringLiteral("coil")));
			QETApp::registerProject(&project);
			const auto registered = qScopeGuard([&project]() {QETApp::unregisterProject(&project);});
			for (const QString &name : {QStringLiteral("contact"), QStringLiteral("coil")}) {
				ElementsLocation location(QStringLiteral("embed://import/%1.elmt").arg(name), &project);
				auto *placing = new DiagramEventAddElement(location, diagram, {200, 200});
				diagram->setEventInterface(placing);
				QVERIFY(placing->pendingElement());
				QKeyEvent space(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
				placing->keyPressEvent(&space);
				const qreal turned = placing->pendingElement()->rotation();
				const bool contact = name == QLatin1String("contact");
				QCOMPARE(turned, iec && contact ? 270.0 : 90.0);
				placing->keyPressEvent(&space);
				QCOMPARE(QET::correctAngle(placing->pendingElement()->rotation(), true),
						 iec && contact ? 0.0 : 180.0);
				diagram->clearEventInterface();
			}
		}
	}

	void theSettingIsSaved_data()
	{
		QTest::addColumn<QString>("file");
		for (const char *ext : {"qet", "qetz", "qetdb"})
			QTest::newRow(ext) << QStringLiteral("contacts.") + QLatin1String(ext);
	}
	void theSettingIsSaved()
	{
		QFETCH(QString, file);
		QTemporaryDir dir;
		const QString path = dir.filePath(file);
		{
			QETProject project;
			project.addNewDiagram();
			QVERIFY(!project.contactsIecWay());
			QVERIFY(!project.toXml().toString().contains(QLatin1String("contact_direction")));
			project.setContactsIecWay(true);
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		QETProject again(path);
		QVERIFY(again.contactsIecWay());
		again.setContactsIecWay(false);
		QVERIFY(!again.toXml().toString().contains(QLatin1String("contact_direction")));
	}

	void theProjectPageHasTheTick()
	{
		QETProject project;
		project.addNewDiagram();
		ProjectMainConfigPage page(&project);
		auto *box = page.findChild<QCheckBox *>(QStringLiteral("contactsIecWay"));
		QVERIFY(box);
		QVERIFY(!box->isChecked());
		box->setChecked(true);
		page.applyProjectConf();
		QVERIFY(project.contactsIecWay());
	}

	void theCheck()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		QVERIFY(ProjectCheck::kinds().contains(Kind::ContactDirection));
		QVERIFY(ProjectCheck::offByDefault(Kind::ContactDirection));
		QVERIFY(!CheckSettings::ruleEnabled(&project, Kind::ContactDirection));
		Element *right = place(diagram, QStringLiteral("contact"), 0);
		Element *down = place(diagram, QStringLiteral("contact"), 90);
			// Linked to coil -K1: named by it
		Element *coil = place(diagram, QStringLiteral("coil"));
		QVERIFY(coil);
		DiagramContext info = coil->elementInformations();
		info.addValue(QStringLiteral("label"), QStringLiteral("-K1"));
		coil->setElementInformations(info);
		auto *link = new LinkElementCommand(down);
		link->setLink(coil);
		project.undoStack()->push(link);
		QCOMPARE(down->linkedElements().value(0), coil);
		Element *left = place(diagram, QStringLiteral("contact"), 180);
		Element *up = place(diagram, QStringLiteral("contact"), 270);
		place(diagram, QStringLiteral("coil"), 90);
		QVERIFY(right && down && left && up);
		const auto result = ProjectCheck::run(&project, Kind::ContactDirection);
		QCOMPARE(result.findings.size(), 2);
		QStringList texts;
		QList<QGraphicsObject *> items;
		for (const auto &finding : result.findings) {
			texts << finding.text;
			items << finding.places.first().item.data();
		}
		QVERIFY(items.contains(down) && items.contains(left));
		texts.sort();
		QCOMPARE(texts, QStringList({
			QStringLiteral("-K1: contact operating downwards on a horizontal line"),
			QStringLiteral("contact: contact operating from right to left on a vertical line")}));
	}
};

QET_APP_TEST_MAIN(tst_contactdirection)
#include "tst_contactdirection.moc"
