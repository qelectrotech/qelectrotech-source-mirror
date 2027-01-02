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
#include "copiedids.h"

#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/terminalstripautoimport.h"
#include "autoNum/wirenumberpattern.h"
#include "diagram.h"
#include "diagramcommands.h"
#include "diagramevent/macrolabels.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/structureboxitem.h"
#include "qetinformation.h"
#include "qetproject.h"
#include "utils/qetsettings.h"
#include "utils/qetutils.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>

#include <algorithm>

namespace
{
	QString labelOf(const Element *element)
	{
		return element->elementInformations()
				.value(QETInformation::ELMT_LABEL).toString().trimmed();
	}

		/// Without the sign before it: "-K9" comes before "K10"
	QString sortKey(const Element *element)
	{
		const QString label = labelOf(element);
		return label.startsWith(QLatin1Char('-')) ? label.mid(1) : label;
	}

		/// A label worked out from where the symbol is (%F, %l...) is
		/// right on the copy by itself
	bool followsItsPlace(const Element *element)
	{
		const QString formula = element->elementInformations()
				.value(QETInformation::ELMT_FORMULA).toString();
		return formula.contains(QLatin1Char('%'))
				&& !formula.contains(QLatin1String("%seq"))
				&& !element->isFreezeLabel();
	}

		/// Without a number; "_" is what a new wire carries
	bool isBare(const Conductor *wire)
	{
		const QString text = wire->properties().text.trimmed();
		return text.isEmpty() || text == QLatin1String("_");
	}

	void numberWires(Diagram *folio, QList<Conductor *> wires)
	{
		const auto pattern = WireNumberPattern::settings(folio->project());
		if (!pattern.active) return;
			//A pipe or a signal line has a designation, no number
		wires.removeIf([](const Conductor *wire) {
			return wire->medium() != TerminalData::Electrical;
		});
		if (wires.isEmpty()) return;
		for (Conductor *wire : wires) {
			ConductorProperties properties = wire->properties();
			properties.text.clear();
			properties.m_formula.clear();
			wire->setProperties(properties);
		}
			//Freezing keeps a number on its wire, not on the copy of it
		QList<Conductor *> frozen;
		for (Conductor *wire : std::as_const(wires)) {
			if (!wire->isFreezeLabel()) continue;
			frozen << wire;
			wire->setFreezeLabel(false);
		}
			//Nor do the wires of its net which keep their text, a name or
			//none: those alone go without the number
		QHash<Conductor *, ConductorProperties> kept;
		for (Conductor *wire : std::as_const(wires)) {
			for (Conductor *other : wire->relatedPotentialConductors(true)) {
				if (other->diagram() != folio || kept.contains(other)
					|| wires.contains(other)) continue;
				kept.insert(other, other->properties());
				ConductorProperties properties = other->properties();
				properties.text.clear();
				properties.m_formula.clear();
				other->setProperties(properties);
				if (!other->isFreezeLabel()) continue;
				frozen << other;
				other->setFreezeLabel(false);
			}
		}
		const auto plan = WireNumberPattern::plan(folio->project(), pattern, wires);
		for (auto it = kept.cbegin() ; it != kept.cend() ; ++it)
			it.key()->setProperties(it.value());
		for (Conductor *wire : std::as_const(frozen)) wire->setFreezeLabel(true);
		for (const auto &change : plan.changes) {
			for (Conductor *wire : change.wires) {
				if (kept.contains(wire)) continue;
				ConductorProperties properties = wire->properties();
				properties.text = change.new_text;
				properties.m_formula.clear();
				wire->setProperties(properties);
			}
		}
	}
}

QSet<Conductor *> CopiedIds::keptWires(QETProject *project, const QList<Conductor *> &wires)
{
	QSet<Conductor *> kept;
	const auto pattern = WireNumberPattern::settings(project);
	if (!QetSettings::copiesGetNextIds() || !pattern.active) return kept;
		//The number of another project, or of an earlier pattern: no name has
		//digits alone, but 0
	static const QRegularExpression foreign(QStringLiteral("^(?!0$)\\d+([./:-]\\d+)*$"));
	const auto given = WireNumberPattern::givenTexts(project, pattern);
	const auto isNumber = [&given](const Conductor *wire) {
		const QString text = wire->properties().text.trimmed();
		return !isBare(wire) && (given(text) || foreign.match(text).hasMatch());
	};
	for (Conductor *wire : wires) {
		if (wire->medium() != TerminalData::Electrical || isNumber(wire)) continue;
			//A name, or frozen without a number: it is to have none
		bool stays = !isBare(wire) || wire->isFreezeLabel();
			//Nor is any wire of a net which has such a one and no number
		if (!stays) {
			const auto net = wire->relatedPotentialConductors(true);
			stays = std::none_of(net.cbegin(), net.cend(), isNumber)
					&& std::any_of(net.cbegin(), net.cend(), [](const Conductor *other) {
				return !isBare(other) || other->isFreezeLabel();
			});
		}
		if (stays) kept << wire;
	}
	return kept;
}

bool CopiedIds::keepsInformation(const Element *element)
{
	if (!QetSettings::copiesGetNextIds()) return false;
	const QString label = labelOf(element);
	return (element->linkType() & (Element::Master | Element::Simple | Element::Terminale))
			&& element->elementData().m_type != ElementData::Thumbnail
			&& !label.isEmpty() && label != QLatin1String("_");
}

/**
	@brief CopiedIds::renumber
	@param folio : where the copies are
	@param copies : those which kept their information (keepsInformation()),
	with their own uuids
	@param wires : the copied wires, without those of keptWires()
	@param parent : gets the command, not done yet, which puts the terminals
	in their strips (QetSettings::terminalsJoinStripOfLabel()); the IDs are
	given at once, as the copies have never had others
*/
void CopiedIds::renumber(Diagram *folio, QList<Element *> copies,
						 const QList<Conductor *> &wires, QUndoCommand *parent)
{
	if (!QetSettings::copiesGetNextIds() || !folio || !folio->project()) return;
	numberWires(folio, wires);
	if (copies.isEmpty()) return;

	std::sort(copies.begin(), copies.end(), [](Element *a, Element *b) {
		return QETUtils::naturalLessThan(sortKey(a), sortKey(b));
	});
	QSet<QUuid> own;
	for (const Element *copy : std::as_const(copies)) own << copy->uuid();
	QSet<QString> taken = MacroLabels::taken(folio, nullptr, own);

		//The place names of the strips of the spare terminals, which are on
		//no folio, and their labels
	QList<QPair<QString, QString>> spares;
	for (TerminalStrip *strip : folio->project()->terminalStrip()) {
		for (const auto &terminal : strip->realTerminals()) {
			if (!terminal->isSpare()) continue;
			QString label = terminal->label().trimmed();
			if (label.startsWith(QLatin1Char('-'))) label.remove(0, 1);
			spares.append({MacroLabels::placeOf(strip->installation().trimmed(),
												strip->location().trimmed()), label});
		}
	}
	const QString no_place = MacroLabels::placeOf(QString(), QString());

		//Right by itself when nothing else has the label it gives here
	QSet<QString> followed;
	copies.removeIf([&](const Element *copy) {
		if (!followsItsPlace(copy)) return false;
		QString label = copy->actualLabel().trimmed();
		if (label.startsWith(QLatin1Char('-'))) label.remove(0, 1);
		const auto at = StructureBoxItem::placeOf(copy);
		const QString id = MacroLabels::placeOf(at.plant.trimmed(), at.location.trimmed())
				+ QLatin1Char('-') + label;
		if (taken.contains(id) && !followed.contains(id)) return false;
		followed << id;
		taken << id;
		return true;
	});

	QHash<QString, QString> given;
	for (Element *copy : std::as_const(copies))
	{
		QString label = labelOf(copy);
			//The sign is not part of the ID, as for MacroLabels::taken()
		const QString sign = label.startsWith(QLatin1Char('-'))
				? QStringLiteral("-") : QString();
		label.remove(0, sign.size());
		const auto at = StructureBoxItem::placeOf(copy);
		const QString place = MacroLabels::placeOf(at.plant.trimmed(), at.location.trimmed());
		const QString id = place + QLatin1Char('-') + label;
		if (!given.contains(id)) {
			if (copy->linkType() == Element::Terminale)
				for (const auto &spare : std::as_const(spares))
					if (spare.first == place || spare.first == no_place || place == no_place)
						taken << place + QLatin1Char('-') + spare.second;
			given.insert(id, MacroLabels::nextFree(label, place, taken));
			taken << place + QLatin1Char('-') + given.value(id);
		}
		DiagramContext info = copy->elementInformations();
		info.remove(QETInformation::ELMT_FORMULA);
		info.addValue(QETInformation::ELMT_LABEL, sign + given.value(id),
					  info.keyMustShow(QETInformation::ELMT_LABEL));
		PasteDiagramCommand::setInformation(copy, info);
	}
	if (QetSettings::terminalsJoinStripOfLabel())
		TerminalStripAutoImport::addToStripsOfLabels(copies, parent);
}
