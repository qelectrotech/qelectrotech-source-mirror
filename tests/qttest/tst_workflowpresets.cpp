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
	Settings > Workflow (discussion #2351): saved settings to pick from.
	Using one changes what it holds and no other setting, and the settings
	from before can always be had back.
*/
#include "qetapptest.h"

#include "autoNum/wirenumberpattern.h"
#include "autoconnect.h"
#include "cable/cable.h"
#include "cable/cablemanager.h"
#include "cablelist/cabletypelist.h"
#include "conductorproperties.h"
#include "diagramview.h"
#include "project/newprojectdefaults.h"
#include "properties/reportproperties.h"
#include "properties/xrefproperties.h"
#include "qetproject.h"
#include "ui/configpage/generalconfigurationpage.h"
#include "ui/workflowdialog.h"
#include "utils/qetsettings.h"
#include "workflow/workflowpresets.h"

#include <QCheckBox>
#include <QDir>
#include <QListWidget>
#include <QPushButton>

using ConfigProfile::Part;
using WorkflowPresets::Kind;
using Standard = QETProject::DrawingStandard;

class tst_workflowpresets : public QObject
{
	Q_OBJECT

	/// The settings, as text: true reads back as "true" from a file
	static QMap<QString, QString> all()
	{
		QMap<QString, QString> map;
		const QSettings settings;
		for (const QString &key : settings.allKeys())
		{
			const QVariant value = settings.value(key);
			map.insert(key, value.typeId() == QMetaType::QStringList
				   ? value.toStringList().join(QLatin1Char('|'))
				   : value.toString());
		}
		return map;
	}

	static void set(const char *key, const QVariant &value)
	{
		QSettings().setValue(QLatin1String(key), value);
	}

	static QVariant get(const char *key)
	{
		return QSettings().value(QLatin1String(key));
	}

	static void useOwn(const QString &name)
	{
		WorkflowPresets::use(WorkflowPresets::file(name));
	}

	static void goBack()
	{
		useOwn(WorkflowPresets::mine());
	}

	static bool pick(WorkflowDialog &dialog, const QString &name)
	{
		auto *list = dialog.findChild<QListWidget *>(
				QStringLiteral("workflowList"));
		const auto found = list->findItems(name, Qt::MatchExactly);
		if (found.size() != 1) return false;
		list->setCurrentItem(found.first());
		return true;
	}

private slots:
	void init()
	{
		QSettings().clear();
		DiagramView::setTerminalHelpLinesShown(true);
		QSettings().clear();
		QDir(WorkflowPresets::folder()).removeRecursively();
		QVERIFY(QDir().mkpath(QETApp::configDir()));
	}

	/// What the table takes a setting to be when it was never set is
	/// what the program does then
	void neverSetIsAsInstalled()
	{
		GeneralConfigurationPage page;
			//Free drawing turns off what is on as installed
		for (const char *box : {"m_context_toolbar_cb", "m_mouse_gestures_cb",
				"m_terminal_help_lines_cb", "m_autonumber_pasted"})
			QVERIFY2(page.findChild<QCheckBox *>(QLatin1String(box))->isChecked(), box);
		WorkflowPresets::use(Kind::FreeDrawing);
		QStringList changed;
		for (const QString &key : WorkflowPresets::keys())
			if (QSettings().contains(key)) changed << key;
		QCOMPARE(changed.size(), 4);
	}

	/// The settings page shows what was used, with nothing in between
	void thePageFollows()
	{
		WorkflowPresets::use(Kind::PartsDriven);
		GeneralConfigurationPage page;
		for (const char *box : {"m_symbol_ask_label_part_cb", "m_ask_parts_after_head_cb",
				"m_sync_panel_footprints_cb", "m_check_while_drawing_cb",
				"m_folios_by_group_cb", "m_context_toolbar_cb"})
			QVERIFY2(page.findChild<QCheckBox *>(QLatin1String(box))->isChecked(), box);
		QVERIFY(!page.findChild<QCheckBox *>(QStringLiteral("m_new_folio_group_cb"))->isChecked());
		QVERIFY(QetSettings::checkWhileDrawing());
		QVERIFY(QetSettings::foliosListedByGroup());
	}

	/// Each box of wires and terminal blocks is on with it, and is tied
	/// to its own setting
	void theBoxesOfWiresAndTerminalBlocks()
	{
		const QList<QPair<const char *, bool (*)()>> boxes {
			{"m_symbol_turns_cb", &QetSettings::symbolTurnsToWire},
			{"m_drawn_wire_cut_cb", &QetSettings::drawnWireCutBySymbols},
			{"m_strip_move_cb", &QetSettings::stripTerminalsMovedByHand},
			{"m_strip_part_cb", &QetSettings::stripTerminalsGivenPart},
			{"m_strip_filter_cb", &QetSettings::stripListFiltered}};
		for (const auto &box : boxes)
			QVERIFY2(!box.second(), box.first);
		WorkflowPresets::use(Kind::PartsDriven);
		GeneralConfigurationPage page;
		for (const auto &box : boxes) {
			auto *check = page.findChild<QCheckBox *>(QLatin1String(box.first));
			QVERIFY2(check && check->isChecked() && box.second(), box.first);
			check->setChecked(false);
			page.applyConf();
			for (const auto &other : boxes)
				QCOMPARE(other.second(), other.first != box.first);
			check->setChecked(true);
			page.applyConf();
		}
	}

	void usedThenBack_data()
	{
		QTest::addColumn<int>("kind");
		for (Kind kind : WorkflowPresets::kinds())
			QTest::addRow("%d", int(kind)) << int(kind);
	}

	/// A ready-made one leaves the user's own settings alone, and going
	/// back gives everything back
	void usedThenBack()
	{
		QFETCH(int, kind);
		set("lang", QStringLiteral("de"));
		set("diagrameditor/Xgrid", 7);
		set("shortcuts/some.action", QStringLiteral("Ctrl+9"));
		set("diagrameditor/defaultxrefcoilmaster_label", QStringLiteral("mine %f"));
		set("cable/cores_by_role", true);
		const auto before = all();

		WorkflowPresets::use(Kind(kind));
		QVERIFY(all() != before);
		QCOMPARE(DiagramView::terminalHelpLinesShown(), Kind(kind) != Kind::FreeDrawing);
		const auto after = all();
		for (auto it = after.cbegin() ; it != after.cend() ; ++it)
			QVERIFY2(before.value(it.key()) == it.value()
				 || WorkflowPresets::keys().contains(it.key())
				 || ConfigProfile::partOf(it.key()) == Part::NewProject,
				 qPrintable(it.key()));
		QCOMPARE(get("lang").toString(), QStringLiteral("de"));
		QCOMPARE(XRefProperties::defaultProperties().value(QStringLiteral("coil")).masterLabel(),
			 QStringLiteral("mine %f"));

		QCOMPARE(WorkflowPresets::saved(), QStringList{WorkflowPresets::mine()});
		QVERIFY(!WorkflowPresets::needsRestart(WorkflowPresets::file(WorkflowPresets::mine())));
		goBack();
		QCOMPARE(all(), before);
		QVERIFY(DiagramView::terminalHelpLinesShown());
	}

	/// Trying them all in turn keeps the settings of before the first
	void triedOneAfterTheOther()
	{
		set("diagrameditor/ask_labels_placing_macro", true);
		const auto before = all();
		for (Kind kind : WorkflowPresets::kinds()) WorkflowPresets::use(kind);
		WorkflowPresets::use(Kind::FreeDrawing);
		goBack();
		QCOMPARE(all(), before);
	}

	/// No copy of the user's settings, no change
	void nothingChangesWithoutACopy()
	{
		QFile blocker(WorkflowPresets::folder());
		QVERIFY(blocker.open(QIODevice::WriteOnly));
		blocker.close();
		set("lang", QStringLiteral("de"));
		const auto before = all();
		const bool used = WorkflowPresets::use(Kind::Structured);
		const auto after = all();
		QVERIFY(blocker.remove());
		QVERIFY(!used);
		QCOMPARE(after, before);
		QVERIFY(!WorkflowPresets::use(QStringLiteral("/nowhere.conf")));
	}

	/// A damaged file is not listed, and does not touch the settings
	void damagedFiles()
	{
		QVERIFY(QDir().mkpath(WorkflowPresets::folder()));
		set("lang", QStringLiteral("de"));
		const auto before = all();
		const auto write = [](const QString &name, const QByteArray &text) {
			QFile file(WorkflowPresets::file(name));
			return file.open(QIODevice::WriteOnly) && file.write(text) > 0;
		};
		QVERIFY(write(QStringLiteral("broken"),
			"[qelectrotech-configuration]\nformat=1\n[diagrameditor\nXgr"));
		QVERIFY(write(QStringLiteral("unknown"),
			"[qelectrotech-configuration]\nformat=2\nparts=nothing\n"));
			//Twice: QSettings tells of the damage once only
		QVERIFY(WorkflowPresets::saved().isEmpty());
		QVERIFY(WorkflowPresets::saved().isEmpty());
		for (const char *name : {"broken", "unknown"}) {
			QVERIFY2(!WorkflowPresets::canUse(WorkflowPresets::file(QLatin1String(name))), name);
			QVERIFY2(!WorkflowPresets::use(WorkflowPresets::file(QLatin1String(name))), name);
		}
		QCOMPARE(all(), before);
	}

	/// A damaged copy of the user's settings is no way back: a new one is
	/// made
	void damagedMineIsMadeAgain()
	{
		WorkflowPresets::use(Kind::Structured);
		QFile file(WorkflowPresets::file(WorkflowPresets::mine()));
		QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
		file.write("[qelectrotech-configuration]\nformat=1\n[diagrameditor\nXgr");
		file.close();
		QVERIFY(!WorkflowPresets::hasMine());
		set("lang", QStringLiteral("de"));
		const auto before = all();
		QVERIFY(WorkflowPresets::use(Kind::FreeDrawing));
		QVERIFY(WorkflowPresets::hasMine());
		goBack();
		QCOMPARE(all(), before);
	}

	/// Nor is one of some parts: it is not saved so, and one copied in is
	/// not taken for a way back
	void mineIsEverything()
	{
		QVERIFY(!WorkflowPresets::save(WorkflowPresets::mine(), {Part::Controls}));
		QVERIFY(WorkflowPresets::save(QStringLiteral("Keys"), {Part::Controls}));
		QVERIFY(QFile::copy(WorkflowPresets::file(QStringLiteral("Keys")),
				    WorkflowPresets::file(WorkflowPresets::mine())));
		QVERIFY(!WorkflowPresets::hasMine());
		QCOMPARE(WorkflowPresets::saved(), QStringList{QStringLiteral("Keys")});
		QVERIFY(!WorkflowPresets::use(WorkflowPresets::file(WorkflowPresets::mine())));
		set("cable/cores_by_role", true);
		const auto before = all();
		QVERIFY(WorkflowPresets::use(Kind::FreeDrawing));
		goBack();
		QCOMPARE(all(), before);
	}

	/// One file whatever the language, shown under its translated name
	void mineIsOneFile()
	{
		WorkflowPresets::use(Kind::Structured);
		QCOMPARE(QDir(WorkflowPresets::folder()).entryList(QDir::Files),
			 QStringList{QStringLiteral("my-settings.conf")});
		QCOMPARE(WorkflowPresets::saved(), QStringList{WorkflowPresets::mine()});
			//Saved in another language, where the name was free
		QVERIFY(QFile::copy(WorkflowPresets::file(WorkflowPresets::mine()),
				    WorkflowPresets::folder() + QStringLiteral("/My settings.conf")));
		QCOMPARE(WorkflowPresets::saved(), QStringList{WorkflowPresets::mine()});
		QVERIFY(WorkflowPresets::remove(WorkflowPresets::mine()));
		QVERIFY(WorkflowPresets::saved().isEmpty());
	}

	/// What windows note while they are used asks for no restart
	void usageIsNoSetting()
	{
		QVERIFY(WorkflowPresets::save(QStringLiteral("Mine"), ConfigProfile::choosableParts()));
		const QString file = WorkflowPresets::file(QStringLiteral("Mine"));
		const QStringList usage{
			QStringLiteral("diagrameditor/selection_filter"),
			QStringLiteral("diagrameditor/folded_left"),
			QStringLiteral("elements-collections/material-list-width"),
			QStringLiteral("elementarticleswidget/splitter_state"),
			QStringLiteral("macropackage/path"),
			QStringLiteral("color/customColors"),
			QStringLiteral("link-element-widget/report-state"),
			QStringLiteral("masterpropertieswidget/plc-table-header-state"),
			QStringLiteral("print/default/fullpage")};
		for (const QString &key : usage) QSettings().setValue(key, 1);
		QVERIFY(!WorkflowPresets::needsRestart(file));
		QVERIFY(WorkflowPresets::use(file));
		QCOMPARE(get("diagrameditor/selection_filter").toInt(), 1);
		QCOMPARE(get("macropackage/path").toInt(), 1);
		set("lang", QStringLiteral("de"));
		QVERIFY(WorkflowPresets::needsRestart(file));
	}

	/// Some parts only: the others stay
	void ownOfSomeParts()
	{
		set("diagrameditor/defaultcols", 9);
		QVERIFY(WorkflowPresets::save(QStringLiteral("Company"), {Part::NewProject}));
		QCOMPARE(WorkflowPresets::savedParts(QStringLiteral("Company")), QList<Part>{Part::NewProject});
		QVERIFY(WorkflowPresets::savedParts(QStringLiteral("Other")).isEmpty());
		set("diagrameditor/defaultcols", 12);
		set("lang", QStringLiteral("fr"));
		QVERIFY(!WorkflowPresets::needsRestart(WorkflowPresets::file(QStringLiteral("Company"))));
		useOwn(QStringLiteral("Company"));
		QCOMPARE(get("diagrameditor/defaultcols").toInt(), 9);
		QCOMPARE(get("lang").toString(), QStringLiteral("fr"));
	}

	/// It is made once: what the user saved under that name stays
	void mineIsNotReplaced()
	{
		WorkflowPresets::use(Kind::Structured);
		set("lang", QStringLiteral("fr"));
		QVERIFY(WorkflowPresets::save(WorkflowPresets::mine(), ConfigProfile::choosableParts()));
		const auto mine = all();
		WorkflowPresets::use(Kind::FreeDrawing);
		goBack();
		QCOMPARE(all(), mine);
	}

	/// A workflow of the user is every setting, as it was saved
	void ownRoundTrip()
	{
		const auto before = all();
		WorkflowPresets::use(Kind::Structured);
		set("lang", QStringLiteral("de"));
		set("diagrameditor/Xgrid", 7);
		set("some/list", QStringList{QStringLiteral("a"), QStringLiteral("b")});
		const auto saved = all();
		QVERIFY(WorkflowPresets::save(QStringLiteral("Atelier \u00e9t\u00e9"),
				ConfigProfile::choosableParts()));
		QVERIFY(WorkflowPresets::saved().contains(QStringLiteral("Atelier \u00e9t\u00e9")));

		set("lang", QStringLiteral("fr"));
		set("new/key", 1);
		QSettings().remove(QStringLiteral("some/list"));
		useOwn(QStringLiteral("Atelier \u00e9t\u00e9"));
		QCOMPARE(all(), saved);
		goBack();
		QCOMPARE(all(), before);
	}

	/// A ready-made one, then an own one: back is before the first
	void ownAfterReadyMade()
	{
		QVERIFY(WorkflowPresets::save(QStringLiteral("Mine"), ConfigProfile::choosableParts()));
		set("lang", QStringLiteral("de"));
		const auto before = all();
		WorkflowPresets::use(Kind::FreeDrawing);
		useOwn(QStringLiteral("Mine"));
		QVERIFY(!get("lang").isValid());
		goBack();
		QCOMPARE(all(), before);
	}

	/// Only settings read at start ask for one
	void restart()
	{
		const QString file = WorkflowPresets::file(QStringLiteral("Mine"));
		WorkflowPresets::use(Kind::Structured);
		QVERIFY(WorkflowPresets::save(QStringLiteral("Mine"), ConfigProfile::choosableParts()));
		QVERIFY(!WorkflowPresets::needsRestart(file));
		WorkflowPresets::use(Kind::FreeDrawing);
		QVERIFY(!WorkflowPresets::needsRestart(file));
		set("shortcuts/some.action", QStringLiteral("Ctrl+9"));
		QVERIFY(WorkflowPresets::needsRestart(file));
	}

	/// The projects open and the folders used last are not a workflow's
	void whereTheUserIsStays()
	{
		set("projects/open_at_quit", QStringList{QStringLiteral("old.qet")});
		set("filedialogs/last_file_dir", QStringLiteral("/old"));
		set("eplanimport/lastdir", QStringLiteral("/old"));
		QVERIFY(WorkflowPresets::save(QStringLiteral("Mine"), ConfigProfile::choosableParts()));
		set("projects/open_at_quit", QStringList{QStringLiteral("new.qet")});
		set("filedialogs/last_file_dir", QStringLiteral("/new"));
		set("eplanimport/lastdir", QStringLiteral("/new"));
		QVERIFY(!WorkflowPresets::needsRestart(WorkflowPresets::file(QStringLiteral("Mine"))));
		useOwn(QStringLiteral("Mine"));
		QCOMPARE(get("projects/open_at_quit").toStringList(), QStringList{QStringLiteral("new.qet")});
		QCOMPARE(get("filedialogs/last_file_dir").toString(), QStringLiteral("/new"));
		QCOMPARE(get("eplanimport/lastdir").toString(), QStringLiteral("/new"));
	}

	void names()
	{
		for (const char *good : {"Mine", "Client A - 2027", "v1.2", "Console"})
			QVERIFY2(WorkflowPresets::isValidName(QLatin1String(good)), good);
		for (const char *bad : {"", "../x", "a/b", "a\\b", "a:b", ".x", "x.", "x ", "a?", "CON", "nul", "com1.x"})
			QVERIFY2(!WorkflowPresets::isValidName(QLatin1String(bad)), bad);
		QVERIFY(WorkflowPresets::isReadyMade(QStringLiteral("structured")));
		QVERIFY(!WorkflowPresets::isReadyMade(QStringLiteral("Structured 2")));
		QVERIFY(!WorkflowPresets::save(QStringLiteral("../x"), ConfigProfile::choosableParts()));
			//Nor is a file that could not be used or deleted listed,
			//or one that is no saved settings
		QVERIFY(QDir().mkpath(WorkflowPresets::folder()));
		QFile other(WorkflowPresets::file(QStringLiteral("other")));
		QVERIFY(other.open(QIODevice::WriteOnly));
		other.write("[a]\nb=1\n");
		other.close();
		QVERIFY(WorkflowPresets::save(QStringLiteral("Good"), ConfigProfile::choosableParts()));
		QVERIFY(QFile::copy(WorkflowPresets::file(QStringLiteral("Good")),
				    WorkflowPresets::file(QStringLiteral("a."))));
		QCOMPARE(WorkflowPresets::saved(), QStringList{QStringLiteral("Good")});
	}

	/// IEC here does what picking it on the New project page does
	void structuredIsIec()
	{
		WorkflowPresets::use(Kind::Structured);
		QCOMPARE(NewProjectDefaults::fromSettings(QSettings()).drawing_standard, Standard::Iec);
		QCOMPARE(ReportProperties::defaultProperties(), ReportProperties::iecLabel());
		QCOMPARE(XRefProperties::defaultProperties().value(QStringLiteral("coil")).masterLabel(),
			 XRefProperties::iecMasterLabel());
		QCOMPARE(ConductorProperties::defaultProperties().m_horizontal_alignment, Qt::AlignTop);
	}

	/// New projects follow, those open do not
	void onlyNewProjectsFollow()
	{
		QETProject old;
		const QByteArray before = old.toXml().toByteArray();
		WorkflowPresets::use(Kind::Structured);
		QCOMPARE(old.toXml().toByteArray(), before);
		QETProject fresh;
		QVERIFY(fresh.chainedReports());
		QVERIFY(fresh.bridgesJoinPotential());
		QVERIFY(fresh.autoBreakConductor());
		QVERIFY(fresh.terminalSides());
		QCOMPARE(fresh.drawingStandard(), Standard::Iec);
	}

	/// The terminals have sides and the wires one count
	void partsDrivenNumbersTheWires()
	{
		WorkflowPresets::use(Kind::PartsDriven);
		QETProject fresh;
		QVERIFY(fresh.terminalSides());
		QCOMPARE(WireNumberPattern::settings(&fresh), WireNumberPattern::oneCount());
		QCOMPARE(QetSettings::splitWireNumbers(), QetSettings::SplitWireNumbers::FirstKeeps);
		WorkflowPresets::use(Kind::Structured);
		QCOMPARE(QetSettings::splitWireNumbers(), QetSettings::SplitWireNumbers::Keep);
		QETProject other;
		QCOMPARE(WireNumberPattern::settings(&other), WireNumberPattern::Settings());
	}

	/// Who set the numbers of a cut wire and the drag their own way keeps
	/// both; what Parts-driven turned on goes with it
	void cutWiresStayAsTheUserSetThem()
	{
		using Split = QetSettings::SplitWireNumbers;
		QetSettings::setSplitWireNumbers(Split::Ask);
		AutoConnect::setDragPlacesWithAutoConductor(true);
		for (Kind kind : {Kind::FreeDrawing, Kind::Structured}) {
			WorkflowPresets::use(kind);
			QCOMPARE(QetSettings::splitWireNumbers(), Split::Ask);
			QVERIFY(AutoConnect::dragPlacesWithAutoConductor());
		}
		WorkflowPresets::use(Kind::PartsDriven);
		QCOMPARE(QetSettings::splitWireNumbers(), Split::FirstKeeps);
		QVERIFY(QetSettings::askLabelAndPartForRow());
		QetSettings::setAskUnknownPart(false);
		WorkflowPresets::use(Kind::PartsDriven);
		WorkflowPresets::use(Kind::FreeDrawing);
		QCOMPARE(QetSettings::splitWireNumbers(), Split::Ask);
		QVERIFY(AutoConnect::dragPlacesWithAutoConductor());
		QVERIFY(!QetSettings::askLabelAndPartForRow());

		for (Split own : {Split::FirstKeeps, Split::SecondKeeps, Split::BothNew}) {
			QetSettings::setSplitWireNumbers(own);
			WorkflowPresets::use(Kind::PartsDriven);
			WorkflowPresets::use(Kind::FreeDrawing);
			QCOMPARE(QetSettings::splitWireNumbers(), own);
		}

		QetSettings::setSplitWireNumbers(Split::Keep);
		AutoConnect::setDragPlacesWithAutoConductor(false);
		WorkflowPresets::use(Kind::PartsDriven);
		QVERIFY(AutoConnect::dragPlacesWithAutoConductor());
		QetSettings::setAskUnknownPart(false);
		WorkflowPresets::use(Kind::Structured);
		QCOMPARE(QetSettings::splitWireNumbers(), Split::Keep);
		QVERIFY(!AutoConnect::dragPlacesWithAutoConductor());
}

	/// The first cable is W1 without a question, the next one W2
	void partsDrivenNumbersTheCables()
	{
		WorkflowPresets::use(Kind::PartsDriven);
		QETProject fresh;
		Diagram *folio = fresh.addNewDiagram();
		QVERIFY(fresh.hasCableAutoNum());
		QCOMPARE(CableManager::nextDesignation(&fresh, folio), QStringLiteral("W1"));
		fresh.newCable()->setDesignation(QStringLiteral("W1"));
		QCOMPARE(CableManager::nextDesignation(&fresh, folio), QStringLiteral("W2"));
		QVERIFY(CableTypeList::typeIsPartNumber());
		WorkflowPresets::use(Kind::Structured);
		QETProject other;
		QVERIFY(!other.hasCableAutoNum());
		QVERIFY(!CableTypeList::typeIsPartNumber());
	}

	void theWindow()
	{
		const auto before = all();
		{
			WorkflowDialog dialog;
			auto *list = dialog.findChild<QListWidget *>(QStringLiteral("workflowList"));
			QCOMPARE(list->count(), 3);
			QVERIFY(pick(dialog, WorkflowPresets::name(Kind::PartsDriven)));
			QVERIFY(dialog.path().isEmpty());
			QCOMPARE(dialog.kind(), Kind::PartsDriven);
			QVERIFY(!dialog.findChild<QPushButton *>(QStringLiteral("workflowDelete"))->isEnabled());
			QCOMPARE(all(), before);
		}
		WorkflowPresets::use(Kind::PartsDriven);
		QVERIFY(WorkflowPresets::save(QStringLiteral("Mine"), ConfigProfile::choosableParts()));
		WorkflowDialog dialog;
		QCOMPARE(dialog.findChild<QListWidget *>(QStringLiteral("workflowList"))->count(), 5);
		QVERIFY(pick(dialog, WorkflowPresets::mine()));
		QVERIFY(pick(dialog, QStringLiteral("Mine")));
		QCOMPARE(dialog.path(), WorkflowPresets::file(QStringLiteral("Mine")));
		QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("workflowDelete"))->isEnabled());
		QVERIFY(WorkflowPresets::remove(QStringLiteral("Mine")));
		QCOMPARE(WorkflowPresets::saved(), QStringList{WorkflowPresets::mine()});
	}
};

QET_APP_TEST_MAIN(tst_workflowpresets)
#include "tst_workflowpresets.moc"
