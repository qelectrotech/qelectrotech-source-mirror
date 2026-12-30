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
#include "panelbuilder.h"
#include "panelfootprint.h"

#include "panelcommands.h"
#include "panellayout.h"
#include "../QPropertyUndoCommand/qpropertyundocommand.h"
#include "../ElementsCollection/elementslocation.h"
#include "../ElementsCollection/xmlelementcollection.h"
#include "../NameList/nameslist.h"
#include "../TerminalStrip/GraphicsItem/terminalstripdrawerhelpers.h"
#include "../TerminalStrip/physicalterminal.h"
#include "../TerminalStrip/realterminal.h"
#include "../TerminalStrip/terminalstrip.h"
#include "../diagram.h"
#include "../diagramcontext.h"
#include "../factory/elementfactory.h"
#include "../qet.h"
#include "../qetapp.h"
#include "../qetinformation.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/qetshapeitem.h"
#include "../qetproject.h"
#include "../qetversion.h"
#include "../undocommand/addgraphicsobjectcommand.h"
#include "../undocommand/changeelementinformationcommand.h"
#include "../undocommand/promoteshapecommand.h"

#include <QHash>
#include <QMetaEnum>
#include <QSet>
#include <QUndoStack>
#include <QUuid>

#include <algorithm>

namespace {
QRectF sceneRectOf(QetShapeItem *shape)
{
	return shape->mapToScene(shape->rect().normalized()).boundingRect();
}

QString num(double v)
{
	return QString::number(v, 'f', 1);
}

	/// a drilled or a tapped hole: drawn as an ellipse
bool isRound(const PanelData &data)
{
	return data.role == PanelData::Cutout
			&& (data.cutout.type == PanelHole::Drill || data.cutout.type == PanelHole::Thread);
}

	/// the informations of a symbol that hold its sizes, in the order of
	/// PanelBuilder::Sizes, and those of its main article
QStringList ownSizeKeys()
{
	return {QStringLiteral("width_mm"), QStringLiteral("height_mm"),
			QStringLiteral("depth_mm"), QStringLiteral("rail_axis_mm")};
}

QStringList partSizeKeys()
{
	return {QETInformation::ELMT_WIDTH, QETInformation::ELMT_HEIGHT,
			QETInformation::ELMT_DEPTH, QETInformation::ELMT_RAIL_AXIS};
}

PanelBuilder::Sizes sizesOf(Element *e, const QStringList &keys)
{
	const auto size = [e](const QString &key) {return qMax(0.0, PanelLayout::infoNumber(e, key));};
	return {size(keys.at(0)), size(keys.at(1)), size(keys.at(2)), size(keys.at(3))};
}

	/// a size of @p e is written, but not as a plain number: "57,5 mm"
bool hasUnreadableSize(Element *e)
{
	const auto info = e->elementInformations();
	for (const QString &key : ownSizeKeys() + partSizeKeys()) {
		QString value = info.value(key).toString().trimmed();
		bool ok = false;
		value.replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
		if (!ok && !value.isEmpty()) return true;
	}
	return false;
}

	/// width of a 35 mm DIN rail (EN 60715)
const double kRailWidthMm = 35;

	/// a horizontal DIN rail of a surface with the room it leaves
struct Rail
{
	QRectF r;          ///< scene
	double cursor = 0; ///< scene x where the next device goes
	double room = 0;   ///< scene height a device centred on it may have
	double up = 0;     ///< how far above its middle an off-centre one may reach
	double down = 0;   ///< and how far below
};

	/// the horizontal DIN rails of @p layout, top to bottom, each with the
	/// free run after what lies on it already and the room between the
	/// parts above and below it. An off-centre device may reach the next
	/// part too, but only half way to another rail, which has devices of
	/// its own
QList<Rail> railsOf(const PanelLayout &layout)
{
	const double k = layout.mmPerUnit();
	const QRectF plate = layout.sceneRect();
	QList<Rail> rails;
	for (const PanelProfile &p : layout.profiles()) {
		if (p.data.role != PanelData::DinRail || !p.shape) continue;
		const QRectF r = sceneRectOf(p.shape);
		if (r.width() < r.height()) continue;
		double above = r.top() - plate.top(), below = plate.bottom() - r.bottom();
		double up = above, down = below;
		for (const PanelProfile &o : layout.profiles()) {
			if (!o.shape || o.shape == p.shape) continue;
			const QRectF q = sceneRectOf(o.shape);
			if (q.right() <= r.left() || q.left() >= r.right()) continue;
			const double share = o.data.role == PanelData::DinRail && q.width() >= q.height() ? 0.5 : 1;
			if (q.bottom() <= r.top()) {
				above = qMin(above, r.top() - q.bottom());
				up = qMin(up, share * (r.top() - q.bottom()));
			} else if (q.top() >= r.bottom()) {
				below = qMin(below, q.top() - r.bottom());
				down = qMin(down, share * (q.top() - r.bottom()));
			}
		}
		Rail rail;
		rail.r = r;
		rail.room = r.height() + 2 * qMin(above, below);
		rail.up = r.height() / 2 + up;
		rail.down = r.height() / 2 + down;
		rail.cursor = r.left() + 5 / k;
		for (const PanelDevice &d : layout.devices()) {
			const QRectF dr = layout.toSceneRect(d.rect_mm);
			if (dr.intersects(r)) rail.cursor = qMax(rail.cursor, dr.right());
		}
		rails << rail;
	}
	std::sort(rails.begin(), rails.end(), [](const Rail &a, const Rail &b) {return a.r.top() < b.r.top();});
	return rails;
}

	/// the place of a device of ws x hs scene units on the first rail
	/// with room for it: its rail axis @p axis (scene units from its top)
	/// on the middle of the rail, else centred on the rail, which
	/// @p centred tells
bool railSpot(QList<Rail> &rails, double ws, double hs, double k, QPointF *pos,
			   double axis = 0, bool *centred = nullptr)
{
	for (Rail &rail : rails) {
		const bool fits = axis > 0 && axis < hs && axis <= rail.up
				&& hs - axis <= rail.down;
		if (rail.cursor + ws <= rail.r.right() - 2 / k && (fits || hs <= rail.room)) {
			if (centred) *centred = !fits;
			*pos = QPointF(rail.cursor, rail.r.center().y() - (fits ? axis : hs / 2));
			rail.cursor += ws;
			return true;
		}
	}
	return false;
}
}

QetShapeItem *PanelBuilder::addPart(Diagram *d, const QRectF &r, const PanelData &data,
									const QString &undo_text)
{
	if (!d || r.isEmpty()) return nullptr;
	auto *shape = new QetShapeItem(r.topLeft(), r.bottomRight(),
								   isRound(data) ? QetShapeItem::Ellipse : QetShapeItem::Rectangle);
	if (data.role == PanelData::Keepout) {
		QPen pen = shape->pen();
		pen.setStyle(Qt::DashLine);
		shape->setPen(pen);
	}
	shape->setPanelData(data);
	d->addItem(shape);
	auto *cmd = new QUndoCommand(undo_text);
	new AddGraphicsObjectCommand(shape, d, QPointF(), cmd);
	d->undoStack().push(cmd);
	return shape;
}

double PanelBuilder::fittingScale(Diagram *d, double w, double h)
{
	const QRectF area = d ? d->border_and_titleblock.insideBorderRect().adjusted(20, 20, -20, -20) : QRectF();
	const QList<double> scales = {0.25, 0.5, 1, 2, 2.5, 5, 10, 20};
	if (area.isEmpty()) return 1;
	for (double k : scales)
		if (w / k <= area.width() && h / k <= area.height()) return k;
	return scales.last();
}

QetShapeItem *PanelBuilder::addSurface(Diagram *d, double w, double h, PanelData data)
{
	if (!d || w <= 0 || h <= 0) return nullptr;
	data.role = PanelData::Surface;
	if (data.mm_per_unit <= 0) data.mm_per_unit = fittingScale(d, w, h);
	const QPointF at = d->border_and_titleblock.insideBorderRect().topLeft() + QPointF(20, 20);
	const QRectF r(at, QSizeF(w / data.mm_per_unit, h / data.mm_per_unit));
	return addPart(d, r, data, tr("insert mounting surface %1").arg(data.designation).trimmed());
}

QetShapeItem *PanelBuilder::addProfile(QetShapeItem *surface, const PanelData &data, bool horizontal,
									   double length, double width, double centre)
{
	auto *d = surface ? qobject_cast<Diagram *>(surface->scene()) : nullptr;
	if (!d || !data.isLengthPart() || length <= 0 || width <= 0) return nullptr;
	const PanelLayout layout(surface);
	QPointF a, b;
	if (horizontal) {
		const double x0 = (layout.widthMm() - length) / 2;
		a = QPointF(x0, centre - width / 2);
		b = QPointF(x0 + length, centre + width / 2);
	} else {
		const double y0 = (layout.heightMm() - length) / 2;
		a = QPointF(centre - width / 2, y0);
		b = QPointF(centre + width / 2, y0 + length);
	}
	const QString what = data.role == PanelData::DinRail ? tr("insert DIN rail") : tr("insert cable duct");
	return addPart(d, layout.toSceneRect(QRectF(a, b)), data, what);
}

int PanelBuilder::addGrid(QetShapeItem *surface, int rows, double dw)
{
	auto *d = surface ? qobject_cast<Diagram *>(surface->scene()) : nullptr;
	if (!d || rows < 1 || dw <= 0) return 0;
	const PanelLayout layout(surface);
	const double W = layout.widthMm(), H = layout.heightMm();
	const double row_h = (H - (rows + 1) * dw) / rows;
	if (row_h <= kRailWidthMm || W <= 2 * dw + 20) return 0;

	int added = 0;
		// sizes from the bottom left corner, whatever the zero point
	const auto add = [&](PanelData::Role role, const QRectF &mm) {
		const double k = layout.mmPerUnit();
		const QRectF scene(layout.sceneRect().left() + mm.left() / k,
						   layout.sceneRect().bottom() - mm.bottom() / k,
						   mm.width() / k, mm.height() / k);
		if (addPart(d, scene, PanelData::defaults(role), QString())) ++added;
	};
	d->undoStack().beginMacro(tr("insert DIN rails and cable ducts"));
	add(PanelData::Duct, QRectF(0, 0, dw, H));
	add(PanelData::Duct, QRectF(W - dw, 0, dw, H));
	for (int i = 0; i <= rows; ++i)
		add(PanelData::Duct, QRectF(dw, i * (row_h + dw), W - 2 * dw, dw));
	for (int i = 0; i < rows; ++i) {
		const double c = dw + i * (row_h + dw) + row_h / 2;
		add(PanelData::DinRail, QRectF(dw + 10, c - kRailWidthMm / 2, W - 2 * dw - 20, kRailWidthMm));
	}
	d->undoStack().endMacro();
	return added;
}

QetShapeItem *PanelBuilder::addCutout(QetShapeItem *surface, const PanelHole &hole, const QString &designation)
{
	auto *d = surface ? qobject_cast<Diagram *>(surface->scene()) : nullptr;
	if (!d || hole.d1 <= 0) return nullptr;
	const PanelLayout layout(surface);
	PanelData data = PanelData::defaults(PanelData::Cutout);
	data.designation = designation;
	data.cutout = hole;
	data.cutout.x = data.cutout.y = 0;
	const bool long_kind = hole.type == PanelHole::Rectangle || hole.type == PanelHole::Slot;
	if (long_kind && data.cutout.d2 <= 0) data.cutout.d2 = data.cutout.d1;
	const double w = data.cutout.d1, h = long_kind ? data.cutout.d2 : data.cutout.d1;
	const QRectF mm(hole.x - w / 2, hole.y - h / 2, w, h);
	return addPart(d, layout.toSceneRect(mm), data, tr("insert cut-out"));
}

QetShapeItem *PanelBuilder::addKeepout(QetShapeItem *surface, const QRectF &rect_mm)
{
	auto *d = surface ? qobject_cast<Diagram *>(surface->scene()) : nullptr;
	if (!d || rect_mm.isEmpty()) return nullptr;
	const PanelLayout layout(surface);
	return addPart(d, layout.toSceneRect(rect_mm), PanelData::defaults(PanelData::Keepout),
				   tr("insert keep-out area"));
}

QUndoCommand *PanelBuilder::changeData(QetShapeItem *shape, const PanelData &data, double k)
{
	if (!shape) return nullptr;
	const PanelData old = shape->panelData();
	const QRectF r = shape->rect().normalized();
	QRectF n = r;
	if (data.role == PanelData::Cutout && data.cutout.d1 > 0 && k > 0) {
		const bool long_cut = data.cutout.type == PanelHole::Rectangle || data.cutout.type == PanelHole::Slot;
		const double w = data.cutout.d1 / k;
		const double h = (long_cut && data.cutout.d2 > 0 ? data.cutout.d2 : data.cutout.d1) / k;
		n = QRectF(r.center() - QPointF(w / 2, h / 2), QSizeF(w, h));
	}
	const QetShapeItem::ShapeType type = isRound(data) ? QetShapeItem::Ellipse : QetShapeItem::Rectangle;
	const bool new_type = data.role == PanelData::Cutout && shape->shapeType() != type
						  && (shape->shapeType() == QetShapeItem::Rectangle
							  || shape->shapeType() == QetShapeItem::Ellipse);
	if (data == old && n == r && !new_type) return nullptr;

	const QString text = QCoreApplication::translate("ChangePanelDataCommand", "edit cabinet layout data");
	if (new_type) {
			// round <-> rectangular: another kind of shape, so the whole
			// state of the shape (kind, geometry, data) in one snapshot
		const QDomElement before = shape->snapshotXml();
		QDomDocument doc;
		QDomElement after = doc.importNode(before, true).toElement();
		doc.appendChild(after);
		const QMetaEnum me = QMetaEnum::fromType<QetShapeItem::ShapeType>();
		after.setAttribute(QStringLiteral("type"), QString::fromLatin1(me.valueToKey(type)));
		after.setAttribute(QStringLiteral("x1"), n.left());
		after.setAttribute(QStringLiteral("y1"), n.top());
		after.setAttribute(QStringLiteral("x2"), n.right());
		after.setAttribute(QStringLiteral("y2"), n.bottom());
		after.removeAttribute(QStringLiteral("rx"));
		after.removeAttribute(QStringLiteral("ry"));
		const QDomElement arc = after.firstChildElement(QStringLiteral("arc"));
		if (!arc.isNull()) after.removeChild(arc);
		const QDomElement panel = after.firstChildElement(QStringLiteral("panel"));
		if (!panel.isNull()) after.replaceChild(data.toXml(doc), panel);
		else after.appendChild(data.toXml(doc));
		auto *cmd = new PromoteShapeCommand(shape, before, after);
		cmd->setText(text);
		return cmd;
	}
	auto *cmd = new ChangePanelDataCommand(shape, data);
	if (n != r) new QPropertyUndoCommand(shape, "rect", QVariant(r), QVariant(n), cmd);
	return cmd;
}

QList<PanelBuilder::Candidate> PanelBuilder::candidates(Diagram *diagram)
{
	QList<Candidate> out;
	QETProject *project = diagram ? diagram->project() : nullptr;
	if (!project) return out;
	const QList<Diagram *> folios = project->diagrams();
	QSet<QString> placed;
	QSet<QUuid> placedIds;
	const bool sync = PanelFootprint::enabled();
	for (Diagram *folio : folios)
		if (!PanelLayout::surfaces(folio).isEmpty())
			for (Element *e : folio->elements()) {
				const QString of = e->elementInformations().value(QStringLiteral("panel_of")).toString();
				const QUuid source(e->elementInformations().value("panel_source_uuid").toString());
				if (sync && !source.isNull()) placedIds << source;
				else if (!of.isEmpty()) placed << of;
			}
	QHash<QString, int> names;
	for (Diagram *folio : folios) {
		if (!PanelLayout::surfaces(folio).isEmpty()) continue;
		for (Element *e : folio->elements()) {
			const int t = e->linkType();
			if (t != Element::Simple && t != Element::Master) continue;
			const QString label = e->actualLabel().trimmed();
			if (label.isEmpty() || (!sync && names.contains(label))) continue;
			++names[label];
			Candidate c;
			c.element = e;
			c.label = label;
				// The sizes width_mm, height_mm and depth_mm of the device,
				// else those of its main article (the Parts tab); keeping
				// footprints in sync prefers the article. All three come
				// from the same place, never one from each, and so does
				// the rail axis.
			c.information = sizesOf(e, ownSizeKeys());
			c.parts = sizesOf(e, partSizeKeys());
			c.unreadable = hasUnreadableSize(e);
			c.from_parts = !c.parts.isNull() && (sync || c.information.isNull());
			const Sizes &from = c.from_parts ? c.parts : c.information;
			c.width_mm = from.width_mm;
			c.height_mm = from.height_mm;
			c.depth_mm = from.depth_mm;
			c.rail_axis_mm = from.rail_axis_mm;
			c.placed = placed.contains(label) || placedIds.contains(e->uuid());
			out << c;
		}
	}
	if (sync) {
		for (auto &candidate : out)
			if (names.value(candidate.label) > 1)
				candidate.placed = placedIds.contains(candidate.element->uuid());
	}
	std::sort(out.begin(), out.end(), [](const Candidate &a, const Candidate &b) {
		return QString::localeAwareCompare(a.label, b.label) < 0;
	});
	return out;
}

int PanelBuilder::moveSizesToParts(Diagram *diagram, const QList<Candidate> &devices)
{
	if (!diagram) return 0;
	const QStringList own = ownSizeKeys(), article = partSizeKeys();
	QMap<QPointer<Element>, QPair<DiagramContext, DiagramContext>> changes;
	for (const Candidate &c : devices) {
			// what cannot be read cannot be compared nor moved
		if (!c.element || c.information.isNull() || hasUnreadableSize(c.element)) continue;
		QList<double> sizes{c.width_mm, c.height_mm, c.depth_mm, c.rail_axis_mm};
			// all emptied: the device would be left without any size
		if (sizes.at(0) <= 0 && sizes.at(1) <= 0 && sizes.at(2) <= 0) continue;
		const DiagramContext before = c.element->elementInformations();
		DiagramContext after = before;
		for (int i = 0; i < own.size(); ++i) {
				// neither given nor in the article: the information is the
				// only one to hold it, so it moves instead of being lost
			if (sizes.at(i) <= 0 && PanelLayout::infoNumber(c.element, article.at(i)) <= 0)
				sizes[i] = PanelLayout::infoNumber(c.element, own.at(i));
			after.remove(own.at(i));
				// a size the article has already keeps the way it is written
			if (sizes.at(i) > 0 && sizes.at(i) != PanelLayout::infoNumber(c.element, article.at(i)))
				after.addValue(article.at(i), QString::number(sizes.at(i), 'g', 12));
		}
		changes.insert(c.element, qMakePair(before, after));
	}
	if (changes.isEmpty()) return 0;
		// a step of its own: alone, the command would merge into an edit of
		// the same devices made just before
	auto *cmd = new QUndoCommand(tr("move the sizes to the Parts tab"));
	new ChangeElementInformationCommand(changes, cmd);
	diagram->undoStack().push(cmd);
	return int(changes.size());
}

int PanelBuilder::placeDevices(QetShapeItem *surface, const QList<Candidate> &devices, QStringList *report)
{
	auto *d = surface ? qobject_cast<Diagram *>(surface->scene()) : nullptr;
	if (!d || !d->project()) return 0;
	const PanelLayout layout(surface);
	const double k = layout.mmPerUnit();
	const QRectF plate = layout.sceneRect();
	const bool sync = PanelFootprint::enabled();
	QList<Rail> rails = railsOf(layout);
	QPointF free_pos = plate.topLeft() + QPointF(20 / k, 20 / k);
	double free_row_h = 0;

	auto *macro = new QUndoCommand(tr("place devices on %1").arg(layout.name()));
	int created = 0;
	QStringList no_size, too_big, axis_unused;
	for (const Candidate &c : devices)
	{
		if (c.width_mm <= 0 || c.height_mm <= 0) {no_size << c.label; continue;}
		if (c.width_mm > layout.widthMm() || c.height_mm > layout.heightMm()) {
			too_big << QStringLiteral("%1 (%2 x %3 mm)").arg(c.label, num(c.width_mm), num(c.height_mm));
			continue;
		}
		QDomDocument doc;
		const QDomElement patterns = c.element
				? c.element->location().xml().firstChildElement(QStringLiteral("drillingpatterns"))
				: QDomElement();
		const QDomElement def = deviceDefinition(doc, c.label, c.label, c.width_mm, c.height_mm,
												 c.depth_mm, k, c.label, patterns);
		if (sync && c.element) {
			auto article = c.element->elementInformations();
			article.addValue("width_mm", QString::number(c.width_mm, 'g', 12));
			article.addValue("height_mm", QString::number(c.height_mm, 'g', 12));
			article.addValue("panel_mm_per_unit", QString::number(k, 'g', 12));
			PanelFootprint::describeArticle(def, article);
		}
		const double ws = c.width_mm / k, hs = c.height_mm / k;
		QPointF pos;
		bool centred = false;
		if (!railSpot(rails, ws, hs, k, &pos, c.rail_axis_mm / k, &centred)) {
			if (free_pos.x() + ws > plate.right() - 20 / k) {
				free_pos = QPointF(plate.left() + 20 / k, free_pos.y() + free_row_h + 10 / k);
				free_row_h = 0;
			}
			pos = free_pos;
			free_pos.rx() += ws + 10 / k;
			free_row_h = qMax(free_row_h, hs);
		} else if (centred && c.rail_axis_mm > 0) {
			axis_unused << c.label;
		}
		if (auto *view = addDevice(d, def, c.label, pos, macro)) {
			if (sync) PanelFootprint::bind(view, c.element);
			++created;
		}
	}
	if (created) d->undoStack().push(macro);
	else delete macro;
	if (report) {
		if (!no_size.isEmpty())
			*report << tr("Without a size, not placed: %1").arg(no_size.join(QStringLiteral(", ")));
		if (!too_big.isEmpty())
			*report << tr("Larger than the mounting surface, not placed: %1").arg(too_big.join(QStringLiteral(", ")));
		if (!axis_unused.isEmpty())
			*report << tr("Rail axis does not fit, centred on the rail: %1").arg(axis_unused.join(QStringLiteral(", ")));
	}
	return created;
}

QList<double> PanelBuilder::terminalWidths(TerminalStrip *strip)
{
	QList<double> out;
	if (!strip) return out;
	for (const QSharedPointer<PhysicalTerminal> &phy : strip->physicalTerminal()) {
		double w = 0;
		for (const QSharedPointer<RealTerminal> &real : phy->realTerminals())
			w = qMax(w, double(real->widthMm()));
		out << (w > 0 ? w : double(TerminalStripDrawer::Helpers::referenceTerminalWidthMm()));
	}
	return out;
}

Element *PanelBuilder::placeTerminalStrip(QetShapeItem *surface, const QString &name,
										  const QList<double> &widths, double height_mm)
{
	auto *d = surface ? qobject_cast<Diagram *>(surface->scene()) : nullptr;
	if (!d || !d->project() || widths.isEmpty() || height_mm <= 0) return nullptr;
	const PanelLayout layout(surface);
	const double k = layout.mmPerUnit();
	double length = 0;
	QList<double> dividers;
	for (double w : widths) {
		length += w;
		dividers << length;
	}
	dividers.removeLast();
	QList<Rail> rails = railsOf(layout);
	QPointF pos;
	if (!railSpot(rails, length / k, height_mm / k, k, &pos)) return nullptr;
	QDomDocument doc;
	const QString key = QStringLiteral("strip:") + name;
	const QDomElement def = deviceDefinition(doc, name, tr("Terminal strip %1").arg(name), length, height_mm,
											 0, k, key, QDomElement(), dividers);
	auto *cmd = new QUndoCommand(tr("place terminal strip %1").arg(name));
	Element *e = addDevice(d, def, name, pos, cmd);
	if (e) d->undoStack().push(cmd);
	else delete cmd;
	return e;
}

QDomElement PanelBuilder::deviceDefinition(QDomDocument &doc, const QString &label, const QString &title,
										   double w_mm, double h_mm, double d_mm, double k,
										   const QString &panel_of, const QDomElement &patterns,
										   const QList<double> &dividers_mm)
{
	const int w = qMax(2, qRound(w_mm / k));
	const int h = qMax(2, qRound(h_mm / k));
	QDomElement definition = doc.createElement(QStringLiteral("definition"));
	definition.setAttribute(QStringLiteral("version"), QetVersion::currentVersion().toString());
	definition.setAttribute(QStringLiteral("type"), QStringLiteral("element"));
	definition.setAttribute(QStringLiteral("link_type"), QStringLiteral("thumbnail"));
	definition.setAttribute(QStringLiteral("width"), w);
	definition.setAttribute(QStringLiteral("height"), h);
	definition.setAttribute(QStringLiteral("hotspot_x"), 0);
	definition.setAttribute(QStringLiteral("hotspot_y"), 0);
	doc.appendChild(definition);

	QDomElement uuid = doc.createElement(QStringLiteral("uuid"));
	uuid.setAttribute(QStringLiteral("uuid"), QUuid::createUuid().toString());
	definition.appendChild(uuid);

	NamesList names;
	names.addName(QStringLiteral("en"), title);
	definition.appendChild(names.toXml(doc));

	DiagramContext infos;
	infos.addValue(QStringLiteral("label"), label);
	infos.addValue(QStringLiteral("panel_of"), panel_of, false);
	infos.addValue(QStringLiteral("width_mm"), QString::number(w_mm, 'g', 10), false);
	infos.addValue(QStringLiteral("height_mm"), QString::number(h_mm, 'g', 10), false);
	if (d_mm > 0) infos.addValue(QStringLiteral("depth_mm"), QString::number(d_mm, 'g', 10), false);
	QDomElement informations = doc.createElement(QStringLiteral("elementInformations"));
	infos.toXml(informations, QStringLiteral("elementInformation"));
	definition.appendChild(informations);

	if (!patterns.isNull()) definition.appendChild(doc.importNode(patterns, true));

	QDomElement description = doc.createElement(QStringLiteral("description"));
	QDomElement rect = doc.createElement(QStringLiteral("rect"));
	rect.setAttribute(QStringLiteral("x"), 0);
	rect.setAttribute(QStringLiteral("y"), 0);
	rect.setAttribute(QStringLiteral("width"), w);
	rect.setAttribute(QStringLiteral("height"), h);
	rect.setAttribute(QStringLiteral("rx"), 0);
	rect.setAttribute(QStringLiteral("ry"), 0);
	rect.setAttribute(QStringLiteral("style"), QStringLiteral("line-style:normal;line-weight:normal;filling:white;color:black"));
	rect.setAttribute(QStringLiteral("antialias"), QStringLiteral("false"));
	description.appendChild(rect);
		// the terminals of a strip: a line between two of them
	for (double x_mm : dividers_mm) {
		const QString x = QString::number(x_mm / k, 'f', 2);
		QDomElement line = doc.createElement(QStringLiteral("line"));
		line.setAttribute(QStringLiteral("x1"), x);
		line.setAttribute(QStringLiteral("y1"), 0);
		line.setAttribute(QStringLiteral("x2"), x);
		line.setAttribute(QStringLiteral("y2"), h);
		line.setAttribute(QStringLiteral("end1"), QStringLiteral("none"));
		line.setAttribute(QStringLiteral("end2"), QStringLiteral("none"));
		line.setAttribute(QStringLiteral("length1"), 1.5);
		line.setAttribute(QStringLiteral("length2"), 1.5);
		line.setAttribute(QStringLiteral("style"), QStringLiteral("line-style:normal;line-weight:thin;filling:none;color:black"));
		line.setAttribute(QStringLiteral("antialias"), QStringLiteral("false"));
		description.appendChild(line);
	}

		// the label, upright on a narrow device
	const bool upright = h > w * 1.5 && label.size() * 6 + 4 > w;
	QDomElement text = doc.createElement(QStringLiteral("dynamic_text"));
	text.setAttribute(QStringLiteral("x"), upright ? w / 2 + 4 : 2);
	text.setAttribute(QStringLiteral("y"), upright ? 2 : h / 2 - 6);
	text.setAttribute(QStringLiteral("z"), 1);
	text.setAttribute(QStringLiteral("rotation"), upright ? 90 : 0);
	text.setAttribute(QStringLiteral("text_width"), -1);
	text.setAttribute(QStringLiteral("Halignment"), QStringLiteral("AlignLeft"));
	text.setAttribute(QStringLiteral("Valignment"), QStringLiteral("AlignTop"));
	text.setAttribute(QStringLiteral("frame"), QStringLiteral("false"));
	text.setAttribute(QStringLiteral("keep_visual_rotation"), QStringLiteral("false"));
	text.setAttribute(QStringLiteral("text_from"), QStringLiteral("ElementInfo"));
	text.setAttribute(QStringLiteral("uuid"), QUuid::createUuid().toString());
	text.setAttribute(QStringLiteral("font"), QETApp::dynamicTextsItemFont(qBound(5, qMin(w, h) / 4, 9)).toString());
	QDomElement cache = doc.createElement(QStringLiteral("text"));
	cache.appendChild(doc.createTextNode(label));
	text.appendChild(cache);
	QDomElement info_name = doc.createElement(QStringLiteral("info_name"));
	info_name.appendChild(doc.createTextNode(QStringLiteral("label")));
	text.appendChild(info_name);
	description.appendChild(text);
	definition.appendChild(description);
	return definition;
}

/**
	@brief PanelBuilder::addDevice
	The element of @p definition in the project's embedded collection
	(folder import/cabinet_layout), placed at @p pos. The definition
	belongs to the undo step (EmbedPanelElementCommand): undoing the
	placement leaves no unused element behind in the project.
*/
Element *PanelBuilder::addDevice(Diagram *d, const QDomElement &definition, const QString &label,
								 const QPointF &pos, QUndoCommand *parent)
{
	XmlElementCollection *collection = d->project()->embeddedElementCollection();
	if (!collection) return nullptr;
	const QString dir_name = QStringLiteral("cabinet_layout");
	const QString dir_path = QStringLiteral("import/") + dir_name;
	const bool made_dir = !collection->exist(dir_path);
	if (made_dir) {
		NamesList names;
		names.addName(QStringLiteral("en"), QStringLiteral("Cabinet layout"));
		if (!collection->createDir(QStringLiteral("import"), dir_name, names)) return nullptr;
	}
	QString base = QET::stringToFileName(label);
	if (base.isEmpty()) base = QStringLiteral("device");
	const QString file_name = base + QLatin1Char('-') + QUuid::createUuid().toString(QUuid::Id128).left(8)
							  + QStringLiteral(".elmt");
	const QString path = dir_path + QLatin1Char('/') + file_name;
	if (!collection->addElementDefinition(dir_path, file_name, definition)) return nullptr;
	int state = 0;
	Element *element = ElementFactory::Instance()->createElement(
				ElementsLocation(path, d->project()), nullptr, &state);
	if (state || !element) {
		delete element;
		collection->removeElement(path);
		if (made_dir) collection->removeDir(dir_path);
		return nullptr;
	}
	element->setPos(pos);
	d->addItem(element);
	QUndoCommand *cmd = parent ? parent : new QUndoCommand(tr("place %1").arg(label));
		// children are redone in order and undone in reverse: the
		// definition comes before the element and goes after it
	new EmbedPanelElementCommand(d->project(), dir_path, file_name, definition, made_dir, cmd);
	new AddGraphicsObjectCommand(element, d, pos, cmd);
	if (!parent) d->undoStack().push(cmd);
	return element;
}
