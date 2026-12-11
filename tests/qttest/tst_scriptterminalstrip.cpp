// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTemporaryDir>
#include "qettesttimeout.h"

// The terminal strip methods a script was missing (issue #2047), through the
// real binary's --run on perceuse.qet: rename a strip, take a terminal out,
// read each terminal's level, bridge, type and function, set the type and
// function, ungroup and unbridge, and put the strip's drawing on a folio.
// Each one pushes the undo step the terminal strip editor pushes.
class tst_scriptterminalstrip : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

	QJsonObject run(const QString &script, const QString &project)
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
		env.insert(QStringLiteral("TMPDIR"), m_dir.path());
		QProcess proc;
		proc.setProcessEnvironment(env);
		proc.start(QStringLiteral(QET_TEST_BINARY_PATH),
				   {QStringLiteral("--common-elements-dir=" QET_ELEMENTS_DIR "/"),
					QStringLiteral("--run"), path, project});
		if (!proc.waitForFinished(QetTest::timeout(120000))) return {};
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

	void editsAStripFromAScript()
	{
		const QString saved = m_dir.filePath(QStringLiteral("saved.qet"));
		const QJsonObject r = run(QStringLiteral(
			"var P = 'common://10_electric/10_allpole/130_terminals_terminal_strips/borne_2.elmt';\n"
			"var out = {};\n"
			"var t = [];\n"
			"for (var i = 0; i < 4; i++) t.push(qet.addElement(0, P, 100 + i * 60, 600));\n"
			"var s = qet.addTerminalStrip('=A', '+B', 'X1');\n"
			"for (var i = 0; i < 4; i++) qet.addTerminalToStrip(s, 0, t[i]);\n"
			// The order of the real terminals follows the strip's layout and
			// changes when it does: always look a terminal up by its symbol
			"function rows() { return qet.stripTerminals(s); }\n"
			"function at(uuid) {\n"
			"  var r = rows();\n"
			"  for (var i = 0; i < r.length; i++) if (r[i].element === uuid) return r[i];\n"
			"  return null;\n"
			"}\n"
			"out.first = rows();\n"
			"out.uuids = t;\n"
			// the strip's properties, one undo step each
			"out.renamed = qet.setTerminalStripProperty(s, 'name', 'XQ47');\n"
			"out.name = qet.terminalStripProperty(s, 'name');\n"
			"out.unchanged = qet.setTerminalStripProperty(s, 'name', 'XQ47');\n"
			"out.badProperty = qet.setTerminalStripProperty(s, 'colour', 'red');\n"
			"out.badStrip = qet.setTerminalStripProperty(99, 'name', 'X3');\n"
			"qet.undo();\n"
			"out.nameAfterUndo = qet.terminalStripProperty(s, 'name');\n"
			"qet.redo();\n"
			"out.comment = qet.setTerminalStripProperty(s, 'comment', 'cabinet door');\n"
			"out.commentRead = qet.terminalStripProperty(s, 'comment');\n"
			// type and function
			"out.setType = qet.setStripTerminalProperty(s, at(t[0]).index, 'type', 'fuse');\n"
			"out.setFunction = qet.setStripTerminalProperty(s, at(t[1]).index, 'function', 'neutral');\n"
			"out.badType = qet.setStripTerminalProperty(s, 0, 'type', 'fuze');\n"
			"out.badFunction = qet.setStripTerminalProperty(s, 0, 'function', 'earth');\n"
			"out.typeRead = at(t[0]).type;\n"
			"out.functionRead = at(t[1]).function;\n"
			"out.otherType = at(t[2]).type;\n"
			"qet.undo();\n"
			"out.functionAfterUndo = at(t[1]).function;\n"
			"qet.redo();\n"
			// bridge, then unbridge
			"out.bridged = qet.bridgeTerminals(s, [at(t[0]).index, at(t[1]).index]);\n"
			"out.bridge0 = at(t[0]).bridge;\n"
			"out.bridge1 = at(t[1]).bridge;\n"
			"out.bridge2 = at(t[2]).bridge;\n"
			"out.automatic = at(t[0]).automaticBridge;\n"
			"out.removeBridged = qet.removeTerminalFromStrip(s, at(t[0]).index);\n"
			"out.afterRemoveBridged = rows().length;\n"
			"out.unbridgeNotBridged = qet.unbridgeTerminals(s, [at(t[2]).index]);\n"
			"out.unbridged = qet.unbridgeTerminals(s, [at(t[0]).index, at(t[1]).index]);\n"
			"out.bridgeAfter = at(t[0]).bridge + at(t[1]).bridge;\n"
			// group, then ungroup
			"out.grouped = qet.groupTerminals(s, [at(t[2]).index, at(t[3]).index]);\n"
			"out.groupedCount = at(t[2]).terminalsAtPosition;\n"
			"out.samePosition = at(t[2]).position === at(t[3]).position;\n"
			"out.levels = [at(t[2]).level, at(t[3]).level].sort();\n"
			"out.ungroupAlone = qet.ungroupTerminals(s, [at(t[0]).index]);\n"
			"out.ungrouped = qet.ungroupTerminals(s, [at(t[3]).index]);\n"
			"out.ungroupedCount = at(t[2]).terminalsAtPosition;\n"
			// take one out, and back with undo
			"out.removed = qet.removeTerminalFromStrip(s, at(t[3]).index);\n"
			"out.afterRemove = rows().length;\n"
			"out.removedGone = at(t[3]) === null;\n"
			"out.badIndex = qet.removeTerminalFromStrip(s, 42);\n"
			"qet.undo();\n"
			"out.afterRemoveUndo = rows().length;\n"
			"out.backAlone = at(t[3]) !== null && at(t[3]).terminalsAtPosition === 1;\n"
			"out.backType = at(t[0]).type;\n"
			"qet.redo();\n"
			// the strip's drawing on the folio
			"out.drawing = qet.addTerminalStripDrawing(0, s, 100, 100);\n"
			"out.drawingBadStrip = qet.addTerminalStripDrawing(0, 99, 100, 100);\n"
			"out.drawingBadFolio = qet.addTerminalStripDrawing(99, s, 100, 100);\n"
			"out.saved = qet.save('%SAVED%');\n"
			"qet.log('PROBE ' + JSON.stringify(out));\n")
				.replace(QStringLiteral("%SAVED%"), saved),
			QStringLiteral(QET_EXAMPLES_DIR "/perceuse.qet"));

		QVERIFY2(!r.isEmpty(), "the script logged nothing");

			// what a fresh strip of four lone terminals reads
		const QJsonArray first = r.value(QStringLiteral("first")).toArray();
		QCOMPARE(first.size(), 4);
		const QJsonObject row = first.at(0).toObject();
		QCOMPARE(row.value(QStringLiteral("index")).toInt(), 0);
		QVERIFY(r.value(QStringLiteral("uuids")).toArray()
				.contains(row.value(QStringLiteral("element"))));
		QCOMPARE(row.value(QStringLiteral("spare")).toBool(), false);
		QCOMPARE(row.value(QStringLiteral("terminalsAtPosition")).toInt(), 1);
		QCOMPARE(row.value(QStringLiteral("level")).toInt(), 0);
		QCOMPARE(row.value(QStringLiteral("type")).toString(), QStringLiteral("generic"));
		QCOMPARE(row.value(QStringLiteral("function")).toString(), QStringLiteral("generic"));
		QCOMPARE(row.value(QStringLiteral("bridge")).toString(), QString());

		QVERIFY(r.value(QStringLiteral("renamed")).toBool());
		QCOMPARE(r.value(QStringLiteral("name")).toString(), QStringLiteral("XQ47"));
		QVERIFY(r.value(QStringLiteral("unchanged")).toBool());
		QVERIFY(!r.value(QStringLiteral("badProperty")).toBool());
		QVERIFY(!r.value(QStringLiteral("badStrip")).toBool());
		QCOMPARE(r.value(QStringLiteral("nameAfterUndo")).toString(), QStringLiteral("X1"));
		QVERIFY(r.value(QStringLiteral("comment")).toBool());
		QCOMPARE(r.value(QStringLiteral("commentRead")).toString(), QStringLiteral("cabinet door"));

		QVERIFY(r.value(QStringLiteral("setType")).toBool());
		QVERIFY(r.value(QStringLiteral("setFunction")).toBool());
		QVERIFY(!r.value(QStringLiteral("badType")).toBool());
		QVERIFY(!r.value(QStringLiteral("badFunction")).toBool());
		QCOMPARE(r.value(QStringLiteral("typeRead")).toString(), QStringLiteral("fuse"));
		QCOMPARE(r.value(QStringLiteral("functionRead")).toString(), QStringLiteral("neutral"));
		QCOMPARE(r.value(QStringLiteral("otherType")).toString(), QStringLiteral("generic"));
		QCOMPARE(r.value(QStringLiteral("functionAfterUndo")).toString(), QStringLiteral("generic"));

		QVERIFY(r.value(QStringLiteral("bridged")).toBool());
		const QString bridge = r.value(QStringLiteral("bridge0")).toString();
		QVERIFY(!bridge.isEmpty());
		QCOMPARE(r.value(QStringLiteral("bridge1")).toString(), bridge);
		QCOMPARE(r.value(QStringLiteral("bridge2")).toString(), QString());
		QCOMPARE(r.value(QStringLiteral("automatic")).toBool(), false);
		QVERIFY(!r.value(QStringLiteral("removeBridged")).toBool());
		QCOMPARE(r.value(QStringLiteral("afterRemoveBridged")).toInt(), 4);
		QVERIFY(!r.value(QStringLiteral("unbridgeNotBridged")).toBool());
		QVERIFY(r.value(QStringLiteral("unbridged")).toBool());
		QCOMPARE(r.value(QStringLiteral("bridgeAfter")).toString(), QString());

		QVERIFY(r.value(QStringLiteral("grouped")).toBool());
		QCOMPARE(r.value(QStringLiteral("groupedCount")).toInt(), 2);
		QVERIFY(r.value(QStringLiteral("samePosition")).toBool());
		QCOMPARE(r.value(QStringLiteral("levels")).toArray(), (QJsonArray{0, 1}));
		QVERIFY(!r.value(QStringLiteral("ungroupAlone")).toBool());
		QVERIFY(r.value(QStringLiteral("ungrouped")).toBool());
		QCOMPARE(r.value(QStringLiteral("ungroupedCount")).toInt(), 1);

		QVERIFY(r.value(QStringLiteral("removed")).toBool());
		QCOMPARE(r.value(QStringLiteral("afterRemove")).toInt(), 3);
		QVERIFY(r.value(QStringLiteral("removedGone")).toBool());
		QVERIFY(!r.value(QStringLiteral("badIndex")).toBool());
		QCOMPARE(r.value(QStringLiteral("afterRemoveUndo")).toInt(), 4);
		QVERIFY(r.value(QStringLiteral("backAlone")).toBool());
		QCOMPARE(r.value(QStringLiteral("backType")).toString(), QStringLiteral("fuse"));

		QVERIFY(r.value(QStringLiteral("drawing")).toBool());
		QVERIFY(!r.value(QStringLiteral("drawingBadStrip")).toBool());
		QVERIFY(!r.value(QStringLiteral("drawingBadFolio")).toBool());

			// the saved project carries the renamed strip and its drawing
		QVERIFY(r.value(QStringLiteral("saved")).toBool());
		QFile file(saved);
		QVERIFY(file.open(QIODevice::ReadOnly));
		const QByteArray xml = file.readAll();
		QCOMPARE(xml.count("<terminal_strip_item>"), 1);
		QVERIFY(xml.contains("<information name=\"name\">XQ47</information>"));
		QVERIFY(xml.contains("<information name=\"comment\">cabinet door</information>"));
	}

		/// A terminal plan placed in one style switched to another, and
		/// back with undo (#2136)
	void changesTheDrawingStyleOfAPlan()
	{
		const QString saved = m_dir.filePath(QStringLiteral("styled.qet"));
		const QJsonObject r = run(QStringLiteral(
			"var P = 'common://10_electric/10_allpole/130_terminals_terminal_strips/borne_2.elmt';\n"
			"var out = {};\n"
			"var s = qet.addTerminalStrip('=A', '+B', 'X1');\n"
			"for (var i = 0; i < 3; i++) qet.addTerminalToStrip(s, 0, qet.addElement(0, P, 100 + i * 60, 600));\n"
			"out.badStyle = qet.addTerminalStripDrawing(0, s, 100, 100, 'realistic');\n"
			"out.placed = qet.addTerminalStripDrawing(0, s, 100, 100, 'realistic_screw');\n"
			"out.placedDefault = qet.addTerminalStripDrawing(0, s, 100, 900);\n"
			"out.before = qet.terminalStripDrawings(0);\n"
			"out.changed = qet.setTerminalStripDrawingStyle(0, 0, 'realistic_push_in');\n"
			"out.after = qet.terminalStripDrawings(0);\n"
			"out.same = qet.setTerminalStripDrawingStyle(0, 0, 'realistic_push_in');\n"
			"out.badName = qet.setTerminalStripDrawingStyle(0, 0, 'drawn');\n"
			"out.badIndex = qet.setTerminalStripDrawingStyle(0, 5, 'schematic');\n"
			"qet.undo();\n"
			"out.undone = qet.terminalStripDrawings(0);\n"
			"qet.redo();\n"
			"out.second = qet.setTerminalStripDrawingStyle(0, 1, 'realistic_screw');\n"
			"out.saved = qet.save('%SAVED%');\n"
			"qet.log('PROBE ' + JSON.stringify(out));\n")
				.replace(QStringLiteral("%SAVED%"), saved),
			QStringLiteral(QET_EXAMPLES_DIR "/perceuse.qet"));

		QVERIFY2(!r.isEmpty(), "the script logged nothing");

		QVERIFY(!r.value(QStringLiteral("badStyle")).toBool());
		QVERIFY(r.value(QStringLiteral("placed")).toBool());
		QVERIFY(r.value(QStringLiteral("placedDefault")).toBool());

		const auto style_of = [&r](const char *key, int index) {
			return r.value(QLatin1String(key)).toArray().at(index).toString()
					.section(QStringLiteral(", "), -1);
		};
		QCOMPARE(r.value(QStringLiteral("before")).toArray().size(), 2);
			// each line names the strip the plan draws
		QVERIFY2(r.value(QStringLiteral("before")).toArray().at(1).toString()
					 .startsWith(QStringLiteral("1: 'X1' at")),
				 qPrintable(r.value(QStringLiteral("before")).toArray().at(1).toString()));
		QCOMPARE(style_of("before", 0), QStringLiteral("realistic_screw"));
		QCOMPARE(style_of("before", 1), QStringLiteral("schematic"));

		QVERIFY(r.value(QStringLiteral("changed")).toBool());
		QCOMPARE(style_of("after", 0), QStringLiteral("realistic_push_in"));
		QCOMPARE(style_of("after", 1), QStringLiteral("schematic"));
		QVERIFY(r.value(QStringLiteral("same")).toBool());
		QVERIFY(!r.value(QStringLiteral("badName")).toBool());
		QVERIFY(!r.value(QStringLiteral("badIndex")).toBool());
		QCOMPARE(style_of("undone", 0), QStringLiteral("realistic_screw"));
		QVERIFY(r.value(QStringLiteral("second")).toBool());

			// both plans are saved with their new style
		QVERIFY(r.value(QStringLiteral("saved")).toBool());
		QFile file(saved);
		QVERIFY(file.open(QIODevice::ReadOnly));
		const QByteArray xml = file.readAll();
		QCOMPARE(xml.count("draw_style=\"realistic_push_in\""), 1);
		QCOMPARE(xml.count("draw_style=\"realistic_screw\""), 1);
		file.close();

			// A plan which is one part of a strip broken at placement
			// keeps its style: the break was worked out for that style
		QString split_xml = QString::fromUtf8(xml);
		const QRegularExpression screw_plan(QStringLiteral(
			"(draw_style=\"realistic_screw\"[^>]*>\\s*<terminal_strip )"));
		QVERIFY(split_xml.contains(screw_plan));
		split_xml.replace(screw_plan, QStringLiteral("\\1first=\"0\" count=\"2\" "));
		const QString split = m_dir.filePath(QStringLiteral("split.qet"));
		QFile split_file(split);
		QVERIFY(split_file.open(QIODevice::WriteOnly));
		split_file.write(split_xml.toUtf8());
		split_file.close();

		const QJsonObject s = run(QStringLiteral(
			"var out = {};\n"
			"out.part = qet.setTerminalStripDrawingStyle(0, 1, 'schematic');\n"
			"out.whole = qet.setTerminalStripDrawingStyle(0, 0, 'schematic');\n"
			"out.list = qet.terminalStripDrawings(0);\n"
			"qet.log('PROBE ' + JSON.stringify(out));\n"),
			split);
		QVERIFY2(!s.isEmpty(), "the script logged nothing");
		QVERIFY(!s.value(QStringLiteral("part")).toBool());
		QVERIFY(s.value(QStringLiteral("whole")).toBool());
		const QJsonArray list = s.value(QStringLiteral("list")).toArray();
		QCOMPARE(list.size(), 2);
		QVERIFY(list.at(0).toString().endsWith(QStringLiteral(", schematic")));
		QVERIFY(list.at(1).toString().endsWith(QStringLiteral(", realistic_screw")));
	}
};

QTEST_APPLESS_MAIN(tst_scriptterminalstrip)
#include "tst_scriptterminalstrip.moc"
