// SPDX-License-Identifier: GPL-2.0-or-later
// --query (QETDB-S10, Q1 + Q2): one read-only query over several projects,
// through the public qet_ views; their columns pinned; writes refused; the
// same rows from a project's .qet, .qetz and .qetdb. Runs the real binary.

#include <QtTest>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QCryptographicHash>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include "qettesttimeout.h"

class tst_cliquery : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;
	int m_run = 0;

	struct Result {
		int code = -1;
		QString out, err;
		QStringList lines() const {return out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);}
	};

	Result run(const QStringList &args, const QStringList &extra_env = {})
	{
		const QString home = m_dir.filePath(QStringLiteral("home%1").arg(m_run++));
		QDir().mkpath(home);
		QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
		env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
		env.insert(QStringLiteral("HOME"), home);
		env.insert(QStringLiteral("XDG_CONFIG_HOME"), home + QStringLiteral("/config"));
		env.insert(QStringLiteral("XDG_DATA_HOME"), home + QStringLiteral("/data"));
		env.remove(QStringLiteral("QET_EAGER_FOLIOS"));
		for (const QString &pair : extra_env)
			env.insert(pair.section(QLatin1Char('='), 0, 0), pair.section(QLatin1Char('='), 1));
		QProcess proc;
		proc.setProcessEnvironment(env);
		proc.start(QStringLiteral(QET_TEST_BINARY_PATH),
				   QStringList{QStringLiteral("--common-elements-dir=" QET_ELEMENTS_DIR "/")} + args);
		Result result;
		if (!proc.waitForFinished(QetTest::timeout(300000))) return result;
		result.code = proc.exitCode();
		result.out = QString::fromUtf8(proc.readAllStandardOutput());
		result.err = QString::fromUtf8(proc.readAllStandardError());
		return result;
	}

	static QString example(const QString &name)
	{
		return QStringLiteral(QET_EXAMPLES_DIR "/") + name;
	}

	// The rows of @p result without the project column, sorted
	static QStringList rowsOnly(const Result &result)
	{
		QStringList rows = result.lines().mid(1);
		for (QString &row : rows) row = row.section(QLatin1Char(','), 1);
		rows.sort();
		return rows;
	}

	// industrial saved as a .qetdb, once
	QString industrialDb()
	{
		const QString path = m_dir.filePath(QStringLiteral("direct.qetdb"));
		if (!QFile::exists(path))
			run({QStringLiteral("--resave"), example(QStringLiteral("industrial.qet")), path});
		return path;
	}

	static QByteArray digest(const QString &path)
	{
		QFile f(path);
		return f.open(QIODevice::ReadOnly)
				? QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256) : QByteArray();
	}

private slots:
	void initTestCase()
	{
		QVERIFY(m_dir.isValid());
		QVERIFY(QFile::exists(QStringLiteral(QET_TEST_BINARY_PATH)));
	}

	// One query, two projects: one header, then every folio of each, the
	// project it came from first
	void twoProjects()
	{
		const QString a = example(QStringLiteral("industrial.qet"));
		const QString b = example(QStringLiteral("grafcet.qet"));
		const Result r = run({QStringLiteral("--query"),
							  QStringLiteral("SELECT folio_number, title FROM qet_folios"), a, b});
		QVERIFY2(r.code == 0, qPrintable(r.err.right(600)));
		const QStringList lines = r.lines();
		QCOMPARE(lines.value(0), QStringLiteral("project,folio_number,title"));
		const int from_a = lines.filter(QRegularExpression(QStringLiteral("^") + QRegularExpression::escape(a) + QStringLiteral(","))).size();
		const int from_b = lines.filter(QRegularExpression(QStringLiteral("^") + QRegularExpression::escape(b) + QStringLiteral(","))).size();
		QCOMPARE(from_a, 50);
		QVERIFY(from_b > 0);
		QCOMPARE(lines.size(), 1 + from_a + from_b);
	}

	// The same as JSON: an array of objects, numbers as numbers
	void json()
	{
		const Result r = run({QStringLiteral("--query"),
							  QStringLiteral("SELECT folio_number, title FROM qet_folios WHERE folio_number = 4"),
							  example(QStringLiteral("industrial.qet")), QStringLiteral("--json")});
		QVERIFY2(r.code == 0, qPrintable(r.err.right(600)));
		const QJsonArray rows = QJsonDocument::fromJson(r.out.toUtf8()).array();
		QCOMPARE(rows.size(), 1);
		const QJsonObject row = rows.at(0).toObject();
		QCOMPARE(row.value(QStringLiteral("project")).toString(), example(QStringLiteral("industrial.qet")));
		QVERIFY(row.value(QStringLiteral("folio_number")).isDouble());
		QCOMPARE(row.value(QStringLiteral("folio_number")).toInt(), 4);
		QCOMPARE(row.value(QStringLiteral("title")).toString(), QStringLiteral("Mains Power Supply"));
	}

	// Each public view's columns, in order: renaming or removing one fails
	// here. A column is only ever added (at the end).
	void viewColumns_data()
	{
		QTest::addColumn<QString>("view");
		QTest::addColumn<QString>("columns");
		QTest::newRow("qet_folios") << QStringLiteral("qet_folios")
			<< QStringLiteral("folio_number,folio,title,author,plant,location,revision,date,filename,folio_uuid,"
							  "folio_group,folio_subgroup,document_kind,folio_designation");
		QTest::newRow("qet_devices") << QStringLiteral("qet_devices")
			<< QStringLiteral("folio_number,folio,position,label,plant,location,kind,sub_kind,function,"
							  "description,designation,manufacturer,article,supplier,quantity,comment,"
							  "symbol,device_uuid,folio_uuid,structure_id,model,higher_plant,higher_location,ean");
		QTest::newRow("qet_wires") << QStringLiteral("qet_wires")
			<< QStringLiteral("folio_number,folio,wire_number,from_device,from_terminal,to_device,"
							  "to_terminal,colour,section,cable,bus,function,voltage,wire_uuid,"
							  "from_device_uuid,to_device_uuid,from_structure_id,to_structure_id,medium");
		QTest::newRow("qet_links") << QStringLiteral("qet_links")
			<< QStringLiteral("link_kind,device,folio_number,folio,position,linked_device,"
							  "linked_folio_number,linked_folio,linked_position,device_uuid,linked_uuid");
		QTest::newRow("qet_device_list") << QStringLiteral("qet_device_list")
			<< QStringLiteral("structure_id,plant,location,label,symbols,folios,folio_number,folio,"
							  "position,articles,designation,description,head_uuid,model");
		QTest::newRow("qet_terminals") << QStringLiteral("qet_terminals")
			<< QStringLiteral("strip_id,plant,location,strip,position,level,label,terminal_id,"
							  "spare,folio_number,folio,element_uuid,strip_uuid,wires,connected_to,strip_kind,"
							  "strip_device_type,drawing_of");
		QTest::newRow("qet_cables") << QStringLiteral("qet_cables")
			<< QStringLiteral("structure_id,plant,location,designation,type,cores,drawn_cores,"
							  "wired_cores,length,folios,folio_number,folio,cable_uuid,manufacturer,article,comment,"
							  "cross_section,article_number,internal_number,supplier,ean");
		QTest::newRow("qet_plc_io") << QStringLiteral("qet_plc_io")
			<< QStringLiteral("structure_id,plant,location,plc,article,entry,address,type,function,"
							  "comment,plc_folio_number,folio_number,folio,position,plc_uuid,slave_uuid");
		QTest::newRow("qet_cable_cores") << QStringLiteral("qet_cable_cores")
			<< QStringLiteral("structure_id,plant,location,designation,position,core,wire_number,"
							  "section,colour,from_structure_id,from_terminal,to_structure_id,"
							  "to_terminal,folio_number,folio,cable_uuid,wire_uuid,spare");
		QTest::newRow("qet_revisions") << QStringLiteral("qet_revisions")
			<< QStringLiteral("position,revision,date,description,author,approver,folios");
		QTest::newRow("qet_locations") << QStringLiteral("qet_locations")
			<< QStringLiteral("plant,location,structure_id,symbols,folios,first_folio_number,"
							  "higher_plant,higher_location");
	}

	void viewColumns()
	{
		QFETCH(QString, view);
		QFETCH(QString, columns);
		const Result r = run({QStringLiteral("--query"), QStringLiteral("SELECT * FROM %1 LIMIT 0").arg(view),
							  example(QStringLiteral("industrial.qet"))});
		QVERIFY2(r.code == 0, qPrintable(r.err.right(600)));
		QCOMPARE(r.lines().value(0), QStringLiteral("project,") + columns);
	}

	// Each view gives a row for each row of the table it lists: no wire,
	// device or folio lost to a join
	void viewsLoseNothing_data()
	{
		QTest::addColumn<QString>("view");
		QTest::addColumn<QString>("table");
		QTest::newRow("folios") << QStringLiteral("qet_folios") << QStringLiteral("diagram");
		QTest::newRow("devices") << QStringLiteral("qet_devices") << QStringLiteral("element");
		QTest::newRow("wires") << QStringLiteral("qet_wires") << QStringLiteral("conductor");
	}

	void viewsLoseNothing()
	{
		QFETCH(QString, view);
		QFETCH(QString, table);
		const Result r = run({QStringLiteral("--query"),
							  QStringLiteral("SELECT (SELECT count(*) FROM %1), (SELECT count(*) FROM %2)").arg(view, table),
							  example(QStringLiteral("industrial.qet"))});
		QVERIFY2(r.code == 0, qPrintable(r.err.right(600)));
		const QStringList counts = r.lines().value(1).split(QLatin1Char(','));
		QVERIFY(counts.value(2).toInt() > 0);
		QCOMPARE(counts.value(1), counts.value(2));
	}

	// Writing is refused, with the reason, and the exit code says so
	void writesRefused_data()
	{
		QTest::addColumn<QString>("sql");
		QTest::newRow("cte delete") << QStringLiteral("WITH x AS (SELECT 1) DELETE FROM element");
		QTest::newRow("attach") << QStringLiteral("ATTACH DATABASE 'other.db' AS other");
		QTest::newRow("pragma") << QStringLiteral("PRAGMA writable_schema = ON");
		QTest::newRow("two statements") << QStringLiteral("SELECT 1; DROP TABLE element");
	}

	void writesRefused()
	{
		QFETCH(QString, sql);
			//Through the project, and on a .qetdb read itself
		for (const QString &project : {example(QStringLiteral("industrial.qet")), industrialDb()}) {
			const QByteArray before = digest(project);
			const Result r = run({QStringLiteral("--query"), sql, project});
			QCOMPARE(r.code, 1);
			QVERIFY2(r.err.contains(project + QStringLiteral(": ")), qPrintable(r.err.right(600)));
			QVERIFY(r.out.trimmed().isEmpty());
			QCOMPARE(digest(project), before);
		}
	}

	// A file that is missing is reported; the others still give their rows
	void missingFileReported()
	{
		const QString missing = m_dir.filePath(QStringLiteral("missing.qet"));
		const Result r = run({QStringLiteral("--query"), QStringLiteral("SELECT title FROM qet_folios"),
							  missing, example(QStringLiteral("grafcet.qet"))});
		QCOMPARE(r.code, 1);
		QVERIFY(r.err.contains(missing));
		QVERIFY(r.lines().size() > 1);
	}

	// A .qetdb read itself gives the rows of the project opened from it,
	// and the file is not changed
	void directEqualsOpened()
	{
		const QString path = industrialDb();
		const QByteArray before = digest(path);
		QVERIFY(!before.isEmpty());
		const QString sql = QStringLiteral("SELECT folio_number, position, label, kind FROM qet_devices");
		const Result direct = run({QStringLiteral("--query"), sql, path});
		const Result opened = run({QStringLiteral("--query"), sql, path}, {QStringLiteral("QET_QUERY_OPEN_PROJECT=1")});
		QVERIFY2(direct.code == 0 && opened.code == 0, qPrintable(direct.err + opened.err));
		QVERIFY(rowsOnly(direct).size() > 100);
		QCOMPARE(rowsOnly(direct), rowsOnly(opened));
		QCOMPARE(digest(path), before);
	}

	// A .qetdb saved before the views existed answers the same: they are
	// made for the query, not read from the file
	void fileWithoutViews()
	{
		const QString path = m_dir.filePath(QStringLiteral("noviews.qetdb"));
		QVERIFY(QFile::copy(industrialDb(), path));
		QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
		{
			QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("drop"));
			db.setDatabaseName(path);
			QVERIFY(db.open());
			QSqlQuery query(db);
			for (const char *view : {"qet_folios", "qet_devices", "qet_wires", "qet_links", "qet_device_list", "qet_terminals", "qet_cables", "qet_plc_io", "qet_cable_cores", "qet_locations", "qet_revisions"})
				QVERIFY(query.exec(QStringLiteral("DROP VIEW IF EXISTS %1").arg(QLatin1String(view))));
			db.close();
		}
		QSqlDatabase::removeDatabase(QStringLiteral("drop"));
		const QString sql = QStringLiteral("SELECT wire_number, from_device, to_device FROM qet_wires");
		const Result a = run({QStringLiteral("--query"), sql, path});
		const Result b = run({QStringLiteral("--query"), sql, industrialDb()});
		QVERIFY2(a.code == 0, qPrintable(a.err.right(600)));
		QVERIFY(rowsOnly(a).size() > 100);
		QCOMPARE(rowsOnly(a), rowsOnly(b));
	}

	// A damaged file is refused with its name, the others still answer
	void damagedRefused()
	{
		const QString bad = m_dir.filePath(QStringLiteral("damaged.qetdb"));
		QFile f(bad);
		QVERIFY(f.open(QIODevice::WriteOnly));
		f.write(QByteArray("SQLite format 3") + QByteArray(4096, 'x'));
		f.close();
		const Result r = run({QStringLiteral("--query"), QStringLiteral("SELECT title FROM qet_folios"),
							  bad, industrialDb()});
		QCOMPARE(r.code, 1);
		QVERIFY2(r.err.contains(bad + QStringLiteral(": ")), qPrintable(r.err.right(600)));
		QCOMPARE(r.lines().size(), 1 + 50);
	}

	// A project's .qet, .qetz and .qetdb give the same rows
	void sameRowsEveryFile()
	{
		const QString qet = example(QStringLiteral("industrial.qet"));
		const QString qetz = m_dir.filePath(QStringLiteral("industrial.qetz"));
		const QString qetdb = m_dir.filePath(QStringLiteral("industrial.qetdb"));
		QCOMPARE(run({QStringLiteral("--resave"), qet, qetz}).code, 0);
		QCOMPARE(run({QStringLiteral("--resave"), qet, qetdb}).code, 0);
		const QStringList queries{
			QStringLiteral("SELECT folio_number, folio, title FROM qet_folios"),
			QStringLiteral("SELECT folio_number, position, label, kind, article FROM qet_devices"),
			QStringLiteral("SELECT folio_number, wire_number, from_device, to_device, colour FROM qet_wires"),
			QStringLiteral("SELECT link_kind, device, folio_number, linked_folio_number FROM qet_links")};
		for (const QString &sql : queries) {
			const Result a = run({QStringLiteral("--query"), sql, qet});
			const Result b = run({QStringLiteral("--query"), sql, qetz});
			const Result c = run({QStringLiteral("--query"), sql, qetdb});
			QVERIFY2(a.code == 0 && b.code == 0 && c.code == 0, qPrintable(sql));
			QVERIFY2(rowsOnly(a).size() > 0, qPrintable(sql));
			QVERIFY2(rowsOnly(a) == rowsOnly(b), qPrintable(sql));
			QVERIFY2(rowsOnly(a) == rowsOnly(c), qPrintable(sql));
		}
	}

	// A wire on a contact linked to a coil: the contact has no label of
	// its own, and its end is named by the coil as the folio names it
	// (#2070). Wire 620 in industrial runs from a contact of 6KE1 to one
	// of 6KE2.
	void linkedContactNamedByCoil_data()
	{
		QTest::addColumn<bool>("qetdb");
		QTest::newRow(".qet") << false;
		QTest::newRow(".qetdb") << true;
	}
	void linkedContactNamedByCoil()
	{
		QFETCH(bool, qetdb);
		const QString project = qetdb ? industrialDb() : example(QStringLiteral("industrial.qet"));
		const Result r = run({QStringLiteral("--query"),
							  QStringLiteral("SELECT from_device, from_structure_id, to_device, to_structure_id "
											 "FROM qet_wires WHERE wire_number = '620'"), project});
		QVERIFY2(r.code == 0, qPrintable(r.err.right(600)));
		QCOMPARE(rowsOnly(r), QStringList{QStringLiteral("6KE1,+-IGC-6KE1,6KE2,+-IGC-6KE2")});

			//Every end on such a contact, named as its coil is: 98 of
			//them, none left blank
		const QString ends = QStringLiteral(
			"WITH ends AS (SELECT from_device_uuid AS uuid, from_device AS device, from_structure_id AS id FROM qet_wires "
				"UNION ALL SELECT to_device_uuid, to_device, to_structure_id FROM qet_wires) "
			"SELECT COUNT(*), SUM(e.device IS m.label AND e.id IS m.structure_id) FROM ends e "
			"JOIN qet_devices s ON s.device_uuid = e.uuid AND s.kind = 'slave' AND COALESCE(s.label, '') = '' "
			"JOIN link l ON l.element_uuid = e.uuid "
			"JOIN qet_devices m ON m.device_uuid = l.linked_uuid AND m.kind = 'master'");
		const Result all = run({QStringLiteral("--query"), ends, project});
		QVERIFY2(all.code == 0, qPrintable(all.err.right(600)));
		QCOMPARE(rowsOnly(all), QStringList{QStringLiteral("98,98")});
	}

	// A linked contact with a label of its own keeps it. In the examples
	// such a contact always repeats its coil's label, so one in a copy of
	// affuteuse_250h is given another (OWN9) first.
	void labelledContactKeepsLabel()
	{
		const QString original = example(QStringLiteral("affuteuse_250h.qet"));
		const Result found = run({QStringLiteral("--query"),
			QStringLiteral("SELECT s.device_uuid, s.label FROM qet_wires w "
						   "JOIN qet_devices s ON s.device_uuid = w.from_device_uuid AND s.kind = 'slave' "
						   "JOIN link l ON l.element_uuid = s.device_uuid "
						   "JOIN qet_devices m ON m.device_uuid = l.linked_uuid AND m.kind = 'master' "
						   "WHERE COALESCE(s.label, '') <> '' AND COALESCE(m.label, '') <> '' "
						   "ORDER BY s.device_uuid LIMIT 1"), original});
		QVERIFY2(found.code == 0, qPrintable(found.err.right(600)));
		const QStringList contact = rowsOnly(found).value(0).split(QLatin1Char(','));
		QCOMPARE(contact.size(), 2);
		const QString uuid = contact.at(0), label = contact.at(1);

		QFile in(original);
		QVERIFY(in.open(QIODevice::ReadOnly));
		QString xml = QString::fromUtf8(in.readAll());
		const int start = xml.indexOf(QStringLiteral("uuid=\"") + uuid + QStringLiteral("\""));
		QVERIFY(start > 0);
		const int end = xml.indexOf(QStringLiteral("</element>"), start);
		const QString old_label = QStringLiteral("name=\"label\">") + label + QStringLiteral("<");
		const int at = xml.indexOf(old_label, start);
		QVERIFY(at > 0 && at < end);
		xml.replace(at, old_label.size(), QStringLiteral("name=\"label\">OWN9<"));
		const QString copy = m_dir.filePath(QStringLiteral("ownlabel.qet"));
		QFile out(copy);
		QVERIFY(out.open(QIODevice::WriteOnly));
		out.write(xml.toUtf8());
		out.close();

		const Result r = run({QStringLiteral("--query"),
			QStringLiteral("SELECT DISTINCT w.from_device, d.from_element_label FROM qet_wires w "
						   "JOIN wiring_list_view d ON d.conductor_uuid = w.wire_uuid "
						   "WHERE w.from_device_uuid = '%1'").arg(uuid), copy});
		QVERIFY2(r.code == 0, qPrintable(r.err.right(600)));
		QCOMPARE(rowsOnly(r), QStringList{QStringLiteral("OWN9,OWN9")});
	}

	// The same in the wiring list the database keeps for the program
	// (Project > Wiring list, --export-wiring)
	void wiringListNamesCoil()
	{
		const Result r = run({QStringLiteral("--query"),
							  QStringLiteral("SELECT w.from_element_label, w.to_element_label FROM wiring_list_view w "
											 "JOIN qet_wires q ON q.wire_uuid = w.conductor_uuid WHERE q.wire_number = '620'"),
							  example(QStringLiteral("industrial.qet"))});
		QVERIFY2(r.code == 0, qPrintable(r.err.right(600)));
		QCOMPARE(rowsOnly(r), QStringList{QStringLiteral("6KE1,6KE2")});
	}
};

QTEST_MAIN(tst_cliquery)
#include "tst_cliquery.moc"
