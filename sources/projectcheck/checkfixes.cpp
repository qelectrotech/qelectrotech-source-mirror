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
#include "checkfixes.h"

#include "../autoNum/elementautonumschemecommand.h"
#include "../diagram.h"
#include "../devicebyid.h"
#include "../duplicatelabels.h"
#include "../qetgraphicsitem/conductor.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/terminal.h"
#include "../qetinformation.h"
#include "../qetproject.h"
#include "../undocommand/linkelementcommand.h"

#include <QCoreApplication>
#include <QUndoStack>

#include <functional>

namespace {

	/// A correction: what it says, and the step that does it
struct Plan {
	QString label;
	std::function<QUndoCommand *()> make;
		/// Whether it is for the user to look at, not to make with others.
		/// Not set: it never is
	std::function<bool()> one_by_one;
};

QString folioName(Diagram *diagram)
{
	if (!diagram) return QString();
	const QString folio = diagram->border_and_titleblock.finalfolio().trimmed();
	return folio.isEmpty() ? QString::number(diagram->folioIndex() + 1) : folio;
}

	/// The symbol a finding is about: the first of its places, built or
	/// read from the database
Element *elementOf(QETProject *project, const ProjectCheck::Finding &finding)
{
	for (const ProjectCheck::Place &place : finding.places) {
		if (auto *e = qobject_cast<Element *>(place.item.data())) return e;
		if (place.element.isNull()) continue;
		for (Diagram *d : project->diagrams())
			for (Element *e : d->elements())
				if (e->uuid() == place.element) return e;
	}
	return nullptr;
}

	/// What two folio reports must share to be linked: the label of the
	/// report, else the function of the wire on its terminal
QString reportKey(Element *report)
{
	const QString label = report->elementInformations()
			.value(QStringLiteral("label")).toString().trimmed();
	if (!label.isEmpty()) return label;
	const QList<Terminal *> terminals = report->terminals();
	if (terminals.isEmpty()) return QString();
	const Conductor *wire = Conductor::firstWire(terminals.first()->conductors());
	return wire ? wire->properties().m_function.trimmed() : QString();
}

	/// The number of the wire on @p report, empty when the wire has none:
	/// "_" is what a new wire says before it is numbered
QString reportNumber(Element *report)
{
	const QList<Terminal *> terminals = report->terminals();
	if (terminals.isEmpty()) return QString();
	const Conductor *wire = Conductor::firstWire(terminals.first()->conductors());
	const QString number = wire ? wire->properties().text.trimmed() : QString();
	return number == QLatin1String("_") ? QString() : number;
}

	/// The reports which @p report can be linked to: free, or a star, which
	/// takes several (@sa Element::isReportStar()), of the other
	/// direction, on another folio, with its key. When none has it, those
	/// with the number of its wire, unless the keys of the two say
	/// otherwise; @p by_number says which of the two it was
QList<Element *> reportPartners(QETProject *project, Element *report, bool *by_number = nullptr)
{
	const QString key = reportKey(report), number = reportNumber(report);
	QList<Element *> of_key, of_number;
	if (key.isEmpty() && number.isEmpty()) return of_key;
	const int other_type = report->linkType() == Element::NextReport
			? Element::PreviousReport : Element::NextReport;
	for (Diagram *d : project->diagrams()) {
		if (d == report->diagram()) continue;
		for (Element *e : d->elements()) {
			if (e->linkType() != other_type || (!e->isFree() && !e->isReportStar())
				|| !LinkElementCommand::reportsShareMedium(report, e)) continue;
			const QString other_key = reportKey(e);
			if (!key.isEmpty() && other_key == key) of_key << e;
			else if ((key.isEmpty() || other_key.isEmpty())
					 && !number.isEmpty() && reportNumber(e) == number) of_number << e;
		}
	}
	if (by_number) *by_number = of_key.isEmpty();
	return of_key.isEmpty() ? of_number : of_key;
}

	/// A folio report linked to no other: the one report it can be linked
	/// to, when that one can be linked to no other either. A star takes
	/// several (@sa Element::isReportStar()): others may fit it too
Plan reportPlan(QETProject *project, Element *report)
{
	Plan plan;
	if (!(report->linkType() & Element::AllReport) || !report->isFree()) return plan;
	bool by_number = false;
	const QList<Element *> partners = reportPartners(project, report, &by_number);
	if (partners.size() != 1) return plan;
	Element *partner = partners.first();
	const QList<Element *> back = reportPartners(project, partner);
	if (!back.contains(report) || (back.size() > 1 && !partner->isReportStar())) return plan;
	if (!LinkElementCommand::isLinkable(report, partner)) return plan;
	plan.label = by_number
			//: %1 is a wire number, %2 a folio
			? QCoreApplication::translate("CheckFixes", "Link it to the report of wire %1 on folio %2")
				.arg(reportNumber(report), folioName(partner->diagram()))
			//: %1 is the key of the reports (a label or a wire function), %2 a folio
			: QCoreApplication::translate("CheckFixes", "Link it to the report %1 on folio %2")
				.arg(reportKey(report), folioName(partner->diagram()));
	plan.make = [report, partner]() -> QUndoCommand * {
		auto *command = new LinkElementCommand(report);
		command->setLink(partner);
		return command;
	};
		//The same number may be on wires that have nothing to do with each
		//other, and wires that differ open a dialog
	plan.one_by_one = [report, partner, by_number]() {
		return by_number || LinkElementCommand::reportLinkNeedsPotentialChoice(report, partner);
	};
	return plan;
}

	/// A contact linked to no master: the one master of its label
Plan contactPlan(QETProject *project, Element *contact)
{
	Plan plan;
	if (contact->linkType() != Element::Slave || !contact->isFree()) return plan;
	if (contact->elementData().m_slave_type == ElementData::PLCSlave) return plan;
	QString label = DuplicateLabels::displayedLabel(contact).trimmed();
	if (label.isEmpty()) return plan;
	Element *master = nullptr;
	int count = 0;
		//The ID it waits for may say the place too
	const QString id = DeviceById::waitingId(contact);
	if (!id.isEmpty()) {
		const auto found = DeviceById::find(DeviceById::devicesFor(contact, id), id,
				DeviceById::keptWithPlace(contact->elementInformations()));
		count = int(found.size());
		if (count == 1) {
			master = project->buildSymbol(found.first().uuid);
			label = found.first().label;
		}
	}
	else for (Diagram *d : project->diagrams())
		for (Element *e : d->elements())
			if (e->linkType() == Element::Master
				&& e->elementData().m_master_type != ElementData::PLC
				&& DuplicateLabels::displayedLabel(e).trimmed() == label) {
				master = e;
				++count;
			}
	if (count != 1 || !master || !LinkElementCommand::isLinkable(contact, master)) return plan;
	//: %1 is the device's label, %2 a folio
	plan.label = QCoreApplication::translate("CheckFixes", "Link it to %1 on folio %2")
			.arg(label, folioName(master->diagram()));
	plan.make = [contact, master]() -> QUndoCommand * {
		auto *command = new LinkElementCommand(contact);
		command->setLink(master);
		return command;
	};
	return plan;
}

	/// A device with no label: the first free number of its numbering
Plan labelPlan(QETProject *project, Element *device)
{
	Plan plan;
	const QString title = project->elementAutoNumTitle(QUuid(
			device->elementInformations().value(QETInformation::ELMT_FORMULA_ID).toString()));
	if (title.isEmpty()) return plan;
	const QList<int> free = ElementAutoNumSchemeCommand::freeNumbers(project, title, device, 50);
	if (free.isEmpty()) return plan;
	const int number = free.first();
	const QString label = ElementAutoNumSchemeCommand::labelForNumber(project, title, device, number);
	plan.label = label.isEmpty()
		//: %1 is a number, %2 the name of an element numbering
		? QCoreApplication::translate("CheckFixes", "Give it number %1 of %2")
			  .arg(number).arg(title)
		//: %1 is a label, such as "-K3"
		: QCoreApplication::translate("CheckFixes", "Give it the label %1").arg(label);
	plan.make = [project, device, number]() -> QUndoCommand * {
		return ElementAutoNumSchemeCommand::assignNumber(project, device, number);
	};
	return plan;
}

Plan planOf(QETProject *project, ProjectCheck::Kind kind, const ProjectCheck::Finding &finding)
{
	if (!project || project->isReadOnly()) return Plan();
	using Kind = ProjectCheck::Kind;
	if (kind != Kind::OpenWireEnds && kind != Kind::UnlinkedContacts
		&& kind != Kind::UnlabelledDevices)
		return Plan();
	Element *element = elementOf(project, finding);
	if (!element) return Plan();
	switch (kind) {
		case Kind::OpenWireEnds: return reportPlan(project, element);
		case Kind::UnlinkedContacts: return contactPlan(project, element);
		case Kind::UnlabelledDevices: return labelPlan(project, element);
		default: return Plan();
	}
}

}

QString CheckFixes::label(QETProject *project, ProjectCheck::Kind kind,
						  const ProjectCheck::Finding &finding)
{
	return planOf(project, kind, finding).label;
}

QString CheckFixes::apply(QETProject *project, ProjectCheck::Kind kind,
						  const ProjectCheck::Finding &finding)
{
	const Plan plan = planOf(project, kind, finding);
	if (plan.label.isEmpty() || !plan.make) return QString();
	QUndoCommand *command = plan.make();
	if (!command) return QString();
	if (command->text().isEmpty()) command->setText(plan.label);
	project->undoStack()->push(command);
	return plan.label;
}

int CheckFixes::applyAll(QETProject *project, ProjectCheck::Kind kind,
						 const QVector<ProjectCheck::Finding> &findings, int *left)
{
	int done = 0;
	if (left) *left = 0;
	for (const auto &finding : findings) {
			//Looked for again: the ones before it took a number, or a report
		const Plan plan = planOf(project, kind, finding);
		if (plan.label.isEmpty() || !plan.make) continue;
		if (plan.one_by_one && plan.one_by_one()) {
			if (left) ++*left;
			continue;
		}
		QUndoCommand *command = plan.make();
		if (!command) continue;
			//The view stays where it is
		if (auto *link = dynamic_cast<LinkElementCommand *>(command)) link->setQuiet(true);
		if (command->text().isEmpty()) command->setText(plan.label);
		if (!done)
			//: %1 is the name of a check, such as "Open wire ends"
			project->undoStack()->beginMacro(QCoreApplication::translate("CheckFixes", "Fix all: %1")
					.arg(ProjectCheck::title(kind)));
		project->undoStack()->push(command);
		++done;
	}
	if (done) project->undoStack()->endMacro();
	return done;
}
