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
#include "qetapptest.h"
#include "autoNum/assignvariables.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "diagram.h"
#include "ElementsCollection/elementslocation.h"
#include "factory/elementfactory.h"
#include "properties/reportproperties.h"
#include "properties/xrefproperties.h"
#include "qetgraphicsitem/crossrefitem.h"
#include "qetgraphicsitem/element.h"
#include "qetproject.h"
#include "ui/xrefdisplaydialog.h"
#include "ui/xrefpropertieswidget.h"
#include "ui/configpage/configpages.h"
#include "ui/configpage/projectconfigpages.h"
#include "ui/projectpropertiesdialog.h"

#include <QComboBox>
#include <QDomDocument>
#include <QRadioButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>

/**
	%sf and %sF are %f and %F, left out when the place they name is on the
	folio the text is drawn on, so a cross reference can be written as
	IEC 61082-1 (5.8) asks: "/3.B2", and "/.B2" on the same sheet.
	Choosing the IEC drawing standard in the project properties gives
	those labels to the cross references and folio reports that still
	have the ones QElectroTech has always given; nothing else changes.
*/
class tst_xrefsamefolio : public QObject
{
	Q_OBJECT

	static QString label(const QString &formula, bool same_folio)
	{
		autonum::FormulaContext c;
		c.folio = QStringLiteral("=A1/3");
		c.folio_index = 2;
		c.folio_total = 5;
		c.same_folio = same_folio;
		autonum::sequentialNumbers seq;
		return autonum::AssignVariables::formulaToLabel(formula, seq, c);
	}

	static QString define(QETProject &project, const QString &name, const QString &link_type)
	{
		const QString kinds = link_type == QLatin1String("slave")
				? QStringLiteral("<kindInformations><kindInformation name=\"type\">simple</kindInformation>"
								 "<kindInformation name=\"state\">NO</kindInformation></kindInformations>")
				: QStringLiteral("<kindInformations><kindInformation name=\"type\">coil</kindInformation></kindInformations>");
		QDomDocument document;
		document.setContent(QStringLiteral(
			"<definition type=\"element\" link_type=\"%1\" width=\"20\" height=\"20\" hotspot_x=\"10\" hotspot_y=\"10\">"
			"<uuid uuid=\"%2\"/><names><name lang=\"en\">%3</name></names>%4"
			"<description><line x1=\"0\" y1=\"-10\" x2=\"0\" y2=\"10\"/>"
			"<terminal x=\"0\" y=\"-10\" orientation=\"n\"/><terminal x=\"0\" y=\"10\" orientation=\"s\"/>"
			"</description></definition>")
				.arg(link_type, QUuid::createUuid().toString(), name, kinds));
		project.embeddedElementCollection()->addElementDefinition(
					QStringLiteral("import"), name, document.documentElement());
		return QStringLiteral("embed://import/") + name + QStringLiteral(".elmt");
	}

	static Element *place(Diagram *folio, const QString &location, QPointF pos)
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
					ElementsLocation(location, folio->project()), nullptr, &state);
		if (state || !element) return nullptr;
		folio->addItem(element);
		element->setPos(pos);
		return element;
	}

	static CrossRefItem *crossRefOf(Element *master)
	{
		for (QGraphicsItem *child : master->childItems())
			if (auto *xref = qgraphicsitem_cast<CrossRefItem *>(child))
				return xref;
		return nullptr;
	}

private slots:
	void initTestCase() {QETProject::setBackupEnabled(false);}

	void folioIsLeftOutOnTheSameFolio()
	{
		QCOMPARE(label(QStringLiteral("/%sf.B2"), false), QStringLiteral("/3.B2"));
		QCOMPARE(label(QStringLiteral("/%sf.B2"), true), QStringLiteral("/.B2"));
		QCOMPARE(label(QStringLiteral("/%sF.B2"), false), QStringLiteral("/=A1/3.B2"));
		QCOMPARE(label(QStringLiteral("/%sF.B2"), true), QStringLiteral("/.B2"));
	}

	void plainFolioVariablesDoNotChange()
	{
			//%f and %F are given on the same folio as always
		QCOMPARE(label(QStringLiteral("%f-%F"), true), QStringLiteral("3-=A1/3"));
		QCOMPARE(label(QStringLiteral("%f-%F"), false), QStringLiteral("3-=A1/3"));
	}

	void folioLabelFormulaIsWorkedOut()
	{
		autonum::FormulaContext c;
		c.folio = QStringLiteral("%id/%total");
		c.folio_index = 1;
		c.folio_total = 4;
		autonum::sequentialNumbers seq;
		QCOMPARE(autonum::AssignVariables::formulaToLabel(QStringLiteral("/%sF"), seq, c),
				 QStringLiteral("/2/4"));
	}

	void watchersSeeThePlainVariables()
	{
		QCOMPARE(autonum::AssignVariables::withPlainFolio(QStringLiteral("/%sf.%l%c %sF")),
				 QStringLiteral("/%f.%l%c %F"));
	}

	void contactsOfACoilOnTwoFolios()
	{
		QETProject project;
		Diagram *first = project.addNewDiagram();
		Diagram *second = project.addNewDiagram();
		QHash<QString, XRefProperties> xrefs = project.defaultXRefProperties();
		XRefProperties coil_xref = xrefs.value(QStringLiteral("coil"));
		coil_xref.setMasterLabel(XRefProperties::iecMasterLabel());
			//The contact comb under the coil, which lists the contacts
		coil_xref.setSnapTo(XRefProperties::Bottom);
		xrefs.insert(QStringLiteral("coil"), coil_xref);
		project.setDefaultXRefProperties(xrefs);

		const QString coil_location = define(project, QStringLiteral("coil"), QStringLiteral("master"));
		const QString contact_location = define(project, QStringLiteral("contact"), QStringLiteral("slave"));
		Element *coil = place(first, coil_location, QPointF(100, 100));
		Element *here = place(first, contact_location, QPointF(300, 100));
		Element *there = place(second, contact_location, QPointF(300, 100));
		QVERIFY(coil && here && there);
		coil->linkToElement(here);
		coil->linkToElement(there);

		CrossRefItem *xref = crossRefOf(coil);
		QVERIFY(xref);
		const QString cell = first->convertPosition(here->scenePos()).toString();
		const QString cell_there = second->convertPosition(there->scenePos()).toString();
		QCOMPARE(xref->elementPositionText(here), QStringLiteral("/.") + cell);
		QCOMPARE(xref->elementPositionText(there), QStringLiteral("/2.") + cell_there);
	}

		// Issue #2312: the names 4.11, 4.12 and 4.14 of a changeover contact
		// were cut at the width of "14"; the item now makes room for them
	void longTerminalNamesOfAChangeoverContact()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QHash<QString, XRefProperties> xrefs = project.defaultXRefProperties();
		XRefProperties coil_xref = xrefs.value(QStringLiteral("coil"));
		coil_xref.setDisplayHas(XRefProperties::Contacts);
		coil_xref.setShowTerminalName(true);
			//Under the coil: it has no label text to hang the item on
		coil_xref.setSnapTo(XRefProperties::Bottom);
		xrefs.insert(QStringLiteral("coil"), coil_xref);
		project.setDefaultXRefProperties(xrefs);
		const QString coil_location = define(project, QStringLiteral("coil"), QStringLiteral("master"));

		auto leftRoomWith = [&](const QString &prefix, qreal y) -> qreal {
			const QString name = QStringLiteral("changeover") + prefix;
			QDomDocument document;
			document.setContent(QStringLiteral(
				"<definition type=\"element\" link_type=\"slave\" width=\"20\" height=\"20\" hotspot_x=\"10\" hotspot_y=\"10\">"
				"<uuid uuid=\"%1\"/><names><name lang=\"en\">changeover</name></names>"
				"<kindInformations><kindInformation name=\"type\">simple</kindInformation>"
				"<kindInformation name=\"state\">SW</kindInformation>"
				"<kindInformation name=\"number\">1</kindInformation></kindInformations>"
				"<description><line x1=\"0\" y1=\"-10\" x2=\"0\" y2=\"10\"/>"
				"<terminal name=\"%2\" x=\"-5\" y=\"-10\" orientation=\"n\"/>"
				"<terminal name=\"%3\" x=\"5\" y=\"-10\" orientation=\"n\"/>"
				"<terminal name=\"%4\" x=\"0\" y=\"10\" orientation=\"s\"/>"
				"</description></definition>")
					.arg(QUuid::createUuid().toString(), prefix + QStringLiteral("12"),
						 prefix + QStringLiteral("14"), prefix + QStringLiteral("11")));
			project.embeddedElementCollection()->addElementDefinition(
						QStringLiteral("import"), name, document.documentElement());
			Element *coil = place(folio, coil_location, QPointF(100, y));
			Element *contact = place(folio, QStringLiteral("embed://import/") + name + QStringLiteral(".elmt"),
									 QPointF(300, y));
			if (!coil || !contact) return -1;
			coil->linkToElement(contact);
			CrossRefItem *xref = crossRefOf(coil);
				//The left edge: the position text is on the right
			return xref ? -xref->boundingRect().left() : -1;
		};
		const qreal short_names = leftRoomWith(QString(), 100);
		const qreal long_names = leftRoomWith(QStringLiteral("1234."), 300);
		QVERIFY(short_names >= 0);
		QVERIFY2(long_names > short_names + 5,
				 qPrintable(QStringLiteral("%1 then %2").arg(short_names).arg(long_names)));
	}

		// "Draw nothing" for coils: the item is there and takes no room, the
		// links stay, and a coil with a display of its own still shows it
	void aKindOfDeviceCanDrawNothing()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		auto draw = [&project](XRefProperties::DisplayHas display) {
			QHash<QString, XRefProperties> xrefs = project.defaultXRefProperties();
			XRefProperties coil_xref = xrefs.value(QStringLiteral("coil"));
			coil_xref.setDisplayHas(display);
			coil_xref.setSnapTo(XRefProperties::Bottom);
			xrefs.insert(QStringLiteral("coil"), coil_xref);
			project.setDefaultXRefProperties(xrefs);
		};
		draw(XRefProperties::Cross);
		Element *coil = place(folio, define(project, QStringLiteral("coil"), QStringLiteral("master")), QPointF(100, 100));
		Element *contact = place(folio, define(project, QStringLiteral("contact"), QStringLiteral("slave")), QPointF(300, 100));
		QVERIFY(coil && contact);
		coil->linkToElement(contact);
		CrossRefItem *xref = crossRefOf(coil);
		QVERIFY(xref && !xref->boundingRect().isEmpty());
		QVERIFY(!xref->hoveredContactsMap().isEmpty());

		draw(XRefProperties::Nothing);
		xref = crossRefOf(coil);
		QVERIFY(!xref || xref->boundingRect().isEmpty());
			//Nor a contact to click on, on the folio or in a PDF
		QVERIFY(!xref || xref->hoveredContactsMap().isEmpty());
		QCOMPARE(coil->linkedElements().size(), 1);

			//Back again, and from there to nothing and the contacts
		for (const auto display : {XRefProperties::Cross, XRefProperties::Contacts}) {
			draw(display);
			xref = crossRefOf(coil);
			QVERIFY(xref && !xref->boundingRect().isEmpty());
			draw(XRefProperties::Nothing);
			xref = crossRefOf(coil);
			QVERIFY(!xref || xref->boundingRect().isEmpty());
		}

		ElementData data = coil->elementData();
		data.m_xref_display.enabled = true;
		data.m_xref_display.contacts = true;
		data.m_xref_display.position = ElementData::XRefDisplay::Footer;
		coil->setElementData(data);
		xref = crossRefOf(coil);
		QVERIFY(xref && !xref->boundingRect().isEmpty());
	}

		// A PLC always draws its table: it is not offered to draw nothing
	void aPlcIsNotOfferedToDrawNothing()
	{
		QHash<QString, XRefProperties> xrefs;
		for (const QString &type : {QStringLiteral("coil"), QStringLiteral("plc")})
			xrefs.insert(type, XRefProperties());
		XRefPropertiesWidget widget(xrefs);
		auto *types = widget.findChild<QComboBox *>(QStringLiteral("m_type_cb"));
		auto *nothing = widget.findChild<QRadioButton *>(QStringLiteral("m_display_has_nothing_rb"));
		QVERIFY(types && nothing);
		for (const QString &type : {QStringLiteral("coil"), QStringLiteral("plc")}) {
			const int row = types->findData(type);
			QVERIFY(row >= 0);
			types->setCurrentIndex(row);
			QCOMPARE(nothing->isHidden(), type == QLatin1String("plc"));
		}
	}

		// The coil's own display window: OK without a change leaves it to the
		// project, which draws nothing
	void okInTheDisplayWindowDrawsNothing()
	{
		const ElementData::XRefDisplay own;
		XRefDisplayDialog dialog(own, QPointF(), nullptr, true);
		QVERIFY(dialog.display() == own);
		auto *appearance = dialog.findChildren<QComboBox *>().value(0);
		QVERIFY(appearance);
		QCOMPARE(appearance->count(), 3);
		appearance->setCurrentIndex(0);
		QVERIFY(dialog.display().enabled);
		QVERIFY(!dialog.display().contacts);

			//Not offered where the project draws something
		XRefDisplayDialog other(own, QPointF());
		QCOMPARE(other.findChildren<QComboBox *>().value(0)->count(), 2);
		QVERIFY(other.display().enabled);
	}

	void drawNothingIsSaved()
	{
		for (const auto display : {XRefProperties::Cross, XRefProperties::Contacts, XRefProperties::Nothing}) {
			XRefProperties before;
			before.setDisplayHas(display);
			QDomDocument document;
			XRefProperties after;
			QVERIFY(after.fromXml(before.toXml(document)));
			QCOMPARE(after.displayHas(), display);

			QTemporaryDir dir;
			QSettings settings(dir.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
			before.toSettings(settings, QStringLiteral("xref"));
			XRefProperties loaded;
			loaded.fromSettings(settings, QStringLiteral("xref"));
			QCOMPARE(loaded.displayHas(), display);
		}
	}

	void presetsOnlyReplaceTheDefaults()
	{
		XRefProperties standard;
		QVERIFY(standard.followDrawingStandard(true));
		QCOMPARE(standard.masterLabel(), XRefProperties::iecMasterLabel());
		QCOMPARE(standard.slaveLabel(), XRefProperties::iecSlaveLabel());
		QVERIFY(standard.followDrawingStandard(false));
		QCOMPARE(standard.masterLabel(), QStringLiteral("%f-%l%c"));
		QCOMPARE(standard.slaveLabel(), QStringLiteral("(%f-%l%c)"));

		XRefProperties own;
		own.setMasterLabel(QStringLiteral("%F:%l%c"));
		own.setSlaveLabel(QStringLiteral("[%F:%l%c]"));
		QVERIFY(!own.followDrawingStandard(true));
		QCOMPARE(own.masterLabel(), QStringLiteral("%F:%l%c"));
		QVERIFY(!own.followDrawingStandard(false));
		QCOMPARE(own.slaveLabel(), QStringLiteral("[%F:%l%c]"));

		QCOMPARE(ReportProperties::followDrawingStandard(QStringLiteral("%f-%l%c"), true),
				 QStringLiteral("/%sf.%l%c"));
		QCOMPARE(ReportProperties::followDrawingStandard(QStringLiteral("/%sf.%l%c"), false),
				 QStringLiteral("%f-%l%c"));
		QCOMPARE(ReportProperties::followDrawingStandard(QStringLiteral("%F"), true),
				 QStringLiteral("%F"));
	}

		/// Picking IEC in the project properties gives the IEC labels when
		/// OK is pressed; As before gives the old ones back
	void dialogFollowsTheStandardPicked()
	{
		QETProject project;
		project.addNewDiagram();
		project.setDefaultReportProperties(ReportProperties::asBeforeLabel());

		auto pick = [&project](const QString &name) {
			QWidget parent;
			ProjectPropertiesDialog dialog(&project, &parent);
			auto *main_page = parent.findChild<ProjectMainConfigPage *>();
			auto *folio_page = parent.findChild<NewDiagramPage *>();
			QVERIFY(main_page && folio_page);
			auto *standard = main_page->findChild<QComboBox *>(QStringLiteral("drawingStandard"));
			QVERIFY(standard);
			standard->setCurrentIndex(standard->findData(name));
			emit standard->activated(standard->currentIndex());
			main_page->applyConf();
			folio_page->applyConf();
		};

		pick(QETProject::drawingStandardName(QETProject::DrawingStandard::Iec));
		QCOMPARE(project.drawingStandard(), QETProject::DrawingStandard::Iec);
		for (const XRefProperties &xrp : project.defaultXRefProperties()) {
			QCOMPARE(xrp.masterLabel(), XRefProperties::iecMasterLabel());
			QCOMPARE(xrp.slaveLabel(), XRefProperties::iecSlaveLabel());
		}
		QCOMPARE(project.defaultReportProperties(), ReportProperties::iecLabel());

		pick(QString());
		QCOMPARE(project.drawingStandard(), QETProject::DrawingStandard::AsBefore);
		for (const XRefProperties &xrp : project.defaultXRefProperties()) {
			QCOMPARE(xrp.masterLabel(), XRefProperties::asBeforeMasterLabel());
			QCOMPARE(xrp.slaveLabel(), XRefProperties::asBeforeSlaveLabel());
		}
		QCOMPARE(project.defaultReportProperties(), ReportProperties::asBeforeLabel());
	}

		/// Opening the properties and pressing OK without picking a
		/// standard changes no label, whatever the project's standard
	void openingTheDialogChangesNothing()
	{
		QETProject project;
		project.addNewDiagram();
		project.setDrawingStandard(QETProject::DrawingStandard::Iec);
		const auto xrefs = project.defaultXRefProperties();
		const QString report = project.defaultReportProperties();
		{
			QWidget parent;
			ProjectPropertiesDialog dialog(&project, &parent);
			auto *main_page = parent.findChild<ProjectMainConfigPage *>();
			auto *folio_page = parent.findChild<NewDiagramPage *>();
			QVERIFY(main_page && folio_page);
			main_page->applyConf();
			folio_page->applyConf();
		}
		QCOMPARE(project.defaultXRefProperties(), xrefs);
		QCOMPARE(project.defaultReportProperties(), report);
	}
};

int main(int argc, char **argv)
{
	QStandardPaths::setTestModeEnabled(true);
	return QetAppTest::run<tst_xrefsamefolio>(argc, argv);
}

#include "tst_xrefsamefolio.moc"
