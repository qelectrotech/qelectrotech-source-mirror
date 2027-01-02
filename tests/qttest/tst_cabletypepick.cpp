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
#include "cable/cable.h"
#include "cable/cablecreatedialog.h"
#include "cable/editcablecommand.h"
#include "cablelist/cabletypelist.h"
#include "diagram.h"
#include "materiallist/materiallist.h"
#include "qetapptest.h"
#include "qetproject.h"

#include <QAbstractItemModel>
#include <QFile>
#include <QGuiApplication>
#include <QHeaderView>
#include <QLineEdit>
#include <QMenu>
#include <QScopeGuard>
#include <QScreen>
#include <QTableView>
#include <QTemporaryDir>
#include <QToolButton>
#include <QUndoStack>
#include <QtTest>

/**
	Picking a cable from the cable type file (#2002): the manufacturer and
	the part number its line gives come along with the type.

	 - a new cable takes both from the line it is made from;
	 - changing the type of a cable takes them too, as part of the same
	   undo step;
	 - a line whose cells are empty leaves what the cable already had --
	   a part number typed in by hand is not wiped by a file which says
	   nothing about it, nor by taking the same type again;
	 - the two go as a pair: a line with a part number and no maker
	   does not leave the cable with the maker of its former type.

	The same window also remembers how it was left: the width given to
	the columns of the type list, and the size of the window, come back
	the next time it opens. What cannot be taken over is left alone: a
	column layout saved for another number of columns, and a size which
	is bigger than the screen the window opens on now.
*/
class tst_cabletypepick : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

		///Make the row naming @p type the current one of the window's list
	static bool pick(CableCreateDialog &dialog, const QString &type)
	{
		const auto tables = dialog.findChildren<QTableView *>();
		for (QTableView *table : tables) {
			QAbstractItemModel *model = table->model();
			if (!model || model->rowCount() == 0) continue;
			const QModelIndexList found = model->match(model->index(0, 0), Qt::DisplayRole,
													   type, 1, Qt::MatchExactly);
			if (found.isEmpty()) continue;
			table->setCurrentIndex(found.first());
			return true;
		}
		return false;
	}

		///Make the line with this article, or any other cell, current
	static bool pickArticle(CableCreateDialog &dialog, const QString &article)
	{
		QTableView *table = typeTable(dialog);
		if (!table) return false;
		for (int row = 0; row < table->model()->rowCount(); ++row) {
			for (int column = 0; column < table->model()->columnCount(); ++column) {
				const QModelIndex index = table->model()->index(row, column);
				if (index.data().toString() != article) continue;
				table->setCurrentIndex(index);
				return true;
			}
		}
		return false;
	}

		///The list of the cable types, the table whose columns the user
		///resizes : it is the one carrying the core colors column. The
		///other table of the window holds the cables of the project.
	static QTableView *typeTable(CableCreateDialog &dialog)
	{
		const QString colors = CableTypeList::translatedColumn(QStringLiteral("core_colors"));
		const auto tables = dialog.findChildren<QTableView *>();
		for (QTableView *table : tables) {
			QAbstractItemModel *model = table->model();
			if (!model) continue;
			for (int column = 0; column < model->columnCount(); ++column) {
				if (model->headerData(column, Qt::Horizontal).toString() == colors) {
					return table;
				}
			}
		}
		return nullptr;
	}

  private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
		QVERIFY(m_dir.isValid());
		const QString path = m_dir.filePath(QStringLiteral("cables.csv"));
		QFile file(path);
		QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
		file.write("Designation;Number of cores;Core colors;Manufacturer;Part number\n"
				   "designation;cores;core_colors;manufacturer;manufacturer_reference\n"
				   "H07RN-F 3G1,5;3;;Lapp;LAPP-0001\n"
				   "NYM-J 3G2,5;3;;;\n"
				   "OLFLEX 4G1;4;;;OLF-0004\n");
		file.close();
		CableTypeList::setConfiguredPath(path);
	}

	void newCableTakesThePartNumber()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		CablePartData part;
		part.uuid = QUuid::createUuid();
		CableCreateDialog dialog(folio, QList<CableCrossing>(), part);
		QVERIFY(pick(dialog, QStringLiteral("H07RN-F 3G1,5")));
		dialog.accept();

		Cable *cable = dialog.cable();
		QVERIFY(cable);
		QCOMPARE(cable->type(), QStringLiteral("H07RN-F 3G1,5"));
		QCOMPARE(cable->manufacturer(), QStringLiteral("Lapp"));
		QCOMPARE(cable->manufacturerReference(), QStringLiteral("LAPP-0001"));

		part.uuid = QUuid::createUuid();
		CableCreateDialog second(folio, QList<CableCrossing>(), part);
		QVERIFY(pick(second, QStringLiteral("H07RN-F 3G1,5")));
		second.accept();
		auto *other = second.cable();
		QVERIFY(other && other != cable);
		const auto before = cable->properties();
		auto edited = before;
		edited.manufacturer = QStringLiteral("Individual maker");
		edited.manufacturer_reference = QStringLiteral("Individual part");
		project.undoStack()->push(new ChangeCablePropertiesCommand(cable, before, edited));
		QCOMPARE(cable->manufacturerReference(), edited.manufacturer_reference);
		project.undoStack()->undo();
		QCOMPARE(cable->manufacturerReference(), other->manufacturerReference());
		project.undoStack()->redo();
		QCOMPARE(other->manufacturer(), QStringLiteral("Lapp"));
		QCOMPARE(other->manufacturerReference(), QStringLiteral("LAPP-0001"));
		CableTypeListData catalogue;
		QVERIFY(CableTypeList::load(CableTypeList::configuredPath(), &catalogue));
		QCOMPARE(CableTypeList::manufacturer(catalogue.records.first()), other->manufacturer());
		QCOMPARE(CableTypeList::manufacturerReference(catalogue.records.first()), other->manufacturerReference());

		QFile saved(m_dir.filePath(QStringLiteral("individual-cables.qet")));
		QVERIFY(saved.open(QIODevice::WriteOnly));
		QVERIFY(saved.write(project.toXml().toByteArray()) > 0);
		saved.close();
		QETProject reopened(saved.fileName());
		QCOMPARE(reopened.state(), QETProject::Ok);
		QCOMPARE(reopened.cables().size(), 2);
		for (const auto *restored : reopened.cables()) {
			const Cable *expected = restored->uuid() == cable->uuid() ? cable : other;
			QCOMPARE(restored->uuid(), expected->uuid());
			QCOMPARE(restored->manufacturer(), expected->manufacturer());
			QCOMPARE(restored->manufacturerReference(), expected->manufacturerReference());
		}
	}

	void legacyEntryFormOffersManufacturerAndReference()
	{
		CableTypeEntryDialog entry({QStringLiteral("designation"), QStringLiteral("cores"),
									QStringLiteral("core_colors")});
		CableTypeRecord record;
		record.setValue(QStringLiteral("manufacturer"), QStringLiteral("Example maker"));
		record.setValue(QStringLiteral("manufacturer_reference"), QStringLiteral("Example part"));
		entry.setValues(record);
		QCOMPARE(CableTypeList::manufacturer(entry.record()), CableTypeList::manufacturer(record));
		QCOMPARE(CableTypeList::manufacturerReference(entry.record()), CableTypeList::manufacturerReference(record));
	}

	/// The colors picked from the menu beside the core colors go one
	/// after the other, in the order of the cores, after what is typed
	void coreColorsPickedInOrder()
	{
		CableTypeEntryDialog entry({QStringLiteral("designation"),
									QStringLiteral("core_colors")});
		auto *button = entry.findChild<QToolButton *>(QStringLiteral("core_colors_button"));
		QVERIFY(button && button->menu());
		QLineEdit *edit = nullptr;
		for (QLineEdit *e : entry.findChildren<QLineEdit *>())
			if (e->toolTip().contains(QLatin1String("order of the cores"))) edit = e;
		QVERIFY(edit);

		auto pick = [&](const QString &code) {
			for (QAction *a : button->menu()->actions())
				if (a->text().startsWith(code + QLatin1Char(' '))) { a->trigger(); return; }
			QFAIL(qPrintable(code));
		};
		pick(QStringLiteral("BN"));
		pick(QStringLiteral("BK"));
		pick(QStringLiteral("BK"));
		pick(QStringLiteral("GNYE"));
		QCOMPARE(edit->text(), QStringLiteral("BN,BK,BK,GNYE"));
		QCOMPARE(CableTypeList::coreColors(entry.record()).size(), 4);

		edit->setText(QStringLiteral("br;sw ; "));
		pick(QStringLiteral("BU"));
		QCOMPARE(edit->text(), QStringLiteral("br;sw,BU"));

		QCOMPARE(CableTypeEntryDialog::withoutLastCoreColor(QStringLiteral("BN,BK|GY, ")),
				 QStringLiteral("BN,BK"));
		QCOMPARE(CableTypeEntryDialog::withoutLastCoreColor(QStringLiteral("BN")), QString());
		QCOMPARE(CableTypeEntryDialog::withCoreColor(QString(), QStringLiteral("RD")),
				 QStringLiteral("RD"));
	}

	void changingTheTypeTakesThePartNumber()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Cable *cable = project.newCable();
		cable->setDesignation(QStringLiteral("W1"));
		cable->setType(QStringLiteral("NYM-J 3G2,5"));
		cable->setCoreCount(3);
		cable->setManufacturerReference(QStringLiteral("TYPED-BY-HAND"));

		{
			CableCreateDialog dialog(folio, cable);
			QVERIFY(pick(dialog, QStringLiteral("H07RN-F 3G1,5")));
			dialog.accept();
		}
		QCOMPARE(cable->type(), QStringLiteral("H07RN-F 3G1,5"));
		QCOMPARE(cable->manufacturer(), QStringLiteral("Lapp"));
		QCOMPARE(cable->manufacturerReference(), QStringLiteral("LAPP-0001"));

			//One undo puts the type and the part number back together
		folio->undoStack().undo();
		QCOMPARE(cable->type(), QStringLiteral("NYM-J 3G2,5"));
		QCOMPARE(cable->manufacturer(), QString());
		QCOMPARE(cable->manufacturerReference(), QStringLiteral("TYPED-BY-HAND"));
	}

	void anEmptyCellKeepsWhatWasTyped()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Cable *cable = project.newCable();
		cable->setDesignation(QStringLiteral("W1"));
		cable->setType(QStringLiteral("H07RN-F 3G1,5"));
		cable->setCoreCount(3);
		cable->setManufacturer(QStringLiteral("Maker B"));
		cable->setManufacturerReference(QStringLiteral("TYPED-BY-HAND"));

		CableCreateDialog dialog(folio, cable);
		QVERIFY(pick(dialog, QStringLiteral("NYM-J 3G2,5")));
		dialog.accept();
		QCOMPARE(cable->type(), QStringLiteral("NYM-J 3G2,5"));
		QCOMPARE(cable->manufacturer(), QStringLiteral("Maker B"));
		QCOMPARE(cable->manufacturerReference(), QStringLiteral("TYPED-BY-HAND"));
	}

		//Lines of the material file with one name, and one with only an
		//article number: the cable is bought as the line which was picked
	void changingToAnotherLineOfTheMaterialFile()
	{
		const QString usual = MaterialList::configuredPath();
		const auto put_back = qScopeGuard([&usual]() {
			CableTypeList::setUsesMaterialList(false);
			MaterialList::setConfiguredPath(usual);
		});
		QFile file(m_dir.filePath(QStringLiteral("materials.csv")));
		QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
		file.write("designation;description;cores;manufacturer_reference;"
				   "machine_manufacturer_reference;supplier;section\n"
				   "A1;FLEX 110;5;R1;M1;Shop;1.5\n"
				   "A2;FLEX 110;3;R2;M2;Shop;2.5\n"
				   "A3;ROUND;5;;;;\n");
		file.close();
		MaterialList::setConfiguredPath(file.fileName());
		CableTypeList::setUsesMaterialList(true);

		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Cable *cable = project.newCable();
		CableProperties properties = cable->properties();
		properties.designation = QStringLiteral("W1");
		properties.article_number = QStringLiteral("A2");
		properties.manufacturer_reference = QStringLiteral("R2");
		properties.supplier = QStringLiteral("typed in");
		cable->setProperties(properties);
		cable->setType(QStringLiteral("FLEX 110"));
		cable->setCoreCount(3);
		const auto bought = [cable]() {
			const CableProperties p = cable->properties();
			return QStringList({cable->type(), QString::number(cable->coreCount()),
								p.article_number, p.manufacturer_reference,
								p.machine_manufacturer_reference, p.supplier}).join('|');
		};
		{
				//The line it has, not the first one of that name: nothing
				//is replaced
			CableCreateDialog dialog(folio, cable);
			dialog.accept();
			QCOMPARE(bought(), QStringLiteral("FLEX 110|3|A2|R2||typed in"));
		}
		{
			CableCreateDialog dialog(folio, cable);
				//By its internal number, which has a column too
			QVERIFY(pickArticle(dialog, QStringLiteral("M1")));
			dialog.accept();
			QCOMPARE(bought(), QStringLiteral("FLEX 110|5|A1|R1|M1|Shop"));
		}
		{
			CableCreateDialog dialog(folio, cable);
			QVERIFY(pickArticle(dialog, QStringLiteral("A3")));
			dialog.accept();
			QCOMPARE(bought(), QStringLiteral("ROUND|5|A3|||"));
		}
		folio->undoStack().undo();
		QCOMPARE(bought(), QStringLiteral("FLEX 110|5|A1|R1|M1|Shop"));

			//Named by its description, with the types now named by part
			//number: still its own line, not the first of that description
		properties = cable->properties();
		properties.article_number = QStringLiteral("A2");
		properties.manufacturer_reference = QStringLiteral("R2");
		cable->setProperties(properties);
		cable->setCoreCount(3);
		CableTypeList::setTypeIsPartNumber(true);
		{
			CableCreateDialog dialog(folio, cable);
			dialog.accept();
		}
		CableTypeList::setTypeIsPartNumber(false);
		QCOMPARE(cable->properties().article_number, QStringLiteral("A2"));
		QCOMPARE(cable->coreCount(), 3);
	}

		//Two lines which only the EAN tells apart: the window opens on the
		//one the cable has, and the other one, found by its EAN, brings it
	void changingToALineWithAnotherEan_data()
	{
		QTest::addColumn<QByteArray>("column");
		QTest::newRow("ean") << QByteArray("ean");
		QTest::newRow("online catalogue") << QByteArray("GTIN");
	}

	void changingToALineWithAnotherEan()
	{
		QFETCH(QByteArray, column);
		const QString usual = MaterialList::configuredPath();
		const auto put_back = qScopeGuard([&usual]() {
			CableTypeList::setUsesMaterialList(false);
			MaterialList::setConfiguredPath(usual);
		});
		QFile file(m_dir.filePath(QStringLiteral("eans.csv")));
		QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
		file.write("designation;description;cores;" + column + "\n"
				   ";FLEX 110;3;4006381333931\n"
				   ";FLEX 110;3;4000000000006\n");
		file.close();
		MaterialList::setConfiguredPath(file.fileName());
		CableTypeList::setUsesMaterialList(true);

		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Cable *cable = project.newCable();
		CableProperties properties = cable->properties();
		properties.designation = QStringLiteral("W1");
		properties.supplier = QStringLiteral("typed in");
		properties.ean = QStringLiteral("4000000000006");
		cable->setProperties(properties);
		cable->setType(QStringLiteral("FLEX 110"));
		cable->setCoreCount(3);
		{
			CableCreateDialog dialog(folio, cable);
			dialog.accept();
			QCOMPARE(cable->properties().ean, QStringLiteral("4000000000006"));
			QCOMPARE(cable->properties().supplier, QStringLiteral("typed in"));
		}
		{
			CableCreateDialog dialog(folio, cable);
			QVERIFY(pickArticle(dialog, QStringLiteral("4006381333931")));
			dialog.accept();
			QCOMPARE(cable->properties().ean, QStringLiteral("4006381333931"));
			QCOMPARE(cable->properties().supplier, QString());
		}
		folio->undoStack().undo();
		QCOMPARE(cable->properties().ean, QStringLiteral("4000000000006"));
		QCOMPARE(cable->properties().supplier, QStringLiteral("typed in"));
	}

		//Two lines of one name and as many cores: the window opens on the
		//one the cable has, though its article number was typed in, and the
		//other one brings its numbers and its colours
	void changingToTheSameTypeOfAnotherMaker()
	{
		const QString usual = CableTypeList::configuredPath();
		const auto put_back = qScopeGuard([&usual]() {
			CableTypeList::setConfiguredPath(usual);
		});
		QFile file(m_dir.filePath(QStringLiteral("makers.csv")));
		QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
		file.write("designation;cores;core_colors;manufacturer;manufacturer_reference\n"
				   "FLEX 3G1;3;BN,BU,GNYE;Maker A;R1\n"
				   "FLEX 3G1;3;BK,GY,GNYE;Maker B;R2\n");
		file.close();
		CableTypeList::setConfiguredPath(file.fileName());

		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Cable *cable = project.newCable();
		CableProperties properties = cable->properties();
		properties.designation = QStringLiteral("W1");
		properties.article_number = QStringLiteral("typed in");
		properties.manufacturer = QStringLiteral("Maker B");
		properties.manufacturer_reference = QStringLiteral("R2");
		cable->setProperties(properties);
		cable->setType(QStringLiteral("FLEX 3G1"));
		cable->setCoreCount(3);
		cable->setCoreColors({QStringLiteral("BK"), QStringLiteral("GY"),
							  QStringLiteral("GNYE")});
		{
			CableCreateDialog dialog(folio, cable);
			dialog.accept();
			QCOMPARE(cable->properties().article_number, QStringLiteral("typed in"));
			QCOMPARE(cable->manufacturerReference(), QStringLiteral("R2"));
			QCOMPARE(cable->colorOfCore(0), QStringLiteral("BK"));
		}
		CableCreateDialog dialog(folio, cable);
		QVERIFY(pickArticle(dialog, QStringLiteral("R1")));
		dialog.accept();
		QCOMPARE(cable->manufacturer(), QStringLiteral("Maker A"));
		QCOMPARE(cable->manufacturerReference(), QStringLiteral("R1"));
		QCOMPARE(cable->colorOfCore(0), QStringLiteral("BN"));
		QVERIFY(cable->properties().article_number.isEmpty());
	}

		//The cross-section is that of the new type, none when the file
		//gives none
	void aCrossSectionFollowsTheType_data()
	{
		QTest::addColumn<QString>("had");
		QTest::addColumn<QString>("type");
		QTest::addColumn<QString>("has");
		QTest::newRow("the new type's") << QStringLiteral("0.5") << QStringLiteral("NYM-J 3G2,5") << QStringLiteral("2.5");
		QTest::newRow("not given") << QStringLiteral("0.5") << QStringLiteral("OLFLEX 4G1") << QString();
		QTest::newRow("had none") << QString() << QStringLiteral("NYM-J 3G2,5") << QStringLiteral("2.5");
	}

	void aCrossSectionFollowsTheType()
	{
		QFETCH(QString, had);
		QFETCH(QString, type);
		QFETCH(QString, has);
		const QString usual = CableTypeList::configuredPath();
		const auto put_back = qScopeGuard([&usual]() {CableTypeList::setConfiguredPath(usual);});
		QFile file(m_dir.filePath(QStringLiteral("sections.csv")));
		QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
		file.write("Designation;Number of cores;Core colors;Cable section\n"
				   "designation;cores;core_colors;section\n"
				   "NYM-J 3G2,5;3;;2.5\n"
				   "OLFLEX 4G1;4;;\n");
		file.close();
		CableTypeList::setConfiguredPath(file.fileName());
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		auto *cable = new Cable(&project);
		cable->setDesignation(QStringLiteral("W1"));
		cable->setType(QStringLiteral("typed in"));
		cable->setCoreCount(3);
		cable->setCrossSection(had);
		project.addCable(cable);
		CableCreateDialog dialog(folio, cable);
		QVERIFY(pick(dialog, type));
		dialog.accept();
		QCOMPARE(cable->type(), type);
		QCOMPARE(cable->crossSection(), has);

			//One undo puts the type and the cross-section back together
		folio->undoStack().undo();
		QCOMPARE(cable->type(), QStringLiteral("typed in"));
		QCOMPARE(cable->crossSection(), had);

			//The same type again keeps what was typed
		cable->setType(type);
		cable->setCrossSection(QStringLiteral("typed"));
		CableCreateDialog again(folio, cable);
		QVERIFY(pick(again, type));
		again.accept();
		QCOMPARE(cable->crossSection(), QStringLiteral("typed"));

			//A new cable of the type starts with it
		CablePartData part;
		part.uuid = QUuid::createUuid();
		CableCreateDialog created(folio, QList<CableCrossing>(), part);
		QVERIFY(pick(created, type));
		created.accept();
		QVERIFY(created.cable());
		QCOMPARE(created.cable()->crossSection(), has);
	}

	void theSameTypeAgainKeepsWhatWasTyped()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Cable *cable = project.newCable();
		cable->setDesignation(QStringLiteral("W1"));
		cable->setType(QStringLiteral("H07RN-F 3G1,5"));
		cable->setCoreCount(3);
		cable->setManufacturerReference(QStringLiteral("TYPED-BY-HAND"));

		CableCreateDialog dialog(folio, cable);
		QVERIFY(pick(dialog, QStringLiteral("H07RN-F 3G1,5")));
		dialog.accept();
		QCOMPARE(cable->manufacturer(), QString());
		QCOMPARE(cable->manufacturerReference(), QStringLiteral("TYPED-BY-HAND"));
	}

	void makerAndNumberGoAsAPair()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Cable *cable = project.newCable();
		cable->setDesignation(QStringLiteral("W1"));
		cable->setType(QStringLiteral("H07RN-F 3G1,5"));
		cable->setCoreCount(3);
		cable->setManufacturer(QStringLiteral("Lapp"));
		cable->setManufacturerReference(QStringLiteral("LAPP-0001"));

		CableCreateDialog dialog(folio, cable);
		QVERIFY(pick(dialog, QStringLiteral("OLFLEX 4G1")));
		dialog.accept();
		QCOMPARE(cable->type(), QStringLiteral("OLFLEX 4G1"));
		QCOMPARE(cable->manufacturer(), QString());
		QCOMPARE(cable->manufacturerReference(), QStringLiteral("OLF-0004"));
	}

		//The width given to a column of the type list is the width the
		//next window has, whether the window was left through Cancel
		//or through OK.
	void theWidthOfAColumnComesBack()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		CablePartData part;
		part.uuid = QUuid::createUuid();

			//Left through Cancel
		{
			CableCreateDialog dialog(folio, QList<CableCrossing>(), part);
			QTableView *table = typeTable(dialog);
			QVERIFY(table);
			table->horizontalHeader()->resizeSection(0, 222);
			dialog.reject();
		}

			//Left through OK, with the column at another width
		{
			CableCreateDialog dialog(folio, QList<CableCrossing>(), part);
			QTableView *table = typeTable(dialog);
			QVERIFY(table);
			QCOMPARE(table->horizontalHeader()->sectionSize(0), 222);
			table->horizontalHeader()->resizeSection(0, 333);
			QVERIFY(pick(dialog, QStringLiteral("NYM-J 3G2,5")));
			dialog.accept();
		}

		CableCreateDialog again(folio, QList<CableCrossing>(), part);
		QTableView *table = typeTable(again);
		QVERIFY(table);
		QCOMPARE(table->horizontalHeader()->sectionSize(0), 333);
	}

		//The window itself comes back at the size it was left at
	void theSizeOfTheWindowComesBack()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		CablePartData part;
		part.uuid = QUuid::createUuid();

		{
			CableCreateDialog dialog(folio, QList<CableCrossing>(), part);
			dialog.resize(700, 500);
			dialog.reject();
		}

		CableCreateDialog again(folio, QList<CableCrossing>(), part);
		QCOMPARE(again.size(), QSize(700, 500));
	}

		//A size saved on a bigger screen is taken down to the screen
		//the window opens on now
	void theSizeIsKeptWithinTheScreen()
	{
		CableTypeList::saveDialogSize(QSize(5000, 4000));

		QETProject project;
		Diagram *folio = project.addNewDiagram();
		CablePartData part;
		part.uuid = QUuid::createUuid();
		CableCreateDialog dialog(folio, QList<CableCrossing>(), part);

		const QSize available = QGuiApplication::primaryScreen()->availableSize();
		QVERIFY(dialog.width() <= available.width());
		QVERIFY(dialog.height() <= available.height());
	}

		//A column layout saved for another number of columns is not
		//given back: it says nothing about where the columns of this
		//file stand, and applying it would move them about.
	void aLayoutOfOtherColumnsIsLeftOut()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		CablePartData part;
		part.uuid = QUuid::createUuid();

			//The file as the tests set it up: five columns, the first
			//one widened and remembered
		{
			CableCreateDialog dialog(folio, QList<CableCrossing>(), part);
			QTableView *table = typeTable(dialog);
			QVERIFY(table);
			QCOMPARE(table->model()->columnCount(), 5);
			table->horizontalHeader()->resizeSection(0, 222);
			dialog.reject();
		}
		QVERIFY(!CableTypeList::savedHeaderState(5).isEmpty());

			//A type file of three columns gets no layout of five
		QFile file(m_dir.filePath(QStringLiteral("cables.csv")));
		QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
		file.write("Designation;Number of cores;Core colors\n"
				   "designation;cores;core_colors\n"
				   "H07RN-F 3G1,5;3;\n");
		file.close();
		QVERIFY(CableTypeList::savedHeaderState(3).isEmpty());

		CableCreateDialog dialog(folio, QList<CableCrossing>(), part);
		QTableView *table = typeTable(dialog);
		QVERIFY(table);
		QCOMPARE(table->model()->columnCount(), 3);
		QVERIFY(table->horizontalHeader()->sectionSize(0) != 222);
	}
};

QET_APP_TEST_MAIN(tst_cabletypepick)
#include "tst_cabletypepick.moc"
