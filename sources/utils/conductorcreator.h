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
#ifndef CONDUCTORCREATOR_H
#define CONDUCTORCREATOR_H

class Diagram;
class QPolygonF;
class Terminal;
class Conductor;

#include <autoNum/assignvariables.h>
#include <conductorproperties.h>

#include <QList>

/**
	@brief The ConductorCreator class
	This class create one or several or several conductors
	in a given context
*/
class ConductorCreator
{
	public:
		ConductorCreator(Diagram *d, QList<Terminal *> terminals_list);
		static void create(Diagram *d, const QPolygonF &polygon);
		static bool needsPotentialChoice(const QList<Terminal *> &terminals_list);
		static QList<Conductor *> existingPotential(const QList<Terminal *> &terminals_list,
				bool any_medium = false);
		static ConductorProperties inheritedProperties(const Conductor *conductor);

	private:
		static QList<ConductorProperties> distinctProperties(const QList<Conductor *> &potentials);
		bool setUpPropertieToUse();
		static Terminal *hubTerminal(const QList<Terminal *> &terminals_list);
		QList<QPair<Terminal *, Terminal *>> terminalPairs(bool chain);
		
		
		QList<Terminal *> m_terminals_list;
		ConductorProperties m_properties;
		autonum::sequentialNumbers m_sequential_number;
			/// Whether m_properties was taken from a potential the
			/// selected terminals are already on: what its own side of a
			/// function separation says then wins over the other side.
		bool m_properties_from_potential = false;
		
};

#endif // CONDUCTORCREATOR_H
