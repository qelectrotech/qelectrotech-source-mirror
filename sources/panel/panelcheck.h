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
#ifndef PANELCHECK_H
#define PANELCHECK_H

#include <QCoreApplication>
#include <QList>
#include <QString>
#include <QStringList>

class Diagram;
class PanelLayout;

/**
	@brief One finding of the layout check: the part it is about (its
	label or designation, to find it on the folio) and what is wrong.
*/
struct PanelFinding
{
	QString part;
	QString text;
};

/**
	@brief The check of a cabinet layout: what would stop it from being
	built as drawn.

	- a device beyond the edge of its mounting surface;
	- two devices lying on each other (parts with the same label, such as
	  a module in its frame, may);
	- a device lying in a cable duct;
	- a device closer to another device or a duct than the clearance its
	  data sheet asks for (information clearance_mm of the device, on the
	  layout or in the schematic; without it nothing is checked);
	- a device lying on a DIN rail without a way to mount it on one, or
	  screwed to the surface although it lies on a rail;
	- a device neither on a DIN rail nor with a drilling pattern: nothing
	  holds it (a device that found no room on the rails);
	- two holes cutting into each other;
	- a cable duct filled to the limit or above (PanelWiring);
	- the warnings of the layout itself (holes outside the surface or in a
	  keep-out area).
*/
class PanelCheck
{
	Q_DECLARE_TR_FUNCTIONS(PanelCheck)

	public:
		static QList<PanelFinding> check(const PanelLayout &layout, double fill_limit_percent);
			/// the labels of the devices and the names of the terminal strips
			/// of the project that no layout holds yet
		static QStringList notPlaced(Diagram *diagram);
};

#endif // PANELCHECK_H
