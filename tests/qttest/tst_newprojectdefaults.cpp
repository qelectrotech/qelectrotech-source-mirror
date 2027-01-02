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
// SPDX-License-Identifier: GPL-2.0-or-later
/*
	The options a new project starts with (Configure QElectroTech > New
	project > Options, discussion #2351): as they always were when nothing
	is chosen, the ones chosen else, and never those of a project saved.
*/
#include "qetapptest.h"

#include "borderproperties.h"
#include "bordertitleblock.h"
#include "conductorproperties.h"
#include "project/newprojectdefaults.h"
#include "properties/xrefproperties.h"
#include "qetproject.h"
#include "qetresult.h"
#include "ui/configpage/configpages.h"
#include "ui/configpage/newprojectoptionswidget.h"
#include "ui/configpage/projectconfigpages.h"
#include "utils/configprofile.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QTemporaryDir>

using LabelShows = QETProject::DesignationDisplay;
using Standard = QETProject::DrawingStandard;

class tst_newprojectdefaults : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

	/// Every option the other way than as built
	static NewProjectDefaults allChanged()
	{
		NewProjectDefaults d;
		d.auto_conductor = false;
		d.follow_device_types = true;
		d.contacts_follow_id = true;
		d.plant_and_location_inherited = true;
		d.terminal_sides = true;
		d.number_wires = true;
		d.number_cables = true;
		d.designation_display = LabelShows::Short;
		d.drawing_standard = Standard::Iec;
		return d;
	}

	static void compare(QETProject &project, const NewProjectDefaults &d)
	{
		QCOMPARE(project.autoConductor(), d.auto_conductor);
		QCOMPARE(project.followDeviceTypes(), d.follow_device_types);
		QCOMPARE(project.contactsFollowId(), d.contacts_follow_id);
		QCOMPARE(project.plantAndLocationInherited(), d.plant_and_location_inherited);
		QCOMPARE(project.terminalSides(), d.terminal_sides);
		QCOMPARE(project.projectProperties().value(QStringLiteral("wire_number_pattern_active")).toString()
				 == QLatin1String("true"), d.number_wires);
		QCOMPARE(project.hasCableAutoNum(), d.number_cables);
		QCOMPARE(project.designationDisplay(), d.designation_display);
		QCOMPARE(project.drawingStandard(), d.drawing_standard);
	}

	static QStringList optionKeys()
	{
		QTemporaryDir dir;
		QSettings settings(dir.filePath(QStringLiteral("k.conf")), QSettings::IniFormat);
		allChanged().toSettings(settings);
		return settings.allKeys();
	}

private slots:
	void cleanup()
	{
		QSettings settings;
		const QStringList keys = settings.allKeys();
		for (const QString &key : keys)
			if (key.startsWith(QLatin1String("diagrameditor/default"))) settings.remove(key);
	}

	void nothingChosenIsAsBefore()
	{
		QETProject fresh;
		QVERIFY(fresh.autoConductor());
		QVERIFY(!fresh.followDeviceTypes());
		QVERIFY(!fresh.contactsFollowId());
		QVERIFY(!fresh.plantAndLocationInherited());
		QVERIFY(!fresh.terminalSides());
		QCOMPARE(fresh.designationDisplay(), LabelShows::Label);
		QCOMPARE(fresh.drawingStandard(), Standard::AsBefore);
		QVERIFY(!fresh.projectProperties().contains(QETProject::drawingStandardKey()));
	}

	void eachOptionIsTakenAlone_data()
	{
		QTest::addColumn<QString>("key");
		for (const QString &key : optionKeys()) QTest::newRow(qPrintable(key)) << key;
	}

	/// One key at a time, so that no option is read from another's key
	void eachOptionIsTakenAlone()
	{
		QFETCH(QString, key);
		QSettings all(m_dir.filePath(QStringLiteral("one.conf")), QSettings::IniFormat);
		allChanged().toSettings(all);
		QSettings().setValue(key, all.value(key));

		const NewProjectDefaults one = NewProjectDefaults::fromSettings(QSettings());
		const NewProjectDefaults built, changed = allChanged();
		int differ = 0;
		differ += one.auto_conductor != built.auto_conductor;
		differ += one.follow_device_types != built.follow_device_types;
		differ += one.contacts_follow_id != built.contacts_follow_id;
		differ += one.plant_and_location_inherited != built.plant_and_location_inherited;
		differ += one.terminal_sides != built.terminal_sides;
		differ += one.number_wires != built.number_wires;
		differ += one.number_cables != built.number_cables;
		differ += one.designation_display != built.designation_display;
		differ += one.drawing_standard != built.drawing_standard;
		QCOMPARE(differ, 1);
		QETProject fresh;
		compare(fresh, one);
	}

	/// A project takes the options, saves them, and keeps them whatever
	/// the settings say later; one saved before does not take them
	void aProjectKeepsItsOwn()
	{
		QCOMPARE(optionKeys().size(), 9);
		const QString before = m_dir.filePath(QStringLiteral("before.qet"));
		const QString after = m_dir.filePath(QStringLiteral("after.qet"));
		{
			QETProject project;
			project.addNewDiagram();
			project.setFilePath(before);
			QVERIFY(project.write().isOk());
		}
		QSettings settings;
		allChanged().toSettings(settings);
		{
			QETProject project;
			compare(project, allChanged());
			QVERIFY(!project.projectWasModified());
			Diagram *folio = project.addNewDiagram();
				//The ninth row: H then J in IEC, I otherwise
			QCOMPARE(folio->border_and_titleblock.rowLabel(9), QStringLiteral("J"));
			project.setFilePath(after);
			QVERIFY(project.write().isOk());
		}
		{
			QETProject old(before);
			QCOMPARE(old.state(), QETProject::Ok);
			compare(old, NewProjectDefaults());
		}
		NewProjectDefaults().toSettings(settings);
		QETProject back(after);
		QCOMPARE(back.state(), QETProject::Ok);
		compare(back, allChanged());
	}

	/// A saved configuration carries them with the new project defaults
	void theyBelongToTheNewProjectPart()
	{
		for (const QString &key : optionKeys())
			QCOMPARE(ConfigProfile::partOf(key), ConfigProfile::Part::NewProject);
	}

	void anUnknownValueIsAsBuilt()
	{
		QSettings settings;
		settings.setValue(QStringLiteral("diagrameditor/defaultdrawingstandard"), QStringLiteral("din"));
		settings.setValue(QStringLiteral("diagrameditor/defaultdesignationdisplay"), QStringLiteral("long"));
		QETProject fresh;
		compare(fresh, NewProjectDefaults());
		QVERIFY(!fresh.projectProperties().contains(QETProject::drawingStandardKey()));
	}

	/// Confirming the page untouched writes none of them
	void thePageUntouchedWritesNothing()
	{
		NewDiagramPage page;
		page.applyConf();
		for (const QString &key : optionKeys())
			QVERIFY2(!QSettings().contains(key), qPrintable(key));
	}

	void thePageWritesWhatIsChosen()
	{
		{
			NewDiagramPage page;
			auto *options = page.findChild<NewProjectOptionsWidget *>();
			QVERIFY(options);
			const QList<QCheckBox *> boxes = options->findChildren<QCheckBox *>();
			QCOMPARE(boxes.size(), 7);
			for (QCheckBox *box : boxes) box->toggle();
			auto *display = options->findChild<QComboBox *>(QStringLiteral("designationDisplay"));
			display->setCurrentIndex(display->findData(static_cast<int>(LabelShows::Short)));
			auto *standard = options->findChild<QComboBox *>(QStringLiteral("drawingStandard"));
			standard->setCurrentIndex(standard->findData(QStringLiteral("iec")));
			page.applyConf();
		}
		QETProject fresh;
		compare(fresh, allChanged());
			//And the page shows them again
		NewDiagramPage again;
		const NewProjectDefaults shown = again.findChild<NewProjectOptionsWidget *>()->defaults();
		compare(fresh, shown);
	}

	/// Picking IEC gives the labels and wire texts on the other tabs, as
	/// it does in the project properties; picking As before takes them back
	void pickingIecChangesTheOtherTabs()
	{
		const auto pick = [](const QString &name) {
			NewDiagramPage page;
			auto *standard = page.findChild<NewProjectOptionsWidget *>()
					->findChild<QComboBox *>(QStringLiteral("drawingStandard"));
			standard->setCurrentIndex(standard->findData(name));
			emit standard->activated(standard->currentIndex());
			page.applyConf();
		};
		const QString xref_before = XRefProperties::defaultProperties()
				.value(QStringLiteral("coil")).masterLabel();
		const auto side_before = ConductorProperties::defaultProperties().m_horizontal_alignment;

		pick(QStringLiteral("iec"));
		QVERIFY(XRefProperties::defaultProperties()
				.value(QStringLiteral("coil")).masterLabel() != xref_before);
		QVERIFY(ConductorProperties::defaultProperties().m_horizontal_alignment != side_before);

		pick(QString());
		QCOMPARE(XRefProperties::defaultProperties()
				 .value(QStringLiteral("coil")).masterLabel(), xref_before);
		QCOMPARE(ConductorProperties::defaultProperties().m_horizontal_alignment, side_before);
	}

	/// Same option, same words: the page borrows the translations of the
	/// project properties, which only works while the texts are the same
	void theWordsAreThoseOfTheProjectProperties()
	{
		QETProject project;
		ProjectMainConfigPage of_project(&project);
		NewProjectOptionsWidget options{NewProjectDefaults()};
		for (const char *name : {"plantAndLocationInherited", "followDeviceTypes",
				 "contactsFollowId", "terminalSides"}) {
			auto *here = options.findChild<QCheckBox *>(QLatin1String(name));
			auto *there = of_project.findChild<QCheckBox *>(QLatin1String(name));
			QVERIFY2(here && there, name);
			QCOMPARE(here->text(), there->text());
			QCOMPARE(here->toolTip(), there->toolTip());
		}
		for (const char *name : {"drawingStandard", "designationDisplay"}) {
			auto *here = options.findChild<QComboBox *>(QLatin1String(name));
			auto *there = of_project.findChild<QComboBox *>(QLatin1String(name));
			QVERIFY2(here && there, name);
			QCOMPARE(here->count(), there->count());
			for (int i = 0 ; i < here->count() ; ++i) {
				QCOMPARE(here->itemText(i), there->itemText(i));
				QCOMPARE(here->itemData(i), there->itemData(i));
			}
		}
	}

	/// A project has them in its properties, not on its page for new sheets
	void theSheetPageOfAProjectHasNoOptions()
	{
		QETProject project;
		NewDiagramPage page(&project);
		QVERIFY(!page.findChild<NewProjectOptionsWidget *>());
	}
};

QET_APP_TEST_MAIN(tst_newprojectdefaults)
#include "tst_newprojectdefaults.moc"
