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
#include "bridgemanager.h"
#include "bridgeundocommands.h"

#include <QPropertyUndoCommand/qpropertyundocommand.h>
#include <TerminalStrip/physicalterminal.h>
#include <TerminalStrip/realterminal.h>
#include <TerminalStrip/terminalstrip.h>
#include <diagram.h>
#include <qetgraphicsitem/conductor.h>
#include <qetgraphicsitem/dynamicelementtextitem.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/terminalelement.h>
#include <qetgraphicsitem/terminal.h>
#include <autoNum/assignvariables.h>
#include <qetinformation.h>
#include <undocommand/linkelementcommand.h>
#include <qetproject.h>
#include <conductorproperties.h>
#include <properties/elementdata.h>
#include "bridgepart.h"
#include <qetxml.h>
#include <ui/potentialselectordialog.h>

#include <QPainterPath>
#include <QCoreApplication>
#include <algorithm>

namespace {

	/**
		The symbols a bridge may land on, by identity -- of the folios
		which are built so far. Nothing is built for this: the texts of
		a report ask it while the project is opening, when a folio is to
		stay unbuilt until it is looked at (@see QETProject::folios()).
		What a bridge lands on in a folio not built yet is found when
		that folio is built, and the texts of the reports are read again
		then (QETProject::diagramAdded).
	*/
	QHash<QUuid, Element *> builtBridgeableElements(QETProject *project)
	{
		QHash<QUuid, Element *> hash;
		if (!project) {
			return hash;
		}
		const auto diagrams = project->folios();
		for (Diagram *diagram : diagrams) {
			if (!diagram || !diagram->isLoaded()) {
				continue;
			}
			const auto elements = diagram->elements();
			for (Element *element : elements) {
					//The element's own kind is asked for, not its data:
					//elementData() works out the label of every symbol it
					//is asked for, which resolves a formula each time, and
					//this is asked for while the project is opening
				if (element
					&& (qobject_cast<TerminalElement *>(element)
						|| (element->linkType() & Element::AllReport))) {
					hash.insert(element->uuid(), element);
				}
			}
		}
		return hash;
	}

	/**
		The name of a colour a user can read: the few every palette has,
		its own value for anything else. A wire may be drawn in whatever
		the palette holds, and "#0000ff" tells nobody much.
	*/
	QString colourName(const QColor &colour)
	{
		if (colour == QColor(Qt::black)) {
			return QCoreApplication::translate("BridgeManager", "Black");
		}
		if (colour == QColor(Qt::white)) {
			return QCoreApplication::translate("BridgeManager", "White");
		}
		if (colour == QColor(Qt::red)) {
			return QCoreApplication::translate("BridgeManager", "Red");
		}
		if (colour == QColor(Qt::green)) {
			return QCoreApplication::translate("BridgeManager", "Green");
		}
		if (colour == QColor(Qt::blue)) {
			return QCoreApplication::translate("BridgeManager", "Blue");
		}
		if (colour == QColor(Qt::cyan)) {
			return QCoreApplication::translate("BridgeManager", "Cyan");
		}
		if (colour == QColor(Qt::magenta)) {
			return QCoreApplication::translate("BridgeManager", "Magenta");
		}
		if (colour == QColor(Qt::yellow)) {
			return QCoreApplication::translate("BridgeManager", "Yellow");
		}
		if (colour == QColor(Qt::gray)) {
			return QCoreApplication::translate("BridgeManager", "Grey");
		}
		return colour.name();
	}

	/**
		The name of a line style a user can read. The names are the ones
		the conductor properties dialog already uses, so they are
		translated wherever they stand already (@see
		ConductorPropertiesWidget).
	*/
	QString lineStyleName(Qt::PenStyle style)
	{
		switch (style)
		{
			case Qt::SolidLine:
				return QCoreApplication::translate("ConductorPropertiesWidget",
						"Solid line", "conductor style: solid line");
			case Qt::DashLine:
				return QCoreApplication::translate("ConductorPropertiesWidget",
						"Dashed line", "conductor style: dashed line");
			case Qt::DashDotLine:
				return QCoreApplication::translate("ConductorPropertiesWidget",
						"Dots and dashes", "conductor style: dashed and dotted line");
			default:
				return QString();
		}
	}

	/**
		Every element of @p project a bridge may land on, by identity: a
		terminal symbol, or the connection of a sheet reference -- what
		carries a bridge on to the sheet the other half of the reference
		stands on. The bridge names them that way, so it follows them
		wherever the drawing moves them.
	*/
	QHash<QUuid, Element *> bridgeableElements(QETProject *project)
	{
		QHash<QUuid, Element *> hash;
		if (!project) {
			return hash;
		}
		const auto diagrams = project->diagrams();
		for (Diagram *diagram : diagrams) {
			const auto elements = diagram->elements();
			for (Element *element : elements) {
				if (element
					&& (element->elementData().m_type == ElementData::Terminal
						|| (element->linkType() & Element::AllReport))) {
					hash.insert(element->uuid(), element);
				}
			}
		}
		return hash;
	}

	/**
		How far @p point stands from the line @p line: the pin the line
		really runs across is the one nearest to it.
	*/
	qreal distanceToLine(const QLineF &line, const QPointF &point)
	{
		const QPointF a = line.p1();
		const QPointF ab = line.p2() - a;
		const qreal length_squared = QPointF::dotProduct(ab, ab);
		if (length_squared <= 0.0) {
			return QLineF(a, point).length();
		}
		const qreal at = qBound(0.0, QPointF::dotProduct(point - a, ab) / length_squared, 1.0);
		return QLineF(a + at * ab, point).length();
	}

	/**
		Which terminals of the strip @p strip lie between @p from and
		@p to -- inclusive, whatever their level: a bridge bar lies
		across the whole physical terminal on its way, so it takes its
		parallel track there as well.
	*/
	void spanInStrip(TerminalStrip *strip, int from, int to, QSet<QUuid> &into)
	{
		if (!strip) {
			return;
		}
		const int first = qMin(from, to);
		const int last = qMax(from, to);
		for (int pos = first ; pos <= last ; ++pos) {
			const QSharedPointer<PhysicalTerminal> physical = strip->physicalTerminal(pos);
			if (!physical) {
				continue;
			}
			auto real_terminals = physical->realTerminals();
				//The symbols joined to a level are the same terminal,
				//drawn on another folio (issue #2136)
			for (const auto &joined : physical->joinedDrawings()) {
				real_terminals.append(joined.drawing);
			}
			for (const QSharedPointer<RealTerminal> &real_t
					: std::as_const(real_terminals)) {
				if (real_t && real_t->element()) {
					into.insert(real_t->element()->uuid());
				}
			}
		}
	}
}

/**
	@brief BridgeManager::crossedTerminals
	@param diagram
	@param line the line about to be drawn
	@return every terminal the line crosses, in the order it crosses
	them. A terminal crossed is a terminal the bridge lands on: what is
	not touched is not taken.
*/
QList<BridgeCrossing> BridgeManager::crossedTerminals(Diagram *diagram, const QLineF &line)
{
	QList<BridgeCrossing> crossings;
	if (!diagram) {
		return crossings;
	}

	QPainterPath path(line.p1());
	path.lineTo(line.p2());

	const QList<QGraphicsItem *> items = diagram->items(path);
	for (QGraphicsItem *item : items) {
		Element *element = qgraphicsitem_cast<Element *>(item);
		if (!element || element->terminals().isEmpty()) {
			continue;
		}
			//A terminal symbol, or the connection of a sheet reference:
			//a bridge may land on either, and a sheet reference is what
			//carries it on to the sheet the other half of it stands on
		const bool is_terminal =
				element->elementData().m_type == ElementData::Terminal;
		const bool is_sheet_reference =
				element->linkType() & Element::AllReport;
		if (!is_terminal && !is_sheet_reference) {
			continue;
		}
			//The pin the line runs across: a symbol may carry several
			//terminals and each of them is its own potential, so the
			//nearest one to the line is the one the bridge lands on
		Terminal *pin = nullptr;
		qreal nearest = 0.0;
		const auto pins = element->terminals();
		for (Terminal *candidate : pins)
		{
			const qreal distance = distanceToLine(line, candidate->dockConductor());
			if (!pin || distance < nearest) {
				pin = candidate;
				nearest = distance;
			}
		}
		if (!pin) {
			continue;
		}

		BridgeCrossing crossing;
		crossing.element = element;
		crossing.terminal = pin->stableUuid().toString();
		crossing.reference = is_sheet_reference;
		crossing.position = pin->dockConductor();
		crossings.append(crossing);
	}

		//Along the line, the way they are crossed: the first one crossed
		//is the first one of the bridge
	const QPointF direction = line.p2() - line.p1();
	const qreal length = QLineF(line.p1(), line.p2()).length();
	if (length > 0) {
		std::sort(crossings.begin(), crossings.end(),
				  [&direction](const BridgeCrossing &a, const BridgeCrossing &b)
		{
			const qreal ta = QPointF::dotProduct(a.position, direction);
			const qreal tb = QPointF::dotProduct(b.position, direction);
			return ta < tb;
		});
	}

	return crossings;
}

/**
	@brief BridgeManager::stageProblem
	@param crossings the terminals a drawn line crosses
	@return why those terminals cannot be joined by a bridge, or an
	empty string when they can: a bridge lies at one stage only, so a
	line crossing terminals of different stages cannot be built --
	a comb cannot sit at two heights of the cabinet at once.
*/
QString BridgeManager::stageProblem(const QList<BridgeCrossing> &crossings)
{
	QSet<int> stages;
	for (const BridgeCrossing &crossing : crossings)
	{
		if (crossing.reference || !crossing.element) {
			continue;
		}
		const auto terminal = qobject_cast<TerminalElement *>(crossing.element);
		if (!terminal || !terminal->realTerminal() || !terminal->parentTerminalStrip()) {
			continue;	//Not a terminal of a strip: no stage to compare
		}
		stages.insert(terminal->realTerminal()->stage());
	}

	if (stages.size() < 2) {
		return QString();
	}

	QList<int> sorted = stages.values();
	std::sort(sorted.begin(), sorted.end());
	QStringList names;
	for (const int stage : std::as_const(sorted)) {
		names << QString::number(stage);
	}
	return QCoreApplication::translate("BridgeManager",
		"The line crosses terminals of different stages (%1). "
		"A bridge lies at one stage only: draw it along one stage.")
		.arg(names.join(QLatin1String(", ")));
}

/**
	@brief BridgeManager::occupiedTerminals
	@param project
	@param terminals the terminals a bridge would land on
	@return every terminal a bridge over @p terminals takes its
	parallel track at: the ones it lands on plus, when they all belong
	to one terminal strip, every terminal of that strip lying between
	them -- the bar of the bridge lies across those too, which is why
	two bridges side by side do not share a track even where only one
	of them lands.
*/
QSet<QUuid> BridgeManager::occupiedTerminals(QETProject *project, const QList<BridgeTerminal> &terminals)
{
	QSet<QUuid> occupied;
	const QHash<QUuid, Element *> elements = bridgeableElements(project);

	TerminalStrip *strip = nullptr;
	int first = -1;
	int last = -1;
	for (const BridgeTerminal &terminal : terminals) {
		Element *element = elements.value(terminal.element);
		if (!element) {
			continue;
		}
		occupied.insert(terminal.element);

		auto *terminal_element = dynamic_cast<TerminalElement *>(element);
		if (!terminal_element) {
			continue;
		}
		const QSharedPointer<RealTerminal> real_t = terminal_element->realTerminal();
		TerminalStrip *own_strip = real_t ? real_t->parentStrip() : nullptr;
		if (!own_strip || !real_t->physicalTerminal()) {
			continue;
		}
		const int pos = real_t->physicalTerminal()->pos();
		if (!strip) {
			strip = own_strip;
			first = last = pos;
		} else if (strip == own_strip) {
			first = qMin(first, pos);
			last = qMax(last, pos);
		}
			//Terminals of two strips: no span is worked out, only the
			//terminals themselves are taken
	}

	if (strip && first >= 0) {
		spanInStrip(strip, first, last, occupied);
	}
	return occupied;
}

/**
	@brief BridgeManager::freeColumn
	@param project
	@param terminals the terminals a new bridge would land on
	@return the first parallel track (1 to Bridge::max_columns) no
	other bridge takes at any terminal this one would run across, 0
	when there is none left: four bridges side by side are all a
	terminal takes.
*/
int BridgeManager::freeColumn(QETProject *project, const QList<BridgeTerminal> &terminals)
{
	if (!project) {
		return 0;
	}

	const QSet<QUuid> needed = occupiedTerminals(project, terminals);

	bool taken[Bridge::max_columns + 1] = {false, false, false, false, false};
	const auto bridges = project->bridges();
	for (Bridge *bridge : bridges) {
		if (!bridge) {
			continue;
		}
		const int column = bridge->column();
		if (column < 1 || column > Bridge::max_columns) {
			continue;
		}
		if (occupiedTerminals(project, bridge->terminals()).intersects(needed)) {
			taken[column] = true;
		}
	}

	// Strip-only bars also occupy a groove, even at terminals they skip.
	for (auto *strip : project->terminalStrip()) {
		int first = strip->physicalTerminalCount(), last = -1;
		auto strip_terminals = strip->realTerminals();
		for (const auto &physical : strip->physicalTerminal()) {
			for (const auto &joined : physical->joinedDrawings()) {
				strip_terminals.append(joined.drawing);
			}
		}
		for (const auto &t : std::as_const(strip_terminals)) {
			if (!needed.contains(t->elementUuid())) continue;
			const int pos = t->physicalTerminal()->pos();
			first = qMin(first, pos);
			last = qMax(last, pos);
		}
		if (last < first) continue;
		for (int column : strip->reservedBridgeTracks(first, last))
			taken[column] = true;
	}

	for (int column = 1 ; column <= Bridge::max_columns ; ++column) {
		if (!taken[column]) {
			return column;
		}
	}
	return 0;
}

/**
	@brief BridgeManager::terminalsOfBridge
	@param project
	@param bridge
	@return the terminals the bridge lands on at this very moment,
	worked out from its lines as they are drawn now: what a line crosses
	is what it takes. A line moved onto or off a terminal takes it on or
	drops it again, and the order of the list follows the drawing -- the
	first terminal of it is the one the bridge takes its information
	from.
*/
QSet<QUuid> BridgeManager::elementsOnUnbuiltFolios(QETProject *project,
												   const QList<BridgePartData> &parts)
{
	QSet<QUuid> elements;
	if (!project) {
		return elements;
	}
	QSet<QUuid> cold_folios;
	for (const BridgePartData &data : parts) {
		if (Diagram *folio = project->diagramByUuid(data.diagram)) {
			if (!folio->isLoaded()) {
				cold_folios.insert(folio->uuid());
			}
		}
	}
	for (const QUuid &folio_uuid : std::as_const(cold_folios)) {
		Diagram *folio = project->diagramByUuid(folio_uuid);
		if (!folio) {
			continue;
		}
		const QDomElement xml = folio->deferredXml();
		for (QDomElement element_xml :
			 QET::findInDomElement(xml, QStringLiteral("elements"),
								   QStringLiteral("element"))) {
			const QUuid uuid(element_xml.attribute(QStringLiteral("uuid")));
			if (!uuid.isNull()) {
				elements.insert(uuid);
			}
		}
	}
	return elements;
}

QList<BridgeTerminal> BridgeManager::terminalsOfBridge(QETProject *project, Bridge *bridge)
{
	if (!project || !bridge) {
		return {};
	}

		//A folio not built at the open holds no items to ask: what the
		//bridge holds on it is what it held there -- taking those
		//Klemmen off the answer would mean the shortened list gets
		//written back the moment any symbol anywhere is moved, and they
		//would be off the bridge for good (review of #1651)
	const QSet<QUuid> cold_elements =
			elementsOnUnbuiltFolios(project, bridge->parts());

		//What the drawn lines cross, on the folios which can answer
	QList<BridgeTerminal> crossed_now;
	for (const BridgePartData &data : bridge->parts())
	{
		Diagram *folio = project->diagramByUuid(data.diagram);
		if (!folio || !folio->isLoaded()) {
			continue;
		}

			//The line as it is drawn right now: the item is ahead of the
			//data while the user drags an end around
		QLineF line(data.p1, data.p2);
		const auto items = folio->items();
		for (QGraphicsItem *item : items) {
			if (auto *part = qgraphicsitem_cast<BridgePart *>(item)) {
				if (part->partUuid() == data.uuid) {
					line = part->line();
					break;
				}
			}
		}

		const auto crossings = crossedTerminals(folio, line);
		for (const BridgeCrossing &crossing : crossings) {
			BridgeTerminal terminal;
			terminal.element = crossing.element->uuid();
			terminal.terminal = crossing.terminal;
			terminal.reference = crossing.reference;
			if (!crossed_now.contains(terminal)) {
				crossed_now << terminal;
			}
		}
	}

		//What the bridge already holds keeps the order it is held in:
		//the first of them is where the bridge takes its information
		//from, and a list in any other order would read as a change and
		//be written back after any move. Kept where nothing can be asked
		//(an unbuilt folio), kept where the drawing still says so,
		//dropped where it does not -- whatever the lines cross anew is
		//appended, never prepended (review of #1651)
	const QList<BridgeTerminal> held = bridge->terminals();
	QList<BridgeTerminal> result;
	for (const BridgeTerminal &terminal : held) {
		if (cold_elements.contains(terminal.element)
			|| crossed_now.contains(terminal)) {
			result << terminal;
		}
	}
	for (const BridgeTerminal &terminal : crossed_now) {
		if (!held.contains(terminal)) {
			result << terminal;
		}
	}
	return result;
}

/**
	Where a line and a rectangle meet: a point of either inside the
	other, or the line crossing one of the rectangle's edges.
	@param reach
	@param line
*/
static bool rectMeetsLine(const QRectF &reach, const QLineF &line)
{
	if (reach.contains(line.p1()) || reach.contains(line.p2())) {
		return true;
	}
	const QLineF edges[4] = {
		QLineF(reach.topLeft(), reach.topRight()),
		QLineF(reach.topRight(), reach.bottomRight()),
		QLineF(reach.bottomRight(), reach.bottomLeft()),
		QLineF(reach.bottomLeft(), reach.topLeft())};
	QPointF at;
	for (const QLineF &edge : edges) {
		if (line.intersects(edge, &at) == QLineF::BoundedIntersection) {
			return true;
		}
	}
	return false;
}

/**
	@brief BridgeManager::bridgesOverfilledBy
	@param project
	@param moved the elements being moved
	@return the bridges which cannot take what the movement would give
	them: a terminal of @p moved landing on one of their lines joins the
	bridge, and one which would fill it beyond its limit cannot be
	built. Asked at the place the elements stand right now.
*/
QList<Bridge *> BridgeManager::bridgesOverfilledBy(QETProject *project,
												   const QList<Element *> &moved)
{
	QList<Bridge *> overfilled;
	if (!project || moved.isEmpty()) {
		return overfilled;
	}

		//Only the folios the elements are on can hold a line they land on
	QSet<QUuid> folios;
	for (Element *element : moved) {
		if (element && element->diagram()) {
			folios.insert(element->diagram()->uuid());
		}
	}
	if (folios.isEmpty()) {
		return overfilled;
	}

	const auto bridges = project->bridges();
	for (Bridge *bridge : bridges)
	{
		if (!bridge) {
			continue;
		}
		bool on_these_folios = false;
		const auto parts = bridge->parts();
		for (const BridgePartData &part : parts) {
			if (folios.contains(part.diagram)) {
				on_these_folios = true;
				break;
			}
		}
		if (!on_these_folios) {
			continue;
		}

			//Only where one of the moved elements comes near a line of
			//the bridge: a line they keep out of cannot take anything
			//from them, and asking a folio anyway walks its items once
			//for every step of the gesture (review of #1651)
		bool comes_near = false;
		for (Element *element : moved) {
			if (!element || !element->diagram()) {
				continue;
			}
			const QRectF reach = element->sceneBoundingRect().adjusted(-50, -50, 50, 50);
			for (const BridgePartData &part : parts) {
				if (element->diagram()->uuid() != part.diagram) {
					continue;
				}
				if (rectMeetsLine(reach, QLineF(part.p1, part.p2))) {
					comes_near = true;
					break;
				}
			}
			if (comes_near) {
				break;
			}
		}
		if (!comes_near) {
			continue;
		}

		int gained = 0;
		const auto after = terminalsOfBridge(project, bridge);
		for (const BridgeTerminal &terminal : after) {
			if (!bridge->hasTerminal(terminal)) {
				++gained;
			}
		}
		if (gained > 0 && bridge->wouldExceed(gained)) {
			overfilled << bridge;
		}
	}
	return overfilled;
}

namespace {
	/**
		Where the pin named @p dock of @p moved stands now, and whether
		that pin belongs to @p moved at all.
	*/
	QPointF pinPosition(Bridge *bridge,
						const QString &dock,
						Element *moved,
						bool *found)
	{
		*found = false;
		QString wanted_element;
		QString wanted_pin = dock;
		const int bar = dock.indexOf(QLatin1Char('|'));
		if (bar >= 0) {
			wanted_element = dock.left(bar);
			wanted_pin = dock.mid(bar + 1);
		}
		const auto lands_on = bridge->landings();
		for (const BridgeTerminal &landing : lands_on)
		{
			const auto element = landing.element;
			if (!moved || moved->uuid() != element) {
				continue;
			}
			if (!wanted_element.isEmpty()
				&& moved->uuid().toString() != wanted_element) {
				continue;
			}
			for (Terminal *pin : moved->terminals()) {
				if (pin->stableUuid().toString() == wanted_pin) {
					*found = true;
					return pin->dockConductor();
				}
			}
		}
		return QPointF();
	}
}

/**
	@brief BridgeManager::dockAt
	@param project
	@param bridge
	@param point where a drawn end stands
	@param tolerance how far a pin may stand from it to be docked to it
	@return the pin of one of the bridge's landings the end is docked to,
	empty when it stands on its own
*/
QString BridgeManager::dockAt(QETProject *project,
							  Bridge *bridge,
							  const QPointF &point,
							  qreal tolerance)
{
	if (!project || !bridge) {
		return {};
	}
	QString dock;
	qreal nearest = tolerance;
	const auto lands_on = bridge->landings();
	for (const BridgeTerminal &landing : lands_on)
	{
		Element *element = elementFor(project, landing);
		if (!element) {
			continue;
		}
		for (Terminal *pin : element->terminals())
		{
			const qreal distance = QLineF(pin->dockConductor(), point).length();
				//Closer than the tolerance, not at the very edge of it:
				//a line drawn a whole grid step away from the pins --
				//in the middle between two symbols, say -- does not
				//stand on one, and an end which does not stand on its
				//pin may never be dragged onto it when the symbol goes
			if (distance < nearest) {
				nearest = distance;
					//Named after the symbol AND the pin: a copied
					//symbol carries pins of the very same name, and an
					//end docked to one symbol may never be stolen by
					//its copy
				dock = element->uuid().toString() + QLatin1Char('|')
						+ pin->stableUuid().toString();
			}
		}
	}
	return dock;
}

/**
	@brief BridgeManager::bridgeCarriedBy
	@param project
	@param element a sheet reference
	@return the bridge that reference is carried on by, or nullptr
*/
Bridge *BridgeManager::bridgeCarriedBy(QETProject *project, Element *element)
{
	if (!project || !element) {
		return nullptr;
	}
	const auto bridges = project->bridges();
	for (Bridge *bridge : bridges)
	{
		if (!bridge) {
			continue;
		}
		const auto lands_on = bridge->landings();
		for (const BridgeTerminal &landing : lands_on) {
			if (elementFor(project, landing) == element) {
				return bridge;
			}
		}
	}
	return nullptr;
}

/**
	@brief BridgeManager::joinOverLink
	@param project
	@param one
	@param other the two sheet references being linked
	@param parent the step this goes with
*/
void BridgeManager::joinOverLink(QETProject *project,
								 Element *one,
								 Element *other,
								 QUndoCommand *parent)
{
	if (!project || !one || !other || !parent) {
		return;
	}
	Bridge *first = bridgeCarriedBy(project, one);
	Bridge *second = bridgeCarriedBy(project, other);
	if (!first || !second || first == second) {
		return;
	}

		//The unit is the one which carries the voltage -- the one the
		//other half is packed onto, the way the GUI does it -- and where
		//both or neither of them do, the one holding more of the drawing
	Bridge *into = first;
	if (second->tensionText() != first->tensionText()) {
		if (!second->tensionText().isEmpty()) {
			into = second;
		}
	} else if (second->klemmCount() > first->klemmCount()) {
		into = second;
	}
	Bridge *from = (into == first) ? second : first;

		//One bar lies across one Klemmleiste: halves of two of them
		//are not one unit and are left apart
	QList<BridgeTerminal> whole = into->landings();
	const auto taken = from->landings();
	for (const BridgeTerminal &landing : taken) {
		if (!whole.contains(landing)) {
			whole << landing;
		}
	}
	if (!clashingStrips(project, whole).isEmpty()) {
		return;
	}

	new MergeBridgesCommand(from, into, parent);

		//What the unit says goes onto the wires of the whole of it --
		//the list as it stands when the two are one, so the far half
		//says it too
	QList<BridgeTerminal> unit = into->terminals();
	const auto from_landings = from->landings();
	for (const BridgeTerminal &landing : from_landings) {
		if (!unit.contains(landing)) {
			unit << landing;
		}
	}
	writeInformation(project, unit,
					 BridgeInformation{into->tensionText()}, parent);
}

/**
	@brief BridgeManager::joinTarget
	@param project
	@param landings where a line comes to
	@param self the bridge asking, never the answer
	@return the bridge one of those landings reaches through a sheet
	reference -- the one the reference, or the one it is linked to, is
	already carried on by -- or nullptr when there is none. What is one
	bridge carried on over the sheets is one unit: a line landing on
	one half of it joins the whole of it.
*/
Bridge *BridgeManager::joinTarget(QETProject *project,
								  const QList<BridgeTerminal> &landings,
								  Bridge *self)
{
	if (!project) {
		return nullptr;
	}
	for (const BridgeTerminal &landing : landings)
	{
		Element *element = elementFor(project, landing);
		if (!element || !(element->linkType() & Element::AllReport)) {
			continue;
		}
			//The reference itself, and the one it is linked to: the
			//half of a bridge carried on over the sheets stands on the
			//other sheet behind that link
		QList<Element *> system;
		system << element;
		const auto linked = element->linkedElements();
		for (Element *other : linked) {
			system << other;
		}
		for (Element *member : std::as_const(system))
		{
			const auto bridges = project->bridges();
			for (Bridge *bridge : bridges)
			{
				if (!bridge || bridge == self) {
					continue;
				}
				const auto lands_on = bridge->landings();
				for (const BridgeTerminal &on : lands_on) {
					if (elementFor(project, on) == member) {
						return bridge;
					}
				}
			}
		}
	}
	return nullptr;
}

/**
	@brief BridgeManager::refreshReferences
	@param project
	@param landings where a bridge comes or goes
	Every sheet reference among them reads again what hangs on it: what
	a reference says follows the drawing, and a bridge landed on one is
	as much a thing hung on it as a wire is.
*/
void BridgeManager::refreshReferences(QETProject *project,
									  const QList<BridgeTerminal> &landings)
{
	if (!project) {
		return;
	}
	for (const BridgeTerminal &landing : landings)
	{
		Element *element = elementFor(project, landing);
		if (!element || !(element->linkType() & Element::AllReport)) {
			continue;
		}
		const auto texts = element->dynamicTextItems();
		for (DynamicElementTextItem *text : texts) {
			if (text) {
				text->refreshConnection();
			}
		}
	}
}

/**
	@brief BridgeManager::pairReferences
	@param project
	@param bridge
	@param parent the step this goes with
*/
void BridgeManager::pairReferences(QETProject *project, Bridge *bridge, QUndoCommand *parent)
{
	if (!project || !bridge || !parent) {
		return;
	}

	QList<Element *> free_references;
	const auto lands_on = bridge->references();
	for (const BridgeTerminal &landing : lands_on)
	{
		Element *element = elementFor(project, landing);
		if (element && element->isFree()) {
			free_references << element;
		}
	}

		//A going arrow is linked with a coming one and never with its
		//own kind: what the drawing pairs is the way out of a sheet
		//and the way into it
	for (Element *out : std::as_const(free_references))
	{
		if (!out->isFree()) {
			continue;
		}
		for (Element *in : std::as_const(free_references))
		{
			if (in == out || !in->isFree()) {
				continue;
			}
			const bool pair_ok =
					(out->linkType() == Element::NextReport
					 && in->linkType() == Element::PreviousReport)
					|| (out->linkType() == Element::PreviousReport
						&& in->linkType() == Element::NextReport);
			if (!pair_ok) {
				continue;
			}
			auto *link = new LinkElementCommand(out, parent);
			link->setLink(in);
			break;
		}
	}
}

/**
	@brief BridgeManager::redock
	@param project
	@param bridge
	@param part the drawn line whose ends are worked out again
*/
void BridgeManager::redock(QETProject *project, Bridge *bridge, const QUuid &part)
{
	if (!project || !bridge) {
		return;
	}
	const auto parts = bridge->parts();
	for (const BridgePartData &data : parts) {
		if (data.uuid != part) {
			continue;
		}
		bridge->setPartDocks(part,
							 dockAt(project, bridge, data.p1),
							 dockAt(project, bridge, data.p2));
		return;
	}
}

/**
	@brief BridgeManager::followDocks
	@param project
	@param moved the symbol which was moved
*/
namespace {
	int reading_symbols = 0;
}

void BridgeManager::beginReadingSymbols()
{
	++reading_symbols;
}

void BridgeManager::endReadingSymbols()
{
	if (reading_symbols > 0) {
		--reading_symbols;
	}
}

void BridgeManager::followDocks(QETProject *project, Element *moved)
{
	if (!project || !moved || !moved->diagram()) {
		return;
	}
	if (reading_symbols > 0) {
		return;
	}

	const auto bridges = project->bridges();
	for (Bridge *bridge : bridges)
	{
		if (!bridge) {
			continue;
		}
		for (const BridgePartData &data : bridge->parts())
		{
			QPointF p1 = data.p1;
			QPointF p2 = data.p2;
			bool follows = false;

			for (int end = 0 ; end < 2 ; ++end)
			{
				const QString dock = end ? data.dock2 : data.dock1;
				if (dock.isEmpty()) {
					continue;
				}
				bool found = false;
				const QPointF at = pinPosition(bridge, dock, moved, &found);
				if (!found) {
					continue;
				}
				if (end) {
					p2 = at;
				} else {
					p1 = at;
				}
				follows = true;
			}

			if (!follows) {
				continue;
			}
				//A line a gesture is carrying goes where the gesture
				//takes it: its ends are not pulled onto the pins of
				//the symbols while it travels along with them, which
				//is what would leave the line at the lower end of the
				//symbols it was drawn in the middle of
			BridgePart *carried = nullptr;
			for (BridgePart *part : BridgePart::allParts()) {
				if (part && part->partUuid() == data.uuid) {
					carried = part;
					break;
				}
			}
			if (carried && carried->inLineGesture()) {
				continue;
			}
			bridge->setPartGeometry(data.uuid, p1, p2);
			if (carried) {
				carried->setLine(p1, p2);
			}
		}
	}
}

/**
	Which wire the symbols a bridge landing on @p element carry, @p
	own's own wire apart when it is named.
	@param project
	@param element the symbol the bridge lands on
	@param own the symbol whose own wire is left out, nullptr to take it
	like any other
	@return that wire, or nullptr when none of them is wired
*/
static Conductor *wireBehindBridge(QETProject *project,
                                   Element *element,
                                   Element *own)
{
	if (!project || !element) {
		return nullptr;
	}
		//Built once for the whole walk, and nothing is built for it:
		//elementFor() goes through every element of the project on every
		//landing of every bridge, and would build every folio to do so
	const QHash<QUuid, Element *> bridgeable = builtBridgeableElements(project);
	const auto element_at = [&bridgeable](const BridgeTerminal &landing) {
		return bridgeable.value(landing.element);
	};
	const auto bridges = project->bridges();
	for (Bridge *bridge : bridges)
	{
		if (!bridge) {
			continue;
		}
		const auto lands_on = bridge->landings();
		bool lands_here = false;
		for (const BridgeTerminal &landing : lands_on) {
			if (element_at(landing) == element) {
				lands_here = true;
				break;
			}
		}
		if (!lands_here) {
			continue;
		}
		for (const BridgeTerminal &landing : lands_on)
		{
			Element *landed = element_at(landing);
			if (!landed || landed == own) {
				continue;
			}
			for (Terminal *pin : landed->terminals()) {
				for (Conductor *wire : pin->conductors()) {
					if (wire && wire->medium() == TerminalData::Electrical) {
						return wire;
					}
				}
			}
		}
	}
	return nullptr;
}

/**
	@brief BridgeManager::wireOfBridgeAt
	@param project
	@param element
	@return the wire behind a bridge landing on that symbol, or nullptr
	when no bridge is plugged into it. The values a text of the symbol
	shows come from that wire: the bridge carries its voltage, and the
	wire is where it comes from. A conductor of another medium than
	electrical is no wire.
*/
Conductor *BridgeManager::wireOfBridgeAt(QETProject *project, Element *element)
{
	return wireBehindBridge(project, element, nullptr);
}

/**
	@brief BridgeManager::wireBehindBridgeAt
	@param project
	@param element a symbol a bridge lands on
	@return the wire one of the other symbols that bridge lands on is
	wired to, or nullptr when there is none. The symbol's own wire is
	left out: its texts read that one first, so asking it again could
	only give back what they already say -- nothing at all, when this is
	asked (@see DynamicElementTextItem::valueOf).
*/
Conductor *BridgeManager::wireBehindBridgeAt(
		QETProject *project, Element *element)
{
	return wireBehindBridge(project, element, element);
}

/**
	@brief BridgeManager::locationOf
	@param project
	@param bridge
	@return where this bridge stands: which sheet, which column and
	which row of it -- the way a cross-reference names a place, so two
	bridges are told apart by where they are. Empty when the bridge
	lands on nothing of the drawing yet.
*/
QString BridgeManager::locationOf(QETProject *project, Bridge *bridge)
{
	if (!project || !bridge || bridge->terminals().isEmpty()) {
		return {};
	}
	Element *element = elementFor(project, bridge->terminals().first());
	if (!element || !element->diagram()) {
		return {};
	}
	return autonum::AssignVariables::genericXref(element);
}

/**
	@brief BridgeManager::stripNameOf
	@param project
	@param element a terminal symbol
	@return the name of the Klemmleiste that symbol sits in, or what
	its label says when it sits in none: a symbol labelled X1:7 is of
	the strip X1, whatever holds it.
*/
QString BridgeManager::stripNameOf(QETProject *project, Element *element)
{
	if (!project || !element) {
		return {};
	}
	const auto strips = project->terminalStrip();
	for (TerminalStrip *strip : strips)
	{
		if (!strip) {
			continue;
		}
		const auto real_terminals = strip->realTerminals();
		bool in_this = false;
		QString prefix;
		for (const QSharedPointer<RealTerminal> &real_t : real_terminals)
		{
			if (!real_t) {
				continue;
			}
			if (real_t->element() == element) {
				in_this = true;
			}
			const QString label = real_t->label();
			const int colon = label.indexOf(QLatin1Char(':'));
			if (prefix.isEmpty() && colon > 0) {
				prefix = label.left(colon);
			}
		}
		if (in_this) {
				//A strip with a name is known by it; one without is
				//known by what its terminals are labelled
			return strip->name().isEmpty() ? prefix : strip->name();
		}
	}

	const QString label = element->elementInformations()
			.value(QETInformation::ELMT_LABEL).toString();
	const int colon = label.indexOf(QLatin1Char(':'));
	return colon > 0 ? label.left(colon) : label;
}

/**
	@brief BridgeManager::clashingStrips
	@param project
	@param landings where a bridge is plugged in
	@return the Klemmleisten which clash -- where the Klemmen on one
	sheet sit in more than one of them -- or an empty list. One bar of
	a bridge lies across one Klemmleiste: a bridge may run over the
	sheets behind a sheet reference, but on each of them it lies in one
	of them. A sheet reference is the way to the next sheet and fills
	no place of the bridge, so it is never asked.
*/
QStringList BridgeManager::clashingStrips(QETProject *project,
										  const QList<BridgeTerminal> &landings)
{
	QMap<QString, QSet<QString>> on_sheet;
	for (const BridgeTerminal &landing : landings)
	{
		if (landing.reference) {
			continue;
		}
		Element *element = elementFor(project, landing);
		if (!element)
		{
				//What is not a bridgeable Anschluss may still name a
				//symbol of a drawing: a Klemme sitting in no
				//Klemmleiste is a symbol like any other
			for (Diagram *diagram : project->diagrams())
			{
				const auto elements = diagram->elements();
				for (Element *candidate : elements) {
					if (candidate && candidate->uuid() == landing.element) {
						element = candidate;
						break;
					}
				}
				if (element) {
					break;
				}
			}
		}
		if (!element) {
			continue;
		}
		const QString sheet = element->diagram()
				? element->diagram()->uuid().toString() : QString();
		on_sheet[sheet].insert(stripNameOf(project, element));
	}

	QStringList clashing;
	for (const QSet<QString> &names : std::as_const(on_sheet))
	{
		if (names.size() > 1) {
			for (const QString &name : names) {
				if (!clashing.contains(name)) {
					clashing << name;
				}
			}
		}
	}
	clashing.sort();
	return clashing;
}

/**
	@brief BridgeManager::bridgeLandsOn
	@param project
	@param element
	@return true when one of the bridges of the drawing lands on that
	symbol -- a terminal, or the connection of a sheet reference
*/
bool BridgeManager::bridgeLandsOn(QETProject *project, Element *element)
{
	if (!project || !element) {
		return false;
	}
	const auto bridges = project->bridges();
	for (Bridge *bridge : bridges)
	{
		if (!bridge) {
			continue;
		}
		const auto lands_on = bridge->landings();
		for (const BridgeTerminal &terminal : lands_on) {
			if (elementFor(project, terminal) == element) {
				return true;
			}
		}
	}
	return false;
}

/**
	@brief BridgeManager::linkJoinsBridgeToWire
	@param project
	@param first one side of a link about to be made
	@param second the other side of it
	@return true when that link would join a bridge to a wire: a bar in
	the cabinet and a wire on the drawing are not one thing, whatever
	brings them to the same connection. Asked when the link is made --
	while a line is drawn nobody knows yet what it will meet.
*/
bool BridgeManager::linkJoinsBridgeToWire(QETProject *project,
										  Element *first,
										  Element *second)
{
	const bool first_on_bridge = bridgeLandsOn(project, first);
	const bool second_on_bridge = bridgeLandsOn(project, second);
	return first_on_bridge != second_on_bridge;
}

/**
	@brief BridgeManager::linkJoinsDifferentStrips
	@param project
	@param first
	@param second the two sheet references being linked
	@return true when linking them would join bridges whose Klemmen
	are of two Klemmleisten. One bar of a bridge lies across one of
	them, whatever sheet it stands on: what the Folienverweis would
	join is held to it as well.
*/
bool BridgeManager::linkJoinsDifferentStrips(QETProject *project,
											 Element *first,
											 Element *second)
{
	if (!project || !first || !second) {
		return false;
	}
	Bridge *one = bridgeCarriedBy(project, first);
	Bridge *other = bridgeCarriedBy(project, second);
	if (!one || !other || one == other) {
		return false;
	}

	QList<BridgeTerminal> unit = one->landings();
	const auto other_landings = other->landings();
	for (const BridgeTerminal &landing : other_landings) {
		if (!unit.contains(landing)) {
			unit << landing;
		}
	}
	return !clashingStrips(project, unit).isEmpty();
}

/**
	@brief BridgeManager::bridgeByUuid
	@param project
	@param uuid
	@return the bridge with that identity, or nullptr
*/
Bridge *BridgeManager::bridgeByUuid(QETProject *project, const QUuid &uuid)
{
	if (!project || uuid.isNull()) {
		return nullptr;
	}
	const auto bridges = project->bridges();
	for (Bridge *bridge : bridges) {
		if (bridge && bridge->uuid() == uuid) {
			return bridge;
		}
	}
	return nullptr;
}

/**
	@brief BridgeManager::elementFor
	@param project
	@param terminal
	@return the terminal symbol that terminal names, or nullptr
*/
Element *BridgeManager::elementFor(QETProject *project, const BridgeTerminal &terminal)
{
	return bridgeableElements(project).value(terminal.element);
}

/**
	@brief BridgeInformation::shown
	@return what a choice shows for this: the voltage, and the drawing
	when it carries one. Two sets are told apart by it, so it says what
	the user is choosing between in words rather than in a colour code.
*/
QString BridgeInformation::shown() const
{
	QStringList parts;
	if (!tension.isEmpty()) {
		parts << tension;
	}
	if (carries_drawing) {
		parts << colourName(drawing.color);
		const QString style = lineStyleName(drawing.style);
		if (!style.isEmpty()) {
			parts << style;
		}
		parts << QString::number(drawing.cond_size);
	}
	return parts.join(QStringLiteral(", "));
}

/**
	@brief BridgeManager::informationOf
	@param project
	@param terminal
	@return what that very pin carries: the voltage/protocol of a wire
	wired to it, the very value the wires carry themselves -- and,
	where the project has bridges join the circuit, the drawing of that
	wire, since one node draws itself the same everywhere. Read live,
	so the bridge follows them the way they follow each other. A symbol
	with several terminals is asked at the pin the bridge lands on:
	each of them may carry a different voltage and none of them carries
	a function across a bridge.
*/
BridgeInformation BridgeManager::informationOf(QETProject *project, const BridgeTerminal &terminal)
{
	BridgeInformation information;
	Element *element = elementFor(project, terminal);
	if (!element) {
		return information;
	}
		//The drawing is carried where the project has bridges join the
		//circuit: one node draws itself the same everywhere, the way it
		//carries one voltage. Without the box a bridge is documentation
		//only and says nothing of how the wires are drawn
	const bool joins = project && project->bridgesJoinPotential();
		//... and where it is, a wire which carries no voltage still
		//says how the node draws itself
	BridgeInformation without_voltage;

	const auto pins = element->terminals();
	for (Terminal *pin : pins)
	{
		//Every pin of the terminal: a bridge sitting across a
		//terminal reaches all of them
		const auto conductors = pin->conductors();
		for (Conductor *conductor : conductors)
		{
			if (!conductor) {
				continue;
			}
			const ConductorProperties properties = conductor->properties();
			const QString tension = properties.m_tension_protocol;
			if (!joins) {
				if (!tension.isEmpty()) {
					information.tension = tension;
					return information;
				}
				continue;
			}
				//The drawing goes with the voltage, and is taken from
				//the first wire when none of them carries one
			if (!without_voltage.carries_drawing) {
				without_voltage.drawing.copyNodeProperties(properties);
				without_voltage.carries_drawing = true;
			}
			if (!tension.isEmpty()) {
				information.tension = tension;
				information.drawing.copyNodeProperties(properties);
				information.carries_drawing = true;
				return information;
			}
		}
	}
	return without_voltage;
}

/**
	@brief BridgeManager::informationSets
	@param project
	@param terminals
	@return the distinct sets of information those terminals carry: one
	when they agree, more when they do not and the user has to be asked
	which the bridge takes. Every pin of every terminal is asked -- a
	symbol may carry several and each of them may say something else --
	so the question sees all of them and not only the one the line
	happened to run closest to. Only the voltage/protocol, and the
	drawing of the wire where the project has bridges join the circuit:
	a bridge crosses those and nothing else, and never the function.
*/
QList<BridgeInformation> BridgeManager::informationSets(QETProject *project,
														const QList<BridgeTerminal> &terminals)
{
	QList<BridgeInformation> sets;
		//The drawing is carried where the project has bridges join the
		//circuit. Without the box a bridge is documentation only and
		//carries the voltage alone: a wire with none says nothing, as
		//it always did
	const bool joins = project && project->bridgesJoinPotential();
	for (const BridgeTerminal &terminal : terminals)
	{
		Element *element = elementFor(project, terminal);
		if (!element) {
			continue;
		}
		const auto pins = element->terminals();
		for (Terminal *pin : pins)
		{
			const auto conductors = pin->conductors();
			for (Conductor *conductor : conductors)
			{
				if (!conductor) {
					continue;
				}
				const ConductorProperties properties = conductor->properties();
				const QString tension = properties.m_tension_protocol;
				if (tension.isEmpty() && !joins) {
					continue;
				}
				BridgeInformation information;
				information.tension = tension;
				if (joins) {
						//The drawing goes with the voltage, and on its
						//own where there is none: how the node draws
						//itself is what two wires drawn differently
						//disagree on
					information.drawing.copyNodeProperties(properties);
					information.carries_drawing = true;
				}
				if (!sets.contains(information)) {
					sets << information;
				}
			}
		}
	}
	return sets;
}

/**
	@brief BridgeManager::writeInformation
	@param project
	@param terminals the terminals the bridge lands on
	@param information what the bridge carries
	@param parent the undo step this goes with

	Give the wires wired to those pins what the bridge carries, so the
	bridge and the wires it sits on say the same thing: one circle, never
	half of one. The voltage and the protocol cross a bridge -- and,
	where the project has bridges join the circuit, the drawing of the
	wire goes with them, since one node draws itself the same everywhere.
	Never the function: that is the very business a separated function
	keeps to itself.

	Every wire which is connected goes with it: at the pin the bridge
	lands on, and on through the potential that pin belongs to, however
	far that reaches and however the function separation draws its lines.
	A wire which already says it is left alone; the rest goes with
	whatever was being done (@p parent), so it is one undo step.
*/
void BridgeManager::writeInformation(QETProject *project,
									 const QList<BridgeTerminal> &terminals,
									 const BridgeInformation &information,
									 QUndoCommand *parent)
{
	if (!project) {
		return;
	}

	QSet<Conductor *> conductors;
	for (const BridgeTerminal &terminal : terminals)
	{
		Element *element = elementFor(project, terminal);
		if (!element) {
			continue;
		}
		const auto pins = element->terminals();
		for (Terminal *pin : pins)
		{
			//Every pin of the terminal: a bridge sitting across a
			//terminal reaches all of them
			const auto attached = pin->conductors();
			for (Conductor *conductor : attached)
			{
				if (!conductor) {
					continue;
				}
				conductors << conductor;
				const auto related = conductor->relatedPotentialConductors();
				for (Conductor *other : related) {
					conductors << other;
				}
					//And over a function separation, the way the wires
					//themselves let the voltage cross it: the voltage
					//describes the node and not one side of it -- so an
					//edit reaches every terminal and every pin of the net
					//just as it does when made by hand on one wire
				const auto separated = conductor->functionSeparatedConductors();
				for (Conductor *other : separated) {
					conductors << other;
				}
			}
		}
	}

	const bool carries = information.carries_drawing
			&& project->bridgesJoinPotential();
	for (Conductor *conductor : std::as_const(conductors))
	{
		if (!conductor) {
			continue;
		}
		const ConductorProperties before = conductor->properties();
		ConductorProperties after = before;
			//The drawing goes with it where the project has bridges join
			//the circuit: one node draws itself the same everywhere
		if (carries) {
			after.copyNodeProperties(information.drawing);
		}
		after.m_tension_protocol = information.tension;
		if (after == before) {
			continue;
		}

		QVariant old_value, new_value;
		old_value.setValue(before);
		new_value.setValue(after);
		new QPropertyUndoCommand(conductor, "properties", old_value, new_value, parent);
	}
}

/**
	@brief BridgeManager::conductorsOverBridges
	@param project
	@param edited the wires being edited
	@return the wires the bridges reach from them.

	A bridge sits across the terminals it lands on, so a voltage reaching
	one of their wires reaches every wire of every terminal of the bridge
	-- and a wire of those reaches the next bridge sitting on its own
	terminal, however many bridges the way is paved with. Only the
	voltage and the protocol cross a bridge, never the function.
*/
QList<Conductor *> BridgeManager::conductorsOverBridges(QETProject *project,
													   const QList<Conductor *> &edited)
{
	QList<Conductor *> reached;
	if (!project || edited.isEmpty()) {
		return reached;
	}

	QSet<Conductor *> seen;
	QList<Conductor *> work;
	for (Conductor *conductor : edited) {
		if (conductor && !seen.contains(conductor)) {
			seen << conductor;
			work << conductor;
		}
	}

		//The pins reached so far: a bridge lands on a terminal whatever
		//pin of it the line ran closest to
	QSet<BridgeTerminal> touched;

	const auto bridges = project->bridges();
	while (!work.isEmpty())
	{
		Conductor *conductor = work.takeFirst();

		const auto ends = QList<Terminal *>{conductor->terminal1, conductor->terminal2};
		for (Terminal *end : ends)
		{
			Element *element = end ? end->parentElement() : nullptr;
			if (!element) {
				continue;
			}
			BridgeTerminal terminal;
			terminal.element = element->uuid();
			terminal.terminal = end->stableUuid().toString();
			touched << terminal;
		}

		const auto add = [&](QSet<Conductor *> others) {
			for (Conductor *other : others) {
				if (other && !seen.contains(other)) {
					seen << other;
					reached << other;
					work << other;
				}
			}
		};
		add(conductor->relatedPotentialConductors());
		add(conductor->functionSeparatedConductors());

		for (Bridge *bridge : bridges)
		{
			if (!bridge) {
				continue;
			}
			bool lands = false;
			const auto lands_on = bridge->terminals();
			for (const BridgeTerminal &terminal : lands_on) {
				for (const BridgeTerminal &mine : touched) {
					if (mine.element == terminal.element) {
						lands = true;
						break;
					}
				}
				if (lands) {
					break;
				}
			}
			if (!lands) {
				continue;
			}

			for (const BridgeTerminal &terminal : lands_on)
			{
				Element *element = elementFor(project, terminal);
				if (!element) {
					continue;
				}
				QSet<Conductor *> on_the_terminal;
				const auto pins = element->terminals();
				for (Terminal *pin : pins) {
					for (Conductor *wire : pin->conductors()) {
						if (wire && !seen.contains(wire)) {
							on_the_terminal << wire;
						}
					}
				}
				add(on_the_terminal);
			}
		}
	}
	return reached;
}

/**
	@brief BridgeManager::bridgesForStrip
	@param project
	@param strip
	@return what the drawing says about the bridges of that strip: every
	drawn bridge whose terminals sit in it, as the span it lies across --
	the bar sits on every terminal between its ends, so it takes its
	track there too.
*/
QList<TerminalStrip::DrawingBridge> BridgeManager::bridgesForStrip(QETProject *project,
																	TerminalStrip *strip)
{
	QList<TerminalStrip::DrawingBridge> list;
	if (!project || !strip) {
		return list;
	}

	const auto bridges = project->bridges();
	for (Bridge *bridge : bridges)
	{
		if (!bridge) {
			continue;
		}

			//The terminals of this strip the bridge lands on
		QVector<QSharedPointer<RealTerminal>> landed;
		const auto lands_on = bridge->terminals();
		for (const BridgeTerminal &terminal : lands_on)
		{
			Element *element = elementFor(project, terminal);
			auto *terminal_element = element ? dynamic_cast<TerminalElement *>(element) : nullptr;
			const QSharedPointer<RealTerminal> real_t =
					terminal_element ? terminal_element->realTerminal() : QSharedPointer<RealTerminal>();
				//A symbol joined to a level puts the bridge on the
				//level's own terminal (issue #2136)
			const auto level_ = real_t ? real_t->blockHead()
					: QSharedPointer<RealTerminal>();
			if (level_ && level_->parentStrip() == strip
					&& !landed.contains(level_)) {
				landed << level_;
			}
		}
		if (landed.isEmpty()) {
			continue;
		}

			//The bar lies across every terminal between its ends, but it
			//is plugged into the ones it was drawn over and no other: a
			//point on a terminal it only runs across would say the bridge
			//lands there, and it does not
		TerminalStrip::DrawingBridge drawn;
		drawn.source = bridge->uuid();
		drawn.real_terminals = landed;
		drawn.color = bridge->color();
			//The groove its bar sits in is the one the drawing gave it
		drawn.track = qBound(1, bridge->column(), 4);
		list << drawn;
	}
	return list;
}

/**
	@brief BridgeManager::tensionOf
	@param project
	@param bridge
	@return the voltage/protocol the bridge carries
*/
QString BridgeManager::tensionOf(QETProject *project, Bridge *bridge)
{
	Q_UNUSED(project)
	return bridge ? bridge->tensionText() : QString();
}


/**
	@brief BridgeManager::chooseJoinedNumber
	@see bridgemanager.h. Only numbers are compared: two potentials of
	which at most one carries a number are joined as they are, and the
	numbering gives the rest one number when it is next run. A terminal
	block whose function separation is ticked is never joined
	(relatedPotentialTerminal()) and brings no wire here either.
*/
bool BridgeManager::chooseJoinedNumber(QETProject *project,
									   const QList<Element *> &blocks,
									   JoinedNumber *answer,
									   QWidget *widget,
									   Joint joint,
									   bool *several)
{
	if (!project || !answer) {
		return true;
	}
		//A terminal's bridges and its other symbols join the circuit as
		//one: all the symbols of each terminal count, also of one whose
		//first symbol is kept out by its function separation (#2136)
	const bool joined_terminals = joint == Joint::OneTerminal;
	const bool one_circuit = project->joinedTerminalsOneCircuit();
	QList<Element *> symbols;
	bool bridged = !joined_terminals;
	for (Element *block : blocks) {
		if (!block || symbols.contains(block)) continue;
		symbols << block;
		const auto *terminal = qobject_cast<TerminalElement *>(block);
		if (!terminal) continue;
		const auto real = terminal->realTerminal();
		const auto head = real ? real->blockHead() : real;
		const bool in_bridge = head && head->isBridged();
		bridged = bridged || in_bridge;
			//A bridge drawn on a folio joins the symbol it lands on: the
			//others are on that circuit only over something else
		if (joint == Joint::DrawnBridge && !one_circuit && !in_bridge)
			continue;
		for (TerminalElement *other : terminal->otherDrawings())
			if (!symbols.contains(other)) symbols << other;
	}
	if (!(bridged && project->bridgesJoinPotential())
		&& !(joined_terminals && one_circuit)) {
		return true;
	}

		//The potentials the bridge would join, each found as it stands
		//now -- the ones bridged together already are one -- with the
		//rule a rename follows: a project that chains folio reports by
		//wire function names each folio's part of a potential on its own
	const bool stop_at_report_links = project->chainsByWireFunction();
	QHash<Conductor *, int> potential_of;
	QList<QList<Conductor *>> potentials;
	for (Element *block : std::as_const(symbols)) {
		if (QET::infoFlagIsTrue(block->elementInformations()
				.value(QStringLiteral("potential_isolating")).toString())) {
			continue;
		}
			//A block with no wire of its own may be on a potential already,
			//over a bridge or another symbol of the same terminal (#2136)
		QList<Terminal *> pins = block->terminals();
		if (!pins.isEmpty()) {
			pins << relatedPotentialTerminal(pins.first(), true);
		}
		for (Terminal *pin : std::as_const(pins)) {
			for (Conductor *wire : pin->conductors()) {
				if (!wire || potential_of.contains(wire)) continue;
					//Only wires have a potential, and a number to join
				if (wire->medium() != TerminalData::Electrical) continue;
				QList<Conductor *> potential {wire};
				const auto others = wire->relatedPotentialConductors(
							true, nullptr, false, stop_at_report_links);
				for (Conductor *other : others)
					if (!potential_of.contains(other)) potential << other;
				for (Conductor *member : std::as_const(potential))
					potential_of.insert(member, static_cast<int>(potentials.size()));
				potentials << potential;
			}
		}
	}

		//The number each potential carries -- the first in order when it
		//carries several already -- and one wire holding it. Two
		//potentials of one number, or a number against none, ask nothing
	QMap<QString, Conductor *> holder_of;
	for (const QList<Conductor *> &potential : std::as_const(potentials)) {
		QMap<QString, Conductor *> own;
		for (Conductor *wire : potential)
			if (!wire->properties().text.isEmpty())
				own.insert(wire->properties().text, wire);
		if (!own.isEmpty() && !holder_of.contains(own.firstKey()))
			holder_of.insert(own.firstKey(), own.first());
	}
	if (holder_of.size() < 2) {
		return true;
	}
	if (several) {
		*several = true;
		return true;
	}

		//The number is all that is given, so the number is all that is
		//shown to choose from
	QList<ConductorProperties> choices;
	for (Conductor *wire : std::as_const(holder_of)) {
		ConductorProperties number;
		number.text = wire->properties().text;
		number.m_formula = wire->properties().m_formula;
		choices << number;
	}
	bool cancelled = false;
		//Several terminals may be joined in one go
	const QString label = joined_terminals && !symbols.isEmpty()
			? symbols.first()->actualLabel() : QString();
	const QString about = label.isEmpty()
			? QString() : QObject::tr("Terminal %1").arg(label);
	const ConductorProperties chosen =
			PotentialSelectorDialog::chosenProperties(choices, widget,
				&cancelled, about);
	if (cancelled) {
		return false;
	}
	const Conductor *source = holder_of.value(chosen.text);
	if (!source) {
		return true;
	}
	answer->wires = potential_of.keys();
	answer->chosen = chosen;
	answer->sequence = source->sequenceNum();
	return true;
}

bool BridgeManager::joinsSeveralNumbers(QETProject *project,
										const QList<Element *> &blocks,
										Joint joint)
{
	JoinedNumber none;
	bool several = false;
	chooseJoinedNumber(project, blocks, &none, nullptr, joint, &several);
	return several;
}

/**
	@brief BridgeManager::giveJoinedNumber
	@see bridgemanager.h. The number only -- text, formula, sequence: the
	colour, section, function... of each wire stay its own until the user
	edits them for the whole potential.
*/
void BridgeManager::giveJoinedNumber(const JoinedNumber &answer, QUndoCommand *parent)
{
	if (answer.isEmpty() || !parent) {
		return;
	}
	QVariant new_sequence;
	new_sequence.setValue(answer.sequence);
	for (Conductor *wire : answer.wires) {
		if (!wire) continue;
		ConductorProperties properties = wire->properties();
		properties.text = answer.chosen.text;
		properties.m_formula = answer.chosen.m_formula;
		if (properties == wire->properties() && wire->sequenceNum() == answer.sequence) {
			continue;
		}
		QVariant old_value, new_value, old_sequence;
		old_value.setValue(wire->properties());
		new_value.setValue(properties);
		old_sequence.setValue(wire->sequenceNum());
		new QPropertyUndoCommand(wire, "sequenceNum", old_sequence, new_sequence, parent);
		new QPropertyUndoCommand(wire, "properties", old_value, new_value, parent);
	}
}
