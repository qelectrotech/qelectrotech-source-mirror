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
#include "NameList/nameslist.h"
#include "autoNum/numerotationcontext.h"
#include "cable/cable.h"
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "projectcheck.h"
#include "projectcheck/checkfixes.h"
#include "projectcheck/checksettings.h"
#include "projectcheck/circuitcheck.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "ui/checkpaneldockwidget.h"

#include <QDomDocument>
#include <QLabel>
#include <QTreeWidget>
#include <QUndoStack>
#include <QtTest>

/**
	The checks of the Check panel that read the schematic as a circuit
	(CircuitCheck) and the panel's own checks of links and labels, with
	their corrections (CheckFixes): interlocks of reversing contactors,
	a self-holding with no off contact, wires too thin for their
	protection, a socket-outlet with no RCD, a contact with no coil.
*/
class tst_circuitcheck : public QObject
{
	Q_OBJECT

	int m_position = 0;

		/// A symbol import/<file>.elmt of @p link_type with the
		/// kindInformations @p kind and the terminals @p pins
	static bool define(QETProject *project, const QString &file, const QString &name,
					   const QString &link_type, const QString &kind,
					   const QStringList &pins)
	{
		auto *collection = project->embeddedElementCollection();
		if (collection->exist(QStringLiteral("import/") + file + QStringLiteral(".elmt")))
			return true;
		QString terminals;
		for (int i = 0 ; i < pins.size() ; ++i)
			terminals += QStringLiteral("<terminal x=\"%1\" y=\"%2\" orientation=\"%3\" "
										"name=\"%4\" uuid=\"%5\"/>")
					.arg(10 * (i / 2)).arg(i % 2 ? 20 : -20)
					.arg(i % 2 ? QStringLiteral("s") : QStringLiteral("n"))
					.arg(pins.at(i), QUuid::createUuid().toString());
		QDomDocument definition;
		if (!definition.setContent(QString(
				R"(<definition type="element" link_type="%1" uuid="%2" width="60" height="60" hotspot_x="10" hotspot_y="30">
<names><name lang="en">%3</name></names>
<kindInformations>%4</kindInformations>
<description><line x1="0" y1="-10" x2="0" y2="10"/>%5</description></definition>)")
				.arg(link_type, QUuid::createUuid().toString(), name, kind, terminals)))
			return false;
		return collection->addElementDefinition(QStringLiteral("import"), file,
												definition.documentElement());
	}

	static QString info(const QString &name, const QString &value)
	{
		return QStringLiteral("<kindInformation name=\"%1\">%2</kindInformation>").arg(name, value);
	}

		/// The symbols of the tests: a coil, a main contact, auxiliary
		/// contacts, push-buttons, a protective device, a socket-outlet, a
		/// source, a PLC channel and the two folio reports
	static bool defineAll(QETProject *project)
	{
		return define(project, QStringLiteral("coil"), QStringLiteral("Coil"), QStringLiteral("master"),
					  info(QStringLiteral("type"), QStringLiteral("coil")), {QStringLiteral("A1"), QStringLiteral("A2")})
			&& define(project, QStringLiteral("main"), QStringLiteral("Main contact"), QStringLiteral("slave"),
					  info(QStringLiteral("type"), QStringLiteral("power")) + info(QStringLiteral("state"), QStringLiteral("NO")),
					  {QStringLiteral("1"), QStringLiteral("2")})
			&& define(project, QStringLiteral("no"), QStringLiteral("NO contact"), QStringLiteral("slave"),
					  info(QStringLiteral("type"), QStringLiteral("simple")) + info(QStringLiteral("state"), QStringLiteral("NO")),
					  {QStringLiteral("13"), QStringLiteral("14")})
			&& define(project, QStringLiteral("nc"), QStringLiteral("NC contact"), QStringLiteral("slave"),
					  info(QStringLiteral("type"), QStringLiteral("simple")) + info(QStringLiteral("state"), QStringLiteral("NC")),
					  {QStringLiteral("21"), QStringLiteral("22")})
			&& define(project, QStringLiteral("button_no"), QStringLiteral("Push-button"), QStringLiteral("simple"),
					  QString(), {QStringLiteral("13"), QStringLiteral("14")})
			&& define(project, QStringLiteral("button_nc"), QStringLiteral("Push-button"), QStringLiteral("simple"),
					  QString(), {QStringLiteral("11"), QStringLiteral("12")})
			&& define(project, QStringLiteral("breaker"), QStringLiteral("Circuit-breaker"), QStringLiteral("master"),
					  info(QStringLiteral("type"), QStringLiteral("protection")),
					  {QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3"), QStringLiteral("4")})
			&& define(project, QStringLiteral("socket"), QStringLiteral("Socket-outlet"), QStringLiteral("simple"),
					  QString(), {QStringLiteral("L"), QStringLiteral("N")})
			&& define(project, QStringLiteral("source"), QStringLiteral("Single-phase source"), QStringLiteral("simple"),
					  QString(), {QStringLiteral("L"), QStringLiteral("N")})
			&& define(project, QStringLiteral("channel"), QStringLiteral("PLC input"), QStringLiteral("slave"),
					  info(QStringLiteral("type"), QStringLiteral("plc")), {QStringLiteral("1"), QStringLiteral("2")})
			&& define(project, QStringLiteral("next"), QStringLiteral("Folio report"), QStringLiteral("next_report"),
					  QString(), {QStringLiteral("1")})
			&& define(project, QStringLiteral("previous"), QStringLiteral("Folio report"), QStringLiteral("previous_report"),
					  QString(), {QStringLiteral("1")});
	}

	Element *place(Diagram *diagram, const QString &file, const QString &label,
				   const QString &designation = QString())
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/") + file + QStringLiteral(".elmt"),
							 diagram->project()),
			nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		const int position = m_position++;
		element->setPos(100 + 100 * (position % 10), 150 + 120 * (position / 10));
		auto info = element->elementInformations();
		info.remove(QStringLiteral("formula"));
		info.addValue(QStringLiteral("label"), label);
		if (!designation.isEmpty()) info.addValue(QStringLiteral("designation"), designation);
		element->setElementInformations(info);
		return element;
	}

	static Terminal *pin(Element *element, const QString &name)
	{
		for (Terminal *terminal : element->terminals())
			if (terminal->name() == name) return terminal;
		return nullptr;
	}

		/// A wire from @p a to @p b, with the function @p function and the
		/// cross-section @p section
	static Conductor *wire(Terminal *a, Terminal *b, const QString &function = QString(),
						   const QString &section = QString())
	{
		if (!a || !b) return nullptr;
		auto *conductor = new Conductor(a, b);
		a->diagram()->addItem(conductor);
		ConductorProperties properties = conductor->properties();
		properties.m_function = function;
		properties.m_wire_section = section;
		conductor->setProperties(properties);
		return conductor;
	}

		/// A reversing pair: K1 and K2 whose main contacts join the two
		/// poles of Q1 when both are closed, each pulled in by a button.
		/// @p interlock 0 none, 1 K2 waits for K1 only, 2 each for the other
	bool reversing(Diagram *diagram, int interlock, Element **k1, Element **k2)
	{
		Element *q1 = place(diagram, QStringLiteral("breaker"), QStringLiteral("-Q1"));
		*k1 = place(diagram, QStringLiteral("coil"), QStringLiteral("-K1"));
		*k2 = place(diagram, QStringLiteral("coil"), QStringLiteral("-K2"));
		Element *m1 = place(diagram, QStringLiteral("main"), QStringLiteral("-K1"));
		Element *m2 = place(diagram, QStringLiteral("main"), QStringLiteral("-K2"));
		Element *s1 = place(diagram, QStringLiteral("button_no"), QStringLiteral("-S1"));
		Element *s2 = place(diagram, QStringLiteral("button_no"), QStringLiteral("-S2"));
		Element *motor = place(diagram, QStringLiteral("socket"), QStringLiteral("-M1"));
		if (!q1 || !*k1 || !*k2 || !m1 || !m2 || !s1 || !s2 || !motor) return false;
		m1->linkToElement(*k1);
		m2->linkToElement(*k2);
			// power: Q1.2 -> K1 -> M1.L <- K2 <- Q1.4
		wire(pin(q1, QStringLiteral("2")), pin(m1, QStringLiteral("1")));
		wire(pin(q1, QStringLiteral("4")), pin(m2, QStringLiteral("1")));
		wire(pin(m1, QStringLiteral("2")), pin(motor, QStringLiteral("L")));
		wire(pin(m2, QStringLiteral("2")), pin(motor, QStringLiteral("L")));
			// control: L+ -> S1 -> [K2 NC] -> K1 -> M
		wire(pin(s1, QStringLiteral("13")), pin(s2, QStringLiteral("13")), QStringLiteral("L+"));
		wire(pin(*k1, QStringLiteral("A2")), pin(*k2, QStringLiteral("A2")), QStringLiteral("M"));
		const auto path = [&](Element *button, Element *coil, Element *other, bool lock) {
			if (!lock) {
				wire(pin(button, QStringLiteral("14")), pin(coil, QStringLiteral("A1")));
				return;
			}
			Element *nc = place(diagram, QStringLiteral("nc"), other->elementInformations()
								.value(QStringLiteral("label")).toString());
			nc->linkToElement(other);
			wire(pin(button, QStringLiteral("14")), pin(nc, QStringLiteral("21")));
			wire(pin(nc, QStringLiteral("22")), pin(coil, QStringLiteral("A1")));
		};
		path(s1, *k1, *k2, interlock >= 2);
		path(s2, *k2, *k1, interlock >= 1);
		return true;
	}

	static QStringList texts(const ProjectCheck::Result &result)
	{
		QStringList list;
		for (const auto &finding : result.findings) list << finding.text;
		return list;
	}

	private slots:
		void initTestCase()
		{
			QLocale::setDefault(QLocale::c());
		}

		/// Contactors whose main contacts short-circuit the supply are
		/// listed when they can pull in together, when only one waits for
		/// the other, and not when each has a NC contact of the other
		void interlocks_data()
		{
			QTest::addColumn<int>("interlock");
			QTest::addColumn<QString>("expected");
			QTest::newRow("none") << 0 << QStringLiteral("can pull in at the same time");
			QTest::newRow("one way") << 1 << QStringLiteral("in one direction only");
			QTest::newRow("both ways") << 2 << QString();
		}
		void interlocks()
		{
			QFETCH(int, interlock);
			QFETCH(QString, expected);
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *diagram = project.addNewDiagram();
			Element *k1 = nullptr, *k2 = nullptr;
			QVERIFY(reversing(diagram, interlock, &k1, &k2));
			const auto result = ProjectCheck::run(&project, ProjectCheck::Kind::ControlCircuit);
			QCOMPARE(result.kind, ProjectCheck::Kind::ControlCircuit);
			const QStringList found = texts(result);
			if (expected.isEmpty()) {
				QVERIFY2(found.isEmpty(), qPrintable(found.join(QLatin1Char('\n'))));
				return;
			}
			QCOMPARE(found.size(), 1);
			QVERIFY2(found.first().contains(expected), qPrintable(found.first()));
			QVERIFY(found.first().contains(QStringLiteral("-K1")));
			QVERIFY(found.first().contains(QStringLiteral("-K2")));
			QCOMPARE(result.findings.first().places.size(), 2);
		}

		/// A coil held by its own NO contact with nothing to switch it
		/// off is listed; a NC stop button in the path takes the finding
		void selfHolding_data()
		{
			QTest::addColumn<bool>("stop");
			QTest::newRow("no stop") << false;
			QTest::newRow("stop button") << true;
		}
		void selfHolding()
		{
			QFETCH(bool, stop);
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *diagram = project.addNewDiagram();
			Element *k1 = place(diagram, QStringLiteral("coil"), QStringLiteral("-K3"));
			Element *k2 = place(diagram, QStringLiteral("coil"), QStringLiteral("-K4"));
			Element *hold = place(diagram, QStringLiteral("no"), QStringLiteral("-K3"));
			Element *start = place(diagram, QStringLiteral("button_no"), QStringLiteral("-S3"));
			Element *other = place(diagram, QStringLiteral("button_no"), QStringLiteral("-S5"));
			QVERIFY(k1 && k2 && hold && start && other);
			hold->linkToElement(k1);
			wire(pin(k1, QStringLiteral("A2")), pin(k2, QStringLiteral("A2")), QStringLiteral("M"));
			wire(pin(other, QStringLiteral("14")), pin(k2, QStringLiteral("A1")));
			Terminal *feed = pin(other, QStringLiteral("13"));
			if (stop) {
				Element *off = place(diagram, QStringLiteral("button_nc"), QStringLiteral("-S4"));
				QVERIFY(off);
				wire(feed, pin(off, QStringLiteral("11")), QStringLiteral("L+"));
				feed = pin(off, QStringLiteral("12"));
				wire(feed, pin(start, QStringLiteral("13")));
			} else {
				wire(feed, pin(start, QStringLiteral("13")), QStringLiteral("L+"));
			}
			wire(pin(start, QStringLiteral("13")), pin(hold, QStringLiteral("13")));
			wire(pin(start, QStringLiteral("14")), pin(k1, QStringLiteral("A1")));
			wire(pin(hold, QStringLiteral("14")), pin(k1, QStringLiteral("A1")));

			const QStringList found = texts(
				ProjectCheck::run(&project, ProjectCheck::Kind::ControlCircuit));
			if (stop) {
				QVERIFY2(found.isEmpty(), qPrintable(found.join(QLatin1Char('\n'))));
			} else {
				QCOMPARE(found.size(), 1);
				QVERIFY2(found.first().contains(QStringLiteral("-K3 holds itself")),
						 qPrintable(found.first()));
			}
		}

		/// Two signal lines drawn by hand to the two terminals
		/// of an interlock do not bridge it: they carry no potential
		void aSignalLineJoinsNoPotential()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *diagram = project.addNewDiagram();
			Element *k1 = nullptr, *k2 = nullptr;
			QVERIFY(reversing(diagram, 2, &k1, &k2));
			QVERIFY(texts(ProjectCheck::run(&project, ProjectCheck::Kind::ControlCircuit)).isEmpty());

			QDomDocument definition;
			QVERIFY(definition.setContent(QString(
				R"(<definition type="element" link_type="simple" uuid="%1" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Instrument</name></names>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" name="S" medium="signal" uuid="%2"/></description></definition>)")
					.arg(QUuid::createUuid().toString(), QUuid::createUuid().toString())));
			QVERIFY(project.embeddedElementCollection()->addElementDefinition(
					QStringLiteral("import"), QStringLiteral("instrument"), definition.documentElement()));
			Element *instrument = place(diagram, QStringLiteral("instrument"), QStringLiteral("LT1"));
			QVERIFY(instrument);

			int bridged = 0;
			const QList<Element *> elements = diagram->elements();
			for (Element *element : elements) {
				if (!pin(element, QStringLiteral("21"))) continue;
				for (const QString &name : {QStringLiteral("21"), QStringLiteral("22")}) {
					Conductor *line = wire(pin(instrument, QStringLiteral("S")), pin(element, name));
					QVERIFY(line);
					QCOMPARE(line->medium(), TerminalData::Signal);
				}
				++bridged;
			}
			QCOMPARE(bridged, 2);
			const QStringList found = texts(ProjectCheck::run(&project, ProjectCheck::Kind::ControlCircuit));
			QVERIFY2(found.isEmpty(), qPrintable(found.join(QLatin1Char('\n'))));
		}

		/// No rail named and no protective device: nothing is assumed, the
		/// note says what was not checked
		void noSupplyIsANote()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *diagram = project.addNewDiagram();
			Element *k1 = place(diagram, QStringLiteral("coil"), QStringLiteral("-K1"));
			Element *k2 = place(diagram, QStringLiteral("coil"), QStringLiteral("-K2"));
			Element *contact = place(diagram, QStringLiteral("no"), QStringLiteral("-K1"));
			QVERIFY(k1 && k2 && contact);
			contact->linkToElement(k1);
			wire(pin(contact, QStringLiteral("14")), pin(k2, QStringLiteral("A1")));
			wire(pin(k1, QStringLiteral("A1")), pin(k2, QStringLiteral("A2")));
			const auto result = ProjectCheck::run(&project, ProjectCheck::Kind::ControlCircuit);
			QVERIFY(result.findings.isEmpty());
			QVERIFY2(!result.note.isEmpty(), "the note says what was not checked");
			QCOMPARE(result.unchecked, QStringList{result.note});
		}

		/// Iz of IEC 60364-5-52 B.52.4 (B1, PVC, three loaded) at 40 °C
		void capacity()
		{
			QCOMPARE(CircuitCheck::capacityOf(1.5), 15.5 * 0.87);
			QCOMPARE(CircuitCheck::capacityOf(2.5), 21 * 0.87);
			QCOMPARE(CircuitCheck::capacityOf(3), 21 * 0.87);
			QCOMPARE(CircuitCheck::capacityOf(120), 239 * 0.87);
			QCOMPARE(CircuitCheck::capacityOf(1), 0.0);
			QCOMPARE(CircuitCheck::capacityOf(150), 0.0);
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("1,5")), 1.5);
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("3x2.5 mm²")), 2.5);
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("3G1,5")), 1.5);
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("H07RN-F 5 g 2.5 mm²")), 2.5);
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("16 mm² grey")), 16.0);
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("3X1,5")), 1.5);
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("3×1,5")), 1.5);
				//A word after the section is no separator, whatever its letters
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("4G1,5 OLFLEX")), 1.5);
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("4x1,5 OLFLEX")), 1.5);
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("2,5 XLPE")), 2.5);
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("3x")), 0.0);
				//A word or a leading decimal after the count: the section
				//is read after it, never the count, which would make the
				//wire look larger than it is
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("3x Cu 2,5")), 2.5);
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("3 x Cu 2,5")), 2.5);
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("3G Cu 1,5")), 1.5);
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("3x,75")), 0.75);
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("3G,75")), 0.75);
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("5G")), 0.0);
			QCOMPARE(CircuitCheck::sectionOf(QStringLiteral("4G1,5 X")), 1.5);
			QCOMPARE(CircuitCheck::sectionOf(QString()), 0.0);
		}

		/// A C16 circuit-breaker over 1.5 mm² (13.5 A) is listed, over
		/// 2.5 mm² (18.3 A) not; a breaker with no current is a note. A
		/// core of a cable has the cross-section of the cable, whatever
		/// its wire said
		void wireProtection_data()
		{
			QTest::addColumn<QString>("designation");
			QTest::addColumn<QString>("section");
			QTest::addColumn<int>("findings");
			QTest::addColumn<bool>("note");
			QTest::newRow("C16 1.5") << QStringLiteral("C16") << QStringLiteral("1,5") << 1 << false;
			QTest::newRow("C16 2.5") << QStringLiteral("C16") << QStringLiteral("2,5") << 0 << false;
			QTest::newRow("10 A 1.5") << QStringLiteral("MCB 10 A") << QStringLiteral("1.5") << 0 << false;
			QTest::newRow("no current") << QString() << QStringLiteral("1,5") << 0 << true;
			QTest::newRow("cable 1.5") << QStringLiteral("C16") << QStringLiteral("cable 1.5 mm²") << 1 << false;
			QTest::newRow("cable 2.5") << QStringLiteral("C16") << QStringLiteral("cable 2.5 mm²") << 0 << false;
			QTest::newRow("cable 3G1,5") << QStringLiteral("C16") << QStringLiteral("cable 3G1,5") << 1 << false;
			QTest::newRow("cable without") << QStringLiteral("C16") << QStringLiteral("cable ") << 0 << true;
		}
		void wireProtection()
		{
			QFETCH(QString, designation);
			QFETCH(QString, section);
			QFETCH(int, findings);
			QFETCH(bool, note);
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *diagram = project.addNewDiagram();
			Element *q = place(diagram, QStringLiteral("breaker"), QStringLiteral("-Q2"), designation);
			Element *load = place(diagram, QStringLiteral("socket"), QStringLiteral("-X1"));
			Element *source = place(diagram, QStringLiteral("source"), QStringLiteral("-G1"));
			QVERIFY(q && load && source);
			wire(pin(source, QStringLiteral("L")), pin(q, QStringLiteral("1")));
			const bool in_cable = section.startsWith(QLatin1String("cable "));
			Conductor *feed = wire(pin(q, QStringLiteral("2")), pin(load, QStringLiteral("L")), QString(),
								   in_cable ? QStringLiteral("10") : section);
			if (in_cable) {
				CablePartData part;
				part.uuid = QUuid::createUuid();
				part.diagram = diagram->uuid();
				CableCore core;
				core.core = 0;
				core.part = part.uuid;
				core.conductor = feed->uuid();
				auto *cable = new Cable(&project);
				cable->setCoreCount(1);
				cable->setCrossSection(section.section(QLatin1Char(' '), 1));
				cable->addPart(part);
				cable->setCore(core);
				project.addCable(cable);
				cable->setDesignation(QStringLiteral("W1"));
			}
			const auto result = ProjectCheck::run(&project, ProjectCheck::Kind::WireProtection);
			QCOMPARE(result.findings.size(), findings);
			QCOMPARE(!result.note.isEmpty(), note);
			// a device left out is listed as not checked, not hidden in the note
			QCOMPARE(!result.unchecked.isEmpty(), note);
			if (findings)
				QVERIFY2(result.findings.first().text.contains(QStringLiteral("16 A")),
						 qPrintable(result.findings.first().text));
		}

		/// A breaker labelled "D21" (French: disjoncteur 21) is not read as
		/// a D-curve breaker of 21 A: with no current given it is a note
		void labelIsNotARating()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *diagram = project.addNewDiagram();
			Element *q = place(diagram, QStringLiteral("breaker"), QStringLiteral("D21"));
			Element *load = place(diagram, QStringLiteral("socket"), QStringLiteral("-X1"));
			Element *source = place(diagram, QStringLiteral("source"), QStringLiteral("-G1"));
			QVERIFY(q && load && source);
			QCOMPARE(CircuitCheck::ratedCurrentOf(q), 0.0);
			wire(pin(source, QStringLiteral("L")), pin(q, QStringLiteral("1")));
			wire(pin(q, QStringLiteral("2")), pin(load, QStringLiteral("L")), QString(), QStringLiteral("1,5"));
			const auto result = ProjectCheck::run(&project, ProjectCheck::Kind::WireProtection);
			QCOMPARE(result.findings.size(), 0);
			QVERIFY(!result.note.isEmpty());
			QCOMPARE(result.unchecked.size(), 1);
		}

		/// A socket-outlet behind a breaker and no RCD is listed; behind
		/// an RCD of 30 mA it is not
		void socketOutlets_data()
		{
			QTest::addColumn<QString>("rcd");
			QTest::addColumn<int>("findings");
			QTest::newRow("no RCD") << QString() << 1;
			QTest::newRow("RCD 30 mA") << QStringLiteral("RCD 30 mA") << 0;
			QTest::newRow("RCD 300 mA") << QStringLiteral("RCD 300 mA") << 1;
		}
		void socketOutlets()
		{
			QFETCH(QString, rcd);
			QFETCH(int, findings);
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *diagram = project.addNewDiagram();
			Element *q = place(diagram, QStringLiteral("breaker"), QStringLiteral("-Q3"),
							   rcd.isEmpty() ? QStringLiteral("C16") : rcd);
			Element *socket = place(diagram, QStringLiteral("socket"), QStringLiteral("-X2"));
			Element *source = place(diagram, QStringLiteral("source"), QStringLiteral("-G1"));
			QVERIFY(q && socket && source);
			wire(pin(source, QStringLiteral("L")), pin(q, QStringLiteral("1")));
			wire(pin(source, QStringLiteral("N")), pin(q, QStringLiteral("3")));
			wire(pin(q, QStringLiteral("2")), pin(socket, QStringLiteral("L")));
			wire(pin(q, QStringLiteral("4")), pin(socket, QStringLiteral("N")));
			const auto result = ProjectCheck::run(&project, ProjectCheck::Kind::ResidualCurrent);
			QCOMPARE(result.findings.size(), findings);
		}

		/// A board whose RCD -F1 is fed from below (2 and 4): the RCBO -F2
		/// on the same supply is beside it, not behind it, and the
		/// socket-outlet -X1 behind -F3 is behind -F1. Fed from above the
		/// same: nothing is listed either way. The supply is a source
		/// symbol, or wires that end at folio reports leading nowhere
		void residualCurrentFromTheSupply_data()
		{
			QTest::addColumn<bool>("from_below");
			QTest::addColumn<bool>("open_wires");
			QTest::newRow("fed from above") << false << false;
			QTest::newRow("fed from below") << true << false;
			QTest::newRow("open wires, from above") << false << true;
			QTest::newRow("open wires, from below") << true << true;
		}
		void residualCurrentFromTheSupply()
		{
			QFETCH(bool, from_below);
			QFETCH(bool, open_wires);
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *diagram = project.addNewDiagram();
			Element *source = open_wires
				? place(diagram, QStringLiteral("previous"), QStringLiteral("L"))
				: place(diagram, QStringLiteral("source"), QStringLiteral("-G1"));
			Element *neutral = open_wires
				? place(diagram, QStringLiteral("previous"), QStringLiteral("N"))
				: source;
			Element *rcd = place(diagram, QStringLiteral("breaker"), QStringLiteral("-F1"),
								 QStringLiteral("RCD 30 mA"));
			Element *rcbo = place(diagram, QStringLiteral("breaker"), QStringLiteral("-F2"),
								  QStringLiteral("RCBO C16 30 mA"));
			Element *mcb = place(diagram, QStringLiteral("breaker"), QStringLiteral("-F3"),
								 QStringLiteral("C16"));
			Element *x1 = place(diagram, QStringLiteral("socket"), QStringLiteral("-X1"));
			Element *x2 = place(diagram, QStringLiteral("socket"), QStringLiteral("-X2"));
			QVERIFY(source && neutral && rcd && rcbo && mcb && x1 && x2);
			const QString in_l = from_below ? QStringLiteral("2") : QStringLiteral("1");
			const QString in_n = from_below ? QStringLiteral("4") : QStringLiteral("3");
			const QString out_l = from_below ? QStringLiteral("1") : QStringLiteral("2");
			const QString out_n = from_below ? QStringLiteral("3") : QStringLiteral("4");
			wire(pin(source, open_wires ? QStringLiteral("1") : QStringLiteral("L")), pin(rcd, in_l));
			wire(pin(neutral, open_wires ? QStringLiteral("1") : QStringLiteral("N")), pin(rcd, in_n));
			wire(pin(rcd, in_l), pin(rcbo, QStringLiteral("1")));
			wire(pin(rcd, in_n), pin(rcbo, QStringLiteral("3")));
			wire(pin(rcbo, QStringLiteral("2")), pin(x2, QStringLiteral("L")));
			wire(pin(rcbo, QStringLiteral("4")), pin(x2, QStringLiteral("N")));
			wire(pin(rcd, out_l), pin(mcb, QStringLiteral("1")));
			wire(pin(rcd, out_n), pin(mcb, QStringLiteral("3")));
			wire(pin(mcb, QStringLiteral("2")), pin(x1, QStringLiteral("L")));
			wire(pin(mcb, QStringLiteral("4")), pin(x1, QStringLiteral("N")));
			const auto result = ProjectCheck::run(&project, ProjectCheck::Kind::ResidualCurrent);
			QVERIFY2(result.findings.isEmpty(), qPrintable(texts(result).join(QLatin1Char('|'))));
			QVERIFY2(result.note.isEmpty(), qPrintable(result.note));
			QVERIFY2(result.unchecked.isEmpty(), qPrintable(result.unchecked.join(QLatin1Char('|'))));
		}

		/// Two RCDs of 30 mA in series, the second fed from below: listed
		/// once, the second behind the first
		void residualCurrentInSeries()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *diagram = project.addNewDiagram();
			Element *source = place(diagram, QStringLiteral("source"), QStringLiteral("-G1"));
			Element *f1 = place(diagram, QStringLiteral("breaker"), QStringLiteral("-F1"),
								QStringLiteral("RCD 30 mA"));
			Element *f2 = place(diagram, QStringLiteral("breaker"), QStringLiteral("-F2"),
								QStringLiteral("RCD 30 mA"));
			Element *x1 = place(diagram, QStringLiteral("socket"), QStringLiteral("-X1"));
			QVERIFY(source && f1 && f2 && x1);
			wire(pin(source, QStringLiteral("L")), pin(f1, QStringLiteral("1")));
			wire(pin(source, QStringLiteral("N")), pin(f1, QStringLiteral("3")));
			wire(pin(f1, QStringLiteral("2")), pin(f2, QStringLiteral("2")));
			wire(pin(f1, QStringLiteral("4")), pin(f2, QStringLiteral("4")));
			wire(pin(f2, QStringLiteral("1")), pin(x1, QStringLiteral("L")));
			wire(pin(f2, QStringLiteral("3")), pin(x1, QStringLiteral("N")));
			const auto result = ProjectCheck::run(&project, ProjectCheck::Kind::ResidualCurrent);
			QCOMPARE(texts(result), QStringList{QStringLiteral(
				"-F2 behind -F1 is not selective: the one in front must be of type S, "
				"with an IΔn of at least 3 × 30 mA")});
		}

		/// No source and no open supply wire: which side of the RCD is
		/// its input is not known. Nothing is listed, the note says so
		void residualCurrentWithNoSupplyIsANote()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *diagram = project.addNewDiagram();
			Element *rcd = place(diagram, QStringLiteral("breaker"), QStringLiteral("-F1"),
								 QStringLiteral("RCD 300 mA"));
			Element *x1 = place(diagram, QStringLiteral("socket"), QStringLiteral("-X1"));
			Element *x2 = place(diagram, QStringLiteral("socket"), QStringLiteral("-X2"));
			QVERIFY(rcd && x1 && x2);
			wire(pin(rcd, QStringLiteral("1")), pin(x1, QStringLiteral("L")));
			wire(pin(rcd, QStringLiteral("2")), pin(x2, QStringLiteral("L")));
			const auto result = ProjectCheck::run(&project, ProjectCheck::Kind::ResidualCurrent);
			QVERIFY2(result.findings.isEmpty(), qPrintable(texts(result).join(QLatin1Char('|'))));
			QVERIFY(!result.note.isEmpty());
			// the RCD, and the sockets behind it, which are not followed back
			QCOMPARE(result.unchecked.size(), 2);
			QVERIFY2(result.unchecked.first().startsWith(QStringLiteral("1 residual current device")),
					 qPrintable(result.unchecked.first()));
		}

		/// What a check could not evaluate is a visible line in the panel,
		/// not a finding: not counted, nothing to accept or fix, and the
		/// check does not say "nothing found" alone
		void panelShowsWhatWasNotChecked()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *diagram = project.addNewDiagram();
			Element *rcd = place(diagram, QStringLiteral("breaker"), QStringLiteral("-F1"),
								 QStringLiteral("RCD 30 mA"));
			Element *x1 = place(diagram, QStringLiteral("socket"), QStringLiteral("-X1"));
			QVERIFY(rcd && x1);
			wire(pin(rcd, QStringLiteral("2")), pin(x1, QStringLiteral("L")));
			const auto kind = ProjectCheck::Kind::ResidualCurrent;
			CheckPanelDockWidget panel;
			panel.setProject(&project);
			panel.run();
				// The findings of the other checks (the open terminals)
			const int others = panel.findingCount();
			CheckSettings::setRuleEnabled(&project, kind, true);
			panel.run();
			QTreeWidgetItem *root = panel.checkRow(kind);
			QVERIFY(root);
			// the RCD with no supply side, and the socket not followed back
			QCOMPARE(root->childCount(), 2);
			QTreeWidgetItem *row = root->child(0);
			QVERIFY2(row->text(0).contains(QStringLiteral("not checked")), qPrintable(row->text(0)));
			QVERIFY(!row->isHidden());
			QVERIFY2(root->text(0).contains(QStringLiteral("not everything checked")),
					 qPrintable(root->text(0)));
			QVERIFY(panel.fixOf(row).isEmpty());
			QVERIFY(!panel.setAccepted(row, true));
			QCOMPARE(panel.findingCount(), others);
		}

		/// Wire protection takes the output from the supply as well: a
		/// C16 fed from below protects the 1.5 mm² wire on its terminal 1
		void wireProtectionFedFromBelow()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *diagram = project.addNewDiagram();
			Element *q = place(diagram, QStringLiteral("breaker"), QStringLiteral("-Q2"),
							   QStringLiteral("C16"));
			Element *load = place(diagram, QStringLiteral("socket"), QStringLiteral("-X1"));
			Element *source = place(diagram, QStringLiteral("source"), QStringLiteral("-G1"));
			QVERIFY(q && load && source);
			wire(pin(source, QStringLiteral("L")), pin(q, QStringLiteral("2")), QString(),
				 QStringLiteral("1,5"));
			wire(pin(q, QStringLiteral("1")), pin(load, QStringLiteral("L")), QString(),
				 QStringLiteral("1,5"));
			const auto result = ProjectCheck::run(&project, ProjectCheck::Kind::WireProtection);
			QCOMPARE(result.findings.size(), 1);
			QCOMPARE(result.findings.first().places.size(), 2);
			QCOMPARE(result.findings.first().places.at(1).item.data(),
					 static_cast<QGraphicsObject *>(pin(q, QStringLiteral("1"))->conductors().first()));
		}

		/// A contact with no coil is listed, and its correction links it
		/// to the one coil of its label in one undo step
		void unlinkedContactIsFixed()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *diagram = project.addNewDiagram();
			Element *coil = place(diagram, QStringLiteral("coil"), QStringLiteral("-K7"));
			Element *contact = place(diagram, QStringLiteral("no"), QStringLiteral("-K7"));
			QVERIFY(coil && contact);
			const auto kind = ProjectCheck::Kind::UnlinkedContacts;
			auto result = ProjectCheck::run(&project, kind);
			QCOMPARE(result.findings.size(), 1);
			const QString fix = CheckFixes::label(&project, kind, result.findings.first());
			QVERIFY2(fix.contains(QStringLiteral("-K7")), qPrintable(fix));
			const int steps = project.undoStack()->count();
			QCOMPARE(CheckFixes::apply(&project, kind, result.findings.first()), fix);
			QCOMPARE(project.undoStack()->count(), steps + 1);
			QVERIFY(!contact->isFree());
			QVERIFY(ProjectCheck::run(&project, kind).findings.isEmpty());
			project.undoStack()->undo();
			QVERIFY(contact->isFree());
			QCOMPARE(ProjectCheck::run(&project, kind).findings.size(), 1);
		}

		/// The panel shows the correction in bold and puts it right from
		/// the finding's row, then runs the checks again
		void panelFixesAFinding()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *diagram = project.addNewDiagram();
			Element *coil = place(diagram, QStringLiteral("coil"), QStringLiteral("-K6"));
			Element *contact = place(diagram, QStringLiteral("no"), QStringLiteral("-K6"));
			QVERIFY(coil && contact);
			CheckPanelDockWidget panel;
			panel.setProject(&project);
			panel.run();
			QTreeWidgetItem *root = panel.checkRow(ProjectCheck::Kind::UnlinkedContacts);
			QVERIFY(root);
			QCOMPARE(root->childCount(), 1);
			QTreeWidgetItem *row = root->child(0);
			QVERIFY(row->font(0).bold());
			QVERIFY(!panel.fixOf(row).isEmpty());
			QVERIFY(row->toolTip(0).contains(panel.fixOf(row)));
			QVERIFY(panel.applyFix(row));
			QVERIFY(!contact->isFree());
			root = panel.checkRow(ProjectCheck::Kind::UnlinkedContacts);
			QVERIFY(root);
			QCOMPARE(root->childCount(), 0);
		}

		/// A folio report linked to no other is listed under open wire ends;
		/// its correction links it to the one free report of its label on
		/// another folio, in one undo step
		void openReportIsFixed()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *first = project.addNewDiagram();
			Diagram *second = project.addNewDiagram();
			Element *next = place(first, QStringLiteral("next"), QStringLiteral("R1"));
			Element *previous = place(second, QStringLiteral("previous"), QStringLiteral("R1"));
			Element *other = place(second, QStringLiteral("previous"), QStringLiteral("R2"));
			Element *x1 = place(first, QStringLiteral("socket"), QStringLiteral("-X1"));
			Element *x2 = place(second, QStringLiteral("socket"), QStringLiteral("-X2"));
			QVERIFY(next && previous && other && x1 && x2);
			wire(pin(x1, QStringLiteral("L")), pin(next, QStringLiteral("1")));
			wire(pin(previous, QStringLiteral("1")), pin(x2, QStringLiteral("L")));
			project.dataBase()->updateDB();

			const auto kind = ProjectCheck::Kind::OpenWireEnds;
			const auto findingOf = [&](Element *report) {
				for (const auto &finding : ProjectCheck::run(&project, kind).findings)
					for (const auto &place : finding.places)
						if (place.element == report->uuid() || place.item.data() == report)
							return finding;
				return ProjectCheck::Finding();
			};
			const ProjectCheck::Finding finding = findingOf(next);
			QVERIFY2(!finding.places.isEmpty(), "the open report is listed");
			const QString fix = CheckFixes::label(&project, kind, finding);
			QVERIFY2(fix.contains(QStringLiteral("R1")), qPrintable(fix));
			const int steps = project.undoStack()->count();
			QCOMPARE(CheckFixes::apply(&project, kind, finding), fix);
			QCOMPARE(project.undoStack()->count(), steps + 1);
			QCOMPARE(next->linkedElements(), QList<Element *>{previous});
			QVERIFY(other->isFree());
			project.undoStack()->undo();
			QVERIFY(next->isFree());
			QVERIFY(previous->isFree());
		}

		/// Every open report with a correction is linked in one undo step.
		/// Two that go to the same one have none and are left alone, and
		/// so is an accepted finding
		void panelFixesAllFindingsOfACheck()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *first = project.addNewDiagram();
			Diagram *second = project.addNewDiagram();
			Diagram *third = project.addNewDiagram();
			int sockets = 0;
			const auto report = [&](Diagram *folio, const QString &type, const QString &label) -> Element * {
				Element *e = place(folio, type, label);
				Element *socket = place(folio, QStringLiteral("socket"),
										QStringLiteral("-X%1").arg(++sockets));
				if (!e || !socket) return nullptr;
				wire(pin(socket, QStringLiteral("L")), pin(e, QStringLiteral("1")));
				return e;
			};
			const QString next = QStringLiteral("next"), previous = QStringLiteral("previous");
				// two pairs, over three folios
			Element *a1 = report(first, next, QStringLiteral("A"));
			Element *a2 = report(second, previous, QStringLiteral("A"));
			Element *a3 = report(second, next, QStringLiteral("D"));
			Element *a4 = report(third, previous, QStringLiteral("D"));
				// two that go to one
			Element *b1 = report(first, next, QStringLiteral("B"));
			Element *b2 = report(second, next, QStringLiteral("B"));
			Element *b3 = report(third, previous, QStringLiteral("B"));
			Element *c1 = report(first, next, QStringLiteral("C"));
			Element *c2 = report(second, previous, QStringLiteral("C"));
			QVERIFY(a1 && a2 && a3 && a4 && b1 && b2 && b3 && c1 && c2);
			project.dataBase()->updateDB();

			CheckPanelDockWidget panel;
			panel.setProject(&project);
			panel.run();
			const auto kind = ProjectCheck::Kind::OpenWireEnds;
			QTreeWidgetItem *root = panel.checkRow(kind);
			QVERIFY(root);
			const int all = int(panel.fixable(kind).size());
			int accepted = 0;
			for (int i = 0 ; i < root->childCount() ; ++i)
				if (panel.fixOf(root->child(i)).contains(QStringLiteral(" C "))
					&& panel.setAccepted(root->child(i), true)) ++accepted;
			QCOMPARE(accepted, 2);
			QCOMPARE(int(panel.fixable(kind).size()), all - 2);

			const int steps = project.undoStack()->count();
			QCOMPARE(panel.applyAllFixes(kind), 2);
			QCOMPARE(project.undoStack()->count(), steps + 1);
			QCOMPARE(a1->linkedElements(), QList<Element *>{a2});
			QCOMPARE(a3->linkedElements(), QList<Element *>{a4});
			for (Element *e : {b1, b2, b3, c1, c2}) QVERIFY(e->isFree());
			project.undoStack()->undo();
			for (Element *e : {a1, a2, a3, a4}) QVERIFY(e->isFree());
				// nothing left that is plain: no undo step
			project.undoStack()->redo();
			panel.run();
			const int after = project.undoStack()->count();
			QCOMPARE(panel.applyAllFixes(kind), 0);
			QCOMPARE(project.undoStack()->count(), after);
		}

		/// A star takes every report of its label, not only the first, in
		/// one undo step
		void fixAllLinksEveryReportOfAStar()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Element *star = place(project.addNewDiagram(), QStringLiteral("next"), QStringLiteral("24V"));
			QList<Element *> reports;
			for (int i = 0 ; i < 3 ; ++i)
				reports << place(project.addNewDiagram(), QStringLiteral("previous"), QStringLiteral("24V"));
			QVERIFY(star && !reports.contains(nullptr));
			star->setReportStar(true);
			QVector<ProjectCheck::Finding> findings;
			for (Element *e : QList<Element *>{star} + reports) {
				ProjectCheck::Finding finding;
				ProjectCheck::Place place;
				place.item = e;
				finding.places << place;
				findings << finding;
			}
			const auto kind = ProjectCheck::Kind::OpenWireEnds;
			const int steps = project.undoStack()->count();
			int left = -1;
			QCOMPARE(CheckFixes::applyAll(&project, kind, findings, &left), 3);
			QCOMPARE(left, 0);
			QCOMPARE(project.undoStack()->count(), steps + 1);
			QCOMPARE(star->linkedElements().size(), 3);
			for (Element *e : reports) QCOMPARE(e->linkedElements(), QList<Element *>{star});
			project.undoStack()->undo();
			QVERIFY(star->isFree());
			for (Element *e : reports) QVERIFY(e->isFree());
			project.undoStack()->redo();
			QCOMPARE(star->linkedElements().size(), 3);
		}

		/// Reports whose wires differ would open a dialog, and a wire number
		/// may be the same by chance: neither is fixed with the others, the
		/// panel says how many are left, and each keeps its own correction
		void fixAllLeavesWhatTheUserMustLookAt()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *first = project.addNewDiagram();
			Diagram *second = project.addNewDiagram();
			int sockets = 0;
			const auto report = [&](Diagram *folio, const QString &type,
									const QString &label, const QString &number) -> Element * {
				Element *e = place(folio, type, label);
				Element *socket = place(folio, QStringLiteral("socket"),
										QStringLiteral("-X%1").arg(++sockets));
				if (!e || !socket) return nullptr;
				wire(pin(socket, QStringLiteral("L")), pin(e, QStringLiteral("1")));
				Conductor *conductor = pin(e, QStringLiteral("1"))->conductors().value(0);
				if (!conductor) return nullptr;
				ConductorProperties properties = conductor->properties();
				properties.text = number;
				conductor->setProperties(properties);
				return e;
			};
			const QString next = QStringLiteral("next"), previous = QStringLiteral("previous");
			Element *same_1 = report(first, next, QStringLiteral("A"), QStringLiteral("1"));
			Element *same_2 = report(second, previous, QStringLiteral("A"), QStringLiteral("1"));
			Element *differ_1 = report(first, next, QStringLiteral("B"), QStringLiteral("2"));
			Element *differ_2 = report(second, previous, QStringLiteral("B"), QStringLiteral("3"));
			Element *number_1 = report(first, next, QString(), QStringLiteral("4"));
			Element *number_2 = report(second, previous, QString(), QStringLiteral("4"));
			QVERIFY(same_1 && same_2 && differ_1 && differ_2 && number_1 && number_2);
			project.dataBase()->updateDB();

			const auto kind = ProjectCheck::Kind::OpenWireEnds;
			CheckPanelDockWidget panel;
			panel.setProject(&project);
			panel.run();
			QCOMPARE(int(panel.fixable(kind).size()), 6);
			int left = 0;
			QCOMPARE(CheckFixes::applyAll(&project, kind, panel.fixable(kind), &left), 1);
			QCOMPARE(left, 4);
			QCOMPARE(same_1->linkedElements(), QList<Element *>{same_2});
			for (Element *e : {differ_1, differ_2, number_1, number_2}) QVERIFY(e->isFree());
			project.undoStack()->undo();
			panel.run();
			QCOMPARE(panel.applyAllFixes(kind), 1);
			for (Element *e : {differ_1, differ_2, number_1, number_2}) QVERIFY(e->isFree());
			QCOMPARE(int(panel.fixable(kind).size()), 4);
			const auto *summary = panel.findChild<QLabel *>(QStringLiteral("checkPanelSummary"));
			QVERIFY(summary);
			QVERIFY2(summary->text().startsWith(QStringLiteral("4 finding")), qPrintable(summary->text()));
				// only those: no undo step
			const int steps = project.undoStack()->count();
			QCOMPARE(panel.applyAllFixes(kind), 0);
			QCOMPARE(project.undoStack()->count(), steps);
			QVERIFY2(summary->text().startsWith(QStringLiteral("4 finding")), qPrintable(summary->text()));
		}

		/// Reports without a label or a wire function are linked by the
		/// number of their wire, when one report only has it
		void openReportIsFixedByWireNumber()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *first = project.addNewDiagram();
			Diagram *second = project.addNewDiagram();
			Diagram *third = project.addNewDiagram();
			int sockets = 0;
			const auto report = [&](Diagram *folio, const QString &type,
									const QString &label, const QString &number) -> Element * {
				Element *e = place(folio, type, label);
				Element *socket = place(folio, QStringLiteral("socket"),
										QStringLiteral("-X%1").arg(++sockets));
				if (!e || !socket) return nullptr;
				wire(pin(socket, QStringLiteral("L")), pin(e, QStringLiteral("1")));
				Conductor *conductor = pin(e, QStringLiteral("1"))->conductors().value(0);
				if (!conductor) return nullptr;
				ConductorProperties properties = conductor->properties();
				properties.text = number;
				conductor->setProperties(properties);
				return e;
			};
			const QString next = QStringLiteral("next"), previous = QStringLiteral("previous");
			Element *from = report(first, next, QString(), QStringLiteral("101"));
			Element *to = report(second, previous, QString(), QStringLiteral("101"));
				// the same number under labels that differ
			Element *named = report(first, next, QStringLiteral("R1"), QStringLiteral("102"));
			Element *renamed = report(second, previous, QStringLiteral("R2"), QStringLiteral("102"));
				// two reports with the number, and wires not numbered
			Element *twice = report(first, next, QString(), QStringLiteral("103"));
			Element *blank = report(first, next, QString(), QStringLiteral("_"));
			QVERIFY(from && to && named && renamed && twice && blank);
			Element *one_of_two = report(second, previous, QString(), QStringLiteral("103"));
			Element *other_of_two = report(third, previous, QString(), QStringLiteral("103"));
			QVERIFY(one_of_two && other_of_two);
			QVERIFY(report(second, previous, QString(), QStringLiteral("_")));

			const auto kind = ProjectCheck::Kind::OpenWireEnds;
			const auto findingOf = [](Element *element) {
				ProjectCheck::Finding finding;
				ProjectCheck::Place place;
				place.item = element;
				finding.places << place;
				return finding;
			};
				// from the two as well: each sees one report, which fits both
			for (Element *e : {named, renamed, twice, one_of_two, other_of_two, blank})
				QVERIFY(CheckFixes::label(&project, kind, findingOf(e)).isEmpty());
			const QString fix = CheckFixes::label(&project, kind, findingOf(from));
			QVERIFY2(fix.contains(QStringLiteral("101")), qPrintable(fix));
			const int steps = project.undoStack()->count();
			QCOMPARE(CheckFixes::apply(&project, kind, findingOf(from)), fix);
			QCOMPARE(project.undoStack()->count(), steps + 1);
			QCOMPARE(from->linkedElements(), QList<Element *>{to});
			project.undoStack()->undo();
			QVERIFY(from->isFree());
			QVERIFY(to->isFree());
		}

		/// Two free reports of one label on other folios: no correction,
		/// from neither side. A star takes them both: each is offered it
		void ambiguousReportHasNoFix()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *first = project.addNewDiagram();
			Diagram *second = project.addNewDiagram();
			Diagram *third = project.addNewDiagram();
			Element *next = place(first, QStringLiteral("next"), QStringLiteral("R1"));
			Element *one = place(second, QStringLiteral("previous"), QStringLiteral("R1"));
			Element *other = place(third, QStringLiteral("previous"), QStringLiteral("R1"));
			QVERIFY(next && one && other);
			const auto fixOf = [&project](Element *element) {
				ProjectCheck::Finding finding;
				ProjectCheck::Place place;
				place.item = element;
				finding.places << place;
				return CheckFixes::label(&project, ProjectCheck::Kind::OpenWireEnds, finding);
			};
			for (Element *e : {next, one, other})
				QVERIFY2(fixOf(e).isEmpty(), qPrintable(fixOf(e)));
			next->setReportStar(true);
			QVERIFY(fixOf(next).isEmpty());
			QVERIFY(!fixOf(one).isEmpty());
			QVERIFY(!fixOf(other).isEmpty());
				// a star which has one already still takes the other
			ProjectCheck::Finding finding;
			ProjectCheck::Place place;
			place.item = one;
			finding.places << place;
			QVERIFY(!CheckFixes::apply(&project, ProjectCheck::Kind::OpenWireEnds, finding).isEmpty());
			QVERIFY(!next->isFree());
			QVERIFY(!fixOf(other).isEmpty());
			finding.places.first().item = other;
			QVERIFY(!CheckFixes::apply(&project, ProjectCheck::Kind::OpenWireEnds, finding).isEmpty());
			QCOMPARE(next->linkedElements().size(), 2);
			QVERIFY(next->linkedElements().contains(one));
			QVERIFY(next->linkedElements().contains(other));
		}

		/// A coil with no label that follows an element numbering is given
		/// the first free number of it, in one undo step; with no
		/// numbering no correction is offered
		void unlabelledDeviceIsFixed()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			NumerotationContext rule;
			rule.addValue(QStringLiteral("string"), QStringLiteral("-K"), 1);
			rule.addValue(QStringLiteral("unit"), 1, 1, 1);
			const QUuid id = QUuid::createUuid();
			project.addElementAutoNum(QStringLiteral("Coils"), rule, id);
			Diagram *diagram = project.addNewDiagram();
			Element *taken = place(diagram, QStringLiteral("coil"), QStringLiteral("-K1"));
			Element *coil = place(diagram, QStringLiteral("coil"), QString());
			Element *loose = place(diagram, QStringLiteral("coil"), QString());
			QVERIFY(taken && coil && loose);
			coil->setFormulaSchemeId(id);

			const auto kind = ProjectCheck::Kind::UnlabelledDevices;
			auto result = ProjectCheck::run(&project, kind);
			QCOMPARE(result.findings.size(), 2);
			ProjectCheck::Finding of_coil, of_loose;
			for (const auto &finding : std::as_const(result.findings))
				(finding.places.first().item.data() == coil ? of_coil : of_loose) = finding;
			QVERIFY(CheckFixes::label(&project, kind, of_loose).isEmpty());
			const QString fix = CheckFixes::label(&project, kind, of_coil);
			QVERIFY2(!fix.isEmpty(), "a correction is offered");
			const int steps = project.undoStack()->count();
			QCOMPARE(CheckFixes::apply(&project, kind, of_coil), fix);
			QCOMPARE(project.undoStack()->count(), steps + 1);
			const QString label = coil->actualLabel();
			QVERIFY2(!label.isEmpty() && label != QStringLiteral("-K1"), qPrintable(label));
			QCOMPARE(ProjectCheck::run(&project, kind).findings.size(), 1);
			project.undoStack()->undo();
			QVERIFY(coil->actualLabel().isEmpty());
			QCOMPARE(ProjectCheck::run(&project, kind).findings.size(), 2);
		}

		/// A PLC channel linked to no card is listed by PLC channels
		/// (upstream's PlcLooseEnds), not a second time as a contact
		void unlinkedPlcChannelIsListedOnce()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *diagram = project.addNewDiagram();
			Element *channel = place(diagram, QStringLiteral("channel"), QStringLiteral("-A1"));
			QVERIFY(channel && channel->isFree());
			QVERIFY(ProjectCheck::run(&project, ProjectCheck::Kind::UnlinkedContacts).findings.isEmpty());
			QCOMPARE(ProjectCheck::run(&project, ProjectCheck::Kind::PlcLooseEnds).findings.size(), 1);
		}

		/// Two coils of one label: no correction is offered
		void ambiguousContactHasNoFix()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *diagram = project.addNewDiagram();
			QVERIFY(place(diagram, QStringLiteral("coil"), QStringLiteral("-K8")));
			QVERIFY(place(diagram, QStringLiteral("coil"), QStringLiteral("-K8")));
			QVERIFY(place(diagram, QStringLiteral("no"), QStringLiteral("-K8")));
			const auto result = ProjectCheck::run(&project, ProjectCheck::Kind::UnlinkedContacts);
			QCOMPARE(result.findings.size(), 1);
			QVERIFY(CheckFixes::label(&project, ProjectCheck::Kind::UnlinkedContacts,
									  result.findings.first()).isEmpty());
		}

		/// A coil with no label, and a free terminal of a wired symbol
		void labelsAndTerminals()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			Diagram *diagram = project.addNewDiagram();
			Element *unlabelled = place(diagram, QStringLiteral("coil"), QString());
			Element *coil = place(diagram, QStringLiteral("coil"), QStringLiteral("-K9"));
			Element *button = place(diagram, QStringLiteral("button_no"), QStringLiteral("-S9"));
			QVERIFY(unlabelled && coil && button);
			wire(pin(button, QStringLiteral("14")), pin(coil, QStringLiteral("A1")));

			const auto labels = ProjectCheck::run(&project, ProjectCheck::Kind::UnlabelledDevices);
			QCOMPARE(labels.findings.size(), 1);
			QCOMPARE(labels.findings.first().places.first().item.data(), unlabelled);

			const auto open = ProjectCheck::run(&project, ProjectCheck::Kind::UnconnectedTerminals);
			QCOMPARE(open.findings.size(), 2);
			QVERIFY(texts(open).join(QLatin1Char('|')).contains(QStringLiteral("-K9: 1 terminal(s) not connected: A2"))
					|| texts(open).join(QLatin1Char('|')).contains(QStringLiteral("-K9: 1 terminal not connected: A2")));
		}

		/// A two-pole motor and what is between it and the supply, from
		/// the supply down. "bus" joins a second motor -M2, protected and
		/// switched, to what is in front of -M1
		void motors_data()
		{
			QTest::addColumn<QString>("supply");
			QTest::addColumn<QStringList>("chain");
			QTest::addColumn<bool>("bus");
			QTest::addColumn<QString>("expected");   // empty: nothing found
			QTest::addColumn<int>("unchecked");      // how many motors
			const QString both = QStringLiteral("-M1: no protective device and no contactor or drive in front");
			const QString protection = QStringLiteral("-M1: no fuse or circuit-breaker in front");
			const QString control = QStringLiteral("-M1: no contactor, drive or switch of its own in front");
			const QString breaker = QStringLiteral("-M1: protected by -A1, but no contactor, drive or switch of its own in front");
			const auto row = [](const char *name, const char *supply, const QStringList &chain, bool bus,
								const QString &expected, int unchecked) {
				QTest::newRow(name) << QString::fromLatin1(supply) << chain << bus << expected << unchecked;
			};
			row("complete", "source", {"breaker", "contactor"}, false, QString(), 0);
			row("contactor first", "source", {"contactor", "breaker"}, false, QString(), 0);
			row("nothing", "source", {}, false, both, 0);
			row("contactor only", "source", {"contactor"}, false, protection, 0);
			row("breaker only", "source", {"breaker"}, false, control, 0);
			row("beside a complete one", "source", {}, true, both, 0);
			row("contactor beside a complete one", "source", {"contactor"}, true, protection, 0);
			row("breaker beside a complete one", "source", {"breaker"}, true, control, 0);
			row("three-pole fuse", "source", {"fuse3", "contactor"}, false, QString(), 0);
			row("thermal relay is not enough", "source", {"contactor", "thermal"}, false, protection, 0);
			row("disconnector is no protection", "source", {"disconnector", "contactor"}, false, protection, 0);
			row("switch of its own", "source", {"breaker", "disconnector"}, false, QString(), 0);
			row("main switch of several", "source", {"disconnector", "bus", "breaker"}, true, control, 0);
			row("motor circuit-breaker", "source", {"motorbreaker"}, true, breaker, 0);
			row("motor circuit-breaker and contactor", "source", {"motorbreaker", "contactor"}, true, QString(), 0);
			row("motor circuit-breaker and switch", "source", {"motorbreaker", "disconnector"}, true, QString(), 0);
			row("drive", "source", {"breaker", "drive"}, false, QString(), 0);
			row("drive with no protection", "source", {"drive"}, false, protection, 0);
			row("drive with unnamed terminals", "source", {"drive"}, true, protection, 0);
			row("drive by its brand", "source", {"breaker", "altivar"}, false, QString(), 0);
			row("disconnecting circuit-breaker", "source", {"disjoncteur", "contactor"}, false, QString(), 0);
			row("strip terminal in Italian", "source", {"contactor", "borne"}, false, protection, 0);
			row("one drive for several", "source", {"breaker", "altivar", "bus", "breaker"}, true, QString(), 0);
			row("one drive for several, no source", "none", {"altivar", "bus", "breaker"}, true, QString(), 0);
			row("one drive for several, motor with no breaker", "none", {"altivar", "bus"}, true, QString(), 1);
			row("unknown device", "source", {"unknown"}, false, QString(), 1);
			row("infeed of open wires", "wires", {"breaker", "contactor"}, false, QString(), 0);
			row("infeed of open wires, no contactor", "wires", {"breaker"}, false, control, 0);
			row("open report, complete", "report", {"breaker", "contactor"}, false, QString(), 0);
			row("open report, contactor only", "report", {"contactor"}, false, QString(), 1);
			row("linked report", "linked", {"contactor"}, false, protection, 0);
			row("bus with no source", "none", {"breaker", "contactor"}, true, QString(), 0);
			row("bus with no source, contactor only", "none", {"contactor"}, true, QString(), 2);
			row("bus of several with no source, contactor only", "several", {"contactor"}, true, protection, 0);
			row("bus of several with no source, nothing", "several", {}, true, both, 0);
			row("bus of several with no source, complete", "several", {"breaker", "contactor"}, true, QString(), 0);
		}
		void motors()
		{
			QFETCH(QString, supply);
			QFETCH(QStringList, chain);
			QFETCH(bool, bus);
			QFETCH(QString, expected);
			QFETCH(int, unchecked);
			QETProject project;
			QVERIFY(defineAll(&project));
			const QStringList poles{QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3"), QStringLiteral("4")};
			const QStringList unnamed{QString(), QString(), QString(), QString()};
			QVERIFY(define(&project, QStringLiteral("motor"), QStringLiteral("Motor"), QStringLiteral("simple"),
						   QString(), {QStringLiteral("U"), QStringLiteral("PE"), QStringLiteral("V")}));
			QVERIFY(define(&project, QStringLiteral("contactor"), QStringLiteral("Main contacts"), QStringLiteral("slave"),
						   info(QStringLiteral("type"), QStringLiteral("power")) + info(QStringLiteral("state"), QStringLiteral("NO")), poles));
			QVERIFY(define(&project, QStringLiteral("fuse3"), QStringLiteral("Three-pole fuse"), QStringLiteral("simple"),
						   QString(), QStringList{} + poles + QStringList{QStringLiteral("5"), QStringLiteral("6")}));
			QVERIFY(define(&project, QStringLiteral("thermal"), QStringLiteral("Thermal relay"), QStringLiteral("master"),
						   info(QStringLiteral("type"), QStringLiteral("protection")), poles));
			QVERIFY(define(&project, QStringLiteral("disconnector"), QStringLiteral("Switch-disconnector"), QStringLiteral("simple"),
						   QString(), poles));
			QVERIFY(define(&project, QStringLiteral("motorbreaker"), QStringLiteral("Motor circuit breaker"), QStringLiteral("master"),
						   info(QStringLiteral("type"), QStringLiteral("protection")), poles));
			QVERIFY(define(&project, QStringLiteral("drive"), QStringLiteral("Inverter"), QStringLiteral("simple"), QString(),
						   bus ? unnamed : QStringList{QStringLiteral("L1"), QStringLiteral("U"), QStringLiteral("L2"), QStringLiteral("V")}));
			QVERIFY(define(&project, QStringLiteral("altivar"), QStringLiteral("Altivar 11"), QStringLiteral("simple"),
						   QString(), unnamed));
			QVERIFY(define(&project, QStringLiteral("disjoncteur"), QStringLiteral("Disjoncteur sectionneur"), QStringLiteral("simple"),
						   QString(), poles));
			QVERIFY(define(&project, QStringLiteral("borne"), QStringLiteral("Terminale di unione"), QStringLiteral("simple"),
						   QString(), unnamed));
			QVERIFY(define(&project, QStringLiteral("unknown"), QStringLiteral("Device"), QStringLiteral("simple"),
						   QString(), poles));

			QVERIFY(define(&project, QStringLiteral("strip"), QStringLiteral("Terminal"), QStringLiteral("terminal"),
						   QString(), {QString(), QString()}));

			Diagram *diagram = project.addNewDiagram();
				// what each pole hangs from; none yet for open wires
			QList<Terminal *> above{nullptr, nullptr};
			if (supply == QLatin1String("source") || supply == QLatin1String("linked")) {
				Element *source = place(diagram, QStringLiteral("source"), QStringLiteral("-G1"));
				QVERIFY(source);
				above = {pin(source, QStringLiteral("L")), pin(source, QStringLiteral("N"))};
			}
			if (supply == QLatin1String("several")) {
				for (Terminal *&end : above) {
					Element *strip = place(diagram, QStringLiteral("strip"), QStringLiteral("X0"));
					QVERIFY(strip);
					end = strip->terminals().first();
				}
			}
			if (supply == QLatin1String("report") || supply == QLatin1String("linked")) {
				Diagram *other = project.addNewDiagram();
				for (Terminal *&end : above) {
					Element *from = place(diagram, QStringLiteral("next"), QStringLiteral("R"));
					Element *to = place(other, QStringLiteral("previous"), QStringLiteral("R"));
					QVERIFY(from && to);
					if (end) {
						wire(end, pin(from, QStringLiteral("1")));
						from->linkToElement(to);
					}
					end = pin(to, QStringLiteral("1"));
				}
				diagram = other;
			}
			const auto hang = [&](const QString &file, const QString &label, QList<Terminal *> &from) {
				Element *e = place(diagram, file, label);
				if (!e) return false;
				if (file == QLatin1String("contactor")) {
					Element *coil = place(diagram, QStringLiteral("coil"), label);
					if (!coil) return false;
					e->linkToElement(coil);
				}
				const QList<Terminal *> own = e->terminals();
				for (int i : {0, 1}) {
						// pins 1 and 3, or U and V, are at the top
					Terminal *in = nullptr, *out = nullptr;
					for (Terminal *t : own) {
						const int column = qRound((t->dockConductor() - e->scenePos()).x() / 10);
						if (column != i) continue;
						(t->orientation() == Qet::North ? in : out) = t;
					}
					if (from.at(i)) wire(from.at(i), in);
					else if (file != QLatin1String("motor")) {
							// an infeed: a wire to a strip terminal and no more
						Element *strip = place(diagram, QStringLiteral("strip"), QStringLiteral("X0"));
						if (!strip) return false;
						from[i] = strip->terminals().first();
						wire(from.at(i), in);
					}
					from[i] = file == QLatin1String("motor") ? nullptr : out;
				}
				return true;
			};
			QList<Terminal *> second = above;
			int number = 1;
			for (const QString &file : std::as_const(chain)) {
				if (file == QLatin1String("bus")) {
					second = above;
					continue;
				}
				const bool first = !above.first();
				QVERIFY(hang(file, QStringLiteral("-A%1").arg(number++), above));
				if (first && bus) {
						// no source: the second motor hangs from the wires in front
					second.clear();
					for (Element *e : diagram->elements())
						if (e->name() == QLatin1String("Terminal") && second.size() < 2)
							second << e->terminals().first();
				}
			}
			QVERIFY(hang(QStringLiteral("motor"), QStringLiteral("-M1"), above));
			const QList<Terminal *> beside = second;
			QList<Terminal *> third = beside;
			if (bus) {
				QVERIFY(hang(QStringLiteral("breaker"), QStringLiteral("-Q9"), second));
				QVERIFY(hang(QStringLiteral("contactor"), QStringLiteral("-K9"), second));
				QVERIFY(hang(QStringLiteral("motor"), QStringLiteral("-M2"), second));
				if (supply == QLatin1String("several")) {
					QVERIFY(hang(QStringLiteral("breaker"), QStringLiteral("-Q10"), third));
					QVERIFY(hang(QStringLiteral("contactor"), QStringLiteral("-K10"), third));
					QVERIFY(hang(QStringLiteral("motor"), QStringLiteral("-M3"), third));
				}
			}
			const auto result = ProjectCheck::run(&project, ProjectCheck::Kind::MotorCircuits);
			QCOMPARE(texts(result), expected.isEmpty() ? QStringList() : QStringList{expected});
			QCOMPARE(result.unchecked.size(), unchecked ? 1 : 0);
				// behind a motor circuit-breaker it is only a notice
			if (!result.findings.isEmpty())
				QCOMPARE(result.findings.first().severity.value_or(ProjectCheck::severity(result.kind)),
						 expected.contains(QStringLiteral("protected by"))
							 ? ProjectCheck::Severity::Notice : ProjectCheck::Severity::Error);
			if (unchecked)
				QVERIFY2(result.unchecked.first().startsWith(QStringLiteral("%1 motor").arg(unchecked)),
						 qPrintable(result.unchecked.first()));
		}

		/// The folders of the collection name other things too: the motors
		/// are kept under "actuators", a rectifier under "inverters"
		void motorsOfTheCollection_data()
		{
			QTest::addColumn<QString>("folder");
			QTest::addColumn<QString>("file");
			QTest::addColumn<QString>("name");
			QTest::addColumn<bool>("motor");
			QTest::newRow("folder") << "391_consumers_actuators/10_engines" << "moteur_tri" << "Three-phase engine" << true;
			QTest::newRow("name only") << "esempio" << "m3" << "Motore trifase" << true;
			QTest::newRow("starter in the folder") << "391_consumers_actuators/10_engines" << "motor_spoustec_3p"
												   << "Magneto-thermal circuit breaker" << false;
			QTest::newRow("generator") << "20_power_units" << "engine_generator" << "Motor Diesel" << false;
		}
		void motorsOfTheCollection()
		{
			QFETCH(QString, folder);
			QFETCH(QString, file);
			QFETCH(QString, name);
			QFETCH(bool, motor);
			QETProject project;
			QVERIFY(defineAll(&project));
			auto *collection = project.embeddedElementCollection();
			QString path = QStringLiteral("import");
			for (const QString &part : folder.split(QLatin1Char('/'))) {
				QVERIFY(collection->createDir(path, part, NamesList()));
				path += QLatin1Char('/') + part;
			}
			QVERIFY(define(&project, file, name, QStringLiteral("simple"), QString(),
						   {QStringLiteral("U"), QStringLiteral("V")}));
			const QString from = QStringLiteral("import/") + file + QStringLiteral(".elmt");
			QVERIFY(collection->addElementDefinition(path, file,
					collection->element(from).firstChildElement(QStringLiteral("definition"))));
			Diagram *diagram = project.addNewDiagram();
			Element *source = place(diagram, QStringLiteral("source"), QStringLiteral("-G1"));
			Element *e = place(diagram, folder + QLatin1Char('/') + file, QStringLiteral("-M1"));
			QVERIFY(source && e);
			wire(pin(source, QStringLiteral("L")), pin(e, QStringLiteral("U")));
			wire(pin(source, QStringLiteral("N")), pin(e, QStringLiteral("V")));
			QCOMPARE(ProjectCheck::run(&project, ProjectCheck::Kind::MotorCircuits).findings.size(), motor ? 1 : 0);
		}

		/// Two contactors side by side switch the motor as one would, and
		/// a motor drawn as two symbols of one label is one motor
		void motorsReversingAndDrawnTwice()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			QVERIFY(define(&project, QStringLiteral("motor"), QStringLiteral("Motor"), QStringLiteral("simple"),
						   QString(), {QStringLiteral("U"), QStringLiteral("V")}));
			Diagram *diagram = project.addNewDiagram();
			Element *source = place(diagram, QStringLiteral("source"), QStringLiteral("-G1"));
			Element *q1 = place(diagram, QStringLiteral("breaker"), QStringLiteral("-Q1"));
			Element *motor = place(diagram, QStringLiteral("motor"), QStringLiteral("-M1"));
			Element *again = place(diagram, QStringLiteral("motor"), QStringLiteral("-M1"));
			QVERIFY(source && q1 && motor && again);
			wire(pin(source, QStringLiteral("L")), pin(q1, QStringLiteral("1")));
			wire(pin(source, QStringLiteral("N")), pin(q1, QStringLiteral("3")));
			for (const QString &label : {QStringLiteral("-K1"), QStringLiteral("-K2")}) {
				Element *coil = place(diagram, QStringLiteral("coil"), label);
				QVERIFY(coil);
				const bool crossed = label == QLatin1String("-K2");
				for (int i : {0, 1}) {
					Element *contact = place(diagram, QStringLiteral("main"), label);
					QVERIFY(contact);
					contact->linkToElement(coil);
					wire(pin(q1, i ? QStringLiteral("4") : QStringLiteral("2")), pin(contact, QStringLiteral("1")));
					wire(pin(contact, QStringLiteral("2")),
						 pin(motor, (i == 1) != crossed ? QStringLiteral("V") : QStringLiteral("U")));
				}
			}
				// the second symbol has a wire that leads nowhere known
			Element *strip = place(diagram, QStringLiteral("no"), QStringLiteral("-K7"));
			QVERIFY(strip);
			wire(pin(again, QStringLiteral("U")), pin(strip, QStringLiteral("13")));
			const auto result = ProjectCheck::run(&project, ProjectCheck::Kind::MotorCircuits);
			QCOMPARE(texts(result), QStringList());
			QVERIFY(result.unchecked.isEmpty());
		}

		/// -M1 in +A1 and -M1 in +A2 are two motors, whether the symbol or
		/// its folio says the place: a complete one does not hide the other
		void motorsOfOneLabelInTwoPlaces()
		{
			QETProject project;
			QVERIFY(defineAll(&project));
			QVERIFY(define(&project, QStringLiteral("motor"), QStringLiteral("Motor"), QStringLiteral("simple"),
						   QString(), {QStringLiteral("U"), QStringLiteral("V")}));
			Diagram *diagram = project.addNewDiagram();
			Diagram *other = project.addNewDiagram();
			const auto motorOn = [&](Diagram *folio, bool complete) -> Element * {
				Element *source = place(folio, QStringLiteral("source"), QStringLiteral("-G1"));
				Element *motor = place(folio, QStringLiteral("motor"), QStringLiteral("-M1"));
				if (!source || !motor) return nullptr;
				Terminal *l = pin(source, QStringLiteral("L")), *n = pin(source, QStringLiteral("N"));
				if (complete) {
					Element *q1 = place(folio, QStringLiteral("breaker"), QStringLiteral("-Q1"));
					Element *coil = place(folio, QStringLiteral("coil"), QStringLiteral("-K1"));
					if (!q1 || !coil) return nullptr;
					wire(l, pin(q1, QStringLiteral("1")));
					wire(n, pin(q1, QStringLiteral("3")));
					QList<Terminal *> out;
					for (const QString &pole : {QStringLiteral("2"), QStringLiteral("4")}) {
						Element *contact = place(folio, QStringLiteral("main"), QStringLiteral("-K1"));
						if (!contact) return nullptr;
						contact->linkToElement(coil);
						wire(pin(q1, pole), pin(contact, QStringLiteral("1")));
						out << pin(contact, QStringLiteral("2"));
					}
					l = out.first();
					n = out.last();
				}
				wire(l, pin(motor, QStringLiteral("U")));
				wire(n, pin(motor, QStringLiteral("V")));
				return motor;
			};
			Element *good = motorOn(diagram, true);
			Element *bare = motorOn(other, false);
			QVERIFY(good && bare);
			const auto set = [](Element *e, const QString &key, const QString &value) {
				auto values = e->elementInformations();
				values.addValue(key, value);
				e->setElementInformations(values);
			};
			const auto found = [&project]() {
				return texts(ProjectCheck::run(&project, ProjectCheck::Kind::MotorCircuits));
			};
			const QString both = QStringLiteral("-M1: no protective device and no contactor or drive in front");
				// one place: one motor drawn twice
			QCOMPARE(found(), QStringList());
			set(good, QStringLiteral("location"), QStringLiteral("A1"));
			set(bare, QStringLiteral("location"), QStringLiteral("+A1"));
			QCOMPARE(found(), QStringList());
			set(bare, QStringLiteral("location"), QStringLiteral("A2"));
			QCOMPARE(found(), QStringList{QStringLiteral("+A2") + both});
			set(bare, QStringLiteral("location"), QStringLiteral("A1"));
			set(bare, QStringLiteral("plant"), QStringLiteral("P2"));
			QCOMPARE(found(), QStringList{QStringLiteral("=P2+A1") + both});
				// the place of the folio
			set(bare, QStringLiteral("plant"), QString());
			set(bare, QStringLiteral("location"), QString());
			auto block = other->border_and_titleblock.exportTitleBlock();
			block.locmach = QStringLiteral("A3");
			other->border_and_titleblock.importTitleBlock(block);
			QCOMPARE(found(), QStringList{QStringLiteral("+A3") + both});
		}

		/// The three checks whose rule does not hold for every
		/// installation are off until switched on; the others are on
		void defaults()
		{
			QETProject project;
			for (auto kind : ProjectCheck::kinds()) {
				QVERIFY(!ProjectCheck::title(kind).isEmpty());
				QVERIFY(!ProjectCheck::toolTip(kind).isEmpty());
				if (ProjectCheck::onlyForScale(kind)) continue;
				QCOMPARE(CheckSettings::ruleEnabled(&project, kind), !ProjectCheck::offByDefault(kind));
			}
			QVERIFY(ProjectCheck::offByDefault(ProjectCheck::Kind::WireProtection));
			CheckSettings::setRuleEnabled(&project, ProjectCheck::Kind::WireProtection, true);
			QVERIFY(CheckSettings::ruleEnabled(&project, ProjectCheck::Kind::WireProtection));
			QVERIFY(!CheckSettings::ruleEnabled(&project, ProjectCheck::Kind::ResidualCurrent));
			CheckSettings::setRuleEnabled(&project, ProjectCheck::Kind::WireProtection, false);
			QVERIFY(!CheckSettings::ruleEnabled(&project, ProjectCheck::Kind::WireProtection));
		}
};

QET_APP_TEST_MAIN(tst_circuitcheck)
#include "tst_circuitcheck.moc"
