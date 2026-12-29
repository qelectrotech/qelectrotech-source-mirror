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
#include "materiallist/materiallist.h"
#include "materiallist/materialonlinecatalog.h"
#include "materiallist/materialselectiondialog.h"
#include "qetapptest.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDialogButtonBox>
#include <QImage>
#include <QLineEdit>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QShortcut>
#include <QStyleOptionViewItem>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QTranslator>
#include <QTreeWidget>

namespace {

	/// An interface language in which no name of an information is the English one
class OtherLanguage : public QTranslator
{
	public:
		bool isEmpty() const override {return false;}
		QString translate(const char *context, const char *source_text,
						  const char *, int) const override
		{
			return qstrcmp(context, "QObject") == 0
				? QStringLiteral("zz ") + QString::fromUtf8(source_text)
				: QString();
		}
};

} // namespace

class tst_materiallistedit : public QObject
{
	Q_OBJECT

	private slots:
		void testUpdateRecordPreservesRowsAndExtra();
		void testUpdateRecordFallbackWhenRowShifted();
		void testSplitViewTreeFilterAndDetails();
		void testInlineNewAndEditEntry();
		void testImportAndExportCsv();
		void testRemoveEntry();
		void testDuplicateEntry();
		void testSelectByArticleNumber();
		void testCategoryComboOffersExistingAndSavesNew();
		void testManageMode();
		void testEnglishHeaderInAnotherLanguage();
		void testDoubledColumnsAreMerged();
		void testDoubledColumnsInConflictAreKept();
		void testFilterValuesOrderAndSearch();
		void testFitsMainArticle_data();
		void testFitsMainArticle();
		void testAccessoriesOfMainArticle();
		void testAccessoriesByOrderNumber();
		void testNoAccessoriesNoBox();
		void testGtinAndEanUnified();
};

void tst_materiallistedit::testUpdateRecordPreservesRowsAndExtra()
{
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString path = dir.filePath(QStringLiteral("materials.csv"));

	MaterialListData initial;
	initial.columns = {
		QStringLiteral("description"),
		QStringLiteral("manufacturer"),
		QStringLiteral("manufacturer_reference")
	};

	MaterialRecord first;
	first.setValue(QStringLiteral("description"), QStringLiteral("Contactor"));
	first.setValue(QStringLiteral("manufacturer"), QStringLiteral("Siemens"));
	first.setValue(QStringLiteral("manufacturer_reference"), QStringLiteral("3RT2015"));
	first.extra = {QStringLiteral("extra_col_val")};

	MaterialRecord second;
	second.setValue(QStringLiteral("description"), QStringLiteral("Relay"));
	second.setValue(QStringLiteral("manufacturer"), QStringLiteral("Finder"));
	second.setValue(QStringLiteral("manufacturer_reference"), QStringLiteral("40.52"));

	initial.records = {first, second};
	QString error;
	QVERIFY(MaterialList::writeFile(path, initial, &error));

	MaterialRecord edited = first;
	edited.setValue(QStringLiteral("description"), QStringLiteral("Power Contactor"));
	edited.setValue(QStringLiteral("manufacturer_reference"), QStringLiteral("3RT2016"));
	edited.extra.clear();

	QVERIFY(MaterialList::updateRecord(path, 0, first, edited, &error));
	QVERIFY(error.isEmpty());

	MaterialListData reloaded;
	QVERIFY(MaterialList::load(path, &reloaded, &error));
	QCOMPARE(reloaded.records.size(), 2);
	QCOMPARE(reloaded.records.at(0).value(QStringLiteral("description")),
			 QStringLiteral("Power Contactor"));
	QCOMPARE(reloaded.records.at(0).value(QStringLiteral("manufacturer_reference")),
			 QStringLiteral("3RT2016"));
	QCOMPARE(reloaded.records.at(0).extra, QStringList{QStringLiteral("extra_col_val")});
	QCOMPARE(reloaded.records.at(1), second);
}

void tst_materiallistedit::testUpdateRecordFallbackWhenRowShifted()
{
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString path = dir.filePath(QStringLiteral("materials.csv"));

	MaterialListData data;
	data.columns = {QStringLiteral("description"), QStringLiteral("manufacturer")};

	MaterialRecord inserted;
	inserted.setValue(QStringLiteral("description"), QStringLiteral("Fuse"));
	inserted.setValue(QStringLiteral("manufacturer"), QStringLiteral("ABB"));

	MaterialRecord target;
	target.setValue(QStringLiteral("description"), QStringLiteral("Breaker"));
	target.setValue(QStringLiteral("manufacturer"), QStringLiteral("Schneider"));

	data.records = {inserted, target};
	QString error;
	QVERIFY(MaterialList::writeFile(path, data, &error));

	MaterialRecord updated = target;
	updated.setValue(QStringLiteral("description"), QStringLiteral("MCB 16A"));

	QVERIFY(MaterialList::updateRecord(path, 0, target, updated, &error));

	MaterialListData reloaded;
	QVERIFY(MaterialList::load(path, &reloaded, &error));
	QCOMPARE(reloaded.records.size(), 2);
	QCOMPARE(reloaded.records.at(0), inserted);
	QCOMPARE(reloaded.records.at(1).value(QStringLiteral("description")),
			 QStringLiteral("MCB 16A"));

	MaterialRecord missing;
	missing.setValue(QStringLiteral("description"), QStringLiteral("DoesNotExist"));
	QVERIFY(!MaterialList::updateRecord(path, 0, missing, updated, &error));
	QVERIFY(!error.isEmpty());
}

void tst_materiallistedit::testSplitViewTreeFilterAndDetails()
{
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString path = dir.filePath(QStringLiteral("materials.csv"));

	MaterialListData initial;
	initial.columns = {
		QStringLiteral("designation"),
		QStringLiteral("description"),
		QStringLiteral("manufacturer"),
		QStringLiteral("manufacturer_reference"),
		QStringLiteral("category")
	};

	MaterialRecord siemens;
	siemens.setValue(QStringLiteral("designation"), QStringLiteral("ART-815"));
	siemens.setValue(QStringLiteral("description"), QStringLiteral("Fuse"));
	siemens.setValue(QStringLiteral("manufacturer"), QStringLiteral("Siemens"));
	siemens.setValue(QStringLiteral("manufacturer_reference"), QStringLiteral("5SY4116"));
	siemens.setValue(QStringLiteral("category"), QStringLiteral("Protection"));

	MaterialRecord hager;
	hager.setValue(QStringLiteral("designation"), QStringLiteral("ART-100"));
	hager.setValue(QStringLiteral("description"), QStringLiteral("SLS 50A"));
	hager.setValue(QStringLiteral("manufacturer"), QStringLiteral("Hager"));
	hager.setValue(QStringLiteral("manufacturer_reference"), QStringLiteral("HTS350E"));
	hager.setValue(QStringLiteral("category"), QStringLiteral("Main Breaker"));

	initial.records = {siemens, hager};
	QVERIFY(MaterialList::writeFile(path, initial));

	MaterialSelectionDialog dialog(path);
	auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
	auto *details = dialog.findChild<QTableWidget *>(QStringLiteral("m_details_table"));
	auto *group_combo = dialog.findChild<QComboBox *>(QStringLiteral("m_group_combo"));
	auto *filter_field = dialog.findChild<QComboBox *>(QStringLiteral("m_filter_field_combo"));
	auto *filter_value = dialog.findChild<QComboBox *>(QStringLiteral("m_filter_value_combo"));
	auto *search = dialog.findChild<QLineEdit *>(QStringLiteral("m_search_edit"));
	auto *edit_btn = dialog.findChild<QPushButton *>(QStringLiteral("m_edit_entry_btn"));
	auto *settings_btn = dialog.findChild<QPushButton *>(QStringLiteral("m_settings_btn"));

	QVERIFY(tree && details && group_combo && filter_field && filter_value && search && edit_btn && settings_btn);
	QCOMPARE(group_combo->currentData().toString(), QStringLiteral("category"));
	QCOMPARE(filter_field->count(), 1 + MaterialList::defaultColumns().size());
	QCOMPARE(tree->topLevelItemCount(), 2);
	QVERIFY(!edit_btn->isEnabled());
	QVERIFY(!filter_value->isEnabled());

	// Filter by any column, e.g. manufacturer_reference -> 5SY4116
	const int ref_field_idx = filter_field->findData(QStringLiteral("manufacturer_reference"));
	QVERIFY(ref_field_idx >= 0);
	filter_field->setCurrentIndex(ref_field_idx);
	QVERIFY(filter_value->isEnabled());
	const int ref_val_idx = filter_value->findText(QStringLiteral("5SY4116"));
	QVERIFY(ref_val_idx >= 0);
	filter_value->setCurrentIndex(ref_val_idx);
	QCOMPARE(tree->topLevelItemCount(), 1);
	QCOMPARE(tree->topLevelItem(0)->child(0)->text(0), QStringLiteral("ART-815"));

	// Filter by Manufacturer -> Siemens
	const int mfr_field_idx = filter_field->findData(QStringLiteral("manufacturer"));
	QVERIFY(mfr_field_idx >= 0);
	filter_field->setCurrentIndex(mfr_field_idx);
	QVERIFY(filter_value->isEnabled());
	const int siemens_idx = filter_value->findText(QStringLiteral("Siemens"));
	QVERIFY(siemens_idx >= 0);
	filter_value->setCurrentIndex(siemens_idx);
	QCOMPARE(tree->topLevelItemCount(), 1);
	QTreeWidgetItem *group = tree->topLevelItem(0);
	QCOMPARE(group->childCount(), 1);
	// Column 0 shows designation (Article number), NOT manufacturer_reference (Order number)
	QCOMPARE(group->child(0)->text(0), QStringLiteral("ART-815"));

	// Select Siemens item -> details table on the right updates
	tree->setCurrentItem(group->child(0));
	QVERIFY(edit_btn->isEnabled());
	QCOMPARE(details->rowCount(), MaterialList::defaultColumns().size());
	QCOMPARE(details->item(0, 1)->text(), QStringLiteral("ART-815"));
	QCOMPARE(details->item(1, 1)->text(), QStringLiteral("Fuse"));
	QCOMPARE(details->item(2, 1)->text(), QStringLiteral("Siemens"));
	QCOMPARE(details->item(3, 1)->text(), QStringLiteral("5SY4116"));
	QCOMPARE(details->item(4, 1)->text(), QStringLiteral("Protection"));

	// Select multiple rows in details table and copy as TSV + HTML for Excel
	QCOMPARE(details->selectionMode(), QAbstractItemView::ExtendedSelection);
	details->clearSelection();
	details->selectRow(0);
	details->selectionModel()->select(
		details->model()->index(2, 0),
		QItemSelectionModel::Select | QItemSelectionModel::Rows);
	auto *copy_shortcut = details->findChild<QShortcut *>();
	QVERIFY(copy_shortcut);
	emit copy_shortcut->activated();
	const QString expected_tsv = details->item(0, 0)->text() + QLatin1Char('\t') + QStringLiteral("ART-815\n")
							 + details->item(2, 0)->text() + QLatin1Char('\t') + QStringLiteral("Siemens");
	QCOMPARE(QApplication::clipboard()->text(), expected_tsv);
	QVERIFY(QApplication::clipboard()->mimeData()->hasHtml());
	QVERIFY(QApplication::clipboard()->mimeData()->html().contains(QStringLiteral("<table>")));

	// Filter by Category -> Main Breaker
	const int cat_field_idx = filter_field->findData(QStringLiteral("category"));
	QVERIFY(cat_field_idx >= 0);
	filter_field->setCurrentIndex(cat_field_idx);
	const int breaker_idx = filter_value->findText(QStringLiteral("Main Breaker"));
	QVERIFY(breaker_idx >= 0);
	filter_value->setCurrentIndex(breaker_idx);
	QCOMPARE(tree->topLevelItemCount(), 1);
	QCOMPARE(tree->topLevelItem(0)->child(0)->text(0), QStringLiteral("ART-100"));

	// Turn filter Off and switch Group to None (flat list)
	filter_field->setCurrentIndex(0);
	QVERIFY(!filter_value->isEnabled());
	group_combo->setCurrentIndex(0);
	QCOMPARE(tree->topLevelItemCount(), 2);
	QCOMPARE(tree->topLevelItem(0)->childCount(), 0);

	// Search mismatch hides items
	search->setText(QStringLiteral("NonExistent"));
	QCOMPARE(tree->topLevelItemCount(), 0);
}

void tst_materiallistedit::testInlineNewAndEditEntry()
{
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString path = dir.filePath(QStringLiteral("materials.csv"));

	MaterialListData initial;
	initial.columns = {
		QStringLiteral("designation"),
		QStringLiteral("description"),
		QStringLiteral("manufacturer")
	};
	MaterialRecord rec;
	rec.setValue(QStringLiteral("designation"), QStringLiteral("EAT.1"));
	rec.setValue(QStringLiteral("description"), QStringLiteral("Switch"));
	rec.setValue(QStringLiteral("manufacturer"), QStringLiteral("Eaton"));
	initial.records = {rec};
	QVERIFY(MaterialList::writeFile(path, initial));

	MaterialSelectionDialog dialog(path);
	auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
	auto *details = dialog.findChild<QTableWidget *>(QStringLiteral("m_details_table"));
	auto *new_btn = dialog.findChild<QPushButton *>(QStringLiteral("m_new_entry_btn"));
	auto *edit_btn = dialog.findChild<QPushButton *>(QStringLiteral("m_edit_entry_btn"));
	auto *save_btn = dialog.findChild<QPushButton *>(QStringLiteral("m_save_entry_btn"));
	auto *button_box = dialog.findChild<QDialogButtonBox *>(QStringLiteral("m_button_box"));
	QVERIFY(tree && details && new_btn && edit_btn && save_btn && button_box);

	// Select existing item and edit it inline on the right
	QTreeWidgetItem *child = tree->topLevelItem(0)->child(0);
	tree->setCurrentItem(child);
	QVERIFY(edit_btn->isEnabled());
	QVERIFY(!button_box->isHidden());
	QCOMPARE(details->columnCount(), 2);
	edit_btn->click();
	QVERIFY(button_box->isHidden());
	QCOMPARE(details->columnCount(), 3);
	QVERIFY(qobject_cast<QToolButton *>(details->cellWidget(1, 2)) != nullptr);

	details->item(1, 1)->setText(QStringLiteral("Main Switch\n230V"));
	int price_row = -1;
	for (int r = 0; r < details->rowCount(); ++r) {
		if (details->item(r, 0)->data(Qt::UserRole).toString() == QLatin1String("unit_price")) {
			price_row = r;
			break;
		}
	}
	QVERIFY(price_row >= 0);
	details->item(price_row, 1)->setText(QStringLiteral("12.50"));
	save_btn->click();
	QVERIFY(!button_box->isHidden());
	QCOMPARE(details->columnCount(), 2);

	QCOMPARE(dialog.selectedRecord().value(QStringLiteral("description")),
			 QStringLiteral("Main Switch\n230V"));

	// Create a new entry inline on the right
	new_btn->click();
	details->item(0, 1)->setText(QStringLiteral("ABB.2"));
	details->item(1, 1)->setText(QStringLiteral("Breaker"));
	details->item(2, 1)->setText(QStringLiteral("ABB"));
	save_btn->click();

	QCOMPARE(dialog.selectedRecord().value(QStringLiteral("designation")),
			 QStringLiteral("ABB.2"));

	MaterialListData reloaded;
	QVERIFY(MaterialList::load(path, &reloaded));
	QCOMPARE(reloaded.records.size(), 2);
	QCOMPARE(reloaded.records.at(0).value(QStringLiteral("description")),
			 QStringLiteral("Main Switch\n230V"));
	QCOMPARE(reloaded.records.at(0).value(QStringLiteral("unit_price")),
			 QStringLiteral("12.50"));
	QCOMPARE(reloaded.records.at(1).value(QStringLiteral("designation")),
			 QStringLiteral("ABB.2"));
}

void tst_materiallistedit::testImportAndExportCsv()
{
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString target_path = dir.filePath(QStringLiteral("target.csv"));
	const QString import_path = dir.filePath(QStringLiteral("import.csv"));

	MaterialListData target;
	target.columns = {
		QStringLiteral("designation"),
		QStringLiteral("description"),
		QStringLiteral("manufacturer"),
		QStringLiteral("category")
	};
	MaterialRecord r1;
	r1.setValue(QStringLiteral("designation"), QStringLiteral("ART-1"));
	r1.setValue(QStringLiteral("description"), QStringLiteral("Old Fuse"));
	r1.setValue(QStringLiteral("manufacturer"), QStringLiteral("Siemens"));
	r1.setValue(QStringLiteral("category"), QStringLiteral("Protection"));
	target.records = {r1};
	QVERIFY(MaterialList::writeFile(target_path, target));

	MaterialListData incoming;
	incoming.columns = {
		QStringLiteral("designation"),
		QStringLiteral("description"),
		QStringLiteral("manufacturer"),
		QStringLiteral("category"),
		QStringLiteral("supplier")
	};
	MaterialRecord r1_updated;
	r1_updated.setValue(QStringLiteral("designation"), QStringLiteral("ART-1"));
	r1_updated.setValue(QStringLiteral("description"), QStringLiteral("New Fuse"));
	r1_updated.setValue(QStringLiteral("manufacturer"), QStringLiteral("Siemens"));
	r1_updated.setValue(QStringLiteral("category"), QStringLiteral("Protection"));
	r1_updated.setValue(QStringLiteral("supplier"), QStringLiteral("Rexel"));

	MaterialRecord r2;
	r2.setValue(QStringLiteral("designation"), QStringLiteral("ART-2"));
	r2.setValue(QStringLiteral("description"), QStringLiteral("Relay"));
	r2.setValue(QStringLiteral("manufacturer"), QStringLiteral("ABB"));
	r2.setValue(QStringLiteral("category"), QStringLiteral("Relays"));
	incoming.records = {r1_updated, r2};
	QVERIFY(MaterialList::writeFile(import_path, incoming));

	QCOMPARE(MaterialList::countImportConflicts(target, incoming), 1);

	MaterialList::ImportResult res;
	QVERIFY(MaterialList::importFromFile(
		target_path, import_path, MaterialList::ImportConflictPolicy::UpdateExisting, &res));
	QCOMPARE(res.added, 1);
	QCOMPARE(res.updated, 1);
	QCOMPARE(res.skipped, 0);

	MaterialListData merged;
	QVERIFY(MaterialList::load(target_path, &merged));
	QCOMPARE(merged.records.size(), 2);
	QVERIFY(merged.columns.contains(QStringLiteral("supplier")));
	QCOMPARE(merged.records.at(0).value(QStringLiteral("description")), QStringLiteral("New Fuse"));
	QCOMPARE(merged.records.at(0).value(QStringLiteral("supplier")), QStringLiteral("Rexel"));
	QCOMPARE(merged.records.at(1).value(QStringLiteral("designation")), QStringLiteral("ART-2"));

	// Re-importing the exact same data skips everything
	MaterialList::ImportResult res_skip;
	QVERIFY(MaterialList::importFromFile(
		target_path, import_path, MaterialList::ImportConflictPolicy::SkipExisting, &res_skip));
	QCOMPARE(res_skip.added, 0);
	QCOMPARE(res_skip.updated, 0);
	QCOMPARE(res_skip.skipped, 2);

	// Dialog exposes Import/Export buttons and disables Edit when a group is selected
	MaterialSelectionDialog dialog(target_path);
	auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
	auto *edit_btn = dialog.findChild<QPushButton *>(QStringLiteral("m_edit_entry_btn"));
	auto *import_btn = dialog.findChild<QPushButton *>(QStringLiteral("m_import_btn"));
	auto *export_btn = dialog.findChild<QPushButton *>(QStringLiteral("m_export_btn"));
	QVERIFY(tree && edit_btn && import_btn && export_btn);
	QVERIFY(import_btn->isEnabled());
	QVERIFY(export_btn->isEnabled());

	tree->setCurrentItem(tree->topLevelItem(0));
	QVERIFY(!edit_btn->isEnabled());
}

void tst_materiallistedit::testRemoveEntry()
{
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString csv_path = dir.filePath(QStringLiteral("remove_test.csv"));

	{
		QFile f(csv_path);
		QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
		f.write("designation;description;manufacturer\n"
				"A1;Desc 1;M1\n"
				"A2;Desc 2;M2\n"
				"A3;Desc 3;M3\n");
	}

	QString err;
	MaterialListData initial;
	QVERIFY2(MaterialList::load(csv_path, &initial, &err), qPrintable(err));
	QCOMPARE(initial.records.size(), 3);

	// Remove single middle record
	QVERIFY2(MaterialList::removeRecords(csv_path, {1}, {initial.records.at(1)}, &err),
			 qPrintable(err));
	MaterialListData after_one;
	QVERIFY2(MaterialList::load(csv_path, &after_one, &err), qPrintable(err));
	QCOMPARE(after_one.records.size(), 2);
	QCOMPARE(after_one.records.at(0).value(QStringLiteral("designation")), QStringLiteral("A1"));
	QCOMPARE(after_one.records.at(1).value(QStringLiteral("designation")), QStringLiteral("A3"));

	// Dialog UI checks: trash button & tree context menu
	MaterialSelectionDialog dialog(csv_path);
	auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
	auto *edit_btn = dialog.findChild<QPushButton *>(QStringLiteral("m_edit_entry_btn"));
	auto *remove_btn = dialog.findChild<QPushButton *>(QStringLiteral("m_remove_entry_btn"));
	QVERIFY(tree && edit_btn && remove_btn);
	QCOMPARE(tree->contextMenuPolicy(), Qt::CustomContextMenu);
	QVERIFY(!remove_btn->icon().isNull());
	QVERIFY(!remove_btn->isEnabled());

	// Group item selection keeps remove disabled
	QTreeWidgetItem *group0 = tree->topLevelItem(0);
	QVERIFY(group0 && group0->childCount() > 0);
	tree->setCurrentItem(group0);
	QVERIFY(!remove_btn->isEnabled());

	// Single article selection enables both edit and remove
	QTreeWidgetItem *item0 = group0->child(0);
	tree->setCurrentItem(item0);
	QVERIFY(edit_btn->isEnabled());
	QVERIFY(remove_btn->isEnabled());

	// Multi-selection enables remove while disabling single-row edit
	QVERIFY(group0->childCount() >= 2);
	QTreeWidgetItem *item1 = group0->child(1);
	item1->setSelected(true);
	QVERIFY(!edit_btn->isEnabled());
	QVERIFY(remove_btn->isEnabled());

	// Remove multiple records at once
	QVERIFY2(MaterialList::removeRecords(
				 csv_path,
				 {0, 1},
				 {after_one.records.at(0), after_one.records.at(1)},
				 &err),
			 qPrintable(err));
	MaterialListData after_all;
	QVERIFY2(MaterialList::load(csv_path, &after_all, &err), qPrintable(err));
	QCOMPARE(after_all.records.size(), 0);
}

void tst_materiallistedit::testDuplicateEntry()
{
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString csv_path = dir.filePath(QStringLiteral("duplicate_test.csv"));

	{
		QFile f(csv_path);
		QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
		f.write("designation;description;manufacturer\n"
				"ART100;Contactor;Siemens\n");
	}

	MaterialSelectionDialog dialog(csv_path);
	auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
	auto *dup_btn = dialog.findChild<QPushButton *>(QStringLiteral("m_duplicate_entry_btn"));
	QVERIFY(tree && dup_btn);
	QVERIFY(!dup_btn->icon().isNull());
	QVERIFY(!dup_btn->isEnabled());

	QTreeWidgetItem *group0 = tree->topLevelItem(0);
	QVERIFY(group0 && group0->childCount() == 1);
	tree->setCurrentItem(group0->child(0));
	QVERIFY(dup_btn->isEnabled());

	// Duplicate 3 times -> (1), (2), (3)
	dup_btn->click();
	QCOMPARE(dialog.selectedRecord().value(QStringLiteral("designation")),
			 QStringLiteral("ART100 (1)"));
	QCOMPARE(dialog.selectedRecord().value(QStringLiteral("description")),
			 QStringLiteral("Contactor"));

	dup_btn->click();
	QCOMPARE(dialog.selectedRecord().value(QStringLiteral("designation")),
			 QStringLiteral("ART100 (2)"));

	dup_btn->click();
	QCOMPARE(dialog.selectedRecord().value(QStringLiteral("designation")),
			 QStringLiteral("ART100 (3)"));

	MaterialListData reloaded;
	QString err;
	QVERIFY2(MaterialList::load(csv_path, &reloaded, &err), qPrintable(err));
	QCOMPARE(reloaded.records.size(), 4);
	QCOMPARE(reloaded.records.at(0).value(QStringLiteral("designation")), QStringLiteral("ART100"));
	QCOMPARE(reloaded.records.at(1).value(QStringLiteral("designation")), QStringLiteral("ART100 (1)"));
	QCOMPARE(reloaded.records.at(2).value(QStringLiteral("designation")), QStringLiteral("ART100 (2)"));
	QCOMPARE(reloaded.records.at(3).value(QStringLiteral("designation")), QStringLiteral("ART100 (3)"));
	QCOMPARE(reloaded.records.at(3).value(QStringLiteral("manufacturer")), QStringLiteral("Siemens"));
}

void tst_materiallistedit::testSelectByArticleNumber()
{
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString csv_path = dir.filePath(QStringLiteral("select_article.csv"));

	{
		QFile f(csv_path);
		QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
		f.write("designation;description;manufacturer;category\n"
				"ETN.236420;MCB 6A 3p C;Eaton;Schutzeinrichtung\n"
				"ETN.236426;MCB 16A 3p C;Eaton;Schutzeinrichtung\n"
				"SIE.3RT2015;Contactor 7A;Siemens;Relais\n"
				"PHX.3209510;Terminal 2.5mm2;Phoenix;Klemmen\n");
	}

	MaterialSelectionDialog dialog(csv_path);
	auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
	QVERIFY(tree);
	QVERIFY(dialog.selectedRecord().values.isEmpty());

	// Case-insensitive jump expands the matching category group and selects the article.
	QVERIFY(dialog.selectByArticleNumber(QStringLiteral("etn.236426")));
	QCOMPARE(dialog.selectedRecord().value(QStringLiteral("designation")),
			 QStringLiteral("ETN.236426"));
	QCOMPARE(dialog.selectedRecord().value(QStringLiteral("description")),
			 QStringLiteral("MCB 16A 3p C"));
	QTreeWidgetItem *current = tree->currentItem();
	QVERIFY(current && current->parent());
	QVERIFY(current->parent()->isExpanded());

	// Unknown article returns false without breaking selection.
	QVERIFY(!dialog.selectByArticleNumber(QStringLiteral("DOES.NOT.EXIST")));
}

void tst_materiallistedit::testCategoryComboOffersExistingAndSavesNew()
{
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString csv_path = dir.filePath(QStringLiteral("category_combo.csv"));

	{
		QFile f(csv_path);
		QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
		f.write("designation;description;category\n"
				"A1;Breaker;Schutzeinrichtung\n"
				"A2;Relay;Relais\n"
				"A3;Breaker 2;schutzeinrichtung\n");
	}

	MaterialSelectionDialog dialog(csv_path);
	QCOMPARE(dialog.existingCategories(),
			 QStringList({QStringLiteral("Relais"), QStringLiteral("Schutzeinrichtung")}));

	auto *table = dialog.findChild<QTableWidget *>(QStringLiteral("m_details_table"));
	auto *new_btn = dialog.findChild<QPushButton *>(QStringLiteral("m_new_entry_btn"));
	auto *save_btn = dialog.findChild<QPushButton *>(QStringLiteral("m_save_entry_btn"));
	QVERIFY(table && new_btn && save_btn);

	auto findRow = [table](const QString &col_key) {
		for (int r = 0; r < table->rowCount(); ++r) {
			if (table->item(r, 0) && table->item(r, 0)->data(Qt::UserRole).toString() == col_key) {
				return r;
			}
		}
		return -1;
	};

	new_btn->click();
	const int desig_row = findRow(QStringLiteral("designation"));
	const int cat_row = findRow(QStringLiteral("category"));
	QVERIFY(desig_row >= 0 && cat_row >= 0);

	// Persistent editable QComboBox is shown for the category field with all existing categories.
	auto *cat_combo = qobject_cast<QComboBox *>(table->indexWidget(table->model()->index(cat_row, 1)));
	QVERIFY(cat_combo);
	QVERIFY(cat_combo->isEditable());
	QCOMPARE(cat_combo->count(), 2);
	QCOMPARE(cat_combo->itemText(0), QStringLiteral("Relais"));
	QCOMPARE(cat_combo->itemText(1), QStringLiteral("Schutzeinrichtung"));

	// Enter a brand-new custom category and save.
	table->item(desig_row, 1)->setText(QStringLiteral("A4"));
	cat_combo->setCurrentText(QStringLiteral("Sensorik"));

	// With the persistent QComboBox open, the delegate must not paint duplicate text
	// underneath the combo box (regression test for double-drawn category text).
	{
		QAbstractItemDelegate *delegate = table->itemDelegateForColumn(1);
		QVERIFY(delegate);
		const QModelIndex cat_idx = table->model()->index(cat_row, 1);
		QVERIFY(table->isPersistentEditorOpen(table->item(cat_row, 1)));
		QStyleOptionViewItem opt;
		opt.rect = QRect(0, 0, 200, 30);
		opt.widget = table;
		opt.palette = table->palette();
		opt.font = table->font();
		opt.state = QStyle::State_Enabled;

		QImage with_editor(opt.rect.size(), QImage::Format_ARGB32_Premultiplied);
		with_editor.fill(Qt::transparent);
		{
			QPainter p(&with_editor);
			delegate->paint(&p, opt, cat_idx);
		}

		// Compare against an empty cell (no text) painted with the same delegate:
		// pixels must match because no text is drawn behind the persistent editor.
		const int empty_row = findRow(QStringLiteral("notes"));
		QVERIFY(empty_row >= 0);
		QVERIFY(table->item(empty_row, 1)->text().isEmpty());
		QImage empty_cell(opt.rect.size(), QImage::Format_ARGB32_Premultiplied);
		empty_cell.fill(Qt::transparent);
		{
			QPainter p(&empty_cell);
			delegate->paint(&p, opt, table->model()->index(empty_row, 1));
		}
		QCOMPARE(with_editor, empty_cell);
	}

	save_btn->click();

	QCOMPARE(dialog.selectedRecord().value(QStringLiteral("designation")), QStringLiteral("A4"));
	QCOMPARE(dialog.selectedRecord().value(QStringLiteral("category")), QStringLiteral("Sensorik"));

	// Subsequent New entry must now offer the newly saved category in the dropdown.
	new_btn->click();
	const int cat_row_after = findRow(QStringLiteral("category"));
	QVERIFY(cat_row_after >= 0);
	auto *cat_combo_after = qobject_cast<QComboBox *>(
		table->indexWidget(table->model()->index(cat_row_after, 1)));
	QVERIFY(cat_combo_after);
	QCOMPARE(cat_combo_after->count(), 3);
	QCOMPARE(cat_combo_after->itemText(0), QStringLiteral("Relais"));
	QCOMPARE(cat_combo_after->itemText(1), QStringLiteral("Schutzeinrichtung"));
	QCOMPARE(cat_combo_after->itemText(2), QStringLiteral("Sensorik"));
}

void tst_materiallistedit::testManageMode()
{
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString csv_path = dir.filePath(QStringLiteral("manage_mode.csv"));

	{
		QFile f(csv_path);
		QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
		f.write("designation;description;manufacturer\n"
				"ART-1;Breaker;ABB\n");
	}

	MaterialSelectionDialog dialog(csv_path);
	QVERIFY(!dialog.isManageMode());
	auto *bbox = dialog.findChild<QDialogButtonBox *>(QStringLiteral("m_button_box"));
	QVERIFY(bbox);
	QVERIFY(bbox->button(QDialogButtonBox::Ok) != nullptr);

	dialog.setManageMode(true);
	QVERIFY(dialog.isManageMode());
	QVERIFY(bbox->button(QDialogButtonBox::Ok) == nullptr);
	QVERIFY(bbox->button(QDialogButtonBox::Close) != nullptr);

	// Double-clicking an item in manage mode enters inline edit mode instead of closing.
	QVERIFY(dialog.selectByArticleNumber(QStringLiteral("ART-1")));
	auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
	auto *edit_bar = dialog.findChild<QWidget *>(QStringLiteral("m_edit_bar"));
	QVERIFY(tree && edit_bar);
	QVERIFY(!edit_bar->isVisible());
	QVERIFY(tree->currentItem());
	emit tree->itemDoubleClicked(tree->currentItem(), 0);
	QVERIFY(!edit_bar->isHidden());
}

void tst_materiallistedit::testEnglishHeaderInAnotherLanguage()
{
	OtherLanguage language;
	QVERIFY(QCoreApplication::installTranslator(&language));
	MaterialListData data;
	const bool read = MaterialList::loadFromBytes(
		"Textual description;Article number;Manufacturer;Rated voltage\n"
		"Contactor;3RT2015;Siemens;400V\n", &data);
	QCoreApplication::removeTranslator(&language);

	QVERIFY(read);
	QCOMPARE(data.columns, QStringList({
		QStringLiteral("description"), QStringLiteral("designation"),
		QStringLiteral("manufacturer"), QStringLiteral("voltage_rating")}));
	QCOMPARE(data.records.size(), 1);
	QCOMPARE(data.records.first().value(QStringLiteral("designation")), QStringLiteral("3RT2015"));
}

void tst_materiallistedit::testDoubledColumnsAreMerged()
{
		//The first article was there before the online catalogue was
		//imported, the second one comes from it. The last cell of the first
		//one stands past the header.
	MaterialListData data;
	QVERIFY(MaterialList::loadFromBytes(
		"Article number;manufacturer;Rated voltage;designation;voltage_rating;description_2;description\n"
		"Article number;manufacturer;Rated voltage;designation;voltage_rating;description_2;description\n"
		"LOCAL-1;ABB;24V;;;;Relay;past\n"
		";Siemens;;3RT2015;400V;;Contactor\n", &data));
	QCOMPARE(data.columns, QStringList({
		QStringLiteral("designation"), QStringLiteral("manufacturer"),
		QStringLiteral("voltage_rating"), QStringLiteral("description_2"),
		QStringLiteral("description")}));
	QCOMPARE(data.records.size(), 2);

	const MaterialRecord local = data.records.at(0);
	QCOMPARE(local.value(QStringLiteral("designation")), QStringLiteral("LOCAL-1"));
	QCOMPARE(local.value(QStringLiteral("voltage_rating")), QStringLiteral("24V"));
	QCOMPARE(local.value(QStringLiteral("description")), QStringLiteral("Relay"));
	QCOMPARE(local.extra, QStringList{QStringLiteral("past")});

	const MaterialRecord online = data.records.at(1);
	QCOMPARE(online.value(QStringLiteral("designation")), QStringLiteral("3RT2015"));
	QCOMPARE(online.value(QStringLiteral("voltage_rating")), QStringLiteral("400V"));
	QCOMPARE(online.value(QStringLiteral("description")), QStringLiteral("Contactor"));

		//The names a former version wrote
	QVERIFY(MaterialList::loadFromBytes(
		"designation;manufacturer;designation_2\n"
		";Siemens;3RT2015\n", &data));
	QCOMPARE(data.columns, QStringList({
		QStringLiteral("designation"), QStringLiteral("manufacturer")}));
	QCOMPARE(data.records.first().value(QStringLiteral("designation")), QStringLiteral("3RT2015"));
}

void tst_materiallistedit::testDoubledColumnsInConflictAreKept()
{
	MaterialListData data;
	QVERIFY(MaterialList::loadFromBytes(
		"Article number;manufacturer;designation\n"
		"A;ABB;B\n"
		";Siemens;C\n", &data));
	QCOMPARE(data.columns, QStringList({
		QStringLiteral("designation"), QStringLiteral("manufacturer"),
		QStringLiteral("designation_2")}));
	QCOMPARE(data.records.at(0).value(QStringLiteral("designation")), QStringLiteral("A"));
	QCOMPARE(data.records.at(0).value(QStringLiteral("designation_2")), QStringLiteral("B"));
	QCOMPARE(data.records.at(1).value(QStringLiteral("designation_2")), QStringLiteral("C"));
}

void tst_materiallistedit::testFilterValuesOrderAndSearch()
{
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString path = dir.filePath(QStringLiteral("voltages.csv"));
	{
		QFile f(path);
		QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
		f.write("designation;description;voltage_rating\n"
				"A-1;Contactor;500 V\n"
				"A-2;Contactor;5V\n"
				"A-3;Contactor;48V AC\n"
				"A-4;Relay;48 VAC\n"
				"A-5;Relay;500V\n"
				"A-6;Relay;0,6 kV\n"
				"A-7;Relay;\n"
				"A-8;Relay;PoE\n");
	}

	MaterialSelectionDialog dialog(path);
	auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
	auto *group = dialog.findChild<QComboBox *>(QStringLiteral("m_group_combo"));
	auto *field = dialog.findChild<QComboBox *>(QStringLiteral("m_filter_field_combo"));
	auto *value = dialog.findChild<QComboBox *>(QStringLiteral("m_filter_value_combo"));
	auto *search = dialog.findChild<QLineEdit *>(QStringLiteral("m_search_edit"));
	QVERIFY(tree && group && field && value && search);
	group->setCurrentIndex(0);
	field->setCurrentIndex(field->findData(QStringLiteral("voltage_rating")));

	const auto offered = [value]() {
		QStringList texts;	// without "All"
		for (int i = 1; i < value->count(); ++i) texts << value->itemData(i).toString();
		return texts;
	};
		//By number, and "500 V" with "500V"
	QCOMPARE(offered(), QStringList({QStringLiteral("5V"), QStringLiteral("48V AC"),
									 QStringLiteral("500 V"), QStringLiteral("0,6 kV"),
									 QStringLiteral("PoE"), QStringLiteral("__empty__")}));
	value->setCurrentIndex(3);
	QCOMPARE(tree->topLevelItemCount(), 2);

		//Only what the search leaves, the value in use kept
	search->setText(QStringLiteral("contactor"));
	QCOMPARE(offered(), QStringList({QStringLiteral("5V"), QStringLiteral("48V AC"),
									 QStringLiteral("500 V")}));
	QCOMPARE(value->currentIndex(), 3);
	QCOMPARE(tree->topLevelItemCount(), 1);
	search->setText(QStringLiteral("PoE"));
	QCOMPARE(offered(), QStringList({QStringLiteral("500 V"), QStringLiteral("PoE")}));
	QCOMPARE(value->currentIndex(), 1);
	QCOMPARE(tree->topLevelItemCount(), 0);
	search->clear();
	QCOMPARE(value->currentIndex(), 3);
	QCOMPARE(tree->topLevelItemCount(), 2);
}

void tst_materiallistedit::testFitsMainArticle_data()
{
	QTest::addColumn<QString>("main_articles");
	QTest::addColumn<QString>("article");
	QTest::addColumn<bool>("fits");

	QTest::newRow("family") << "3RV2*" << "3RV2011-1AA10" << true;
	QTest::newRow("another family") << "3RV2*" << "3RT2015-1BB41" << false;
	QTest::newRow("whole number") << "3RV2011-1AA10" << "3RV2011-1AA10" << true;
	QTest::newRow("start only") << "3RV2011" << "3RV2011-1AA10" << false;
	QTest::newRow("second of a list") << "3RV2*, 3RT20*" << "3RT2015-1BB41" << true;
	QTest::newRow("case and spaces") << " 3rv2* " << " 3RV2011-1AA10 " << true;
	QTest::newRow("slash") << "SMC*" << "SMC/4009 C" << true;
	QTest::newRow("dot is a dot") << "40.52" << "40x52" << false;
	QTest::newRow("brackets") << "A[1]*" << "A[1]-B" << true;
	QTest::newRow("no main article named") << "" << "3RV2011-1AA10" << false;
	QTest::newRow("only commas") << " , ," << "3RV2011-1AA10" << false;
	QTest::newRow("no article") << "*" << "" << false;
}

void tst_materiallistedit::testFitsMainArticle()
{
	QFETCH(QString, main_articles);
	QFETCH(QString, article);
	QFETCH(bool, fits);
	QCOMPARE(MaterialList::fitsMainArticle(main_articles, article), fits);
}

void tst_materiallistedit::testAccessoriesOfMainArticle()
{
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString path = dir.filePath(QStringLiteral("accessories.csv"));
	{
		QFile f(path);
		QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
		f.write("designation;description;Main article\n"
				"3RV2011-1AA10;Motor protection;\n"
				"3RV2901-1E;Auxiliary switch;3RV2*\n"
				"3RT2015-1BB41;Contactor;\n"
				"3RH2911-1HA22;Auxiliary switch;3RT20*\n"
				"3RA1921-1DA00;Link module;3RV2*, 3RT20*\n");
	}

	MaterialSelectionDialog dialog(path);
	auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
	auto *group = dialog.findChild<QComboBox *>(QStringLiteral("m_group_combo"));
	auto *check = dialog.findChild<QCheckBox *>(QStringLiteral("m_accessories_check"));
	QVERIFY(tree && group && check);
	group->setCurrentIndex(0);
	const auto listed = [tree]() {
		QStringList articles;
		for (int i = 0; i < tree->topLevelItemCount(); ++i) {
			articles << tree->topLevelItem(i)->text(0);
		}
		articles.sort();
		return articles;
	};

		//Picking a main article: nothing new
	QVERIFY(check->isHidden());
	QCOMPARE(listed().size(), 5);

	dialog.setMainArticle(QStringLiteral("3RV2011-1AA10"));
	QVERIFY(!check->isHidden());
	QVERIFY(check->isChecked());
	QVERIFY(check->text().contains(QStringLiteral("3RV2011-1AA10")));
	QCOMPARE(listed(), QStringList({QStringLiteral("3RA1921-1DA00"),
									QStringLiteral("3RV2901-1E")}));

		//An accessory leaves the box, another article clears it
	QVERIFY(dialog.selectByArticleNumber(QStringLiteral("3RV2901-1E")));
	QVERIFY(check->isChecked());
	QVERIFY(!dialog.selectByArticleNumber(QStringLiteral("not in the list")));
	QVERIFY(check->isChecked());
	QVERIFY(dialog.selectByArticleNumber(QStringLiteral("3RH2911-1HA22")));
	QVERIFY(!check->isChecked());
	QCOMPARE(dialog.selectedRecord().value(QStringLiteral("designation")),
			 QStringLiteral("3RH2911-1HA22"));
	QCOMPARE(listed().size(), 5);

		//A new entry that is no accessory is not hidden
	check->setChecked(true);
	QCOMPARE(listed().size(), 2);
	dialog.findChild<QPushButton *>(QStringLiteral("m_new_entry_btn"))->click();
	QVERIFY(!check->isEnabled());
	auto *details = dialog.findChild<QTableWidget *>(QStringLiteral("m_details_table"));
	QVERIFY(details);
	details->item(0, 1)->setText(QStringLiteral("NEW-1"));
	dialog.findChild<QPushButton *>(QStringLiteral("m_save_entry_btn"))->click();
	QVERIFY(check->isEnabled());
	QCOMPARE(dialog.selectedRecord().value(QStringLiteral("designation")),
			 QStringLiteral("NEW-1"));
	QCOMPARE(listed().size(), 6);

		//The column is kept in the file, and stays out of the symbol
	MaterialListData reloaded;
	QVERIFY(MaterialList::load(path, &reloaded));
	QCOMPARE(reloaded.records.at(1).value(QStringLiteral("main_article")),
			 QStringLiteral("3RV2*"));
	QVERIFY(!MaterialList::elementInfoFor(reloaded.records.at(1), 1).values()
				.contains(QStringLiteral("3RV2*")));
}

	//The online catalogue puts a prefix before the article number, and the
	//number of the manufacturer in the order number
void tst_materiallistedit::testAccessoriesByOrderNumber()
{
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString path = dir.filePath(QStringLiteral("prefix.csv"));
	{
		QFile f(path);
		QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
		f.write("designation;manufacturer_reference;main_article\n"
				"SIE.3RV2011-1AA10;3RV2011-1AA10;\n"
				"SIE.3RV2901-1E;3RV2901-1E;3RV2*\n"
				"SIE.3RV2901-1A;3RV2901-1A;SIE.3RV2*\n"
				"SIE.3RH2911-1HA22;3RH2911-1HA22;3RT20*\n");
	}

	MaterialSelectionDialog dialog(path);
	auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
	auto *group = dialog.findChild<QComboBox *>(QStringLiteral("m_group_combo"));
	auto *check = dialog.findChild<QCheckBox *>(QStringLiteral("m_accessories_check"));
	QVERIFY(tree && group && check);
	group->setCurrentIndex(0);

		//Both ways of writing it fit, the other family does not
	dialog.setMainArticle(QStringLiteral("SIE.3RV2011-1AA10"),
						  QStringLiteral("3RV2011-1AA10"));
	QVERIFY(check->isChecked());
	QVERIFY(check->text().contains(QStringLiteral("SIE.3RV2011-1AA10")));
	QCOMPARE(tree->topLevelItemCount(), 2);

		//Only the article number is known
	dialog.setMainArticle(QStringLiteral("SIE.3RV2011-1AA10"));
	QCOMPARE(tree->topLevelItemCount(), 1);

		//Only the order number is known: the box names it
	dialog.setMainArticle(QString(), QStringLiteral(" 3RV2011-1AA10 "));
	QVERIFY(check->text().endsWith(QStringLiteral(" 3RV2011-1AA10")));
	QCOMPARE(tree->topLevelItemCount(), 1);
}

void tst_materiallistedit::testNoAccessoriesNoBox()
{
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString path = dir.filePath(QStringLiteral("plain.csv"));
	{
		QFile f(path);
		QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
		f.write("designation;description\n"
				"3RV2011-1AA10;Motor protection\n"
				"3RV2901-1E;Auxiliary switch\n");
	}

	MaterialSelectionDialog dialog(path);
	auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
	auto *group = dialog.findChild<QComboBox *>(QStringLiteral("m_group_combo"));
	auto *check = dialog.findChild<QCheckBox *>(QStringLiteral("m_accessories_check"));
	QVERIFY(tree && group && check);
	group->setCurrentIndex(0);

	dialog.setMainArticle(QStringLiteral("3RV2011-1AA10"));
	QVERIFY(check->isHidden());
	QVERIFY(!check->isChecked());
	QCOMPARE(tree->topLevelItemCount(), 2);

	dialog.setMainArticle(QString());
	QVERIFY(check->isHidden());
	QCOMPARE(tree->topLevelItemCount(), 2);
}

void tst_materiallistedit::testGtinAndEanUnified()
{
	// 1. A CSV with a GTIN header maps directly to the single canonical "ean" column.
	{
		const QByteArray csv =
			"Article number;Manufacturer;GTIN\n"
			"designation;manufacturer;GTIN\n"
			"ART-1;Siemens;4001869123456\n";
		MaterialListData data;
		QVERIFY(MaterialList::loadFromBytes(csv, &data));
		QCOMPARE(data.columns, QStringList({
			QStringLiteral("designation"),
			QStringLiteral("manufacturer"),
			QStringLiteral("ean")
		}));
		QCOMPARE(data.records.size(), 1);
		QCOMPARE(data.records.first().value(QStringLiteral("ean")),
				 QStringLiteral("4001869123456"));
		QCOMPARE(MaterialList::translatedColumn(QStringLiteral("ean")),
				 QStringLiteral("GTIN / EAN"));
	}

	// 2. A legacy CSV holding both "ean" and "GTIN" columns side by side is
	//    consolidated into one column without losing values from either.
	{
		const QByteArray csv =
			"Article number;EAN;GTIN\n"
			"designation;ean;GTIN\n"
			"ART-A;4006381333931;\n"
			"ART-B;;4011209555555\n"
			"ART-C;4011209666666;4011209666666\n";
		MaterialListData data;
		QVERIFY(MaterialList::loadFromBytes(csv, &data));
		QCOMPARE(data.columns, QStringList({
			QStringLiteral("designation"),
			QStringLiteral("ean")
		}));
		QCOMPARE(data.records.size(), 3);
		QCOMPARE(data.records.at(0).value(QStringLiteral("ean")),
				 QStringLiteral("4006381333931"));
		QCOMPARE(data.records.at(1).value(QStringLiteral("ean")),
				 QStringLiteral("4011209555555"));
		QCOMPARE(data.records.at(2).value(QStringLiteral("ean")),
				 QStringLiteral("4011209666666"));
	}

	// 2b. Same consolidation when GTIN appears before ean (the order produced
	//     after an online import followed by a local article).
	{
		const QByteArray csv =
			"Article number;GTIN;EAN\n"
			"designation;GTIN;ean\n"
			"ART-ONLINE;4045454123456;\n"
			"ART-LOCAL;;4000000000001\n"
			"ART-BOTH;4011209666666;4011209666666\n";
		MaterialListData data;
		QVERIFY(MaterialList::loadFromBytes(csv, &data));
		QCOMPARE(data.columns, QStringList({
			QStringLiteral("designation"),
			QStringLiteral("ean")
		}));
		QCOMPARE(data.records.size(), 3);
		QCOMPARE(data.records.at(0).value(QStringLiteral("ean")),
				 QStringLiteral("4045454123456"));
		QCOMPARE(data.records.at(1).value(QStringLiteral("ean")),
				 QStringLiteral("4000000000001"));
		QCOMPARE(data.records.at(2).value(QStringLiteral("ean")),
				 QStringLiteral("4011209666666"));
	}

	// 3. Merging an online catalog CSV (GTIN column) into a local CSV (ean column)
	//    keeps a single unified column.
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString local_path = dir.filePath(QStringLiteral("local.csv"));
		{
			QFile f(local_path);
			QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
			f.write("Article number;Manufacturer;EAN\n"
					"designation;manufacturer;ean\n"
					"LOCAL-1;ABB;4000000000001\n");
		}
		const QByteArray remote_csv =
			"Article number;Manufacturer;GTIN\n"
			"designation;manufacturer;GTIN\n"
			"ONLINE-1;WAGO;4045454123456\n";
		QString err;
		QVERIFY2(MaterialOnlineCatalog::upsertFromCsvBytes(
					 local_path, remote_csv, {}, nullptr, nullptr, &err),
				 qPrintable(err));
		MaterialListData merged;
		QVERIFY(MaterialList::load(local_path, &merged));
		QCOMPARE(merged.columns.count(QStringLiteral("ean")), 1);
		QVERIFY(!merged.columns.contains(QStringLiteral("GTIN")));
		QVERIFY(!merged.columns.contains(QStringLiteral("gtin")));
		QCOMPARE(merged.records.size(), 2);
		QCOMPARE(merged.records.at(1).value(QStringLiteral("ean")),
				 QStringLiteral("4045454123456"));
	}

	// 4. Fingerprints saved before this PR (hashed with key "GTIN" before sorting)
	//    still match records now stored under "ean", so online updates are applied
	//    rather than skipped as locally modified.
	{
		const QByteArray legacy_payload =
			"GTIN\x1e" "4045454123456\x1f"
			"description\x1e" "Terminal block\x1f"
			"designation\x1e" "2002-1201\x1f"
			"manufacturer\x1e" "WAGO\x1f";
		const QString legacy_fp = QString::fromLatin1(
			QCryptographicHash::hash(legacy_payload, QCryptographicHash::Sha256).toHex());

		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString local_path = dir.filePath(QStringLiteral("catalog.csv"));
		{
			QFile f(local_path);
			QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
			f.write("Article number;Textual description;Manufacturer;GTIN\n"
					"designation;description;manufacturer;GTIN\n"
					"2002-1201;Terminal block;WAGO;4045454123456\n");
		}

		MaterialListData loaded;
		QVERIFY(MaterialList::load(local_path, &loaded));
		QCOMPARE(loaded.records.size(), 1);
		QCOMPARE(MaterialOnlineCatalog::recordFingerprint(loaded.records.first()), legacy_fp);

		const QByteArray updated_remote =
			"Article number;Textual description;Manufacturer;GTIN\n"
			"designation;description;manufacturer;GTIN\n"
			"2002-1201;Terminal block 2.5mm2;WAGO;4045454123456\n";
		QMap<QString, QString> known_fps;
		known_fps.insert(MaterialOnlineCatalog::recordPrimaryKey(loaded.records.first()), legacy_fp);
		MaterialOnlineCatalog::UpsertResult result;
		QString err;
		QVERIFY2(MaterialOnlineCatalog::upsertFromCsvBytes(
					 local_path, updated_remote, known_fps, nullptr, &result, &err),
				 qPrintable(err));
		QCOMPARE(result.updated, 1);
		QCOMPARE(result.skipped_local_modified, 0);

		MaterialListData after;
		QVERIFY(MaterialList::load(local_path, &after));
		QCOMPARE(after.records.size(), 1);
		QCOMPARE(after.records.first().value(QStringLiteral("description")),
				 QStringLiteral("Terminal block 2.5mm2"));
	}
}

QET_APP_TEST_MAIN(tst_materiallistedit)
#include "tst_materiallistedit.moc"
