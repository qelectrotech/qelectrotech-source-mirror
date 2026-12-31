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
// SPDX-License-Identifier: GPL-2.0-or-later
#include "checksettings.h"

#include "../diagramcontext.h"
#include "../qet.h"
#include "../qetapp.h"
#include "../qetgraphicsitem/conductor.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/qetshapeitem.h"
#include "../qetproject.h"
#include "../utils/qetsettings.h"
#include "titleblockcheck.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace {
		/// Every property of the checks starts so
	const QString key_prefix = QStringLiteral("check_");
		/// The ids of the checks switched off, comma separated
	const QString rules_off_key = QStringLiteral("check_rules_off");
		/// The checks switched on that are off by default: those off unless
		/// the project is drawn to scale (ProjectCheck::onlyForScale()) and
		/// those off in every project (ProjectCheck::offByDefault()), comma
		/// separated
	const QString rules_on_key = QStringLiteral("check_rules_on");
		/// The accepted findings: a JSON object, findingId() to note
	const QString accepted_key = QStringLiteral("check_accepted");

	QString text(bool value)
	{
		return value ? QStringLiteral("true") : QStringLiteral("false");
	}
}

QList<CheckSettings::Option> CheckSettings::options()
{
	return {Option::DuplicatesCaseSensitive, Option::DuplicatesByDesignation,
			Option::DuplicatesSignalsByPlant, Option::UnwiredSkipWirelessFolios,
			Option::UnwiredSkipStripTerminals, Option::UnwiredSkipContacts,
			Option::PartNumberSkipContacts, Option::PartNumberOrArticle};
}

QString CheckSettings::key(Option option)
{
	switch (option) {
		case Option::DuplicatesCaseSensitive:
			return key_prefix + QStringLiteral("duplicates_case_sensitive");
		case Option::DuplicatesByDesignation:
			return key_prefix + QStringLiteral("duplicates_by_designation");
		case Option::DuplicatesSignalsByPlant:
			return key_prefix + QStringLiteral("duplicates_signals_by_plant");
		case Option::UnwiredSkipWirelessFolios:
			return key_prefix + QStringLiteral("unwired_skip_wireless_folios");
		case Option::UnwiredSkipStripTerminals:
			return key_prefix + QStringLiteral("unwired_skip_strip_terminals");
		case Option::UnwiredSkipContacts:
			return key_prefix + QStringLiteral("unwired_skip_contacts");
		case Option::PartNumberSkipContacts:
			return key_prefix + QStringLiteral("part_number_skip_contacts");
		case Option::PartNumberOrArticle:
			return key_prefix + QStringLiteral("part_number_or_article");
	}
	return QString();
}

bool CheckSettings::isCheckKey(const QString &key)
{
	if (!key.startsWith(key_prefix)) return false;
	if (key == rules_off_key || key == rules_on_key || key == accepted_key) return true;
	if (key == TitleBlockCheck::key(TitleBlockCheck::Fields::Filled)
		|| key == TitleBlockCheck::key(TitleBlockCheck::Fields::Same)) return true;
	for (Option option : options())
		if (key == CheckSettings::key(option)) return true;
	return false;
}

bool CheckSettings::applicationValue(Option option)
{
	switch (option) {
		case Option::DuplicatesCaseSensitive: return QetSettings::duplicateLabelsCaseSensitive();
		case Option::DuplicatesByDesignation: return QetSettings::duplicateLabelsByDesignation();
		case Option::DuplicatesSignalsByPlant: return QetSettings::duplicateLabelsSignalsByPlant();
		case Option::UnwiredSkipWirelessFolios: return QetSettings::unwiredSymbolsSkipWirelessFolios();
		case Option::UnwiredSkipStripTerminals: return QetSettings::unwiredSymbolsSkipStripTerminals();
		case Option::UnwiredSkipContacts: return QetSettings::unwiredSymbolsSkipContacts();
		case Option::PartNumberSkipContacts: return QetSettings::partNumberSkipContacts();
		case Option::PartNumberOrArticle: return QetSettings::partNumberOrArticle();
	}
	return false;
}

void CheckSettings::setApplicationValue(Option option, bool value)
{
	switch (option) {
		case Option::DuplicatesCaseSensitive: QetSettings::setDuplicateLabelsCaseSensitive(value); break;
		case Option::DuplicatesByDesignation: QetSettings::setDuplicateLabelsByDesignation(value); break;
		case Option::DuplicatesSignalsByPlant: QetSettings::setDuplicateLabelsSignalsByPlant(value); break;
		case Option::UnwiredSkipWirelessFolios: QetSettings::setUnwiredSymbolsSkipWirelessFolios(value); break;
		case Option::UnwiredSkipStripTerminals: QetSettings::setUnwiredSymbolsSkipStripTerminals(value); break;
		case Option::UnwiredSkipContacts: QetSettings::setUnwiredSymbolsSkipContacts(value); break;
		case Option::PartNumberSkipContacts: QetSettings::setPartNumberSkipContacts(value); break;
		case Option::PartNumberOrArticle: QetSettings::setPartNumberOrArticle(value); break;
	}
}

/**
	@brief CheckSettings::hasOwnOptions
	A project which stores any option has its own: one whose file was
	edited by hand to keep only some takes the application's for the
	others.
*/
bool CheckSettings::hasOwnOptions(QETProject *project)
{
	if (!project) return false;
	const DiagramContext properties = project->projectProperties();
	for (Option option : options())
		if (properties.contains(key(option))) return true;
	return false;
}

bool CheckSettings::value(QETProject *project, Option option)
{
	if (project) {
		const DiagramContext properties = project->projectProperties();
		if (properties.contains(key(option)))
			return QET::infoFlagIsTrue(properties.value(key(option)).toString());
	}
	return applicationValue(option);
}

void CheckSettings::setValue(QETProject *project, Option option, bool value)
{
	if (!hasOwnOptions(project)) {
		setApplicationValue(option, value);
			//It goes for every project without options of its own
		auto projects = QETApp::registeredProjects().values();
		if (project && !projects.contains(project)) projects << project;
		for (QETProject *one : std::as_const(projects))
			if (!hasOwnOptions(one)) emit one->settingsChanged();
		return;
	}
	if (project->isReadOnly()) return;
	DiagramContext properties = project->projectProperties();
	if (properties.value(key(option)).toString() == text(value)) return;
	properties.addValue(key(option), text(value));
	project->setUnshownProjectProperties(properties);
	project->setModified(true);
}

DiagramContext CheckSettings::withOptions(DiagramContext properties,
										  const QHash<Option, bool> &own)
{
	for (Option option : options()) {
		if (own.isEmpty())
			properties.remove(key(option));
		else
			properties.addValue(key(option), text(own.value(option)));
	}
	return properties;
}

namespace {
	QStringList ids(const DiagramContext &properties, const QString &key)
	{
		return properties.value(key).toString()
				.split(QLatin1Char(','), Qt::SkipEmptyParts);
	}

	QETProject::Scale scaleOf(const DiagramContext &properties)
	{
		return QETProject::scaleFromName(
			properties.value(QETProject::drawingScaleKey()).toString());
	}

	QString uuidId(const char *prefix, const QUuid &uuid)
	{
		return QLatin1String(prefix) + uuid.toString(QUuid::WithoutBraces);
	}

	void setProperties(QETProject *project, const DiagramContext &properties)
	{
		if (project->isReadOnly() || project->projectProperties() == properties) return;
		project->setUnshownProjectProperties(properties);
		project->setModified(true);
	}
}

bool CheckSettings::ruleDefaultOn(const DiagramContext &properties, ProjectCheck::Kind kind)
{
	if (ProjectCheck::offByDefault(kind)) return false;
	return !ProjectCheck::onlyForScale(kind) || scaleOf(properties) == QETProject::Scale::Mm;
}

bool CheckSettings::ruleEnabled(const DiagramContext &properties, ProjectCheck::Kind kind)
{
	const QString id = ProjectCheck::id(kind);
	if (ids(properties, rules_off_key).contains(id)) return false;
	return ruleDefaultOn(properties, kind) || ids(properties, rules_on_key).contains(id);
}

bool CheckSettings::ruleEnabled(QETProject *project, ProjectCheck::Kind kind)
{
	return ruleEnabled(project ? project->projectProperties() : DiagramContext(), kind);
}

void CheckSettings::setRuleEnabled(QETProject *project, ProjectCheck::Kind kind, bool enabled)
{
	if (!project) return;
	QList<ProjectCheck::Kind> off;
	for (ProjectCheck::Kind other : ProjectCheck::kinds())
		if (other != kind && !ruleEnabled(project, other)) off << other;
	if (!enabled) off << kind;
	setProperties(project, withRulesOff(project->projectProperties(), off));
}

DiagramContext CheckSettings::withRulesOff(DiagramContext properties,
										   const QList<ProjectCheck::Kind> &off)
{
		// Only what differs from the default is stored: a check that is
		// off by default and stays off adds nothing to the file. The ids
		// of checks this QElectroTech does not know are kept.
	const QStringList stored_off = ids(properties, rules_off_key);
	const QStringList stored_on = ids(properties, rules_on_key);
	QStringList off_ids, on_ids;
	for (const QString &id : stored_off) {
		ProjectCheck::Kind kind;
		if (!ProjectCheck::kindFromId(id, &kind)) off_ids << id;
	}
	for (const QString &id : stored_on) {
		ProjectCheck::Kind kind;
		if (!ProjectCheck::kindFromId(id, &kind)) on_ids << id;
	}
	for (ProjectCheck::Kind kind : ProjectCheck::kinds()) {
		const bool enabled = !off.contains(kind);
			// The default of a check of the millimetre scale changes with
			// the scale: a choice already stored for it stays while it
			// holds, so a check switched off in millimetres is still off
			// after a visit to pixels. So does that of the folio numbers,
			// with the setting
		const QString id = ProjectCheck::id(kind);
		const bool kept = (ProjectCheck::onlyForScale(kind)
						   || kind == ProjectCheck::Kind::FolioNumbers)
				&& (enabled ? stored_on : stored_off).contains(id);
		if (enabled == ruleDefaultOn(properties, kind) && !kept) continue;
		(enabled ? on_ids : off_ids) << id;
	}
	for (const auto &[key, list] : {std::make_pair(rules_off_key, &off_ids),
									std::make_pair(rules_on_key, &on_ids)}) {
		list->removeDuplicates();
		list->sort();
		if (list->isEmpty())
			properties.remove(key);
		else
			properties.addValue(key, list->join(QLatin1Char(',')));
	}
	return properties;
}

DiagramContext CheckSettings::withPanelState(DiagramContext properties,
											 const DiagramContext &from)
{
	for (const QString &key : {rules_off_key, rules_on_key, accepted_key}) {
		properties.remove(key);
		if (from.contains(key)) properties.addValue(key, from.value(key));
	}
	return properties;
}

	/// The lasting ids of what is at @p place
QStringList CheckSettings::placeParts(const ProjectCheck::Place &place)
{
		// A wire's uuid lasts: one an older file does not give is worked
		// out from its two ends (QETProject::derivedItemUuid())
	QStringList parts;
	if (auto *element = qobject_cast<Element *>(place.item.data()))
		parts << uuidId("e:", element->uuid());
	else if (auto *conductor = qobject_cast<Conductor *>(place.item.data()))
		parts << uuidId("w:", conductor->uuid());
	else if (auto *shape = qobject_cast<QetShapeItem *>(place.item.data()))
		parts << uuidId("s:", shape->uuid());
	if (!place.element.isNull())
		parts << uuidId("e:", place.element);
	for (const QUuid &wire : place.wires)
		parts << uuidId("w:", wire);
	return parts;
}

QStringList CheckSettings::findingParts(const ProjectCheck::Finding &finding)
{
	QStringList parts = finding.ids;
	if (!finding.one_of.isEmpty())
		parts << uuidId("w:", finding.one_of.first());
	for (const ProjectCheck::Place &place : finding.ids_only
			? QList<ProjectCheck::Place>() : finding.places)
		parts << placeParts(place);
	parts.removeDuplicates();
	parts.sort();
	if (parts.isEmpty()) parts << QStringLiteral("text:") + finding.text;
	return parts;
}

namespace {
		/// @p finding as one finding for each of its places
	QList<ProjectCheck::Finding> placeByPlace(const ProjectCheck::Finding &finding)
	{
		QList<ProjectCheck::Finding> each;
		for (const ProjectCheck::Place &place : finding.places) {
			each << finding;
			each.last().places = {place};
		}
		return each;
	}
}

QString CheckSettings::findingId(ProjectCheck::Kind kind, const ProjectCheck::Finding &finding)
{
		// Its places are accepted together or not at all: any one tells, the
		// first by id, as their order may change when the file is read again
	if (finding.each_place && finding.places.size() > 1) {
		QStringList ids;
		for (const ProjectCheck::Finding &one : placeByPlace(finding))
			ids << findingId(kind, one);
		return *std::min_element(ids.cbegin(), ids.cend());
	}
	const QByteArray what = findingParts(finding).join(QLatin1Char(' ')).toUtf8();
		// A potential may have hundreds of wires: the id stays short
	return ProjectCheck::id(kind) + QLatin1Char(':')
			+ QString::fromLatin1(QCryptographicHash::hash(what, QCryptographicHash::Sha1).toHex());
}

QString CheckSettings::findingId(ProjectCheck::Kind kind,
								 const ProjectCheck::Finding &finding,
								 const QHash<QString, QString> &accepted)
{
	if (!accepted.isEmpty()) {
		ProjectCheck::Finding by = finding;
		for (const QUuid &wire : finding.one_of) {
			by.one_of = {wire};
			const QString id = findingId(kind, by);
			if (accepted.contains(id)) return id;
		}
	}
	return findingId(kind, finding);
}

QHash<QString, QString> CheckSettings::acceptedFindings(QETProject *project)
{
	QHash<QString, QString> accepted;
	if (!project) return accepted;
	const QJsonObject object = QJsonDocument::fromJson(
		project->projectProperties().value(accepted_key).toString().toUtf8()).object();
	for (auto it = object.constBegin() ; it != object.constEnd() ; ++it)
		accepted.insert(it.key(), it.value().toString());
	return accepted;
}

namespace {
	void setAccepted(QETProject *project, const QHash<QString, QString> &accepted)
	{
		DiagramContext properties = project->projectProperties();
		if (accepted.isEmpty())
			properties.remove(accepted_key);
		else {
			QJsonObject object;
			for (auto it = accepted.cbegin() ; it != accepted.cend() ; ++it)
				object.insert(it.key(), it.value());
				// Keys sorted: the same findings save the same bytes
			properties.addValue(accepted_key, QString::fromUtf8(
				QJsonDocument(object).toJson(QJsonDocument::Compact)));
		}
		setProperties(project, properties);
	}
}

void CheckSettings::acceptFinding(QETProject *project, const QString &id, const QString &note)
{
	if (!project || id.isEmpty()) return;
	auto accepted = acceptedFindings(project);
	accepted.insert(id, note);
	setAccepted(project, accepted);
}

void CheckSettings::acceptFinding(QETProject *project,
								  ProjectCheck::Kind kind,
								  const ProjectCheck::Finding &finding,
								  const QString &note)
{
	if (!project) return;
	auto accepted = acceptedFindings(project);
	if (finding.each_place)
		for (const ProjectCheck::Finding &one : placeByPlace(finding))
			accepted.insert(findingId(kind, one), note);
	else
		accepted.insert(findingId(kind, finding, accepted), note);
	setAccepted(project, accepted);
}

void CheckSettings::unacceptFinding(QETProject *project, const QString &id)
{
	if (!project) return;
	auto accepted = acceptedFindings(project);
	if (accepted.remove(id)) setAccepted(project, accepted);
}

void CheckSettings::unacceptFinding(QETProject *project,
									ProjectCheck::Kind kind,
									const ProjectCheck::Finding &finding)
{
	if (!project) return;
	auto accepted = acceptedFindings(project);
	const auto before = accepted.size();
	if (finding.each_place)
		for (const ProjectCheck::Finding &one : placeByPlace(finding))
			accepted.remove(findingId(kind, one));
	while (accepted.remove(findingId(kind, finding, accepted))) {}
	if (accepted.size() != before) setAccepted(project, accepted);
}
