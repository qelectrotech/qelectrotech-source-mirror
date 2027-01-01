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
#include "cabinetlayoutreferenceitem.h"

#include <cmath>
#include <QTransform>

#include "../diagram.h"
#include "../qetgraphicsitem/element.h"
#include "../qetproject.h"

#include <QGraphicsView>
#include <QPainter>
#include <QSvgRenderer>

namespace {
		/// The size of a box whose device gives no size, in px
	constexpr qreal no_size = 20.0;

		/// @return the value of @p key of @p info in mm, or 0. A decimal
		/// comma is read as a point, as the dock reads it.
	qreal mm(const DiagramContext &info, const QString &key)
	{
		bool ok = false;
		const qreal value = info.value(key).toString().trimmed()
				.replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
		return ok && value > 0 ? value : 0;
	}

		/// @return the name of a pen style as saved, and back
	QString penStyleName(Qt::PenStyle style)
	{
		switch (style) {
			case Qt::DashLine:       return QStringLiteral("dash");
			case Qt::DotLine:        return QStringLiteral("dot");
			case Qt::DashDotLine:    return QStringLiteral("dashdot");
			case Qt::DashDotDotLine: return QStringLiteral("dashdotdot");
			case Qt::NoPen:          return QStringLiteral("none");
			default:                 return QStringLiteral("solid");
		}
	}
	Qt::PenStyle penStyle(const QString &name)
	{
		if (name == QLatin1String("dash"))       return Qt::DashLine;
		if (name == QLatin1String("dot"))        return Qt::DotLine;
		if (name == QLatin1String("dashdot"))    return Qt::DashDotLine;
		if (name == QLatin1String("dashdotdot")) return Qt::DashDotDotLine;
		if (name == QLatin1String("none"))       return Qt::NoPen;
		return Qt::SolidLine;
	}
}

CabinetLayoutReferenceItem::CabinetLayoutReferenceItem(const QUuid &source_element_uuid,
													   bool is_side_view,
													   QGraphicsItem *parent) :
	QetGraphicsItem(parent),
	m_uuid(QUuid::createUuid()),
	m_source_element_uuid(source_element_uuid),
	m_is_side_view(is_side_view)
{
	setFlags(QGraphicsItem::ItemIsMovable | QGraphicsItem::ItemIsSelectable
			 | QGraphicsItem::ItemSendsGeometryChanges);
	setAcceptHoverEvents(true);
	setZValue(10);
}

CabinetLayoutReferenceItem::~CabinetLayoutReferenceItem()
{}

/**
	@brief CabinetLayoutReferenceItem::setPos
	A box is placed to the mm of the device, not on the grid: the grid
	snap of QetGraphicsItem::setPos() is left out.
*/
void CabinetLayoutReferenceItem::setPos(const QPointF &p)
{
	QGraphicsItem::setPos(p);
}

/**
	@return the box, centred on the item's origin
*/
QRectF CabinetLayoutReferenceItem::boxRect() const
{
	return QRectF(-m_box_width / 2, -m_box_height / 2, m_box_width, m_box_height);
}

/**
	@return where the label is drawn: over the box, turned by
	textRotation(), or above the box when it shows a picture. Sized for an
	orphan's label, the longest: a box turning orphan keeps its size.
	A label may be larger than its box (a small device at 1:10).
*/
QRectF CabinetLayoutReferenceItem::labelRect() const
{
	const QFontMetricsF metrics(m_font);
	const qreal width = metrics.horizontalAdvance(QStringLiteral("\u26A0 ") + m_label) + 2;
	const qreal height = metrics.height();
	const QRectF box = boxRect();
	if (hasLayoutPicture())
		return QRectF(box.center().x() - width / 2, box.top() - height - 4, width, height + 4);
	return QTransform().rotate(m_text_rotation)
			.mapRect(QRectF(-width / 2, -height / 2, width, height));
}

/**
	@return the box and its label
*/
QRectF CabinetLayoutReferenceItem::boundingRect() const
{
	return boxRect().united(labelRect()).adjusted(-1, -1, 1, 1);
}

void CabinetLayoutReferenceItem::setUuid(const QUuid &uuid)
{
	if (uuid == m_uuid) return;
	m_uuid = uuid;
	emit uuidChanged();
}

/**
	@return true when the box has no device: it is not in the project,
	or was deleted (an undone insertion or a deletion keeps it in the undo
	stack, off its folio)
*/
bool CabinetLayoutReferenceItem::isOrphaned() const
{
	if (!m_source_element || !m_source_element->scene()) return true;
		//On a folio deleted from the project (kept by its undo step)
	Diagram *folio = m_source_element->diagram();
	return !folio || !folio->project() || !folio->project()->folios().contains(folio);
}

/**
	@brief CabinetLayoutReferenceItem::setSourceElementUuid
	The box stands for another device: the one a cut device became once
	pasted (PasteDiagramCommand)
*/
void CabinetLayoutReferenceItem::setSourceElementUuid(const QUuid &uuid)
{
	if (uuid == m_source_element_uuid) return;
	m_source_element_uuid = uuid;
	linkToSource(diagram() ? diagram()->project() : nullptr);
	emit changed();
}

/**
	@brief CabinetLayoutReferenceItem::itemChange
	The rotation is kept in [0, 360[: turning by 90 four times comes back
	to 0, as the properties panel shows it. A rotation is saved, so it is
	told as a change.
*/
QVariant CabinetLayoutReferenceItem::itemChange(GraphicsItemChange change, const QVariant &value)
{
	if (change == ItemRotationChange) {
		qreal angle = std::fmod(value.toReal(), 360.0);
		if (angle < 0) angle += 360.0;
		if (qFuzzyCompare(1 + angle, 1 + 360.0)) angle = 0;
		return QVariant(angle);
	}
	if (change == ItemRotationHasChanged)
		emit changed();
	return QetGraphicsItem::itemChange(change, value);
}

void CabinetLayoutReferenceItem::setPen(const QPen &pen)
{
	if (pen == m_box_pen) return;
	m_box_pen = pen;
	update();
	emit changed();
}

void CabinetLayoutReferenceItem::setBrush(const QBrush &brush)
{
	if (brush == m_box_brush) return;
	m_box_brush = brush;
	update();
	emit changed();
}

void CabinetLayoutReferenceItem::setTextRotation(qreal angle)
{
	if (qFuzzyCompare(angle, m_text_rotation)) return;
	prepareGeometryChange();
	m_text_rotation = angle;
	update();
	emit changed();
}

void CabinetLayoutReferenceItem::setFont(const QFont &font)
{
	if (font == m_font) return;
	prepareGeometryChange();
	m_font = font;
	update();
	emit changed();
}

/**
	@brief CabinetLayoutReferenceItem::setDisplayedInfoKey
	@param key : the information of the device the box shows: "label", or
	another key of its informations
*/
void CabinetLayoutReferenceItem::setDisplayedInfoKey(const QString &key)
{
	if (key == m_displayed_info_key) return;
	m_displayed_info_key = key;
	if (!isOrphaned())
		applyElementData(m_source_element.data());
	update();
	emit changed();
}

bool CabinetLayoutReferenceItem::hasLayoutPicture() const
{
	return m_layout_svg_renderer || !m_layout_pixmap.isNull();
}

/**
	@brief CabinetLayoutReferenceItem::fitFontSizeToBox
	A font size the label fits in for a new box; a box read from a file
	keeps its own
*/
void CabinetLayoutReferenceItem::fitFontSizeToBox()
{
	setFont(QFont(m_font.family(), qBound(4, int(qMin(m_box_width, m_box_height) / 8), 7)));
}

/**
	@return the px of one mm of paper of this box's project: the project's
	scale when it is drawn to scale, else 2 px/mm (as DimensionItem)
*/
qreal CabinetLayoutReferenceItem::paperPxPerMm() const
{
	const QETProject *project = diagram() ? diagram()->project() : nullptr;
	const qreal px_per_mm = project ? project->paperPxPerMm() : 0;
	return px_per_mm > 0 ? px_per_mm : 2.0;
}

/**
	@brief CabinetLayoutReferenceItem::recomputeBoxSize
	Sizes the box from the device's mm, the folio's scale (1:n) and the
	project's px per mm of paper. Called again when one of them changes.
*/
void CabinetLayoutReferenceItem::recomputeBoxSize()
{
	const qreal scale = diagram() && diagram()->cabinetLayoutScale() > 0
			? diagram()->cabinetLayoutScale() : 10.0;
	const qreal factor = paperPxPerMm() / scale;
	const qreal width = m_real_width_mm > 0 ? m_real_width_mm * factor : no_size;
	const qreal height = m_real_height_mm > 0 ? m_real_height_mm * factor : no_size;
	if (qFuzzyCompare(width, m_box_width) && qFuzzyCompare(height, m_box_height))
		return;
	prepareGeometryChange();
	m_box_width = width;
	m_box_height = height;
	update();
}

void CabinetLayoutReferenceItem::paint(QPainter *painter,
									   const QStyleOptionGraphicsItem *options,
									   QWidget *widget)
{
	Q_UNUSED(options)
	Q_UNUSED(widget)
	painter->save();
	drawBox(painter);
	drawLabel(painter);
	if (isSelected() || isHovered()) {
		QPen selection(Qt::blue);
		selection.setStyle(Qt::DashLine);
		selection.setCosmetic(true);
		painter->setPen(selection);
		painter->setBrush(Qt::NoBrush);
		painter->drawRect(boundingRect().adjusted(1, 1, -1, -1));
	}
	painter->restore();
}

/**
	@brief CabinetLayoutReferenceItem::paintForExport
	Draws the box and its label on @p painter, without the selection
	frame, for the DXF export
*/
void CabinetLayoutReferenceItem::paintForExport(QPainter *painter) const
{
	painter->save();
	drawBox(painter);
	drawLabel(painter);
	painter->restore();
}

/**
	@brief CabinetLayoutReferenceItem::hasSize
	@return true if @p element gives the size of a box: width and height
	for a front view, depth and height for a side view
*/
bool CabinetLayoutReferenceItem::hasSize(const Element *element, bool is_side_view)
{
	if (!element) return false;
	const DiagramContext info = element->elementInformations();
	return mm(info, QStringLiteral("height")) > 0
			&& mm(info, is_side_view ? QStringLiteral("depth") : QStringLiteral("width")) > 0;
}

/**
	@brief CabinetLayoutReferenceItem::applyElementData
	Takes the label, the sizes and the picture of @p element
*/
void CabinetLayoutReferenceItem::applyElementData(const Element *element)
{
	const DiagramContext info = element->elementInformations();
	const QString label = m_displayed_info_key == QLatin1String("label")
			? element->actualLabel()
			: info.value(m_displayed_info_key).toString();
		//Front: width x height. Side: depth x height. Each read on its own.
	const qreal width = mm(info, m_is_side_view ? QStringLiteral("depth") : QStringLiteral("width"));
	const qreal height = mm(info, QStringLiteral("height"));
	const bool seen_changed = label != m_label
			|| !qFuzzyCompare(1 + width, 1 + m_real_width_mm)
			|| !qFuzzyCompare(1 + height, 1 + m_real_height_mm);
	if (label != m_label) prepareGeometryChange();
	m_label = label;
	m_real_width_mm = width;
	m_real_height_mm = height;
	recomputeBoxSize();
	applyLayoutPicture(element);
	update();
		//What it saw is saved with it
	if (seen_changed) emit changed();
}

/**
	@brief CabinetLayoutReferenceItem::applyLayoutPicture
	Takes the layout picture of @p element's symbol, if it holds one. A
	symbol that only names another symbol, not converted to SVG, shows
	none: the picture is made in the symbol editor, never here.
*/
void CabinetLayoutReferenceItem::applyLayoutPicture(const Element *element)
{
	prepareGeometryChange();
	m_layout_svg_renderer.reset();
	m_layout_pixmap = QPixmap();
	const ElementData::ReferenceData ref = element->elementData().m_layout_reference;
	if (ref.data.isEmpty()) return;

	if (ref.format == QLatin1String("svg")) {
		m_layout_svg_renderer.reset(new QSvgRenderer(ref.data));
		if (!m_layout_svg_renderer->isValid())
			m_layout_svg_renderer.reset();
	} else {
		m_layout_pixmap.loadFromData(ref.data);
	}
}

void CabinetLayoutReferenceItem::drawBox(QPainter *painter) const
{
	QPen pen = m_box_pen;
	if (isOrphaned()) {
		pen.setColor(Qt::red);
		pen.setStyle(Qt::DashLine);
	}
	pen.setCosmetic(true);
	painter->setPen(pen);

	const QRectF box = boxRect();
	painter->setBrush(hasLayoutPicture() ? QBrush(Qt::NoBrush) : m_box_brush);
	painter->drawRect(box);

	if (!hasLayoutPicture()) return;
	QSizeF size = m_layout_svg_renderer ? m_layout_svg_renderer->viewBoxF().size()
										: QSizeF(m_layout_pixmap.size());
	if (size.isEmpty() && m_layout_svg_renderer)
		size = m_layout_svg_renderer->defaultSize();
	if (size.isEmpty()) size = box.size();
	size.scale(box.size(), Qt::KeepAspectRatio);
	const QRectF target(box.center().x() - size.width() / 2,
						box.center().y() - size.height() / 2,
						size.width(), size.height());
	if (m_layout_svg_renderer)
		m_layout_svg_renderer->render(painter, target);
	else
		painter->drawPixmap(target, m_layout_pixmap, QRectF(m_layout_pixmap.rect()));
}

void CabinetLayoutReferenceItem::drawLabel(QPainter *painter) const
{
	QPen pen(isOrphaned() ? QColor(Qt::red) : QColor(Qt::black));
	pen.setCosmetic(true);
	painter->setPen(pen);
	painter->setFont(m_font);

	const QString text = isOrphaned() ? QStringLiteral("\u26A0 ") + m_label : m_label;
	painter->save();
	if (hasLayoutPicture()) {
			//Above the picture, not over it
		painter->drawText(labelRect(), Qt::AlignCenter, text);
	} else {
		painter->rotate(m_text_rotation);
		const QFontMetricsF metrics(m_font);
		const qreal width = metrics.horizontalAdvance(QStringLiteral("\u26A0 ") + m_label) + 2;
		painter->drawText(QRectF(-width / 2, -metrics.height() / 2, width, metrics.height()),
						  Qt::AlignCenter, text);
	}
	painter->restore();
}

/**
	@brief CabinetLayoutReferenceItem::linkToSource
	Looks for the device in @p project and follows it. A device on a folio
	not built yet (lazy folios) has its folio built. Not found, the box is
	an orphan: it keeps the label and sizes it was saved with.
*/
void CabinetLayoutReferenceItem::linkToSource(QETProject *project)
{
	if (m_source_element)
		disconnect(m_source_element.data(), nullptr, this, nullptr);
	m_source_element.clear();

	m_source_element = sourceElement(project, m_source_element_uuid);

	if (m_source_element) {
		connect(m_source_element.data(), &Element::elementInfoChange,
				this, &CabinetLayoutReferenceItem::onSourceInfoChanged);
		applyElementData(m_source_element.data());
	}
	update();
}

void CabinetLayoutReferenceItem::onSourceInfoChanged()
{
	if (!isOrphaned())
		applyElementData(m_source_element.data());
}

/**
	@brief CabinetLayoutReferenceItem::sourceSceneChanged
	@p element was put on a folio of @p project or taken off one: the boxes
	that stand for it are drawn again, as orphans or not
*/
void CabinetLayoutReferenceItem::sourceSceneChanged(QETProject *project, const Element *element)
{
	if (!project || !element) return;
	for (Diagram *folio : project->builtFolios()) {
		if (!folio->cabinetLayoutEnabled()) continue;
		for (QGraphicsItem *item : folio->items()) {
			auto *box = qgraphicsitem_cast<CabinetLayoutReferenceItem *>(item);
			if (!box || box->sourceElementUuid() != element->uuid()) continue;
			if (!box->m_source_element && element->scene())
				box->linkToSource(project);
			else
				box->update();
		}
	}
}

/**
	@brief CabinetLayoutReferenceItem::foliosChanged
	A folio was added to @p project or taken off it (deleted, or its
	deletion undone): the boxes of the devices on it are drawn again, as
	orphans or not
*/
void CabinetLayoutReferenceItem::foliosChanged(QETProject *project)
{
		//Not while a project is read or folios are built: the boxes are
		//linked once their folio is (Diagram::refreshContents())
	if (!project || project->state() == QETProject::ProjectParsingRunning) return;
	for (Diagram *folio : project->builtFolios()) {
		if (!folio->cabinetLayoutEnabled()) continue;
		for (QGraphicsItem *item : folio->items()) {
			if (auto *box = qgraphicsitem_cast<CabinetLayoutReferenceItem *>(item)) {
				if (!box->m_source_element)
					box->linkToSource(project);
				box->update();
			}
		}
	}
}

/**
	@return the cabinet layout folios of @p project, built: a folio not
	built yet (lazy folios) is built, its boxes count. There are few such
	folios.
*/
QList<Diagram *> CabinetLayoutReferenceItem::layoutFolios(QETProject *project)
{
	QList<Diagram *> layouts;
	if (!project) return layouts;
	for (Diagram *folio : project->folios())
		if (folio->cabinetLayoutEnabled()) layouts << folio;
	project->buildFolios(layouts);
	return layouts;
}

/**
	@return the boxes of @p project standing for the device
	@p source_element_uuid, in both views
*/
QList<CabinetLayoutReferenceItem *> CabinetLayoutReferenceItem::boxesFor(
		QETProject *project, const QUuid &source_element_uuid)
{
	QList<CabinetLayoutReferenceItem *> boxes;
	for (Diagram *folio : layoutFolios(project))
		for (QGraphicsItem *item : folio->items()) {
			auto *box = qgraphicsitem_cast<CabinetLayoutReferenceItem *>(item);
			if (box && box->sourceElementUuid() == source_element_uuid)
				boxes << box;
		}
	return boxes;
}

/**
	@brief CabinetLayoutReferenceItem::jumpToSource
	Shows the device on its folio, selected
*/
void CabinetLayoutReferenceItem::jumpToSource() const
{
	if (isOrphaned() || !m_source_element->diagram()) return;
	Element *source = m_source_element.data();
	source->diagram()->showMe();
	source->diagram()->clearSelection();
	source->setSelected(true);
	if (!source->diagram()->views().isEmpty())
		source->diagram()->views().first()->centerOn(source);
}

void CabinetLayoutReferenceItem::mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event)
{
	Q_UNUSED(event)
	jumpToSource();
}

/**
	@brief CabinetLayoutReferenceItem::sourceElement
	@return the device @p source_element_uuid of @p project, its folio
	built if it was not yet (lazy folios); nullptr if there is none
*/
Element *CabinetLayoutReferenceItem::sourceElement(QETProject *project,
												   const QUuid &source_element_uuid)
{
	if (!project || source_element_uuid.isNull()) return nullptr;
	if (project->symbolsOnUnbuiltFolios().contains(source_element_uuid))
		project->buildFoliosHoldingSymbols({source_element_uuid});
	for (Diagram *folio : project->builtFolios())
		for (Element *element : folio->elements())
			if (element->uuid() == source_element_uuid)
				return element;
	return nullptr;
}

/**
	@brief CabinetLayoutReferenceItem::existsReferenceFor
	@return true if a box of @p project other than @p except stands for
	the device @p source_element_uuid in the same view. A device has at
	most one front box and one side box.
*/
bool CabinetLayoutReferenceItem::existsReferenceFor(QETProject *project,
													const QUuid &source_element_uuid,
													bool is_side_view,
													const CabinetLayoutReferenceItem *except)
{
	for (CabinetLayoutReferenceItem *box : boxesFor(project, source_element_uuid))
		if (box != except && box->isSideView() == is_side_view)
			return true;
	return false;
}

/**
	@brief CabinetLayoutReferenceItem::toXml
	Saves the box: its device, view, place and look, and what it last saw
	of the device (label and mm), for when the device is gone.
*/
QDomElement CabinetLayoutReferenceItem::toXml(QDomDocument &document) const
{
	QDomElement xml = document.createElement(QStringLiteral("layout_box"));
	xml.setAttribute(QStringLiteral("uuid"), m_uuid.toString());
	xml.setAttribute(QStringLiteral("element"), m_source_element_uuid.toString());
	xml.setAttribute(QStringLiteral("view"), m_is_side_view ? QStringLiteral("side")
															: QStringLiteral("front"));
	xml.setAttribute(QStringLiteral("x"), QString::number(pos().x()));
	xml.setAttribute(QStringLiteral("y"), QString::number(pos().y()));
	xml.setAttribute(QStringLiteral("z"), QString::number(zValue()));
	if (!qFuzzyIsNull(rotation()))
		xml.setAttribute(QStringLiteral("rotation"), QString::number(rotation()));
	xml.setAttribute(QStringLiteral("label"), m_label);
	xml.setAttribute(QStringLiteral("width_mm"), QString::number(m_real_width_mm));
	xml.setAttribute(QStringLiteral("height_mm"), QString::number(m_real_height_mm));
	xml.setAttribute(QStringLiteral("pen_color"), m_box_pen.color().name(QColor::HexArgb));
	xml.setAttribute(QStringLiteral("pen_width"), QString::number(m_box_pen.widthF()));
	xml.setAttribute(QStringLiteral("pen_style"), penStyleName(m_box_pen.style()));
	xml.setAttribute(QStringLiteral("fill"), m_box_brush.style() == Qt::NoBrush
					 ? QStringLiteral("none") : m_box_brush.color().name(QColor::HexArgb));
	xml.setAttribute(QStringLiteral("text_rotation"), QString::number(m_text_rotation));
	xml.setAttribute(QStringLiteral("font"), m_font.toString());
	xml.setAttribute(QStringLiteral("info"), m_displayed_info_key);
	return xml;
}

/**
	@brief CabinetLayoutReferenceItem::fromXml
	Reads what toXml() wrote. The box is an orphan until linkToSource().
*/
bool CabinetLayoutReferenceItem::fromXml(const QDomElement &xml)
{
	if (xml.tagName() != QLatin1String("layout_box")) return false;

	const QUuid uuid(xml.attribute(QStringLiteral("uuid")));
	if (!uuid.isNull()) setUuid(uuid);
	m_source_element_uuid = QUuid(xml.attribute(QStringLiteral("element")));
	m_is_side_view = xml.attribute(QStringLiteral("view")) == QLatin1String("side");
	QGraphicsItem::setPos(xml.attribute(QStringLiteral("x")).toDouble(),
						  xml.attribute(QStringLiteral("y")).toDouble());
	setZValue(xml.attribute(QStringLiteral("z"), QString::number(zValue())).toDouble());
	setRotation(xml.attribute(QStringLiteral("rotation"), QStringLiteral("0")).toDouble());

	m_label = xml.attribute(QStringLiteral("label"));
	m_real_width_mm = qMax(0.0, xml.attribute(QStringLiteral("width_mm")).toDouble());
	m_real_height_mm = qMax(0.0, xml.attribute(QStringLiteral("height_mm")).toDouble());

	m_box_pen = QPen(QColor(xml.attribute(QStringLiteral("pen_color"), QStringLiteral("#ff000000"))),
					 qMax(0.0, xml.attribute(QStringLiteral("pen_width"), QStringLiteral("1")).toDouble()),
					 penStyle(xml.attribute(QStringLiteral("pen_style"))));
	const QString fill = xml.attribute(QStringLiteral("fill"), QStringLiteral("#41c8c8c8"));
	m_box_brush = fill == QLatin1String("none") ? QBrush(Qt::NoBrush) : QBrush(QColor(fill));
	m_text_rotation = xml.attribute(QStringLiteral("text_rotation"), QStringLiteral("0")).toDouble();
	QFont font;
	if (font.fromString(xml.attribute(QStringLiteral("font"))))
		m_font = font;
	m_displayed_info_key = xml.attribute(QStringLiteral("info"), QStringLiteral("label"));
	if (m_displayed_info_key.isEmpty())
		m_displayed_info_key = QStringLiteral("label");

	recomputeBoxSize();
	return true;
}
