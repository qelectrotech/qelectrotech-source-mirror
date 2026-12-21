// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef CONDUCTORPATH_H
#define CONDUCTORPATH_H

#include <QList>
#include <QString>
#include <QtGlobal>

/**
	@brief The ConductorSegmentRow struct
	One segment of a wire the user reshaped: its direction and its length, as
	the <segment> element of the saved wire holds them. Kept apart from
	projectdatabase.h so that Conductor can name it without the SQL headers.
*/
struct ConductorSegmentRow
{
	bool horizontal = false;
	qreal length = 0;
	bool operator==(const ConductorSegmentRow &o) const {
		return horizontal == o.horizontal && length == o.length; }
};

	/// A segment length as a saved wire holds it: the file keeps six
	/// significant digits, so that is the value a row carries
inline qreal savedSegmentLength(qreal length) {
	return QString("%1").arg(length).toDouble(); }

	/// A coordinate as a saved <routed> block holds it (QString::number(),
	/// six significant digits), so that a row filled from the file and one
	/// stored from the drawn wire agree
inline qreal savedCoordinate(qreal value) {
	return QString::number(value).toDouble(); }

	/// The segments of a reshaped wire, in order; none for a wire that was
	/// not reshaped
using ConductorPath = QList<ConductorSegmentRow>;

/**
	@brief The ConductorRoutedPath struct
	The path of a wire routed automatically, saved by a project that keeps
	wire shapes (the <routed> block, Conductor::toXml()): the ends it was
	routed between, where they dock and which way they face, and its
	segments. Empty for a wire with no saved path.
*/
struct ConductorRoutedPath
{
	qreal x1 = 0, y1 = 0, x2 = 0, y2 = 0;
	int o1 = 0, o2 = 0;
	ConductorPath segments;
	bool isEmpty() const {return segments.isEmpty();}
	bool operator==(const ConductorRoutedPath &o) const {
		return x1 == o.x1 && y1 == o.y1 && x2 == o.x2 && y2 == o.y2
			&& o1 == o.o1 && o2 == o.o2 && segments == o.segments; }
};

#endif // CONDUCTORPATH_H
