// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include "qettesttimeout.h"

// qet.setConductorPathBetween(): an importer gives a conductor the path its
// source drawing had, through the corners in between. Corners a hair off a
// straight line still give straight segments; corners that do not make
// horizontal and vertical segments leave the path as it was ("kept"); a
// corner that is not x,y or a pair of terminals no conductor joins is
// refused. Runs a script through the real binary's --run.
class tst_scriptconductorpath : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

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

	void pathThroughCorners()
	{
		const QJsonObject r = run(QStringLiteral(
			"var p = 'embed://import/probe/v2_fuse.elmt';\n"
			"var a = qet.addElement(0, p, 400, 300);\n"
			"var b = qet.addElement(0, p, 600, 500);\n"
			"qet.addConductor(0, a, 1, b, 0);\n"
			"var pa = qet.terminalPosition(0, a, 1), pb = qet.terminalPosition(0, b, 0);\n"
			"var mid = Math.round((pa.y + pb.y) / 2);\n"
				// the second corner half a unit off the first one's y
			"var corners = pa.x + ',' + mid + ';' + pb.x + ',' + (mid + 0.5);\n"
			"var set = qet.setConductorPathBetween(0, a, 1, b, 0, corners);\n"
			"var segs = qet.conductorSegments(0, a, 1);\n"
			"var reversed = qet.setConductorPathBetween(0, b, 0, a, 1, pb.x + ',' + (mid + 20) + ';' + pa.x + ',' + (mid + 20));\n"
			"var segs2 = qet.conductorSegments(0, a, 1);\n"
			"var kept = qet.setConductorPathBetween(0, a, 1, b, 0, (pa.x + 50) + ',' + (pa.y + 50));\n"
			"var segs3 = qet.conductorSegments(0, a, 1);\n"
				// the last corner up to one unit off the far terminal's x
			"var near = [0, 0.3, 0.7, 1.0].map(function (d) {\n"
			"  return qet.setConductorPathBetween(0, a, 1, b, 0,\n"
			"    pa.x + ',' + (mid + 40) + ';' + (pb.x + d) + ',' + (mid + 40)); });\n"
			"qet.log('PROBE ' + JSON.stringify({set: set, segs: segs, mid: mid, reversed: reversed,\n"
			"  segs2: segs2, kept: kept, segs3: segs3, near: near,\n"
			"  junk: qet.setConductorPathBetween(0, a, 1, b, 0, 'one,two'),\n"
			"  none: qet.setConductorPathBetween(0, a, 0, b, 1, '')}));\n"));
		QVERIFY2(!r.isEmpty(), "the script logged nothing");

		QCOMPARE(r.value(QStringLiteral("set")).toString(), QStringLiteral("set"));
		const QJsonArray segs = r.value(QStringLiteral("segs")).toArray();
		QCOMPARE(segs.size(), 3);
		const QString mid = QString::number(r.value(QStringLiteral("mid")).toInt());
		const QString across = segs.at(1).toString();
		QVERIFY2(across.contains(QStringLiteral("horizontal")), qPrintable(across));
			// both ends of the middle segment on the first corner's y: snapped
		QVERIFY2(across.contains(QStringLiteral(",%1)-(").arg(mid))
				 && across.contains(QStringLiteral(",%1) ").arg(mid)), qPrintable(across + QStringLiteral(" | ") + mid));

			// given from the far end, the corners still apply in order
		QCOMPARE(r.value(QStringLiteral("reversed")).toString(), QStringLiteral("set"));
		const QString across2 = r.value(QStringLiteral("segs2")).toArray().at(1).toString();
		QVERIFY2(across2.contains(QStringLiteral(",%1)-(").arg(r.value(QStringLiteral("mid")).toInt() + 20)),
				 qPrintable(across2));

			// a diagonal: the conductor keeps the path it had
		QCOMPARE(r.value(QStringLiteral("kept")).toString(), QStringLiteral("kept"));
		QCOMPARE(r.value(QStringLiteral("segs3")).toArray(), r.value(QStringLiteral("segs2")).toArray());

			// a corner a hair off the far terminal is put onto it
		const QJsonArray near = r.value(QStringLiteral("near")).toArray();
		QCOMPARE(near.size(), 4);
		for (const QJsonValue &v : near)
			QCOMPARE(v.toString(), QStringLiteral("set"));

		QCOMPARE(r.value(QStringLiteral("junk")).toString(), QString());
		QCOMPARE(r.value(QStringLiteral("none")).toString(), QString());
	}

		// Corners as an assistant writes them: space between pairs, the
		// terminals' own points at either end, "x, y" with a space.
	void cornerFormats()
	{
		const QJsonObject r = run(QStringLiteral(
			"var p = 'embed://import/probe/v2_fuse.elmt';\n"
			"var a = qet.addElement(0, p, 400, 300);\n"
			"var b = qet.addElement(0, p, 600, 500);\n"
			"qet.addConductor(0, a, 1, b, 0);\n"
			"var pa = qet.terminalPosition(0, a, 1), pb = qet.terminalPosition(0, b, 0);\n"
			"var mid = Math.round((pa.y + pb.y) / 2);\n"
			"var c1 = pa.x + ',' + mid, c2 = pb.x + ',' + mid;\n"
			"function segs() { return qet.conductorSegments(0, a, 1); }\n"
			"var out = {};\n"
			"out.semi = qet.setConductorPathBetween(0, a, 1, b, 0, c1 + ';' + c2); out.semiSegs = segs();\n"
			"out.space = qet.setConductorPathBetween(0, a, 1, b, 0, c1 + ' ' + c2); out.spaceSegs = segs();\n"
			"out.spaced = qet.setConductorPathBetween(0, a, 1, b, 0, pa.x + ', ' + mid + ' ; ' + pb.x + ', ' + mid); out.spacedSegs = segs();\n"
			"out.ends = qet.setConductorPathBetween(0, a, 1, b, 0, pa.x + ',' + pa.y + ';' + c1 + ';' + c2 + ';' + pb.x + ',' + pb.y); out.endsSegs = segs();\n"
			"out.junk = qet.setConductorPathBetween(0, a, 1, b, 0, '1,2,3');\n"
			"qet.log('PROBE ' + JSON.stringify(out));\n"));
		QVERIFY2(!r.isEmpty(), "the script logged nothing");
		const QJsonArray ref = r.value(QStringLiteral("semiSegs")).toArray();
		QCOMPARE(ref.size(), 3);
		for (const char *k : {"space", "spaced", "ends"}) {
			QCOMPARE(r.value(QString::fromLatin1(k)).toString(), QStringLiteral("set"));
			QCOMPARE(r.value(QString::fromLatin1(k) + QStringLiteral("Segs")).toArray(), ref);
		}
		QCOMPARE(r.value(QStringLiteral("junk")).toString(), QString());
	}

		// The same wire by its uuid: segments, move, route.
	void byUuid()
	{
		const QJsonObject r = run(QStringLiteral(
			"var p = 'embed://import/probe/v2_fuse.elmt';\n"
			"var a = qet.addElement(0, p, 400, 300);\n"
			"var b = qet.addElement(0, p, 600, 500);\n"
			"var had = qet.conductorUuids(0);\n"
			"qet.addConductor(0, a, 1, b, 0);\n"
			"var u = qet.conductorUuids(0).filter(function (x) { return had.indexOf(x) < 0; })[0];\n"
			"var pa = qet.terminalPosition(0, a, 1), pb = qet.terminalPosition(0, b, 0);\n"
			"var mid = Math.round((pa.y + pb.y) / 2);\n"
			"qet.setConductorPathBetween(0, a, 1, b, 0, pa.x + ',' + mid + ';' + pb.x + ',' + mid);\n"
			"var out = {same: JSON.stringify(qet.conductorSegmentsByUuid(0, u)) == JSON.stringify(qet.conductorSegments(0, a, 1))};\n"
			"out.before = qet.conductorSegmentsByUuid(0, u);\n"
			"out.moved = qet.moveConductorSegmentByUuid(0, u, 1, 0, 20);\n"
			"out.after = qet.conductorSegmentsByUuid(0, u);\n"
			"out.staticMove = qet.moveConductorSegmentByUuid(0, u, 0, 0, 20);\n"
			"out.badIndex = qet.moveConductorSegmentByUuid(0, u, 9, 0, 20);\n"
			"out.routed = qet.routeConductorByUuid(0, u);\n"
			"out.badUuid = qet.routeConductorByUuid(0, '{00000000-0000-0000-0000-000000000001}');\n"
			"out.junkUuid = qet.routeConductorByUuid(0, 'not a uuid');\n"
			"out.badSegs = qet.conductorSegmentsByUuid(0, '{00000000-0000-0000-0000-000000000001}');\n"
			"qet.log('PROBE ' + JSON.stringify(out));\n"));
		QVERIFY2(!r.isEmpty(), "the script logged nothing");
		QVERIFY(r.value(QStringLiteral("same")).toBool());
		QVERIFY(r.value(QStringLiteral("moved")).toBool());
		QVERIFY(r.value(QStringLiteral("before")).toArray() != r.value(QStringLiteral("after")).toArray());
		QVERIFY(!r.value(QStringLiteral("staticMove")).toBool());
		QVERIFY(!r.value(QStringLiteral("badIndex")).toBool());
		const QString routed = r.value(QStringLiteral("routed")).toString();
		QVERIFY2(routed == QStringLiteral("routed") || routed == QStringLiteral("no-route"), qPrintable(routed));
		QCOMPARE(r.value(QStringLiteral("badUuid")).toString(), QString());
		QCOMPARE(r.value(QStringLiteral("junkUuid")).toString(), QString());
		QCOMPARE(r.value(QStringLiteral("badSegs")).toArray().size(), 0);
	}

		// Three wires routed together: one call, one undo step.
	void routeGroup()
	{
		const QJsonObject r = run(QStringLiteral(
			"var p = 'embed://import/probe/v2_fuse.elmt';\n"
			"var top = [0, 1, 2].map(function (k) { return qet.addElement(0, p, 400 + 60 * k, 300); });\n"
			"var low = [0, 1, 2].map(function (k) { return qet.addElement(0, p, 560 + 60 * k, 500); });\n"
			"var had = qet.conductorUuids(0);\n"
			"for (var k = 0; k < 3; ++k) qet.addConductor(0, top[k], 1, low[k], 0);\n"
			"var us = qet.conductorUuids(0).filter(function (x) { return had.indexOf(x) < 0; });\n"
			"var segs = function () { return us.map(function (u) { return qet.conductorSegmentsByUuid(0, u); }); };\n"
			"var before = JSON.stringify(segs());\n"
			"var out = {three: us.length};\n"
			"out.routed = qet.routeConductorsByUuid(0, us);\n"
			"out.changed = JSON.stringify(segs()) != before;\n"
			"qet.undo();\n"
			"out.oneUndo = JSON.stringify(segs()) == before;\n"
			"out.empty = qet.routeConductorsByUuid(0, []);\n"
			"out.bad = qet.routeConductorsByUuid(0, [us[0], '{00000000-0000-0000-0000-000000000001}']);\n"
			"out.twice = qet.routeConductorsByUuid(0, [us[0], us[0]]);\n"
			"out.afterBad = JSON.stringify(segs()) == before;\n"
			"qet.log('PROBE ' + JSON.stringify(out));\n"));
		QVERIFY2(!r.isEmpty(), "the script logged nothing");
		QCOMPARE(r.value(QStringLiteral("three")).toInt(), 3);
		QCOMPARE(r.value(QStringLiteral("routed")).toString(), QStringLiteral("routed"));
		QVERIFY(r.value(QStringLiteral("changed")).toBool());
		QVERIFY2(r.value(QStringLiteral("oneUndo")).toBool(), "one undo did not restore all three wires");
		QCOMPARE(r.value(QStringLiteral("empty")).toString(), QStringLiteral("routed"));
		QCOMPARE(r.value(QStringLiteral("bad")).toString(), QString());
		QCOMPARE(r.value(QStringLiteral("twice")).toString(), QString());
		QVERIFY(r.value(QStringLiteral("afterBad")).toBool());
	}
};

QTEST_APPLESS_MAIN(tst_scriptconductorpath)

#include "tst_scriptconductorpath.moc"
