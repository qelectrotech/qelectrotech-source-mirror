// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>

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
	QJsonObject run(const QString &script)
	{
		const QString path = m_dir.filePath(QStringLiteral("probe.js"));
		const QString home = m_dir.filePath(QStringLiteral("home"));
		QDir().mkpath(home);
		QFile f(path);
		if (!f.open(QIODevice::WriteOnly)) return {};
		f.write(script.toUtf8());
		f.close();

		QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
		env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
		env.insert(QStringLiteral("QET_ENABLE_SCRIPTING"), QStringLiteral("1"));
		env.insert(QStringLiteral("HOME"), home);
		env.insert(QStringLiteral("XDG_CONFIG_HOME"), home + QStringLiteral("/config"));
		env.insert(QStringLiteral("XDG_DATA_HOME"), home + QStringLiteral("/data"));
		QProcess proc;
		proc.setProcessEnvironment(env);
		proc.start(QStringLiteral(QET_TEST_BINARY_PATH),
				   {QStringLiteral("--run"), path,
					QFINDTESTDATA("fixtures/qet_bug_repro_resaved.qet")});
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
			"qet.setElementTextProperty(0, el, i, 'text', '   ');\n"
			"qet.log('PROBE ' + JSON.stringify({flat: flat, turned: turned,\n"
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
			"var c = qet.addCable(0, '-W9', '3G1.5', ['BN', 'BU', 'GNYE'], '',\n"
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
					// turned a quarter: taller than wide, beside the crossing
				QVERIFY(box.height() > box.width());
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
