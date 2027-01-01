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
#include "drawinglayers/drawinglayers.h"
#include "dxfexport.h"
#include "shownkinds.h"

#include "conductorsegment.h"
#include "createdxf.h"
#include "diagram.h"
#include "qetproject.h"
#include "dxfpaintdevice.h"
#include "exportproperties.h"
#include "factory/elementpicturefactory.h"
#include "qetgraphicsitem/ViewItem/qetgraphicstableitem.h"
#include "qetgraphicsitem/cabinetlayoutreferenceitem.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/conductordefinitionmark.h"
#include "qetgraphicsitem/conductortextitem.h"
#include "qetgraphicsitem/crossrefitem.h"
#include "qetgraphicsitem/diagramimageitem.h"
#include "qetgraphicsitem/diagramtextitem.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/independenttextitem.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "qetgraphicsitem/terminal.h"
#include "qetinformation.h"
#include "qetproject.h"
#include "qetunits.h"
#include "textlines.h"

#include <QFontMetricsF>
#include <QGraphicsSimpleTextItem>
#include <QScopeGuard>
#include <QSet>
#include <QtMath>
#include <cmath>
#include <utility>

namespace {
	/**
		Draw the drawing of @a elmt's definition: its static texts, lines,
		rectangles, circles, polygons and arcs, and its terminals when
		@a draw_terminals, as if it were placed at @a elem_pos_x,
		@a elem_pos_y and turned @a rotation_angle degrees, with @a elmt's
		mirrors and its texts kept readable (Element::symbolTextsTransform())
		when @a as_placed. Used for every symbol drawn in full, and once per
		block for a block's content.
	*/
	void drawSymbol(const QString &file_path, Element *elmt,
					qreal elem_pos_x, qreal elem_pos_y,
					double rotation_angle, bool draw_terminals,
					bool as_placed = false,
					const QString &symbol_layer = DxfExport::Layer::Symbols,
					const QString &text_layer = DxfExport::Layer::SymbolTexts)
	{
		using namespace DxfExport;
			//The mirrors of an element are about its own axes, before it is
			//rotated, see Element::setMirror()
		const bool mirror_h = as_placed && elmt -> hasHorizontalMirror();
		const bool mirror_v = as_placed && elmt -> hasVerticalMirror();
		const QTransform texts_transform = as_placed
				? elmt -> symbolTextsTransform()
				: QTransform();
		const qreal text_turn = as_placed && elmt -> hasUprightSymbolTexts()
				? 0
				: rotation_angle;
		const qreal mirror_x = mirror_h ? -1 : 1;
		const qreal mirror_y = mirror_v ? -1 : 1;
		ElementPictureFactory::primitives primitives = ElementPictureFactory::instance()->getPrimitives(elmt->location());

		Createdxf::layer = text_layer;
		for(QGraphicsSimpleTextItem *text : primitives.m_texts)
		{
			qreal fontSize = text->font().pointSizeF();
			if (fontSize < 0)
				fontSize = text->font().pixelSize();

			QPointF text_pos = text->pos();
				//A text the element mirrors, or turns in a project that keeps
				//symbol texts horizontal, keeps reading as in the symbol:
				//only its box moves, as ElementPictureFactory draws it on the
				//folio. It is then drawn as in a symbol neither mirrored nor
				//turned, moved to where the element puts the box's centre.
			if (!texts_transform.isIdentity())
			{
				QTransform box_transform;
				box_transform.translate(text->pos().x(), text->pos().y());
				box_transform.rotate(text->rotation());
				const QFontMetricsF metrics(text->font());
				const QRectF box(0, -metrics.ascent(),
								 text->boundingRect().width(),
								 text->boundingRect().height());
				const QPointF centre = box_transform.mapRect(box).center();
				text_pos += texts_transform.map(centre) - centre;
			}

			qreal x = elem_pos_x + text_pos.x();
			qreal y = elem_pos_y + text_pos.y();

			qreal angle = text -> rotation() + text_turn;
			qreal angler = angle * M_PI/180;
			int xdir = -sin(angler);
			int ydir = -cos(angler);

			QPointF transformed_point = DxfExport::rotation_transformed(x, y, elem_pos_x, elem_pos_y, -text_turn);
			x = transformed_point.x() - ydir * fontSize * 0.5;
			y = transformed_point.y() - xdir * fontSize * 0.5;
			QStringList lines = text->text().split('\n');
			qreal offset = fontSize * 1.6;
			for (QString line : lines)
			{
				if (line.size() > 0 && line != "_" ) {
					Createdxf::drawText(file_path, line, QPointF(x, y), fontSize, 360 - angle, 0, 0.72);
				}
				x += offset * xdir;
				y -= offset * ydir;
			}
		}

		Createdxf::layer = symbol_layer;
		for (QLineF line : primitives.m_lines)
		{
			QTransform t = QTransform().translate(elem_pos_x,elem_pos_y).rotate(rotation_angle).scale(mirror_x, mirror_y);
			QLineF l = t.map(line);
			Createdxf::drawLine(file_path, l, 0);
		}

		for (QRectF rect : primitives.m_rectangles)
		{
			QTransform t = QTransform().translate(elem_pos_x,elem_pos_y).rotate(rotation_angle).scale(mirror_x, mirror_y);
			QRectF r = t.mapRect(rect);
			Createdxf::drawRectangle(file_path,r,0);
		}

		for (QRectF circle_rect : primitives.m_circles)
		{
			QTransform t = QTransform().translate(elem_pos_x,elem_pos_y).rotate(rotation_angle).scale(mirror_x, mirror_y);
			QPointF c = t.map(QPointF(circle_rect.center().x(),circle_rect.center().y()));
			Createdxf::drawCircle(file_path,c,circle_rect.width()/2,0);
		}

		for (QVector<QPointF> polygon : primitives.m_polygons)
		{
			if (polygon.size() == 0)
				continue;
			QTransform t = QTransform().translate(elem_pos_x,elem_pos_y).rotate(rotation_angle).scale(mirror_x, mirror_y);
			QPolygonF poly = t.map(polygon);
			if(poly.isClosed())
				Createdxf::drawPolygon(file_path,poly,0);
			else
				Createdxf::drawPolyline(file_path,poly,0);
		}

		// Draw arcs and ellipses
		for (QVector<qreal> arc : primitives.m_arcs)
		{
			if (arc.size() == 0)
				continue;
			qreal x = (elem_pos_x + arc.at(0));
			qreal y = (elem_pos_y + arc.at(1));
			qreal w = arc.at(2);
			qreal h = arc.at(3);
			qreal startAngle = arc.at(4);
			qreal spanAngle = arc .at(5);
				//In a mirror the arc starts where it ended: an angle a
				//becomes 180 - a in a horizontal one, -a in a vertical one
			if (mirror_h)
			{
				x = elem_pos_x - arc.at(0) - w;
				startAngle = 180 - startAngle - spanAngle;
			}
			if (mirror_v)
			{
				y = elem_pos_y - arc.at(1) - h;
				startAngle = -startAngle - spanAngle;
			}
			QRectF r(x,y,w,h);
			QPointF hotspot(elem_pos_x,elem_pos_y);
			Createdxf::drawArcEllipse(file_path, r, startAngle, spanAngle, hotspot, rotation_angle, 0);
		}
		if (draw_terminals) {
			Createdxf::layer = (symbol_layer == QLatin1String("0"))
				? QStringLiteral("0")
				: (symbol_layer != Layer::Symbols ? symbol_layer : Layer::Terminals);
			// Draw terminals
			QList<Terminal *> list_terminals = elmt->terminals();
			QColor col("red");
			QTransform t = QTransform().translate(elem_pos_x,elem_pos_y).rotate(rotation_angle).scale(mirror_x, mirror_y);
			foreach(Terminal *tp, list_terminals) {
				QPointF c = t.map(QPointF(tp->dock_elmt_.x(),tp->dock_elmt_.y()));
				Createdxf::drawCircle(file_path,c,3.0,Createdxf::dxfColor(col));
			}
		}
	}

		/// One line of a text as the export writes it: where it starts, in
		/// scene coordinates, its size, and its angle (degrees, clockwise)
	struct TextLine
	{
		QString text;
		QPointF pos;
		qreal font_size;
		qreal angle;
	};

		/// The lines of @a dti that are written, one under the other as drawn
	QList<TextLine> textLines(DiagramTextItem *dti)
	{
		qreal fontSize = dti -> font().pointSizeF();
		if (fontSize < 0)
			fontSize = dti -> font().pixelSize();

		qreal angle = dti -> rotation();

		QGraphicsItem *parent = dti->parentItem();
		while (parent) {
			angle += parent->rotation();
			parent = parent->parentItem();
		}

			//The text's own transform: a symbol's text turned half a turn
			//to read from bottom to top (see
			//DynamicElementTextItem::verticalFromBottom()) starts where its
			//drawing starts, at the other end of its box, and runs the
			//other way
		QPointF origin = dti->scenePos();
		const QTransform own = dti->transform();
		if (!own.isIdentity()) {
			origin = dti->mapToScene(QPointF());
			angle += qRadiansToDegrees(qAtan2(own.m12(), own.m11()));
		}

		qreal angler = angle * M_PI/180;
		int xdir = -sin(angler);
		int ydir = -cos(angler);
		qreal x = origin.x()
				+ xdir * fontSize * 1.8
				- ydir * fontSize;
		qreal y = origin.y()
				- ydir * fontSize * 1.8
				- xdir * fontSize * 0.9;
			//As drawn: a text with a width is wrapped
		QStringList lines = TextLines::layoutLines(dti -> shownDocument());
		qreal offset = fontSize * 1.6;
		QList<TextLine> result;
		foreach (QString line, lines) {
			if (line.size() > 0 && line != "_" )
				result << TextLine{line, QPointF(x, y), fontSize, angle};
			x += offset * xdir;
			y -= offset * ydir;
		}
		return result;
	}

		/// @a tag, or @a tag with _2, _3... if @a used has it, at most 31
		/// characters
	QString uniqueTag(const QString &tag, const QSet<QString> &used)
	{
		QString unique = tag;
		for (int i = 2 ; used.contains(unique) ; ++i) {
			const QString suffix = QStringLiteral("_%1").arg(i);
			unique = tag.left(31 - suffix.size()) + suffix;
		}
		return unique;
	}

		/// Nothing would be drawn for @a elmt (its definition is missing)
	bool drawsNothing(Element *elmt, bool draw_terminals)
	{
		const ElementPictureFactory::primitives p =
				ElementPictureFactory::instance()->getPrimitives(elmt->location());
		return p.m_lines.isEmpty() && p.m_rectangles.isEmpty()
				&& p.m_circles.isEmpty() && p.m_polygons.isEmpty()
				&& p.m_arcs.isEmpty() && p.m_texts.isEmpty()
				&& (!draw_terminals || elmt->terminals().isEmpty());
	}
}

/**
	@brief DxfExport::folioSize
	@return the size of @a diagram as exported with @a properties: its border
	and title block, or just its items, following properties.exported_area.
	The export dialog offers this size by default, and --export-dxf uses it.
*/
QSize DxfExport::folioSize(Diagram *diagram, const ExportProperties &properties)
{
	const bool state_useBorder = diagram -> useBorder();
	diagram -> setUseBorder(properties.exported_area == QET::BorderArea);
	const QSize size = diagram -> imageSize();
	diagram -> setUseBorder(state_useBorder);
	return size;
}

/**
	@brief DxfExport::write
	Export @a diagram as a DXF file. Moved here unchanged from
	ExportDialog::generateDxf(), except that the options come from
	@a properties instead of the dialog, so the command line can use it.
	The diagram's own display options are applied for the export and put
	back afterwards, as the dialog always did.
	@param diagram : folio to export
	@param width : width of the export, as offered by folioSize()
	@param height : height of the export
	@param path : file to write
	@param properties : export options
*/
void DxfExport::write(Diagram *diagram, int width, int height,
					  const QString &path, const ExportProperties &properties)
{
		//Non-const: BorderTitleBlock::drawDxf() takes a QString &.
	QString file_path = path;
		//The height set below is that of this export: it does not stay for
		//what reads Createdxf::sheetHeight later, however write() returns
	const auto reset_height = qScopeGuard([]() {
		Createdxf::sheetHeight = Createdxf::fitSheetHeight;
	});
	const ExportProperties previous = diagram -> applyProperties(properties);

	const DrawingLayers::Set dlayers = diagram && diagram->project()
			? diagram->project()->drawingLayers()
			: DrawingLayers::Set();
	const bool has_drawing_layers = !dlayers.isEmpty();

	auto findLayerByName = [&](const QString& name) -> const DrawingLayers::Layer* {
		for (const auto& l : dlayers.layers) {
			if (l.name == name) return &l;
		}
		return nullptr;
	};

	auto findLayerByKind = [&](DrawingLayers::FixedKind kind) -> const DrawingLayers::Layer* {
		for (const auto& l : dlayers.layers) {
			if (l.fixed_kind == kind) return &l;
		}
		return nullptr;
	};

	auto dxfLayerForKind = [&](DrawingLayers::FixedKind kind, const QString& fallback) -> QString {
		if (!has_drawing_layers) {
			return fallback;
		}
		if (const auto* l = findLayerByKind(kind)) {
			return DrawingLayers::dxfLayerName(*l);
		}
		return fallback;
	};

	auto dxfLayerForItem = [&](const QGraphicsItem* item, const QString& default_layer_name, const QString& fallback) -> QString {
		QString l_name = DrawingLayers::layerOf(item);
		if (l_name.isEmpty() && has_drawing_layers) {
			l_name = default_layer_name;
		}
		if (!l_name.isEmpty()) {
			if (const auto* l = findLayerByName(l_name)) {
				return DrawingLayers::dxfLayerName(*l);
			}
			return l_name;
		}
		return fallback;
	};

	auto layerColorForItem = [&](const QGraphicsItem* item, const QString& default_layer_name) -> QColor {
		QString l_name = DrawingLayers::layerOf(item);
		if (l_name.isEmpty() && has_drawing_layers) {
			l_name = default_layer_name;
		}
		if (!l_name.isEmpty()) {
			if (const auto* l = findLayerByName(l_name)) {
				if (l->color.isValid()) return l->color;
			}
		}
		return QColor();
	};

	auto layerColorForKind = [&](DrawingLayers::FixedKind kind) -> QColor {
		if (!has_drawing_layers) {
			return QColor();
		}
		if (const auto* l = findLayerByKind(kind)) {
			if (l->color.isValid()) return l->color;
		}
		return QColor();
	};

	width  -= 2*Diagram::margin;
	height -= 2*Diagram::margin;

		//A project drawn to scale is written 1:1 in millimetres. One scale
		//for both axes in any case: two scales stretched the drawing and
		//turned every circle into an oval (issue #1339).
	const qreal paper_px_per_mm = diagram -> project()
		? diagram -> project() -> paperPxPerMm() : 0;
	const bool millimetres = paper_px_per_mm > 0;
	double scale;
	if (millimetres) {
		scale = QetUnits::pxToMm(1, paper_px_per_mm);
		Createdxf::sheetHeight = height * scale;
	} else {
			//The largest scale that fits the sheet
		scale = qMin(Createdxf::sheetWidth  / double(width),
					 Createdxf::fitSheetHeight / double(height));
		Createdxf::sheetHeight = Createdxf::fitSheetHeight;
	}
	Createdxf::xScale = scale;
	Createdxf::yScale = scale;

	// Build the lists of elements.
	QList<Element *> list_elements;
	QList<Conductor *> list_conductors;
	QList<DiagramTextItem *> list_texts;
	QList<DiagramImageItem *> list_images;
		//Slave cross-reference labels. They hang off a DynamicElementTextItem
		//as plain QGraphicsTextItem children, so neither cast below picks them
		//up and they were missing from the DXF entirely.
	QList<QGraphicsTextItem *> list_xref_texts;
		//Master-side cross-reference item (the table/cross drawn next to a
		//report/master element). It paints itself with hand-written
		//QPainter code across three modes (drawAsCross/drawAsContacts/
		//drawAsPlcTable), so instead of hand-porting each one it's replayed
		//through DxfPaintEngine, which reuses paint() unmodified.
	QList<CrossRefItem *> list_master_xrefs;
		//The stroke with a conductor's colour and section, replayed through
		//DxfPaintEngine like the cross-reference items
	QList<ConductorDefinitionMark *> list_definition_marks;
	QList<QLineF *> list_lines;
	QList<QRectF *> list_rectangles;
	//QList<QRectF *> list_ellipses;
	QList <QetShapeItem *> list_shapes;
	QList <QetGraphicsTableItem *> list_tables;
		//The boxes of a cabinet layout, replayed through DxfPaintEngine
	QList <CabinetLayoutReferenceItem *> list_cabinet_boxes;
//	QList <Terminal *> list_terminals;

	// Determine les elements a "XMLiser"
		//In stacking order (z, then insertion order, which a load makes the
		//file's order), not items() order: that follows memory addresses, so
		//the same folio came out in a different order on every run (FINDINGS
		//F050), as saving did before bugtracker #343. A rect query gives
		//stacking order even with NoIndex; anything it misses keeps its
		//items() position after the rest.
	QList<QGraphicsItem *> stacked_items = diagram -> items(
				QRectF(-1e9, -1e9, 2e9, 2e9), Qt::IntersectsItemBoundingRect,
				Qt::AscendingOrder);
	{
		const QSet<QGraphicsItem *> ranked(stacked_items.cbegin(), stacked_items.cend());
		for (QGraphicsItem *qgi : diagram -> items()) {
			if (!ranked.contains(qgi)) {
				stacked_items << qgi;
			}
		}
	}
	for (QGraphicsItem *qgi : std::as_const(stacked_items)) {
			//Left out like on screen and in print (View > Show, #301)
		if (ShownKinds::isHidden(qgi) || DrawingLayers::isHidden(qgi)) {
			continue;
		}
		if (Element *elmt = qgraphicsitem_cast<Element *>(qgi)) {
				//A drawing aid is never exported
			if (!elmt->isDrawingAid())
				list_elements << elmt;
		} else if (Conductor *f = qgraphicsitem_cast<Conductor *>(qgi)) {
			list_conductors << f;
		} else if (auto *mark = qgraphicsitem_cast<ConductorDefinitionMark *>(qgi)) {
			if (mark->isVisible())
				list_definition_marks << mark;
		} else if (IndependentTextItem *iti = qgraphicsitem_cast<IndependentTextItem *>(qgi)) {
			list_texts << iti;
		} else if (DiagramImageItem *dii = qgraphicsitem_cast<DiagramImageItem *>(qgi)) {
			list_images << dii;
			//dynamic_cast: a structure box is a QetShapeItem with a type()
			//of its own, which qgraphicsitem_cast does not match
		} else if (QetShapeItem *dii = dynamic_cast<QetShapeItem *>(qgi)) {
			list_shapes << dii;
		} else if (DynamicElementTextItem *deti = qgraphicsitem_cast<DynamicElementTextItem *>(qgi)) {
			list_texts << deti;
			QGraphicsTextItem *xref = deti->slaveXrefItem();
			if (xref && !ShownKinds::isHidden(xref) && !DrawingLayers::isHidden(xref)) {
				list_xref_texts << xref;
			}
		} else if (QetGraphicsTableItem *gti = qgraphicsitem_cast<QetGraphicsTableItem *>(qgi)) {
			list_tables << gti;
		} else if (CrossRefItem *xref = qgraphicsitem_cast<CrossRefItem *>(qgi)) {
			list_master_xrefs << xref;
		} else if (auto *box = qgraphicsitem_cast<CabinetLayoutReferenceItem *>(qgi)) {
			list_cabinet_boxes << box;
		}
	}

		//Symbols as blocks: one block per symbol definition the folio
		//uses, named after its file and numbered in the order first met,
		//so a repeat export is identical. A block has to be written before
		//any entity, so they are all collected first.
	QHash<QString, QString> block_names; // location -> block name
	QList<Element *> block_models;       // one placed symbol per block
	if (properties.dxf_blocks) {
		QSet<QString> used;
		for (Element *elmt : std::as_const(list_elements)) {
			const QString key = elmt -> location().toString();
			if (!elmt -> symbolTextsTransform().isIdentity()
				|| block_names.contains(key)
				|| drawsNothing(elmt, properties.draw_terminals))
				continue;
			QString file_name = elmt -> location().fileName();
			if (file_name.endsWith(QLatin1String(".elmt")))
				file_name.chop(5);
			const QString base = Createdxf::blockName(
						QStringLiteral("QET_") + file_name);
			QString name = base;
			for (int i = 2 ; used.contains(name) ; ++i) {
				const QString suffix = QStringLiteral("_%1").arg(i);
				name = base.left(31 - suffix.size()) + suffix;
			}
			used << name;
			block_names.insert(key, name);
			block_models << elmt;
		}
	}
		//A mirrored symbol, or a turned one whose texts stay horizontal,
		//is drawn in full: an INSERT would mirror or turn its texts too,
		//which QElectroTech keeps readable
	const auto blockOf = [&block_names](Element *elmt) {
		return !elmt -> symbolTextsTransform().isIdentity()
				? QString()
				: block_names.value(elmt -> location().toString());
	};

		//With dxf_attributes, a symbol's own texts (its label, its
		//function...) become attributes of its INSERT, written where the
		//text would be, so a CAD program moves them with the symbol and
		//lists them. Off by default: LibreCAD does not show attributes,
		//so the labels would vanish there. Tagged
		//with the information they show (LABEL, FUNCTION...), or TEXT1,
		//TEXT2... for a typed text; a second line gets _2. The block
		//defines each tag once, where the first symbol has it.
	QHash<Element *, QList<Createdxf::Attribute>> attributes;
	QHash<QString, QList<Createdxf::Attribute>> attribute_definitions; // block -> ATTDEFs
	QSet<DiagramTextItem *> attribute_texts;
	{
		QHash<Element *, QSet<QString>> used_tags;
		QHash<Element *, int> typed_texts;
		QHash<QString, QSet<QString>> defined_tags;
		for (DiagramTextItem *dti : std::as_const(list_texts)) {
			if (!properties.dxf_attributes)
				break;
			auto *deti = qgraphicsitem_cast<DynamicElementTextItem *>(dti);
			Element *elmt = deti ? deti -> parentElement() : nullptr;
			const QString block = elmt ? blockOf(elmt) : QString();
			if (block.isEmpty())
				continue;

			const QString base =
					deti -> textFrom() == DynamicElementTextItem::ElementInfo
					&& !deti -> infoName().isEmpty()
					? Createdxf::blockName(deti -> infoName())
					: QStringLiteral("TEXT%1").arg(++typed_texts[elmt]);
				//From the folio into the block: undo the INSERT
			const QPointF insert(elmt -> pos().x() * Createdxf::xScale,
								 Createdxf::sheetHeight - elmt -> pos().y() * Createdxf::yScale);
			const double turn = std::fmod(360 - elmt -> orientation() * 90, 360);
			const QTransform to_block = QTransform()
					.translate(0, Createdxf::sheetHeight)
					.rotate(-turn)
					.translate(-insert.x(), -insert.y());

			const QList<TextLine> lines = textLines(dti);
			for (int i = 0 ; i < lines.size() ; ++i) {
				const TextLine &line = lines.at(i);
				const QString tag = uniqueTag(
							i == 0 ? base : base + QStringLiteral("_%1").arg(i + 1),
							used_tags.value(elmt));
				used_tags[elmt] << tag;

				Createdxf::Attribute attribute;
				attribute.tag = tag;
				attribute.text = line.text;
				attribute.x = line.pos.x() * Createdxf::xScale;
				attribute.y = Createdxf::sheetHeight - line.pos.y() * Createdxf::yScale;
				attribute.height = line.font_size * Createdxf::yScale;
				attribute.rotation = 360 - line.angle;
				attribute.xScaleW = 0.72;
				attribute.colour = Createdxf::dxfColor(dti -> color());
				const QString dti_layer = DrawingLayers::layerOf(dti);
				if (!dti_layer.isEmpty()) {
					attribute.layer = dxfLayerForItem(dti, QString(), Layer::SymbolTexts);
					const QColor l_col = layerColorForItem(dti, QString());
					if (l_col.isValid()) attribute.colour = Createdxf::dxfColor(l_col);
				} else {
					attribute.layer = dxfLayerForKind(DrawingLayers::FixedKind::SymbolTexts, Layer::SymbolTexts);
					const QColor l_col = layerColorForKind(DrawingLayers::FixedKind::SymbolTexts);
					if (l_col.isValid()) attribute.colour = Createdxf::dxfColor(l_col);
				}
				attributes[elmt] << attribute;

				if (!defined_tags[block].contains(tag)) {
					defined_tags[block] << tag;
					Createdxf::Attribute definition = attribute;
					const QPointF in_block = to_block.map(QPointF(attribute.x, attribute.y));
					definition.x = in_block.x();
					definition.y = in_block.y();
					definition.rotation = std::fmod(attribute.rotation - turn + 720, 360);
					definition.text.clear();
					attribute_definitions[block] << definition;
				}
			}
			attribute_texts << dti;
		}

			//The rest of what is known about a symbol (manufacturer,
			//reference, supplier, quantity...) as hidden attributes, so a
			//CAD program can list the parts from the drawing. A field
			//already written as a visible attribute (dxf_attributes) is not
			//repeated; the label formula is how the label is made, not
			//part data.
		for (Element *elmt : std::as_const(list_elements)) {
			const QString block = blockOf(elmt);
			if (block.isEmpty())
				continue;
			const DiagramContext information = elmt -> elementInformations();
			const QPointF insert(elmt -> pos().x() * Createdxf::xScale,
								 Createdxf::sheetHeight - elmt -> pos().y() * Createdxf::yScale);
			for (const QString &key : QETInformation::elementInfoKeys()) {
				if (key == QETInformation::ELMT_FORMULA)
					continue;
				const QString value = information.value(key).toString();
				const QString tag = Createdxf::blockName(key);
				if (value.isEmpty() || used_tags.value(elmt).contains(tag))
					continue;
				used_tags[elmt] << tag;

				Createdxf::Attribute attribute;
				attribute.tag = tag;
				attribute.text = value;
				attribute.x = insert.x();
				attribute.y = insert.y();
				attribute.height = 9 * Createdxf::yScale;
				attribute.invisible = true;
				attribute.layer = dxfLayerForKind(DrawingLayers::FixedKind::SymbolTexts, Layer::SymbolTexts);
				attributes[elmt] << attribute;

				if (!defined_tags[block].contains(tag)) {
					defined_tags[block] << tag;
					Createdxf::Attribute definition = attribute;
					definition.x = 0;
					definition.y = Createdxf::sheetHeight;
					definition.text.clear();
					attribute_definitions[block] << definition;
				}
			}
		}
	}

		// Prepare all DXF layer definitions.
		// Projects without drawing layers keep the classic QET_* layers unchanged.
	QList<Createdxf::LayerDef> dxf_layer_defs;
	QSet<QString> seen_dxf_layers;
	auto addLayerDef = [&](const DrawingLayers::Layer &l) {
		Createdxf::LayerDef def;
		def.name = DrawingLayers::dxfLayerName(l);
		if (seen_dxf_layers.contains(def.name)) return;
		seen_dxf_layers.insert(def.name);
		int col = l.color.isValid() ? Createdxf::dxfColor(l.color) : 7;
		if (col == 0) col = 7;
		if (!l.visible) col = -std::abs(col);
		def.color = col;
		def.flags = l.locked ? 4 : 0;
		dxf_layer_defs.append(def);
	};
	bool any_symbol_has_layer = false;
	if (has_drawing_layers) {
		for (const auto &l : dlayers.layers) {
			addLayerDef(l);
		}
	} else {
		for (const QGraphicsItem *qgi : std::as_const(stacked_items)) {
			const QString item_layer = DrawingLayers::layerOf(qgi);
			if (item_layer.isEmpty()) continue;
			if (const auto *l = findLayerByName(item_layer)) {
				addLayerDef(*l);
			} else if (!seen_dxf_layers.contains(item_layer)) {
				seen_dxf_layers.insert(item_layer);
				dxf_layer_defs.append({item_layer, 7, 0});
			}
		}
	}
	for (const Element *elmt : std::as_const(list_elements)) {
		if (!DrawingLayers::layerOf(elmt).isEmpty()) {
			any_symbol_has_layer = true;
			break;
		}
	}
	for (const QString &fixed_layer : Layer::all()) {
		if (seen_dxf_layers.contains(fixed_layer)) continue;
		seen_dxf_layers.insert(fixed_layer);
		dxf_layer_defs.append({fixed_layer, 7, 0});
	}

		//A block is drawn as if its symbol sat unturned at the folio's
		//origin, which is DXF (0, sheetHeight); that is its base point.
		//When drawing layers are in use, entities inside a BLOCK are written
		//on layer "0" so each INSERT inherits its own DrawingLayer.
	const QString block_symbol_layer = (has_drawing_layers || any_symbol_has_layer)
			? QStringLiteral("0") : Layer::Symbols;
	const QString block_text_layer = (has_drawing_layers || any_symbol_has_layer)
			? QStringLiteral("0") : Layer::SymbolTexts;
	Createdxf::dxfBegin(file_path, dxf_layer_defs, [&]() {
		for (Element *model : std::as_const(block_models)) {
			const QString block = block_names.value(model -> location().toString());
			const QList<Createdxf::Attribute> definitions = attribute_definitions.value(block);
			Createdxf::dxfBlockBegin(file_path, block, 0, Createdxf::sheetHeight,
									 !definitions.isEmpty());
			drawSymbol(file_path, model, 0, 0, 0, properties.draw_terminals,
					   false, block_symbol_layer, block_text_layer);
			for (const Createdxf::Attribute &definition : definitions)
				Createdxf::drawAttdef(file_path, definition);
			Createdxf::dxfBlockEnd(file_path);
		}
	}, millimetres ? QSizeF(width * scale, height * scale) : QSizeF());

		//Each kind of content on its own layer (discussion #1071). The
		//border's title block switches to its drawing layer itself, see
		//BorderTitleBlock::drawDxf().
	Createdxf::layer = dxfLayerForKind(DrawingLayers::FixedKind::FrameAndTitleBlock, Layer::Border);
	const QColor border_layer_col = layerColorForKind(DrawingLayers::FixedKind::FrameAndTitleBlock);
	const int border_color_code = border_layer_col.isValid() ? Createdxf::dxfColor(border_layer_col) : 0;
	//Add project elements (lines, rectangles, circles, texts) to dxf file
	if (properties.draw_border) {
		QRectF rect(Diagram::margin,Diagram::margin,width,height);
		Createdxf::drawRectangle(file_path,rect,border_color_code);
	}
	if (diagram->useBorder()) {
		diagram -> border_and_titleblock.drawDxf(file_path, border_color_code);
	}

	// Draw shapes
	foreach (QetShapeItem *qsi, list_shapes) {
		Createdxf::layer = dxfLayerForItem(qsi, QStringLiteral("50"), Layer::Shapes);
		QPen pen = qsi->pen();
		const QColor l_col = layerColorForItem(qsi, QStringLiteral("50"));
		if (l_col.isValid()) {
			pen.setColor(l_col);
		}
		qsi->toDXF(file_path, pen);
	}

	// Draw tables
	foreach (QetGraphicsTableItem *gti, list_tables) {
		Createdxf::layer = dxfLayerForItem(gti, QString(), Layer::Tables);
		gti->toDXF(file_path);
	}

	//Draw elements: each one in full, or as an INSERT of its block
	foreach(Element *elmt, list_elements)
	{
		const double rotation_angle = elmt -> orientation() * 90;
		const qreal elem_pos_x = elmt -> pos().x();
		const qreal elem_pos_y = elmt -> pos().y();
		const QString elmt_layer = dxfLayerForItem(elmt, QString(), Layer::Symbols);
		const QString elmt_text_layer = DrawingLayers::layerOf(elmt).isEmpty()
			? dxfLayerForKind(DrawingLayers::FixedKind::SymbolTexts, Layer::SymbolTexts)
			: elmt_layer;

		const QString block = blockOf(elmt);
		if (block.isEmpty()) {
			drawSymbol(file_path, elmt, elem_pos_x, elem_pos_y,
					   rotation_angle, properties.draw_terminals, true,
					   elmt_layer, elmt_text_layer);
		} else {
			Createdxf::layer = elmt_layer;
				//QElectroTech turns a symbol clockwise, DXF counter-clockwise
			Createdxf::drawInsert(file_path, block,
								  elem_pos_x * Createdxf::xScale,
								  Createdxf::sheetHeight - elem_pos_y * Createdxf::yScale,
								  std::fmod(360 - rotation_angle, 360),
								  attributes.value(elmt));
		}
	}

	//Draw conductors
	foreach(Conductor *cond, list_conductors) {
			//Not drawn on the folio either
		if (cond -> endsTouch())
			continue;
		QPolygonF poly;
		bool firstseg = true;
		foreach(ConductorSegment *segment, cond -> segmentsList()) {
			//Createdxf::drawLine(file_path,QLineF(cond->pos()+segment->firstPoint(),cond->pos()+segment->secondPoint()),0);
			if(firstseg){
				poly << cond->pos()+segment->firstPoint();
				firstseg = false;
			}
			poly << cond->pos()+segment->secondPoint();
		}
		Createdxf::layer = Layer::Wires;
			//The wire's own colour, as on the folio (a two-colour wire gets
			//its main one). Black comes out as BYLAYER, see Createdxf.
		const ConductorProperties wire_properties = cond -> properties();
		Createdxf::drawPolyline(file_path, poly, Createdxf::dxfColor(wire_properties.color));
		//Draw conductor text item
		Createdxf::layer = dxfLayerForKind(DrawingLayers::FixedKind::WireNumbers, Layer::WireNumbers);
		const QColor wn_color = layerColorForKind(DrawingLayers::FixedKind::WireNumbers);
		const int wn_color_code = wn_color.isValid() ? Createdxf::dxfColor(wn_color) : Createdxf::dxfColor(wire_properties.text_color);
		ConductorTextItem *textItem = cond -> textItem();

		if (textItem && !ShownKinds::isHidden(textItem) && !DrawingLayers::isHidden(textItem)) {
			qreal fontSize = textItem -> font().pointSizeF();
			if (fontSize < 0)
				fontSize = textItem -> font().pixelSize();
			qreal angle = textItem -> rotation();
			qreal angler = angle * M_PI/180;
			int xdir = -sin(angler);
			int ydir = -cos(angler);

			qreal x = (cond->pos().x() + textItem -> pos().x())
					+ xdir * fontSize * 1.8
					- ydir * fontSize;
			qreal y = (cond->pos().y() + textItem -> pos().y())
					- ydir * fontSize * 1.8
					- xdir * fontSize * 0.9;
			QStringList lines = textItem->shownDocument()->toPlainText().split('\n');
			qreal offset = fontSize * 1.6;
			foreach (QString line, lines) {
				if (line.size() > 0 && line != "_" )
					Createdxf::drawText(file_path, line, QPointF(x, y), fontSize, 360-angle,
										wn_color_code, 0.72 );
				x += offset * xdir;
				y -= offset * ydir;
			}
		}

		// Draw the junctions
		Createdxf::layer = Layer::Junctions;
		QList<QPointF> junctions_list = cond->junctions();
		if (!junctions_list.isEmpty()) {
			foreach(QPointF point, junctions_list) {
				Createdxf::drawEllipse(file_path,QRectF(cond->pos().x() + point.x() - 1.5, cond->pos().y() + point.y() - 1.5, 3.0, 3.0),0);
			}
		}
	}

	//Draw text items
	foreach(DiagramTextItem *dti, list_texts) {
			//Already written as an attribute of its symbol's INSERT
		if (attribute_texts.contains(dti))
			continue;
			//A free text, or a symbol's own text (its label and the like)
		QColor text_color = dti->color();
		if (qgraphicsitem_cast<IndependentTextItem *>(dti)) {
			Createdxf::layer = dxfLayerForItem(dti, QStringLiteral("50"), Layer::Texts);
			const QColor l_col = layerColorForItem(dti, QStringLiteral("50"));
			if (l_col.isValid()) text_color = l_col;
		} else {
			const QString item_layer = DrawingLayers::layerOf(dti);
			if (!item_layer.isEmpty()) {
				Createdxf::layer = dxfLayerForItem(dti, QString(), Layer::SymbolTexts);
				const QColor l_col = layerColorForItem(dti, QString());
				if (l_col.isValid()) text_color = l_col;
			} else {
				Createdxf::layer = dxfLayerForKind(DrawingLayers::FixedKind::SymbolTexts, Layer::SymbolTexts);
				const QColor l_col = layerColorForKind(DrawingLayers::FixedKind::SymbolTexts);
				if (l_col.isValid()) text_color = l_col;
			}
		}
		for (const TextLine &line : textLines(dti))
			Createdxf::drawText(file_path, line.text, line.pos, line.font_size, 360-line.angle, Createdxf::dxfColor(text_color), 0.72 );
	}

	//Draw the slave cross-reference labels
	Createdxf::layer = dxfLayerForKind(DrawingLayers::FixedKind::CrossReferences, Layer::Xrefs);
	const QColor xref_layer_color = layerColorForKind(DrawingLayers::FixedKind::CrossReferences);
	for (QGraphicsTextItem *xref : std::as_const(list_xref_texts))
	{
		qreal fontSize = xref->font().pointSizeF();
		if (fontSize < 0)
			fontSize = xref->font().pixelSize();

		qreal angle = xref->rotation();
		QGraphicsItem *parent = xref->parentItem();
		while (parent) {
			angle += parent->rotation();
			parent = parent->parentItem();
		}

		qreal angler = angle * M_PI/180;
		int xdir = -sin(angler);
		int ydir = -cos(angler);
		qreal x = xref->scenePos().x()
				+ xdir * fontSize * 1.8
				- ydir * fontSize;
		qreal y = xref->scenePos().y()
				- ydir * fontSize * 1.8
				- xdir * fontSize * 0.9;

		const QStringList lines = xref->toPlainText().split('\n');
		const qreal offset = fontSize * 1.6;
		const int xref_col_code = xref_layer_color.isValid() ? Createdxf::dxfColor(xref_layer_color) : Createdxf::dxfColor(xref->defaultTextColor());
		for (const QString &line : lines) {
			if (line.size() > 0 && line != QLatin1String("_")) {
				Createdxf::drawText(file_path, line, QPointF(x, y), fontSize,
									360-angle, xref_col_code, 0.72);
			}
			x += offset * xdir;
			y -= offset * ydir;
		}
	}

	//Draw the master-side cross-reference items (table/cross), replaying
	//their existing paint() unmodified through DxfPaintEngine instead of
	//hand-porting drawAsCross()/drawAsContacts()/drawAsPlcTable().
	Createdxf::layer = dxfLayerForKind(DrawingLayers::FixedKind::CrossReferences, Layer::Xrefs);
	for (CrossRefItem *xref : std::as_const(list_master_xrefs))
	{
		DxfPaintDevice dxf_device(file_path);
		QPainter painter(&dxf_device);
		painter.setWorldTransform(xref->sceneTransform());
		xref->paintForExport(&painter);
		painter.end();
	}

	//Draw images -- collected above (list_images) but never actually
	//drawn until now, an existing gap this reuses the same paint()
	//-replay approach to fix: DiagramImageItem::paint() has no
	//viewport-dependent logic (unlike CrossRefItem, which needs its own
	//paintForExport() for that reason), so it's called directly with a
	//default QStyleOptionGraphicsItem rather than needing an export-
	//specific variant of its own. DxfPaintEngine::drawPixmap() is what
	//actually turns the drawPixmap() call inside paint() into a
	//placeholder outline, since this DXF dialect has no raster image
	//entity to draw instead.
	Createdxf::layer = Layer::Wires;
	for (ConductorDefinitionMark *mark : std::as_const(list_definition_marks))
	{
		DxfPaintDevice dxf_device(file_path);
		QPainter painter(&dxf_device);
		painter.setWorldTransform(mark->sceneTransform());
		mark->paint(&painter, nullptr, nullptr);
		painter.end();
	}

	for (DiagramImageItem *image : std::as_const(list_images))
	{
		Createdxf::layer = dxfLayerForItem(image, QStringLiteral("60"), Layer::Images);
		DxfPaintDevice dxf_device(file_path);
		QPainter painter(&dxf_device);
		painter.setWorldTransform(image->sceneTransform());
		image->paintForExport(&painter);
		painter.end();
	}

	for (CabinetLayoutReferenceItem *box : std::as_const(list_cabinet_boxes))
	{
		Createdxf::layer = dxfLayerForItem(box, QStringLiteral("50"), Layer::Shapes);
		DxfPaintDevice dxf_device(file_path);
			//As the shapes: the colour of the layer, if it has one
		dxf_device.setColor(layerColorForItem(box, QStringLiteral("50")));
			//The picture of a device is often made of fills without a line
		dxf_device.setOutlineFills(true);
		QPainter painter(&dxf_device);
		painter.setWorldTransform(box->sceneTransform());
		box->paintForExport(&painter);
		painter.end();
	}

	Createdxf::dxfEnd(file_path);

	diagram -> applyProperties(previous);
}

QPointF DxfExport::rotation_transformed(qreal px,
					   qreal py,
					   qreal origin_x,
					   qreal origin_y,
					   qreal angle) {

	angle *= -3.14159265 / 180;

	float s = sin(angle);
	float c = cos(angle);

	// Vector to rotate:
	qreal Vx = px - origin_x;
	qreal Vy = py - origin_y;

	// rotate vector
	float xnew = Vx * c - Vy * s;
	float ynew = Vx * s + Vy * c;

	return QPointF(xnew + origin_x, ynew + origin_y);
}
