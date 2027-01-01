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
#include "partplacement.h"

#include "../devicetype/devicetypeplacement.h"
#include "../diagram.h"
#include "../diagramevent/diagrameventaddelement.h"
#include "../qetproject.h"
#include "../shortcutbarsettings.h"
#include "../shortcutmanager.h"
#include "partsearch.h"

#include <QAction>
#include <QCursor>
#include <QMenu>
#include <QObject>
#include <QToolTip>
#include <QUrl>

namespace
{
	const QString Scheme = QStringLiteral("part://");
}

/**
	@param record : a part of the materials lists
	@param project : the project it goes in, whose device types come before
	those of the library; may be null
	@return the symbol which stands for the part: the head of its device
	type, or, without a head, the type's first part with a symbol. Only a
	symbol which is there is given
*/
PartPlacement::Drawing PartPlacement::drawingOf(const MaterialRecord &record,
												QETProject *project)
{
	Drawing drawing;
	const QString number = PartSearch::partNumber(record);
	const QString name = record.value(QStringLiteral("device_type")).trimmed();
	if (name.isEmpty()) {
		//: %1 is a part number
		drawing.reason = QObject::tr("%1 has no device type, which would tell "
									 "the symbol to place.").arg(number);
		return drawing;
	}
	if (project) drawing.type = project->deviceType(name);
	if (drawing.type.isNull()) drawing.type = DeviceTypeLibrary::load(name);
	if (drawing.type.isNull()) {
		//: %1 is a device type's name, %2 a part number
		drawing.reason = QObject::tr("The device type %1 of %2 is not in your "
									 "library.").arg(name, number);
		return drawing;
	}

		//A contact alone never stands for a device which has a head
	const auto &parts = drawing.type.parts;
	QList<int> candidates;
	for (int i = 0 ; i < parts.size() ; ++i)
		if (parts.at(i).role == QLatin1String("master")) candidates << i;
	if (candidates.isEmpty())
		for (int i = 0 ; i < parts.size() ; ++i) candidates << i;

	QString missing;
	for (int i : std::as_const(candidates)) {
		const auto &symbols = parts.at(i).symbols;
		for (int way = 0 ; way < symbols.size() ; ++way) {
			const QString location = symbols.at(way).location;
			if (location.isEmpty()) continue;
			if (DeviceTypePlacement::drawingOf(drawing.type, i, way, project).exist()) {
				drawing.part = i;
				drawing.way = way;
				return drawing;
			}
			if (missing.isEmpty()) missing = location;
		}
	}
	drawing.reason = missing.isEmpty()
			//: %1 is a device type's name, %2 a part number
			? QObject::tr("The device type %1 of %2 has no symbol.").arg(name, number)
			//: %1 is a device type's name, %2 the path of a symbol
			: QObject::tr("The symbol of the device type %1 is not in your "
						  "collections: %2").arg(name, missing);
	return drawing;
}

/**
	@return the icon of the symbol which stands for @p record, a null one
	when it cannot be placed
*/
QIcon PartPlacement::icon(const MaterialRecord &record, QETProject *project)
{
	const Drawing drawing = drawingOf(record, project);
	if (!drawing.isPossible()) return QIcon();
	return DeviceTypePlacement::drawingOf(drawing.type, drawing.part, drawing.way,
										  project).icon();
}

/**
	@return the placing of @p record, for Diagram::setEventInterface();
	nullptr when it cannot be placed, @p reason then says why
*/
DiagramEventAddElement *PartPlacement::begin(const MaterialRecord &record, Diagram *diagram,
											 QPointF pos, QString *reason)
{
	QETProject *project = diagram ? diagram->project() : nullptr;
	if (!project || diagram->isReadOnly()) {
		if (reason) *reason = QObject::tr("This folio cannot be changed.");
		return nullptr;
	}
	const Drawing drawing = drawingOf(record, project);
	if (!drawing.isPossible()) {
		if (reason) *reason = drawing.reason;
		return nullptr;
	}
	ElementsLocation location = DeviceTypePlacement::headSymbolFor(
				project, drawing.type, drawing.part, drawing.way);
	//: %1 is a part number
	const QString unusable = QObject::tr("The symbol of %1 cannot be used.")
			.arg(PartSearch::partNumber(record));
	if (!location.exist()) {
		if (reason) *reason = unusable;
		return nullptr;
	}
	auto *event = new DiagramEventAddElement(location, diagram, pos);
	if (!event->isRunning()) {
		delete event;
		if (reason) *reason = unusable;
		return nullptr;
	}
	event->setPart(record);
	return event;
}

const MaterialListData &PartPlacement::parts()
{
	static QString stamp;
	static MaterialListData data;
	QString path = MaterialList::configuredPath();
	if (path.isEmpty()) path = MaterialList::defaultPath();
	const QString now = MaterialList::filesStamp(path);
	if (now != stamp) {
		data = MaterialListData();
		MaterialList::loadAll(path, &data);
		stamp = now;
	}
	return data;
}

QString PartPlacement::idOf(const MaterialRecord &record)
{
	const QString number = PartSearch::partNumber(record).trimmed();
	if (number.isEmpty()) return QString();
	const QString maker = record.value(QStringLiteral("manufacturer")).trimmed();
	QString id = Scheme + QString::fromLatin1(QUrl::toPercentEncoding(maker)) + QLatin1Char('/')
			+ QString::fromLatin1(QUrl::toPercentEncoding(number));
		//A duplicated part keeps its order number: its article tells it apart
	const QString article = record.value(QStringLiteral("designation")).trimmed();
	if (!article.isEmpty() && article != number)
		id += QLatin1Char('/') + QString::fromLatin1(QUrl::toPercentEncoding(article));
	return id;
}

/**
	@return the part @p id names (idOf()), an empty record when the lists in
	use no longer have it
*/
MaterialRecord PartPlacement::recordOf(const QString &id)
{
	if (!id.startsWith(Scheme)) return MaterialRecord();
	for (const MaterialRecord &record : parts().records)
		if (idOf(record).compare(id, Qt::CaseInsensitive) == 0) return record;
		//Its article was changed since: the number still names it
	const auto named = [](const QString &name) {return name.section(QLatin1Char('/'), 0, 3);};
	for (const MaterialRecord &record : parts().records)
		if (named(idOf(record)).compare(named(id), Qt::CaseInsensitive) == 0) return record;
	return MaterialRecord();
}

/// @return the part number in @p id
QString PartPlacement::numberOf(const QString &id)
{
	return QUrl::fromPercentEncoding(id.section(QLatin1Char('/'), 3, 3).toLatin1());
}

/// @return the number of @p record, then its description and manufacturer
QString PartPlacement::tip(const MaterialRecord &record)
{
	QStringList lines{PartSearch::partNumber(record)};
	for (const QString &key : {QStringLiteral("description"), QStringLiteral("manufacturer")}) {
		const QString text = record.value(key).trimmed();
		if (!text.isEmpty()) lines << text;
	}
	return lines.join(QLatin1Char('\n'));
}

/**
	Add to @p menu the entry putting @p record on the shortcut bar, or taking
	it off when it is there. Greyed out, with the reason, for a part which
	cannot be placed.
*/
QAction *PartPlacement::addPinAction(QMenu *menu, const MaterialRecord &record)
{
	const QString id = idOf(record);
	const bool pinned = !id.isEmpty() && ShortcutBarSettings::isPinned(id);
	QAction *action = menu->addAction(pinned ? QObject::tr("Remove from shortcut bar")
											 : QObject::tr("Add to shortcut bar"));
	if (!pinned) {
		const QString reason = id.isEmpty() ? QObject::tr("This part has no number.")
											: drawingOf(record).reason;
		if (!reason.isEmpty()) {
			action->setEnabled(false);
			action->setToolTip(reason);
			menu->setToolTipsVisible(true);
			return action;
		}
	}
	const QString number = PartSearch::partNumber(record);
	QObject::connect(action, &QAction::triggered, menu, [id, number, pinned]() {
		ShortcutBarSettings::setPinned(id, !pinned);
		if (pinned) return;
		const QAction *bar = ShortcutManager::instance().action(
				QStringLiteral("diagrameditor.show_shortcut_bar"), nullptr);
		const QString key = bar ? bar->shortcut().toString(QKeySequence::NativeText) : QString();
		QToolTip::showText(QCursor::pos(), key.isEmpty()
			//: %1 is a part number
			? QObject::tr("%1 is on the shortcut bar.").arg(number)
			//: %1 is a part number, %2 a key
			: QObject::tr("%1 is on the shortcut bar: press %2 on the drawing.").arg(number, key));
	});
	return action;
}
