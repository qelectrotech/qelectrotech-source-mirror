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
#ifndef WIREROUTE_H
#define WIREROUTE_H

#include "qet.h"

#include <QList>
#include <QPointF>

/**
	The route of a wire someone shaped, when its ends move: the part up to
	the first corner from a moved end gives way, every other corner stays
	where it is. Always worked out from the route as it was shaped, so an
	end that comes back finds the same route again.
*/
namespace WireRoute
{
	QList<QPointF> followEnds(const QList<QPointF> &route,
							  Qet::Orientation orientation1,
							  Qet::Orientation orientation2,
							  const QPointF &moved1, const QPointF &moved2);
	QList<QPointF> withEndLines(const QList<QPointF> &route);
	bool leavesBackwards(const QList<QPointF> &route, Qet::Orientation orientation);
}

#endif
