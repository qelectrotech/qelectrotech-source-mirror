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

#include <QtTest>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QUuid>
#include "qettesttimeout.h"

// qet.elementOutline(), qet.conductorTextGeometry(), qet.cableTextGeometry()
// and the "ink" box of qet.elementTextGeometry(): what a symbol draws, where
// a symbol's, a wire's and a cable marker's texts are drawn, in folio
// coordinates, for a check of the drawing (qet_layout_check). Runs a script
// through the real binary's --run.
class tst_scriptdrawngeometry : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

	// Run @p script on the fixture in a sandbox of its own and return the
	// JSON object it logged.
	QJsonObject run(const QString &script, const QString &project = QString())
	{
		const QString path = m_dir.filePath(QStringLiteral("probe.js"));
		const QString home = m_dir.filePath(QStringLiteral("home"));
		QDir().mkpath(home);
		QFile f(path);
		if (!f.open(QIODevice::WriteOnly)) return {};
		f.write(script.toUtf8());
		f.close();

			// A collection of one symbol, common://custom/parts.elmt: a
			// line that shows, and a rectangle with no pen, a white line
			// and a line with no pen but a fill (a line is never filled),
			// which do not
		const QString collection = m_dir.filePath(QStringLiteral("collection"));
		QDir().mkpath(collection + QStringLiteral("/custom"));
		QFile elmt(collection + QStringLiteral("/custom/parts.elmt"));
		if (!elmt.open(QIODevice::WriteOnly)) return {};
		elmt.write(
			"<definition version=\"0.90\" type=\"element\" link_type=\"simple\""
			" width=\"60\" height=\"60\" hotspot_x=\"30\" hotspot_y=\"30\">\n"
			" <uuid uuid=\"{4d0e7c7e-3b1a-4b8e-9f45-2c1f9d6a7b01}\"/>\n"
			" <names><name lang=\"en\">parts</name></names>\n"
			" <description>\n"
			"  <line x1=\"0\" y1=\"-20\" x2=\"0\" y2=\"20\" end1=\"none\" end2=\"none\""
			" length1=\"1.5\" length2=\"1.5\" antialias=\"false\""
			" style=\"line-style:normal;line-weight:normal;filling:none;color:black\"/>\n"
			"  <rect x=\"-20\" y=\"-20\" width=\"40\" height=\"40\" antialias=\"false\""
			" style=\"line-style:normal;line-weight:none;filling:none;color:black\"/>\n"
			"  <line x1=\"-20\" y1=\"0\" x2=\"20\" y2=\"0\" end1=\"none\" end2=\"none\""
			" length1=\"1.5\" length2=\"1.5\" antialias=\"false\""
			" style=\"line-style:normal;line-weight:normal;filling:none;color:white\"/>\n"
			"  <line x1=\"-20\" y1=\"10\" x2=\"20\" y2=\"10\" end1=\"none\" end2=\"none\""
			" length1=\"1.5\" length2=\"1.5\" antialias=\"false\""
			" style=\"line-style:normal;line-weight:none;filling:black;color:black\"/>\n"
			"  <terminal x=\"0\" y=\"-20\" orientation=\"n\"/>\n"
			"  <terminal x=\"0\" y=\"20\" orientation=\"s\"/>\n"
			" </description>\n"
			"</definition>\n");
		elmt.close();
		const QString settings = m_dir.filePath(QStringLiteral("settings"));
		QDir().mkpath(settings + QStringLiteral("/QElectroTech"));
		QFile ini(settings + QStringLiteral("/QElectroTech/QElectroTech.ini"));
		if (!ini.open(QIODevice::WriteOnly)) return {};
		ini.write("[elements-collections]\ncommon-collection-path=" + collection.toUtf8() + "\n");
		ini.close();

		QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
		env.insert(QStringLiteral("QET_SETTINGS_DIR"), settings);
		env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
		env.insert(QStringLiteral("QET_ENABLE_SCRIPTING"), QStringLiteral("1"));
		env.insert(QStringLiteral("HOME"), home);
		env.insert(QStringLiteral("XDG_CONFIG_HOME"), home + QStringLiteral("/config"));
		env.insert(QStringLiteral("XDG_DATA_HOME"), home + QStringLiteral("/data"));
		QProcess proc;
		proc.setProcessEnvironment(env);
		proc.start(QStringLiteral(QET_TEST_BINARY_PATH),
				   {QStringLiteral("--run"), path,
					project.isEmpty() ? QFINDTESTDATA("fixtures/qet_bug_repro_resaved.qet")
									  : project});
		if (!proc.waitForFinished(QetTest::timeout(60000))) return {};
		const QString out = QString::fromUtf8(proc.readAllStandardOutput()
											  + proc.readAllStandardError());
		const QString mark = QStringLiteral("PROBE ");
		for (const QString &line : out.split(QLatin1Char('\n'))) {
			const int i = line.indexOf(mark);
			if (i >= 0)
				return QJsonDocument::fromJson(line.mid(i + mark.size()).toUtf8()).object();
		}
		return {};
	}

	// The fixture with @p edits applied (each a pair: what, with what),
	// written as @p name in the sandbox; empty if one is not found once
	QString fixtureWith(const QString &name,
						const QList<QPair<QByteArray, QByteArray>> &edits)
	{
		QFile in(QFINDTESTDATA("fixtures/qet_bug_repro_resaved.qet"));
		if (!in.open(QIODevice::ReadOnly)) return {};
		QByteArray xml = in.readAll();
		for (const auto &edit : edits) {
			if (xml.count(edit.first) != 1) return {};
			xml.replace(edit.first, edit.second);
		}
		const QString path = m_dir.filePath(name);
		QFile out(path);
		if (!out.open(QIODevice::WriteOnly)) return {};
		out.write(xml);
		return path;
	}

	// elementTextGeometry() of the symbol text showing "175 A MAIN"
	QJsonObject mainBreakerText(const QString &project)
	{
		return run(QStringLiteral(
			"var els = qet.elementUuids(0), g = null;\n"
			"for (var i = 0; i < els.length && !g; i++) {\n"
			"  var t = qet.elementTexts(0, els[i]);\n"
			"  for (var k = 0; k < t.length; k++)\n"
			"    if (t[k].indexOf('175 A MAIN') >= 0) { g = qet.elementTextGeometry(0, els[i], k); break; }\n"
			"}\n"
			"qet.log('PROBE ' + JSON.stringify({g: g}));\n"), project)
			.value(QStringLiteral("g")).toObject();
	}

	static QRectF rectOf(const QJsonObject &b)
	{
		return QRectF(QPointF(b.value(QStringLiteral("left")).toDouble(),
							  b.value(QStringLiteral("top")).toDouble()),
					  QPointF(b.value(QStringLiteral("right")).toDouble(),
							  b.value(QStringLiteral("bottom")).toDouble()));
	}

private slots:
	void initTestCase()
	{
		QVERIFY(m_dir.isValid());
		QVERIFY(QFile::exists(QStringLiteral(QET_TEST_BINARY_PATH)));
	}

	/// A symbol's lines lie inside its box, and turn with it.
	void outlineInsideTheSymbolAndTurned()
	{
		const QJsonObject r = run(QStringLiteral(
			"var el = qet.elementUuids(0)[0];\n"
			"var before = {g: qet.elementGeometry(0, el), o: qet.elementOutline(0, el)};\n"
			"qet.rotateElement(0, el, 90);\n"
			"var after = {g: qet.elementGeometry(0, el), o: qet.elementOutline(0, el)};\n"
			"qet.log('PROBE ' + JSON.stringify({before: before, after: after,\n"
			"  unknown: qet.elementOutline(0, '{00000000-0000-0000-0000-000000000001}'),\n"
			"  badFolio: qet.elementOutline(99, el)}));\n"));
		QVERIFY2(!r.isEmpty(), "the script logged nothing");
		QSizeF extent[2];
		int k = 0;
		for (const QString &when : {QStringLiteral("before"), QStringLiteral("after")}) {
			const QJsonObject o = r.value(when).toObject();
			const QJsonObject g = o.value(QStringLiteral("g")).toObject();
			const QJsonArray lines = o.value(QStringLiteral("o")).toArray();
			QVERIFY2(!lines.isEmpty(), qPrintable(when));
			QRectF drawn;
			for (const QJsonValue &v : lines) {
				const QJsonArray l = v.toArray();
				QCOMPARE(l.size(), 4);
				for (int i = 0; i < 4; i += 2) {
					const QPointF p(l.at(i).toDouble(), l.at(i + 1).toDouble());
					QVERIFY2(p.x() >= g.value(QStringLiteral("left")).toDouble() - 1
							 && p.x() <= g.value(QStringLiteral("right")).toDouble() + 1
							 && p.y() >= g.value(QStringLiteral("top")).toDouble() - 1
							 && p.y() <= g.value(QStringLiteral("bottom")).toDouble() + 1,
							 qPrintable(when));
					drawn |= QRectF(p, QSizeF(0.001, 0.001));
				}
			}
			extent[k++] = drawn.size();
		}
			// a quarter turn swaps the drawing's width and height
		QVERIFY(qAbs(extent[0].width() - extent[1].height()) < 0.5);
		QVERIFY(qAbs(extent[0].height() - extent[1].width()) < 0.5);
		QVERIFY(r.value(QStringLiteral("unknown")).toArray().isEmpty());
		QVERIFY(r.value(QStringLiteral("badFolio")).toArray().isEmpty());
	}

	/// Parts that show nothing on paper are not lines of the symbol.
	void outlineLeavesOutWhatIsNotDrawn()
	{
		const QJsonObject r = run(QStringLiteral(
			"var el = qet.addElement(0, 'common://custom/parts.elmt', 400, 400);\n"
			"qet.log('PROBE ' + JSON.stringify({el: el, o: el ? qet.elementOutline(0, el) : null}));\n"));
		QVERIFY2(!r.value(QStringLiteral("el")).toString().isEmpty(), "the symbol was not placed");
		const QJsonArray lines = r.value(QStringLiteral("o")).toArray();
			// the black line only, where it was placed
		QCOMPARE(lines.size(), 1);
		const QJsonArray l = lines.at(0).toArray();
		QCOMPARE(l.at(0).toDouble(), l.at(2).toDouble());
		QCOMPARE(qAbs(l.at(1).toDouble() - l.at(3).toDouble()), 40.0);
	}

	/// A symbol text's ink lies inside its box, without the margin, and
	/// turns with it.
	void textInkInsideItsBoxAndTurned()
	{
		const QJsonObject r = run(QStringLiteral(
			"var el = qet.elementUuids(0)[0];\n"
			"var i = qet.addElementText(0, el, 'text', 'MMMMMMMMMM', 0, 0);\n"
			"qet.setElementTextProperty(0, el, i, 'size', '9');\n"
			"var flat = qet.elementTextGeometry(0, el, i);\n"
			"qet.setElementTextProperty(0, el, i, 'rotation', '90');\n"
			"var turned = qet.elementTextGeometry(0, el, i);\n"
			"qet.setElementTextProperty(0, el, i, 'rotation', '45');\n"
			"var slant = qet.elementTextGeometry(0, el, i);\n"
			"qet.setElementTextProperty(0, el, i, 'text', '   ');\n"
			"qet.log('PROBE ' + JSON.stringify({flat: flat, turned: turned, slant: slant,\n"
			"  blank: qet.elementTextGeometry(0, el, i)}));\n"));
		QVERIFY2(!r.isEmpty(), "the script logged nothing");
		auto rect = [](const QJsonObject &b) {
			return QRectF(QPointF(b.value(QStringLiteral("left")).toDouble(),
								  b.value(QStringLiteral("top")).toDouble()),
						  QPointF(b.value(QStringLiteral("right")).toDouble(),
								  b.value(QStringLiteral("bottom")).toDouble()));
		};
		for (const QString &when : {QStringLiteral("flat"), QStringLiteral("turned")}) {
			const QJsonObject g = r.value(when).toObject();
			const QRectF box = rect(g), ink = rect(g.value(QStringLiteral("ink")).toObject());
			QVERIFY2(ink.width() > 0 && ink.height() > 0, qPrintable(when));
			QVERIFY2(box.adjusted(-0.5, -0.5, 0.5, 0.5).contains(ink), qPrintable(when));
				// the margin and the line spacing are not ink
			QVERIFY2(ink.width() < box.width() - 4 && ink.height() < box.height() - 4,
					 qPrintable(when));
			if (when == QLatin1String("flat"))
				QVERIFY(ink.width() > 3 * ink.height());
			else
				QVERIFY(ink.height() > 3 * ink.width());
		}
		QVERIFY(!r.value(QStringLiteral("blank")).toObject().contains(QStringLiteral("ink")));
			// a quarter turn is still exact; a slant is not
		QVERIFY(!r.value(QStringLiteral("flat")).toObject().contains(QStringLiteral("slanted")));
		QVERIFY(!r.value(QStringLiteral("turned")).toObject().contains(QStringLiteral("slanted")));
		QVERIFY(r.value(QStringLiteral("slant")).toObject().value(QStringLiteral("slanted")).toBool());
	}

	/// A text cut to a fixed height draws only the lines its box holds:
	/// the ink stops there too.
	void inkOfATextCutToItsHeight()
	{
		const QString project = fixtureWith(QStringLiteral("cut.qet"), {
			{"<text>175 A MAIN</text>", "<text>175 A MAIN\nSECOND LINE\nTHIRD LINE</text>"},
			{"uuid=\"{7c64eaac-f664-5ae1-a721-928c337105fc}\"",
			 "uuid=\"{7c64eaac-f664-5ae1-a721-928c337105fc}\" text_height=\"12\""}});
		QVERIFY(!project.isEmpty());
		const QJsonObject g = mainBreakerText(project);
		QVERIFY2(!g.isEmpty(), "the text was not found");
		const QRectF box = rectOf(g), ink = rectOf(g.value(QStringLiteral("ink")).toObject());
		QVERIFY(!ink.isEmpty());
		QVERIFY2(ink.bottom() <= box.bottom() + 0.01,
				 qPrintable(QStringLiteral("ink to %1, box to %2").arg(ink.bottom()).arg(box.bottom())));
	}

	/// A right-aligned text in a fixed width: the ink is at the right.
	void inkOfARightAlignedText()
	{
		const QString project = fixtureWith(QStringLiteral("right.qet"), {
			{"Halignment=\"AlignLeft\" uuid=\"{7c64eaac-f664-5ae1-a721-928c337105fc}\"",
			 "Halignment=\"AlignRight\" uuid=\"{7c64eaac-f664-5ae1-a721-928c337105fc}\""},
			{"uuid=\"{7c64eaac-f664-5ae1-a721-928c337105fc}\" y=\"7.5\" rotation=\"0\" Valignment=\"AlignTop\" x=\"9.3\" frame=\"false\" text_width=\"-1\"",
			 "uuid=\"{7c64eaac-f664-5ae1-a721-928c337105fc}\" y=\"7.5\" rotation=\"0\" Valignment=\"AlignTop\" x=\"9.3\" frame=\"false\" text_width=\"300\""}});
		QVERIFY(!project.isEmpty());
		const QJsonObject g = mainBreakerText(project);
		QVERIFY2(!g.isEmpty(), "the text was not found");
		const QRectF box = rectOf(g), ink = rectOf(g.value(QStringLiteral("ink")).toObject());
		QVERIFY(box.width() > 250);
		QVERIFY2(box.right() - ink.right() < 15 && ink.left() - box.left() > 150,
				 qPrintable(QStringLiteral("box %1-%2, ink %3-%4").arg(box.left()).arg(box.right())
							.arg(ink.left()).arg(ink.right())));
	}

	/// A framed text's frame is part of what it draws.
	void inkOfAFramedTextHoldsItsFrame()
	{
		const QJsonObject plain = mainBreakerText(fixtureWith(QStringLiteral("plain.qet"), {}));
		const QJsonObject framed = mainBreakerText(fixtureWith(QStringLiteral("framed.qet"), {
			{"uuid=\"{7c64eaac-f664-5ae1-a721-928c337105fc}\" y=\"7.5\" rotation=\"0\" Valignment=\"AlignTop\" x=\"9.3\" frame=\"false\"",
			 "uuid=\"{7c64eaac-f664-5ae1-a721-928c337105fc}\" y=\"7.5\" rotation=\"0\" Valignment=\"AlignTop\" x=\"9.3\" frame=\"true\""}}));
		QVERIFY(!plain.isEmpty() && !framed.isEmpty());
		const QRectF a = rectOf(plain.value(QStringLiteral("ink")).toObject());
		const QRectF b = rectOf(framed.value(QStringLiteral("ink")).toObject());
		QVERIFY2(b.contains(a) && b.width() > a.width() + 1 && b.height() > a.height() + 1,
				 qPrintable(QStringLiteral("plain %1x%2, framed %3x%4")
							.arg(a.width()).arg(a.height()).arg(b.width()).arg(b.height())));
	}

	/// In a project shown in another language, the words drawn are measured.
	void inkOfATranslatedText()
	{
			// words, not an identifier: those are never translated
		const QPair<QByteArray, QByteArray> words{"<text>175 A MAIN</text>",
												  "<text>Main switch 175 A MAIN</text>"};
		const QJsonObject plain = mainBreakerText(fixtureWith(QStringLiteral("words.qet"), {words}));
		const QJsonObject shown = mainBreakerText(fixtureWith(QStringLiteral("lang.qet"), {words,
			{"version=\"0.100.1\">",
			 "version=\"0.100.1\">\n<languages source=\"en\" active=\"de\"><language code=\"en\"/>"
			 "<language code=\"de\"/><phrase source=\"Main switch 175 A MAIN\">"
			 "<text language=\"de\" value=\"Hauptschalter einhundertfuenfundsiebzig Ampere 175 A MAIN\"/>"
			 "</phrase></languages>"}}));
		QVERIFY(!plain.isEmpty() && !shown.isEmpty());
			// laid out at the source's width, the longer words take more
			// lines: the ink is far bigger, below the item's own box
		const QRectF a = rectOf(plain.value(QStringLiteral("ink")).toObject());
		const QRectF b = rectOf(shown.value(QStringLiteral("ink")).toObject());
		QVERIFY2(b.width() * b.height() > 2 * a.width() * a.height(),
				 qPrintable(QStringLiteral("source %1x%2, shown %3x%4")
							.arg(a.width()).arg(a.height()).arg(b.width()).arg(b.height())));
	}

	/// A wire's text is where it is drawn, beside the wire; none when hidden.
	void wireTextBesideItsWire()
	{
		const QJsonObject r = run(QStringLiteral(
			"var w = qet.conductorUuids(0)[0];\n"
			"qet.setConductorPropertyByUuid(0, w, 'num', 'W123');\n"
			"qet.setConductorPropertyByUuid(0, w, 'displaytext', 'true');\n"
			"var shown = qet.conductorTextGeometry(0, w);\n"
			"var path = qet.conductorPath(0, w);\n"
			"qet.setConductorPropertyByUuid(0, w, 'displaytext', 'false');\n"
			"qet.log('PROBE ' + JSON.stringify({shown: shown, path: path,\n"
			"  hidden: qet.conductorTextGeometry(0, w),\n"
			"  unknown: qet.conductorTextGeometry(0, '{00000000-0000-0000-0000-000000000001}')}));\n"));
		QVERIFY2(!r.isEmpty(), "the script logged nothing");
		const QJsonObject b = r.value(QStringLiteral("shown")).toObject();
		const QRectF box(QPointF(b.value(QStringLiteral("left")).toDouble(),
								 b.value(QStringLiteral("top")).toDouble()),
						 QPointF(b.value(QStringLiteral("right")).toDouble(),
								 b.value(QStringLiteral("bottom")).toDouble()));
		QVERIFY(box.width() > 5 && box.height() > 5);
		QVERIFY(box.width() < 60 && box.height() < 60);   // four characters, no margin
			// beside one of the wire's segments
		const QJsonArray path = r.value(QStringLiteral("path")).toArray();
		QVERIFY(path.size() >= 2);
		qreal nearest = 1e9;
		const QPointF c = box.center();
		for (int i = 1; i < path.size(); ++i) {
			const QPointF a(path.at(i - 1).toObject().value(QStringLiteral("x")).toDouble(),
							path.at(i - 1).toObject().value(QStringLiteral("y")).toDouble());
			const QPointF b(path.at(i).toObject().value(QStringLiteral("x")).toDouble(),
							path.at(i).toObject().value(QStringLiteral("y")).toDouble());
			const QPointF d = b - a;
			const qreal len2 = d.x() * d.x() + d.y() * d.y();
			const qreal t = len2 > 0 ? qBound(0.0, QPointF::dotProduct(c - a, d) / len2, 1.0) : 0;
			nearest = qMin(nearest, QLineF(a + t * d, c).length());
		}
		QVERIFY2(nearest < 30, qPrintable(QString::number(nearest)));
		QVERIFY(r.value(QStringLiteral("hidden")).toObject().isEmpty());
		QVERIFY(r.value(QStringLiteral("unknown")).toObject().isEmpty());
	}

	/// A cable marker across a wire draws its designation, its type and the
	/// colour of the core, beside the crossing.
	void cableTextsOfAMarker()
	{
		const QJsonObject r = run(QStringLiteral(
			// a wire running straight down, long enough to cross
			"var cross = null;\n"
			"var ws = qet.conductorUuids(0);\n"
			"for (var i = 0; i < ws.length && !cross; i++) {\n"
			"  var p = qet.conductorPath(0, ws[i]), a = p[0], b = p[p.length - 1];\n"
			"  if (p.every(function (q) { return q.x === a.x; }) && Math.abs(b.y - a.y) >= 30)\n"
			"    cross = {x: a.x, y: Math.round((a.y + b.y) / 2)};\n"
			"}\n"
			"var before = qet.cableTextGeometry(0);\n"
			"var c = qet.addCable(0, '-W9', '3G1.5', ['BN', 'BU', 'BK'], '',\n"
			"                     cross.x - 30, cross.y, cross.x + 30, cross.y);\n"
			"qet.log('PROBE ' + JSON.stringify({cross: cross, cable: c, before: before,\n"
			"  after: qet.cableTextGeometry(0), badFolio: qet.cableTextGeometry(99)}));\n"));
		QVERIFY2(!r.isEmpty(), "the script logged nothing");
		QVERIFY(!r.value(QStringLiteral("cable")).toString().isEmpty());
		const QJsonArray after = r.value(QStringLiteral("after")).toArray();
		const int before = r.value(QStringLiteral("before")).toArray().size();
		const QPointF cross(r.value(QStringLiteral("cross")).toObject().value(QStringLiteral("x")).toDouble(),
							r.value(QStringLiteral("cross")).toObject().value(QStringLiteral("y")).toDouble());
		QHash<QString, int> kinds;
		for (int i = before; i < after.size(); ++i) {
			const QJsonObject t = after.at(i).toObject();
			QCOMPARE(t.value(QStringLiteral("cable")).toString(),
					 r.value(QStringLiteral("cable")).toString());
			const QRectF box(QPointF(t.value(QStringLiteral("left")).toDouble(),
									 t.value(QStringLiteral("top")).toDouble()),
							 QPointF(t.value(QStringLiteral("right")).toDouble(),
									 t.value(QStringLiteral("bottom")).toDouble()));
			QVERIFY(box.width() > 0 && box.height() > 0);
			const QString what = t.value(QStringLiteral("what")).toString();
			kinds[what]++;
			if (what == QLatin1String("core")) {
					// turned a quarter, and its ink only: two capitals stand
				// about twice as tall as they are wide (with the font's
				// line spacing, about 1.2)
				QVERIFY2(box.height() > 1.6 * box.width(),
						 qPrintable(QStringLiteral("%1 x %2").arg(box.width()).arg(box.height())));
				QVERIFY(qAbs(box.center().x() - cross.x()) < 20);
				QVERIFY(box.bottom() <= cross.y() + 1);
			}
		}
		QCOMPARE(kinds.value(QStringLiteral("core")), 1);
		QVERIFY(kinds.value(QStringLiteral("label")) >= 1);
		QCOMPARE(kinds.value(QStringLiteral("type")), 1);
		QVERIFY(r.value(QStringLiteral("badFolio")).toArray().isEmpty());
	}
};

QTEST_APPLESS_MAIN(tst_scriptdrawngeometry)

#include "tst_scriptdrawngeometry.moc"
