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
#include "qetinformation.h"

#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

/**
	The cable type catalogue is read back the way it was written:

	 - a catalogue carrying the material file's whole shape (ten columns,
	   two header lines) reads as ten columns, its machine header line is
	   not mistaken for a cable, and the type comes out of it : this is
	   the catalogue a user already has on disk;
	 - a file the program creates itself holds the two header lines and
	   the type, core count, colours, manufacturer and part number;
	 - a file written by hand with the label line alone still gives the
	   type, so dropping the machine header never costs a column;
	   - and a line of cables is never taken for the machine header, even
	   when it happens to be written in key shaped words.
*/
class tst_cabletypelist : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

	QString write(const QString &name, const QString &content)
	{
		const QString path = m_dir.filePath(name);
		QFile file(path);
		if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
			return {};
		}
		file.write(content.toUtf8());
		file.close();
		return path;
	}

	bool load(const QString &path, CableTypeListData *data)
	{
		QString error;
		const bool ok = CableTypeList::load(path, data, &error);
		if (!ok) {
			qWarning("%s", qPrintable(error));
		}
		return ok;
	}

	private slots:
		void initTestCase()
		{
			QCoreApplication::setOrganizationName(QStringLiteral("QElectroTechTest"));
			QCoreApplication::setApplicationName(QStringLiteral("tst_cabletypelist"));
			QSettings::setDefaultFormat(QSettings::IniFormat);
			QSettings().clear();
		}

		void cleanupTestCase()
		{
			QSettings().clear();
		}
	void tenColumnCatalogueReadsBack()
	{
		const QString path = write(QStringLiteral("ten.csv"),
								   QStringLiteral(
									   "Désignation;Nombre d'âmes;Couleurs des âmes;Section du câble;Couleur du fourreau;Fabricant;Numéro de commande;Fournisseur;Description textuelle;Notes\n"
									   "designation;cores;core_colors;section;color;manufacturer;manufacturer_reference;supplier;description;notes\n"
									   "H07V-K 3G1,5;3;wh|bn|bl;1.5;PVC;Nexans;X123;Rexel;courant fort;note\n"
									   "NYM-J 3G2,5;3;wh|bn|bl;2.5;PVC;;;;;\n"));
		QVERIFY(!path.isEmpty());

		CableTypeListData data;
		QVERIFY2(load(path, &data), "the catalogue could not be read");

		//The machine header line is not one of the cables...
		QCOMPARE(data.records.size(), 2);
		//... and every column it names is read under that name, even the
		//ones this program never gave a meaning to.
		QCOMPARE(data.columns, QStringList({
					 QStringLiteral("designation"), QStringLiteral("cores"),
					 QStringLiteral("core_colors"), QStringLiteral("section"),
					 QStringLiteral("color"), QStringLiteral("manufacturer"),
					 QStringLiteral("manufacturer_reference"),
					 QStringLiteral("supplier"), QStringLiteral("description"),
					 QStringLiteral("notes")}));

		QCOMPARE(CableTypeList::designation(data.records.at(0)),
				 QStringLiteral("H07V-K 3G1,5"));
		QCOMPARE(CableTypeList::coreCount(data.records.at(0)), 3);
		QCOMPARE(CableTypeList::coreColors(data.records.at(0)),
				 QStringList({QStringLiteral("wh"), QStringLiteral("bn"),
							  QStringLiteral("bl")}));
		//A column outside the three the program uses keeps its name and
		//its data.
		QCOMPARE(data.records.at(0).value(QStringLiteral("section")),
				 QStringLiteral("1.5"));
		QCOMPARE(CableTypeList::designation(data.records.at(1)),
				 QStringLiteral("NYM-J 3G2,5"));
		//The manufacturer and the part number a picked cable takes
		//(#2002): the material file's two columns, empty when the cell is
		QCOMPARE(CableTypeList::manufacturer(data.records.at(0)), QStringLiteral("Nexans"));
		QCOMPARE(CableTypeList::manufacturerReference(data.records.at(0)), QStringLiteral("X123"));
		QCOMPARE(CableTypeList::manufacturer(data.records.at(1)), QString());
		QCOMPARE(CableTypeList::manufacturerReference(data.records.at(1)), QString());
	}

	void newFileHasManufacturerAndReference()
	{
		const QString path = m_dir.filePath(QStringLiteral("new.csv"));
		QVERIFY2(CableTypeList::createFile(path), "the file was not created");

		CableTypeListData data;
		QVERIFY(load(path, &data));
		QCOMPARE(data.columns, QStringList({
					 QStringLiteral("designation"), QStringLiteral("cores"),
					 QStringLiteral("core_colors"), QStringLiteral("manufacturer"),
					 QStringLiteral("manufacturer_reference")}));
		QVERIFY(data.records.isEmpty());
		//The label line reads the way the cable form names the type.
		QCOMPARE(CableTypeList::translatedHeader(data.columns), QStringList({
					 QStringLiteral("Designation"),
					 QStringLiteral("Number of cores"),
					 QStringLiteral("Core colors"), CableTypeList::translatedColumn(QStringLiteral("manufacturer")),
					 CableTypeList::translatedColumn(QStringLiteral("manufacturer_reference"))}));

		CableTypeRecord record;
		record.setValue(QStringLiteral("designation"),
						QStringLiteral("H07V-K 3G1,5"));
		record.setValue(QStringLiteral("cores"), QStringLiteral("3"));
		record.setValue(QStringLiteral("core_colors"),
						QStringLiteral("wh|bn|bl"));
		QVERIFY2(CableTypeList::appendRecord(path, record),
				 "the record was not appended");

		CableTypeListData read_back;
		QVERIFY(load(path, &read_back));
		QCOMPARE(read_back.columns, data.columns);
		QCOMPARE(read_back.records.size(), 1);
		QCOMPARE(CableTypeList::designation(read_back.records.first()),
				 QStringLiteral("H07V-K 3G1,5"));
		QCOMPARE(CableTypeList::coreCount(read_back.records.first()), 3);
		QCOMPARE(CableTypeList::coreColors(read_back.records.first()),
				 QStringList({QStringLiteral("wh"), QStringLiteral("bn"),
							  QStringLiteral("bl")}));
	}

	void existingFileAddsOnlyFilledColumns()
	{
		const QString path = m_dir.filePath(QStringLiteral("old.csv"));
		QFile file(path);
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write("Designation;Number of cores;Core colors;Custom\n"
				   "designation;cores;core_colors;custom\n"
				   "Type A;3;;one;extra A\nType B;4;;two;extra B\n");
		file.close();

		CableTypeListData data;
		QVERIFY(load(path, &data));
		const auto columns = data.columns;
		const auto first = data.records.first();
		auto edited = first;
		edited.setValue(QStringLiteral("manufacturer"), QStringLiteral("Maker A"));
		QVERIFY(CableTypeList::updateRecord(path, first, edited));
		QVERIFY(load(path, &data));
		QCOMPARE(data.columns, columns + QStringList{QStringLiteral("manufacturer")});
		QCOMPARE(CableTypeList::manufacturer(data.records.first()), QStringLiteral("Maker A"));
		QCOMPARE(data.records.first().extra, first.extra);
		QCOMPARE(data.records.at(1).value(QStringLiteral("custom")), QStringLiteral("two"));
		QCOMPARE(data.records.at(1).extra, QStringList{QStringLiteral("extra B")});
		QVERIFY(CableTypeList::manufacturer(data.records.at(1)).isEmpty());

		CableTypeRecord next;
		next.setValue(QStringLiteral("designation"), QStringLiteral("Type C"));
		next.setValue(QStringLiteral("manufacturer_reference"), QStringLiteral("Part C"));
		QVERIFY(CableTypeList::appendRecord(path, next));
		QVERIFY(load(path, &data));
		QCOMPARE(data.columns.count(QStringLiteral("manufacturer")), 1);
		QCOMPARE(CableTypeList::manufacturerReference(data.records.last()), QStringLiteral("Part C"));
		QCOMPARE(data.records.first().extra, first.extra);
	}

	//The folder a cable type file goes into may not exist yet: a fresh
	//profile has no documents folder, and a path typed into the settings
	//may name one which was never created. The write makes the folder
	//rather than failing with a message which says nothing about why.
	void aMissingFolderIsCreated()
	{
		const QString path = m_dir.filePath(
			QStringLiteral("not/there/yet/qet_cable_types.csv"));
		QVERIFY(!QFile::exists(path));

		QString error;
		QVERIFY2(CableTypeList::createFile(path, &error), qPrintable(error));
		QVERIFY2(QFile::exists(path), "the file was not created");

		CableTypeListData data;
		QVERIFY2(load(path, &data), "the file just created could not be read");
		QVERIFY(data.records.isEmpty());
	}

	void labelLineAloneStillGivesTheType()
	{
		const QString path = write(QStringLiteral("hand.csv"),
								   QStringLiteral(
									   "Désignation;Nombre d'âmes;Couleurs des âmes\n"
									   "H07V-K 3G1,5;3;wh|bn|bl\n"));
		QVERIFY(!path.isEmpty());

		CableTypeListData data;
		QVERIFY2(load(path, &data), "the hand written file could not be read");
		QCOMPARE(data.columns, QStringList({
					 QStringLiteral("designation"), QStringLiteral("cores"),
					 QStringLiteral("core_colors")}));
		QCOMPARE(data.records.size(), 1);
		QCOMPARE(CableTypeList::designation(data.records.first()),
				 QStringLiteral("H07V-K 3G1,5"));
		QCOMPARE(CableTypeList::coreCount(data.records.first()), 3);
	}

	void aCableIsNeverMistakenForTheHeader()
	{
		//Three cells which all look like column keys, none of which means
		//anything here : far more likely to be a cable than a header.
		const QString path = write(QStringLiteral("unknown.csv"),
								   QStringLiteral(
									   "Désignation;Nombre d'âmes;Couleurs des âmes\n"
									   "ymj;;wh\n"
									   "H07V-K 3G1,5;3;wh|bn|bl\n"));
		QVERIFY(!path.isEmpty());

		CableTypeListData data;
		QVERIFY2(load(path, &data), "the file could not be read");
		QCOMPARE(data.records.size(), 2);
		QCOMPARE(CableTypeList::designation(data.records.first()),
				 QStringLiteral("ymj"));
		QCOMPARE(CableTypeList::designation(data.records.last()),
				 QStringLiteral("H07V-K 3G1,5"));
	}

	void unifiedMaterialListRoundtrip()
	{
		const QString path = write(
			QStringLiteral("unified_materials.csv"),
			QStringLiteral(
				"Article number;Textual description;Manufacturer;Order number;Category;Unit price;Cores;Core colors\n"
				"designation;description;manufacturer;manufacturer_reference;category;unit_price;cores;core_colors\n"
				"ETN.236029;MCB 10A 1p B;Eaton;236029;Protection;8.50;;\n"
				"NYM-J 5x1.5;Installation cable;Lapp;1001;Kabel;1.95;5;bn|bk|gy|bu|gnye\n"
				"LAPP.1121346;OLFLEX 7G2.5;Lapp;;Kabel;3.20;;\n"
				"SIE.3RT2015;Contactor;Siemens;3RT2015;Relays;24.00;;\n"));
		QVERIFY(!path.isEmpty());

		// 1. Filtered load returns cable entries (by cores/core_colors OR cable category), ignoring regular parts
		CableTypeListData cables;
		QString error;
		QVERIFY2(CableTypeList::loadFromMaterialList(path, &cables, &error), qPrintable(error));
		QCOMPARE(cables.records.size(), 2);
		QCOMPARE(CableTypeList::designation(cables.records.at(0)), QStringLiteral("NYM-J 5x1.5"));
		QCOMPARE(CableTypeList::coreCount(cables.records.at(0)), 5);
		QCOMPARE(CableTypeList::manufacturer(cables.records.at(0)), QStringLiteral("Lapp"));
		QCOMPARE(CableTypeList::designation(cables.records.at(1)), QStringLiteral("LAPP.1121346"));

		// 2. Appending a new cable preserves all existing non-cable parts and uses the configured cable category
		const QString saved_cat = CableTypeList::materialListCableCategory();
		CableTypeList::setMaterialListCableCategory(QStringLiteral("Leitungen"));
		CableTypeRecord added;
		added.setValue(QStringLiteral("designation"), QStringLiteral("OLFLEX 3G1.5"));
		added.setValue(QStringLiteral("cores"), QStringLiteral("3"));
		added.setValue(QStringLiteral("core_colors"), QStringLiteral("bn|bu|gnye"));
		added.setValue(QStringLiteral("manufacturer"), QStringLiteral("Lapp"));
		QVERIFY2(CableTypeList::appendRecordToMaterialList(path, added, &error), qPrintable(error));

		MaterialListData mat;
		QVERIFY2(MaterialList::load(path, &mat, &error), qPrintable(error));
		QCOMPARE(mat.records.size(), 5);
		QCOMPARE(mat.records.at(0).value(QStringLiteral("designation")), QStringLiteral("ETN.236029"));
		QCOMPARE(mat.records.at(3).value(QStringLiteral("designation")), QStringLiteral("SIE.3RT2015"));
		QCOMPARE(mat.records.at(4).value(QStringLiteral("designation")), QStringLiteral("OLFLEX 3G1.5"));
		QCOMPARE(mat.records.at(4).value(QStringLiteral("category")), QStringLiteral("Leitungen"));

		// Custom configured category is also recognized by isCableRecord() even with empty cores
		CableTypeRecord custom_cat_only;
		custom_cat_only.setValue(QStringLiteral("category"), QStringLiteral("Leitungen"));
		QVERIFY(CableTypeList::isCableRecord(custom_cat_only));
		CableTypeList::setMaterialListCableCategory(saved_cat);

		// 3. Updating a cable preserves its non-cable columns (unit_price, category) and other parts
		QVERIFY2(CableTypeList::loadFromMaterialList(path, &cables, &error), qPrintable(error));
		QCOMPARE(cables.records.size(), 3);
		const CableTypeRecord before = cables.records.first();
		CableTypeRecord after = before;
		after.setValue(QStringLiteral("cores"), QStringLiteral("7"));
		after.setValue(QStringLiteral("manufacturer"), QStringLiteral("Helukabel"));
		QVERIFY2(CableTypeList::updateRecordInMaterialList(path, before, after, &error), qPrintable(error));

		QVERIFY2(MaterialList::load(path, &mat, &error), qPrintable(error));
		QCOMPARE(mat.records.size(), 5);
		QCOMPARE(mat.records.at(1).value(QStringLiteral("cores")), QStringLiteral("7"));
		QCOMPARE(mat.records.at(1).value(QStringLiteral("manufacturer")), QStringLiteral("Helukabel"));
		QCOMPARE(mat.records.at(1).value(QStringLiteral("unit_price")), QStringLiteral("1.95"));
		QCOMPARE(mat.records.at(1).value(QStringLiteral("category")), QStringLiteral("Kabel"));
		QCOMPARE(mat.records.at(0).value(QStringLiteral("designation")), QStringLiteral("ETN.236029"));
	}

	void importCableTypesIntoMaterialList()
	{
		QCOMPARE(CableTypeList::translatedColumn(QStringLiteral("description")),
				 QETInformation::translatedInfoKey(QStringLiteral("description")));
		QCOMPARE(CableTypeList::translatedColumn(QStringLiteral("designation")),
				 QStringLiteral("Designation"));

		CableTypeRecord rec;
		rec.setValue(QStringLiteral("designation"), QStringLiteral("LAPP.1121346"));
		QCOMPARE(CableTypeList::typeName(rec, true), QStringLiteral("LAPP.1121346"));
		rec.setValue(QStringLiteral("description"), QStringLiteral("OLFLEX 110 CY 7G2,5"));
		QCOMPARE(CableTypeList::typeName(rec, true), QStringLiteral("OLFLEX 110 CY 7G2,5"));
		QCOMPARE(CableTypeList::typeName(rec, false), QStringLiteral("LAPP.1121346"));

			//By its part number with the setting, when it has one
		rec.setValue(QStringLiteral("manufacturer_reference"), QStringLiteral("1121346"));
		QCOMPARE(CableTypeList::typeName(rec, true), QStringLiteral("OLFLEX 110 CY 7G2,5"));
		CableTypeList::setTypeIsPartNumber(true);
		const auto part_name = CableTypeList::typeName(rec, true);
		const auto own_file = CableTypeList::typeName(rec, false);
		rec.setValue(QStringLiteral("manufacturer_reference"), QString());
		const auto no_part = CableTypeList::typeName(rec, true);
		CableTypeList::setTypeIsPartNumber(false);
		QCOMPARE(part_name, QStringLiteral("1121346"));
		QCOMPARE(own_file, QStringLiteral("LAPP.1121346"));
		QCOMPARE(no_part, QStringLiteral("OLFLEX 110 CY 7G2,5"));

		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString cable_path = dir.filePath(QStringLiteral("cables.csv"));
		const QString material_path = dir.filePath(QStringLiteral("materials.csv"));

		CableTypeListData cable_data;
		cable_data.columns = {
			QStringLiteral("designation"),
			QStringLiteral("cores"),
			QStringLiteral("core_colors"),
			QStringLiteral("manufacturer"),
			QStringLiteral("manufacturer_reference")
		};
		CableTypeRecord c1;
		c1.setValue(QStringLiteral("designation"), QStringLiteral("NYY-J 3x1,5"));
		c1.setValue(QStringLiteral("cores"), QStringLiteral("3"));
		c1.setValue(QStringLiteral("core_colors"), QStringLiteral("BN|BU|GNYE"));
		c1.setValue(QStringLiteral("manufacturer"), QStringLiteral("Lapp"));
		c1.setValue(QStringLiteral("manufacturer_reference"), QStringLiteral("15500013"));
		cable_data.records.append(c1);

		CableTypeRecord c2;
		c2.setValue(QStringLiteral("designation"), QStringLiteral("H07V-K 1x1,5"));
		c2.setValue(QStringLiteral("cores"), QStringLiteral("1"));
		c2.setValue(QStringLiteral("core_colors"), QStringLiteral("BK"));
		cable_data.records.append(c2);

		QString error;
		QVERIFY2(CableTypeList::writeFile(cable_path, cable_data, &error), qPrintable(error));

		MaterialListData mat;
		mat.columns = MaterialList::defaultColumns();
		MaterialRecord existing_cable;
		existing_cable.setValue(QStringLiteral("designation"), QStringLiteral("LAPP.1121346"));
		existing_cable.setValue(QStringLiteral("category"), QStringLiteral("Kabel"));
		mat.records.append(existing_cable);
		QVERIFY2(MaterialList::writeFile(material_path, mat, &error), qPrintable(error));

		int imported = -1;
		int skipped = -1;
		QVERIFY2(CableTypeList::importIntoMaterialList(
					 cable_path, material_path, &imported, &skipped, &error, QStringLiteral("Kabel")),
				 qPrintable(error));
		QCOMPARE(imported, 2);
		QCOMPARE(skipped, 0);

		QVERIFY2(MaterialList::load(material_path, &mat, &error), qPrintable(error));
		QCOMPARE(mat.records.size(), 3);
		QCOMPARE(mat.records.at(1).value(QStringLiteral("description")), QStringLiteral("NYY-J 3x1,5"));
		QCOMPARE(mat.records.at(1).value(QStringLiteral("designation")), QString());
		QCOMPARE(mat.records.at(1).value(QStringLiteral("cores")), QStringLiteral("3"));
		QCOMPARE(mat.records.at(1).value(QStringLiteral("manufacturer_reference")), QStringLiteral("15500013"));
		QCOMPARE(mat.records.at(1).value(QStringLiteral("category")), QStringLiteral("Kabel"));
		QCOMPARE(mat.records.at(2).value(QStringLiteral("description")), QStringLiteral("H07V-K 1x1,5"));
		QCOMPARE(mat.records.at(2).value(QStringLiteral("category")), QStringLiteral("Kabel"));

		// Re-importing the same file skips all entries as duplicates.
		QVERIFY2(CableTypeList::importIntoMaterialList(
					 cable_path, material_path, &imported, &skipped, &error, QStringLiteral("Kabel")),
				 qPrintable(error));
		QCOMPARE(imported, 0);
		QCOMPARE(skipped, 2);
		QVERIFY2(MaterialList::load(material_path, &mat, &error), qPrintable(error));
		QCOMPARE(mat.records.size(), 3);

		// Unified load reads description as the first column and exposes all 3 cables.
		CableTypeListData unified;
		QVERIFY2(CableTypeList::loadFromMaterialList(material_path, &unified, &error), qPrintable(error));
		QCOMPARE(unified.columns.first(), QStringLiteral("description"));
		QCOMPARE(unified.records.size(), 3);
	}
};

QTEST_GUILESS_MAIN(tst_cabletypelist)
#include "tst_cabletypelist.moc"
