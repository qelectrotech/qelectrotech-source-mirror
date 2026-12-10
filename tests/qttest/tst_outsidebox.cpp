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
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "autoNum/assignvariables.h"
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "qetapptest.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/structureboxitem.h"
#include "qetinformation.h"
#include "qetproject.h"
#include "qetresult.h"
#include "titleblockproperties.h"
#include "ui/elementinfowidget.h"
#include "ui/multielementinfowidget.h"

#include <QCheckBox>
#include <QDomDocument>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUndoCommand>
#include <QUuid>
#include <QtTest>

/**
	IEC 61082-1, 7.1.6.5: a symbol drawn inside a structure box that it does
	not belong to has its designation drawn with ">" in front. A tick in the
	symbol's properties, "Not part of the box around it" (the information
	outside_box), says so: the boxes give it nothing, and its designation
	shows ">". Off unless ticked, so every existing symbol is as before.
*/
class tst_outsidebox : public QObject
{
	Q_OBJECT

	Element *symbol(Diagram *diagram)
	{
		auto *collection = diagram->project()->embeddedElementCollection();
		if (!collection->exist(QStringLiteral("import/simple.elmt")))
		{
			QDomDocument definition;
			definition.setContent(QString(R"(<definition type="element" link_type="simple" uuid="%1" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Test symbol</name></names>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" uuid="%2"/><terminal x="0" y="20" orientation="s" uuid="%3"/>
</description></definition>)")
				.arg(QUuid::createUuid().toString(),
					 QUuid::createUuid().toString(),
					 QUuid::createUuid().toString()));
			if (!collection->addElementDefinition(
					QStringLiteral("import"), QStringLiteral("simple"),
					definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/simple.elmt"),
							 diagram->project()),
			nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		return element;
	}

		//A folio =FACTORY+CP1 with a box +FIELD -A1 from 0,0 to 400,400,
		//and a symbol S5 in the middle of the box
	struct Scene
	{
		QETProject project;
		Diagram *diagram = nullptr;
		Element *element = nullptr;
	};

	void draw(Scene &scene)
	{
		scene.diagram = scene.project.addNewDiagram();
		TitleBlockProperties tb = scene.diagram->border_and_titleblock.exportTitleBlock();
		tb.plant = QStringLiteral("FACTORY");
		tb.locmach = QStringLiteral("CP1");
		scene.diagram->border_and_titleblock.importTitleBlock(tb);
		auto *b = new StructureBoxItem(QPointF(0, 0), QPointF(400, 400));
		b->setLocation(QStringLiteral("FIELD"));
		b->setPrefix(QStringLiteral("A1"));
		scene.diagram->addItem(b);
		scene.element = symbol(scene.diagram);
		QVERIFY(scene.element);
		scene.element->setPos(200, 200);
		setInfo(scene.element, QETInformation::ELMT_LABEL, QStringLiteral("S5"));
	}

	static void setInfo(Element *element, const QString &key, const QString &value)
	{
		DiagramContext info = element->elementInformations();
		info.addValue(key, value);
		element->setElementInformations(info);
	}

	static void tick(Element *element)
	{
		setInfo(element, QETInformation::ELMT_OUTSIDE_BOX, QStringLiteral("true"));
	}

	static QString text(const QString &formula, Element *element)
	{
		return autonum::AssignVariables::replaceVariable(
					formula, element->elementInformations(), element);
	}

	static QStringList devicesRow(Scene &scene)
	{
		scene.project.dataBase()->updateDB();
		QString error;
		QSqlQuery query = scene.project.dataBase()->newQuery(QStringLiteral(
			"SELECT plant, location, structure_id FROM qet_devices WHERE device_uuid = '%1'")
				.arg(scene.element->uuid().toString()), &error);
		if (!error.isEmpty() || !query.next())
			return {error.isEmpty() ? QStringLiteral("no row") : error};
		return {query.value(0).toString(), query.value(1).toString(),
				query.value(2).toString()};
	}

private slots:

	void notTickedTakesTheBoxAsBefore()
	{
		Scene scene;
		draw(scene);
		QVERIFY(!scene.element->outsideBox());
		QCOMPARE(StructureBoxItem::enclosing(scene.element).size(), 1);
		QCOMPARE(text(QStringLiteral("%{structure_id_full}"), scene.element),
				 QStringLiteral("=FACTORY+FIELD-A1-S5"));
		QCOMPARE(text(QStringLiteral("%{structure_id}"), scene.element),
				 QStringLiteral("-S5"));
		QCOMPARE(devicesRow(scene),
				 QStringList({"FACTORY", "FIELD", "=FACTORY+FIELD-A1-S5"}));
		QVERIFY2(!scene.element->elementInformations().contains(QETInformation::ELMT_OUTSIDE_BOX),
				 "Nothing is written for a symbol nobody ticked");
	}

	void tickedTakesNothingFromTheBox()
	{
		Scene scene;
		draw(scene);
		tick(scene.element);
		QVERIFY(scene.element->outsideBox());
		QVERIFY(StructureBoxItem::enclosing(scene.element).isEmpty());
		QVERIFY(StructureBoxItem::enclosing(
					scene.element, StructureBoxItem::boxesOf(scene.diagram)).isEmpty());
		const StructureBoxItem::Place place = StructureBoxItem::placeOf(scene.element);
		QCOMPARE(place.plant, QStringLiteral("FACTORY"));
		QCOMPARE(place.location, QStringLiteral("CP1"));
		QVERIFY(place.product.isEmpty());
	}

	void tickedShowsTheMarkInItsDesignation()
	{
		Scene scene;
		draw(scene);
		tick(scene.element);
		QCOMPARE(text(QStringLiteral("%{structure_id_full}"), scene.element),
				 QStringLiteral(">=FACTORY+CP1-S5"));
			//The folio's =plant and +location go without saying: only the
			//label is left, with the mark that the box is not its own
		QCOMPARE(text(QStringLiteral("%{structure_id}"), scene.element),
				 QStringLiteral(">-S5"));
			//Its own location is kept, and the box still gives none
		setInfo(scene.element, QETInformation::ELMT_LOCATION, QStringLiteral("L9"));
		QCOMPARE(text(QStringLiteral("%{structure_id_full}"), scene.element),
				 QStringLiteral(">=FACTORY+L9-S5"));
		QCOMPARE(text(QStringLiteral("%{structure_id}"), scene.element),
				 QStringLiteral(">+L9-S5"));
			//%{label} stays the label
		QCOMPARE(text(QStringLiteral("%{label}"), scene.element), QStringLiteral("S5"));
	}

	void theLabelFieldShowsTheMarkInEveryDisplay()
	{
		using Display = QETProject::DesignationDisplay;
		Scene scene;
		draw(scene);
		const QString label = QStringLiteral("S5");

		scene.project.setDesignationDisplay(Display::Label);
		QCOMPARE(scene.element->designationForDisplay(label), label);
		tick(scene.element);
		QCOMPARE(scene.element->designationForDisplay(label), QStringLiteral(">S5"));
		QCOMPARE(scene.element->infoForDisplay(QETInformation::ELMT_LABEL),
				 QStringLiteral(">S5"));

		scene.project.setDesignationDisplay(Display::Full);
		QCOMPARE(scene.element->designationForDisplay(label),
				 QStringLiteral(">=FACTORY+CP1-S5"));

		scene.project.setDesignationDisplay(Display::Short);
		QCOMPARE(scene.element->designationForDisplay(label), QStringLiteral(">-S5"));
	}

	void aMarkTypedByHandIsNotDoubled()
	{
		Scene scene;
		draw(scene);
		tick(scene.element);
		scene.project.setDesignationDisplay(QETProject::DesignationDisplay::Label);
		QCOMPARE(scene.element->designationForDisplay(QStringLiteral(">S5")),
				 QStringLiteral(">S5"));
		QCOMPARE(autonum::AssignVariables::outsideBoxMark(QStringLiteral(">-S5"), true),
				 QStringLiteral(">-S5"));
		QCOMPARE(autonum::AssignVariables::outsideBoxMark(QString(), true), QString());
		QCOMPARE(autonum::AssignVariables::outsideBoxMark(QStringLiteral("-S5"), false),
				 QStringLiteral("-S5"));
	}

	void aMarkTypedByHandIsNotDoubledInTheLongForms()
	{
		using Display = QETProject::DesignationDisplay;
		Scene scene;
		draw(scene);
		tick(scene.element);
		setInfo(scene.element, QETInformation::ELMT_LABEL, QStringLiteral(">S5"));
		scene.project.setDesignationDisplay(Display::Full);
		QCOMPARE(scene.element->designationForDisplay(QStringLiteral(">S5")),
				 QStringLiteral(">=FACTORY+CP1-S5"));
		scene.project.setDesignationDisplay(Display::Short);
		QCOMPARE(scene.element->designationForDisplay(QStringLiteral(">S5")),
				 QStringLiteral(">-S5"));
		QCOMPARE(text(QStringLiteral("%{structure_id_full}"), scene.element),
				 QStringLiteral(">=FACTORY+CP1-S5"));
		QCOMPARE(text(QStringLiteral("%{structure_id}"), scene.element),
				 QStringLiteral(">-S5"));
	}

	void aContactShowsItsCoilsMark()
	{
			//The coil K1 and its contact: the contact draws the coil's
			//name, so the coil's tick decides, in its name field as in
			//%{structure_id}
		QETProject project(QFINDTESTDATA("fixtures/coil_contact_wired.qet"));
		project.loadFolios();
		Element *coil = nullptr, *contact = nullptr;
		for (QGraphicsItem *item : project.folios().first()->items())
			if (auto *e = dynamic_cast<Element *>(item))
				(e->linkType() == Element::Master ? coil : contact) = e;
		QVERIFY(coil && contact);
		project.setDesignationDisplay(QETProject::DesignationDisplay::Label);
		QCOMPARE(coil->designationForDisplay(QStringLiteral("K1"), contact), QStringLiteral("K1"));
		tick(coil);
		QCOMPARE(coil->designationForDisplay(QStringLiteral("K1"), contact), QStringLiteral(">K1"));
		QCOMPARE(coil->infoForDisplay(QETInformation::ELMT_LABEL, contact), QStringLiteral(">K1"));
	}

	void theListsReadTheFlagAsTheDrawingDoes()
	{
		Scene scene;
		draw(scene);
			//Spaces, a tab or a line break around it, as QString::trimmed()
		setInfo(scene.element, QETInformation::ELMT_OUTSIDE_BOX, QStringLiteral("\ttrue\n"));
		QVERIFY(scene.element->outsideBox());
		QCOMPARE(devicesRow(scene), QStringList({"FACTORY", "CP1", "=FACTORY+CP1-S5"}));
	}

	void aFolioReportOffersNoTick()
	{
		QETProject project(QFINDTESTDATA("fixtures/linked_reports.qet"));
		project.loadFolios();
		Element *report = nullptr;
		for (Diagram *folio : project.folios())
			for (QGraphicsItem *item : folio->items())
				if (auto *e = dynamic_cast<Element *>(item); e && (e->linkType() & Element::AllReport))
					report = e;
		QVERIFY(report);
		ElementInfoWidget one(report);
		auto *check = one.findChild<QCheckBox *>(QStringLiteral("m_outside_box_cb"));
		QVERIFY(check);
		QVERIFY(check->isHidden());
	}

	void theListsLeaveTheBoxOutWithoutTheMark()
	{
		Scene scene;
		draw(scene);
		tick(scene.element);
			//Filed under its folio, not the box; the mark is for the
			//drawing, a list gives the whole designation anyway
		QCOMPARE(devicesRow(scene),
				 QStringList({"FACTORY", "CP1", "=FACTORY+CP1-S5"}));
			//Unticked, the box is its own again
		setInfo(scene.element, QETInformation::ELMT_OUTSIDE_BOX, QStringLiteral("false"));
		QCOMPARE(devicesRow(scene),
				 QStringList({"FACTORY", "FIELD", "=FACTORY+FIELD-A1-S5"}));
	}

	void theTickIsKeptBySaveAndReload()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("outside.qet"));
		QUuid uuid;
		{
			Scene scene;
			draw(scene);
			tick(scene.element);
			uuid = scene.element->uuid();
			scene.project.setFilePath(path);
			QVERIFY(scene.project.write().isOk());
		}
		QETProject reread(path);
		QCOMPARE(reread.state(), QETProject::Ok);
		reread.loadFolios();
		Element *element = nullptr;
		for (Diagram *diagram : reread.folios())
			for (QGraphicsItem *item : diagram->items())
				if (auto *e = dynamic_cast<Element *>(item); e && e->uuid() == uuid)
					element = e;
		QVERIFY(element);
		QVERIFY(element->outsideBox());
		QCOMPARE(autonum::AssignVariables::replaceVariable(
					 QStringLiteral("%{structure_id_full}"), element->elementInformations(), element),
				 QStringLiteral(">=FACTORY+CP1-S5"));
	}

	void thePropertiesTickWritesOnlyWhenTicked()
	{
		Scene scene;
		draw(scene);
		ElementInfoWidget one(scene.element);
		auto *check = one.findChild<QCheckBox *>(QStringLiteral("m_outside_box_cb"));
		QVERIFY2(check, "The properties offer the tick");
		QVERIFY(!check->isHidden());
		QVERIFY(!check->isChecked());

		check->setChecked(true);
		QUndoCommand *on = one.associatedUndo();
		QVERIFY(on);
		on->redo();
		QVERIFY(scene.element->outsideBox());
		QCOMPARE(scene.element->elementInformations()
				 .value(QETInformation::ELMT_OUTSIDE_BOX).toString(), QStringLiteral("true"));
		delete on;

		one.updateUi();
		QVERIFY(check->isChecked());
		check->setChecked(false);
		QUndoCommand *off = one.associatedUndo();
		QVERIFY(off);
		off->redo();
		QVERIFY(!scene.element->outsideBox());
		QVERIFY2(!scene.element->elementInformations().contains(QETInformation::ELMT_OUTSIDE_BOX),
				 "Unticked, nothing is left in the file");
		delete off;
	}

	void theTickIsNoCustomProperty()
	{
		QVERIFY(QETInformation::elementCustomInfoKeys({QETInformation::ELMT_OUTSIDE_BOX}).isEmpty());
	}

	void severalSymbolsCanBeTickedAtOnce()
	{
		Scene scene;
		draw(scene);
		Element *other = symbol(scene.diagram);
		QVERIFY(other);
		other->setPos(100, 100);
		MultiElementInfoWidget many({scene.element, other});
		QCheckBox *check = nullptr;
		for (QCheckBox *box : many.findChildren<QCheckBox *>())
			if (box->text() == QObject::tr("Not part of the box around it"))
				check = box;
		QVERIFY2(check, "The properties of several symbols offer the tick");
		check->click();
		QUndoCommand *cmd = many.associatedUndo();
		QVERIFY(cmd);
		cmd->redo();
		QVERIFY(scene.element->outsideBox());
		QVERIFY(other->outsideBox());
		delete cmd;
	}
};

QET_APP_TEST_MAIN(tst_outsidebox)
#include "tst_outsidebox.moc"
