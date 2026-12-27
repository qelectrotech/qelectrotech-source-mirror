// SPDX-License-Identifier: GPL-2.0-or-later
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "SearchAndReplace/ui/searchandreplacewidget.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "autoNum/numerotationcontext.h"
#include "autoNum/renumberconductorscommand.h"
#include "autoNum/wirenumberpattern.h"
#include "autobreakconductor.h"
#include "bridge/bridge.h"
#include "bridge/bridgemanager.h"
#include "cable/cablemanager.h"
#include "conductorautonumerotation.h"
#include "conductornumexport.h"
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "diagramview.h"
#include "duplicatelabels.h"
#include "factory/elementfactory.h"
#include "factory/ui/listquerywidget.h"
#include "panel/panelbuilder.h"
#include "panel/panellayout.h"
#include "panel/panelwiring.h"
#include "lastusedstyle.h"
#include "projectcheck.h"
#include "projectcheck/checkfixes.h"
#include "projectview.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/conductorendlabels.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/reportelement.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "qetresult.h"
#include "qettesttimeout.h"
#include "reports/projectreports.h"
#include "scripting/qetscriptapi.h"
#include "ui/conductorcolortoolbutton.h"
#include "ui/conductorpropertiesdialog.h"
#include "ui/conductorpropertieseditorwidget.h"
#include "ui/linksingleelementwidget.h"
#include "utils/qetsettings.h"
#include "wiringlistdb.h"
#include "wiringlistexport.h"
#include "wiringrules.h"

#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <QUndoStack>
#include <QUuid>
#include <QtTest>
#include <QLineEdit>
#include <QFileInfo>

/**
	A conductor carries a medium: electrical, as every conductor was, or a
	pipe, a signal. The functions made for wires leave the two others alone:
	numbers, duplicates, lists and exports, cables, bridges, terminal strips,
	search and replace, colours, checks. qet_wires keeps every line and tells
	its medium in its last column; a command says how many it left out.
	What makes no sense is refused: tst_terminalmedium.
*/
class tst_mediumguards : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;
	int m_run = 0;

		//A symbol 20 x 40, terminals north and south, of @p medium ("" for
		//electrical)
	static Element *symbol(Diagram *diagram, QPointF at, const QString &medium = {})
	{
		auto *collection = diagram->project()->embeddedElementCollection();
		const QString name = medium.isEmpty() ? QStringLiteral("wire") : medium;
		const QString file = QStringLiteral("import/%1.elmt").arg(name);
		if (!collection->exist(file)) {
			const QString attr = medium.isEmpty()
					? QString() : QStringLiteral(" medium=\"%1\"").arg(medium);
			QDomDocument definition;
			definition.setContent(QString(
				R"(<definition type="element" link_type="simple" uuid="%1" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Test symbol</name></names>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" uuid="%2"%4/><terminal x="0" y="20" orientation="s" uuid="%3"%4/>
</description></definition>)").arg(QUuid::createUuid().toString(), QUuid::createUuid().toString(),
								   QUuid::createUuid().toString(), attr));
			if (!collection->addElementDefinition(QStringLiteral("import"), name,
												  definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://") + file, diagram->project()),
			nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(at);
		return element;
	}

		//A conductor from @p from to @p to, with the text @p text; its medium
		//is the one of @p from
	static Conductor *draw(Terminal *from, Terminal *to, const QString &text)
	{
		auto *c = new Conductor(from, to);
		from->diagram()->addItem(c);
		auto p = c->properties();
		p.text = text;
		c->setProperties(p);
		return c;
	}

		//A conductor of its own at @p at, between two symbols of @p medium
	static Conductor *lone(Diagram *d, QPointF at, const QString &text,
						   const QString &medium = {})
	{
		Element *a = symbol(d, at, medium);
		Element *b = symbol(d, at + QPointF(0, 60), medium);
		if (!a || !b) return nullptr;
		return draw(a->terminals().last(), b->terminals().first(), text);
	}

	static void numbering(QETProject &project)
	{
		NumerotationContext rule;
		rule.addValue(QStringLiteral("string"), QStringLiteral("W"));
		rule.addValue(QStringLiteral("unit"), 1, 1, 1);
		project.addConductorAutoNum(QStringLiteral("wires"), rule);
	}

	static QString text(Conductor *c) {return c->properties().text;}

		//The labels of the wire number groups the duplicate check finds
	static QStringList signalGroups(QETProject &project)
	{
		QStringList labels;
		for (const auto &group : DuplicateLabels::find(&project))
			if (group.kind == DuplicateLabels::Kind::Signal)
				labels << group.label;
		labels.sort();
		return labels;
	}

	static int count(QETProject &project, const QString &sql)
	{
		project.dataBase()->updateDB();
		QString error;
		QSqlQuery query = project.dataBase()->newQuery(sql, &error);
		if (!error.isEmpty() || !query.next()) return -1;
		return query.value(0).toInt();
	}

		//How many rows @p sql gives, -1 on an error
	static int rows(QETProject &project, const QString &sql)
	{
		project.dataBase()->updateDB();
		QString error;
		QSqlQuery query = project.dataBase()->newQuery(sql, &error);
		if (!error.isEmpty()) return -1;
		if (!query.isActive() && !query.exec()) return -1;
		int n = 0;
		while (query.next()) ++n;
		return n;
	}

	static void label(Element *element, const QString &text)
	{
		auto info = element->elementInformations();
		info.addValue(QStringLiteral("label"), text);
		info.remove(QStringLiteral("formula"));
		element->setElementInformations(info);
	}

		//One folio of a project with both: a wire W1 between K1 and K2, a
		//pipe L100 between the pump P01 and the tee T1, a signal line S1
		//between two symbols of signal; @p wire, @p pipe and @p signal_line
		//are what it drew
	struct Mixed { Conductor *wire = nullptr, *pipe = nullptr, *signal_line = nullptr; };
	static Mixed mixed(QETProject &project)
	{
		Mixed m;
		Diagram *d = project.addNewDiagram();
		Element *k1 = symbol(d, {100, 100});
		Element *k2 = symbol(d, {100, 200});
		Element *pump = symbol(d, {300, 100}, QStringLiteral("pipe"));
		Element *tee = symbol(d, {300, 200}, QStringLiteral("pipe"));
		Element *s1 = symbol(d, {500, 100}, QStringLiteral("signal"));
		Element *s2 = symbol(d, {500, 200}, QStringLiteral("signal"));
		if (!k1 || !k2 || !pump || !tee || !s1 || !s2) return m;
		label(k1, QStringLiteral("K1"));
		label(k2, QStringLiteral("K2"));
		label(pump, QStringLiteral("P01"));
		label(tee, QStringLiteral("T1"));
		m.wire = draw(k1->terminals().last(), k2->terminals().first(), QStringLiteral("W1"));
		m.pipe = draw(pump->terminals().last(), tee->terminals().first(), QStringLiteral("L100"));
		m.signal_line = draw(s1->terminals().last(), s2->terminals().first(), QStringLiteral("S1"));
		return m;
	}

		//The editor, with a project of the lines of mixed() saved as @p name
	QETDiagramEditor *opened(const QString &name)
	{
		QETProject::setBackupEnabled(false);
		const QString path = m_dir.filePath(name);
		{
			QETProject project;
			if (!mixed(project).signal_line) return nullptr;
			project.setFilePath(path);
			if (!project.write().isOk()) return nullptr;
		}
		QETDiagramEditor *editor = QetAppTest::editor();
		return editor && editor->openAndAddProject(path, false) ? editor : nullptr;
	}

		//A folio report of @p type (next_report, previous_report) and
		//@p medium, with a text showing the function of its wire
	static Element *report(Diagram *diagram, QPointF at, const QString &type, const QString &medium = {})
	{
		auto *collection = diagram->project()->embeddedElementCollection();
		const QString name = type + medium;
		const QString file = QStringLiteral("import/%1.elmt").arg(name);
		if (!collection->exist(file)) {
			QDomDocument definition;
			definition.setContent(QStringLiteral(
				R"(<definition type="element" link_type="%1" uuid="%2" width="20" height="20" hotspot_x="10" hotspot_y="10">
<names><name lang="en">Report</name></names>
<description><line x1="0" y1="0" x2="5" y2="0"/><terminal x="0" y="0" orientation="w" uuid="%3"%4/>
<dynamic_text x="0" y="5" z="1" uuid="%5" text_from="ElementInfo" text_width="-1"><text></text><info_name>function</info_name></dynamic_text>
</description></definition>)").arg(type, QUuid::createUuid().toString(), QUuid::createUuid().toString(),
								   medium.isEmpty() ? QString() : QStringLiteral(" medium=\"%1\"").arg(medium),
								   QUuid::createUuid().toString()));
			if (!collection->addElementDefinition(QStringLiteral("import"), name, definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://") + file, diagram->project()), nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(at);
		return element;
	}

		//On @p report a signal line named @p signal, then a wire named
		//@p number, of the function "feed", to a device of label @p device.
		//The signal line comes first, and from the symbol higher up
	static bool drawBoth(Element *report, const QString &signal, const QString &number, const QString &device)
	{
		Diagram *d = report->diagram();
		Element *sensor = symbol(d, report->pos() + QPointF(200, -60), QStringLiteral("signal"));
		Element *relay = symbol(d, report->pos() + QPointF(200, 60));
		if (!sensor || !relay) return false;
		label(sensor, QStringLiteral("LT1"));
		label(relay, device);
		draw(sensor->terminals().last(), report->terminals().first(), signal);
		Conductor *wire = draw(relay->terminals().first(), report->terminals().first(), number);
		ConductorProperties p = wire->properties();
		p.m_function = QStringLiteral("feed");
		wire->setProperties(p);
		return true;
	}

	static QString shown(Element *report)
	{
		const auto texts = report->dynamicTextItems();
		return texts.isEmpty() ? QStringLiteral("no text") : texts.first()->toPlainText();
	}

		//The binary on @p args, in a sandbox of its own: its exit code and
		//what it wrote on its standard output
	QPair<int, QString> run(const QStringList &args)
	{
		const QString home = m_dir.filePath(QStringLiteral("home%1").arg(m_run++));
		QDir().mkpath(home);
		QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
		env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
		env.insert(QStringLiteral("HOME"), home);
		env.insert(QStringLiteral("XDG_CONFIG_HOME"), home + QStringLiteral("/config"));
		env.insert(QStringLiteral("XDG_DATA_HOME"), home + QStringLiteral("/data"));
		QProcess proc;
		proc.setProcessEnvironment(env);
		proc.start(QStringLiteral(QET_TEST_BINARY_PATH), args);
		if (!proc.waitForFinished(QetTest::timeout(120000))) return {-1, QString()};
		return {proc.exitCode(), QString::fromUtf8(proc.readAllStandardOutput())};
	}

private slots:
	void renumberGivesNoPipeAWireNumber()
	{
		QETProject project;
		numbering(project);
		Diagram *chosen = project.addNewDiagram();
		Diagram *other = project.addNewDiagram();
		Conductor *pipe = lone(chosen, {100, 100}, QStringLiteral("L100"), QStringLiteral("pipe"));
		Conductor *wire = lone(chosen, {300, 100}, QStringLiteral("x"));
			//On the folio not chosen, a pipe whose text looks like a wire
			//number: it reserves nothing
		Conductor *far_pipe = lone(other, {100, 100}, QStringLiteral("W1"), QStringLiteral("pipe"));
		QVERIFY(pipe && wire && far_pipe);
		QCOMPARE(pipe->medium(), TerminalData::Pipe);
		QCOMPARE(wire->medium(), TerminalData::Electrical);

		auto plan = RenumberConductorsCommand::plan(&project, QStringLiteral("wires"), {chosen});
		QCOMPARE(plan.potentials, 1);
		for (const auto &change : std::as_const(plan.changes))
			QCOMPARE(change.wire.data(), wire);
		project.undoStack()->push(new RenumberConductorsCommand(
				&project, QStringLiteral("wires"), std::move(plan), QStringLiteral("renumber")));
		QCOMPARE(text(wire), QStringLiteral("W1"));
		QCOMPARE(text(pipe), QStringLiteral("L100"));
		QCOMPARE(text(far_pipe), QStringLiteral("W1"));
	}

	void theDuplicateCheckLeavesPipesAlone()
	{
		QETProject project;
		Diagram *d = project.addNewDiagram();
			//Two pipes of one line: the same number, no duplicate
		QVERIFY(lone(d, {100, 100}, QStringLiteral("L100"), QStringLiteral("pipe")));
		QVERIFY(lone(d, {300, 100}, QStringLiteral("L100"), QStringLiteral("pipe")));
			//Two wires apart with one number: still a duplicate
		QVERIFY(lone(d, {500, 100}, QStringLiteral("W7")));
		QVERIFY(lone(d, {700, 100}, QStringLiteral("W7")));
		QCOMPARE(signalGroups(project), QStringList{QStringLiteral("W7")});
	}

		//Two wires numbered alike, joined only through a pipe drawn to one of
		//them by hand: two potentials, so a duplicate
	void theDuplicateCheckNeverGoesThroughAPipe()
	{
		QETProject project;
		Diagram *d = project.addNewDiagram();
		Element *e1 = symbol(d, {100, 100});
		Element *e2 = symbol(d, {100, 200});
		Element *e3 = symbol(d, {300, 100});
		Element *p = symbol(d, {300, 300}, QStringLiteral("pipe"));
		QVERIFY(e1 && e2 && e3 && p);
		Conductor *w1 = draw(e1->terminals().last(), e2->terminals().first(), QStringLiteral("W8"));
		Conductor *pipe = draw(p->terminals().first(), e1->terminals().last(), QString());
		Conductor *w2 = draw(e3->terminals().last(), p->terminals().first(), QStringLiteral("W8"));
		QCOMPARE(w1->medium(), TerminalData::Electrical);
		QCOMPARE(pipe->medium(), TerminalData::Pipe);
		QCOMPARE(w2->medium(), TerminalData::Electrical);
		QCOMPARE(signalGroups(project), QStringList{QStringLiteral("W8")});
	}

	void potentialViewListsNoPipe()
	{
		QETProject project;
		Diagram *d = project.addNewDiagram();
		Conductor *pipe = lone(d, {100, 100}, QStringLiteral("L100"), QStringLiteral("pipe"));
		Conductor *wire = lone(d, {300, 100}, QStringLiteral("W1"));
		QVERIFY(pipe && wire);
		QCOMPARE(count(project, QStringLiteral("SELECT COUNT(*) FROM potential_view")), 1);
		QCOMPARE(count(project, QStringLiteral("SELECT COUNT(*) FROM potential_member WHERE wire_uuid = '%1'")
					   .arg(pipe->uuid().toString())), 0);
		QCOMPARE(count(project, QStringLiteral("SELECT COUNT(*) FROM potential_member WHERE wire_uuid = '%1'")
					   .arg(wire->uuid().toString())), 1);
	}

		//qet_wires keeps every line, and its last column says which are no
		//wires: empty for a wire, as the file writes none
	void qetWiresTellsTheMedium()
	{
		QETProject project;
		const Mixed m = mixed(project);
		QVERIFY(m.wire && m.pipe && m.signal_line);
		QCOMPARE(m.signal_line->medium(), TerminalData::Signal);
		QCOMPARE(count(project, QStringLiteral("SELECT COUNT(*) FROM qet_wires")), 3);
		const QString medium = QStringLiteral(
			"SELECT COUNT(*) FROM qet_wires WHERE wire_uuid = '%1' AND COALESCE(medium, '') = '%2'");
		QCOMPARE(count(project, medium.arg(m.wire->uuid().toString(), QString())), 1);
		QCOMPARE(count(project, medium.arg(m.pipe->uuid().toString(), QStringLiteral("pipe"))), 1);
		QCOMPARE(count(project, medium.arg(m.signal_line->uuid().toString(), QStringLiteral("signal"))), 1);
	}

		//The wiring list (window and --export-wiring), the CSV of
		//--export-cables, the wire numbers, the wire list of the reports and
		//of a table on a folio: the wire alone
	void wireListsLeaveOtherMediaOut()
	{
		QETProject project;
		const Mixed m = mixed(project);
		QVERIFY(m.wire && m.pipe && m.signal_line);

		int other_media = -1;
		QString error;
		const QVector<WiringListRow> list = wiringListRows(&project, nullptr, &error, &other_media);
		QVERIFY2(error.isEmpty(), qPrintable(error));
		QCOMPARE(list.size(), 1);
		QCOMPARE(list.first().wire_number, QStringLiteral("W1"));
		QCOMPARE(other_media, 2);

		int csv_other_media = -1;
		const QString csv = WiringListExport(&project).toCsvString(nullptr, &csv_other_media);
		QCOMPARE(csv.trimmed().split(QLatin1Char('\n')).size(), 2);	//its header, the wire
		QCOMPARE(csv_other_media, 2);
			//The rows of a workbook (.xlsx), the same list
		int rows_other_media = -1;
		QCOMPARE(WiringListExport(&project).toRows(nullptr, &rows_other_media).size(), 2);
		QCOMPARE(rows_other_media, 2);

		ConductorNumExport numbers(&project);
		const QString nums = numbers.wiresNum();
		QVERIFY2(nums.contains(QStringLiteral("W1")), qPrintable(nums));
		QVERIFY2(!nums.contains(QStringLiteral("L100")) && !nums.contains(QStringLiteral("S1")), qPrintable(nums));
		QCOMPARE(numbers.otherMediaCount(), 2);
		QCOMPARE(numbers.wiresRows(), QList<QStringList>{{QStringLiteral("W1")}});

		const auto table = ProjectReports::read(&project, ProjectReports::report(QStringLiteral("wires")));
		QVERIFY2(table.error.isEmpty(), qPrintable(table.error));
		QCOMPARE(table.rows.size(), 1);
		QCOMPARE(table.rows.first().first(), QStringLiteral("W1"));

		QCOMPARE(rows(project, ListQueryWidget::queryStr(ListQueryWidget::Wiring)), 1);
			//The table of the terminals of one device
		for (Conductor *c : {m.wire, m.pipe, m.signal_line})
			QCOMPARE(rows(project, ListQueryWidget::pinQueryStr(c->terminal1->parentElement()->uuid())),
					 c == m.wire ? 1 : 0);
	}

		//A field of wires given to a pipe, by script, in the properties
		//window and in the panel: nothing changes, and no undo step says
		//that something did. Its text is its own
	void aFieldOfWiresLeavesNoStepOnAPipe()
	{
		QETProject project;
		const Mixed m = mixed(project);
		QVERIFY(m.wire && m.pipe && m.signal_line);
		const ConductorProperties before = m.pipe->properties();
		QUndoStack *stack = project.undoStack();
		const int steps = stack->count();

		QetScriptApi api(&project);
		QStringList log;
		api.setLive(&log);
		const QString pump = m.pipe->terminal1->parentElement()->uuid().toString();
		const QString uuid = m.pipe->uuid().toString();
		const QString function = QStringLiteral("function"), feed = QStringLiteral("feed");
		QVERIFY(!api.setConductorPropertyByUuid(0, uuid, function, feed));
		QVERIFY2(log.join(QString()).contains(QStringLiteral("takes no property made for wires")), qPrintable(log.join(QString())));
		QVERIFY(!api.setConductorProperty(0, pump, 1, function, feed));
		QVERIFY(api.setConductorPropertyByUuid(0, uuid, function, QString()));	//so already

		const auto dialog = [](Conductor *conductor, const QString &field) {
			QTimer::singleShot(0, conductor, [field]() {
				auto *window = qobject_cast<QDialog *>(QApplication::activeModalWidget());
				if (!window) return;
				if (auto *line = window->findChild<QLineEdit *>(field)) line->setText(QStringLiteral("feed"));
				window->accept();
			});
			ConductorPropertiesDialog::PropertiesDialog(conductor);
		};
		dialog(m.pipe, QStringLiteral("m_function_le"));
		{
			ConductorPropertiesEditorWidget panel({m.pipe});
			auto *line = panel.findChild<QLineEdit *>(QStringLiteral("m_function_le"));
			QVERIFY(line);
			line->setText(feed);
			panel.apply();
		}
		QCOMPARE(stack->count(), steps);
		QCOMPARE(m.pipe->properties(), before);

		dialog(m.pipe, QStringLiteral("m_text_le"));
		QCOMPARE(stack->count(), steps + 1);
		QCOMPARE(m.pipe->properties().text, feed);
		dialog(m.wire, QStringLiteral("m_function_le"));
		QCOMPARE(stack->count(), steps + 2);
		QCOMPARE(m.wire->properties().m_function, feed);
	}

		//The commands write the lists without them and say how many they
		//left out; a net is never a pipe
	void commandsSayWhatTheyLeftOut()
	{
		QVERIFY(m_dir.isValid());
		QVERIFY(QFile::exists(QStringLiteral(QET_TEST_BINARY_PATH)));
		QETProject::setBackupEnabled(false);
		const QString path = m_dir.filePath(QStringLiteral("mixed.qet"));
		{
			QETProject project;
			const Mixed m = mixed(project);
			QVERIFY(m.wire && m.pipe && m.signal_line);
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		const QString lines = QStringLiteral("2 line(s) of another medium (pipes, signal lines) left out.");

		auto result = run({QStringLiteral("--export-wiring"), path, m_dir.filePath(QStringLiteral("wiring.csv"))});
		QCOMPARE(result.first, 0);
		QVERIFY2(result.second.contains(QStringLiteral("Exported 1 conductor(s)")), qPrintable(result.second));
		QVERIFY2(result.second.contains(lines), qPrintable(result.second));

		result = run({QStringLiteral("--export-cables"), path, m_dir.filePath(QStringLiteral("cables.csv"))});
		QCOMPARE(result.first, 0);
		QVERIFY2(result.second.contains(lines), qPrintable(result.second));

		result = run({QStringLiteral("--export-wires"), path, m_dir.filePath(QStringLiteral("wires.csv"))});
		QCOMPARE(result.first, 0);
		QVERIFY2(result.second.contains(lines), qPrintable(result.second));

		const QString nets = m_dir.filePath(QStringLiteral("nets.json"));
		result = run({QStringLiteral("--export-nets"), path, nets});
		QCOMPARE(result.first, 0);
		QVERIFY2(result.second.contains(lines), qPrintable(result.second));
		QFile file(nets);
		QVERIFY(file.open(QIODevice::ReadOnly));
		const QJsonArray list = QJsonDocument::fromJson(file.readAll()).object()
				.value(QStringLiteral("list")).toArray();
		QCOMPARE(list.size(), 1);
		QCOMPARE(list.first().toObject().value(QStringLiteral("wire_no")).toString(), QStringLiteral("W1"));

			//An electrical project: no word of it
		const QString electrical = m_dir.filePath(QStringLiteral("electrical.qet"));
		{
			QETProject project;
			Diagram *d = project.addNewDiagram();
			QVERIFY(lone(d, {100, 100}, QStringLiteral("W1")));
			project.setFilePath(electrical);
			QVERIFY(project.write().isOk());
		}
		result = run({QStringLiteral("--export-wiring"), electrical, m_dir.filePath(QStringLiteral("wiring2.csv"))});
		QCOMPARE(result.first, 0);
		QVERIFY2(!result.second.contains(QStringLiteral("left out")), qPrintable(result.second));
	}

		//A mounting surface of 600 x 800 mm on a folio of its own, with a
		//device for each of the symbols of mixed() and two of signal: the
		//wire K1 - K2 is the only wire of the cabinet
	void cabinetWiringLeavesOtherMediaOut()
	{
		QETProject project;
		const Mixed m = mixed(project);
		QVERIFY(m.wire && m.pipe && m.signal_line);
		label(m.signal_line->terminal1->parentElement(), QStringLiteral("S1"));
		label(m.signal_line->terminal2->parentElement(), QStringLiteral("S2"));

		Diagram *layout_folio = project.addNewDiagram();
		PanelData data = PanelData::defaults(PanelData::Surface);
		data.designation = QStringLiteral("-MP1");
		data.mm_per_unit = 1;
		QetShapeItem *plate = PanelBuilder::addSurface(layout_folio, 600, 800, data);
		QVERIFY(plate);
		double x = 50;
		for (const QString &device : {QStringLiteral("K1"), QStringLiteral("K2"), QStringLiteral("P01"),
									  QStringLiteral("T1"), QStringLiteral("S1"), QStringLiteral("S2")}) {
			QDomDocument doc;
			const QDomElement def = PanelBuilder::deviceDefinition(doc, device, device, 50, 50, 0, 1, device);
			QVERIFY(PanelBuilder::addDevice(layout_folio, def, device, PanelLayout(plate).toScene(QPointF(x, 100))));
			x += 80;
		}
		QCOMPARE(PanelLayout(plate).devices().size(), 6);

		const PanelWiring wiring = PanelWiring::route(PanelLayout(plate));
		QCOMPARE(wiring.runs.size(), 1);
		const PanelWireRun run = wiring.runs.first();
		QCOMPARE(QSet<QString>({run.from, run.to}), QSet<QString>({QStringLiteral("K1"), QStringLiteral("K2")}));
		QCOMPARE(run.wire, QStringLiteral("W1"));
		QVERIFY2(!wiring.wireListCsv().contains(QStringLiteral("L100")), qPrintable(wiring.wireListCsv()));
	}

		//Numbers by a pattern: the wire alone is numbered, the pipe and the
		//signal line without a text get none
	void numbersByPatternLeaveOtherMediaOut()
	{
		QETProject project;
		Diagram *d = project.addNewDiagram();
		Conductor *pipe = lone(d, {100, 100}, QString(), QStringLiteral("pipe"));
		Conductor *line = lone(d, {200, 100}, QString(), QStringLiteral("signal"));
		Conductor *wire = lone(d, {300, 100}, QString());
		QVERIFY(pipe && line && wire);

		WireNumberPattern::Settings settings;
		settings.active = true;
		settings.pattern = QStringLiteral("{n}");
		const auto plan = WireNumberPattern::plan(&project, settings);
		QCOMPARE(plan.potentials, 1);
		QCOMPARE(plan.changes.size(), 1);
		QCOMPARE(plan.changes.first().wires, QList<Conductor *>{wire});
		QCOMPARE(plan.changes.first().new_text, QStringLiteral("1"));
	}

		//A pipe or a signal line written as a number would be reserves none,
		//on the folio of the wire or on another
	void theTextOfAPipeReservesNoNumber()
	{
		QETProject project;
		Diagram *d = project.addNewDiagram();
		Diagram *other = project.addNewDiagram();
		QVERIFY(lone(d, {100, 100}, QStringLiteral("1"), QStringLiteral("pipe")));
		QVERIFY(lone(other, {100, 100}, QStringLiteral("2"), QStringLiteral("pipe")));
		QVERIFY(lone(other, {200, 100}, QStringLiteral("1"), QStringLiteral("signal")));
		Conductor *wire = lone(d, {300, 100}, QString());
		QVERIFY(wire);

		WireNumberPattern::Settings settings;
		settings.active = true;
		settings.pattern = QStringLiteral("{n}");
		const auto plan = WireNumberPattern::plan(&project, settings, {wire});
		QCOMPARE(plan.changes.size(), 1);
		QCOMPARE(plan.changes.first().new_text, QStringLiteral("1"));

			//Nor one that goes with the step being made; a wire does
		Conductor *going = lone(d, {500, 100}, QStringLiteral("1"), QStringLiteral("pipe"));
		QVERIFY(going);
		const auto after = WireNumberPattern::plan(&project, settings, {wire}, {going});
		QCOMPARE(after.changes.size(), 1);
		QCOMPARE(after.changes.first().new_text, QStringLiteral("1"));
	}

		//A symbol put on a line, both sides to be numbered anew: the two
		//wires are, the two halves of the pipe stay the line L100
	void aCutPipeIsNeverNumberedAnew()
	{
		QETProject project;
		numbering(project);
		Diagram *d = project.addNewDiagram();
		d->setConductorsAutonumName(QStringLiteral("wires"));
		QVERIFY(ConductorAutoNumerotation::isActive(d));
		project.setAutoBreakConductor(true);
		const auto before = QetSettings::splitWireNumbers();
		QetSettings::setSplitWireNumbers(QetSettings::SplitWireNumbers::BothNew);
		const auto restore = qScopeGuard([before]() { QetSettings::setSplitWireNumbers(before); });

		qreal x = 100;
		for (const QString &medium : {QString(), QStringLiteral("pipe")})
		{
			Element *top = symbol(d, {x, 100}, medium);
			Element *bottom = symbol(d, {x, 400}, medium);
			QVERIFY(top && bottom);
			QVERIFY(draw(top->terminals().last(), bottom->terminals().first(), QStringLiteral("L100")));
			Element *valve = symbol(d, {x, 250}, medium);
			QVERIFY(valve);

			auto *step = new QUndoCommand(QStringLiteral("cut"));
			QList<Conductor *> handled;
			QSet<Terminal *> used;
			QList<BrokenConductor> broken;
			autoBreakConductors(d, valve, step, handled, used, &broken);
			QCOMPARE(broken.size(), medium.isEmpty() ? 1 : 0);
			numberBrokenConductors(d, valve->name(), broken, handled, step);
			d->undoStack().push(step);

			QStringList texts;
			for (Terminal *t : valve->terminals()) {
				QCOMPARE(t->conductors().size(), 1);
				Conductor *side = t->conductors().first();
				texts << text(side);
					//Asked directly, it leaves a pipe alone too
				if (!medium.isEmpty()) {
					const QString written = text(side);
					QUndoCommand parent;
					ConductorAutoNumerotation(side, d, &parent).numerateAnew({}, {});
					QCOMPARE(text(side), written);
					QCOMPARE(parent.childCount(), 0);
				}
			}
			if (medium.isEmpty()) {
				QVERIFY2(!texts.contains(QStringLiteral("L100")), qPrintable(texts.join(QLatin1Char(' '))));
			} else {
				QCOMPARE(texts, QStringList({QStringLiteral("L100"), QStringLiteral("L100")}));
			}
			x += 200;
		}
	}

		//The text at each end, asked for in the properties: on the wire alone
	void endTextsAreForWires()
	{
		QETProject project;
		const Mixed m = mixed(project);
		QVERIFY(m.wire && m.pipe && m.signal_line);
		for (Conductor *c : {m.wire, m.pipe, m.signal_line})
		{
			ConductorProperties p = c->properties();
			p.m_end_labels = true;
			c->setProperties(p);
			c->calculateTextItemPosition();
			int found = 0;
			for (QGraphicsItem *child : c->childItems())
				if (dynamic_cast<ConductorEndLabels *>(child)) ++found;
			QCOMPARE(found, c == m.wire ? 1 : 0);
		}
	}

		//The colour of a cable core, shown when the user asks for it: on the
		//wire alone, a pipe and a signal line keep those of the project
	void coreColorsAreForWires()
	{
		QETProject project;
		const Mixed m = mixed(project);
		QVERIFY(m.wire && m.pipe && m.signal_line);
		const bool before = Conductor::drawsCoreColors();
		const auto restore = qScopeGuard([before]() { Conductor::setDrawsCoreColors(before); });
		for (Conductor *c : {m.wire, m.pipe, m.signal_line})
		{
			ConductorProperties p = c->properties();
			p.m_cable = QStringLiteral("C1:RD");
			p.m_cable_uuid = QUuid::createUuid();
			c->setProperties(p);
			Conductor::setDrawsCoreColors(false);
			const QColor own = c->drawnColor();
			QVERIFY(own != QColor(Qt::red));
			Conductor::setDrawsCoreColors(true);
			QCOMPARE(c->drawnColor(), c == m.wire ? QColor(Qt::red) : own);
		}
	}

		//Told by a cable that they are its cores: the wire alone is one
	void aPipeIsNoCoreOfACable()
	{
		QETProject project;
		const Mixed m = mixed(project);
		QVERIFY(m.wire && m.pipe && m.signal_line);
		for (Conductor *c : {m.wire, m.pipe, m.signal_line}) {
			c->setCableReference(QStringLiteral("C1:RD"), QUuid::createUuid(), 0, QStringLiteral("1.5"));
			QCOMPARE(c->properties().m_cable_uuid.isNull(), c != m.wire);
			QCOMPARE(c->properties().m_wire_section.isEmpty(), c != m.wire);
		}
	}

		//A potential type a file gives to a pipe is kept, and not drawn: a
		//pipe has no potential
	void aPotentialTypeIsForWires()
	{
		QETProject project;
		const Mixed m = mixed(project);
		QVERIFY(m.wire && m.pipe && m.signal_line);
		PotentialTypes types;
		types.setEnabled(true);
		types.setTypes({{QStringLiteral("N"), QColor(0, 0, 255), Qt::SolidLine, 1.0}});
		project.setPotentialTypes(types);
		ConductorProperties p = m.wire->properties();
		p.color = Qt::black;
		p.m_potential_type = QStringLiteral("N");
		m.wire->setProperties(p);
		QDomDocument doc;
		QHash<Terminal *, int> ids;
		QDomElement xml = m.wire->toXml(doc, ids, {});
		xml.setAttribute(QStringLiteral("medium"), QStringLiteral("pipe"));
		QVERIFY(m.pipe->fromXml(xml));
		QCOMPARE(m.pipe->medium(), TerminalData::Pipe);
		QCOMPARE(m.pipe->properties().m_potential_type, QStringLiteral("N"));
		QCOMPARE(m.wire->drawnColor(), QColor(0, 0, 255));
		QCOMPARE(m.pipe->drawnColor(), QColor(Qt::black));
	}

		//A folio report with a signal line drawn first, then a wire: what is
		//read there is the wire, for its texts, its name, its link and what
		//the lists show of it
	void aReportReadsItsWire()
	{
		QETProject project;
		Diagram *here = project.addNewDiagram();
		Diagram *there = project.addNewDiagram();
		Element *next = report(here, {100, 200}, QStringLiteral("next_report"));
		Element *previous = report(there, {100, 200}, QStringLiteral("previous_report"));
		QVERIFY(next && previous);
		QVERIFY(drawBoth(next, QStringLiteral("S1"), QStringLiteral("W1"), QStringLiteral("K1")));
		QVERIFY(drawBoth(previous, QStringLiteral("S2"), QStringLiteral("W2"), QStringLiteral("K2")));
		QCOMPARE(next->conductors().first()->medium(), TerminalData::Signal);
		QCOMPARE(shown(next), QStringLiteral("feed"));
			//Its name: the function of the wire, else its number
		auto *named = static_cast<ReportElement *>(next);
		QCOMPARE(QETProject::starReportName(named), QStringLiteral("feed"));
		Conductor *wire = next->conductors().last();
		const ConductorProperties with_function = wire->properties();
		ConductorProperties without = with_function;
		without.m_function.clear();
		wire->setProperties(without);
		QCOMPARE(QETProject::starReportName(named), QStringLiteral("W1"));
		wire->setProperties(with_function);

		project.dataBase()->updateDB();
		const auto row = project.dataBase()->linkRows({previous->uuid()}).value(previous->uuid());
		QCOMPARE(row.wire_number, QStringLiteral("W2"));

			//The Check panel: the same function on both, linked in one click
		ProjectCheck::Finding finding;
		ProjectCheck::Place place;
		place.element = next->uuid();
		finding.places << place;
		QVERIFY(!CheckFixes::label(&project, ProjectCheck::Kind::OpenWireEnds, finding).isEmpty());

			//A report of a pipe with the same label is neither linked by it
			//nor offered in the properties
		Element *pipe = report(there, {500, 200}, QStringLiteral("previous_report"), QStringLiteral("pipe"));
		QVERIFY(pipe);
		for (Element *e : {next, previous, pipe}) label(e, QStringLiteral("R1"));
		QVERIFY(!CheckFixes::label(&project, ProjectCheck::Kind::OpenWireEnds, finding).isEmpty());
		LinkSingleElementWidget widget(next);
		auto *tree = widget.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
		QVERIFY(tree);
		QCOMPARE(tree->topLevelItemCount(), 1);
		QCOMPARE(tree->topLevelItem(0)->text(0), QStringLiteral("W2"));

			//Chained by the function of their wires
		project.setChainedReportsKey(QETProject::ReportLinkKey::Function);
		project.setChainedReports(true);
		QTRY_VERIFY(!next->isFree());
		QCOMPARE(next->linkedElements(), QList<Element *>{previous});

			//The wire of K1 goes on through the two reports to K2, not to
			//the symbol of the signal line
		Element *k1 = wire->terminal1->parentElement();
		const auto ends = RealTerminal::wiresOfPin(k1->terminals().first());
		QCOMPARE(ends.size(), 1);
		QCOMPARE(ends.first().first, QStringLiteral("K2"));
	}

		//A report without a line of its own shows the wire of the other one
	void aReportShowsTheWireOfTheOther()
	{
		QETProject project;
		Element *next = report(project.addNewDiagram(), {100, 200}, QStringLiteral("next_report"));
		Element *previous = report(project.addNewDiagram(), {100, 200}, QStringLiteral("previous_report"));
		QVERIFY(next && previous);
		QVERIFY(drawBoth(previous, QStringLiteral("S2"), QStringLiteral("W2"), QStringLiteral("K2")));
		next->linkToElement(previous);
		QCOMPARE(shown(next), QStringLiteral("feed"));
	}

		//A cable drawn across the three lines takes the wire for its core,
		//neither the pipe nor the signal line
	void aCableCrossesWiresOnly()
	{
		QETProject project;
		const Mixed m = mixed(project);
		QVERIFY(m.wire && m.pipe && m.signal_line);
		const auto crossings = CableManager::crossedConductors(m.wire->diagram(), QLineF(50, 150, 600, 150));
		QCOMPARE(crossings.size(), 1);
		QCOMPARE(crossings.first().conductor, m.wire);
	}

		//A script gives a field of wires to a line of a folio not built
		//(lazy folios): a wire takes it, folio left unbuilt; a pipe and a
		//signal line take none, as when their folio is built
	void aScriptGivesOtherMediaNoFieldOfAWire()
	{
		QVERIFY(m_dir.isValid());
		QETProject::setBackupEnabled(false);
		const QString path = m_dir.filePath(QStringLiteral("scripted.qetz"));
		QString wire, pipe, signal_line;
		int folio = -1;
		{
			QETProject project;
			project.addNewDiagram();
			project.addNewDiagram();
			const Mixed m = mixed(project);
			QVERIFY(m.wire && m.pipe && m.signal_line);
			folio = project.folioIndex(m.wire->diagram());
			wire = m.wire->uuid().toString();
			pipe = m.pipe->uuid().toString();
			signal_line = m.signal_line->uuid().toString();
			QString error;
			QVERIFY2(project.writeContainerFile(path, &error), qPrintable(error));
		}
		const QString color = QStringLiteral("conductor_color");
		for (const QString &line : {wire, pipe, signal_line})
		{
			QETProject project(path);
			QCOMPARE(project.state(), QETProject::Ok);
			QVERIFY(!project.folios().at(folio)->isLoaded());
			QetScriptApi api(&project);
			api.setConductorPropertyByUuid(folio, line, color, QStringLiteral("BN"));
			QCOMPARE(project.folios().at(folio)->isLoaded(), line != wire);
			QCOMPARE(api.conductorPropertyByUuid(folio, line, color),
					 line == wire ? QStringLiteral("BN") : QString());
		}
	}

		//Search and replace, by a script: the wire alone
	void searchAndReplaceLeavesOtherMediaAlone()
	{
		QETProject project;
		const Mixed m = mixed(project);
		QVERIFY(m.wire && m.pipe && m.signal_line);
		QetScriptApi api(&project);
		QCOMPARE(api.searchAndReplace(QStringLiteral("conductor"), QStringLiteral("num"),
									  QStringLiteral("1"), QStringLiteral("9"), false, true), 1);
		QCOMPARE(text(m.wire), QStringLiteral("W9"));
		QCOMPARE(text(m.pipe), QStringLiteral("L100"));
		QCOMPARE(text(m.signal_line), QStringLiteral("S1"));
	}

		//The panel lists the wire under "Conductors", so that it replaces
		//nothing in the two others
	void thePanelOfSearchListsWiresOnly()
	{
		QETDiagramEditor *editor = opened(QStringLiteral("searched.qet"));
		QVERIFY(editor);
		SearchAndReplaceWidget panel;
		panel.setEditor(editor);
		auto *reload = panel.findChild<QPushButton *>(QStringLiteral("m_reload_pb"));
		auto *tree = panel.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
		QVERIFY(reload && tree);
		reload->click();
		const auto found = tree->findItems(QStringLiteral("Conductors"), Qt::MatchExactly | Qt::MatchRecursive);
		QCOMPARE(found.size(), 1);
		QStringList listed;
		for (int i = 0 ; i < found.first()->childCount() ; ++i)
			listed << found.first()->child(i)->text(0);
		QCOMPARE(listed, QStringList{QStringLiteral("W1")});
	}

		//The colour button, with everything selected: the wire alone is
		//recoloured
	void theColorButtonIsForWires()
	{
		QETDiagramEditor *editor = opened(QStringLiteral("coloured.qet"));
		QVERIFY(editor && editor->currentProjectView() && editor->currentProjectView()->currentDiagram());
		QCOMPARE(QFileInfo(editor->currentProjectView()->project()->filePath()).fileName(), QStringLiteral("coloured.qet"));
		Diagram *d = editor->currentProjectView()->currentDiagram()->diagram();
		QCOMPARE(d->conductors().size(), 3);
		d->selectAll();
		ConductorColorToolButton button(editor);
		QVERIFY(!button.menu()->actions().isEmpty());
		const QHash<Conductor *, QColor> before = [d]() {
			QHash<Conductor *, QColor> colors;
			for (Conductor *c : d->conductors()) colors.insert(c, c->properties().color);
			return colors;
		}();
		QAction *red = nullptr;
		for (QAction *action : button.menu()->actions())
			if (action->text().contains(QStringLiteral("RD")) && !red) red = action;
		QVERIFY(red);
		red->trigger();
		for (Conductor *c : d->conductors())
			QCOMPARE(c->properties().color != before.value(c), c->medium() == TerminalData::Electrical);
	}

		//A bridge between two terminal blocks: it joins the numbers of
		//wires, never the text of a signal line, and reads no value there
	void aBridgeReadsWiresOnly()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		QCOMPARE(project.state(), QETProject::Ok);
		project.setBridgesJoinPotential(true);
		QVERIFY(!project.terminalStrip().isEmpty());
		QList<Element *> blocks;
		for (const auto &real : project.terminalStrip().first()->realTerminals())
			if (real && real->element() && real->element()->conductors().isEmpty()) blocks << real->element();
		QVERIFY(blocks.size() >= 2);
		Element *first = blocks.at(0);
		Element *second = blocks.at(1);
		Diagram *d = first->diagram();
		Element *device = symbol(d, {900, 900});
		Element *sensor = symbol(d, {1000, 900}, QStringLiteral("signal"));
		QVERIFY(device && sensor);
		Conductor *line = draw(sensor->terminals().first(), second->terminals().last(), QStringLiteral("S1"));
		QCOMPARE(line->medium(), TerminalData::Signal);

		Bridge *bridge = project.newBridge();
		BridgePartData part;
		part.uuid = QUuid::createUuid();
		part.diagram = d->uuid();
		part.p1 = first->terminals().first()->dockConductor();
		part.p2 = second->terminals().first()->dockConductor();
		bridge->addPart(part);
		QList<BridgeTerminal> landings;
		for (Element *block : {second, first}) {
			BridgeTerminal landing;
			landing.element = block->uuid();
			landing.terminal = block->terminals().first()->stableUuid().toString();
			landings << landing;
		}
		bridge->setTerminals(landings);
		QCOMPARE(BridgeManager::wireOfBridgeAt(&project, first), nullptr);

		Conductor *wire = draw(device->terminals().first(), first->terminals().last(), QStringLiteral("101"));
		QCOMPARE(BridgeManager::wireOfBridgeAt(&project, first), wire);

			//Asked, the question is cancelled
		bool asked = false;
		QTimer closer;
		connect(&closer, &QTimer::timeout, this, [&asked]() {
			if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
				asked = true;
				dialog->reject();
			}
		});
		closer.start(20);
		BridgeManager::JoinedNumber answer;
		QVERIFY(BridgeManager::chooseJoinedNumber(&project, {first, second}, &answer));
		QVERIFY(!asked);
		QVERIFY(answer.isEmpty());
	}

		//A terminal of a strip: its number, its wires and those of its pins
		//are wires, a signal line drawn to it by hand is none
	void aStripTerminalNamesWiresOnly()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		QCOMPARE(project.state(), QETProject::Ok);
		QVERIFY(!project.terminalStrip().isEmpty());
		QSharedPointer<RealTerminal> free;
		for (const auto &real : project.terminalStrip().first()->realTerminals())
			if (!free && real && real->element() && real->element()->conductors().isEmpty()) free = real;
		QVERIFY(free);
		Diagram *d = free->element()->diagram();
		Terminal *pin = free->element()->terminals().first();

		Element *sensor = symbol(d, {900, 900}, QStringLiteral("signal"));
		QVERIFY(sensor);
		Conductor *line = draw(sensor->terminals().first(), pin, QStringLiteral("S1"));
		QCOMPARE(line->medium(), TerminalData::Signal);
		QVERIFY(!free->hasWire());
		QVERIFY(free->wires().isEmpty());
		QVERIFY(free->clampedWires().isEmpty());
		QVERIFY(RealTerminal::wiresOfPin(pin).isEmpty());
		QCOMPARE(free->conductor(), QString());
			//Its texts, and its row in the project database
		const QString shown = QStringLiteral("conductor_text");
		const QString row = QStringLiteral("SELECT COUNT(*) FROM qet_terminals WHERE "
										   "wires LIKE '%%1%' OR connected_to LIKE '%%1%'");
		QCOMPARE(free->element()->conductorInfoForDisplay(shown), QString());
		QCOMPARE(count(project, QString(row).replace(QStringLiteral("%1"), QStringLiteral("S1"))), 0);

		Element *device = symbol(d, {1000, 900});
		QVERIFY(device);
		QVERIFY(draw(device->terminals().first(), pin, QStringLiteral("W987")));
		QVERIFY(free->hasWire());
		QCOMPARE(free->wires().size(), 1);
		QCOMPARE(free->clampedWires().size(), 1);
		QCOMPARE(RealTerminal::wiresOfPin(pin).size(), 1);
		QCOMPARE(free->conductor(), QStringLiteral("W987"));
		QCOMPARE(free->element()->conductorInfoForDisplay(shown), QStringLiteral("W987"));
		QCOMPARE(count(project, QString(row).replace(QStringLiteral("%1"), QStringLiteral("W987"))), 1);
	}

		//The limit of wires on a terminal counts its wires, not a signal
		//line on the same terminal
	void theLimitOfWiresCountsWiresOnly()
	{
		QETProject project;
		Diagram *d = project.addNewDiagram();
		Element *device = symbol(d, {100, 100});
		Element *other = symbol(d, {100, 200});
		Element *third = symbol(d, {200, 200});
		Element *sensor = symbol(d, {300, 200}, QStringLiteral("signal"));
		QVERIFY(device && other && third && sensor);
		Terminal *pin = device->terminals().last();
		QVERIFY(draw(other->terminals().first(), pin, QStringLiteral("W1")));
		QVERIFY(draw(sensor->terminals().first(), pin, QStringLiteral("S1")));

		const bool before = WiringRules::masterEnabled();
		const auto restore = qScopeGuard([before]() { WiringRules::setMasterEnabled(before); });
		WiringRules::setMasterEnabled(true);
		WiringRules::Settings one;
		one.own = true;
		one.max_wires = 1;
		project.setWiringRules(one);
		project.dataBase()->updateDB();
		auto result = ProjectCheck::run(&project, ProjectCheck::Kind::WiresPerTerminal);
		QVERIFY2(result.note.isEmpty(), qPrintable(result.note));
		QCOMPARE(result.findings.size(), 0);

		QVERIFY(draw(third->terminals().first(), pin, QStringLiteral("W1")));
		project.dataBase()->updateDB();
		result = ProjectCheck::run(&project, ProjectCheck::Kind::WiresPerTerminal);
		QCOMPARE(result.findings.size(), 1);
	}

		//The terminals left free are those of wires: a tank has nozzles
		//free on purpose
	void aFreeNozzleIsNoFreeTerminal()
	{
		QETProject project;
		const Mixed m = mixed(project);
		QVERIFY(m.wire && m.pipe && m.signal_line);
		const auto result = ProjectCheck::run(&project, ProjectCheck::Kind::UnconnectedTerminals);
		QSet<QGraphicsObject *> listed;
		for (const auto &finding : result.findings)
			for (const auto &place : finding.places) listed << place.item.data();
		const QSet<QGraphicsObject *> wired {m.wire->terminal1->parentElement(),
											 m.wire->terminal2->parentElement()};
		QCOMPARE(listed, wired);

			//The same asked by a script
		QSet<QString> uuids, expected;
		for (const QVariant &finding : QetScriptApi(&project).checkContinuity(-1))
			uuids << finding.toMap().value(QStringLiteral("element")).toString();
		for (QGraphicsObject *item : wired)
			expected << static_cast<Element *>(item)->uuid().toString();
		QCOMPARE(uuids, expected);
	}

		//The colour chosen last is for the next wires. Last here: it cannot
		//be forgotten again
	void theLastColourIsForWires()
	{
		LastUsedStyle::setConductorColor(Qt::red);
		QETProject project;
		const Mixed m = mixed(project);
		QVERIFY(m.wire && m.pipe && m.signal_line);
		QCOMPARE(m.wire->properties().color, QColor(Qt::red));
		QCOMPARE(m.pipe->properties().color, QColor(Qt::black));
		QCOMPARE(m.signal_line->properties().color, QColor(Qt::black));
	}
};

QET_APP_TEST_MAIN(tst_mediumguards)
#include "tst_mediumguards.moc"
