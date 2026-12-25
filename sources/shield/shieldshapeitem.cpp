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
#include "shieldshapeitem.h"
#include "shieldconnection.h"

#include <conductorcolorcodes.h>
#include <autoconnect.h>
#include <conductorproperties.h>
#include <diagram.h>
#include <cable/cablemanager.h>
#include "diagramevent/diagrameventaddshield.h"
#include <qetgraphicsitem/conductor.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/terminal.h>
#include <TerminalStrip/realterminal.h>
#include <TerminalStrip/terminalstrip.h>
#include <TerminalStrip/GraphicsItem/terminalstripitem.h>
#include <qet.h>
#include <qetproject.h>
#include <undocommand/changeelementdatacommand.h>
#include <PropertiesEditor/propertieseditordialog.h>
#include <dataBase/projectdatabase.h>
#include <ui/shieldpropertieswidget.h>

#include <QCoreApplication>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QTimer>
#include <QUndoCommand>

#include <cmath>

namespace {

	/**
		Tell the strips of @a folio to draw again: what a shield brings
		or takes away -- its ring, the earth it goes to, its mark --
		is drawn by them. Diagram::refreshTerminalStrips() is the
		refresh for wires above a strip and does nothing while those
		are switched off, which has nothing to do with a shield.
	*/
	void refreshStripsOf(Diagram *folio)
	{
		if (!folio)
			return;
		for (QGraphicsItem *item : folio->items()) {
			if (item && item->type() == TerminalStripItem::Type)
				static_cast<TerminalStripItem *>(item)->refreshGeometry();
		}
	}

		//Every shield of the session, so the folio can say which one a
		//symbol belongs to without walking every folio of the project
		//each time a symbol is moved
	QList<QPointer<ShieldShapeItem>> &shieldsInSession()
	{
		static QList<QPointer<ShieldShapeItem>> all;
		return all;
	}
}

/**
	@brief ShieldShapeItem::ShieldShapeItem
	Build the ring of one shield: an ellipse drawn dash-dot, the way a
	shield is drawn, with no filling -- the ring only marks the cable.
*/
ShieldShapeItem::ShieldShapeItem(const QPointF &p1, const QPointF &p2, QGraphicsItem *parent) :
	QetShapeItem(p1, p2, QetShapeItem::Ellipse, parent)
{
	QPen dash_dot = pen();
	dash_dot.setStyle(Qt::DashDotLine);
	setPen(dash_dot);
	setBrush(Qt::NoBrush);
	shieldsInSession().append(this);
}

ShieldShapeItem::~ShieldShapeItem()
{
	shieldsInSession().removeAll(QPointer<ShieldShapeItem>(this));
}

/**
	@brief ShieldShapeItem::isShieldXml
	@return true when @a e is a shape written as a shield, so a folio
	reads it back as a ShieldShapeItem and not as a plain ellipse
*/
bool ShieldShapeItem::isShieldXml(const QDomElement &e)
{
	return e.tagName() == QLatin1String("shape")
			&& e.attribute(QStringLiteral("shield")) == QLatin1String("true");
}

/**
	@brief ShieldShapeItem::fromXml
	The geometry, pen, brush, uuid and transform are the shape's own
	(QetShapeItem::fromXml()); the shield only adds what it shields and
	whence it is wired. The connection point itself is looked up once the
	shield is on a folio -- the symbols of that folio may not all be read
	in yet.
*/
bool ShieldShapeItem::fromXml(const QDomElement &e)
{
	if (!QetShapeItem::fromXml(e))
		return false;
	m_cable_uuid = QUuid(e.attribute(QStringLiteral("cable_uuid")));
		//The names in English, and only those: a name written into a
		//file stays in the format for ever. The German names these had
		//while the pull request was open were never released -- no file
		//outside this branch ever carried them
	m_connection_uuid = QUuid(e.attribute(QStringLiteral("connection_uuid")));
	m_connection_offset = QPointF(
				e.attribute(QStringLiteral("connection_x")).toDouble(),
				e.attribute(QStringLiteral("connection_y")).toDouble());
	m_connection_point = nullptr;
	m_lookup_pending = true;
	return true;
}

QDomElement ShieldShapeItem::toXml(QDomDocument &document) const
{
	QDomElement result = QetShapeItem::toXml(document);
	result.setAttribute(QStringLiteral("shield"), QStringLiteral("true"));
	if (!m_cable_uuid.isNull())
		result.setAttribute(QStringLiteral("cable_uuid"), m_cable_uuid.toString());
		//The identity of the connection point as it stands now: a symbol
		//read in may have been given a new one since, and the place it
		//stands is what finds it again when the identity means nothing
		//to the folio it is read into
	const QUuid connection_id = m_connection_point ? m_connection_point->uuid() : m_connection_uuid;
	if (!connection_id.isNull())
		result.setAttribute(QStringLiteral("connection_uuid"), connection_id.toString());
	const QPointF offset = connectionPointOffset();
	result.setAttribute(QStringLiteral("connection_x"), QString::number(offset.x(), 'f', 1));
	result.setAttribute(QStringLiteral("connection_y"), QString::number(offset.y(), 'f', 1));
	return result;
}

void ShieldShapeItem::setCableUuid(const QUuid &uuid)
{
	if (m_cable_uuid == uuid)
		return;
	m_cable_uuid = uuid;
		//The ring is drawn around the cable of this shield, so the
		//strips have to draw again whether one appears or goes away
	refreshStripsOf(diagram());
	emit shieldChanged();
}

/**
	@brief ShieldShapeItem::setConnectionPoint
	Take @a element as the connection point of this shield. The identity
	stays saved even when the symbol goes away, so an undo which brings
	it back finds this shield again.
*/
void ShieldShapeItem::setConnectionPoint(Element *element)
{
	if (m_connection_point == element)
		return;
	prepareGeometryChange();
	m_connection_point = element;
	if (element) {
		m_connection_uuid = element->uuid();
		m_connection_offset = connectionPointOffset();
	}
	m_lookup_pending = false;
	tookConnectionPoint();
}

QPointF ShieldShapeItem::lineEnd() const
{
	return m_connection_point ? m_connection_point->pos() : QPointF();
}

/**
	@brief ShieldShapeItem::connectionPointOffset
	@return where the connection point stands, from the middle of the
	ring: where it stands now when this shield holds it, and where it
	stood when the shield was last saved when it does not -- that place
	is what finds the symbol again in a folio which reads the shield in
	with identities it has never seen, a copy pasted in.
*/
QPointF ShieldShapeItem::connectionPointOffset() const
{
	if (!m_connection_point)
		return m_connection_offset;
	return m_connection_point->pos() - mapToScene(rect().center());
}

QPointF ShieldShapeItem::ringPointTowards(const QRectF &rect, const QPointF &towards_point)
{
	const QRectF ring = rect.normalized();
	const QPointF middle = ring.center();
	const qreal rx = ring.width() / 2.0;
	const qreal ry = ring.height() / 2.0;
	if (rx <= 0.0 || ry <= 0.0)
		return middle;

	const QPointF towards = towards_point - middle;
	if (towards.isNull())
		return middle;
		//The ellipse point in that direction: scale the direction by the
		//radii so it lands on the ring rather than in its bounding box
	const qreal k = std::hypot(towards.x() / rx, towards.y() / ry);
	if (k <= 0.0)
		return middle;
	return middle + towards / k;
}

/**
	@brief ShieldShapeItem::lineStart
	@return the point of the ring which faces the connection point: where the
	line to it begins, worked out from the ellipse rather than saved, so
	the line reaches the ring however the ring is shaped or turned
*/
QPointF ShieldShapeItem::lineStart() const
{
	if (!m_connection_point)
		return QPointF();
	return ringPointTowards(rect(), mapFromScene(lineEnd()));
}

QRectF ShieldShapeItem::boundingRect() const
{
	QRectF bounds = QetShapeItem::boundingRect();
	const QPointF start = lineStart();
	if (start.isNull())
		return bounds;
	return bounds.united(QRectF(start, mapFromScene(lineEnd()))
						 .normalized().adjusted(-6, -6, 6, 6));
}

QPainterPath ShieldShapeItem::shape() const
{
	QPainterPath path = QetShapeItem::shape();
	const QPointF start = lineStart();
	if (start.isNull())
		return path;

	QPainterPath line;
	line.moveTo(start);
	line.lineTo(mapFromScene(lineEnd()));
		//Pickable over its whole length, a little wider than the line
		//itself, so a thin dash-dot line is not a target the user has
		//to aim at
	QPainterPathStroker stroker;
	stroker.setWidth(qMax(pen().widthF(), 4.0) + 4.0);
	stroker.setJoinStyle(Qt::RoundJoin);
	return path.united(stroker.createStroke(line));
}

/**
	@brief ShieldShapeItem::paint
	Draw the ring as the shape always has, then the line from the ring
	to the connection point, in the same pen: what is drawn as one thing
	is drawn in one line style
*/
void ShieldShapeItem::paint(QPainter *painter,
							const QStyleOptionGraphicsItem *option,
							QWidget *widget)
{
	QetShapeItem::paint(painter, option, widget);

	const QPointF start = lineStart();
	if (start.isNull())
		return;
	painter->save();
	painter->setPen(pen());
	painter->drawLine(start, mapFromScene(lineEnd()));
	painter->restore();
}

/**
	@brief ShieldShapeItem::editProperty
	The shield has one thing to say about itself -- which way its
	connection point faces -- plus which cable it shields. The
	properties of an ordinary shape, its material and its transform, are
	not offered here: a shield is the ring of a cable, nothing else.
*/
void ShieldShapeItem::editProperty()
{
	if (diagram() && diagram()->isReadOnly())
		return;

	PropertiesEditorDialog dialog(new ShieldPropertiesWidget(this),
								  diagram() ? diagram()->views().value(0) : nullptr);
	dialog.exec();
}

QVariant ShieldShapeItem::itemChange(GraphicsItemChange change, const QVariant &value)
{
	const QVariant done = QetShapeItem::itemChange(change, value);
	if (change == ItemSceneHasChanged) {
		if (diagram()) {
				//On a folio now: hear the symbols coming and going
				//there, and find the one this shield was drawn with
			watchDiagram(diagram());
			resolveConnectionPoint();
				//The strips of this folio draw what the shield brings
				//with it: its ring, and the earth if it goes there
			refreshStripsOf(diagram());
		} else {
				//Leaving the folio: whatever a terminal strip says
				//about this shield may not be true of it any more, and
				//the folio it was on is still the one to ask
			settleStripFlagsLater();
				//... and that folio has to draw without this shield,
				//whether or not a mark changed
			refreshStripsOf(m_watched);
			watchDiagram(nullptr);
		}
	}
	return done;
}

/**
	@brief ShieldShapeItem::watchDiagram
	Hear the symbols @a diagram gains and loses, so the line to the
	connection point follows it: a symbol brought back by an undo draws
	the line again, a symbol taken away takes the line with it. Only one
	folio at a time -- this shield is on that one.
*/
void ShieldShapeItem::watchDiagram(Diagram *diagram)
{
	if (m_watched == diagram)
		return;
	if (m_watched)
		disconnect(m_watched, nullptr, this, nullptr);
	m_watched = diagram;
	if (!diagram)
		return;

	connect(diagram, &Diagram::elementAdded, this, [this](Element *added) {
		if (m_connection_point || m_connection_uuid.isNull() || !added
			|| added->uuid() != m_connection_uuid)
			return;
		prepareGeometryChange();
		m_connection_point = added;
		m_connection_offset = connectionPointOffset();
		m_lookup_pending = false;
		tookConnectionPoint();
	});
	connect(diagram, &Diagram::elementRemoved, this, [this](Element *removed) {
		if (!removed || removed != m_connection_point)
			return;
			//The identity is kept: an undo which brings the symbol back
			//draws the line to it again
		prepareGeometryChange();
		m_connection_point = nullptr;
		update();
		emit shieldChanged();
			//Whatever the strip said about this shield is not true
			//of it any more
			settleStripFlagsLater();
	});
}

void ShieldShapeItem::resolveConnectionPoint()
{
	if (m_connection_point || m_connection_uuid.isNull())
		return;

	Diagram *fol = diagram();
	if (!fol)
		return;

	for (Element *candidate : fol->elements()) {
		if (candidate && candidate->uuid() == m_connection_uuid) {
			prepareGeometryChange();
			m_connection_point = candidate;
			m_connection_offset = connectionPointOffset();
			m_lookup_pending = false;
			tookConnectionPoint();
			return;
		}
	}

		//A symbol pasted in carries a new identity: the one standing
		//where this shield saved it standing is the same connection
		//point, and it says so from now on. Only asked of a shield just
		//read in, and only once: any other shield without its symbol has
		//lost it, and must not take a stranger for it
	if (!m_lookup_pending)
		return;
	m_lookup_pending = false;

	const QPointF wanted = mapToScene(rect().center()) + m_connection_offset;
	for (Element *candidate : fol->elements()) {
		if (candidate && (candidate->pos() - wanted).manhattanLength() <= 4.0) {
			prepareGeometryChange();
			m_connection_point = candidate;
			m_connection_uuid = candidate->uuid();
			m_connection_offset = connectionPointOffset();
			tookConnectionPoint();
			return;
		}
	}
}

/**
	@brief ShieldShapeItem::tookConnectionPoint
	The shield holds its connection point: hear the wires which arrive
	there, style the ones already standing on it, and say that the
	shield changed.
*/
void ShieldShapeItem::tookConnectionPoint()
{
	watchConnectionPointTerminals();
	markShieldWires();
	settleStripFlagsOnceRead();
	update();
	emit shieldChanged();
}

/**
	@brief ShieldShapeItem::settleStripFlagsOnceRead
	Tell the terminal strips which terminal this shield lands on, for a
	shield whose connection point stands on a folio which is being read.

	A project read back from its file has the wires of its shields
	already: nothing which fires for a wire arriving now ever runs for
	them, so without this the marks were only ever written for a shield
	drawn while the project was open, and a shield read in was drawn
	without its ring. The changes are applied without a step of their
	own: being read is not a change anybody made, and a project must
	not ask to be saved when it is closed just because it was opened.
	Nothing is done for a shield which is being drawn or pasted -- the
	step that shield belongs to holds the marks then.
*/
void ShieldShapeItem::settleStripFlagsOnceRead()
{
	if (!diagram() || !diagram()->project())
		return;
	const QPointer<QETProject> project = diagram()->project();
	const projectDataBase *database = project->dataBase();
	const bool reading = project->state() == QETProject::ProjectParsingRunning
			|| (database && database->isBuildingFolio());
	if (!reading)
		return;

	QTimer::singleShot(0, this, [project]() {
		if (project)
			settleStripFlagsWithoutAStep(project);
	});
}

/**
	@brief ShieldShapeItem::watchConnectionPointTerminals
	Hear the wires which arrive on this shield's connection point, so
	one drawn there is drawn the way a shield is drawn. Connected once
	per terminal (Qt::UniqueConnection); a connection left over from an
	earlier connection point is harmless, markShieldWire() asks whether
	the wire really ends on this symbol before it touches it.
*/
void ShieldShapeItem::watchConnectionPointTerminals()
{
	if (!m_connection_point)
		return;
	for (Terminal *terminal : m_connection_point->terminals()) {
		connect(terminal, &Terminal::conductorWasAdded, this,
				&ShieldShapeItem::markShieldWire, Qt::UniqueConnection);
		connect(terminal, &Terminal::conductorWasRemoved, this,
				&ShieldShapeItem::settleStripFlagsLater,
				Qt::UniqueConnection);
	}
		//Turned or moved, the point may stand in line with a terminal
		//it faces now -- the moment the project's automatic wiring
		//connects it, as it does for a symbol placed or moved by hand
	connect(m_connection_point, &QGraphicsObject::xChanged,
			this, &ShieldShapeItem::settleConnection);
	connect(m_connection_point, &QGraphicsObject::yChanged,
			this, &ShieldShapeItem::settleConnection);
	connect(m_connection_point, &QGraphicsObject::rotationChanged,
			this, &ShieldShapeItem::settleConnection);
}

/**
	@brief ShieldShapeItem::settleConnection
	The connection point turned or moved: wire it the way the project
	wires whatever else is placed or moved, if the project wires
	anything at all.

	Deferred to the next turn of the event loop, because this runs while
	the move or the turn is still being applied, and the wire is a step
	of its own. What the step holds decides whether it is pushed at all:
	a step with no child changed nothing, and an empty step would only
	be noise in the undo history.
*/
void ShieldShapeItem::settleConnection()
{
	if (!m_connection_point || !diagram() || !diagram()->project())
		return;
	QETProject *project = diagram()->project();
	const projectDataBase *database = project->dataBase();
		//A folio being read keeps the connections it was saved with
	if (project->state() == QETProject::ProjectParsingRunning
		|| (database && database->isBuildingFolio()))
		return;
	if (!AutoConnect::isOn(diagram()) && !project->autoConductor())
		return;

	const QPointer<Element> point = m_connection_point;
	QTimer::singleShot(0, this, [this, point]() {
		if (!point || point != m_connection_point || !diagram())
			return;
		auto *step = new QUndoCommand(
					tr("Connect the connection point of a shield"));
		ShieldConnection::wireConnectionPoint(diagram()->project(),
											 diagram(), point, step);
		//The mark belongs to the same step as the wire it follows
		//from: one undo takes both away
		settleStripFlags(diagram()->project(), step);
		if (step->childCount() == 0) {
			delete step;
			return;
		}
		diagram()->undoStack().push(step);
	});
}

/**
	@brief ShieldShapeItem::markShieldWires
	The wires already standing on the connection point: they arrived
	before this shield could hear them, because the automatic wiring of
	the project runs while the connection point is being placed.
*/
void ShieldShapeItem::markShieldWires()
{
	if (!m_connection_point)
		return;
	for (Terminal *terminal : m_connection_point->terminals()) {
		for (Conductor *conductor : terminal->conductors())
			markShieldWire(conductor);
	}
}

/**
	@brief ShieldShapeItem::markShieldWire
	Draw @a conductor the way a shield is drawn: black and dash-dot,
	the pattern of the ring. Only a wire which
	arrives now is restyled -- one read in with the project keeps the
	style it was saved with, so a project opened again looks the way it
	was left.
*/
void ShieldShapeItem::markShieldWire(Conductor *conductor)
{
	if (!conductor || !m_connection_point || !diagram() || !diagram()->project())
		return;
		//A wire read in with the project keeps the style it was saved
		//with: a folio being built -- from a file, or lazily when it is
		//first shown -- is not a wire arriving now
	QETProject *project = diagram()->project();
	const projectDataBase *database = project->dataBase();
	if (project->state() == QETProject::ProjectParsingRunning
		|| (database && database->isBuildingFolio()))
		return;
		//A connection left over from an earlier connection point of
		//this shield may still be hooked up: only a wire which ends on
		//this symbol's terminals is one of the shield's
	if (!m_connection_point->terminals().contains(conductor->terminal1)
		&& !m_connection_point->terminals().contains(conductor->terminal2))
		return;

		//The wire says it arrived while it is still being built -- it
		//has no text of its own yet, and its properties are written to
		//that text -- so it is styled once the creation it belongs to
		//is through, in the same run of the event loop
	const QPointer<Conductor> wire = conductor;
	QTimer::singleShot(0, this, [this, wire]() {
			//The ring can be gone in the same run of the event loop
			//this arrives in: deleting it and having a wire arrive at
			//once used to ask the folio of a shield which has none
		if (!wire || !m_connection_point || !diagram())
			return;
		if (!m_connection_point->terminals().contains(wire->terminal1)
			&& !m_connection_point->terminals().contains(wire->terminal2))
			return;

			//Black and dash-dot, the way the ring itself is drawn:
			//the shield is marked by its pattern, not by a colour of
			//its own. From the stored properties and not from the
			//wire's own copy: that copy can be behind what the drawing
			//shows -- a cable reference which only the store holds --
			//and writing it back would take that reference away again
		ConductorProperties properties = wire->properties();
			//The wire says where the shield lands, whether it needed
			//restyling or not: a wire already drawn the way a shield
			//is drawn settles all the same, or a project whose wire
			//was saved already styled never got its mark
		settleStripFlagsWithoutAStep(diagram()->project());
		if (properties.style == Qt::DashDotLine && !properties.m_bicolor
			&& properties.color == QColor(Qt::black))
			return;
		properties.style = Qt::DashDotLine;
		properties.m_bicolor = false;
		properties.color = QColor(Qt::black);
		wire->setProperties(properties);
	});
}

/**
	@brief ShieldShapeItem::settleStripFlagsLater
	The same as settleStripFlags(), once the change it follows is
	through: this runs from signals which fire while a wire or a symbol
	is still being changed, and the strips may only be told once that is
	done. The folio holds the call, so it still runs when this shield
	is the thing that went away.
*/
void ShieldShapeItem::settleStripFlagsLater()
{
	const QPointer<Diagram> folio = m_watched;
	if (!folio || !folio->project())
		return;
	const QPointer<QETProject> project = folio->project();
		//This shield's cable goes into the answer whatever happens: if
		//this shield is the thing going away, its mark has to go too
	const QUuid cable = m_cable_uuid;
	QTimer::singleShot(0, folio.data(), [project, cable]() {
		if (project)
			settleStripFlagsWithoutAStep(project, {cable});
	});
}

/**
	@brief ShieldShapeItem::landingElement
	@return the element the wire from the connection point ends on --
	where this shield comes down -- or null when the connection point is
	not wired. What a terminal strip reads to tell a shield which lands
	on one of its terminals from one which goes to PE.
*/
Element *ShieldShapeItem::landingElement() const
{
	Element *point = m_connection_point.data();
	if (!point || point->terminals().isEmpty()) {
		return nullptr;
	}
	Terminal *here = point->terminals().first();
		//Only a wire standing on the folio this shield stands on is
		//its connection: a shield carried to another folio leaves its
		//old wire behind, and that wire still ends on this point. A
		//wire which is not on a folio yet belongs to the step being
		//built around this shield and counts just the same
	Conductor *wire = nullptr;
	for (Conductor *candidate : here->conductors()) {
		if (candidate
			&& (candidate->diagram() == diagram() || !candidate->diagram())) {
			wire = candidate;
			break;
		}
	}
	if (!wire) {
		return nullptr;
	}
	Terminal *far_end = wire->terminal1 == here ? wire->terminal2
												: wire->terminal1;
	Element *landing = far_end ? far_end->parentElement() : nullptr;

		//A report is a link, not an end: the shield goes on through
		//it -- across folios too -- to its partner, and from there
		//along the wire that partner is wired with, until something
		//which is no report stands at the other end. Capped, because
		//a pair of reports points at each other, and an unlinked
		//report is an end like any other piece
	QSet<Element *> seen;
	for (int hop = 0 ; landing && hop < 8 ; ++hop) {
		if (!(landing->linkType() & Element::AllReport)
			|| seen.contains(landing)) {
			break;
		}
		seen.insert(landing);

		Element *partner = nullptr;
		for (Element *candidate : landing->linkedElements()) {
			if (candidate && !seen.contains(candidate)) {
				partner = candidate;
				break;
			}
		}
		if (!partner) {
			break;
		}

		Element *beyond = nullptr;
		for (Terminal *pin : partner->terminals()) {
			if (!pin)
				continue;
			for (Conductor *next : pin->conductors()) {
				if (!next)
					continue;
				Terminal *other = next->terminal1 == pin ? next->terminal2
														 : next->terminal1;
				if (other && other->parentElement()) {
					beyond = other->parentElement();
					break;
				}
			}
			if (beyond)
				break;
		}
			//Wired on: that is where the shield comes down. Not
			//wired on: the partner report itself is the end
		landing = beyond ? beyond : partner;
	}
	return landing;
}

/**
	@brief ShieldShapeItem::isShieldWire
	@param conductor : a wire of a terminal
	@return true when the wire is the one from the connection point of
	a shield: the terminal strips draw that as the shield's stub under
	the strip, with its ring, and must not draw it above as a wire of
	the terminal's own
*/
bool ShieldShapeItem::isShieldWire(const Conductor *conductor)
{
	if (!conductor)
		return false;
	for (const auto &shield : shieldsInSession()) {
		if (!shield || !shield->m_connection_point)
			continue;
		for (Terminal *pin : shield->m_connection_point->terminals()) {
			if (conductor->terminal1 == pin || conductor->terminal2 == pin)
				return true;
		}
	}
	return false;
}

/**
	@brief ShieldShapeItem::shieldsInProject
	@param project : the project whose folios are looked at
	@return the shields drawn on the folios of @a project, the ones a
	terminal strip of that project asks to find those of its own cables.
	Nothing when @a project is null.
*/
QList<ShieldShapeItem *> ShieldShapeItem::shieldsInProject(QETProject *project)
{
	QList<ShieldShapeItem *> shields;
	if (!project) {
		return shields;
	}
	for (const auto &shield : shieldsInSession()) {
		if (!shield || !shield->diagram()
			|| shield->diagram()->project() != project) {
			continue;
		}
		shields.append(shield.data());
	}
	return shields;
}

/**
	@brief ShieldShapeItem::adoptCablesUnderTheirRings
	Give every shield of @a project which has no cable the one cable
	standing under its ring: a shield drawn before its cable, or one
	whose cable was deleted -- the window reads none for it, its field
	still names a cable which is gone -- until one comes. The ring is
	drawn around a cable, and nothing stands around a shield whose
	cable is not there, so a cable pulled in afterwards is taken up
	here, the same one the tool would have offered when the shield was
	drawn over it.

	Nothing is done while a folio is being read: a shield saved
	without a cable keeps it that way, and is not given one just
	because a cable runs under its ring now.

	@param project : the project whose shields are asked
*/
void ShieldShapeItem::adoptCablesUnderTheirRings(QETProject *project)
{
	if (!project)
		return;
	const projectDataBase *database = project->dataBase();
	if (project->state() == QETProject::ProjectParsingRunning
		|| (database && database->isBuildingFolio()))
		return;

	for (auto *shield : shieldsInProject(project)) {
		if (!shield->diagram())
			continue;
		const QUuid have = shield->cableUuid();
			//A shield whose cable is still there is shield of that
			//cable. One whose cable was deleted says none in the window
			//and is shield of nothing -- its field still names a cable
			//which is gone, and that must not keep it from taking up
			//the new one standing under its ring now
		if (!have.isNull() && CableManager::cableByUuid(project, have))
			continue;
		const QVector<QUuid> found = DiagramEventAddShield::cablesUnder(
					shield->diagram(), shield->rect().normalized());
			//One cable under the ring is the one it shields; several
			//are left to the user, who names them in the window
		if (found.size() == 1)
			shield->setCableUuid(found.first());
		else if (!have.isNull())
				//The cable it named is gone and no new one stands
				//under the ring: say so instead of naming a dead cable
			shield->setCableUuid(QUuid());
	}
}

/**
	@brief ShieldShapeItem::settleStripFlagsWithoutAStep
	The marks of @a project worked out and applied with no step of their
	own: the marks are read from the shields every time, so they need no
	history of their own -- and a step pushed from a deferred call would
	take the redo history of whoever undid something away, which is
	exactly what a redo of a wire runs into.

	@param leaving : cables of shields on their way out of the project,
	so their marks go with them
*/
void ShieldShapeItem::settleStripFlagsWithoutAStep(QETProject *project,
												   const QSet<QUuid> &leaving)
{
	if (!project)
		return;
	auto *step = new QUndoCommand(tr("Update the shield of a cable"));
	settleStripFlags(project, step, leaving);
	const bool changed = step->childCount() > 0;
	if (changed) {
		step->redo();
			//Not on the undo stack, so the stack cannot say the
			//project was changed -- it is said here instead
		project->setModified(true);
	}
	delete step;
}

/**
	@brief ShieldShapeItem::settleStripFlags
	Tell the terminal strips of @a project which terminal the shields
	of this project land on: the terminal at the far end of the wire
	from a shield's connection point becomes the shield of that cable
	in its strip, which is what the strip draws the ring from. A terminal
	marked for a cable which has a shield of this project loses the
	mark again when that shield does not land on it any more: it was
	moved away, its wire was taken off, or it was deleted. A terminal
	marked by hand -- for a cable no shield of this project shields --
	keeps its mark.

	Only strips are read, because the mark means nothing outside one,
	and only cables a shield of this project actually shields are
	touched: a shield marked by hand in a strip, with no shield drawn
	for it, keeps its mark.

	@param project : the project whose strips are told
	@param step : the undo step to put the changes in, or null to make
	one of its own and push it -- a caller which passes its own step
	pushes it and draws the strips itself
*/
void ShieldShapeItem::settleStripFlags(QETProject *project, QUndoCommand *step,
									   const QSet<QUuid> &leaving)
{
	if (!project)
		return;

		//Where the shields of this project land: their cable, and the
		//element the wire from the connection point ends on. Which
		//cables they shield at all is the other half of the answer: a
		//mark a shield made follows that shield, while a mark nobody's
		//shield made is kept -- and a shield on its way out still
		//shields its cable, or its mark would be left behind on the
		//terminal it no longer lands on
	QHash<QUuid, Element *> landing;
	QSet<QUuid> shielded;
	for (auto *shield : shieldsInProject(project)) {
		if (shield->cableUuid().isNull())
			continue;
		shielded.insert(shield->cableUuid());
		if (Element *where = shield->landingElement())
			landing.insert(shield->cableUuid(), where);
	}
	shielded.unite(leaving);

	const bool own_step = (step == nullptr);
	if (own_step)
		step = new QUndoCommand(tr("Update the shield of a cable"));
	const int before = step->childCount();
	QSet<Element *> handled;

	for (TerminalStrip *strip : project->terminalStrip()) {
		if (!strip)
			continue;
		for (const auto &real : strip->realTerminals()) {
			Element *element = real->element();
				//A spare terminal has no element to hold the mark, and
				//one element is one mark however many terminals it has
			if (!element || handled.contains(element))
				continue;
			handled.insert(element);

				//Which shield of this project, if any, lands here
			QUuid landing_cable;
			for (auto it = landing.constBegin(); it != landing.constEnd(); ++it) {
				if (it.value() == element) {
					landing_cable = it.key();
					break;
				}
			}

			ElementData data = element->elementData();
			const bool marked = QET::infoFlagIsTrue(
						data.m_informations.value(
							RealTerminal::shieldInfoKey()).toString());
			const QUuid marked_cable(data.m_informations.value(
									 RealTerminal::shieldCableInfoKey()).toString());

			if (!landing_cable.isNull()) {
					//A shield lands here: this terminal is the shield
					//of that cable, which is what the strip draws
				if (marked && marked_cable == landing_cable)
					continue;
				data.m_informations.addValue(RealTerminal::shieldInfoKey(),
											 QStringLiteral("true"));
				data.m_informations.addValue(RealTerminal::shieldCableInfoKey(),
											 landing_cable.toString());
			} else if (marked && shielded.contains(marked_cable)) {
					//Marked for a cable which has a shield of this
					//project but whose shield does not land here: it was
					//moved away, its wire was taken off, or the shield
					//itself was deleted
				data.m_informations.addValue(RealTerminal::shieldInfoKey(),
											 QString());
				data.m_informations.addValue(RealTerminal::shieldCableInfoKey(),
											 QString());
			} else {
					//Nothing a shield of this project says about this
					//terminal: a shield marked by hand keeps its mark
				continue;
			}

			new ChangeElementDataCommand(element, data, step);
		}
	}

	const bool changed = step->childCount() > before;
	if (own_step) {
		if (!changed) {
			delete step;
			return;
		}
		project->undoStack()->push(step);
	}
	if (!changed)
		return;

		//Told once the step it belongs to has been applied, so the
		//strips read the mark as it now stands
	const QPointer<QETProject> project_ptr = project;
	QTimer::singleShot(0, project, [project_ptr]() {
		if (!project_ptr)
			return;
		for (Diagram *folio : project_ptr->diagrams())
			refreshStripsOf(folio);
	});
}

void ShieldShapeItem::followConnectionPoint(QETProject *project, Element *moved)
{
	if (!project || !moved)
		return;
	for (const auto &shield : std::as_const(shieldsInSession())) {
		if (!shield || shield->connectionPoint() != moved)
			continue;
		if (!shield->diagram() || shield->diagram()->project() != project)
			continue;
			//The line reaches further or not as far: the bounds it was
			//drawn in are not its bounds any more
		shield->prepareGeometryChange();
		shield->update();
	}
}
