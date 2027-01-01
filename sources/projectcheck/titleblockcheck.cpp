// SPDX-License-Identifier: GPL-2.0-or-later
#include "titleblockcheck.h"

#include "../diagram.h"
#include "../diagramcontent.h"
#include "../diagramcontext.h"
#include "../qetinformation.h"
#include "../qetproject.h"
#include "../titleblocktemplate.h"

#include <QHash>
#include <QMap>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace {
		/// The fields QElectroTech fills in, or that are rightly empty on
		/// the first or the last folio or before the first save
	const QSet<QString> &ownFields()
	{
		static const QSet<QString> own {
			QStringLiteral("folio-id"), QStringLiteral("folio-total"),
			QStringLiteral("folio_designation"), QStringLiteral("auto_page_num"),
			QStringLiteral("previous-folio-num"), QStringLiteral("next-folio-num"),
			QStringLiteral("projectpath"), QStringLiteral("projectfilename"),
			QStringLiteral("saveddate"), QStringLiteral("saveddate-eu"),
			QStringLiteral("saveddate-us"), QStringLiteral("savedtime"),
			QStringLiteral("savedfilename"), QStringLiteral("savedfilepath")};
		return own;
	}

		/// The fields the title block of @p diagram shows, none when it
		/// has no title block to see
	QStringList shownBy(Diagram *diagram)
	{
		QStringList shown;
		BorderTitleBlock &block = diagram->border_and_titleblock;
		if (!block.titleBlockIsDisplayed()) return shown;
		const TitleBlockTemplate *model = block.titleBlockTemplate();
		if (!model) return shown;
		const DiagramContext values = block.titleblockInformation();
		const QStringList keys = values.keys();
		const QStringList braced = model->listOfVariables(true);
		for (const QString &name : model->listOfVariables()) {
			if (ownFields().contains(name)) continue;
				// A bare "%name2" may be drawn as the field "name" and a
				// 2: not a field of that name left empty. "%{name2}" is
				// that field and no other
			if (!values.contains(name) && !braced.contains(name)
				&& std::any_of(keys.cbegin(), keys.cend(), [&name](const QString &key) {
						return !key.isEmpty() && name.startsWith(key);
					}))
				continue;
			shown << name;
		}
		return shown;
	}

	QString valueOf(Diagram *diagram, const QString &field)
	{
		return diagram->border_and_titleblock.titleblockInformation()
				.value(field).toString().simplified();
	}

		/// The folio itself: its number and title, shown when opened
	ProjectCheck::Place folioPlace(QETProject *project, Diagram *diagram,
								   const QString &text)
	{
		QString folio = diagram->border_and_titleblock.finalfolio().trimmed();
		if (folio.isEmpty())
			folio = QString::number(project->folioIndex(diagram) + 1);
		ProjectCheck::Place place;
		place.text = text;
		place.folio = QStringLiteral("%1 — %2").arg(folio, diagram->title());
		place.diagram = diagram->uuid();
		return place;
	}
}

QStringList TitleBlockCheck::shownFields(QETProject *project)
{
	QStringList shown;
	if (!project) return shown;
	for (Diagram *diagram : project->folios())
		shown << shownBy(diagram);
	shown.removeDuplicates();
	return shown;
}

QString TitleBlockCheck::fieldName(const QString &field)
{
	const QString name = QETInformation::translatedInfoKey(field);
	return name.isEmpty() ? field : name;
}

bool TitleBlockCheck::isRevisionField(const QString &field)
{
	static const QRegularExpression names(QStringLiteral(
			"^(?:[a-z]-(?:date|dessine|modif|verifie)|\\d+-(?:rev\\d+|rev-construct|desc-rev|(?:des|date|init)r\\d+))$"));
	return names.match(field).hasMatch();
}

QString TitleBlockCheck::noField()
{
	return QStringLiteral("(none)");
}

QString TitleBlockCheck::key(Fields which)
{
	return which == Fields::Filled ? QStringLiteral("check_title_fields_filled")
								   : QStringLiteral("check_title_fields_same");
}

QStringList TitleBlockCheck::defaultFields(Fields which)
{
	if (which == Fields::Filled) return QStringList();
	return {QETInformation::DIA_AUTHOR};
}

QStringList TitleBlockCheck::fields(const DiagramContext &properties, Fields which)
{
	const QStringList stored = properties.value(key(which)).toString()
			.split(QLatin1Char(','), Qt::SkipEmptyParts);
	return stored.isEmpty() ? defaultFields(which) : stored;
}

DiagramContext TitleBlockCheck::withFields(DiagramContext properties, Fields which,
										   const QStringList &fields)
{
	QStringList stored = fields, by_default = defaultFields(which);
	stored.removeDuplicates();
	stored.sort();
	by_default.sort();
	if (stored.isEmpty() || stored == by_default)
		properties.remove(key(which));
	else
		properties.addValue(key(which), stored.join(QLatin1Char(',')));
	return properties;
}

void TitleBlockCheck::setFields(QETProject *project, Fields which,
								const QStringList &fields)
{
	if (!project || project->isReadOnly()) return;
	const DiagramContext properties = withFields(project->projectProperties(), which, fields);
	if (project->projectProperties() == properties) return;
	project->setUnshownProjectProperties(properties);
	project->setModified(true);
}

ProjectCheck::Result TitleBlockCheck::emptyFields(QETProject *project)
{
	ProjectCheck::Result result;
	result.kind = ProjectCheck::Kind::TitleFieldsEmpty;
	const QStringList chosen = fields(project->projectProperties(), Fields::Filled);
	QStringList order;
	QHash<QString, QList<Diagram *>> empty;
	for (Diagram *diagram : project->folios())
		for (const QString &field : shownBy(diagram)) {
			if (chosen.isEmpty() ? isRevisionField(field) : !chosen.contains(field)) continue;
			if (!valueOf(diagram, field).isEmpty()) continue;
			if (!empty.contains(field)) order << field;
			empty[field] << diagram;
		}
	for (const QString &field : std::as_const(order)) {
		ProjectCheck::Finding finding;
		//: %1 is a field of the title block, such as Author
		finding.text = ProjectCheck::tr("Title block: %1 is empty").arg(fieldName(field));
			// The field alone: accepted once, a field may stay empty on
			// every folio, those still to come too
		finding.ids << QStringLiteral("field:") + field;
		const auto folios = empty.value(field);
		for (Diagram *diagram : folios)
			finding.places << folioPlace(project, diagram, ProjectCheck::tr("Empty"));
		result.findings << finding;
	}
	return result;
}

ProjectCheck::Result TitleBlockCheck::differentFields(QETProject *project)
{
	ProjectCheck::Result result;
	result.kind = ProjectCheck::Kind::TitleFieldsDiffer;
	const QStringList chosen = fields(project->projectProperties(), Fields::Same);
	for (const QString &field : chosen) {
		QStringList order;
		QHash<QString, QList<Diagram *>> folios;
		for (Diagram *diagram : project->folios()) {
			if (!shownBy(diagram).contains(field)) continue;
			const QString value = valueOf(diagram, field);
			if (value.isEmpty()) continue;
			if (!folios.contains(value)) order << value;
			folios[value] << diagram;
		}
		if (order.size() < 2) continue;
			// The most frequent first, the first met when as frequent
		std::stable_sort(order.begin(), order.end(),
						 [&folios](const QString &a, const QString &b) {
			return folios.value(a).size() > folios.value(b).size();
		});
		ProjectCheck::Finding finding;
		QStringList counted, sorted = order;
		for (const QString &value : std::as_const(order))
			//: %1 is what a title block field says, %n on how many folios
			counted << ProjectCheck::tr("%1 (%n folio(s))", nullptr,
										int(folios.value(value).size())).arg(value);
		//: %1 is a field of the title block, such as Author, %2 what it says
		finding.text = ProjectCheck::tr("Title block: %1 is not the same on every folio: %2")
				.arg(fieldName(field), counted.join(QStringLiteral(", ")));
			// The field and what it says, not how often: one more value is
			// something new
		sorted.sort();
		finding.ids << QStringLiteral("field:") + field;
		for (const QString &value : std::as_const(sorted))
			finding.ids << QStringLiteral("value:") + value;
		for (const QString &value : order.mid(1)) {
			const auto with_value = folios.value(value);
			for (Diagram *diagram : with_value)
				finding.places << folioPlace(project, diagram, value);
		}
		result.findings << finding;
	}
	return result;
}

ProjectCheck::Result TitleBlockCheck::emptyFolios(QETProject *project)
{
	ProjectCheck::Result result;
	result.kind = ProjectCheck::Kind::EmptyFolios;
	for (Diagram *diagram : project->diagrams()) {
		if (DiagramContent(diagram, false).count()) continue;
		ProjectCheck::Finding finding;
		const QString title = diagram->title().simplified();
		//: %1 is the title of a folio
		finding.text = title.isEmpty() ? ProjectCheck::tr("Nothing is drawn on this folio")
									   : ProjectCheck::tr("Nothing is drawn on this folio: %1").arg(title);
		finding.ids << QStringLiteral("folio:") + diagram->uuid().toString(QUuid::WithoutBraces);
		finding.places << folioPlace(project, diagram, title);
		result.findings << finding;
	}
	return result;
}

ProjectCheck::Result TitleBlockCheck::sameNumbers(QETProject *project)
{
	ProjectCheck::Result result;
	result.kind = ProjectCheck::Kind::FolioNumbers;
		// By plant and number, in the order they are met
	QList<QPair<QString, QString>> order;
	QHash<QPair<QString, QString>, QList<Diagram *>> folios;
	for (Diagram *diagram : project->diagrams()) {
		const BorderTitleBlock &block = diagram->border_and_titleblock;
		const QString number = block.finalfolio().trimmed();
		if (number.isEmpty()) continue;
		const auto key = qMakePair(block.plant().trimmed(), number);
		if (!folios.contains(key)) order << key;
		folios[key] << diagram;
	}
	for (const auto &key : std::as_const(order)) {
		const auto same = folios.value(key);
		if (same.size() < 2) continue;
		ProjectCheck::Finding finding;
		finding.text = key.first.isEmpty()
				//: %1 is the number of a folio
				? ProjectCheck::tr("%n folio(s) have the number %1", nullptr,
								   int(same.size())).arg(key.second)
				//: %1 is the number of a folio, %2 its plant
				: ProjectCheck::tr("%n folio(s) of the plant %2 have the number %1",
								   nullptr, int(same.size()))
						.arg(key.second, key.first);
		finding.count = int(same.size());
			//Not the text, which counts them: one folio less is not news
		finding.what << QStringLiteral("number:") + key.second;
		finding.ids << QStringLiteral("plant:") + key.first
					<< QStringLiteral("number:") + key.second;
		for (Diagram *diagram : same) {
			finding.ids << QStringLiteral("folio:")
					+ diagram->uuid().toString(QUuid::WithoutBraces);
			finding.places << folioPlace(project, diagram, key.second);
		}
		result.findings << finding;
	}
	return result;
}
