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
#include "cable/cable.h"
#include "cable/cablemanager.h"
#include "cable/cablepart.h"
#include "conductorcolorcodes.h"
#include "conductorproperties.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/independenttextitem.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "undocommand/addgraphicsobjectcommand.h"
#include "undocommand/deleteqgraphicsitemcommand.h"
#include "utils/qetsettings.h"

#include <QDomDocument>
#include <QImage>
#include <QPainter>
#include <QtTest>
#include "ui/conductorpropertieswidget.h"

/**
	A cable runs across wires which the user then takes away by deleting
	the symbols they end on, and draws new ones across the same place of
	the same line afterwards.

	The mark of a core is drawn from the core alone, so it stays on the
	line while nothing stands under it any more -- which is what makes
	the line recognisable as the cable the wires belonged to. What has
	to follow the mark is the entry: the wire which comes to stand under
	it again gets the cable field, without the cable being moved first.
*/
class tst_cableorphan : public QObject
{
	Q_OBJECT

	QETProject *m_project = nullptr;
	Diagram *m_diagram = nullptr;

	/// A symbol with one terminal at the top and one at the bottom
	Element *symbol(const QPointF &pos)
	{
		const QString uri(
			QStringLiteral("embed://import/twoends.elmt"));
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(uri, m_project), nullptr, &state);
		if (state || !element) return nullptr;
		m_diagram->addItem(element);
		element->setPos(pos);
		return element;
	}

	static Terminal *terminalAt(Element *element, bool bottom)
	{
		const QList<Terminal *> terminals = element->terminals();
		Terminal *found = terminals.value(0);
		for (Terminal *t : terminals) {
			const qreal y = t->scenePos().y();
			const qreal base = found->scenePos().y();
			if ((y > base) == bottom && t != found) found = t;
		}
		return found;
	}

	/**
		Two symbols above and below each other at @p x: a wire between
		them runs straight down the line x = @p x and is crossed by the
		cable line of cableAcross() at y = 200.
	*/
	QPair<Element *, Element *> symbolPair(qreal x)
	{
		return {symbol(QPointF(x, 100)), symbol(QPointF(x, 300))};
	}

	/**
		The wire between the two symbols of a pair, taken onto the undo
		stack the way drawing one does -- which is what makes it a wire
		the project knows about from a user's gesture rather than one
		which was read out of a file.
		@return the wire, or nullptr when a symbol is missing
	*/
	Conductor *wireBetween(Element *top, Element *bottom)
	{
		if (!top || !bottom) return nullptr;
		Terminal *from = terminalAt(top, true);
		Terminal *to = terminalAt(bottom, false);
		auto *wire = new Conductor(from, to);
		m_diagram->undoStack().push(
			new AddGraphicsObjectCommand(wire, m_diagram));
		return wire;
	}

	/// The wire down the line x = @p x between a fresh pair of symbols
	Conductor *wiredPair(qreal x)
	{
		const auto pair = symbolPair(x);
		return wireBetween(pair.first, pair.second);
	}

	/// The two wires down the lines x = 100 and x = 140
	QList<Conductor *> twoWires()
	{
		QList<Conductor *> built;
		for (const qreal x : {100.0, 140.0}) {
			Conductor *wire = wiredPair(x);
			if (!wire) break;
			built << wire;
		}
		return built;
	}

	/**
		The cable line from (80, 200) to (160, 200) across @p wires: one
		core per wire, each mark standing on the crossing the line makes
		with that wire -- worked out the way the cable tool works it out
		when a line is drawn. @return the cable
	*/
	Cable *cableAcross(const QList<Conductor *> &wires)
	{
		Cable *cable = m_project->newCable();
		cable->setDesignation(QStringLiteral("-W1"));
		cable->setCoreCount(wires.size());
		CablePartData line;
		line.uuid = QUuid::createUuid();
		line.diagram = m_diagram->uuid();
		line.p1 = QPointF(80, 200);
		line.p2 = QPointF(160, 200);
		cable->addPart(line);
		auto *part = new CablePart(line);
		part->setCable(cable);
		m_diagram->addItem(part);

		const QLineF trunk(line.p1, line.p2);
		const QList<CableCrossing> crossings =
			CableManager::crossedConductors(m_diagram, trunk);
		int slot = 0;
		for (const Conductor *wire : wires)
		{
			for (const CableCrossing &crossing : crossings)
			{
				if (crossing.conductor != wire) continue;
				CableCore core;
				core.core = slot++;
				core.part = line.uuid;
				core.conductor = wire->uuid();
				core.position = crossing.position;
				cable->setCore(core);
				break;
			}
		}
		CableManager::refreshLabels(m_project);
		return cable;
	}

	/// Every wire of the folio
	QList<Conductor *> conductors() const
	{
		return m_diagram->conductors();
	}

	/// Take the whole drawing off the folio, the way Delete does it
	void deleteEverything()
	{
		for (QGraphicsItem *item : m_diagram->items())
			item->setSelected(item->type() != CablePart::Type);
		const DiagramContent content(m_diagram, true);
		m_project->undoStack()->push(
			new DeleteQGraphicsItemCommand(m_diagram, content));
	}

	/// Take only the wires off the folio, the symbols staying put
	void deleteWires()
	{
		for (QGraphicsItem *item : m_diagram->items())
			item->setSelected(item->type() == Conductor::Type);
		const DiagramContent content(m_diagram, true);
		m_project->undoStack()->push(
			new DeleteQGraphicsItemCommand(m_diagram, content));
	}

  private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
	}

	void init()
	{
		m_project = new QETProject;
		QVERIFY(m_project);
		m_diagram = m_project->addNewDiagram();
		QVERIFY(m_diagram);
		QDomDocument definition;
		definition.setContent(QStringLiteral(
			R"(<definition type="element" link_type="simple" uuid="{5c1e0d2e-6c55-4f0e-9d7e-1b0b8f3c2a11}" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Two ends</name></names>
<description><line x1="0" y1="-10" x2="0" y2="10" style="line-style:normal;line-weight:normal;filling:none;color:black"/>
<terminal x="0" y="-20" orientation="n" uuid="{8a0f6b55-2a0e-4b4e-8c7f-0d9b3c1e5f21}"/><terminal x="0" y="20" orientation="s" uuid="{4b7d2c19-9e3a-4f61-a2c5-6e8f0a1b3d42}"/>
</description></definition>)"));
		XmlElementCollection *import =
			m_project->embeddedElementCollection();
		QVERIFY(import);
		QVERIFY(import->addElementDefinition(
			QStringLiteral("import"), QStringLiteral("twoends"),
			definition.documentElement()));
	}

	void cleanup()
	{
		delete m_project;
		m_project = nullptr;
		m_diagram = nullptr;
	}

		//The wires a cable is drawn across carry its entry
	void wiresAcrossTheCableCarryItsEntry()
	{
		const QList<Conductor *> wires = twoWires();
		Cable *cable = cableAcross(wires);
		QVERIFY(cable);
		QCOMPARE(wires.size(), 2);
		for (Conductor *wire : std::as_const(wires)) {
			const ConductorProperties p = wire->properties();
			QCOMPARE(p.m_cable_uuid, cable->uuid());
			QVERIFY(!p.m_cable.isEmpty());
		}
	}

		//With the setting on, a core is drawn in the colour its cable
		//gives it -- an IEC code or a DIN 47100 short -- and shows it in
		//its locked field; nothing of it is stored in the wire
	void coresDrawnInTheirCoreColor()
	{
		const QList<Conductor *> wires = twoWires();
		QCOMPARE(wires.size(), 2);
		Cable *cable = cableAcross(wires);
		QVERIFY(cable);
		cable->setCoreColors({QStringLiteral("BU"), QStringLiteral("gn-ge")});
		CableManager::refreshLabels(m_project);

		const QColor own = wires.at(0)->properties().color;
		const bool was = Conductor::drawsCoreColors();
		Conductor::setDrawsCoreColors(false);
		QCOMPARE(wires.at(0)->drawnColor(), own);

		Conductor::setDrawsCoreColors(true);
		QCOMPARE(ConductorColorCodes::coreColor(wires.at(0)->properties()),
				 QStringLiteral("BU"));
		QCOMPARE(wires.at(0)->drawnColor(),
				 ConductorColorCodes::find(QStringLiteral("BU"))->color);
		const auto *earth = ConductorColorCodes::findCoreColor(
			ConductorColorCodes::coreColor(wires.at(1)->properties()));
		QVERIFY(earth);
		QCOMPARE(earth->code, QStringLiteral("GNYE"));
		QCOMPARE(wires.at(1)->drawnColor(), earth->color);
		QVERIFY(wires.at(0)->properties().m_wire_color.isEmpty());
		QCOMPARE(wires.at(0)->properties().color, own);

			//The locked colour field shows the colour and its swatch
		{
			ConductorPropertiesWidget form(wires.at(1)->properties());
			auto *swatch = form.findChild<QAction *>(QStringLiteral("core_color_swatch"));
			QVERIFY(swatch);
			QVERIFY(swatch->toolTip().startsWith(QLatin1String("GNYE")));
			form.setProperties(ConductorProperties());
			QVERIFY(!form.findChild<QAction *>(QStringLiteral("core_color_swatch")));
		}

			//No core any more: its own colour again
		ConductorProperties free;
		QCOMPARE(ConductorColorCodes::coreColor(free), QString());
		QVERIFY(!ConductorColorCodes::findCoreColor(QStringLiteral("free text")));
		QCOMPARE(ConductorColorCodes::findCoreColor(QStringLiteral(" sw "))->code,
				 QStringLiteral("BK"));
		Conductor::setDrawsCoreColors(was);
	}

	/// Core colours and the numbers of terminals above the line
	void coresGoUnderTheLineWhenATextIsInTheWay()
	{
		const auto clean = qScopeGuard([]() {QetSettings::setCableCoresClearOfTexts(false);});
		Cable *cable = cableAcross(twoWires());
		QVERIFY(cable);
		cable->setCoreColors({QStringLiteral("BU"), QStringLiteral("RD")});
		CablePart *part = nullptr;
		for (QGraphicsItem *item : m_diagram->items())
			if (item->type() == CablePart::Type) part = static_cast<CablePart *>(item);
		QVERIFY(part);
			//Where the core colours stand: all above, all under, or mixed
		const auto side = [part]() {
			int above = 0, under = 0;
			for (const auto &text : part->drawnTexts())
				if (text.what == QLatin1String("core"))
					(text.rect.bottom() < 200 ? above : under)++;
			return QStringLiteral("%1/%2").arg(above).arg(under);
		};
		QCOMPARE(side(), QStringLiteral("2/0"));
			//Off, a long colour takes no place under the line
		const qreal bottom = part->boundingRect().bottom();
		cable->setCoreColors({QStringLiteral("green-yellow-long"), QStringLiteral("RD")});
		QCOMPARE(part->boundingRect().bottom(), bottom);
		cable->setCoreColors({QStringLiteral("BU"), QStringLiteral("RD")});
		auto *number = new IndependentTextItem(QStringLiteral("X1:1"));
		m_diagram->addItem(number);
		number->setPos(85, 180);
			//Off: they stay, as before
		QCOMPARE(side(), QStringLiteral("2/0"));
		QetSettings::setCableCoresClearOfTexts(true);
			//One is in the way: the whole row goes, and is drawn there
		QCOMPARE(side(), QStringLiteral("0/2"));
		QVERIFY(part->boundingRect().contains(part->shape().boundingRect()));
			//A text in the way on both sides: back above
		auto *second = new IndependentTextItem(QStringLiteral("X1:1"));
		m_diagram->addItem(second);
		second->setPos(85, 200);
		QCOMPARE(side(), QStringLiteral("2/0"));
		second->setPos(400, 400);
		QCOMPARE(side(), QStringLiteral("0/2"));
			//A distance chosen by hand is kept
		CableProperties properties = cable->properties();
		properties.core_offset = QPointF(0, -1);
		cable->setProperties(properties);
		QCOMPARE(side(), QStringLiteral("2/0"));
		properties.core_offset = QPointF();
		cable->setProperties(properties);
		QCOMPARE(side(), QStringLiteral("0/2"));
			//The text gone, painting alone brings them back, and the mouse
			//finds them there
		const auto place = [part]() {
			for (const auto &text : part->drawnTexts())
				if (text.what == QLatin1String("core")) return text.rect.center();
			return QPointF();
		};
		const QPointF under = place();
		number->setPos(400, 300);
		QVERIFY(part->shape().contains(under));
		QImage image(500, 500, QImage::Format_ARGB32);
		QPainter painter(&image);
		m_diagram->render(&painter);
		QVERIFY(!part->shape().contains(under));
		QVERIFY(part->shape().contains(place()));
		QCOMPARE(side(), QStringLiteral("2/0"));
	}

		//Deleting the symbols takes their wires away, but the marks of
		//the cores stay on the line: they are drawn from the core, and
		//the core is what is left of the wire the line crossed
	void deletedWiresLeaveTheirCoresOnTheCable()
	{
		const QList<Conductor *> wires = twoWires();
		Cable *cable = cableAcross(wires);
		QVERIFY(cable);
		QCOMPARE(wires.size(), 2);
		const QUuid first = wires.at(0)->uuid();

		deleteEverything();
		QVERIFY(conductors().isEmpty());

		QCOMPARE(cable->usedCores().size(), 2);
		QCOMPARE(cable->core(0).conductor, first);
			//Both marks are still drawn on the line: that is what
			//is left of the wires they used to stand on
		const QUuid line = cable->parts().first().uuid;
		for (const CableCore &core : cable->usedCores()) {
			QCOMPARE(core.part, line);
		}
	}

		//A wire drawn afterwards across the same place of the same line
		//takes the core whose mark it stands under: the cable field is
		//written without the cable having to be moved first
	void aNewWireAcrossTheCableTakesTheCoreLeftBehind()
	{
		Cable *cable = cableAcross(twoWires());
		QVERIFY(cable);
		deleteEverything();
		QVERIFY(conductors().isEmpty());

		Conductor *replacement = wiredPair(100);
		QVERIFY(replacement);

		QCOMPARE(replacement->properties().m_cable_uuid, cable->uuid());
		QCOMPARE(replacement->properties().m_cable_slot, 0);
		QVERIFY(!replacement->properties().m_cable.isEmpty());
	}

		//The same for the second wire: each mark is taken by the wire
		//which comes to stand under it, never by two at once
	void bothMarksAreTakenByTheirOwnWireAgain()
	{
		Cable *cable = cableAcross(twoWires());
		QVERIFY(cable);
		deleteEverything();

		Conductor *first = wiredPair(100);
		Conductor *second = wiredPair(140);
		QVERIFY(first && second);

		QCOMPARE(first->properties().m_cable_uuid, cable->uuid());
		QCOMPARE(second->properties().m_cable_uuid, cable->uuid());
		const int first_slot = first->properties().m_cable_slot;
		const int second_slot = second->properties().m_cable_slot;
		QVERIFY(first_slot != second_slot);
	}

		//Taking the new wire back leaves the marks standing, and
		//putting the deleted wires back gives them their entry again:
		//the entry follows whichever wire stands under the mark
	void undoGivesTheEntryBackToTheWireItCameFrom()
	{
		const auto pair = symbolPair(100);
		Conductor *original = wireBetween(pair.first, pair.second);
		QVERIFY(original);

		Cable *cable = cableAcross({original});
		QVERIFY(cable);
		QCOMPARE(original->properties().m_cable_uuid, cable->uuid());

		deleteWires();
		QVERIFY(conductors().isEmpty());

		Conductor *replacement = wireBetween(pair.first, pair.second);
		QVERIFY(replacement);
		QCOMPARE(replacement->properties().m_cable_uuid, cable->uuid());

			//The wire of the delete is back, the drawn one is gone
		m_project->undoStack()->undo();
		m_project->undoStack()->undo();
		QVERIFY(conductors().contains(original));
		QVERIFY(!conductors().contains(replacement));
		QCOMPARE(original->properties().m_cable_uuid, cable->uuid());
		QVERIFY(!original->properties().m_cable.isEmpty());
	}
};

QET_APP_TEST_MAIN(tst_cableorphan)
#include "tst_cableorphan.moc"
