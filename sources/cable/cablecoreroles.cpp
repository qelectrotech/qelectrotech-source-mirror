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
#include "cablecoreroles.h"

#include "conductorcolorcodes.h"
#include "conductorproperties.h"
#include "diagram.h"
#include "qetgraphicsitem/conductor.h"
#include "qetproject.h"

#include <QCoreApplication>
#include <QRegularExpression>

namespace {
	const QString protective_code = QStringLiteral("GNYE");
	const QString neutral_code = QStringLiteral("BU");

}

CableCoreRoles::Role CableCoreRoles::roleOfName(const QString &text)
{
	const QString name = text.trimmed().toUpper();
	if (name.isEmpty()) return Role::Unknown;
		//PE, PEN, PEL, PEM, PE1: all green-yellow (IEC 60445); not
		//PEAK or PERIPH
	static const QRegularExpression protective(QStringLiteral("^PE[NLM]?[0-9]*$"));
	if (protective.match(name).hasMatch())
		return Role::Protective;
	if (name == QLatin1String("N"))
		return Role::Neutral;
		//Only the names that say for sure the wire is something else:
		//a line conductor, the mid-point of DC, a voltage
	static const QRegularExpression supply(QStringLiteral(
		"^(L[0-9]*[+-]?|M|[0-9]+(\\.[0-9]+)?V(AC|DC)?)$"));
	return supply.match(name).hasMatch() ? Role::Other : Role::Unknown;
}

ConductorProperties CableCoreRoles::properties(Conductor *conductor)
{
	if (!conductor) return ConductorProperties();
	ConductorProperties found = conductor->properties();
	if (!found.m_potential_type.trimmed().isEmpty()) return found;
	Diagram *diagram = conductor->diagram();
	QETProject *project = diagram ? diagram->project() : nullptr;
	if (project && project->potentialTypes().mode() == PotentialTypes::Mode::AtSource)
		found.m_potential_type = project->derivedPotentialType(conductor->uuid());
	return found;
}

QString CableCoreRoles::code(const QString &colour)
{
	const ConductorColorCodes::Code *found = ConductorColorCodes::findCoreColor(colour);
	return found ? found->code : QString();
}

bool CableCoreRoles::isProtectiveColour(const QString &colour)
{
	return code(colour) == protective_code;
}

CableCoreRoles::Role CableCoreRoles::role(const ConductorProperties &wire)
{
		//A name says something only when it is one of the usual names
		//(roleOfName()): a wire number, or a type of the project's own
		//naming, leaves the wire unknown and never flagged. A name says
		//what the wire is on purpose, so it wins over its colour: a blue
		//wire named PE is a protective wire drawn in the wrong colour.
	for (const QString &name : {wire.m_potential_type, wire.m_function, wire.text}) {
		const Role named = roleOfName(name);
		if (named != Role::Unknown) return named;
	}
	const QString colour = code(wire.m_wire_color);
	if (colour == protective_code) return Role::Protective;
	return colour.isEmpty() ? Role::Unknown : Role::Other;
}

QString CableCoreRoles::wantedCode(const ConductorProperties &wire)
{
	switch (role(wire)) {
		case Role::Protective: return protective_code;
		case Role::Neutral: return neutral_code;
		case Role::Unknown:
		case Role::Other: break;
	}
		//Any other wire asks for the core of its own colour
	return code(wire.m_wire_color);
}

QList<int> CableCoreRoles::assign(const QList<int> &free_cores,
								  const QStringList &core_colors,
								  const QList<ConductorProperties> &wires)
{
	QList<int> result(wires.size(), -1);
	QList<int> left = free_cores;
	const auto codeOf = [&](int core) {
		return code(core_colors.value(core));
	};

		//First the wires which ask for a colour, so a wire further along
		//the line still finds the core of its own colour.
	for (int i = 0; i < wires.size(); ++i)
	{
		const QString wanted = wantedCode(wires.at(i));
		if (wanted.isEmpty()) continue;
		for (int j = 0; j < left.size(); ++j)
		{
			if (codeOf(left.at(j)) != wanted) continue;
			result[i] = left.takeAt(j);
			break;
		}
	}

		//Then the others, in the cable's order, keeping green-yellow for
		//a protective wire and, in a cable which has a protective core
		//(a power cable), blue for the neutral, while other cores remain.
	bool has_protective = false;
	for (const QString &colour : core_colors)
		has_protective = has_protective || isProtectiveColour(colour);
	const auto rank = [&](int core, Role wire_role) {
		const QString c = codeOf(core);
		if (c == protective_code)
			return wire_role == Role::Protective ? 0 : 2;
		if (has_protective && c == neutral_code)
			return wire_role == Role::Neutral ? 0 : 1;
		return 0;
	};
	for (int i = 0; i < wires.size(); ++i)
	{
		if (result.at(i) >= 0 || left.isEmpty()) continue;
		const Role wire_role = role(wires.at(i));
		int best = 0;
		for (int j = 1; j < left.size(); ++j)
			if (rank(left.at(j), wire_role) < rank(left.at(best), wire_role))
				best = j;
		result[i] = left.takeAt(best);
	}
	return result;
}

QString CableCoreRoles::mismatch(const QString &core_color,
								 bool cable_has_protective,
								 const ConductorProperties &wire)
{
	const Role wire_role = role(wire);
	const bool protective_core = isProtectiveColour(core_color);
	if (protective_core && wire_role != Role::Protective
		&& wire_role != Role::Unknown)
	{
		return QCoreApplication::translate("CableCoreRoles",
			"green-yellow core on a wire that is not protective");
	}
	if (wire_role == Role::Protective && !protective_core
		&& (cable_has_protective || !code(core_color).isEmpty()))
	{
		return core_color.isEmpty()
			? QCoreApplication::translate("CableCoreRoles",
				"protective wire on a core that is not green-yellow")
			//: %1 is the core's colour, such as GY
			: QCoreApplication::translate("CableCoreRoles",
				"protective wire on the %1 core").arg(core_color);
	}
	return QString();
}
