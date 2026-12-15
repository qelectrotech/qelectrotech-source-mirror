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

class tst_scriptstripandtable : public QObject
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
    void terminalPlanBridgesPreserveMembership()
    {
        const QString saved=m_dir.filePath(QStringLiteral("plan-bridges.qetz"));
        QString source=QString::fromUtf8(R"JS(
function req(b,s){if(!b)throw Error(s);}
var P='common://10_electric/10_allpole/130_terminals_terminal_strips/borne_2.elmt';
var strip=qet.addTerminalStrip('','','Example strip'),els=[];
for(var i=0;i<7;i++){var e=qet.addElement(0,P,100+i*30,100);els.push(e);req(qet.addTerminalToStrip(strip,0,e),'terminal');}
req(qet.addConductor(0,els[0],0,els[1],1),'circuit wire');
var wires=JSON.stringify(qet.query('SELECT * FROM conductor'));
req(qet.addStripPlanBridge(strip,[0,3],'steelblue',3).length>0,'nonconsecutive bar');
req(!qet.addStripPlanBridge(strip,[1,5],'purple',3),'occupied track refused');
req(qet.addStripPlanBridge(strip,[3,5,6],'purple',4).length>0,'separate overlapping bar');
req(qet.stripBridges(strip).length===2,'two distinct bars');
req(JSON.stringify(qet.query('SELECT * FROM conductor'))===wires,'circuit untouched');
qet.undo();req(qet.stripBridges(strip).length===1,'undo');qet.redo();
req(qet.save('%SAVED%'),'save');qet.log('CABLE_PROBE '+JSON.stringify({bridges:qet.stripBridges(strip)}));
)JS");
        source.replace(QStringLiteral("%SAVED%"),saved);
        const auto result=run(source,QStringLiteral(QET_FIXTURES_DIR "/cable_part_number.qet"));
        QVERIFY(!result.isEmpty());
        const auto reopened=run(QStringLiteral("qet.log('CABLE_PROBE '+JSON.stringify({bridges:qet.stripBridges(0)}));"),saved);
        QCOMPARE(result,reopened);
    }

    void terminalLayoutUndoAndReload()
    {
        const QString saved = m_dir.filePath(QStringLiteral("terminal-layout.qetz"));
        QString source = QString::fromUtf8(R"JS(
function req(b,s) { if (!b) throw Error(s); }
var before=qet.terminalStripLayoutProperties();
req(qet.setTerminalStripLayoutProperty('terminal_width','9.5'),'width');
req(!qet.setTerminalStripLayoutProperty('terminal_width','NaN'),'finite');
req(!qet.setTerminalStripLayoutProperty('font_pixel_size','8.5'),'whole pixels');
qet.undo();req(qet.terminalStripLayoutProperties().terminal_width===before.terminal_width,'undo');
qet.redo();req(qet.terminalStripLayoutProperties().terminal_width===9.5,'redo');
req(qet.setTerminalStripLayoutProperty('font_pixel_size','8'),'font');
var P='common://10_electric/10_allpole/130_terminals_terminal_strips/borne_2.elmt';
var a=qet.addElement(0,P,100,100),b=qet.addElement(0,P,100,200);
var strip=qet.addTerminalStrip('','','Example strip');
req(qet.addTerminalToStrip(strip,0,a)&&qet.addTerminalToStrip(strip,0,b),'terminals');
req(qet.addTerminalStripDrawing(0,strip,200,100),'plan');
req(qet.save('%SAVED%'),'save');
qet.log('CABLE_PROBE '+JSON.stringify(qet.terminalStripLayoutProperties()));
)JS");
        source.replace(QStringLiteral("%SAVED%"), saved);
        const auto result = run(source, QStringLiteral(QET_FIXTURES_DIR "/cable_part_number.qet"));
        QVERIFY(!result.isEmpty());
        const auto reopened = run(QStringLiteral("qet.log('CABLE_PROBE '+JSON.stringify(qet.terminalStripLayoutProperties()));"),saved);
        QCOMPARE(result,reopened);
    }

	void tableQueryUndoAndReload()
	{
		const QString saved = m_dir.filePath(QStringLiteral("table.qetz"));
		QString script = QString::fromUtf8(R"JS(
function req(b,s) { if (!b) throw Error(s); }
var P='common://10_electric/10_allpole/130_terminals_terminal_strips/borne_2.elmt';
var a=qet.addElement(0,P,100,100),b=qet.addElement(0,P,100,200);
req(qet.addConductor(0,a,0,b,1),'wire for database refresh');
var before='SELECT label FROM element_nomenclature_view';
var i=qet.addTable(0,'nomenclature','Cables',before);
req(i>=0,'table');before=qet.tableQuery(0,i);
var after='SELECT designation AS "Cable ID",type AS "Construction" FROM qet_cables';
req(qet.setTableQuery(0,i,after),'query');
req(qet.query('SELECT COUNT(*) AS n FROM conductor')[0].n===1,'conductor database retained');
req(!qet.setTableQuery(0,i,'DELETE FROM qet_cables'),'read only SQL');
req(!qet.setTableQuery(0,i,'SELECT missing FROM qet_cables'),'bad SQL');
req(!qet.setTableQuery(0,999,after),'bad index');
qet.undo();req(qet.tableQuery(0,i)===before,'undo');
qet.redo();req(qet.tableQuery(0,i)===after,'redo');
req(qet.save('%SAVED%'),'save');
qet.log('CABLE_PROBE '+JSON.stringify({query:after}));
)JS");
		script.replace(QStringLiteral("%SAVED%"), saved);
		const auto result = run(script, QStringLiteral(QET_FIXTURES_DIR
				"/cable_part_number.qet"));
		QVERIFY(!result.isEmpty());
		const auto reopened = run(QStringLiteral(
			"qet.log('CABLE_PROBE '+JSON.stringify({query:qet.tableQuery(0,0)}));"), saved);
		QCOMPARE(result, reopened);
	}


};

QTEST_APPLESS_MAIN(tst_scriptstripandtable)
#include "tst_scriptstripandtable.moc"
