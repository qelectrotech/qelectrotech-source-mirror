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
#include "cablelist/cabletypelist.h"
#include "materiallist/materiallist.h"
#include "materiallist/materialselectiondialog.h"
#include "ui/configpage/generalconfigurationpage.h"
#include "qetapptest.h"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTreeWidget>

/**
	Several materials lists searched together: the user's own one, which is
	written to, and the others, which are only read.
*/
class tst_materialotherlists : public QObject
{
	Q_OBJECT

	private slots:
		void init();
		void cleanup();
		void preferencesAreKept();
		void withoutOtherListNothingChanges();
		void ownListFirstAndItsPartsWin();
		void listTurnedOffIsLeftOut();
		void missingFiles();
		void stampFollowsEveryList();
		void windowNeverWritesToOtherLists();
		void windowShowsOneList();
		void copyIsShown();
		void copyKeepsColumnsOfTheOtherList();
		void editKeepsColumnsOfTheOtherList();
		void cablesOfOtherLists();
		void preferencesPage();

	private:
		QString write(const QString &name, const QByteArray &content);
		static QByteArray read(const QString &path);
		static QStringList numbers(const MaterialListData &data);
		static bool select(QTreeWidget *tree, const QString &description);

		QScopedPointer<QTemporaryDir> m_dir;
		QString m_own;
		QString m_library;
};

const QByteArray Own =
	"manufacturer;manufacturer_reference;description\n"
	"Siemens;3RT2015;My contactor\n"
	"Finder;40.52;My relay\n";
const QByteArray Library =
	"manufacturer,manufacturer_reference,description,terminals\n"
	"ifm,SM6000,Flow meter,M12\n"
	"SIEMENS,3rt2015,Library contactor,screw\n"
	"ifm,,No number,\n";

void tst_materialotherlists::init()
{
	m_dir.reset(new QTemporaryDir);
	QVERIFY(m_dir->isValid());
	m_own = write(QStringLiteral("own.csv"), Own);
	m_library = write(QStringLiteral("library.csv"), Library);
	MaterialList::setConfiguredPath(m_own);
	MaterialList::setOtherLists({});
}

void tst_materialotherlists::cleanup()
{
	MaterialList::setConfiguredPath(QString());
	MaterialList::setOtherLists({});
}

QString tst_materialotherlists::write(const QString &name, const QByteArray &content)
{
	const QString path = m_dir->filePath(name);
	QFile file(path);
	if (file.open(QIODevice::WriteOnly)) file.write(content);
	return path;
}

QByteArray tst_materialotherlists::read(const QString &path)
{
	QFile file(path);
	return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QStringList tst_materialotherlists::numbers(const MaterialListData &data)
{
	QStringList list;
	for (const MaterialRecord &record : data.records)
		list << record.value(QStringLiteral("manufacturer_reference"));
	return list;
}

bool tst_materialotherlists::select(QTreeWidget *tree, const QString &description)
{
	const QList<QTreeWidgetItem *> items = tree->findItems(
				description, Qt::MatchExactly | Qt::MatchRecursive, 1);
	if (items.size() != 1) return false;
	tree->clearSelection();
	tree->setCurrentItem(items.first());
	return true;
}

void tst_materialotherlists::preferencesAreKept()
{
	QVERIFY(MaterialList::otherLists().isEmpty());
	const QList<MaterialList::OtherList> lists{
		{m_library, QStringLiteral("Library"), true},
		{QStringLiteral("/no/company.csv"), QString(), false}};
	MaterialList::setOtherLists(lists);
	QCOMPARE(MaterialList::otherLists(), lists);
	QCOMPARE(MaterialList::usedOtherLists().size(), 1);
	QCOMPARE(MaterialList::listName(m_library), QStringLiteral("Library"));
		//Without a name, the one of the file
	QCOMPARE(MaterialList::listName(lists.at(1).path), QStringLiteral("company"));

		//A shorter array leaves nothing of the longer one
	MaterialList::setOtherLists({lists.first()});
	QCOMPARE(MaterialList::otherLists().size(), 1);
}

void tst_materialotherlists::withoutOtherListNothingChanges()
{
	MaterialListData one, all;
	QVERIFY(MaterialList::load(m_own, &one));
	QVERIFY(MaterialList::loadAll(m_own, &all));
	QCOMPARE(all.columns, one.columns);
	QCOMPARE(all.records, one.records);

	QString error;
	QVERIFY(!MaterialList::loadAll(m_dir->filePath(QStringLiteral("no.csv")), &all, &error));
	QVERIFY(!error.isEmpty());

	MaterialSelectionDialog dialog(m_own);
	QVERIFY(dialog.findChild<QComboBox *>(QStringLiteral("m_list_combo"))->isHidden());
	QCOMPARE(dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"))->columnCount(), 2);
}

void tst_materialotherlists::ownListFirstAndItsPartsWin()
{
	MaterialList::setOtherLists({{m_library, QStringLiteral("Library"), true}});
	MaterialListData data;
	QVERIFY(MaterialList::loadAll(m_own, &data));
	QCOMPARE(numbers(data), QStringList({QStringLiteral("3RT2015"), QStringLiteral("40.52"),
										 QStringLiteral("SM6000"), QString()}));
	QCOMPARE(data.records.at(0).value(QStringLiteral("description")), QStringLiteral("My contactor"));
	QVERIFY(data.records.at(1).other_list.isEmpty());
	QCOMPARE(data.records.at(2).other_list, m_library);
	QVERIFY(data.columns.contains(QStringLiteral("terminals")));

		//The same file as own list and as other list is read once
	MaterialList::setOtherLists({{m_own, QString(), true}});
	QVERIFY(MaterialList::loadAll(m_own, &data));
	QCOMPARE(data.records.size(), 2);
}

void tst_materialotherlists::listTurnedOffIsLeftOut()
{
	MaterialList::setOtherLists({{m_library, QStringLiteral("Library"), false}});
	MaterialListData data;
	QVERIFY(MaterialList::loadAll(m_own, &data));
	QCOMPARE(data.records.size(), 2);
}

void tst_materialotherlists::missingFiles()
{
	const QString missing = m_dir->filePath(QStringLiteral("gone.csv"));
	MaterialList::setOtherLists({{missing, QStringLiteral("Company"), true},
								 {m_library, QStringLiteral("Library"), true}});
	MaterialListData data;
	QStringList unread;
	QVERIFY(MaterialList::loadAll(m_own, &data, nullptr, &unread));
	QCOMPARE(unread, QStringList(QStringLiteral("Company")));
	QCOMPARE(data.records.size(), 4);

		//No own list yet: the parts of the others can be chosen
	QString error;
	QVERIFY(MaterialList::loadAll(missing + QStringLiteral("2"), &data, &error));
	QVERIFY(error.isEmpty());
	QCOMPARE(data.records.size(), 3);

	MaterialSelectionDialog dialog(m_own);
	QVERIFY(dialog.findChild<QLabel *>(QStringLiteral("m_count_label"))
			->text().contains(QStringLiteral("Company")));
}

void tst_materialotherlists::stampFollowsEveryList()
{
	const QString before = MaterialList::filesStamp(m_own);
	MaterialList::setOtherLists({{m_library, QString(), true}});
	const QString with_library = MaterialList::filesStamp(m_own);
	QVERIFY(with_library != before);
	QCOMPARE(MaterialList::filesStamp(m_own), with_library);
	write(QStringLiteral("library.csv"), Library + "ifm,SM7000,Bigger,M12\n");
	QVERIFY(MaterialList::filesStamp(m_own) != with_library);
}

void tst_materialotherlists::windowNeverWritesToOtherLists()
{
	MaterialList::setOtherLists({{m_library, QStringLiteral("Library"), true}});
	MaterialSelectionDialog dialog(m_own);
	auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
	auto *edit = dialog.findChild<QPushButton *>(QStringLiteral("m_edit_entry_btn"));
	auto *remove = dialog.findChild<QPushButton *>(QStringLiteral("m_remove_entry_btn"));
	auto *copy = dialog.findChild<QPushButton *>(QStringLiteral("m_duplicate_entry_btn"));
	QVERIFY(tree && edit && remove && copy);
	QCOMPARE(tree->columnCount(), 3);

	QVERIFY(select(tree, QStringLiteral("My relay")));
	QCOMPARE(tree->currentItem()->text(2), QStringLiteral("My list"));
	QVERIFY(edit->isEnabled() && remove->isEnabled() && copy->isEnabled());

	QVERIFY(select(tree, QStringLiteral("Flow meter")));
	QCOMPARE(tree->currentItem()->text(2), QStringLiteral("Library"));
	QVERIFY(!edit->isEnabled());
	QVERIFY(!remove->isEnabled());
	QVERIFY(copy->isEnabled());

		//One part of each list selected: nothing to remove either
	tree->findItems(QStringLiteral("My relay"), Qt::MatchExactly | Qt::MatchRecursive, 1)
			.first()->setSelected(true);
	QCOMPARE(tree->selectedItems().size(), 2);
	QVERIFY(!remove->isEnabled());

		//Copied to the own list it can be changed, and is shown once
	QVERIFY(select(tree, QStringLiteral("Flow meter")));
	copy->click();
	QCOMPARE(dialog.selectedRecord().value(QStringLiteral("manufacturer_reference")),
			 QStringLiteral("SM6000"));
	QVERIFY(dialog.selectedRecord().value(QStringLiteral("designation")).isEmpty());
	QVERIFY(dialog.selectedRecord().other_list.isEmpty());
	QVERIFY(edit->isEnabled());
	QVERIFY(select(tree, QStringLiteral("Flow meter")));

	MaterialListData own;
	QVERIFY(MaterialList::load(m_own, &own));
	QCOMPARE(own.records.size(), 3);
	QCOMPARE(read(m_library), Library);
}

void tst_materialotherlists::windowShowsOneList()
{
	MaterialList::setOtherLists({{m_library, QStringLiteral("Library"), true}});
	MaterialSelectionDialog dialog(m_own);
	auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
	auto *lists = dialog.findChild<QComboBox *>(QStringLiteral("m_list_combo"));
	QVERIFY(tree && lists);
	QVERIFY(!lists->isHidden());
	QCOMPARE(lists->count(), 3);

	lists->setCurrentIndex(lists->findText(QStringLiteral("Library")));
	QVERIFY(select(tree, QStringLiteral("Flow meter")));
	QVERIFY(!select(tree, QStringLiteral("My relay")));

	lists->setCurrentIndex(1);
	QVERIFY(select(tree, QStringLiteral("My relay")));
	QVERIFY(!select(tree, QStringLiteral("Flow meter")));

	lists->setCurrentIndex(0);
	QVERIFY(select(tree, QStringLiteral("My relay")));
	QVERIFY(select(tree, QStringLiteral("Flow meter")));
}

	/// A part copied to the own list shows, whichever list was looked at
void tst_materialotherlists::copyIsShown()
{
	MaterialList::setOtherLists({{m_library, QStringLiteral("Library"), true}});
	MaterialSelectionDialog dialog(m_own);
	auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
	auto *lists = dialog.findChild<QComboBox *>(QStringLiteral("m_list_combo"));
	lists->setCurrentIndex(lists->findText(QStringLiteral("Library")));
	QVERIFY(select(tree, QStringLiteral("Flow meter")));
	dialog.findChild<QPushButton *>(QStringLiteral("m_duplicate_entry_btn"))->click();
	QCOMPARE(dialog.selectedRecord().value(QStringLiteral("description")),
			 QStringLiteral("Flow meter"));
	QVERIFY(dialog.selectedRecord().other_list.isEmpty());
}

void tst_materialotherlists::copyKeepsColumnsOfTheOtherList()
{
	MaterialList::setOtherLists({{m_library, QStringLiteral("Library"), true}});
	MaterialSelectionDialog dialog(m_own);
	QVERIFY(select(dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget")),
				   QStringLiteral("Flow meter")));
	dialog.findChild<QPushButton *>(QStringLiteral("m_duplicate_entry_btn"))->click();

	MaterialListData own;
	QVERIFY(MaterialList::load(m_own, &own));
	QCOMPARE(own.records.last().value(QStringLiteral("terminals")), QStringLiteral("M12"));
	QCOMPARE(own.records.first().value(QStringLiteral("description")),
			 QStringLiteral("My contactor"));
}

	/// The window shows the columns of every list: what is typed in one the
	/// own list lacks is saved
void tst_materialotherlists::editKeepsColumnsOfTheOtherList()
{
	MaterialListData own;
	QVERIFY(MaterialList::load(m_own, &own));
	const MaterialRecord before = own.records.first();
	MaterialRecord after = before;
	after.setValue(QStringLiteral("terminals"), QStringLiteral("screw"));
	QVERIFY(MaterialList::updateRecord(m_own, 0, before, after));
	QVERIFY(MaterialList::load(m_own, &own));
	QCOMPARE(own.records.first().value(QStringLiteral("terminals")),
			 QStringLiteral("screw"));
}

void tst_materialotherlists::cablesOfOtherLists()
{
	const QString cables = write(QStringLiteral("cables.csv"),
		"manufacturer,manufacturer_reference,description,cores,core_colors\n"
		"ifm,EVC001,Cable,4,BN|WH|BU|BK\n");
	MaterialList::setOtherLists({{cables, QString(), true}});
	CableTypeListData data;
	QVERIFY(CableTypeList::loadFromMaterialList(m_own, &data));
	QCOMPARE(data.records.size(), 1);
		//What the cable window greys out its Edit button for
	QCOMPARE(data.records.first().other_list, cables);
}

void tst_materialotherlists::preferencesPage()
{
	MaterialList::setOtherLists({{m_library, QStringLiteral("Library"), true}});
	GeneralConfigurationPage page;
	auto *lists = page.findChild<QTreeWidget *>(QStringLiteral("m_other_lists_tw"));
	auto *remove = page.findChild<QPushButton *>(QStringLiteral("m_other_list_remove_pb"));
	QVERIFY(lists && remove);
	QCOMPARE(lists->topLevelItemCount(), 1);
	QVERIFY(!remove->isEnabled());

	lists->topLevelItem(0)->setCheckState(0, Qt::Unchecked);
	lists->topLevelItem(0)->setText(0, QStringLiteral("Devices"));
	page.applyConf();
	QCOMPARE(MaterialList::otherLists(),
			 QList<MaterialList::OtherList>({{m_library, QStringLiteral("Devices"), false}}));

	lists->setCurrentItem(lists->topLevelItem(0));
	QVERIFY(remove->isEnabled());
	remove->click();
	page.applyConf();
	QVERIFY(MaterialList::otherLists().isEmpty());
	QCOMPARE(read(m_library), Library);
}

QET_APP_TEST_MAIN(tst_materialotherlists)
#include "tst_materialotherlists.moc"
