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
#include "dataBase/projectdatabase.h"
#include "qetgraphicsitem/ViewItem/projectdbmodel.h"
#include "properties/revisionlist.h"
#include "dataBase/ui/summaryquerywidget.h"
#include "foliogroupedit.h"
#include "ui/foliogroupdialog.h"
#include "diagram.h"
#include "qetapptest.h"
#include "qetproject.h"
#include "qetresult.h"
#include "titleblockproperties.h"
#include "undocommand/changetitleblockcommand.h"
#include "utils/foliogroupselection.h"
#include "utils/qetsettings.h"

#include <QCheckBox>
#include <QDomDocument>
#include <QLineEdit>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>
#include <QUndoCommand>
#include <QUndoStack>

/**
	A folio's group and sub-group: named by the user, or left empty to be
	the folio's plant (=) and location (+). Title blocks show them as
	%{folio_group} and %{folio_subgroup}; a project keeps them when saved
	as .qet or .qetdb, and a project without them saves as before. The
	summary (project_summary_view) and qet_folios give the same values.
	With the setting on, a new folio takes the group of the folio before it.
*/
class tst_foliogroup : public QObject
{
	Q_OBJECT
	QTemporaryDir m_dir;

	static void setFolio(Diagram *diagram, const QString &plant,
						 const QString &location, const QString &group = {},
						 const QString &subgroup = {})
	{
		TitleBlockProperties tb = diagram->border_and_titleblock.exportTitleBlock();
		tb.plant = plant;
		tb.locmach = location;
		tb.folio_group = group;
		tb.folio_subgroup = subgroup;
		diagram->border_and_titleblock.importTitleBlock(tb);
	}

		//The values the folio's title block draws
	static QString shown(Diagram *diagram, const QString &variable)
	{
		return diagram->border_and_titleblock.titleblockInformation()
				.value(variable).toString();
	}

	static QDomElement xmlOf(const TitleBlockProperties &tb)
	{
		QDomDocument doc;
		QDomElement e = doc.createElement(QStringLiteral("diagram"));
		doc.appendChild(e);
		tb.toXml(e);
		return e;
	}

		//The group and sub-group of the first folio of @p project once
		//written to @p file and opened again
	QStringList reopened(QETProject &project, const QString &file)
	{
		project.setFilePath(m_dir.filePath(file));
		const QETResult result = project.write();
		if (!result.isOk()) return {QStringLiteral("(write failed) ") + result.errorMessage()};
		QETProject again(m_dir.filePath(file));
		if (again.diagrams().isEmpty()) return {QStringLiteral("(no folio)")};
		const TitleBlockProperties tb =
				again.diagrams().first()->border_and_titleblock.exportTitleBlock();
		return {tb.folio_group, tb.folio_subgroup};
	}

		//"group|sub-group" of every folio of @p project, in folio order,
		//as @p view gives them
	static QStringList groupsIn(QETProject &project, const QString &view)
	{
		project.dataBase()->updateDB();
		QString error;
		const QString order = view == QLatin1String("qet_folios")
				? QStringLiteral("folio_number") : QStringLiteral("pos");
		QSqlQuery query = project.dataBase()->newQuery(
			QStringLiteral("SELECT folio_group, folio_subgroup FROM %1 ORDER BY %2")
				.arg(view, order), &error);
		if (!error.isEmpty()) return {error};
		QStringList rows;
		while (query.next())
			rows << query.value(0).toString() + QLatin1Char('|') + query.value(1).toString();
		return rows;
	}

		//Two folios: FACTORY +CP1 taking its plant and location, and
		//SILO +CP2 in its own group "Lists" > "Material list"
	static void twoFolios(QETProject &project)
	{
		setFolio(project.addNewDiagram(), QStringLiteral("FACTORY"), QStringLiteral("CP1"));
		setFolio(project.addNewDiagram(), QStringLiteral("SILO"), QStringLiteral("CP2"),
				 QStringLiteral("Lists"), QStringLiteral("Material list"));
	}

private slots:
	void initTestCase()
	{
		QVERIFY(m_dir.isValid());
	}

	void emptyIsThePlantAndLocation()
	{
		TitleBlockProperties tb;
		tb.plant = QStringLiteral("FACTORY");
		tb.locmach = QStringLiteral("CP1");
		QCOMPARE(tb.resolvedFolioGroup(), QStringLiteral("FACTORY"));
		QCOMPARE(tb.resolvedFolioSubgroup(), QStringLiteral("CP1"));

		tb.folio_group = QStringLiteral("Lists");
		tb.folio_subgroup = QStringLiteral("Material list");
		QCOMPARE(tb.resolvedFolioGroup(), QStringLiteral("Lists"));
		QCOMPARE(tb.resolvedFolioSubgroup(), QStringLiteral("Material list"));

			//Each one on its own
		tb.folio_subgroup.clear();
		QCOMPARE(tb.resolvedFolioSubgroup(), QStringLiteral("CP1"));
	}

	void titleBlockShowsTheGroup()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		setFolio(diagram, QStringLiteral("FACTORY"), QStringLiteral("CP1"));
		QCOMPARE(shown(diagram, QStringLiteral("folio_group")), QStringLiteral("FACTORY"));
		QCOMPARE(shown(diagram, QStringLiteral("folio_subgroup")), QStringLiteral("CP1"));

		setFolio(diagram, QStringLiteral("FACTORY"), QStringLiteral("CP1"),
				 QStringLiteral("Lists"), QStringLiteral("Material list"));
		QCOMPARE(shown(diagram, QStringLiteral("folio_group")), QStringLiteral("Lists"));
		QCOMPARE(shown(diagram, QStringLiteral("folio_subgroup")), QStringLiteral("Material list"));
			//plant and location are still the folio's own
		QCOMPARE(shown(diagram, QStringLiteral("plant")), QStringLiteral("FACTORY"));
		QCOMPARE(shown(diagram, QStringLiteral("locmach")), QStringLiteral("CP1"));
	}

	void savedOnlyWhenSet()
	{
		TitleBlockProperties tb;
		tb.plant = QStringLiteral("FACTORY");
		QDomElement e = xmlOf(tb);
		QVERIFY(!e.hasAttribute(QStringLiteral("folio_group")));
		QVERIFY(!e.hasAttribute(QStringLiteral("folio_subgroup")));

		tb.folio_group = QStringLiteral("Lists");
		tb.folio_subgroup = QStringLiteral("Material list");
		e = xmlOf(tb);
		QCOMPARE(e.attribute(QStringLiteral("folio_group")), QStringLiteral("Lists"));
		QCOMPARE(e.attribute(QStringLiteral("folio_subgroup")), QStringLiteral("Material list"));

		TitleBlockProperties read;
		read.fromXml(e);
		QCOMPARE(read.folio_group, QStringLiteral("Lists"));
		QCOMPARE(read.folio_subgroup, QStringLiteral("Material list"));
		QVERIFY(read == tb);
	}

	void oldFolioHasNoGroup()
	{
			//A folio written before groups existed
		QDomDocument doc;
		QVERIFY(doc.setContent(QStringLiteral(
			"<diagram title=\"Old\" plant=\"SILO\" locmach=\"CP2\"/>")));
		TitleBlockProperties tb;
		tb.fromXml(doc.documentElement());
		QVERIFY(tb.folio_group.isEmpty());
		QVERIFY(tb.folio_subgroup.isEmpty());
		QCOMPARE(tb.resolvedFolioGroup(), QStringLiteral("SILO"));
	}

	void groupCountsInComparison()
	{
			//The folio properties dialog only records a change when the
			//properties differ
		TitleBlockProperties a, b;
		QVERIFY(a == b);
		b.folio_group = QStringLiteral("Lists");
		QVERIFY(a != b);
		b = a;
		b.folio_subgroup = QStringLiteral("Material list");
		QVERIFY(a != b);
	}

	void settingsKeepTheGroup()
	{
		QSettings settings(m_dir.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
		TitleBlockProperties tb;
		tb.folio_group = QStringLiteral("Lists");
		tb.folio_subgroup = QStringLiteral("Material list");
		tb.toSettings(settings, QStringLiteral("default/"));
		TitleBlockProperties read;
		read.fromSettings(settings, QStringLiteral("default/"));
		QCOMPARE(read.folio_group, QStringLiteral("Lists"));
		QCOMPARE(read.folio_subgroup, QStringLiteral("Material list"));
	}

	void projectKeepsTheGroup_data()
	{
		QTest::addColumn<QString>("file");
		QTest::newRow("qet") << QStringLiteral("groups.qet");
		QTest::newRow("qetdb") << QStringLiteral("groups.qetdb");
	}

	void projectKeepsTheGroup()
	{
		QFETCH(QString, file);
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		setFolio(diagram, QStringLiteral("FACTORY"), QStringLiteral("CP1"),
				 QStringLiteral("Lists"), QStringLiteral("Material list"));
		QCOMPARE(reopened(project, file),
				 QStringList({QStringLiteral("Lists"), QStringLiteral("Material list")}));
	}

	void projectWithoutGroupStaysWithout_data()
	{
		projectKeepsTheGroup_data();
	}

	void projectWithoutGroupStaysWithout()
	{
		QFETCH(QString, file);
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		setFolio(diagram, QStringLiteral("FACTORY"), QStringLiteral("CP1"));
		QCOMPARE(reopened(project, QStringLiteral("none_") + file),
				 QStringList({QString(), QString()}));
	}

		//"group|sub-group" of each folio of @p project, as stored on it
	static QStringList ownGroups(QETProject &project)
	{
		QStringList rows;
		for (Diagram *diagram : project.diagrams())
			rows << diagram->border_and_titleblock.folioGroup() + QLatin1Char('|')
					+ diagram->border_and_titleblock.folioSubgroup();
		return rows;
	}

	void newFolioHasNoGroupByDefault()
	{
		QVERIFY(!QetSettings::newFolioTakesPreviousGroup());
		QETProject project;
		twoFolios(project);
		project.addNewDiagram();
		QCOMPARE(ownGroups(project).last(), QStringLiteral("|"));
	}

	void newFolioTakesTheGroupBeforeIt()
	{
		QetSettings::setNewFolioTakesPreviousGroup(true);
		QETProject project;
		twoFolios(project);

			//At the end: after the "Lists" folio
		project.addNewDiagram();
			//Inserted second: after the FACTORY folio, which has no group
			//of its own, only its plant
		project.addNewDiagram(1);
			//First: no folio before it
		project.addNewDiagram(0);
		QetSettings::setNewFolioTakesPreviousGroup(false);

		QCOMPARE(ownGroups(project), QStringList({
			QStringLiteral("|"),
			QStringLiteral("|"),
			QStringLiteral("|"),
			QStringLiteral("Lists|Material list"),
			QStringLiteral("Lists|Material list")}));
	}

	void takingTheGroupIsUndoneWithTheFolio()
	{
		QetSettings::setNewFolioTakesPreviousGroup(true);
		QETProject project;
		twoFolios(project);
		Diagram *added = project.addNewDiagram();
		QetSettings::setNewFolioTakesPreviousGroup(false);
		QVERIFY(added);
		QCOMPARE(project.diagrams().count(), 3);
		project.undoStack()->undo();
		QCOMPARE(project.diagrams().count(), 2);
		project.undoStack()->redo();
		QCOMPARE(ownGroups(project).last(), QStringLiteral("Lists|Material list"));
	}

	void viewsGiveTheGroup_data()
	{
		QTest::addColumn<QString>("view");
		QTest::newRow("summary") << QStringLiteral("project_summary_view");
		QTest::newRow("qet_folios") << QStringLiteral("qet_folios");
	}

	void viewsGiveTheGroup()
	{
		QFETCH(QString, view);
		QETProject project;
		twoFolios(project);
		QCOMPARE(groupsIn(project, view), QStringList({
			QStringLiteral("FACTORY|CP1"),
			QStringLiteral("Lists|Material list")}));
	}

	void viewsSayWhatTheTitleBlockShows()
	{
		QETProject project;
		twoFolios(project);
		QStringList shown_rows;
		for (Diagram *diagram : project.diagrams())
			shown_rows << shown(diagram, QStringLiteral("folio_group")) + QLatin1Char('|')
					+ shown(diagram, QStringLiteral("folio_subgroup"));
		QCOMPARE(groupsIn(project, QStringLiteral("qet_folios")), shown_rows);
	}

	void viewsFollowAChangeAndItsUndo()
	{
		QETProject project;
		twoFolios(project);
		Diagram *first = project.diagrams().first();
		const TitleBlockProperties before = first->border_and_titleblock.exportTitleBlock();
		TitleBlockProperties after = before;
		after.folio_group = QStringLiteral("Power");
		first->undoStack().push(new ChangeTitleBlockCommand(first, before, after));
		QCOMPARE(groupsIn(project, QStringLiteral("project_summary_view")).first(),
				 QStringLiteral("Power|CP1"));

		first->undoStack().undo();
		QCOMPARE(groupsIn(project, QStringLiteral("project_summary_view")).first(),
				 QStringLiteral("FACTORY|CP1"));
	}

	void qetdbFileGivesTheGroup()
	{
			//Another tool reading the saved file, without QElectroTech
		QETProject project;
		twoFolios(project);
		const QString file = m_dir.filePath(QStringLiteral("views.qetdb"));
		project.setFilePath(file);
		QVERIFY(project.write().isOk());

		QStringList rows;
		const QString name = QStringLiteral("foliogroup_file");
		{
			QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
			db.setDatabaseName(file);
			db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
			QVERIFY(db.open());
			QSqlQuery query(db);
			QVERIFY(query.exec(QStringLiteral(
				"SELECT folio_group, folio_subgroup FROM qet_folios ORDER BY folio_number")));
			while (query.next())
				rows << query.value(0).toString() + QLatin1Char('|') + query.value(1).toString();
			db.close();
		}
		QSqlDatabase::removeDatabase(name);
		QCOMPARE(rows, QStringList({
			QStringLiteral("FACTORY|CP1"),
			QStringLiteral("Lists|Material list")}));
	}

		//Summary headings (#730): only a query that reads the folio list
		//alone gets the group columns, added last
	void headingQueryOnlyForTheFolioList()
	{
		QCOMPARE(ProjectDBModel::headingQuery(
				 QStringLiteral("SELECT pos, title FROM project_summary_view ORDER BY pos")),
			 QStringLiteral("SELECT pos, title, folio_group AS qet_heading_group, "
					"folio_subgroup AS qet_heading_subgroup FROM project_summary_view ORDER BY pos"));
		QVERIFY(ProjectDBModel::headingQuery(QStringLiteral(
			"SELECT title FROM project_summary_view JOIN diagram ON 1")).isEmpty());
		QVERIFY(ProjectDBModel::headingQuery(QStringLiteral(
			"SELECT title FROM element_nomenclature_view")).isEmpty());
		QVERIFY(ProjectDBModel::headingQuery(QStringLiteral(
			"SELECT (SELECT 1) FROM project_summary_view")).isEmpty());
			// the two columns would change what is grouped or counted
		for (const char *q : {"SELECT DISTINCT plant FROM project_summary_view",
				      "SELECT plant FROM project_summary_view GROUP BY plant",
				      "SELECT COUNT(*) FROM project_summary_view",
				      "SELECT max (pos) FROM project_summary_view",
				      "SELECT plant FROM project_summary_view LIMIT 5",
				      "SELECT plant FROM project_summary_view -- x",
				      "SELECT plant FROM project_summary_view /* x */"})
			QVERIFY2(ProjectDBModel::headingQuery(QString::fromLatin1(q)).isEmpty(), q);
	}

	static QStringList column0(const QAbstractItemModel &model)
	{
		QStringList list;
		for (int r = 0 ; r < model.rowCount() ; ++ r)
			list << model.index(r, 0).data().toString();
		return list;
	}

	void summaryHeadingRows()
	{
		QETProject project;
		Diagram *one = project.addNewDiagram();
		Diagram *two = project.addNewDiagram();
		Diagram *three = project.addNewDiagram();
		Diagram *four = project.addNewDiagram();
		setFolio(one, QStringLiteral("PA"), QStringLiteral("X"));
		setFolio(two, QStringLiteral("PA"), QStringLiteral("Y"));
		setFolio(three, QStringLiteral("PB"), QString());
		setFolio(four, QString(), QString());
		for (auto [d, t] : {std::pair{one, "one"}, {two, "two"}, {three, "three"}, {four, "four"}}) {
			TitleBlockProperties tb = d->border_and_titleblock.exportTitleBlock();
			tb.title = QString::fromLatin1(t);
			d->border_and_titleblock.importTitleBlock(tb);
		}
		project.dataBase()->updateDB();

		ProjectDBModel model(&project);
		model.setIdentifier(QStringLiteral("summary"));
		model.setQuery(QStringLiteral("SELECT title, pos FROM project_summary_view ORDER BY pos"));
		QCOMPARE(column0(model), (QStringList{"one", "two", "three", "four"}));
		QCOMPARE(model.columnCount(), 2);

		model.setGroupHeadings(true);
		QCOMPARE(column0(model), (QStringList{"PA", "    X", "one", "    Y", "two",
						      "PB", "three", "No group", "four"}));
		QCOMPARE(model.columnCount(), 2);
		QCOMPARE(model.index(0, 1).data().toString(), QString());

			// saved only when on, and read back
		QDomDocument doc;
		QDomElement on = model.toXml(doc);
		QCOMPARE(on.attribute(QStringLiteral("group_headings")), QStringLiteral("true"));
		ProjectDBModel back(&project);
		back.fromXml(on);
		QVERIFY(back.groupHeadings());
		QCOMPARE(model.rowCount(), back.rowCount());
			// a copy (a split table whose first part goes) keeps them
		ProjectDBModel copy(model);
		QVERIFY(copy.groupHeadings());
		QCOMPARE(column0(copy), column0(model));

			// the revision columns, sub-queries the model adds, do not
			// turn them off
		RevisionList revisions;
		Revision a;
		a.revision = QStringLiteral("A");
		revisions.setRevisions({a});
		project.setRevisions(revisions);
		model.setQuery(QStringLiteral("SELECT title, revision_marks FROM project_summary_view ORDER BY pos"));
		QCOMPARE(model.columnCount(), 2);
		QCOMPARE(column0(model).first(), QStringLiteral("PA"));
		QCOMPARE(model.rowCount(), 9);

		model.setGroupHeadings(false);
		QVERIFY(!model.toXml(doc).hasAttribute(QStringLiteral("group_headings")));
		QCOMPARE(model.rowCount(), 4);
	}

		//Print or export one group (#730): the groups offered, in the
		//order of their first folio, each followed by its sub-groups
	void groupChoicesInFolioOrder()
	{
		using namespace FolioGroupSelection;
		const QList<Place> places {
			{QStringLiteral("A"), QStringLiteral("X")},
			{QStringLiteral("B"), QStringLiteral("X")},
			{QStringLiteral("A"), QStringLiteral("Y")},
			{QString(), QString()},
			{QStringLiteral("A"), QStringLiteral("X")},
			{QStringLiteral("L"), QStringLiteral("M")},
			{QStringLiteral("L"), QStringLiteral("M")},
			{QStringLiteral("B"), QString()},
		};
		QStringList texts;
		QList<int> counts;
		for (const Choice &c : choices(places)) {
			texts << c.text();
			counts << c.count;
		}
			// B's only named sub-group does not hold all of B, so it is
			// offered; L's one sub-group is all of L, so it is not
		QCOMPARE(texts, (QStringList{"A", "A / X", "A / Y", "B", "B / X", "L"}));
		QCOMPARE(counts, (QList<int>{3, 2, 1, 2, 1, 2}));
		QVERIFY(choices(QList<Place>{{}, {}}).isEmpty());
	}

	void groupChoiceMatches()
	{
		using namespace FolioGroupSelection;
		const Place ax {QStringLiteral("A"), QStringLiteral("X")};
		QVERIFY(matches(ax, Choice{QStringLiteral("A"), {}, false, 0}));
		QVERIFY(matches(ax, Choice{QStringLiteral("A"), QStringLiteral("X"), true, 0}));
		QVERIFY(!matches(ax, Choice{QStringLiteral("A"), QStringLiteral("Y"), true, 0}));
		QVERIFY(!matches(ax, Choice{QStringLiteral("B"), {}, false, 0}));
			// exact text: no case folding, no part match
		QVERIFY(!matches(ax, Choice{QStringLiteral("a"), {}, false, 0}));
	}

		//A folio's own group wins over its plant, as in its title block
	void selectTakesTheResolvedGroup()
	{
		QETProject project;
		Diagram *one = project.addNewDiagram();
		Diagram *two = project.addNewDiagram();
		Diagram *three = project.addNewDiagram();
		setFolio(one, QStringLiteral("FACTORY"), QStringLiteral("CP1"));
		setFolio(two, QStringLiteral("FACTORY"), QStringLiteral("CP2"),
			 QStringLiteral("Lists"), QStringLiteral("Material list"));
		setFolio(three, QStringLiteral("FACTORY"), QStringLiteral("CP2"));

		using FolioGroupSelection::Choice;
		QCOMPARE(FolioGroupSelection::select(project.diagrams(),
			Choice{QStringLiteral("FACTORY"), {}, false, 0}),
			(QList<Diagram *>{one, three}));
		QCOMPARE(FolioGroupSelection::select(project.diagrams(),
			Choice{QStringLiteral("FACTORY"), QStringLiteral("CP2"), true, 0}),
			(QList<Diagram *>{three}));
		QCOMPARE(FolioGroupSelection::select(project.diagrams(),
			Choice{QStringLiteral("Lists"), {}, false, 0}),
			(QList<Diagram *>{two}));
	}

		//Group properties (#730): the group's value is the one most
		//folios have; on a tie the first
	void groupValueIsTheMostCommon()
	{
		using namespace FolioGroupEdit;
		TitleBlockProperties a, b, c;
		a.plant = QStringLiteral("P1");
		b.plant = QStringLiteral("P2");
		c.plant = QStringLiteral("P2");
		State s = state({a, b, c}, Field::Plant);
		QCOMPARE(s.value, QStringLiteral("P2"));
		QCOMPARE(s.own, 1);
		s = state({a, b}, Field::Plant);
		QCOMPARE(s.value, QStringLiteral("P1"));
		QCOMPARE(s.own, 1);
		s = state({a, b, c}, Field::DocumentKind);
		QCOMPARE(s.value, QString());
		QCOMPARE(s.own, 0);
	}

		//A folio with its own value keeps it, unless asked
	void ownValueIsKept()
	{
		using namespace FolioGroupEdit;
		TitleBlockProperties a, b, c;
		a.plant = b.plant = QStringLiteral("P1");
		c.plant = QStringLiteral("SPECIAL");
		const QList<Change> changes {
			{Field::Plant, QStringLiteral("P1"), QStringLiteral("P9")},
			{Field::HigherPlant, QString(), QStringLiteral("A1")}};

		QList<TitleBlockProperties> r = apply({a, b, c}, changes, false);
		QCOMPARE(r.at(0).plant, QStringLiteral("P9"));
		QCOMPARE(r.at(1).plant, QStringLiteral("P9"));
		QCOMPARE(r.at(2).plant, QStringLiteral("SPECIAL"));
		for (const TitleBlockProperties &tb : r)
			QCOMPARE(tb.higher_plant, QStringLiteral("A1"));

		r = apply({a, b, c}, changes, true);
		QCOMPARE(r.at(2).plant, QStringLiteral("P9"));
	}

		//The dialog asks only for the fields edited, the box ticked or not:
		//a field left as it is never overwrites the folios' own values
	void dialogChangesOnlyEditedFields()
	{
		QETProject project;
		Diagram *one = project.addNewDiagram();
		Diagram *two = project.addNewDiagram();
		Diagram *three = project.addNewDiagram();
		setFolio(one, QStringLiteral("P1"), QStringLiteral("L1"));
		setFolio(two, QStringLiteral("P1"), QStringLiteral("L1"));
		setFolio(three, QStringLiteral("P1"), QStringLiteral("OWN"));

		FolioGroupDialog dialog(QStringLiteral("P1"), {one, two, three});
		const QList<QLineEdit *> edits = dialog.findChildren<QLineEdit *>();
		const QList<FolioGroupEdit::Field> fields = FolioGroupEdit::fields();
		QCOMPARE(edits.size(), fields.size());
		dialog.findChild<QCheckBox *>()->setChecked(true);
		QVERIFY(dialog.changes().isEmpty());

		edits.at(fields.indexOf(FolioGroupEdit::Field::Plant))->setText(QStringLiteral("P2"));
		const QList<FolioGroupEdit::Change> changes = dialog.changes();
		QCOMPARE(changes.size(), 1);
		QCOMPARE(changes.first().field, FolioGroupEdit::Field::Plant);
		QVERIFY(dialog.changeOwn());
	}

		//One undo step for the whole group; undone, every folio is back
	void groupEditIsOneUndoStep()
	{
		QETProject project;
		Diagram *one = project.addNewDiagram();
		Diagram *two = project.addNewDiagram();
		Diagram *three = project.addNewDiagram();
		setFolio(one, QStringLiteral("P1"), QStringLiteral("L1"));
		setFolio(two, QStringLiteral("P1"), QStringLiteral("L2"));
		setFolio(three, QStringLiteral("OWN"), QStringLiteral("L1"));
		const TitleBlockProperties before_three =
			three->border_and_titleblock.exportTitleBlock();

		using namespace FolioGroupEdit;
		QUndoCommand *cmd = command({one, two, three},
			{{Field::Plant, QStringLiteral("P1"), QStringLiteral("P2")},
			 {Field::DocumentKind, QString(), QStringLiteral("FS")}}, false);
		QVERIFY(cmd);
			// no folio is shown in turn: the user stays where they are
		QSignalSpy shown_one(one, &Diagram::showDiagram);
		QSignalSpy shown_two(two, &Diagram::showDiagram);
		QSignalSpy shown_three(three, &Diagram::showDiagram);
		const int before = project.undoStack()->count();
		project.undoStack()->push(cmd);
		QCOMPARE(project.undoStack()->count(), before + 1);

		QCOMPARE(one->border_and_titleblock.plant(), QStringLiteral("P2"));
		QCOMPARE(two->border_and_titleblock.plant(), QStringLiteral("P2"));
		QCOMPARE(three->border_and_titleblock.plant(), QStringLiteral("OWN"));
		QCOMPARE(three->border_and_titleblock.exportTitleBlock().document_kind,
			 QStringLiteral("FS"));
			// the title block shows it
		QCOMPARE(shown(one, QStringLiteral("plant")), QStringLiteral("P2"));

		project.undoStack()->undo();
		QCOMPARE(one->border_and_titleblock.plant(), QStringLiteral("P1"));
		QCOMPARE(two->border_and_titleblock.plant(), QStringLiteral("P1"));
		TitleBlockProperties now_three = three->border_and_titleblock.exportTitleBlock();
		QVERIFY(!(now_three != before_three));
		project.undoStack()->redo();
		QCOMPARE(two->border_and_titleblock.plant(), QStringLiteral("P2"));
		QCOMPARE(shown_one.count() + shown_two.count() + shown_three.count(), 0);

			// nothing to change: no undo step
		QVERIFY(!command({one, two}, {{Field::Plant, QStringLiteral("NONE"),
			QStringLiteral("X")}}, false));
	}

		//Levels (#730): " / " splits a name, a bare "/" does not
	void groupLevels()
	{
		using FolioGroupSelection::levels;
		QCOMPARE(levels(QStringLiteral("PlantA / LocX")), (QStringList{"PlantA", "LocX"}));
		QCOMPARE(levels(QStringLiteral("I/O lists")), (QStringList{"I/O lists"}));
		QCOMPARE(levels(QStringLiteral(" A  /  B / ")), (QStringList{"A", "B"}));
		QVERIFY(levels(QString()).isEmpty());
	}

		//A group picks the folios of its levels below; the list is a
		//tree, depth first
	void groupChoicesWithLevels()
	{
		using namespace FolioGroupSelection;
		const QList<Place> places {
			{QStringLiteral("A / X"), QStringLiteral("C")},
			{QStringLiteral("B"), QString()},
			{QStringLiteral("A / Y"), QString()},
			{QStringLiteral("A / X"), QStringLiteral("T")},
		};
		QStringList texts;
		QList<int> depths;
		for (const Choice &c : choices(places)) {
			texts << c.text();
			depths << c.depth;
		}
		QCOMPARE(texts, (QStringList{"A", "A / X", "A / X / C", "A / X / T", "A / Y", "B"}));
		QCOMPARE(depths, (QList<int>{0, 1, 2, 2, 1, 0}));

		const Choice a {QStringLiteral("A"), {}, false, 0};
		QVERIFY(matches(places.at(0), a));
		QVERIFY(matches(places.at(2), a));
		QVERIFY(!matches(places.at(1), a));
		QVERIFY(!matches({QStringLiteral("AB"), {}}, a));
		const Choice ax {QStringLiteral("A / X"), {}, false, 0};
		QVERIFY(!matches(places.at(2), ax));
		const Choice axc {QStringLiteral("A / X"), QStringLiteral("C"), true, 0};
		QVERIFY(matches(places.at(0), axc));
		QVERIFY(!matches(places.at(3), axc));
			// a blank name picks nothing
		QVERIFY(!matches(places.at(0), Choice{QStringLiteral(" "), {}, false, 0}));
		QVERIFY(!matches(places.at(0), Choice{QStringLiteral("/ "), {}, false, 0}));
		QVERIFY(!matches(places.at(0), Choice{QStringLiteral("A / X"), QStringLiteral(" "), true, 0}));
	}

	void summaryHeadingsWithLevels()
	{
		QETProject project;
		Diagram *one = project.addNewDiagram();
		Diagram *two = project.addNewDiagram();
		Diagram *three = project.addNewDiagram();
		setFolio(one, QString(), QString(), QStringLiteral("PlantA / LocX"), QStringLiteral("Circuits"));
		setFolio(two, QString(), QString(), QStringLiteral("PlantA / LocX"), QStringLiteral("Terminals"));
		setFolio(three, QString(), QString(), QStringLiteral("PlantA / LocY"), QString());
		for (auto [d, t] : {std::pair{one, "one"}, {two, "two"}, {three, "three"}}) {
			TitleBlockProperties tb = d->border_and_titleblock.exportTitleBlock();
			tb.title = QString::fromLatin1(t);
			d->border_and_titleblock.importTitleBlock(tb);
		}
		project.dataBase()->updateDB();

		ProjectDBModel model(&project);
		model.setIdentifier(QStringLiteral("summary"));
		model.setQuery(QStringLiteral("SELECT title FROM project_summary_view ORDER BY pos"));
		model.setGroupHeadings(true);
		QCOMPARE(column0(model), (QStringList{"PlantA", "    LocX", "        Circuits", "one",
						      "        Terminals", "two", "    LocY", "three"}));

			// a group after one of its own levels gets its heading again;
			// a sub-group of no group is set in under "No group"
		setFolio(three, QString(), QString(), QStringLiteral("PlantA"), QString());
		Diagram *four = project.addNewDiagram();
		setFolio(four, QString(), QString(), QString(), QStringLiteral("Loose"));
		TitleBlockProperties tb = four->border_and_titleblock.exportTitleBlock();
		tb.title = QStringLiteral("four");
		four->border_and_titleblock.importTitleBlock(tb);
		project.dataBase()->updateDB();
		model.setGroupHeadings(false);
		model.setGroupHeadings(true);
		QCOMPARE(column0(model), (QStringList{"PlantA", "    LocX", "        Circuits", "one",
						      "        Terminals", "two", "PlantA", "three",
						      "No group", "    Loose", "four"}));
	}

		//The summary's query dialog has the tick box, off by default
	void summaryDialogHasTheTickBox()
	{
		SummaryQueryWidget widget;
		auto *box = widget.findChild<QCheckBox *>(QStringLiteral("m_group_headings_cb"));
		QVERIFY(box);
		QVERIFY(!widget.groupHeadings());
		widget.setGroupHeadings(true);
		QVERIFY(box->isChecked());
		QVERIFY(widget.groupHeadings());
	}

		//Folios without a group get their heading wherever they are,
		//first in the list too
	void firstFolioWithoutGroup()
	{
		QETProject project;
		Diagram *one = project.addNewDiagram();
		Diagram *two = project.addNewDiagram();
		setFolio(one, QString(), QString(), QString(), QStringLiteral("S"));
		setFolio(two, QStringLiteral("PA"), QString());
		for (auto [d, t] : {std::pair{one, "one"}, {two, "two"}}) {
			TitleBlockProperties tb = d->border_and_titleblock.exportTitleBlock();
			tb.title = QString::fromLatin1(t);
			d->border_and_titleblock.importTitleBlock(tb);
		}
		project.dataBase()->updateDB();
		ProjectDBModel model(&project);
		model.setIdentifier(QStringLiteral("summary"));
		model.setQuery(QStringLiteral("SELECT title FROM project_summary_view ORDER BY pos"));
		model.setGroupHeadings(true);
		QCOMPARE(column0(model), (QStringList{"No group", "    S", "one", "PA", "two"}));
	}
};

QET_APP_TEST_MAIN(tst_foliogroup)
#include "tst_foliogroup.moc"
