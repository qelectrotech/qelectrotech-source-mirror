/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech. If not, see <http://www.gnu.org/licenses/>.
*/
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include "qettesttimeout.h"

class tst_scriptcable : public QObject
{
	Q_OBJECT
	QTemporaryDir m_dir;

	QJsonObject run(const QString &source, const QString &project)
	{
		QFile script(m_dir.filePath(QStringLiteral("probe.js")));
		if (!script.open(QIODevice::WriteOnly)) return {};
		script.write(source.toUtf8());
		script.close();
		QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
		env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
		env.insert(QStringLiteral("QET_ENABLE_SCRIPTING"), QStringLiteral("1"));
		env.insert(QStringLiteral("QET_SETTINGS_DIR"), m_dir.filePath("settings"));
		env.insert(QStringLiteral("XDG_DATA_HOME"), m_dir.filePath("data"));
		QProcess proc;
		proc.setProcessEnvironment(env);
		proc.start(QStringLiteral(QET_TEST_BINARY_PATH),
			{QStringLiteral("--common-elements-dir=" QET_ELEMENTS_DIR "/"),
			 QStringLiteral("--run"), script.fileName(), project});
		if (!proc.waitForFinished(QetTest::timeout(120000))) {
			proc.kill();
			proc.waitForFinished();
			return {};
		}
		const QByteArray output = proc.readAllStandardOutput()
				+ proc.readAllStandardError();
		if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
			qWarning().noquote() << output;
			return {};
		}
		if (output.contains("database table is locked")
				|| output.contains("putRowsInFolioOrder error")) {
			qWarning().noquote() << output;
			return {};
		}
		for (const QByteArray &line : output.split('\n')) {
			const int index = line.indexOf("CABLE_PROBE ");
			if (index >= 0) {
				return QJsonDocument::fromJson(line.mid(index + 12)).object();
			}
		}
		qWarning().noquote() << output;
		return {};
	}

private slots:
	void selectOneConductorForExistingCable()
	{
		const QString saved = m_dir.filePath(QStringLiteral("selected-core.qet"));
		const QString fixture = QStringLiteral(QET_FIXTURES_DIR "/cable_part_number.qet");
		QString script = QString::fromUtf8(R"JS(
function check(ok, message) { if (!ok) throw Error(message); }
function wireAt(x) {
    var before = qet.conductorUuids(0);
    var symbol = 'common://10_electric/10_allpole/130_terminals_terminal_strips/borne_2.elmt';
    var top = qet.addElement(0, symbol, x, 100);
    var bottom = qet.addElement(0, symbol, x, 200);
    check(qet.addConductor(0, top, 0, bottom, 1), 'draw conductor');
    return qet.conductorUuids(0).filter(function(id) { return before.indexOf(id) < 0; })[0];
}
function assignment(wire) { return qet.conductorPropertyByUuid(0, wire, 'cable'); }
var original = wireAt(100), left = wireAt(160), right = wireAt(220);
var cable = qet.addCable(0, 'W2', '3G', ['1','2','3'], '', 80, 150, 120, 150);
check(cable && assignment(original) === 'W2:1', 'original section');
function extend(cores, wires) {
    return qet.addCablePart(0, cable, cores, 140, 150, 240, 150, wires);
}
check(!extend([2], [original]), 'selected conductor is outside the section');
check(!extend([1,2], [left,left]), 'duplicate conductor');
check(!extend([], [left]) && !extend([1,2], [left]), 'one core per selected conductor');
var part = extend([1], [right]);
check(part && qet.cableParts(cable).length === 2, 'select second of two crossed conductors');
check(assignment(right) === 'W2:2' && assignment(left) === '', 'only selected wire assigned');
check(!extend([2], [right]), 'selected conductor already assigned');
check(!extend([1], [left]), 'selected core already in use');
qet.undo();
check(qet.cableParts(cable).length === 1 && assignment(right) === '' &&
      assignment(left) === '' && assignment(original) === 'W2:1', 'undo only the new section');
qet.redo();
check(qet.cableParts(cable)[1].uuid === part &&
      assignment(right) === 'W2:2' && assignment(left) === '', 'redo the same section');
check(extend([2], [left]) && assignment(left) === 'W2:3' &&
      assignment(right) === 'W2:2', 'skip an occupied conductor');
qet.undo();
check(qet.save('%SAVED%'), 'save');
qet.log('CABLE_PROBE ' + JSON.stringify({original:original, left:left, right:right, cable:cable, part:part}));
)JS");
		script.replace(QStringLiteral("%SAVED%"), saved);
		const auto result = run(script, fixture);
		QVERIFY(!result.isEmpty());
		const auto reopened = run(QString::fromUtf8(R"JS(
var ids = %1;
function assignment(id) { return qet.conductorPropertyByUuid(0, id, 'cable'); }
var parts = qet.cableParts(ids.cable);
qet.log('CABLE_PROBE ' + JSON.stringify({count:parts.length, part:parts[1].uuid,
    original:assignment(ids.original), left:assignment(ids.left), right:assignment(ids.right)}));
)JS").arg(QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact))), saved);
		QCOMPARE(reopened.value("count").toInt(), 2);
		QCOMPARE(reopened.value("part"), result.value("part"));
		QCOMPARE(reopened.value("original").toString(), QStringLiteral("W2:1"));
		QCOMPARE(reopened.value("left"), QJsonValue(QStringLiteral("")));
		QCOMPARE(reopened.value("right").toString(), QStringLiteral("W2:2"));
	}

	void editsUndoAndSurviveReload()
	{
		QVERIFY(m_dir.isValid());
		const QString saved = m_dir.filePath(QStringLiteral("cable.qetz"));
		const QString fixture = QStringLiteral(QET_FIXTURES_DIR
				"/cable_part_number.qet");
		QString source = QString::fromUtf8(R"JS(
function req(b,s) { if (!b) throw Error(s); }
var out={}, u='{6c1a2b3d-1251-4c1e-9e57-3f0d0f0a7c31}';
var before=qet.cableProperties(u);
req(before.manufacturer==='Maker A','fixture');
req(qet.setCableProperty(u,'manufacturer','Maker B'),'maker');
qet.undo(); req(qet.cableProperties(u).manufacturer==='Maker A','undo');
qet.redo(); req(qet.cableProperties(u).manufacturer==='Maker B','redo');
req(!qet.setCableProperty(u,'show_type','maybe'),'bad bool');
req(!qet.setCableProperty(u,'text_offset_x','NaN'),'bad number');
req(!qet.setCableProperty(u,'alignment.type','up'),'bad alignment');
req(!qet.setCableProperty(u,'invented','x'),'bad field');
req(!qet.setCableProperty('missing','manufacturer','x'),'missing cable');
qet.undo(); req(qet.cableProperties(u).manufacturer==='Maker A','bad writes undo');
qet.redo();
req(qet.setCableProperty(u,'comment','Control cabinet to motor'),'comment');
req(qet.setCableProperty(u,'manufacturer_reference','REF-2'),'reference');
req(qet.setCableProperty(u,'cross_section','1.5 mm2'),'cross-section');
req(qet.cableProperties(u).show_core_names===true && qet.setCableProperty(u,'show_core_names','false')
  && qet.cableProperties(u).show_core_names===false && qet.cableProperties(u).show_length===true,'core names');
req(qet.setCableProperty(u,'text_offset_x','-12.5'),'offset');
req(qet.setCableProperty(u,'show_location','false'),'visibility');
req(qet.setCableProperty(u,'alignment.type','center'),'alignment');
req(qet.setCableProperty(u,'font.cores','Arial,5,-1,5,50,0,0,0,0,0'),'font');
var P='common://10_electric/10_allpole/130_terminals_terminal_strips/borne_2.elmt';
var a=qet.addElement(0,P,100,100),b=qet.addElement(0,P,100,200);
req(a.length>0&&b.length>0,'symbols');
req(qet.addConductor(0,a,0,b,1),'wire');
var wire=qet.conductorUuids(0)[0], ends=qet.conductorEnds(0,wire);
var part=qet.addCablePart(0,u,[0],80,150,120,150);
req(part.length>0,'part');
req(qet.cableParts(u).length===1,'part count');
var oldAssignment=qet.conductorPropertyByUuid(0,wire,'cable');
req(oldAssignment.length>0,'assignment');
req(qet.conductorPropertyByUuid(0,wire,'conductor_section')==='1.5 mm2','section of the core');
req(!qet.addCablePart(0,u,[0],80,155,120,155),'used core');
req(!qet.addCablePart(0,u,[1],80,155,120,155),'claimed wire');
req(!qet.addCablePart(0,u,[1.5],80,155,120,155),'fractional core');
req(!qet.addCablePart(0,u,[3],80,155,120,155),'core range');
qet.undo();req(qet.cableParts(u).length===0,'part undo');
req(qet.conductorPropertyByUuid(0,wire,'cable')==='','assignment undo');
req(qet.conductorPropertyByUuid(0,wire,'conductor_section')==='','section undo');
qet.redo();
req(qet.conductorPropertyByUuid(0,wire,'cable')===oldAssignment,'assignment redo');
var a2=qet.addElement(0,P,160,100),b2=qet.addElement(0,P,160,200);
req(qet.addConductor(0,a2,0,b2,1),'second wire');
var wire2=qet.conductorUuids(0).filter(function(x){return x!==wire;})[0];
req(!qet.addCable(0,'bad','2x1.5',['1','2'],'',80,150,180,150,[wire2,wire2]),'duplicate selection');
req(!qet.addCable(0,'bad','2x1.5',['1','2'],'',80,150,180,150,['missing']),'missing selection');
var second=qet.addCable(0,'W2','2x1.5',['1','2'],'',80,150,180,150,[wire2]);
req(second.length>0,'selected wire');
req(qet.conductorPropertyByUuid(0,wire,'cable')===oldAssignment,'other cable untouched');
req(qet.conductorPropertyByUuid(0,wire2,'cable')==='W2:1','selected assignment');
qet.undo();req(qet.conductorPropertyByUuid(0,wire2,'cable')==='','selected undo');
qet.redo();
req(qet.setCableProperty(u,'designation','WC'),'rename');
req(qet.conductorPropertyByUuid(0,wire,'cable').indexOf('WC')===0,'renamed wire');
req(JSON.stringify(ends)===JSON.stringify(qet.conductorEnds(0,wire)),'endpoints');
var f=qet.addFolio();
req(qet.addCablePart(f,u,[],200,50,200,100).length>0,'continuation');
req(qet.cableParts(u).length===2,'second part');
req(qet.save('%SAVED%'),'save');
out.properties=qet.cableProperties(u);out.parts=qet.cableParts(u).length;
out.wire=wire;out.assignment=qet.conductorPropertyByUuid(0,wire,'cable');
qet.log('CABLE_PROBE '+JSON.stringify(out));
)JS");
		source.replace(QStringLiteral("%SAVED%"), saved);
		const QJsonObject result = run(source, fixture);
		QVERIFY(!result.isEmpty());
		QCOMPARE(result.value("parts").toInt(), 2);
		QVERIFY(QFile::exists(saved));
		const QJsonObject reopened = run(QString::fromUtf8(R"JS(
var u='{6c1a2b3d-1251-4c1e-9e57-3f0d0f0a7c31}';
qet.log('CABLE_PROBE '+JSON.stringify({properties:qet.cableProperties(u),
parts:qet.cableParts(u).length,assignment:qet.conductorPropertyByUuid(0,'%WIRE%','cable')}));
)JS").replace(QStringLiteral("%WIRE%"), result.value("wire").toString()), saved);
		QCOMPARE(reopened.value("properties"), result.value("properties"));
		QCOMPARE(reopened.value("parts"), result.value("parts"));
		QCOMPARE(reopened.value("assignment"), result.value("assignment"));
	}
};

QTEST_APPLESS_MAIN(tst_scriptcable)
#include "tst_scriptcable.moc"
