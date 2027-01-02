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
#include "diagrameventaddelement.h"
#include "../projectcheck/contactdirection.h"
#include "../projectcheck/designationside.h"
#include "../devicetype/devicetypeplacement.h"
#include "../ui/devicetypechooser.h"
#include "../ui/placelabelpartdialog.h"
#include "../utils/qetsettings.h"
#include <qetproject.h>
#include <conductorautonumerotation.h>
#include <diagram.h>
#include <undocommand/addgraphicsobjectcommand.h>
#include <undocommand/deleteqgraphicsitemcommand.h>
#include <factory/elementfactory.h>
#include <qetapp.h>
#include <qetdiagrameditor.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/conductor.h>
#include <qetgraphicsitem/terminal.h>
#include <qet.h>
#include <autobreakconductor.h>
#include <connectionsymbols.h>
#include <diagramcontent.h>
#include <autoconnect.h>
#include <QPointer>
#include <QTimer>
#include <QGraphicsLineItem>
#include <QGraphicsPathItem>
#include <QPainterPath>
#include <limits>

/**
	@brief DiagramEventAddElement::DiagramEventAddElement
	Defaut constructor
	@param location :location of diagram
	@param diagram : diagram owner of this event
	@param pos : first pos of item ( optional, by defaut QPointF(0,0) )
*/
DiagramEventAddElement::DiagramEventAddElement(ElementsLocation &location, Diagram *diagram, QPointF pos) :
	DiagramEventInterface(diagram),
	m_location(location),
	m_element(nullptr)
{
		//Check if there is an element at this location
	if (location.isElement() && location.exist())
	{
			//location is an element, we build it, if build fail,
			//m_running stay to false (by default), so this interface will be deleted at next event
		if (buildElement())
		{
			init();
			m_element -> setPos(pos);
			m_element -> displayHelpLine(true);
			m_element -> setFlag(QGraphicsItem::ItemIsSelectable, false);
			m_diagram -> addItem(m_element);
			turnToWire();
			m_running = true;

			if (!diagram->views().isEmpty()) {
				const auto qde = QETApp::diagramEditorAncestorOf(diagram->views().at(0));
				if (qde) {
					m_status_bar = qde->statusBar();
				}
			} else {
				m_status_bar.clear();
			}
		}
	}
}

/**
	@brief DiagramEventAddElement::~DiagramEventAddElement
	Destructor
	Enable context menu for each view of diagram
*/
DiagramEventAddElement::~DiagramEventAddElement()
{
	endDrag();
	if (m_element)
	{
		m_diagram->removeItem(m_element);
		m_element->deleteLater();
	}

	if (m_status_bar) {
		m_status_bar->clearMessage();
	}

	for (auto view : m_diagram->views())
		view -> setContextMenuPolicy(Qt::DefaultContextMenu);
}

/**
	@brief DiagramEventAddElement::mouseMoveEvent
	Move the element to new pos of mouse
	the event is always accepted
	@param event
*/
void DiagramEventAddElement::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
		//Pressed and dragged: copies along the drag
	if (m_element && m_pressed && (event->buttons() & Qt::LeftButton))
	{
		const QPointF to = Diagram::snapToGrid(event->scenePos());
		if (!m_dragging && QLineF(m_press_pos, to).length() >= Diagram::xGrid)
		{
			m_dragging = true;
			if (m_turned)
				m_drag_turned = m_element->rotation();
		}
		if (m_dragging) {
			updateDrag(to);
			event->setAccepted(true);
			return;
		}
	}

	if (m_element)
	{
		const auto pos_{Diagram::snapToGrid(event->scenePos())};
		if (pos_ != m_element->pos()) {
			m_element->setPos(pos_);
			turnToWire();
		}

		if (m_status_bar) {
			m_status_bar->showMessage(QString("x %1 : y %2").arg(QString::number(pos_.x()), QString::number(pos_.y())));
		}
	}
	event->setAccepted(true);
}

/**
	@brief DiagramEventAddElement::mousePressEvent
	Do nothing, but return true for not transit the event to other thing in diagram.
	the event is always accepted
	@param event
*/
void DiagramEventAddElement::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
	m_drag_cancelled = false;
	if (m_element && event->button() == Qt::LeftButton && !m_placed
		&& (AutoConnect::isOn(m_diagram)
		    || (m_diagram->project()->autoConductor() && AutoConnect::dragPlacesWithAutoConductor()))) {
		m_pressed = true;
		m_press_pos = Diagram::snapToGrid(event->scenePos());
	}
	event->setAccepted(true);
}

/**
	@brief DiagramEventAddElement::mouseReleaseEvent
	Right button finish this event (isRunning = false) and emit finish.
	Left button add an element to diagram
	the event is always accepted
	@param event
*/
void DiagramEventAddElement::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
	if (m_element)
	{
		if (event->button() == Qt::RightButton)
		{
			m_diagram->removeItem(m_element);
			m_element->deleteLater();
			m_element = nullptr;
			m_running = false;
			emit finish();
		}
		else if (event->button() == Qt::LeftButton)
		{
			if (m_drag_cancelled) {
					//The release of a drag given up with Escape places nothing
				m_drag_cancelled = false;
			} else if (m_dragging) {
				const QList<QPointF> positions = m_drag_positions;
				endDrag();
				addElements(positions);
			} else {
				endDrag();
				addElement();
			}
		}
	}

	event->setAccepted(true);
}

/**
	@brief DiagramEventAddElement::mouseDoubleClickEvent
	If mouse left double clic, finish this event (isRunning = false) and emit finish
	the event is always accepted
	@param event
*/
void DiagramEventAddElement::mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event)
{
	if (m_element && (event -> button() == Qt::LeftButton))
	{
		m_diagram->removeItem(m_element);
		m_element->deleteLater();
		m_element = nullptr;
		m_running = false;
		emit finish();
	}
	
	event->setAccepted(true);
}

/**
	@brief DiagramEventAddElement::keyPressEvent
	Press space key rotate the element to 90° (return true)
	else  call DiagramEventInterface::keyPressEvent(event), and return the value.
	@param event
*/
void DiagramEventAddElement::keyPressEvent(QKeyEvent *event)
{
	if (m_element && event->key() == Qt::Key_Space)
	{
		const qreal before = m_element->rotation();
		const qreal after = turned(before);
		m_keep_rotation = QetSettings::symbolTurnsToWire()
				&& (fitsWire(before) || fitsWire(after));
		m_turned = false;
		m_drag_turned.reset();
		m_element->setRotation(after);
		if (m_dragging && m_drag_line)
			updateDrag(m_drag_line->line().p2());
		event->setAccepted(true);
	}
	else if (m_dragging && event->key() == Qt::Key_Escape)
	{
			//Escape gives up the drag, not the placing
		endDrag();
		m_drag_cancelled = true;
		event->setAccepted(true);
	}
	else {
		DiagramEventInterface::keyPressEvent(event);
	}
}

/**
	@brief DiagramEventAddElement::turned
	@return @a rotation as one press of Space changes it
*/
qreal DiagramEventAddElement::turned(qreal rotation) const
{
		//IEC 61082-1 7.4.4.4, when the project asks for it: a
		//contact goes from operating left to right on a vertical line
		//to operating upwards on a horizontal one, and back
	if (m_diagram->project() && m_diagram->project()->contactsIecWay()
		&& ContactDirection::isContact(m_element))
		return ContactDirection::nextIecRotation(m_element, rotation);
	return rotation + 90;
}

/**
	@brief DiagramEventAddElement::fitsWire
	@return true if the symbol, where it is now and at @a rotation, has two
	terminals facing away from each other on one straight stretch of a wire
	the symbol will be joined to: every wire if the project cuts them, and
	those made by themselves if it connects while drawing
*/
bool DiagramEventAddElement::fitsWire(qreal rotation) const
{
	const QList<Terminal *> terminals = m_element->terminals();
	const QPointF pos = m_element->pos();
	const QTransform turn =
			QTransform().rotate(rotation - m_element->rotation());
	const auto at = [&](const Terminal *terminal) {
		return pos + turn.map(terminal->dockConductor() - pos);
	};
	const QETProject *project = m_diagram->project();
	const bool cuts = project && project->autoBreakConductor();
	const bool live = project && project->liveAutoConnect();
	for (const Conductor *wire : m_diagram->conductors())
	{
		if (!cuts && !(live && wire->isAutomatic()))
			continue;
		const QRectF around = wire->mapRectToScene(
				wire->path().controlPointRect()).adjusted(-5, -5, 5, 5);
		for (int i = 0; i < terminals.size(); ++i)
		{
			const Terminal *one = terminals.at(i);
			const QPointF p1 = at(one);
			if (one->medium() != wire->medium() || !around.contains(p1))
				continue;
			for (int j = i + 1; j < terminals.size(); ++j)
			{
				const Terminal *other = terminals.at(j);
				if (other->medium() == wire->medium()
					&& Qet::isOpposed(one->orientation(),
									  other->orientation())
					&& wirePassesBoth(wire, p1, at(other)))
					return true;
			}
		}
	}
	return false;
}

/**
	@brief DiagramEventAddElement::turnToWire
	With QetSettings::symbolTurnsToWire(): turn the symbol where only that
	puts it on the wire under it, and back to the rotation the user chose
	where there is none. A press of Space on the wire has the last word.
*/
void DiagramEventAddElement::turnToWire()
{
	if (!QetSettings::symbolTurnsToWire()
		|| ConnectionSymbols::isJunction(m_element->location()))
		return;

	const qreal chosen = m_turned ? m_chosen_rotation : m_element->rotation();
		//A symbol already turned goes back to how it was drawn, not on to
		//upside down
	const bool lies = qRound(chosen) % 180 != 0;
	const qreal other = lies ? 0 : turned(chosen);

	bool turn = false;
	if (!fitsWire(chosen)) {
		const bool fits = fitsWire(other);
		turn = fits && !m_keep_rotation;
		if (!fits)
			m_keep_rotation = false;
	}
	if (turn == m_turned)
		return;
	m_turned = turn;
	m_chosen_rotation = chosen;
	m_element->setRotation(turn ? other : chosen);
}

/**
	@brief DiagramEventAddElement::init
	Init this event.
*/
void DiagramEventAddElement::init()
{
	foreach(QGraphicsView *view, m_diagram->views())
		view->setContextMenuPolicy(Qt::NoContextMenu);
}

/**
	@brief DiagramEventAddElement::buildElement
	Build the element, if the element is build successfully, we return true, otherwise false
*/
bool DiagramEventAddElement::buildElement()
{
	ElementsLocation import_loc = m_diagram->project()->importElement(m_location);
	if (import_loc.exist()) {
		m_integrate_path = import_loc.projectCollectionPath();
	}
	else {
		qDebug() << "DiagramView::addDroppedElement : Impossible d'ajouter l'element.";
		return false;
	}

	int state;
	ElementsLocation loc(m_integrate_path);
	m_element = ElementFactory::Instance() -> createElement(loc, nullptr, &state);
		//The creation of element failed, we delete it
	if (state) {
			//Nothing must point at the deleted element: the mouse moves,
			//Space and the destructor would all use it after it is gone
		delete m_element;
		m_element = nullptr;
		return(false);
	}
		//Everything is good
	return true;
}

namespace {
	bool isJunction(Element *element)
	{
		return ConnectionSymbols::isJunction(element->location());
	}

	/**
		With ConnectionSymbols::newJunctionReplacesOld(), a corner or
		T-junction @a element placed where another one stands takes its
		place: the old one goes, and each of its wires goes to the new
		one's terminal at the same point, keeping its properties. A wire
		with no such terminal goes with the old symbol.
		@return the symbols replaced, still on the folio until @a parent
		is pushed
	*/
	QList<Element *> replaceJunctions(Diagram *diagram, Element *element,
					  Element *preview, QUndoCommand *parent)
	{
		QList<Element *> replaced;
		if (!ConnectionSymbols::newJunctionReplacesOld() || !isJunction(element))
			return replaced;
		for (Element *old : diagram->elements()) {
			if (old == element || old == preview
			    || QLineF(old->scenePos(), element->scenePos()).length() > 0.5
			    || !isJunction(old))
				continue;
			replaced << old;
			DiagramContent content;
			content.m_elements << old;
			for (Conductor *c : old->conductors())
				if (!content.m_other_conductors.contains(c))
					content.m_other_conductors << c;
			new DeleteQGraphicsItemCommand(diagram, content, parent);
			for (Conductor *c : std::as_const(content.m_other_conductors)) {
				const bool first_is_old = c->terminal1->parentElement() == old;
				Terminal *at_old = first_is_old ? c->terminal1 : c->terminal2;
				Terminal *other = first_is_old ? c->terminal2 : c->terminal1;
				if (other->parentElement() == old)
					continue;
				Terminal *taker = nullptr;
				for (Terminal *t : element->terminals())
					if (QLineF(t->dockConductor(), at_old->dockConductor()).length() < 0.5
					    && (t->sameMediumAs(other) || !at_old->sameMediumAs(other)))
						taker = t;
				if (!taker)
					continue;
				auto *moved = new Conductor(taker, other);
					//The section a cable gives its core stays with the
					//core: the cable lists the old wire, not this one
				ConductorProperties properties = c->properties();
				properties.dropCableSection();
				moved->setProperties(properties);
				new AddGraphicsObjectCommand(moved, diagram, QPointF(), parent);
			}
		}
			//Not in the way of the wiring below
		for (Element *old : std::as_const(replaced))
			diagram->removeItem(old);
		return replaced;
	}
}

/**
	@brief DiagramEventAddElement::addElement
	Add an element at the current pos and current rotation,
	if project autoconductor option is enable, and the element can be wired, we do it.
*/
/**
	@brief DiagramEventAddElement::createElement
	@return a new copy of the element being placed, or nullptr when it
	cannot be built
*/
Element *DiagramEventAddElement::createElement() const
{
	int state;
	Element *element;
	if (m_integrate_path.isEmpty())
		element = ElementFactory::Instance() -> createElement(m_location, nullptr, &state);
	else
		element = ElementFactory::Instance() -> createElement(ElementsLocation(m_integrate_path), nullptr, &state);

		//Build failed
	if (state)
	{
		delete element;
		return nullptr;
	}
	return element;
}

void DiagramEventAddElement::addElement()
{
	Element *element = createElement();
	if (!element)
		return;

		//We must add item to scene (even if addItemCommand do this)
		//for create the autoconnection below
	element -> setPos(m_element->pos());
	element -> setRotation(m_element -> rotation());
	m_diagram -> addItem(element);

	QUndoCommand *undo_object = new QUndoCommand(tr("insert %1").arg(element->name()));
	new AddGraphicsObjectCommand(element, m_diagram, m_element -> pos(), undo_object);

	//When we search for free aligned terminal we temporally remove m_element to
	//avoid any interaction with the function Element::AlignedFreeTerminals
	//This is useful when an element has two (or more) terminals on opposite sides,
	//because m_element is exactly at the same pos of the new element
	//added to the scene so new conductor are created between terminal of the new element
	//and the opposite terminal of m_element.
	m_diagram->removeItem(m_element);
	const QList<Element *> replaced = replaceJunctions(m_diagram, element, m_element, undo_object);

		//Auto break conductor: if a terminal of the new element lies on an existing
		//conductor, break the conductor and reconnect through the new element's terminal.
		//Track the endpoints of broken conductors so auto-connect doesn't create duplicates.
	QList<Conductor *> conductors_handled;
	QSet<Terminal *> used_terminals;
	QList<BrokenConductor> broken;
	QSet<Terminal *> broken_endpoints = autoBreakConductors(m_diagram, element, undo_object,
							    conductors_handled, used_terminals,
							    &broken);
	numberBrokenConductors(m_diagram, element->name(), broken,
			       conductors_handled, undo_object);

		//Auto-connect: collect all aligned pairs first, then filter and process.
	QList<QPair<Terminal *, Terminal *>> aligned_pairs;
	if (AutoConnect::isOn(m_diagram))
		AutoConnect::update(m_diagram, {element}, {}, undo_object);
	else if (m_diagram->project()->autoConductor())
		aligned_pairs = element->AlignedFreeTerminals();

	for (const QPair<Terminal *, Terminal *> &pair : aligned_pairs)
	{
			//Skip if the other terminal was an endpoint of a broken conductor
		if (broken_endpoints.contains(pair.second))
			continue;

		Conductor *conductor = new Conductor(pair.first, pair.second);
		new AddGraphicsObjectCommand(conductor, m_diagram, QPointF(), undo_object);

			//An empty side of a function separated terminal element takes
			//what the separation lets through from its other side (@see
			//Conductor::applySeparatedNodePropertiesIfEmpty)
		conductor->applySeparatedNodePropertiesIfEmpty();
		conductor->applyNextPotentialType();

			//Autonum the new conductor, the undo command associated for this, have for parent undo_object
		ConductorAutoNumerotation can  (conductor, m_diagram, undo_object);
		can.numerate();
		if (m_diagram->freezeNewConductors() || m_diagram->project()->isFreezeNewConductors()) {
			conductor->setFreezeLabel(true);
		}
	}
	m_diagram->addItem(m_element);
		//Back until the push takes them away for good, as an undo would
	for (Element *old : replaced)
		m_diagram->addItem(old);

		//Autonum the new element before pushing undo_object, so the counter
		//change it triggers is part of the same undo macro as the element's
		//own placement (one Ctrl+Z reverts both, instead of silently
		//leaving the counter advanced).
	if (m_placed)
		m_placed(element, undo_object);
	else
		element->setUpFormula(true, undo_object);

		//IEC 61082-1 7.1.6.1, when the project asks for it: the
		//designation to the left of the symbol, or above it, in the same
		//undo step as the placing
	DesignationSide::onPlacing(element, undo_object);

	push(undo_object, {element});
	element->freezeNewAddedElement();

		//The label and the part of a symbol just placed, when the setting
		//says so (PlaceLabelPartDialog); it goes on with the device type
		//question when the part did not bring a type
	if (!m_placed && PlaceLabelPartDialog::asksFor(element))
	{
		QPointer<Element> placed = element;
		QWidget *view = m_diagram->views().value(0);
		const MaterialRecord part = m_part;
		QTimer::singleShot(0, element, [placed, view, part]() {
			if (placed) PlaceLabelPartDialog::askFor(placed, view, part);
		});
	}
		//A master placed in a project following the device types: which
		//type is it? Asked once the placing is pushed (DeviceTypeChooser).
		//Then, when asked for, how to go on with the parts of its type
	else if (!m_placed && m_diagram->project()
		&& (m_diagram->project()->followDeviceTypes() || DeviceTypePlacement::askAfterHead())
		&& (element->linkType() & Element::Master))
	{
		QPointer<Element> placed = element;
		QWidget *view = m_diagram->views().value(0);
		QTimer::singleShot(0, element, [placed, view]() {
			if (placed) DeviceTypeChooser::askFor(placed, view);
			if (placed) DeviceTypePlacement::offerParts(placed, view);
		});
	}

	if (m_placed)
	{
		m_diagram->removeItem(m_element);
		m_element->deleteLater();
		m_element = nullptr;
		m_running = false;
		emit finish();
	}
}

/**
	@brief DiagramEventAddElement::push
	Push @a undo_object, which places @a added. When a part of the
	materials lists is placed (setPart()), its values and its device type go
	to each symbol in the same undo step.
*/
void DiagramEventAddElement::push(QUndoCommand *undo_object, const QList<Element *> &added)
{
	if (m_part.values.isEmpty()) {
		m_diagram->undoStack().push(undo_object);
		return;
	}
		//The part is given once the symbol is placed and numbered: what it
		//changes starts from the informations the symbol then has
	m_diagram->undoStack().beginMacro(undo_object->text());
	m_diagram->undoStack().push(undo_object);
	for (Element *element : added)
		if (QUndoCommand *part = PlaceLabelPartDialog::apply(element, QString(), m_part))
			m_diagram->undoStack().push(part);
	m_diagram->undoStack().endMacro();
}

/**
	@brief DiagramEventAddElement::updateDrag
	Show the drag from where the mouse was pressed to @a to, and a preview
	of each copy it places.
*/
void DiagramEventAddElement::updateDrag(const QPointF &to)
{
	if (!m_drag_line) {
		m_drag_line = new QGraphicsLineItem();
		QPen pen(Qt::blue, 0, Qt::DashLine);
		pen.setCosmetic(true);
		m_drag_line->setPen(pen);
		m_drag_line->setZValue(1e6);
		m_diagram->addItem(m_drag_line);
	}
	m_drag_line->setLine(QLineF(m_press_pos, to));
	m_element->setVisible(false);

	QSet<const Element *> ignore;
	for (Element *ghost : std::as_const(m_ghosts))
		ignore << ghost;
	const auto place = [&](qreal rotation) {
		m_element->setRotation(rotation);
		m_drag_positions = AutoConnect::dragPlacements(
					m_diagram, m_element, m_drag_line->line(), ignore);
		return !m_drag_positions.isEmpty();
	};
		//The row goes under the terminals passed: as the user chose, and
		//as the symbol turned to the wire only where that finds none
	if (m_drag_turned) {
		m_turned = !place(m_chosen_rotation) && place(*m_drag_turned);
		if (!m_turned)
			m_element->setRotation(m_chosen_rotation);
	} else {
		place(m_element->rotation());
	}

	while (m_ghosts.size() < m_drag_positions.size())
	{
		Element *ghost = createElement();
		if (!ghost)
			break;
		ghost->setFlag(QGraphicsItem::ItemIsSelectable, false);
		ghost->setOpacity(0.5);
		m_diagram->addItem(ghost);
		m_ghosts << ghost;
	}
	for (int i = 0; i < m_ghosts.size(); ++i)
	{
		Element *ghost = m_ghosts.at(i);
		ghost->setVisible(i < m_drag_positions.size());
		ghost->setRotation(m_element->rotation());
		if (i < m_drag_positions.size())
			ghost->setPos(m_drag_positions.at(i));
	}

		//Grey lines from each copy to the terminals it will be joined to
	if (!m_preview_wires) {
		m_preview_wires = new QGraphicsPathItem();
		QPen pen(QColor(150, 150, 150), 0);
		pen.setCosmetic(true);
		m_preview_wires->setPen(pen);
		m_preview_wires->setZValue(1e6 - 1);
		m_diagram->addItem(m_preview_wires);
	}
	QList<Element *> shown;
	QSet<const Element *> outside {m_element};
	for (int i = 0; i < m_ghosts.size(); ++i) {
		if (i < m_drag_positions.size())
			shown << m_ghosts.at(i);
		else
			outside << m_ghosts.at(i);
	}
	QPainterPath path;
	for (const QLineF &wire : AutoConnect::previewWires(m_diagram, shown, outside)) {
		path.moveTo(wire.p1());
		path.lineTo(wire.p2());
	}
	m_preview_wires->setPath(path);

	if (m_status_bar)
		m_status_bar->showMessage(tr("%n symbol(s) along the drag", "", int(m_drag_positions.size())));
}

/**
	@brief DiagramEventAddElement::endDrag
	Remove the drag line and the previews.
*/
void DiagramEventAddElement::endDrag()
{
	m_pressed = false;
	m_dragging = false;
	m_drag_turned.reset();
	m_drag_positions.clear();
	if (m_drag_line) {
		m_diagram->removeItem(m_drag_line);
		delete m_drag_line;
		m_drag_line = nullptr;
	}
	if (m_preview_wires) {
		m_diagram->removeItem(m_preview_wires);
		delete m_preview_wires;
		m_preview_wires = nullptr;
	}
	for (Element *ghost : std::as_const(m_ghosts)) {
		m_diagram->removeItem(ghost);
		ghost->deleteLater();
	}
	m_ghosts.clear();
	if (m_element)
		m_element->setVisible(true);
}

/**
	@brief DiagramEventAddElement::addElements
	Add a copy at each of @a positions, at the current rotation, in one
	undo step; the automatic connections go with it.
*/
void DiagramEventAddElement::addElements(const QList<QPointF> &positions)
{
	if (positions.isEmpty())
		return;

	QList<Element *> added;
	QUndoCommand *undo_object = new QUndoCommand();
	for (const QPointF &pos : positions)
	{
		Element *element = createElement();
		if (!element)
			continue;
		element->setPos(pos);
		element->setRotation(m_element->rotation());
		m_diagram->addItem(element);
		new AddGraphicsObjectCommand(element, m_diagram, pos, undo_object);
		added << element;
	}
	if (added.isEmpty()) {
		delete undo_object;
		return;
	}
	undo_object->setText(tr("insert %1 × %2").arg(added.size()).arg(added.first()->name()));

		//As addElement(): the element that follows the mouse is not part
		//of the folio
	m_diagram->removeItem(m_element);
	if (AutoConnect::isOn(m_diagram))
		AutoConnect::update(m_diagram, added, {}, undo_object);
	else
		AutoConnect::connectOnce(m_diagram, added, undo_object);
	m_diagram->addItem(m_element);

	for (Element *element : std::as_const(added)) {
		element->setUpFormula(true, undo_object);
		DesignationSide::onPlacing(element, undo_object);
	}
	push(undo_object, added);
	for (Element *element : std::as_const(added))
		element->freezeNewAddedElement();

		//As addElement(): the label and the part, asked once for the row
	if (QetSettings::askLabelAndPartForRow() && PlaceLabelPartDialog::asksFor(added.first()))
	{
		const QList<QPointer<Element>> placed(added.cbegin(), added.cend());
		QWidget *view = m_diagram->views().value(0);
		const MaterialRecord part = m_part;
		QTimer::singleShot(0, added.first(), [placed, view, part]() {
			PlaceLabelPartDialog::askForRow(placed, view, part);
		});
	}
}
