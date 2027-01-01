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
#ifndef PARTPLACEMENT_H
#define PARTPLACEMENT_H

#include "../devicetype/devicetype.h"
#include "materiallist.h"

#include <QIcon>
#include <QPointF>

class Diagram;
class DiagramEventAddElement;
class QAction;
class QETProject;
class QMenu;

/**
	@brief The PartPlacement namespace
	Places a part of the materials lists on a folio: the symbol of its
	device type follows the mouse, with the type's pins, and takes the
	part's values once dropped. A part whose device type has a head (the
	coil of a contactor) is placed by its head; its other parts then stay
	free in the Device Navigator (@see DeviceTypePlacement).
*/
namespace PartPlacement
{
		/// A part dragged from the Parts panel: its idOf()
	inline constexpr char MimeType[] = "application/x-qet-part";

		/// How a part is drawn: a part of its device type, or why it cannot
	struct Drawing
	{
		DeviceType type;
		int part = -1;
		int way = -1;
		QString reason;     ///< why it cannot be placed, empty if it can

		bool isPossible() const {return part >= 0 && way >= 0;}
	};

	Drawing drawingOf(const MaterialRecord &record, QETProject *project = nullptr);
	QIcon icon(const MaterialRecord &record, QETProject *project = nullptr);
	DiagramEventAddElement *begin(const MaterialRecord &record, Diagram *diagram,
								  QPointF pos = QPointF(), QString *reason = nullptr);

		/// The parts of all the lists in use, read again when a file changes
	const MaterialListData &parts();
		/// What names @p record on the shortcut bar ("part://ifm/SM7000",
		/// then its article when it has another one);
		/// empty for a part without a number
	QString idOf(const MaterialRecord &record);
	MaterialRecord recordOf(const QString &id);
	QString numberOf(const QString &id);
	QString tip(const MaterialRecord &record);
	QAction *addPinAction(QMenu *menu, const MaterialRecord &record);
}

#endif // PARTPLACEMENT_H
