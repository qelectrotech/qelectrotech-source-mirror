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
#include "diagram.h"
#include "diagramcontext.h"
#include "projectcheck.h"
#include "projectcheck/checksettings.h"
#include "projectcheck/titleblockcheck.h"
#include "qetapp.h"
#include "qetapptest.h"
#include "qetgraphicsitem/independenttextitem.h"
#include "qetproject.h"
#include "qetresult.h"
#include "projectcheck/livecheck.h"
#include "undocommand/changetitleblockcommand.h"
#include "utils/qetsettings.h"
#include "titleblock/templatescollection.h"
#include "titleblockproperties.h"
#include "ui/checkpaneldockwidget.h"
#include "ui/configpage/projectconfigpages.h"
#include "ui/titlefieldsmenu.h"

#include <QDomDocument>
#include <QFile>
#include <QMenu>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QtTest>

#include <functional>

/**
	The checks of the title blocks and of empty folios, all off until
	switched on: fields left empty, fields that are not the same on every
	folio, folios with nothing drawn on them, folios with the same number.
*/
class tst_titleblockcheck : public QObject
{
	Q_OBJECT

	using Kind = ProjectCheck::Kind;
	using Fields = TitleBlockCheck::Fields;

		/// A folio whose title block shows the author, a field of the
		/// user's own, "client", and fields QElectroTech fills in
	static Diagram *folio(QETProject &project, const QString &author, const QString &client,
						  const QString &title = QStringLiteral("Power"))
	{
		auto *collection = project.embeddedTitleBlockTemplatesCollection();
		if (!collection->templates().contains(QStringLiteral("small"))) {
			QDomDocument xml;
			xml.setContent(QStringLiteral(R"(<titleblocktemplate name="small"><information/>
<logos/><grid rows="25;" cols="100;100;100;100;">
<field row="0" col="0" name="a"><value><translation lang="en">%{author}</translation></value></field>
<field row="0" col="1" name="b"><value><translation lang="en">%{client}</translation></value></field>
<field row="0" col="2" name="c"><value><translation lang="en">%{title}</translation></value></field>
<field row="0" col="3" name="d"><value><translation lang="en">%{previous-folio-num}%{savedfilename}</translation></value></field>
</grid></titleblocktemplate>)"));
			if (!collection->setTemplateXmlDescription(QStringLiteral("small"), xml.documentElement()))
				return nullptr;
		}
		Diagram *diagram = project.addNewDiagram();
		TitleBlockProperties block = diagram->border_and_titleblock.exportTitleBlock();
		block.author = author;
		block.title = title;
		block.filename.clear();
		block.template_name = QStringLiteral("small");
		block.collection = QET::QetCollection::Embedded;
		if (!client.isNull()) block.context.addValue(QStringLiteral("client"), client);
		diagram->border_and_titleblock.importTitleBlock(block);
		diagram->setTitleBlockTemplate(QStringLiteral("small"));
		return diagram;
	}

		/// A folio by Rossi whose title block shows @p value in one cell
	static Diagram *rows(QETProject &project, const QString &value)
	{
		QDomDocument xml;
		xml.setContent(QStringLiteral(R"(<titleblocktemplate name="rows"><information/>
<logos/><grid rows="25;" cols="100;">
<field row="0" col="0" name="a"><value><translation lang="en">%1</translation></value></field>
</grid></titleblocktemplate>)").arg(value));
		if (!project.embeddedTitleBlockTemplatesCollection()
				->setTemplateXmlDescription(QStringLiteral("rows"), xml.documentElement()))
			return nullptr;
		Diagram *diagram = project.addNewDiagram();
		TitleBlockProperties block = diagram->border_and_titleblock.exportTitleBlock();
		block.author = QStringLiteral("Rossi");
		block.template_name = QStringLiteral("rows");
		block.collection = QET::QetCollection::Embedded;
		diagram->border_and_titleblock.importTitleBlock(block);
		diagram->setTitleBlockTemplate(QStringLiteral("rows"));
		return diagram;
	}

	static QStringList texts(QETProject &project, Kind kind)
	{
		QStringList out;
		for (const auto &finding : ProjectCheck::run(&project, kind).findings) out << finding.text;
		return out;
	}

	static void choose(QETProject &project, Fields which, const QStringList &fields)
	{
		project.setProjectProperties(TitleBlockCheck::withFields(project.projectProperties(), which, fields));
	}

private slots:
	void initTestCase() { QETApp::instance(); }

	void offUntilSwitchedOn()
	{
		QETProject project;
		project.addNewDiagram();
		for (Kind kind : {Kind::TitleFieldsEmpty, Kind::TitleFieldsDiffer, Kind::EmptyFolios}) {
			QVERIFY(ProjectCheck::kinds().contains(kind));
			QVERIFY(!ProjectCheck::title(kind).isEmpty() && !ProjectCheck::toolTip(kind).isEmpty());
			QVERIFY(!CheckSettings::ruleEnabled(&project, kind));
			CheckSettings::setRuleEnabled(&project, kind, true);
			QVERIFY(CheckSettings::ruleEnabled(&project, kind));
		}
	}

		/// One line for a field, with the folios it is empty on; what
		/// QElectroTech fills in is not asked for
	void emptyFieldsAreListedByField()
	{
		QETProject project;
		auto *one = folio(project, QString(), QStringLiteral("ACME"));
		auto *two = folio(project, QStringLiteral(" "), QString());
		auto *three = folio(project, QStringLiteral("Rossi"), QStringLiteral("ACME"));
		QVERIFY(one && two && three);
		QCOMPARE(TitleBlockCheck::shownFields(&project),
				 QStringList({"author", "client", "title"}));

		const auto found = ProjectCheck::run(&project, Kind::TitleFieldsEmpty).findings;
		QCOMPARE(texts(project, Kind::TitleFieldsEmpty),
				 QStringList({"Title block: Author is empty", "Title block: client is empty"}));
		QCOMPARE(found.first().places.size(), 2);
		QCOMPARE(found.first().places.at(0).diagram, one->uuid());
		QCOMPARE(found.first().places.at(1).diagram, two->uuid());
		QVERIFY(found.first().places.first().canShow());

			// a value of the project shows on every folio
		DiagramContext properties = project.projectProperties();
		properties.addValue(QStringLiteral("client"), QStringLiteral("ACME"));
		project.setProjectProperties(properties);
		QCOMPARE(texts(project, Kind::TitleFieldsEmpty), QStringList({"Title block: Author is empty"}));

			// accepted once, it stays so when another folio is as empty
		const QString id = CheckSettings::findingId(Kind::TitleFieldsEmpty, found.first());
		QVERIFY(folio(project, QString(), QString()));
		QCOMPARE(CheckSettings::findingId(Kind::TitleFieldsEmpty,
					ProjectCheck::run(&project, Kind::TitleFieldsEmpty).findings.first()), id);
	}

		/// The title blocks are read without building the folios: opening
		/// Project properties on a large project stays quick
	void theFoliosAreNotBuilt()
	{
		QTemporaryDir directory;
		const QString path = directory.filePath(QStringLiteral("example.qet"));
		QVERIFY(QFile::copy(QStringLiteral(QET_EXAMPLES_DIR "/m_000.qet"), path));
		QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
		QETProject project(path);
		const int before = project.unloadedFolioCount();
		if (!before) QSKIP("the folios are built when the project is opened");
		QVERIFY(TitleBlockCheck::shownFields(&project).contains(QStringLiteral("author")));
		QVERIFY(texts(project, Kind::TitleFieldsEmpty).isEmpty());
		ProjectCheck::run(&project, Kind::TitleFieldsDiffer);
		QCOMPARE(project.unloadedFolioCount(), before);
	}

	void aFolioWithNoTitleBlockIsNotChecked()
	{
		QETProject project;
		auto *one = folio(project, QString(), QString());
		QVERIFY(one);
		QCOMPARE(texts(project, Kind::TitleFieldsEmpty).size(), 2);
		one->border_and_titleblock.displayTitleBlock(false);
		QVERIFY(texts(project, Kind::TitleFieldsEmpty).isEmpty());
	}

		/// Only the fields chosen, stored in the project and nothing
		/// stored for the default
	void theFieldsAreChosen()
	{
		QETProject project;
		QVERIFY(folio(project, QString(), QString()));
		choose(project, Fields::Filled, {"client"});
		QCOMPARE(texts(project, Kind::TitleFieldsEmpty), QStringList({"Title block: client is empty"}));
		QVERIFY(CheckSettings::isCheckKey(TitleBlockCheck::key(Fields::Filled)));
		QVERIFY(CheckSettings::isCheckKey(TitleBlockCheck::key(Fields::Same)));

		QTemporaryDir directory;
		project.setFilePath(directory.filePath(QStringLiteral("fields.qet")));
		QVERIFY(project.write().isOk());
		QETProject again(project.filePath());
		QCOMPARE(TitleBlockCheck::fields(again.projectProperties(), Fields::Filled), QStringList({"client"}));

		choose(project, Fields::Filled, {});
		choose(project, Fields::Same, {"author"});
		QCOMPARE(project.projectProperties().contains(TitleBlockCheck::key(Fields::Filled)), false);
		QCOMPARE(project.projectProperties().contains(TitleBlockCheck::key(Fields::Same)), false);
	}

		/// The folios that do not say what most of them say
	void differentFieldsAreListed()
	{
		QETProject project;
		QVERIFY(folio(project, QStringLiteral("Bianchi"), QStringLiteral("A")));
		auto *odd = project.diagrams().last();
		QVERIFY(folio(project, QStringLiteral("Rossi"), QStringLiteral("B")));
		QVERIFY(folio(project, QStringLiteral("Rossi "), QString()));
		QVERIFY(folio(project, QString(), QString()));   // empty is no value
		auto found = ProjectCheck::run(&project, Kind::TitleFieldsDiffer).findings;
		QCOMPARE(found.size(), 1);
		QVERIFY2(found.first().text.contains(QStringLiteral("Author is not the same on every folio: Rossi (2")),
				 qPrintable(found.first().text));
		QCOMPARE(found.first().places.size(), 1);
		QCOMPARE(found.first().places.first().diagram, odd->uuid());
		QCOMPARE(found.first().places.first().text, QStringLiteral("Bianchi"));

		choose(project, Fields::Same, {"client"});
		found = ProjectCheck::run(&project, Kind::TitleFieldsDiffer).findings;
		QCOMPARE(found.size(), 1);
		QVERIFY(found.first().text.contains(QStringLiteral("client")));
			// a third value is something new, not what was accepted
		const QString id = CheckSettings::findingId(Kind::TitleFieldsDiffer, found.first());
		QVERIFY(folio(project, QString(), QStringLiteral("C")));
		QVERIFY(CheckSettings::findingId(Kind::TitleFieldsDiffer,
					ProjectCheck::run(&project, Kind::TitleFieldsDiffer).findings.first()) != id);
	}

	void emptyFoliosAreListed()
	{
		QETProject project;
		auto *drawn = folio(project, QString(), QString());
		auto *empty = folio(project, QString(), QString(), QStringLiteral("Spare"));
		QVERIFY(drawn && empty);
		drawn->addItem(new IndependentTextItem(QStringLiteral("a note")));
		const auto found = ProjectCheck::run(&project, Kind::EmptyFolios).findings;
		QCOMPARE(found.size(), 1);
		QCOMPARE(found.first().text, QStringLiteral("Nothing is drawn on this folio: Spare"));
		QCOMPARE(found.first().places.first().diagram, empty->uuid());
	}

		/// RSWire's rule: a page number is unique within its installation,
		/// whatever the location. Off without the setting
	void sameFolioNumbersAreListed()
	{
		QETProject project;
		const auto numbered = [&project](const QString &number, const QString &plant,
										 const QString &location) {
			auto *diagram = folio(project, QString(), QString());
			auto properties = diagram->border_and_titleblock.exportTitleBlock();
			properties.folio = number;
			properties.plant = plant;
			properties.locmach = location;
			diagram->border_and_titleblock.importTitleBlock(properties);
			return diagram;
		};
		auto *one = numbered(QStringLiteral("5"), QStringLiteral("P1"), QStringLiteral("A"));
		auto *two = numbered(QStringLiteral("5 "), QStringLiteral("P1"), QStringLiteral("B"));
		numbered(QStringLiteral("5"), QStringLiteral("P2"), QString());
		numbered(QStringLiteral("5"), QString(), QString());
		numbered(QString(), QString(), QString());   // no number is none twice
		numbered(QString(), QString(), QString());
		numbered(QStringLiteral("%id"), QString(), QString());
		auto found = ProjectCheck::run(&project, Kind::FolioNumbers).findings;
		QCOMPARE(found.size(), 1);
		QVERIFY2(found.first().text.contains(QStringLiteral("P1"))
				 && found.first().text.contains(QStringLiteral("5")), qPrintable(found.first().text));
		QCOMPARE(found.first().places.size(), 2);
		QCOMPARE(found.first().places.at(0).diagram, one->uuid());
		QCOMPARE(found.first().places.at(1).diagram, two->uuid());
			// the number worked out counts, not what was typed: 7 is taken
		numbered(QStringLiteral("7"), QString(), QString());
		QCOMPARE(ProjectCheck::run(&project, Kind::FolioNumbers).findings.size(), 2);

		QetSettings::setCheckFolioNumbers(false);
		QVERIFY(!CheckSettings::ruleEnabled(&project, Kind::FolioNumbers));
		QetSettings::setCheckFolioNumbers(true);
		QVERIFY(CheckSettings::ruleEnabled(&project, Kind::FolioNumbers));
			// a project switched off for itself stays off, whoever edits it
		CheckSettings::setRuleEnabled(&project, Kind::FolioNumbers, false);
		QetSettings::setCheckFolioNumbers(false);
		CheckSettings::setRuleEnabled(&project, Kind::EmptyFolios, true);
		QetSettings::setCheckFolioNumbers(true);
		QVERIFY(!CheckSettings::ruleEnabled(&project, Kind::FolioNumbers));
		QetSettings::setCheckFolioNumbers(false);
	}

		/// A second folio 5 is told while drawing, and gone when put right
	void sameFolioNumberIsToldWhileDrawing()
	{
		QetSettings::setCheckFolioNumbers(true);
		QETProject project;
		auto *one = folio(project, QString(), QString());
		auto *two = folio(project, QString(), QString());
		one->border_and_titleblock.setFolio(QStringLiteral("5"));
		two->border_and_titleblock.setFolio(QStringLiteral("6"));
		LiveCheck check(&project);
		check.setQuietTime(10);
		check.setActive(true);
		QTRY_VERIFY(check.isReady());
		const auto renumber = [two, &project](const QString &number) {
			const TitleBlockProperties before = two->border_and_titleblock.exportTitleBlock();
			TitleBlockProperties after = before;
			after.folio = number;
			project.undoStack()->push(new ChangeTitleBlockCommand(two, before, after));
		};
		renumber(QStringLiteral("5"));
		QTRY_COMPARE(check.news().size(), 1);
		QCOMPARE(check.news().first().kind, Kind::FolioNumbers);
		renumber(QStringLiteral("8"));
		QTRY_COMPARE(check.news().size(), 0);
		QetSettings::setCheckFolioNumbers(false);
	}

		/// One of three folios renumbered: the two left are no news
	void fewerFoliosOfANumberAreNoNews()
	{
		QetSettings::setCheckFolioNumbers(true);
		QETProject project;
		QList<Diagram *> folios;
		for (int i = 0 ; i < 3 ; ++i)
			folios << folio(project, QString(), QString());
		for (Diagram *one : std::as_const(folios)) {
			TitleBlockProperties properties = one->border_and_titleblock.exportTitleBlock();
			properties.folio = QStringLiteral("5");
			one->border_and_titleblock.importTitleBlock(properties);
		}
		const auto same = ProjectCheck::run(&project, Kind::FolioNumbers).findings;
		QCOMPARE(same.size(), 1);
		QCOMPARE(same.first().count, 3);
		LiveCheck check(&project);
		check.setQuietTime(10);
		check.setActive(true);
		QTRY_VERIFY(check.isReady());
		const TitleBlockProperties before = folios.last()->border_and_titleblock.exportTitleBlock();
		TitleBlockProperties after = before;
		after.folio = QStringLiteral("6");
		project.undoStack()->push(new ChangeTitleBlockCommand(folios.last(), before, after));
		QTest::qWait(300);
		const auto news = check.news().size();
		QetSettings::setCheckFolioNumbers(false);
		QCOMPARE(news, 0);
	}

		/// The Check panel opens the folio itself
	void aFolioIsShown()
	{
		QETProject *project = QetAppTest::diagram()->project();
		ProjectCheck::Place place;
		place.diagram = QetAppTest::diagram()->uuid();
		QVERIFY(CheckPanelDockWidget::showPlace(project, place, QetAppTest::editor()));
		place.diagram = QUuid::createUuid();
		QVERIFY(!CheckPanelDockWidget::showPlace(project, place, QetAppTest::editor()));
			// a symbol that is gone is still said to be
		place.diagram = QetAppTest::diagram()->uuid();
		place.element = QUuid::createUuid();
		QVERIFY(!CheckPanelDockWidget::showPlace(project, place, QetAppTest::editor()));
	}

		/// Every field shown is ticked until some are taken away, and the
		/// menu stays open while they are
	void theMenuStaysOpen()
	{
		QETProject project;
		QVERIFY(folio(project, QString(), QString()));
		TitleFieldsMenu menu(Fields::Filled);
		menu.fill(&project);
		QCOMPARE(menu.actions().size(), 3);
		for (QAction *action : menu.actions()) QVERIFY(action->isChecked());
		QVERIFY(menu.fields().isEmpty());    // the default: nothing to store
		QCOMPARE(menu.summary(), QStringLiteral("Every field shown"));
			//The mouse is seen somewhere first: a press closes a menu if the mouse
			//has not moved since it opened, which Qt 6.8 believes when no mouse
			//was seen yet
		QTest::mouseMove(QetAppTest::editor(), QPoint(400, 300));
		menu.popup(QPoint(50, 50));
		QVERIFY(QTest::qWaitForWindowExposed(&menu));
		for (int i : {0, 2}) {
			const QPoint at = menu.actionGeometry(menu.actions().at(i)).center();
			QTest::mouseMove(&menu, at);
			QTest::mouseClick(&menu, Qt::LeftButton, Qt::NoModifier, at);
			QVERIFY(menu.isVisible());
			QVERIFY(!menu.actions().at(i)->isChecked());
		}
		QCOMPARE(menu.fields(), QStringList({"client"}));
		QCOMPARE(menu.summary(), QStringLiteral("client"));
		menu.close();
	}

		/// The rows for the revisions are listed, but not ticked until the
		/// user does; both that and "every field" are stored
	void revisionRowsAreLeftOut()
	{
		for (const char *name : {"a-modif", "k-date", "g-verifie", "12-rev1", "13-desr1",
								 "14-dater1", "15-initr1", "11-desc-rev", "22-rev-construct"})
			QVERIFY2(TitleBlockCheck::isRevisionField(QLatin1String(name)), name);
		for (const char *name : {"author", "rev", "indexrev", "revision", "08-rev-finale",
								 "09-dessin", "nom-client", "document-n", "0cart-client",
								 "n-affaire", "a-modification"})
			QVERIFY2(!TitleBlockCheck::isRevisionField(QLatin1String(name)), name);

		QETProject project;
		QVERIFY(rows(project, QStringLiteral("%{client}%{a-modif}%{a-date}")));
		QCOMPARE(texts(project, Kind::TitleFieldsEmpty), QStringList({"Title block: client is empty"}));
		TitleFieldsMenu menu(Fields::Filled);
		menu.fill(&project);
		QCOMPARE(menu.actions().size(), 3);
		QVERIFY(menu.fields().isEmpty());
		QCOMPARE(menu.summary(), QStringLiteral("Every field but the revision rows"));
		for (QAction *action : menu.actions()) action->setChecked(true);
		QCOMPARE(menu.fields(), QStringList({"client", "a-modif", "a-date"}));
		choose(project, Fields::Filled, menu.fields());
		QCOMPARE(texts(project, Kind::TitleFieldsEmpty).size(), 3);
	}

		/// Every field unticked: nothing is checked, and it stays so
	void noFieldIsAChoice()
	{
		QETProject project;
		QVERIFY(folio(project, QStringLiteral("Rossi"), QString()));
		QVERIFY(folio(project, QStringLiteral("Bianchi"), QString()));
		for (Fields which : {Fields::Filled, Fields::Same}) {
			const Kind kind = which == Fields::Filled ? Kind::TitleFieldsEmpty : Kind::TitleFieldsDiffer;
			QVERIFY(!texts(project, kind).isEmpty());
			TitleFieldsMenu menu(which);
			menu.fill(&project);
			for (QAction *action : menu.actions()) action->setChecked(false);
			QCOMPARE(menu.summary(), QStringLiteral("No field"));
			choose(project, which, menu.fields());
			QVERIFY(project.projectProperties().contains(TitleBlockCheck::key(which)));
			QVERIFY(texts(project, kind).isEmpty());

			TitleFieldsMenu again(which);
			again.fill(&project);
			QCOMPARE(again.actions().size(), menu.actions().size());
			for (QAction *action : again.actions()) QVERIFY(!action->isChecked());
				// ticked as at first, nothing is stored again
			for (QAction *action : again.actions())
				action->setChecked(which == Fields::Filled || action->data().toString() == QLatin1String("author"));
			choose(project, which, again.fields());
			QVERIFY(!project.projectProperties().contains(TitleBlockCheck::key(which)));
		}
	}

		/// "%{authorphone}" is one field, whatever Author says; a bare
		/// "%authorphone" is drawn as the author and "phone"
	void aFieldNamedAfterAnotherIsReported()
	{
		QETProject braced, bare;
		QVERIFY(rows(braced, QStringLiteral("%{authorphone}")));
		QCOMPARE(texts(braced, Kind::TitleFieldsEmpty), QStringList({"Title block: authorphone is empty"}));
		QVERIFY(rows(bare, QStringLiteral("%authorphone")));
		QVERIFY(texts(bare, Kind::TitleFieldsEmpty).isEmpty());
	}

		/// From the right-click menu of the check in the panel, which then
		/// lists its findings again
	void theCheckPanelChoosesTheFields()
	{
		QETProject project;
		QVERIFY(folio(project, QString(), QString()));
		CheckSettings::setRuleEnabled(&project, Kind::TitleFieldsEmpty, true);
		CheckPanelDockWidget panel;
		panel.setProject(&project);
		panel.show();
		panel.run();
		QCOMPARE(panel.checkRow(Kind::TitleFieldsEmpty)->childCount(), 2);
		const auto openMenu = [&panel](Kind kind, const std::function<void(TitleFieldsMenu *)> &then) {
			bool opened = false;
			QTimer::singleShot(0, &panel, [&opened, &then]() {
				if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
					opened = true;
					then(menu->findChild<TitleFieldsMenu *>());
					menu->close();
				}
			});
			auto *root = panel.checkRow(kind);
			panel.tree()->scrollToItem(root);
			emit panel.tree()->customContextMenuRequested(panel.tree()->visualItemRect(root).center());
			return opened;
		};
		bool listed = false;
		QVERIFY(openMenu(Kind::TitleFieldsEmpty, [&listed](TitleFieldsMenu *fields) {
			if (!fields) return;
			listed = true;
			for (QAction *action : fields->actions())
				action->setChecked(action->data().toString() == QLatin1String("client"));
		}));
		QVERIFY(listed);
		QCOMPARE(TitleBlockCheck::fields(project.projectProperties(), Fields::Filled), QStringList({"client"}));
		QCOMPARE(panel.checkRow(Kind::TitleFieldsEmpty)->childCount(), 1);
			// only the two checks that look at chosen fields offer it
		bool offered = true;
		QVERIFY(openMenu(Kind::EmptyFolios, [&offered](TitleFieldsMenu *fields) { offered = fields; }));
		QVERIFY(!offered);
	}

		/// Project properties: the same menus, beside the checks
	void theProjectPropertiesChooseTheFields()
	{
		QETProject project;
		QVERIFY(folio(project, QString(), QString()));
		ProjectMainConfigPage page(&project);
		auto *filled = page.findChild<QToolButton *>(QStringLiteral("checkTitleFilled"));
		auto *same = page.findChild<QToolButton *>(QStringLiteral("checkTitleSame"));
		QVERIFY(filled && same);
		QCOMPARE(filled->text(), QStringLiteral("Every field shown"));
		QCOMPARE(same->text(), QStringLiteral("Author"));
			// applied untouched, it stores nothing
		page.applyProjectConf();
		for (Fields which : {Fields::Filled, Fields::Same})
			QVERIFY(!project.projectProperties().contains(TitleBlockCheck::key(which)));
		for (QAction *action : filled->menu()->actions())
			action->setChecked(action->data().toString() == QLatin1String("client"));
		QCOMPARE(filled->text(), QStringLiteral("client"));
		page.applyProjectConf();
		QCOMPARE(TitleBlockCheck::fields(project.projectProperties(), Fields::Filled), QStringList({"client"}));
		QVERIFY(!project.projectProperties().contains(TitleBlockCheck::key(Fields::Same)));
			// shown again as stored
		ProjectMainConfigPage again(&project);
		QCOMPARE(again.findChild<QToolButton *>(QStringLiteral("checkTitleFilled"))->text(), QStringLiteral("client"));
	}
};

QET_APP_TEST_MAIN(tst_titleblockcheck)
#include "tst_titleblockcheck.moc"
