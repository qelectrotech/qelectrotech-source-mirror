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
#include "terminalelement.h"
#include <TerminalStrip/realterminal.h>
#include <TerminalStrip/terminalstrip.h>
#include <TerminalStrip/terminalstriplabels.h>
#include <diagram.h>
#include <qetapp.h>
#include <qetproject.h>
#include <shownkinds.h>

#include <QGraphicsLineItem>
#include <QGraphicsSimpleTextItem>
#include <QPen>

/**
	@brief TerminalElement::TerminalElement
	Default constructor
	@param location location of xml definition
	@param qgi parent QGraphicItem
	@param state int used to know if the creation of element have error
*/
TerminalElement::TerminalElement(const ElementsLocation &location,
				 QGraphicsItem *qgi, int *state) :
	Element(location, qgi, state, Element::Terminale)
{
	auto rt = new RealTerminal(this);
	m_real_terminal = rt->sharedRef();

		//A terminal that moves or turns may now be, or no longer be, the
		//first of its strip on its folio (TerminalStripLabels)
	auto moved = [this]() {
		if (auto *d = diagram())
			TerminalStripLabels::schedule(d);
		placeStripLabel();
			//The symbols joined to the same block say where this one is
		updateOtherDrawings();
	};
	connect(this, &Element::xChanged, this, moved);
	connect(this, &Element::yChanged, this, moved);
	connect(this, &Element::rotationChanged, this, moved);
	connect(this, &Element::mirrorChanged, this, moved);
}

TerminalElement::~TerminalElement()
{
		//Its texts go before QObject would drop this connection
	disconnect(m_watched_strip_connection);
	for (const auto &connection : std::as_const(m_folio_connections))
		disconnect(connection);
}

/**
	@brief TerminalElement::initLink
	@param project
*/
void TerminalElement::initLink(QETProject *project) {
	Element::initLink(project);
}

/**
 * @brief TerminalElement::realTerminal
 * @return the real terminal of this terminal element.
 */
QSharedPointer<RealTerminal> TerminalElement::realTerminal() const {
	return m_real_terminal;
}

/**
 * @brief TerminalElement::parentTerminalStrip
 * @return The parent terminal strip of this
 * terminal element or nullptr if not.
 */
TerminalStrip *TerminalElement::parentTerminalStrip() const {
	if (m_real_terminal) {
		return m_real_terminal->parentStrip();
	}
	return nullptr;
}

/**
	@brief TerminalElement::terminalStripChanged
	This terminal joined, left or changed terminal strip: its texts that
	show the strip's name, installation or location are drawn again, and
	follow the new strip when it is renamed (issue #2046). The same for
	the text that shows the other drawings of its block (issue #2136).
*/
void TerminalElement::terminalStripChanged()
{
	TerminalStrip *strip = parentTerminalStrip();
	if (strip != m_watched_strip) {
		disconnect(m_watched_strip_connection);
		m_watched_strip = strip;
			//dataChanged also comes for every change of a terminal of
			//the strip: the texts are drawn again only when what they
			//show changed (below)
		if (strip) {
			m_watched_strip_connection = connect(strip, &TerminalStrip::dataChanged,
												 this, &TerminalElement::terminalStripChanged);
		}
	}

	watchOtherDrawings();
	const QStringList shown = strip ? QStringList{strip->name(),
												  strip->installation(),
												  strip->location(),
												  otherDrawingsText()}
									: QStringList{QString(), QString(), QString(), QString()};
	if (shown == m_shown_strip_values) {
		return;
	}
		//The terminal strip plans can show it at the wires
	if (strip && shown.last() != m_shown_strip_values.last()) {
		emit strip->drawingPlacesChanged();
	}
	m_shown_strip_values = shown;
	updateTerminalStripTexts();
}

/**
	@brief TerminalElement::otherDrawings
	@return the other symbols joined to the level of the terminal block
	this symbol draws: the level's own first, then in the order they were
	joined. One on a folio taken out of the project (which an undo keeps)
	is left out.
*/
QList<TerminalElement *> TerminalElement::otherDrawings() const
{
	QList<TerminalElement *> list;
	if (!parentTerminalStrip()) {
		return list;
	}
	auto drawings = m_real_terminal->joinedDrawings();
	if (drawings.isEmpty()) {
		return list;
	}
	drawings.prepend(m_real_terminal->blockHead());
	for (const auto &real : std::as_const(drawings))
	{
		auto *terminal = real ? qobject_cast<TerminalElement *>(real->element())
							  : nullptr;
		if (terminal && terminal != this && terminal->diagram()
			&& terminal->diagram()->folioIndex() >= 0) {
			list << terminal;
		}
	}
	return list;
}

/**
	@brief TerminalElement::otherDrawingsText
	@return where the other drawings of the terminal are, each written as
	the terminal strip editor does and separated by a comma; empty for a
	terminal drawn once. A folio whose number is left empty is named by its
	place in the project: a position alone says nothing on another folio.
*/
QString TerminalElement::otherDrawingsText() const
{
	QStringList places;
	for (const TerminalElement *terminal : otherDrawings()) {
		places << terminal->realTerminal()->drawingPlace();
	}
	return places.join(QStringLiteral(", "));
}

/**
	@brief TerminalElement::watchOtherDrawings
	Follow the folios the other drawings are on: their number, order and
	border are part of what otherDrawingsText() says. Nothing is followed
	for a terminal drawn once.
*/
void TerminalElement::watchOtherDrawings()
{
	QList<QPointer<Diagram>> folios;
	if (parentTerminalStrip() && !m_real_terminal->joinedDrawings().isEmpty())
	{
			//The ones out of the project too: an undo brings them back
		auto drawings = m_real_terminal->joinedDrawings();
		drawings.prepend(m_real_terminal->blockHead());
		for (const auto &real : std::as_const(drawings)) {
			Diagram *folio = real && real->element() && real->element() != this
					? real->element()->diagram() : nullptr;
			if (folio && !folios.contains(folio)) {
				folios << folio;
			}
		}
	}
	if (folios == m_watched_folios) {
		return;
	}
	for (const auto &connection : std::as_const(m_folio_connections))
		disconnect(connection);
	m_folio_connections.clear();
	m_watched_folios = folios;
	if (folios.isEmpty()) {
		return;
	}

	for (const auto &folio : std::as_const(folios))
	{
		BorderTitleBlock *border = &folio->border_and_titleblock;
		m_folio_connections
			<< connect(folio.data(), &Diagram::diagramInformationChanged,
					   this, &TerminalElement::terminalStripChanged)
			<< connect(border, &BorderTitleBlock::borderChanged,
					   this, &TerminalElement::terminalStripChanged)
			<< connect(border, &BorderTitleBlock::displayChanged,
					   this, &TerminalElement::terminalStripChanged)
			<< connect(border, &BorderTitleBlock::finalFolioChanged,
					   this, &TerminalElement::terminalStripChanged);
	}
	if (QETProject *project = folios.first()->project())
	{
		m_folio_connections
			<< connect(project, &QETProject::projectDiagramsOrderChanged,
					   this, &TerminalElement::terminalStripChanged)
			<< connect(project, &QETProject::diagramAdded,
					   this, &TerminalElement::terminalStripChanged)
			<< connect(project, &QETProject::diagramRemoved,
					   this, &TerminalElement::terminalStripChanged);
	}
}

/**
	@brief TerminalElement::updateOtherDrawings
	This symbol moved, or came onto or left a folio: the other drawings of
	its block show where it is.
*/
void TerminalElement::updateOtherDrawings()
{
	for (TerminalElement *terminal : otherDrawings()) {
		terminal->terminalStripChanged();
	}
}

/**
	@brief TerminalElement::setStripLabel
	Show @a text, the label of the terminal strip, beside this terminal in
	@a color; an empty text takes it away.
*/
void TerminalElement::setStripLabel(const QString &text, const QColor &color)
{
	if (text.isEmpty()) {
		delete m_strip_label;
		m_strip_label = nullptr;
		return;
	}
	if (!m_strip_label)
	{
		m_strip_label = new QGraphicsSimpleTextItem(this);
		m_strip_label->setFont(QETApp::diagramTextsFont(9));
			//Not an item of its own: clicks go to what lies beneath
		m_strip_label->setAcceptedMouseButtons(Qt::NoButton);
		m_strip_label->setAcceptHoverEvents(false);
			//Hidden with the symbol texts (View > Show)
		ShownKinds::tag(m_strip_label, ShownKinds::SymbolTexts);
	}
	if (m_strip_label->text() != text)
		m_strip_label->setText(text);
	if (m_strip_label->brush().color() != color)
		m_strip_label->setBrush(color);
	placeStripLabel();
}

/**
	@brief TerminalElement::stripLabel
	@return the label of the terminal strip shown beside this terminal, or
	an empty string
*/
QString TerminalElement::stripLabel() const
{
	return m_strip_label ? m_strip_label->text() : QString();
}

/**
	@brief TerminalElement::setBridgeLine
	Draw @a line, a bridge to the next terminal of the row, behind this
	terminal, so its connection points cover the ends; a null line takes
	it away.
*/
void TerminalElement::setBridgeLine(const QLineF &line)
{
	if (line.isNull()) {
		delete m_bridge_line;
		m_bridge_line = nullptr;
		return;
	}
	if (!m_bridge_line)
	{
		m_bridge_line = new QGraphicsLineItem(this);
		m_bridge_line->setFlag(QGraphicsItem::ItemStacksBehindParent);
		QPen pen(Qt::black, 1);
		pen.setCapStyle(Qt::FlatCap);
		m_bridge_line->setPen(pen);
			//Not an item of its own: clicks go to what lies beneath
		m_bridge_line->setAcceptedMouseButtons(Qt::NoButton);
		m_bridge_line->setAcceptHoverEvents(false);
	}
	if (m_bridge_line->line() != line)
		m_bridge_line->setLine(line);
}

/**
	@brief TerminalElement::bridgeLine
	@return the bridge drawn to the next terminal of the row, or a null line
*/
QLineF TerminalElement::bridgeLine() const
{
	return m_bridge_line ? m_bridge_line->line() : QLineF();
}

/**
	@brief TerminalElement::rowY
	@return the height, in the symbol's coordinates, the row of its
	terminal strip runs through: the strip label stands beside it and a
	bridge runs along it. A symbol whose origin lies on one of its
	connection points rather than on the row says where the row is with
	the kind information "row_y"; otherwise the row runs through the origin.
*/
qreal TerminalElement::rowY() const
{
	return kindInformations().value(QStringLiteral("row_y")).toDouble();
}

/**
	@brief TerminalElement::placeStripLabel
	Before the terminal, 3 away from its frame, upright whichever way the
	terminal is turned: on the left of a terminal in a row, its middle on
	the row; above a terminal turned upright, centred on it.
*/
void TerminalElement::placeStripLabel()
{
	if (!m_strip_label)
		return;
		//Upright on the folio: undo the terminal's turn and mirror
	const QTransform turn = sceneTransform();
	m_strip_label->setTransform(
				QTransform(turn.m11(), turn.m12(), turn.m21(), turn.m22(), 0, 0).inverted());

		//The point before the terminal, and which way "before" is on the folio
	const QPointF anchor = mapToScene(QPointF(boundingRect().left() - 3, rowY()));
	const QPointF way = mapToScene(QPointF(-1, 0)) - mapToScene(QPointF(0, 0));
	const QSizeF size = m_strip_label->boundingRect().size();
	QPointF top_left;
	if (way.x() < -0.5)      top_left = anchor - QPointF(size.width(), size.height() / 2);
	else if (way.x() > 0.5)  top_left = anchor - QPointF(0, size.height() / 2);
	else if (way.y() < -0.5) top_left = anchor - QPointF(size.width() / 2, size.height());
	else                     top_left = anchor - QPointF(size.width() / 2, 0);
	m_strip_label->setPos(mapFromScene(top_left));
}

/**
	@brief TerminalElement::itemChange
	A terminal that comes onto or leaves a folio may now be, or no longer
	be, the first of its strip there; moves and turns come by the
	element's signals (see the constructor).
*/
QVariant TerminalElement::itemChange(GraphicsItemChange change, const QVariant &value)
{
	if (change == ItemSceneChange) {
			//The folio it leaves works its labels out again without it
		if (auto *old_diagram = qobject_cast<Diagram *>(scene()))
			TerminalStripLabels::schedule(old_diagram);
	}
	const QVariant result = Element::itemChange(change, value);
	if (change == ItemSceneHasChanged) {
		if (auto *d = qobject_cast<Diagram *>(scene()))
			TerminalStripLabels::schedule(d);
		placeStripLabel();
		updateOtherDrawings();
	}
	return result;
}
