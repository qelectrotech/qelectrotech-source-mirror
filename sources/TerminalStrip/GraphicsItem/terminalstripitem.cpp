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
#include "terminalstripitem.h"
#include <qetproject.h>
#include <dataBase/projectdatabase.h>
#include <utils/qetsettings.h>
#include <cable/cable.h>

#include <diagram.h>
#include <project/projectpropertieshandler.h>
#include <qetgraphicsitem/qgraphicsitemutility.h>
#include <TerminalStrip/terminalstrip.h>
#include <TerminalStrip/terminalstripbridge.h>
#include <TerminalStrip/physicalterminal.h>
#include <TerminalStrip/realterminal.h>
#include <TerminalStrip/ui/terminalstripeditorwindow.h>
#include <qetgraphicsitem/element.h>
#include "trueterminalstrip.h"

TerminalStripItem::TerminalStripItem(QPointer<TerminalStrip> strip,
									 QGraphicsItem *parent) :
	QetGraphicsItem { parent },
	m_strip { strip },
	m_drawer { QSharedPointer<TerminalStripDrawer::TrueTerminalStrip> {
			  new TerminalStripDrawer::TrueTerminalStrip { strip, this }}
	}
{
	setFlags(QGraphicsItem::ItemIsMovable | QGraphicsItem::ItemIsSelectable);
	setAcceptHoverEvents(true);
	setDefaultLayout();
	connectStrip(strip);
}

TerminalStripItem::TerminalStripItem(QGraphicsItem *parent) :
	QetGraphicsItem { parent }
{
	setFlags(QGraphicsItem::ItemIsMovable | QGraphicsItem::ItemIsSelectable);
	setAcceptHoverEvents(true);
}

/**
 * @brief TerminalStripItem::setDevice
 * Draw the pin plan of the device whose head symbol is @a head, a
 * connector drawn as a head with its pins (see ConnectorPinPlan::ofDevice)
 * @param head
 */
void TerminalStripItem::setDevice(Element *head)
{
	m_device = head;
	m_pending_device_uuid = QUuid();
	m_device_plan = QSharedPointer<TerminalStripDrawer::DevicePinPlanStrip>::create(head, this);
	m_drawer.setStrip(m_device_plan);
	connectDevice(head);
	setDefaultLayout();
	prepareGeometryChange();
	update();
	emit changed();
}

void TerminalStripItem::setUuid(const QUuid &uuid)
{
	m_uuid = uuid;
	emit changed();
}

QPointer<Element> TerminalStripItem::device() const {
	return m_device;
}

QUuid TerminalStripItem::deviceUuid() const
{
	return m_device ? m_device->uuid() : m_pending_device_uuid;
}

void TerminalStripItem::setTerminalStrip(TerminalStrip *strip)
{
	m_strip = strip;
	connectStrip(strip);
	updateDrawerStrip();
	m_pending_strip_uuid = QUuid();

	if (!m_drawer.haveLayout()) {
		setDefaultLayout();
	}
	emit changed();
}

/**
 * @brief TerminalStripItem::updateDrawerStrip
 * Hand the strip over to the drawer: the whole one, or only the
 * terminals of the section when this item draws one part of a strip
 * broken at placement. The drawer reads nothing but the terminals
 * handed to it, and draws the part the way it draws a whole strip.
 */
void TerminalStripItem::updateDrawerStrip()
{
	if (!m_strip) {
		return;
	}

	const auto strip_ = QSharedPointer<TerminalStripDrawer::TrueTerminalStrip>(
				new TerminalStripDrawer::TrueTerminalStrip(m_strip, this));
	if (!isSection()) {
		m_drawer.setStrip(strip_);
	} else {
		m_drawer.setStrip(QSharedPointer<TerminalStripDrawer::SectionStrip>(
							  new TerminalStripDrawer::SectionStrip(
								  strip_, m_section_first, m_section_count)));
	}
}

/**
 * @brief TerminalStripItem::setSection
 * @param first : index of the first physical terminal of the part
 * @param count : how many terminals the part holds, -1 for all of them
 */
void TerminalStripItem::setSection(int first, int count)
{
	m_section_first = first;
	m_section_count = count;
	prepareGeometryChange();
	updateDrawerStrip();
	update();
	emit changed();
}

int TerminalStripItem::sectionFirst() const
{
	return m_section_first;
}

int TerminalStripItem::sectionCount() const
{
	return m_section_count;
}

bool TerminalStripItem::isSection() const
{
	return m_section_count >= 0 || m_section_first != 0;
}

/**
 * @brief TerminalStripItem::terminalAt
 * @param drawer_index : index of a terminal as the drawer counts them,
 * which are only the terminals of the section
 * @return the physical terminal the answer stands for, null when it
 * stands past the section
 */
QSharedPointer<PhysicalTerminal> TerminalStripItem::terminalAt(int drawer_index) const
{
	if (!m_strip || drawer_index < 0) {
		return QSharedPointer<PhysicalTerminal>();
	}
	if (m_section_count >= 0 && drawer_index >= m_section_count) {
		return QSharedPointer<PhysicalTerminal>();
	}
	const int index_{m_section_first + drawer_index};
	if (index_ < 0) {
		return QSharedPointer<PhysicalTerminal>();
	}
	return m_strip->physicalTerminal(index_);
}

/**
 * @brief TerminalStripItem::realTerminalAt
 * @param drawer_index : index of a terminal as the drawer counts them,
 * see terminalAt()
 * @param level : index of a level of this terminal as the drawer counts
 * them, in the order they are drawn: highest first when the project asks
 * for it, while the terminal always holds them foot first
 * @return the real terminal the answer stands for, null if there is none
 */
QSharedPointer<RealTerminal> TerminalStripItem::realTerminalAt(int drawer_index, int level) const
{
	const auto physical_terminal{terminalAt(drawer_index)};
	if (physical_terminal.isNull()) {
		return QSharedPointer<RealTerminal>();
	}
	const auto real_terminals{physical_terminal->realTerminals()};
	const bool reversed{m_strip->project()
				&& m_strip->project()->projectPropertiesHandler()
				.terminalStripLayoutHandler().reverseLevels()};
	return real_terminals.value(reversed ? real_terminals.size() - 1 - level : level);
}

/**
 * @brief TerminalStripItem::planRect
 * @return the drawing of the strip itself -- the header and the
 * terminals -- without the room around it for the wires and the cables
 */
QRectF TerminalStripItem::planRect() const
{
	return m_drawer.bodyRect();
}

/**
 * @brief TerminalStripItem::terminalStrip
 * @return The strip drawed by this item
 */
QPointer<TerminalStrip> TerminalStripItem::terminalStrip() const {
	return m_strip;
}

void TerminalStripItem::paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget)
{
	Q_UNUSED(option)
	Q_UNUSED(widget)

		//The device is on a folio which was not loaded when this plan was
	if (!m_pending_device_uuid.isNull()) {
		QMetaObject::invokeMethod(this, &TerminalStripItem::refreshPending, Qt::QueuedConnection);
	}

	m_drawer.paint(painter);

	if (isSelected() || isHovered())
	{
		QGIUtility::drawBoundingRectSelection(this, painter);
	}
}

QRectF TerminalStripItem::boundingRect() const
{
	auto br_ = m_drawer.boundingRect();
	br_.adjust(-5,-5,5,5);

	return br_;
}

/**
 * @brief TerminalStripItem::name
 * @return usual name of this item
 */
QString TerminalStripItem::name() const {
	return tr("plan of terminals");
}

/**
 * @brief TerminalStripItem::pdfRefs
 * @return the xref texts of the plan which lead to an element,
 * as the folio and rectangles needed to make them clickable in a PDF.
 * The rectangles are those of the last paint, so call this after
 * the item was rendered.
 */
QList<TerminalStripItem::PdfRef> TerminalStripItem::pdfRefs() const
{
	QList<PdfRef> refs;
	if (m_strip.isNull()) {
		return refs;
	}

	const auto xref_rects = m_drawer.xrefRects();
	for (const auto &xref_rect : xref_rects)
	{
		const auto real_terminal = realTerminalAt(xref_rect.physical, xref_rect.real);
		if (real_terminal.isNull() || !real_terminal->isElement()) {
			continue;
		}
		const QPointer<Element> element = real_terminal->element();
		if (element.isNull() || !element->diagram()) {
			continue;
		}

		PdfRef ref;
		ref.diagram = element->diagram();
		ref.here    = mapRectToScene(xref_rect.rect);
		ref.there   = element->mapRectToScene(element->boundingRect());
		refs.append(ref);
	}
	return refs;
}

void TerminalStripItem::hoverMoveEvent(QGraphicsSceneHoverEvent *event)
{
	QetGraphicsItem::hoverMoveEvent(event);
	m_drawer.setMouseHoverPos(hoverMousePos());
	if (m_drawer.needUpdate()) {
		update();
	}

		//The realistic styles don't write the xref : show it in a tool tip
	if (m_drawer.drawStyle() != TerminalStripLayoutPattern::DrawStyle::Schematic) {
		setToolTip(xrefToolTip(m_drawer.xrefAt(hoverMousePos())));
	}
}

void TerminalStripItem::hoverLeaveEvent(QGraphicsSceneHoverEvent *event)
{
	QetGraphicsItem::hoverLeaveEvent(event);
	m_drawer.setMouseHoverPos(QPointF{});
	setToolTip(QString());
		//Remove the highlight of the xref (or of the terminal) under the mouse
	update();
}

/**
 * @brief TerminalStripItem::xrefToolTip
 * @param terminal : physical and real index of a terminal of the strip
 * @return the text of the tool tip of @a terminal : its label and its xref,
 * or an empty string if @a terminal is invalid.
 */
QString TerminalStripItem::xrefToolTip(const TerminalStripDrawer::hoverTerminal &terminal) const
{
	if (!m_strip || terminal.physical < 0 || terminal.real < 0) {
		return QString();
	}
	const auto real_terminal{realTerminalAt(terminal.physical, terminal.real)};
	const QString xref{real_terminal ? real_terminal->Xref(diagram())
									 : QString()};
	if (xref.isEmpty()) {
		return QString();
	}
	return tr("%1 : %2\nDouble-click to go to the element")
			.arg(real_terminal->label(), xref);
}

void TerminalStripItem::mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event)
{
	Q_UNUSED (event);

	const auto hovered = m_drawer.hoveredXref();

	if (m_strip) {
		if (hovered.physical >= 0 &&
			hovered.real >= 0)
		{
			if (const auto real_terminal = realTerminalAt(hovered.physical, hovered.real);
				!real_terminal.isNull() &&
				real_terminal->isElement())
			{
				if (QPointer<Element> element = real_terminal->element();
					!element.isNull())
				{
					//Unselect and ungrab mouse to prevent unwanted
					//move when element is in the same scene of this.
					setSelected(false);
					ungrabMouse();
					QetGraphicsItem::showItem(element);
				}
			}
		} else {
			TerminalStripEditorWindow::edit(m_strip);
		}
	} else if (m_device) {
			//The plan of a device : go to its head
		setSelected(false);
		ungrabMouse();
		QetGraphicsItem::showItem(m_device);
	}
}

void TerminalStripItem::refreshPending()
{
	if (!m_pending_device_uuid.isNull() && diagram() && diagram()->project())
	{
		auto *project_ = diagram()->project();
		for (Diagram *diagram_ : project_->diagrams()) {
			for (Element *element_ : diagram_->elements()) {
				if (element_->uuid() == m_pending_device_uuid) {
					setDevice(element_);
					return;
				}
			}
		}
			//Nowhere : the device was deleted, the plan is empty
		if (project_->unloadedFolioCount() == 0) {
			m_pending_device_uuid = QUuid();
		}
	}

	if (!m_pending_strip_uuid.isNull()
		&& diagram()
		&& diagram()->project())
	{
		for (const auto &strip_ : diagram()->project()->terminalStrip()) {
			if (strip_->uuid() == m_pending_strip_uuid) {
				setTerminalStrip(strip_);
				m_pending_strip_uuid = QUuid();
				break;
			}
		}
	}
}

void TerminalStripItem::setLayout(QSharedPointer<TerminalStripLayoutPattern> layout)
{
	m_drawer.setLayout(layout);
}

/**
 * @brief TerminalStripItem::setDrawStyle
 * Set how this item draw the terminals (schematic, realistic...).
 * The style is chosen when the item is added to a folio, can be changed
 * afterwards from the context menu of the folio, and is saved with the item.
 * @param style
 */
void TerminalStripItem::setDrawStyle(TerminalStripLayoutPattern::DrawStyle style)
{
	if (style == m_drawer.drawStyle()) {
		return;
	}
	prepareGeometryChange();
	m_drawer.setDrawStyle(style);
		//The tool tip of the xref is only for the realistic styles,
		//hoverMoveEvent sets it again when needed
	if (style == TerminalStripLayoutPattern::DrawStyle::Schematic) {
		setToolTip(QString());
	}
	update();
	emit changed();
}

TerminalStripLayoutPattern::DrawStyle TerminalStripItem::drawStyle() const {
	return m_drawer.drawStyle();
}

/**
 * @brief TerminalStripItem::drawStyleIndex
 * @return the drawing style as the int value of
 * TerminalStripLayoutPattern::DrawStyle
 */
int TerminalStripItem::drawStyleIndex() const {
	return static_cast<int>(drawStyle());
}

/**
 * @brief TerminalStripItem::setDrawStyleIndex
 * Same as setDrawStyle, with the int value of the style; a value out of
 * range is ignored
 */
void TerminalStripItem::setDrawStyleIndex(int index)
{
	if (index < static_cast<int>(TerminalStripLayoutPattern::DrawStyle::Schematic)
		|| index > static_cast<int>(TerminalStripLayoutPattern::DrawStyle::RealisticScrew)) {
		return;
	}
	setDrawStyle(static_cast<TerminalStripLayoutPattern::DrawStyle>(index));
}

/**
 * @brief TerminalStripItem::connectStrip
 * Redraw this item as soon as @a strip or one of its terminals changes
 * (terminal strip editor applied, undo, redo...).
 * The connections to the previous strip are removed.
 * @param strip
 */
void TerminalStripItem::connectStrip(TerminalStrip *strip)
{
	for (const auto &connection_ : std::as_const(m_strip_connections)) {
		disconnect(connection_);
	}
	m_strip_connections.clear();

	if (strip)
	{
		m_strip_connections << connect(strip, &TerminalStrip::orderChanged, this, &TerminalStripItem::stripChanged)
							<< connect(strip, &TerminalStrip::bridgeChanged, this, &TerminalStripItem::stripChanged)
							<< connect(strip, &TerminalStrip::bridgeColorChanged, this, &TerminalStripItem::stripChanged)
							<< connect(strip, &TerminalStrip::dataChanged, this, &TerminalStripItem::stripChanged)
								//The text of the wires is as wide as what it says
							<< connect(strip, &TerminalStrip::drawingPlacesChanged, this, [this] {
									if (QetSettings::stripWiresShown()
										&& QetSettings::stripWirePlacesShown()) {
										stripChanged();
									}
								})
								//Then nothing is left to save of this plan
							<< connect(strip, &QObject::destroyed, this, &TerminalStripItem::changed);
		if (auto *project = strip->project()) {
			m_strip_connections << connect(project->dataBase(),
				&projectDataBase::dataBaseUpdated, this, [this] {
						//A side given to a terminal moves its wires and
						//cables to the other edge of the plan
					if (QetSettings::stripCableCoreTargetsShown()
						|| (terminalStrip() && terminalStrip()->project()
							&& terminalStrip()->project()->terminalSides())) {
						stripChanged();
					}
				}, Qt::QueuedConnection);
				//The settings of the project's terminal plan -- the
				//layout, the order of the levels -- redraw this plan
			m_strip_connections << connect(
				&project->projectPropertiesHandler().terminalStripLayoutHandler(),
				&TerminalStripLayoutsHandler::changed,
				this, &TerminalStripItem::stripChanged);

				//A cable is as long as the type written along it
			for (auto *cable : project->cables()) {
				watchCable(cable);
			}
			m_strip_connections
				<< connect(project, &QETProject::cableAdded,
						   this, &TerminalStripItem::watchCable)
					//Drawn, undone and redone: the cable comes and goes
					//without having changed
				<< connect(project, &QETProject::cableAdded,
						   this, &TerminalStripItem::cableChanged)
				<< connect(project, &QETProject::cableRemoved,
						   this, &TerminalStripItem::cableChanged);
		}
	}
}

/**
 * @brief TerminalStripItem::watchCable
 * Redraw this plan when the type of @a cable changes
 * @param cable
 */
void TerminalStripItem::watchCable(Cable *cable)
{
	if (cable) {
		m_strip_connections << connect(cable, &Cable::changed,
									   this, &TerminalStripItem::cableChanged,
									   Qt::UniqueConnection);
	}
}

/**
 * @brief TerminalStripItem::cableChanged
 * A cable of the project changed, came or went: redraw this plan when it
 * shows the types of the cables
 */
void TerminalStripItem::cableChanged()
{
	auto *project = m_strip ? m_strip->project() : nullptr;
	if (project && project->projectPropertiesHandler()
				.terminalStripLayoutHandler().defaultLayout()->m_cable_type_shown) {
		stripChanged();
	}
}

/**
 * @brief TerminalStripItem::stripChanged
 * The strip or one of its terminals changed : the size of the drawing
 * can change (width of the terminals, number of terminals...), redraw it.
 */
void TerminalStripItem::stripChanged()
{
	if (m_device_plan) {
		m_device_plan->refresh();
	}
		//The kind of the strip may have changed : terminal strip or connector
	setDefaultLayout();
	prepareGeometryChange();
	update();
}

void TerminalStripItem::refreshGeometry()
{
	prepareGeometryChange();
	update();
}

void TerminalStripItem::setDefaultLayout()
{
	if (m_strip && m_strip->project()) {
		auto &handler = m_strip->project()->projectPropertiesHandler().terminalStripLayoutHandler();
		m_drawer.setLayout(m_strip->isConnector() ? handler.connectorLayout() : handler.defaultLayout());
	} else if (m_device && project()) {
		m_drawer.setLayout(project()->projectPropertiesHandler().terminalStripLayoutHandler().connectorLayout());
	}
}

QETProject *TerminalStripItem::project() const {
	return m_device && m_device->diagram() ? m_device->diagram()->project() : nullptr;
}

/**
 * @brief TerminalStripItem::connectDevice
 * Redraw this item when the project's data changed : the wires of the pins
 * of @a head, the pins drawn...
 * @param head
 */
void TerminalStripItem::connectDevice(Element *head)
{
	for (const auto &connection_ : std::as_const(m_strip_connections)) {
		disconnect(connection_);
	}
	m_strip_connections.clear();

	if (head && head->diagram() && head->diagram()->project()) {
		m_strip_connections << connect(head->diagram()->project()->dataBase(),
			&projectDataBase::dataBaseUpdated, this, &TerminalStripItem::stripChanged,
			Qt::QueuedConnection);
			//The settings of the project's terminal plan, as in connectStrip()
		m_strip_connections << connect(
			&head->diagram()->project()->projectPropertiesHandler()
				.terminalStripLayoutHandler(),
			&TerminalStripLayoutsHandler::changed,
			this, &TerminalStripItem::stripChanged);
	}
}
