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
#include "panelfootprint.h"
#include "panellayout.h"
#include "../qetgraphicsitem/qetshapeitem.h"

#include "../ElementsCollection/xmlelementcollection.h"
#include "../dataBase/projectdatabase.h"
#include "../diagram.h"
#include "../qetapp.h"
#include "../qetdiagrameditor.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/dynamicelementtextitem.h"
#include "../qetgraphicsitem/elementtextitemgroup.h"
#include "../qetinformation.h"
#include "../QPropertyUndoCommand/qpropertyundocommand.h"
#include "../qetproject.h"
#include "../autoNum/assignvariables.h"

#include <QSettings>
#include <QSqlQuery>
#include <QStatusBar>
#include <QUndoCommand>

namespace {
const QString setting = QStringLiteral("diagrameditor/sync_panel_footprints");
const QString binding = QStringLiteral("panel_source_uuid");
const QString ownerLabel = QStringLiteral("panel_of");
const QString label = QStringLiteral("label");
const QString maker = QStringLiteral("manufacturer");
const QString reference = QStringLiteral("manufacturer_reference");
const QString orderNumber = QStringLiteral("machine_manufacturer_reference");
const QString drawingScale = QStringLiteral("panel_mm_per_unit");
const QString pending = QStringLiteral("panel_pending_reference");
const QString width = QStringLiteral("width_mm");
const QString height = QStringLiteral("height_mm");
const QString nominalWidth = QStringLiteral("panel_nominal_width_mm");
const QString nominalHeight = QStringLiteral("panel_nominal_height_mm");

QString value(const DiagramContext &info, const QString &key)
{
	return info.value(key).toString().trimmed();
}

double dimension(const DiagramContext &info, const QString &key)
{
	return value(info, key).replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
}

bool same(const QString &a, const QString &b)
{
	return a.compare(b, Qt::CaseInsensitive) == 0;
}

void copyField(DiagramContext &to, const DiagramContext &from, const QString &key)
{
	if (from.contains(key))
		to.addValue(key, from.value(key), to.keyMustShow(key));
	else
		to.remove(key);
}

QList<Element *> matching(QETProject *project, const QString &key, const QString &text)
{
	QList<QUuid> ids;
	QSqlQuery query(project->dataBase()->database());
	query.prepare(QStringLiteral("SELECT DISTINCT element_uuid FROM element_information "
								 "WHERE name = ? AND value = ? COLLATE NOCASE"));
	query.addBindValue(key);
	query.addBindValue(text);
	if (query.exec())
		while (query.next()) ids << QUuid(query.value(0).toString());
	query.finish();

	QList<Element *> result;
	for (const QUuid &id : ids)
		if (auto *element = project->buildSymbol(id))
			if (project->dataBase()->placedElementCount(id) == 1) result << element;
	return result;
}

bool schematic(Element *element)
{
	return element && element->elementData().m_type != ElementData::Thumbnail
			&& value(element->elementInformations(), ownerLabel).isEmpty();
}

bool oldGeneratedView(Element *view)
{
	return view->elementData().m_type == ElementData::Thumbnail
			&& view->location().path().startsWith(QStringLiteral("embed://import/cabinet_layout/"))
			&& !view->elementInformations().contains(binding)
			&& !value(view->elementInformations(), ownerLabel).startsWith(QStringLiteral("strip:"));
}

Element *sourceOf(Element *view)
{
	auto *project = view->diagram()->project();
	const auto info = view->elementInformations();
	const QUuid id(value(info, binding));
	if (info.contains(binding)) {
		if (id.isNull()) return nullptr;
		auto *source = project->buildSymbol(id);
		return schematic(source) && project->dataBase()->placedElementCount(id) == 1
				? source : nullptr;
	}
	if (!oldGeneratedView(view)) return nullptr;
	Element *source = nullptr;
	for (Element *other : matching(project, label, value(info, ownerLabel))) {
		if (!schematic(other)) continue;
		if (source) return nullptr;
		source = other;
	}
	return source;
}

QList<Element *> viewsOf(Element *source, const QString &oldLabel)
{
	auto *project = source->diagram()->project();
	QList<Element *> result;
	if (project->dataBase()->placedElementCount(source->uuid()) != 1) return result;
	for (auto *view : matching(project, binding, source->uuid().toString()))
		if (view->elementData().m_type == ElementData::Thumbnail) result << view;
	if (!oldLabel.isEmpty()) {
		for (auto *view : matching(project, ownerLabel, oldLabel))
			if (oldGeneratedView(view) && sourceOf(view) == source) result << view;
	}
	return result;
}

const QStringList articleFields{maker, reference, orderNumber, QStringLiteral("width_mm"),
								QStringLiteral("height_mm"), drawingScale};

DiagramContext storedArticle(const QDomElement &entry)
{
	DiagramContext result;
	for (const auto &field : articleFields)
		if (entry.hasAttribute(field)) result.addValue(field, entry.attribute(field), false);
	return result;
}

QDomElement articleEntry(QDomElement definition, const DiagramContext &info)
{
	for (auto entry = definition.firstChildElement("panel_article"); !entry.isNull();
		 entry = entry.nextSiblingElement("panel_article")) {
		bool equal = true;
		for (const auto &field : articleFields)
			equal &= same(entry.attribute(field), value(info, field));
		if (equal) return entry;
	}
	return {};
}

// Keep the old article available after saving and reopening, even when
// this was the last instance of its drawing in the layout.
class RememberArticle : public QUndoCommand {
public:
	RememberArticle(const ElementsLocation &location, const DiagramContext &article, QUndoCommand *parent)
		: QUndoCommand(parent), m_location(location), m_article(article) {}
	void redo() override
	{
		auto def = m_location.xml();
		m_added = !def.isNull() && articleEntry(def, m_article).isNull();
		if (m_added) {
			PanelFootprint::describeArticle(def, m_article);
			m_location.project()->dataBase()->queueCollections();
		}
	}
	void undo() override
	{
		auto def = m_location.xml();
		if (m_added) {
			def.removeChild(articleEntry(def, m_article));
			m_location.project()->dataBase()->queueCollections();
		}
	}
private:
	ElementsLocation m_location;
	DiagramContext m_article;
	bool m_added = false;
};

struct Artwork {
	ElementsLocation location;
	DiagramContext info;
};

// A placed device may override either dimension. Other devices looking up
// the same article still get the dimensions of its collection drawing.
DiagramContext catalogInfo(DiagramContext info)
{
	if (info.contains(nominalWidth))
		info.addValue(width, info.value(nominalWidth), false);
	if (info.contains(nominalHeight))
		info.addValue(height, info.value(nominalHeight), false);
	info.remove(nominalWidth);
	info.remove(nominalHeight);
	return info;
}

// Different placements of one article can have private definitions named
// for their devices. Compare the 2D shapes and drilling, ignoring the
// dynamic designation already owned by the placed footprint.
QString geometryKey(const Artwork &art)
{
	const auto def = art.location.xml();
	QDomDocument drawing;
	auto root = drawing.createElement("drawing");
	drawing.appendChild(root);
	for (const auto key : {"width", "height", "hotspot_x", "hotspot_y"})
		root.setAttribute(key, def.attribute(key));
	for (const auto key : {"width_mm", "height_mm"})
		root.setAttribute(key, dimension(art.info, key));
	auto desc = drawing.importNode(def.firstChildElement("description"), true).toElement();
	for (auto node = desc.firstChildElement("dynamic_text"); !node.isNull();) {
		auto next = node.nextSiblingElement("dynamic_text");
		if (node.firstChildElement("info_name").text() == label) desc.removeChild(node);
		node = next;
	}
	QList<QDomElement> parts{desc};
	while (!parts.isEmpty()) {
		auto part = parts.takeLast();
		part.removeAttribute("uuid");
		for (auto child = part.firstChildElement(); !child.isNull(); child = child.nextSiblingElement())
			parts.append(child);
	}
	root.appendChild(desc);
	auto holes = def.firstChildElement("drillingpatterns");
	if (!holes.isNull()) root.appendChild(drawing.importNode(holes, true));
	return drawing.toString(-1);
}

double scaleOf(Element *view)
{
	const QPointF center = view->sceneBoundingRect().center();
	for (auto *surface : PanelLayout::surfaces(view->diagram()))
		if (surface->mapToScene(surface->rect()).containsPoint(center, Qt::OddEvenFill))
			return surface->panelData().mm_per_unit;
	return 0;
}

/// Look up physical thumbnails already catalogued in the embedded collection
/// or placed on a layout. Only a matching article with known dimensions counts.
QList<Artwork> artworkFor(Element *view, const DiagramContext &wanted,
						  const QString &key)
{
	QList<Artwork> result;
	auto *project = view->diagram()->project();
	const double targetScale = scaleOf(view);
	const QString number = value(wanted, key);
	if (number.isEmpty()) return result;
	auto consider = [&](const ElementsLocation &location, const DiagramContext &info, double scale) {
		if (targetScale > 0 && !qFuzzyCompare(targetScale, scale)) return;
		if (!same(value(info, key), number) || !same(value(info, maker), value(wanted, maker))
				|| dimension(info, "width_mm") <= 0 || dimension(info, "height_mm") <= 0)
			return;
		const Artwork candidate{location, info};
		for (const auto &art : std::as_const(result))
			if (geometryKey(art) == geometryKey(candidate)) return;
		result << candidate;
	};
	for (Element *other : matching(project, key, number)) {
		if (other->elementData().m_type == ElementData::Thumbnail) {
			consider(other->location(), catalogInfo(other->elementInformations()), scaleOf(other));
		} else if (schematic(other)) {
			const auto article = other->elementInformations();
			for (Element *view : viewsOf(other, other->actualLabel())) {
				auto info = catalogInfo(view->elementInformations());
				// Older footprints kept the manufacturer's reference only.
				if (!info.contains(pending) && !info.contains(orderNumber)
						&& !value(info, reference).isEmpty()
						&& same(value(info, reference), value(article, reference))
						&& same(value(info, maker), value(article, maker)))
					copyField(info, article, orderNumber);
				consider(view->location(), info, scaleOf(view));
			}
		}
	}
	auto *collection = project->embeddedElementCollection();
	for (const auto &location : collection->elementsLocation()) {
		const auto def = location.xml();
		if (def.attribute("link_type") != QLatin1String("thumbnail")) continue;
		DiagramContext info;
		info.fromXml(def.firstChildElement("elementInformations"), "elementInformation");
		consider(location, info, info.value(drawingScale).toDouble());
		for (auto entry = def.firstChildElement("panel_article"); !entry.isNull();
			 entry = entry.nextSiblingElement("panel_article")) {
			const auto article = storedArticle(entry);
			consider(location, article, article.value(drawingScale).toDouble());
		}
	}
	return result;
}

void tell(QETProject *project, const QString &message)
{
	if (auto *editor = QETApp::diagramEditor(project))
		editor->statusBar()->showMessage(message, 12000);
}

class ChangeDrawing : public QUndoCommand
{
public:
	ChangeDrawing(Element *view, const ElementsLocation &next, QUndoCommand *parent)
		: QUndoCommand(parent), m_view(view), m_old(view->location()), m_new(next) {}
	void redo() override { if (m_view) m_view->setFootprintDrawing(m_new); }
	void undo() override { if (m_view) m_view->setFootprintDrawing(m_old); }
private:
	QPointer<Element> m_view;
	ElementsLocation m_old, m_new;
};

DiagramContext &after(PanelFootprint::Changes &changes, Element *element)
{
	auto it = changes.find(element);
	if (it == changes.end()) {
		const auto info = element->elementInformations();
		it = changes.insert(element, qMakePair(info, info));
	}
	return it.value().second;
}

void updateArtwork(Element *view, const DiagramContext &before, const DiagramContext &article, const QString &key,
				   DiagramContext &next, QUndoCommand *parent)
{
	auto *project = view->diagram()->project();
	const auto candidates = artworkFor(view, article, key);
	if (candidates.size() == 1 && view->canUseFootprintDrawing(candidates.first().location)) {
		const auto &art = candidates.first();
		if (view->location() != art.location) {
			auto original = catalogInfo(view->elementInformations());
			original.addValue(drawingScale, QString::number(scaleOf(view), 'g', 12), false);
			if (!original.contains(pending) && same(value(original, reference), value(before, reference))
					&& same(value(original, maker), value(before, maker)))
				copyField(original, before, orderNumber);
			if (!value(original, reference).isEmpty() || !value(original, orderNumber).isEmpty())
				new RememberArticle(view->location(), original, parent);
			new ChangeDrawing(view, art.location, parent);
		}
		for (const QString &field : {QStringLiteral("width_mm"), QStringLiteral("height_mm")})
			copyField(next, art.info, field);
		next.remove(nominalWidth);
		next.remove(nominalHeight);
		for (const QString &field : {maker, reference, orderNumber})
			copyField(next, article, field);
		next.remove(pending);
		return;
	}
	const QString requested = value(article, maker) + QLatin1Char(' ') + value(article, key);
	next.addValue(pending, requested.trimmed().isEmpty() ? QObject::tr("(empty reference)") : requested.trimmed(), false);
	tell(project, QObject::tr("%1: no unique 2D footprint for %2. The previous drawing was kept.")
				 .arg(view->actualLabel(), requested.trimmed()));
}

bool sizeEdited(const DiagramContext &before, const DiagramContext &after)
{
	for (const auto &key : {QETInformation::ELMT_WIDTH, QETInformation::ELMT_HEIGHT, width, height})
		if (before.value(key) != after.value(key)) return true;
	return false;
}

void resizeFootprint(const DiagramContext &before, const DiagramContext &article,
		const DiagramContext &definition, DiagramContext &info)
{
	auto resize = [&](const QString &editorKey, const QString &field,
					  const QString &nominal) {
		const auto &key = value(article, editorKey).isEmpty() ? field : editorKey;
		if (before.value(key) == article.value(key)) return;
		const double target = dimension(article, key);
		double base = dimension(info, nominal);
		if (!(base > 0)) base = dimension(definition, field);
		if (!(base > 0)) base = dimension(info, field);
		if (!(target > 0 && base > 0) || !qIsFinite(base) || !qIsFinite(target / base))
			return;
		if (qFuzzyCompare(target, base))
			info.remove(nominal);
		else
			info.addValue(nominal, QString::number(base, 'g', 16), false);
		info.addValue(field, article.value(key), info.keyMustShow(field));
	};
	resize(QETInformation::ELMT_WIDTH, width, nominalWidth);
	resize(QETInformation::ELMT_HEIGHT, height, nominalHeight);
}

void moveTextAnchors(Element *view, const DiagramContext &next, QUndoCommand *parent)
{
	const auto from = PanelFootprint::sizeTransform(view->elementInformations());
	const auto to = PanelFootprint::sizeTransform(next);
	if (from == to) return;
	// Move the anchors in local coordinates; keep fonts and group layout.
	const auto change = QTransform::fromScale(to.m11() / from.m11(), to.m22() / from.m22());
	auto move = [&](auto *item) {
		const auto pos = item->pos();
		new QPropertyUndoCommand(item, "pos", pos, change.map(pos), parent);
	};
	for (auto *text : view->dynamicTextItems()) move(text);
	for (auto *group : view->textGroups()) move(group);
}
}

bool PanelFootprint::enabled() { return QSettings().value(setting, false).toBool(); }
void PanelFootprint::setEnabled(bool on) { QSettings().setValue(setting, on); }

bool PanelFootprint::relevant(const DiagramContext &before, const DiagramContext &after)
{
	for (const QString &field : {label, QStringLiteral("formula"), maker, reference, orderNumber})
		if (before.value(field) != after.value(field)) return true;
	return sizeEdited(before, after);
}

QTransform PanelFootprint::sizeTransform(const DiagramContext &info)
{
	auto factor = [&](const QString &field, const QString &nominal) {
		if (!info.contains(nominal)) return 1.0;
		const double base = dimension(info, nominal);
		const double ratio = base > 0 ? dimension(info, field) / base : 1.0;
		return ratio > 0 && qIsFinite(ratio) ? ratio : 1.0;
	};
	return QTransform::fromScale(factor(width, nominalWidth), factor(height, nominalHeight));
}

void PanelFootprint::describeArticle(QDomElement definition, const DiagramContext &article)
{
	if (value(article, reference).isEmpty() && value(article, orderNumber).isEmpty()) return;
	auto entry = definition.ownerDocument().createElement("panel_article");
	for (const auto &key : articleFields) {
		const QString text = value(article, key);
		if (!text.isEmpty()) entry.setAttribute(key, text);
	}
	definition.appendChild(entry);
}

void PanelFootprint::bind(Element *view, Element *source)
{
	if (!view || !source) return;
	auto info = view->elementInformations();
	info.addValue(binding, source->uuid().toString(), false);
	const auto article = source->elementInformations();
	for (const QString &field : {maker, reference, orderNumber})
		copyField(info, article, field);
	view->setElementInformations(info);
}

QList<Element *> PanelFootprint::numberingViews(Element *source)
{
	return source && source->diagram() && schematic(source)
			? viewsOf(source, source->actualLabel()) : QList<Element *>();
}

void PanelFootprint::followNumber(Element *source, const QList<Element *> &views, QUndoCommand *parent)
{
	class FollowLabel : public QUndoCommand {
	public:
		FollowLabel(Element *view, Element *source, QUndoCommand *parent)
			: QUndoCommand(parent), m_view(view), m_old(view->elementInformations()), m_new(m_old)
		{
			m_new.addValue(binding, source->uuid().toString(), false);
			m_new.addValue(label, source->actualLabel(), m_old.keyMustShow(label));
			m_new.addValue(ownerLabel, source->actualLabel(), false);
		}
		void undo() override { if (m_view) m_view->setElementInformations(m_old); }
		void redo() override { if (m_view) m_view->setElementInformations(m_new); }
	private:
		QPointer<Element> m_view;
		DiagramContext m_old, m_new;
	};
	for (Element *view : views)
		if (view->actualLabel() != source->actualLabel()) new FollowLabel(view, source, parent);
}

bool PanelFootprint::prepare(Changes &changes, QUndoCommand *parent)
{
	if (!enabled()) return false;
	bool linked = false;
	const auto requested = changes;
	// Resolve edits from a footprint to its principal electrical symbol first.
	for (auto it = requested.cbegin(); it != requested.cend(); ++it) {
		auto *view = it.key().data();
		if (!view || !view->diagram() || view->elementData().m_type != ElementData::Thumbnail
				|| it.value().first.value(label) == it.value().second.value(label)) continue;
		auto *source = sourceOf(view);
		if (!source) {
			if (!it.value().first.contains(binding) && !oldGeneratedView(view)) continue;
			// A removed device can come back through undo. Keep its UUID
			// and let the requested name apply to this footprint alone.
			const QUuid id(value(it.value().first, binding));
			if (!id.isNull() && view->diagram()->project()->dataBase()
					->placedElementCount(id) == 0) continue;
			copyField(after(changes, view), it.value().first, label);
			tell(view->diagram()->project(), QObject::tr("The schematic device of %1 could not be identified.")
								.arg(value(it.value().first, ownerLabel)));
			linked = true;
			continue;
		}
		auto &edit = after(changes, source);
		if (!value(edit, "formula").isEmpty()) {
			tell(view->diagram()->project(), QObject::tr("%1 follows a numbering formula. "
					 "Change its numbering on the schematic.").arg(source->actualLabel()));
			after(changes, view).addValue(label, source->actualLabel());
		} else if (!requested.contains(source)) {
			edit.addValue(label, it.value().second.value(label), edit.keyMustShow(label));
		}
		linked = true;
	}
	// Take a snapshot before inserting any footprint edits into the map.
	const auto sources = changes;
	for (auto it = sources.cbegin(); it != sources.cend(); ++it) {
		auto *source = it.key().data();
		if (!source || !source->diagram() || !schematic(source)) continue;
		const auto &before = it.value().first;
		const auto &next = it.value().second;
		if (!relevant(before, next)) continue;
		const bool renamed = before.value(label) != next.value(label)
				|| before.value("formula") != next.value("formula");
		QString key;
		if (before.value(orderNumber) != next.value(orderNumber)) key = orderNumber;
		else if (before.value(reference) != next.value(reference)) key = reference;
		else if (before.value(maker) != next.value(maker))
			key = value(next, orderNumber).isEmpty() ? reference : orderNumber;
		QString name = value(next, label);
		if (renamed && !value(next, "formula").isEmpty()) {
			auto numbers = source->sequenceStruct();
			name = autonum::AssignVariables::formulaToLabel(value(next, "formula"),
						numbers, source->diagram(), source);
		}
		for (auto *view : viewsOf(source, value(before, label))) {
			auto &info = after(changes, view);
			info.addValue(binding, source->uuid().toString(), false);
			if (renamed) {
				info.addValue(label, name, info.keyMustShow(label));
				info.addValue(ownerLabel, name, false);
			}
			if (!key.isEmpty()) updateArtwork(view, before, next, key, info, parent);
			if (sizeEdited(before, next) && view->terminals().isEmpty()
					&& (key.isEmpty() || !info.contains(pending))) {
				// For a simultaneous article change, updateArtwork has
				// already supplied the new drawing's nominal dimensions.
				resizeFootprint(before, next, key.isEmpty()
						? view->location().elementInformations() : info, info);
			}
			moveTextAnchors(view, info, parent);
			linked = true;
		}
	}
	return linked;
}
