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
#include "paneldxf.h"

#include "panellayout.h"

#include <QMap>
#include <QPointF>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStringList>
#include <QtMath>

namespace {
QString f(double v) {return QString::number(v, 'f', 4);}

struct Writer
{
	QString out;
	void pair(int code, const QString &value) {out += QStringLiteral("%1\n%2\n").arg(code).arg(value);}
	void pair(int code, double value) {pair(code, f(value));}
	void pair(int code, int value) {pair(code, QString::number(value));}

	void circle(const QString &layer, QPointF c, double r)
	{
		pair(0, QStringLiteral("CIRCLE")); pair(8, layer);
		pair(10, c.x()); pair(20, c.y()); pair(30, 0.0); pair(40, r);
	}
		/// a closed polyline; bulges[i] belongs to the segment from point i
	void polyline(const QString &layer, const QList<QPointF> &points, const QList<double> &bulges = {})
	{
		pair(0, QStringLiteral("POLYLINE")); pair(8, layer); pair(66, 1);
		pair(10, 0.0); pair(20, 0.0); pair(30, 0.0); pair(70, 1);
		for (int i = 0; i < points.size(); ++i) {
			pair(0, QStringLiteral("VERTEX")); pair(8, layer);
			pair(10, points.at(i).x()); pair(20, points.at(i).y()); pair(30, 0.0);
			if (i < bulges.size() && bulges.at(i) != 0) pair(42, bulges.at(i));
		}
		pair(0, QStringLiteral("SEQEND")); pair(8, layer);
	}
	void text(const QString &layer, QPointF p, double height, const QString &s)
	{
		pair(0, QStringLiteral("TEXT")); pair(8, layer);
		pair(10, p.x()); pair(20, p.y()); pair(30, 0.0); pair(40, height); pair(1, s);
	}
};

QPointF rot(QPointF p, double deg)
{
	const double a = qDegreesToRadians(deg), c = qCos(a), s = qSin(a);
	return QPointF(p.x() * c - p.y() * s, p.x() * s + p.y() * c);
}

	/// DXF R12 layer names: letters, digits, '$', '-' and '_'
QString layerName(const QString &s)
{
	QString out;
	for (const QChar c : s) {
		const bool keep = c.unicode() < 128 && (c.isLetterOrNumber() || c == QLatin1Char('$')
												|| c == QLatin1Char('-') || c == QLatin1Char('_'));
		out += keep ? c.toUpper() : QLatin1Char('_');
	}
	return out;
}

	/// DXF R12 texts: printable ASCII on one line; a line break or another
	/// control character would end the group value and break the file
QString ascii(const QString &s)
{
	QString out;
	for (const QChar c : s.normalized(QString::NormalizationForm_D)) {
		if (c.unicode() < 32 || c.unicode() == 127) out += QLatin1Char(' ');
		else if (c.unicode() < 128) out += c;
		else if (!c.isMark()) out += QLatin1Char('_');
	}
	return out;
}
}

double PanelDxf::coreDiameter(double thread)
{
	static const QMap<double, double> core = {
		{2, 1.6}, {2.5, 2.05}, {3, 2.5}, {4, 3.3}, {5, 4.2}, {6, 5.0}, {8, 6.8},
		{10, 8.5}, {12, 10.2}, {16, 14.0}, {20, 17.5}, {24, 21.0}};
	const auto it = core.constFind(thread);
	return it != core.constEnd() ? it.value() : thread;
}

QString PanelDxf::text(const PanelLayout &layout, const Options &options)
{
	const QList<PanelHole> holes = layout.holes();
	const double W = layout.widthMm(), H = layout.heightMm();

	const auto layerOf = [](const PanelHole &h) {
		switch (h.type) {
			case PanelHole::Drill:  return layerName(QStringLiteral("DRILL_") + h.kindName());
			case PanelHole::Thread: return layerName(QStringLiteral("THREAD_") + h.kindName());
			default:                return QStringLiteral("CUTOUT");
		}
	};
	QStringList layers{QStringLiteral("PLATE"), QStringLiteral("CUTOUT")};
	for (const PanelHole &h : holes)
		if (!layers.contains(layerOf(h))) layers << layerOf(h);
	if (options.labels) layers << QStringLiteral("LABEL");

	Writer w;
		// HEADER: R12, metric
	w.pair(0, QStringLiteral("SECTION")); w.pair(2, QStringLiteral("HEADER"));
	w.pair(9, QStringLiteral("$ACADVER")); w.pair(1, QStringLiteral("AC1009"));
	w.pair(9, QStringLiteral("$INSBASE")); w.pair(10, 0.0); w.pair(20, 0.0); w.pair(30, 0.0);
	w.pair(9, QStringLiteral("$EXTMIN")); w.pair(10, 0.0); w.pair(20, 0.0); w.pair(30, 0.0);
	w.pair(9, QStringLiteral("$EXTMAX")); w.pair(10, W); w.pair(20, H); w.pair(30, 0.0);
	w.pair(9, QStringLiteral("$MEASUREMENT")); w.pair(70, 1);
	w.pair(0, QStringLiteral("ENDSEC"));

		// TABLES: the line type and the layers (colours: plate white,
		// drills red, threads blue, cut-outs green, labels grey)
	w.pair(0, QStringLiteral("SECTION")); w.pair(2, QStringLiteral("TABLES"));
	w.pair(0, QStringLiteral("TABLE")); w.pair(2, QStringLiteral("LTYPE")); w.pair(70, 1);
	w.pair(0, QStringLiteral("LTYPE")); w.pair(2, QStringLiteral("CONTINUOUS")); w.pair(70, 0);
	w.pair(3, QStringLiteral("Solid line")); w.pair(72, 65); w.pair(73, 0); w.pair(40, 0.0);
	w.pair(0, QStringLiteral("ENDTAB"));
	w.pair(0, QStringLiteral("TABLE")); w.pair(2, QStringLiteral("LAYER")); w.pair(70, int(layers.size()));
	for (const QString &l : std::as_const(layers)) {
		int colour = 7;
		if (l.startsWith(QLatin1String("DRILL"))) colour = 1;
		else if (l.startsWith(QLatin1String("THREAD"))) colour = 5;
		else if (l == QLatin1String("CUTOUT")) colour = 3;
		else if (l == QLatin1String("LABEL")) colour = 8;
		w.pair(0, QStringLiteral("LAYER")); w.pair(2, l); w.pair(70, 0); w.pair(62, colour);
		w.pair(6, QStringLiteral("CONTINUOUS"));
	}
	w.pair(0, QStringLiteral("ENDTAB"));
	w.pair(0, QStringLiteral("ENDSEC"));

	w.pair(0, QStringLiteral("SECTION")); w.pair(2, QStringLiteral("ENTITIES"));
	w.polyline(QStringLiteral("PLATE"), {QPointF(0, 0), QPointF(W, 0), QPointF(W, H), QPointF(0, H)});
	for (const PanelHole &h : holes)
	{
		const QPointF c(h.x, h.y);
		const QString layer = layerOf(h);
		switch (h.type) {
			case PanelHole::Thread:
				w.circle(layer, c, (options.thread_core ? coreDiameter(h.d1) : h.d1) / 2);
				break;
			case PanelHole::Rectangle: {
				const double a = h.d1 / 2, b = h.d2 / 2, r = qBound(0.0, h.r, qMin(a, b));
				QList<QPointF> pts;
				QList<double> bulges;
				if (r > 0) {
						// rounded corners: quarter arcs, bulge tan(90°/4)
					const QList<QPointF> corners = {QPointF(-a + r, -b), QPointF(a - r, -b), QPointF(a, -b + r), QPointF(a, b - r),
													QPointF(a - r, b), QPointF(-a + r, b), QPointF(-a, b - r), QPointF(-a, -b + r)};
					const double bulge = qTan(M_PI / 8);
					for (int i = 0; i < corners.size(); ++i) {
						pts << c + rot(corners.at(i), h.angle);
						bulges << (i % 2 ? bulge : 0.0);
					}
				} else {
					for (const QPointF &p : {QPointF(-a, -b), QPointF(a, -b), QPointF(a, b), QPointF(-a, b)})
						pts << c + rot(p, h.angle);
				}
				w.polyline(layer, pts, bulges);
				break;
			}
			case PanelHole::Slot: {
					// overall length and width, round ends (bulge 1: half circle)
				const double r = qMin(h.d1, h.d2) / 2, half = qMax(h.d1, h.d2) / 2 - r;
				const QList<QPointF> raw = h.d1 >= h.d2
						? QList<QPointF>{QPointF(-half, -r), QPointF(half, -r), QPointF(half, r), QPointF(-half, r)}
						: QList<QPointF>{QPointF(r, -half), QPointF(r, half), QPointF(-r, half), QPointF(-r, -half)};
				QList<QPointF> pts;
				for (const QPointF &p : raw) pts << c + rot(p, h.angle);
				w.polyline(layer, pts, {0.0, 1.0, 0.0, 1.0});
				break;
			}
			default:
				w.circle(layer, c, h.d1 / 2);
				break;
		}
		if (options.labels && !h.source.isEmpty())
			w.text(QStringLiteral("LABEL"), c + QPointF(h.d1 / 2 + 1, h.d1 / 2 + 1), 2.5,
				   ascii(QStringLiteral("%1 %2").arg(h.source, h.kindName())));
	}
	w.pair(0, QStringLiteral("ENDSEC"));
	w.pair(0, QStringLiteral("EOF"));
	return w.out;
}

QStringList PanelDxf::fileNames(const QStringList &names)
{
	static const QRegularExpression unsafe(QStringLiteral("[^A-Za-z0-9_+=.-]"));
	QStringList out;
	QSet<QString> taken;
	for (int i = 0; i < names.size(); ++i) {
		QString base = names.at(i);
		base.replace(unsafe, QStringLiteral("_"));
		if (base.isEmpty() || base.startsWith(QLatin1Char('.'))) base = QStringLiteral("surface%1").arg(i + 1);
		QString name = base;
		for (int n = 2; taken.contains(name.toLower()); ++n)
			name = QStringLiteral("%1_%2").arg(base).arg(n);
		taken << name.toLower();
		out << name + QStringLiteral(".dxf");
	}
	return out;
}

bool PanelDxf::write(const PanelLayout &layout, const QString &path,
					 const Options &options, QString *error)
{
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
		if (error) *error = file.errorString();
		return false;
	}
	file.write(text(layout, options).toLatin1());
	if (!file.commit()) {
		if (error) *error = file.errorString();
		return false;
	}
	return true;
}
