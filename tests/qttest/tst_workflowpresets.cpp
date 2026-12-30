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
	Settings > Workflow (discussion #2351): a way of working changes the
	settings it lists and no other, and can be undone.
*/
#include "qetapptest.h"

#include "conductorproperties.h"
#include "diagramview.h"
#include "project/newprojectdefaults.h"
#include "properties/reportproperties.h"
#include "properties/xrefproperties.h"
#include "qetproject.h"
#include "ui/configpage/generalconfigurationpage.h"
#include "ui/workflowdialog.h"
#include "utils/configprofile.h"
#include "workflow/workflowpresets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QPushButton>
#include <QRadioButton>
#include <QTemporaryDir>
#include <QTreeWidget>

using WorkflowPresets::Kind;
using Standard = QETProject::DrawingStandard;

class tst_workflowpresets : public QObject
{
	Q_OBJECT

	/// The settings, as text: true reads back as "true" from a file
	static QMap<QString, QString> all()
	{
		QMap<QString, QString> map;
		QSettings settings;
		for (const QString &key : settings.allKeys())
			if (!key.startsWith(QLatin1String("workflow/undo")))
				map.insert(key, settings.value(key).toString());
		return map;
	}

	static QRadioButton *button(WorkflowDialog &dialog, Kind kind)
	{
		for (auto *b : dialog.findChildren<QRadioButton *>())
			if (b->text() == WorkflowPresets::name(kind)) return b;
		return nullptr;
	}

private slots:
	void init()
	{
		QSettings().clear();
		DiagramView::setTerminalHelpLinesShown(true);
		QSettings().clear();
	}

	/// The Standard column is what the program does without any setting:
	/// the General page shows the same on clean settings
	void standardIsAsInstalled()
	{
		QVERIFY(WorkflowPresets::changes(Kind::Standard, Standard::AsBefore).isEmpty());

		GeneralConfigurationPage page;
		QHash<QString, QCheckBox *> boxes;
		for (auto *box : page.findChildren<QCheckBox *>()) boxes.insert(box->text(), box);
		int found = 0;
		for (Kind kind : WorkflowPresets::kinds())
			for (const auto &change : WorkflowPresets::changes(kind, Standard::AsBefore)) {
				QCheckBox *box = boxes.value(change.label);
				if (!box) continue;
				++found;
				QVERIFY2((change.before == QLatin1String("On")) == box->isChecked(),
					 qPrintable(change.key));
			}
		QVERIFY(found > 20);
	}

	/// Each setting is named as the General page names it, so that the
	/// user finds it there and its translation is found
	void generalSettingsHaveTheWordsOfThePage()
	{
		GeneralConfigurationPage page;
		QStringList texts;
		for (auto *box : page.findChildren<QCheckBox *>()) texts << box->text();
		const QStringList elsewhere{QStringLiteral("duplicate_labels/by_designation"),
				QStringLiteral("diagrameditor/auto_break_conductor"),
				QStringLiteral("project/bridges-join-potential")};
		int checked = 0;
		for (Kind kind : {Kind::FreeDrawing, Kind::Structured, Kind::PartsDriven})
			for (const auto &change : WorkflowPresets::changes(kind, Standard::AsBefore)) {
				if (!WorkflowPresets::keys().contains(change.key)
				    || elsewhere.contains(change.key)) continue;
				++checked;
				QVERIFY2(texts.contains(change.label), qPrintable(change.label));
			}
		QVERIFY(checked > 20);
	}

	void theNumberOfChanges_data()
	{
		QTest::addColumn<int>("kind");
		QTest::addColumn<int>("count");
		QTest::newRow("free") << int(Kind::FreeDrawing) << 5;
		QTest::newRow("structured") << int(Kind::Structured) << 15;
		QTest::newRow("parts") << int(Kind::PartsDriven) << 15;
	}
	void theNumberOfChanges()
	{
		QFETCH(int, kind);
		QFETCH(int, count);
		QCOMPARE(WorkflowPresets::changes(Kind(kind), Standard::AsBefore).size(), count);
	}

	void appliedThenUndone_data()
	{
		QTest::addColumn<int>("kind");
		QTest::addColumn<bool>("iec");
		for (Kind kind : WorkflowPresets::kinds())
			for (bool iec : {false, true})
				QTest::addRow("%d %d", int(kind), iec) << int(kind) << iec;
	}

	/// What it lists is what changes, the rest stays, undo gives all back
	void appliedThenUndone()
	{
		QFETCH(int, kind);
		QFETCH(bool, iec);
		const Kind way = Kind(kind);
		const Standard standard = iec ? Standard::Iec : Standard::AsBefore;
		QSettings settings;
			//Of the user, none of the table's; one of the table's, set
		settings.setValue(QStringLiteral("lang"), QStringLiteral("de"));
		settings.setValue(QStringLiteral("diagrameditor/Xgrid"), 7);
		settings.setValue(QStringLiteral("diagrameditor/defaultxrefcoilmaster_label"),
				  QStringLiteral("mine %f"));
		settings.setValue(QStringLiteral("cable/cores_by_role"), true);
		const auto before = all();

		const auto listed = WorkflowPresets::changes(way, standard);
		QVERIFY(!listed.isEmpty());
		WorkflowPresets::apply(way, standard);
		QVERIFY(WorkflowPresets::changes(way, standard).isEmpty());

		const auto after = all();
		QStringList allowed;
		for (const auto &change : listed) allowed << change.key;
		for (auto it = after.cbegin() ; it != after.cend() ; ++it) {
			if (before.value(it.key()) == it.value()) continue;
			QVERIFY2(allowed.contains(it.key())
				 || ConfigProfile::partOf(it.key()) == ConfigProfile::Part::NewProject,
				 qPrintable(it.key()));
		}
		QCOMPARE(after.value(QStringLiteral("lang")), QStringLiteral("de"));
		QCOMPARE(after.value(QStringLiteral("diagrameditor/Xgrid")), QStringLiteral("7"));
		QCOMPARE(XRefProperties::defaultProperties().value(QStringLiteral("coil")).masterLabel(),
			 QStringLiteral("mine %f"));
		QCOMPARE(DiagramView::terminalHelpLinesShown(), way != Kind::FreeDrawing);

		QVERIFY(WorkflowPresets::canUndo());
		WorkflowPresets::undo();
		QCOMPARE(all(), before);
		QVERIFY(DiagramView::terminalHelpLinesShown());
		QVERIFY(!WorkflowPresets::canUndo());
	}

	/// IEC here does what picking it on the New project page does
	void iecChangesTheLabelsToo()
	{
		const QString report = ReportProperties::defaultProperties();
		const auto side = ConductorProperties::defaultProperties().m_horizontal_alignment;
		WorkflowPresets::apply(Kind::Structured, Standard::Iec);
		QCOMPARE(ReportProperties::defaultProperties(), ReportProperties::iecLabel());
		QCOMPARE(XRefProperties::defaultProperties().value(QStringLiteral("coil")).masterLabel(),
			 XRefProperties::iecMasterLabel());
		QCOMPARE(ConductorProperties::defaultProperties().m_horizontal_alignment, Qt::AlignTop);
		QCOMPARE(ConductorProperties::defaultProperties().m_vertical_alignment, Qt::AlignLeft);

		WorkflowPresets::apply(Kind::Standard, Standard::AsBefore);
		QCOMPARE(ReportProperties::defaultProperties(), report);
		QCOMPARE(ConductorProperties::defaultProperties().m_horizontal_alignment, side);
	}

	/// Every key IEC writes besides the standard's own is told of
	void whatIecChangesIsListed()
	{
		const auto listed = [](const char *key) {
			for (const auto &change : WorkflowPresets::changes(Kind::Standard, Standard::Iec))
				if (change.key == QLatin1String(key)) return true;
			return false;
		};
		QVERIFY(listed("xrefs"));
		QVERIFY(listed("reports"));
		QVERIFY(listed("wiretexts-horizontal"));
		QVERIFY(listed("wiretexts-vertical"));
			//Of the user's own: not changed, and not listed
		QSettings settings;
		settings.setValue(QStringLiteral("diagrameditor/defaultreportlabel"), QStringLiteral("mine"));
		QVERIFY(!listed("reports"));
		settings.setValue(QStringLiteral("diagrameditor/defaultconductorhorizontal-alignment"),
				  QStringLiteral("AlignTop"));
		QVERIFY(!listed("wiretexts-horizontal"));
		QVERIFY(listed("wiretexts-vertical"));
		WorkflowPresets::apply(Kind::Standard, Standard::Iec);
		QCOMPARE(ReportProperties::defaultProperties(), QStringLiteral("mine"));
	}

	/// Only the drawing standard differs: not shown as already chosen, and
	/// picking it proposes its standard
	void anotherStandardIsNoMatch()
	{
		WorkflowPresets::apply(Kind::Standard, Standard::Iec);
		WorkflowDialog dialog;
		QVERIFY(!button(dialog, Kind::Standard)->isChecked());
		button(dialog, Kind::Standard)->click();
		QCOMPARE(dialog.findChild<QComboBox *>(QStringLiteral("workflowStandard"))->currentText(),
			 QStringLiteral("As before"));
		QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("workflowApply"))->isEnabled());
	}

	/// The standard chosen by hand stays when another way is picked
	void aChosenStandardIsKept()
	{
		WorkflowDialog dialog;
		auto *standard = dialog.findChild<QComboBox *>(QStringLiteral("workflowStandard"));
		button(dialog, Kind::Structured)->click();
		standard->setCurrentIndex(0);
		emit standard->activated(0);
		button(dialog, Kind::PartsDriven)->click();
		button(dialog, Kind::Structured)->click();
		QCOMPARE(standard->currentText(), QStringLiteral("As before"));
	}

	/// Settings loaded from a file are not this computer's to undo
	void loadingSettingsForgetsTheUndo()
	{
		QTemporaryDir dir;
		QSettings file(dir.filePath(QStringLiteral("p.conf")), QSettings::IniFormat);
		QSettings live;
		ConfigProfile::exportTo(live, file);
		WorkflowPresets::apply(Kind::Structured, Standard::AsBefore);
		QVERIFY(WorkflowPresets::canUndo());
		ConfigProfile::importFrom(file, live);
		QVERIFY(!WorkflowPresets::canUndo());
	}

	void aSettingChangedSinceStays()
	{
		WorkflowPresets::apply(Kind::Structured, Standard::AsBefore);
		QSettings().setValue(QStringLiteral("check_panel/while_drawing"), false);
		WorkflowPresets::undo();
		QVERIFY(QSettings().contains(QStringLiteral("check_panel/while_drawing")));
		QVERIFY(!QSettings().value(QStringLiteral("check_panel/while_drawing")).toBool());
		QVERIFY(!QSettings().contains(QStringLiteral("cable/cores_by_role")));
	}

	/// New projects follow, those open do not
	void onlyNewProjectsFollow()
	{
		QETProject old;
		const QByteArray before = old.toXml().toByteArray();
		WorkflowPresets::apply(Kind::Structured, Standard::Iec);
		QCOMPARE(old.toXml().toByteArray(), before);
		QETProject fresh;
		QVERIFY(fresh.chainedReports());
		QVERIFY(fresh.bridgesJoinPotential());
		QVERIFY(fresh.autoBreakConductor());
		QVERIFY(fresh.terminalSides());
		QCOMPARE(fresh.drawingStandard(), Standard::Iec);
	}

	/// The undo of this computer goes in no saved configuration
	void theUndoIsLocal()
	{
		WorkflowPresets::apply(Kind::Structured, Standard::AsBefore);
		int undo_keys = 0;
		for (const QString &key : QSettings().allKeys())
			if (key.startsWith(QLatin1String("workflow/"))) {
				++undo_keys;
				QVERIFY2(ConfigProfile::isLocalKey(key), qPrintable(key));
			}
		QVERIFY(undo_keys > 0);
	}

	void theWindow()
	{
		const auto before = all();
		{
			WorkflowDialog dialog;
			QVERIFY(button(dialog, Kind::Standard)->isChecked());
			auto *apply = dialog.findChild<QPushButton *>(QStringLiteral("workflowApply"));
			auto *undo = dialog.findChild<QPushButton *>(QStringLiteral("workflowUndo"));
			auto *standard = dialog.findChild<QComboBox *>(QStringLiteral("workflowStandard"));
			auto *list = dialog.findChild<QTreeWidget *>(QStringLiteral("workflowChanges"));
			QVERIFY(!apply->isEnabled());
			QVERIFY(!undo->isEnabled());

			button(dialog, Kind::Structured)->click();
			QCOMPARE(standard->currentText(), QStringLiteral("IEC"));
			QCOMPARE(list->topLevelItemCount(), 2);
			QCOMPARE(list->topLevelItem(0)->childCount()
				 + list->topLevelItem(1)->childCount(), 20);
			button(dialog, Kind::FreeDrawing)->click();
			QCOMPARE(standard->currentText(), QStringLiteral("As before"));
			QCOMPARE(all(), before);
			dialog.reject();
			QCOMPARE(all(), before);
		}
		{
			WorkflowDialog dialog;
			button(dialog, Kind::PartsDriven)->click();
			dialog.findChild<QPushButton *>(QStringLiteral("workflowApply"))->click();
			QCOMPARE(dialog.result(), int(QDialog::Accepted));
		}
		WorkflowDialog again;
		QVERIFY(button(again, Kind::PartsDriven)->isChecked());
		again.findChild<QPushButton *>(QStringLiteral("workflowUndo"))->click();
		QCOMPARE(all(), before);
	}
};

QET_APP_TEST_MAIN(tst_workflowpresets)
#include "tst_workflowpresets.moc"
