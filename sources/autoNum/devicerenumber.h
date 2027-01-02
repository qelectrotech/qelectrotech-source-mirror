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
#ifndef DEVICERENUMBER_H
#define DEVICERENUMBER_H

#include "renumberelementscommand.h"

#include <QList>
#include <QVector>

class Element;
class QETProject;

/**
	@brief The DeviceRenumber namespace
	Number the devices of a project again by their labels alone, those
	placed with no numbering scheme as well: K7 and K3 become K1 and K2.
	The devices with the same letters at one place (=plant+location) are
	one count from 1, folio by folio and by their position on each. The
	symbols which share a label are one device and keep sharing it.
*/
namespace DeviceRenumber
{
	enum class Order {
		Columns, ///< from left to right, each column from the top
		Rows     ///< from the top down, each row from the left
	};

	struct Plan
	{
			/// Only the symbols whose label changes
		QVector<RenumberElementsCommand::ElementChange> changes;
			/// Devices whose label is kept, and no other device gets it
		QList<Element *> frozen;
		QList<Element *> held; ///< a part of it keeps its label
		QList<Element *> followed; ///< a scheme or a formula gives it
			/// Of a strip, or of a device that is not drawn
		QList<Element *> outside;
		QList<Element *> unnumbered; ///< it does not end with a number
	};

		/// Reads the built folios: the caller builds the lazy ones first.
		/// Changes nothing
	Plan plan(QETProject *project, Order order);
		/// The undo step which does @p plan, nullptr when nothing changes
	RenumberElementsCommand *command(QETProject *project, const Plan &plan);
}

#endif // DEVICERENUMBER_H
