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
#include "autoNum/assignvariables.h"
#include "autoNum/ui/selectautonumw.h"
#include "cable/cable.h"
#include "cable/cablecoreroles.h"
#include "cable/cablecreatedialog.h"
#include "cable/cablemanager.h"
#include "cable/cablepropertiesdialog.h"
#include "cablelist/cabletypelist.h"
#include "conductorproperties.h"
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "factory/elementfactory.h"
#include "projectcheck.h"
#include "projectcheck/checksettings.h"
#include "properties/potentialtypes.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetinformation.h"
#include "qetproject.h"
#include "qetresult.h"
#include "ui/configpage/generalconfigurationpage.h"
#include "utils/qetsettings.h"

#include <QAbstractItemModel>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QUndoStack>
#include <QDomDocument>
#include <QFile>
#include <QSqlQuery>
#include <QTabWidget>
#include <QTableView>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QtTest>

/**
	Which core of a cable goes to which wire (#2043).

	 - with "Give cable cores to wires by color and role" on, drawing a
	   cable gives the green-yellow core to PE, blue to N and the other
	   wires the other cores in the cable's order; off, the cores go in
	   the cable's order, as before;
	 - the project check lists a protective wire on a core that is not
	   green-yellow, and the reverse;
	 - a free core can be marked as a spare: it is saved (.qet, .qetdb),
	   listed by qet_cable_cores and handed out last;
	 - the cable numbering editor offers a ready-made rule, -3W1.
*/
class tst_cablecoreroles : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

		/// Where a picture of a window is saved: TST_SHOTS, to look at
		/// them, else the test's own folder
	QString shot(const QString &name) const
	{
		const QString folder = qEnvironmentVariable("TST_SHOTS");
		return QDir(folder.isEmpty() ? m_dir.path() : folder).filePath(name);
	}

	static ConductorProperties wire(const QString &text,
									const QString &colour = QString(),
									const QString &potential_type = QString())
	{
		ConductorProperties properties;
		properties.text = text;
		properties.m_wire_color = colour;
		properties.m_potential_type = potential_type;
		return properties;
	}

	static QStringList fiveG()
	{
		return {QStringLiteral("BU"), QStringLiteral("BN"), QStringLiteral("BK"),
				QStringLiteral("GY"), QStringLiteral("GNYE")};
	}

	/// A symbol with two terminals, top and bottom
	static Element *symbol(Diagram *diagram, const QString &label, const QPointF &pos)
	{
		auto *collection = diagram->project()->embeddedElementCollection();
		const QString name = QStringLiteral("test_two_terminals");
		if (!collection->exist(QStringLiteral("import/%1.elmt").arg(name))) {
			QDomDocument definition;
			definition.setContent(
				QString(R"(<definition type="element" link_type="simple" uuid="%1" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Test</name></names>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" uuid="%2"/><terminal x="0" y="20" orientation="s" uuid="%3"/>
</description></definition>)")
					.arg(QUuid::createUuid().toString(), QUuid::createUuid().toString(),
						 QUuid::createUuid().toString()));
			if (!collection->addElementDefinition(QStringLiteral("import"), name,
												  definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(name),
							 diagram->project()),
			nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(pos);
		DiagramContext info = element->elementInformations();
		info.addValue(QETInformation::ELMT_LABEL, label);
		element->setElementInformations(info);
		return element;
	}

	/// Four wires L1, L2, L3, PE, side by side, crossed in that order
	static QList<CableCrossing> fourWires(Diagram *folio,
										  const QStringList &names = {
											  QStringLiteral("L1"), QStringLiteral("L2"),
											  QStringLiteral("L3"), QStringLiteral("PE")})
	{
		QList<CableCrossing> crossings;
		for (int i = 0; i < names.size(); ++i) {
			Element *top = symbol(folio, QStringLiteral("-Q%1").arg(i + 1),
								  QPointF(100 + 40 * i, 100));
			Element *bottom = symbol(folio, QStringLiteral("-X%1").arg(i + 1),
									 QPointF(100 + 40 * i, 300));
			if (!top || !bottom) return {};
			auto *conductor = new Conductor(top->terminals().value(1),
											bottom->terminals().value(0));
			folio->addItem(conductor);
			ConductorProperties properties = conductor->properties();
			properties.text = names.at(i);
			conductor->setProperties(properties);
			CableCrossing crossing;
			crossing.conductor = conductor;
			crossing.position = QPointF(100 + 40 * i, 200);
			crossings << crossing;
		}
		return crossings;
	}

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

	/// The colour of the core each crossing got, in crossing order
	static QStringList coloursGiven(Cable *cable, const QList<CableCrossing> &crossings)
	{
		QStringList given;
		for (const CableCrossing &crossing : crossings) {
			QString colour = QStringLiteral("-");
			for (const CableCore &core : cable->usedCores())
				if (core.conductor == crossing.conductor->uuid())
					colour = cable->colorOfCore(core.core);
			given << colour;
		}
		return given;
	}

	static Cable *drawFiveG(Diagram *folio, const QList<CableCrossing> &crossings)
	{
		CablePartData part;
		part.uuid = QUuid::createUuid();
		part.diagram = folio->uuid();
		part.p1 = QPointF(80, 200);
		part.p2 = QPointF(240, 200);
		CableCreateDialog dialog(folio, crossings, part);
		if (!pick(dialog, QStringLiteral("H07RN-F 5G2,5"))) return nullptr;
		dialog.accept();
		return dialog.cable();
	}

  private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
		QVERIFY(m_dir.isValid());
		const QString path = m_dir.filePath(QStringLiteral("cables.csv"));
		QFile file(path);
		QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
		file.write("Designation;Number of cores;Core colors\n"
				   "designation;cores;core_colors\n"
				   "H07RN-F 5G2,5;5;BU,BN,BK,GY,GNYE\n");
		file.close();
		CableTypeList::setConfiguredPath(path);
	}

	void cleanup() { QetSettings::setCableCoresByRole(false); }

		/// The example of #2043: 5G2,5 across L1, L2, L3, PE
	void assignGivesGreenYellowToPe()
	{
		const QList<int> cores = CableCoreRoles::assign(
			{0, 1, 2, 3, 4}, fiveG(),
			{wire(QStringLiteral("L1")), wire(QStringLiteral("L2")),
			 wire(QStringLiteral("L3")), wire(QStringLiteral("PE"))});
			// PE takes GNYE; the phases take BN, BK, GY: a cable with a
			// protective core keeps blue for the neutral, left spare here
		QCOMPARE(cores, (QList<int>{1, 2, 3, 4}));
	}

	void assignGivesBlueToNeutral()
	{
		const QList<int> cores = CableCoreRoles::assign(
			{0, 1, 2, 3, 4}, fiveG(),
			{wire(QStringLiteral("L1")), wire(QStringLiteral("N")),
			 wire(QString(), QString(), QStringLiteral("PE"))});
		QCOMPARE(cores, (QList<int>{1, 0, 4}));
	}

	void assignMatchesTheWireColour()
	{
			// A wire's own colour, read before it becomes a core, and the
			// German short of DIN 47100 in the cable type
		const QList<int> cores = CableCoreRoles::assign(
			{0, 1, 2}, {QStringLiteral("sw"), QStringLiteral("br"), QStringLiteral("gnge")},
			{wire(QString(), QStringLiteral("BN")), wire(QString(), QStringLiteral("GNYE")),
			 wire(QString())});
		QCOMPARE(cores, (QList<int>{1, 2, 0}));
	}

		/// A name says what the wire is on purpose: a blue wire named PE
		/// is a protective wire, and takes green-yellow
	void nameWinsOverColour()
	{
		ConductorProperties blue_pe = wire(QString(), QStringLiteral("BU"));
		blue_pe.m_function = QStringLiteral("PE");
		QCOMPARE(CableCoreRoles::role(blue_pe), CableCoreRoles::Role::Protective);
		QCOMPARE(CableCoreRoles::assign({0, 1, 2, 3, 4}, fiveG(), {blue_pe}),
				 (QList<int>{4}));
		ConductorProperties gnye_l1 = wire(QStringLiteral("L1"), QStringLiteral("GNYE"));
		QCOMPARE(CableCoreRoles::role(gnye_l1), CableCoreRoles::Role::Other);
	}

	void checkIsOffByDefault()
	{
		QVERIFY(ProjectCheck::offByDefault(ProjectCheck::Kind::CableCoreColors));
		QETProject project;
		project.addNewDiagram();
		QVERIFY(!CheckSettings::ruleEnabled(&project, ProjectCheck::Kind::CableCoreColors));
	}

		/// A type with fewer cores drops the spare marks beyond its count,
		/// and putting the type back (undo) brings them back
	void typeChangeTrimsSpares()
	{
		Cable cable;
		cable.setCoreCount(5);
		cable.setSpareCores({1, 4});
		const CableTypeState five = cable.typeState();
		QCOMPARE(five.spare_marks, (QList<int>{1, 4}));
		CableTypeState three = five;
		three.core_count = 3;
		three.spare_marks = {1};
		cable.applyTypeState(three);
		QCOMPARE(cable.spareMarks(), (QList<int>{1}));
		cable.setCoreCount(12);
		QCOMPARE(cable.spareMarks(), (QList<int>{1}));
		cable.applyTypeState(five);
		QCOMPARE(cable.spareMarks(), (QList<int>{1, 4}));
			// setCoreCount alone trims too
		cable.setCoreCount(2);
		cable.setCoreCount(5);
		QCOMPARE(cable.spareMarks(), (QList<int>{1}));
	}

	void assignNumberedCable()
	{
			// Numbered cores and a green-yellow one: only PE moves
		const QStringList colours {QStringLiteral("1"), QStringLiteral("2"),
								   QStringLiteral("3"), QStringLiteral("GNYE")};
		QCOMPARE(CableCoreRoles::assign({0, 1, 2, 3}, colours,
										{wire(QStringLiteral("PE")), wire(QString()),
										 wire(QString())}),
				 (QList<int>{3, 0, 1}));
			// More wires than cores: the last gets none
		QCOMPARE(CableCoreRoles::assign({0}, colours,
										{wire(QString()), wire(QString())}),
				 (QList<int>{0, -1}));
	}

	void roleOfName()
	{
		using R = CableCoreRoles::Role;
		for (const char *name : {"PE", "pen", "PEL", "PEM", "PE1"})
			QCOMPARE(CableCoreRoles::roleOfName(QString::fromLatin1(name)), R::Protective);
		QCOMPARE(CableCoreRoles::roleOfName(QStringLiteral("N")), R::Neutral);
		for (const char *name : {"L", "L1", "L+", "L-", "M", "24V", "0V", "230VAC"})
			QCOMPARE(CableCoreRoles::roleOfName(QString::fromLatin1(name)), R::Other);
			// A wire number or a type of the project's own naming says nothing
		for (const char *name : {"", "12", "Earth", "Control", "X1", "PEAK", "PERIPH1", "PE-OK"})
			QCOMPARE(CableCoreRoles::roleOfName(QString::fromLatin1(name)), R::Unknown);
	}

	void mismatch()
	{
			// PEL is protective too; a type of the project's own naming
			// is not flagged on green-yellow
		QVERIFY(CableCoreRoles::mismatch(QStringLiteral("GNYE"), true,
										 wire(QString(), QString(), QStringLiteral("PEL"))).isEmpty());
		QVERIFY(CableCoreRoles::mismatch(QStringLiteral("GNYE"), true,
										 wire(QString(), QString(), QStringLiteral("Control"))).isEmpty());
		QVERIFY(!CableCoreRoles::mismatch(QStringLiteral("GY"), true,
										  wire(QStringLiteral("PE"))).isEmpty());
		QVERIFY(!CableCoreRoles::mismatch(QStringLiteral("gnge"), true,
										  wire(QStringLiteral("N"))).isEmpty());
		QVERIFY(!CableCoreRoles::mismatch(QStringLiteral("GNYE"), true,
										  wire(QString(), QString(), QStringLiteral("L"))).isEmpty());
			// Numbered core in a cable with a green-yellow one
		QVERIFY(!CableCoreRoles::mismatch(QStringLiteral("3"), true,
										  wire(QStringLiteral("PE"))).isEmpty());
			// What is fine, or where nothing tells
		QVERIFY(CableCoreRoles::mismatch(QStringLiteral("GNYE"), true,
										 wire(QStringLiteral("PE"))).isEmpty());
		QVERIFY(CableCoreRoles::mismatch(QStringLiteral("GNYE"), true,
										 wire(QStringLiteral("12"))).isEmpty());
		QVERIFY(CableCoreRoles::mismatch(QStringLiteral("3"), false,
										 wire(QStringLiteral("PE"))).isEmpty());
		QVERIFY(CableCoreRoles::mismatch(QStringLiteral("BK"), true,
										 wire(QStringLiteral("L1"))).isEmpty());
	}

		/// Off, as before: the cores go in the cable's order
	void drawingKeepsTheListOrderByDefault()
	{
		QVERIFY(!QetSettings::cableCoresByRole());
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		const QList<CableCrossing> crossings = fourWires(folio);
		QCOMPARE(crossings.size(), 4);
		Cable *cable = drawFiveG(folio, crossings);
		QVERIFY(cable);
		QCOMPARE(coloursGiven(cable, crossings),
				 (QStringList{QStringLiteral("BU"), QStringLiteral("BN"),
							  QStringLiteral("BK"), QStringLiteral("GY")}));

			// ...and the check says PE is on the grey core
		CableManager::refreshLabels(&project);
		const ProjectCheck::Result result =
			ProjectCheck::run(&project, ProjectCheck::Kind::CableCoreColors);
		QCOMPARE(result.findings.size(), 1);
		QVERIFY2(result.findings.first().text.contains(QStringLiteral("GY")),
				 qPrintable(result.findings.first().text));
	}

	void drawingByRole()
	{
		QetSettings::setCableCoresByRole(true);
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		const QList<CableCrossing> crossings = fourWires(folio);
		QCOMPARE(crossings.size(), 4);
		Cable *cable = drawFiveG(folio, crossings);
		QVERIFY(cable);
		QCOMPARE(coloursGiven(cable, crossings),
				 (QStringList{QStringLiteral("BN"), QStringLiteral("BK"),
							  QStringLiteral("GY"), QStringLiteral("GNYE")}));
		CableManager::refreshLabels(&project);
		QVERIFY(ProjectCheck::run(&project, ProjectCheck::Kind::CableCoreColors)
					.findings.isEmpty());
	}

		/// A line crossing one wire twice: one core for it, none lost
	void drawingCrossesAWireTwice()
	{
		QetSettings::setCableCoresByRole(true);
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QList<CableCrossing> crossings = fourWires(folio);
		QCOMPARE(crossings.size(), 4);
		CableCrossing again = crossings.at(0);
		again.position += QPointF(0, 20);
		crossings.insert(1, again);
		Cable *cable = drawFiveG(folio, crossings);
		QVERIFY(cable);
		int on_l1 = 0;
		for (const CableCore &core : cable->usedCores())
			if (core.conductor == crossings.at(0).conductor->uuid()) ++on_l1;
		QCOMPARE(on_l1, 1);
		QCOMPARE(coloursGiven(cable, crossings),
				 (QStringList{QStringLiteral("BN"), QStringLiteral("BN"), QStringLiteral("BK"),
							  QStringLiteral("GY"), QStringLiteral("GNYE")}));
	}

		/// Types given at the source: the PE wire says nothing itself,
		/// its supply terminal is typed PE
	void drawingReadsTheTypeAtTheSource()
	{
		QetSettings::setCableCoresByRole(true);
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		const QList<CableCrossing> crossings = fourWires(folio,
			{QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3"), QStringLiteral("4")});
		QCOMPARE(crossings.size(), 4);
		PotentialTypes types;
		types.setMode(PotentialTypes::Mode::AtSource);
		types.setTypes({{QStringLiteral("PE"), QColor(0, 160, 0), Qt::SolidLine, 3}});
		project.setPotentialTypes(types);
		Terminal *source = crossings.at(3).conductor->terminal1;
		source->parentElement()->setPotentialSources({{source->stableUuid(), QStringLiteral("PE")}});
		QCOMPARE(project.derivedPotentialType(crossings.at(3).conductor->uuid()),
				 QStringLiteral("PE"));

		Cable *cable = drawFiveG(folio, crossings);
		QVERIFY(cable);
		QCOMPARE(coloursGiven(cable, crossings).last(), QStringLiteral("GNYE"));
	}

		/// A spare is handed out only when nothing else is left
	void drawingTakesSparesLast()
	{
		for (bool by_role : {false, true}) {
			QetSettings::setCableCoresByRole(by_role);
			QETProject project;
			Diagram *folio = project.addNewDiagram();
			QList<CableCrossing> crossings = fourWires(folio);
			QCOMPARE(crossings.size(), 4);
			const QList<CableCrossing> first = crossings.mid(0, 1);
			Cable *cable = drawFiveG(folio, first);
			QVERIFY(cable);
				// The first drawing took one core; mark the others but
				// the last spare, and draw the remaining three wires
			QList<int> free_cores;
			for (int i = 0; i < cable->coreCount(); ++i)
				if (!cable->hasCore(i)) free_cores << i;
			QCOMPARE(free_cores.size(), 4);
			cable->setSpareCores(free_cores.mid(0, 3));
			QCOMPARE(cable->spareCores(), free_cores.mid(0, 3));

			CablePartData part;
			part.uuid = QUuid::createUuid();
			part.diagram = folio->uuid();
			CableCreateDialog dialog(folio, crossings.mid(1, 1), part);
			auto *tabs = dialog.findChild<QTabWidget *>();
			QVERIFY(tabs);
			tabs->setCurrentIndex(1);
			QVERIFY(pick(dialog, cable->designation()));
			dialog.accept();
			QCOMPARE(dialog.cable(), cable);
			QVERIFY2(cable->hasCore(free_cores.last()), by_role ? "by role" : "in order");
			QCOMPARE(cable->spareCores(), free_cores.mid(0, 3));
		}
	}

	void sparesAreSaved()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		auto *cable = new Cable(&project);
		cable->setDesignation(QStringLiteral("W1"));
		cable->setCoreCount(5);
		cable->setCoreColors(fiveG());
		project.addCable(cable);
		CablePartData part;
		part.uuid = QUuid::createUuid();
		part.diagram = folio->uuid();
		part.p1 = QPointF(100, 100);
		part.p2 = QPointF(300, 100);
		cable->addPart(part);
		CableCore wired;
		wired.core = 0;
		wired.part = part.uuid;
		cable->setCore(wired);

			// Out of range and duplicates are dropped; a wired core is
			// no spare whatever its mark says
		cable->setSpareCores({0, 3, 3, 9, 2});
		QCOMPARE(cable->spareCores(), (QList<int>{2, 3}));
		QVERIFY(!cable->isSpare(0));
		QVERIFY(cable->isSpare(3));

		QDomDocument document;
		Cable copy;
		copy.fromXml(cable->toXml(document));
		QCOMPARE(copy.spareCores(), (QList<int>{2, 3}));
			// The mark of the wired core is kept: it is a spare again
			// once its wire goes, before and after a reload alike
		QCOMPARE(copy.spareMarks(), (QList<int>{0, 2, 3}));
		copy.removeCore(0);
		QVERIFY(copy.isSpare(0));

			// A cable written before spares existed has none
		QDomElement old = cable->toXml(document);
		for (QDomElement e = old.firstChildElement(QStringLiteral("spare")); !e.isNull();
			 e = old.firstChildElement(QStringLiteral("spare")))
			old.removeChild(e);
		Cable older;
		older.fromXml(old);
		QVERIFY(older.spareCores().isEmpty());

			// qet_cable_cores: spare 1 on cores 3 and 4 (positions 2, 3)
		project.dataBase()->updateDB();
		QString error;
		QSqlQuery query = project.dataBase()->newQuery(QStringLiteral(
			"SELECT position FROM qet_cable_cores WHERE spare = 1 ORDER BY position"), &error);
		QVERIFY2(error.isEmpty(), qPrintable(error));
		QList<int> listed;
		while (query.next()) listed << query.value(0).toInt();
		QCOMPARE(listed, (QList<int>{2, 3}));

		QTemporaryDir folder;
		QVERIFY(folder.isValid());
		for (const auto &suffix : {QStringLiteral(".qet"), QStringLiteral(".qetz"),
								   QStringLiteral(".qetdb")}) {
			const QString path = folder.filePath(QStringLiteral("spares") + suffix);
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
			QETProject reopened(path);
			QCOMPARE(reopened.state(), QETProject::Ok);
			QCOMPARE(reopened.cables().size(), 1);
			QCOMPARE(reopened.cables().first()->spareCores(), (QList<int>{2, 3}));
		}
	}

		/// The table of the cable dialog: give GNYE to PE, mark the grey
		/// core spare, OK, then one undo puts everything back
	void coreTable()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		const QList<CableCrossing> crossings = fourWires(folio);
		QCOMPARE(crossings.size(), 4);
		Cable *cable = drawFiveG(folio, crossings);
		QVERIFY(cable);
		CableManager::refreshLabels(&project);
		const QList<CableCore> drawn = cable->usedCores();
		const QUuid pe = crossings.at(3).conductor->uuid();
		QCOMPARE(cable->core(3).conductor, pe);

		CablePropertiesDialog dialog(cable, folio);
			// OK stays in reach on a screen 768 px high
		QVERIFY2(dialog.minimumSizeHint().height() < 600,
				 qPrintable(QString::number(dialog.minimumSizeHint().height())));
		auto *table = dialog.findChild<QTableWidget *>();
		QVERIFY(table);
		QCOMPARE(table->rowCount(), 5);
			// Grey core on PE: flagged; the others not
		QVERIFY(!table->item(3, 0)->icon().isNull());
		QVERIFY(!table->item(3, 0)->toolTip().isEmpty());
		QVERIFY(table->item(0, 0)->icon().isNull());
			// A wired core cannot be ticked as a spare, a free one can
		auto spareBox = [&](int row) {
			return qobject_cast<QCheckBox *>(table->cellWidget(row, 4));
		};
		QVERIFY(!spareBox(3)->isEnabled());
		QVERIFY(spareBox(4)->isEnabled());
		dialog.resize(520, 560);
		dialog.grab().save(shot(QStringLiteral("core-table-before.png")));

		auto *wires = qobject_cast<QComboBox *>(table->cellWidget(4, 3));
		QVERIFY(wires);
		const int index = wires->findData(pe);
		QVERIFY(index > 0);
		QVERIFY2(wires->itemText(index).startsWith(QStringLiteral("PE")),
				 qPrintable(wires->itemText(index)));
		wires->setCurrentIndex(index);
		emit wires->activated(index);
			// Rebuilt: GNYE now on PE, nothing flagged, grey free
		QVERIFY(table->item(3, 0)->icon().isNull());
		QVERIFY(spareBox(3)->isEnabled());
		spareBox(3)->setChecked(true);
		dialog.grab().save(shot(QStringLiteral("core-table-after.png")));
			// Nothing written before OK
		QCOMPARE(cable->usedCores(), drawn);
		dialog.accept();

		QCOMPARE(cable->core(4).conductor, pe);
		QVERIFY(!cable->hasCore(3));
		QCOMPARE(cable->spareCores(), (QList<int>{3}));
		CableManager::refreshLabels(&project);
		QVERIFY(ProjectCheck::run(&project, ProjectCheck::Kind::CableCoreColors)
					.findings.isEmpty());
			// The mark stays where the line crosses PE
		QCOMPARE(cable->core(4).position, drawn.at(3).position);

		folio->undoStack().undo();
		QCOMPARE(cable->usedCores(), drawn);
		QVERIFY(cable->spareCores().isEmpty());
		folio->undoStack().redo();
		QCOMPARE(cable->core(4).conductor, pe);
		QCOMPARE(cable->spareCores(), (QList<int>{3}));

			// Taking a core off its wire, then giving that wire to a
			// free core, keeps the wire's mark
		CablePropertiesDialog second(cable, folio);
		auto *table2 = second.findChild<QTableWidget *>();
		auto *gnye = qobject_cast<QComboBox *>(table2->cellWidget(4, 3));
		gnye->setCurrentIndex(0);
		emit gnye->activated(0);
		auto *grey = qobject_cast<QComboBox *>(table2->cellWidget(3, 3));
		const int at = grey->findData(pe);
		grey->setCurrentIndex(at);
		emit grey->activated(at);
		second.accept();
		QCOMPARE(cable->core(3).conductor, pe);
		QCOMPARE(cable->core(3).position, drawn.at(3).position);
		QVERIFY(!cable->hasCore(4));
		QVERIFY(cable->spareCores().isEmpty());
	}

		/// "2x0.75 + 6x0.22" says the section of each core (#2391)
	void mixedSections_data()
	{
		QTest::addColumn<QString>("typed");
		QTest::addColumn<int>("cores");
		QTest::addColumn<QString>("expected");

		const auto row = [](const char *typed, int cores, const char *expected) {
			QTest::newRow(typed) << QString::fromUtf8(typed) << cores
								 << QString::fromUtf8(expected);
		};
		row("2x0,75 + 6x0,22", 8, "0,75|0,75|0,22|0,22|0,22|0,22|0,22|0,22");
		row("2x0.75+1x0.22", 3, "0.75|0.75|0.22");
		row("3G1,5+2X0,5", 5, "1,5|1,5|1,5|0,5|0,5");
		row("1x,75+1x,5", 2, "0,75|0,5");
		row("2x2x0,5 + 1x1", 5, "0,5|0,5|0,5|0,5|1");
		row("1x0.75 + 1x0.22 mm²", 2, "0.75 mm²|0.22 mm²");
		row("1x0.75mm² + 1x0.22 mm²", 2, "0.75 mm²|0.22 mm²");
		row("1x0.75 mm² + 1x0.22", 2, "0.75 mm²|0.22 mm²");
		row("2x1.0 + 1x2.5 mm²", 3, "1.0 mm²|1.0 mm²|2.5 mm²");
			// Not a list, or not one of this cable: left as typed
		row("", 2, "");
		row("1.5 mm²", 2, "");
		row("2x0,75", 2, "");
		row("2x0,75 + 6x0,22 ", 7, "");
		row(" 2x0,75 + 6x0,22", 9, "");
		row("2x0,75 + 6x0,22", 0, "");
		row("2x0,75 + ", 2, "");
		row("0x0,75 + 2x0,22", 2, "");
		row("1x0,75 + 1x0,22 grey", 2, "");
		row("1x18 AWG + 1x22 AWG", 2, "");
		row("9999x9999x1 + 1x1", 2, "");
			// 0 is a core with no section
		row("1x0.75 mm² + 2x0", 3, "0.75 mm²||");
	}
	void mixedSections()
	{
		QFETCH(QString, typed);
		QFETCH(int, cores);
		QFETCH(QString, expected);
		QCOMPARE(Cable::mixedSections(typed, cores).join(QLatin1Char('|')), expected);
	}

		/// What the table writes is what is read back
	void joinedSections()
	{
		const QString a = QStringLiteral("0.75 mm²"), b = QStringLiteral("0.22 mm²");
		QCOMPARE(Cable::joinedSections({}), QString());
		QCOMPARE(Cable::joinedSections({a, a}), a);
		QCOMPARE(Cable::joinedSections({QString(), QString()}), QString());
		QCOMPARE(Cable::joinedSections({a, a, b}), QStringLiteral("2x0.75 mm² + 1x0.22 mm²"));
		for (const QStringList &sections : {QStringList{a, a, b}, QStringList{b, a, b},
											QStringList{a, QString(), QString()},
											QStringList{QString(), b, a}})
			QCOMPARE(Cable::mixedSections(Cable::joinedSections(sections), 3), sections);

		QCOMPARE(Cable::plainSection(QStringLiteral("0,75")), QStringLiteral("0,75 mm²"));
		for (const char *typed : {"1.5mm2", "1.5mm", "1.5 MM²", " 1.5 "})
			QCOMPARE(Cable::plainSection(QString::fromUtf8(typed)),
					 QStringLiteral("1.5 mm²"));
			// One size written two ways is one size
		QCOMPARE(Cable::joinedSections({QStringLiteral("0,75 mm²"), a}), QStringLiteral("0,75 mm²"));
		QCOMPARE(Cable::joinedSections({QStringLiteral("1 mm²"), QStringLiteral("1.0 mm²"), b}),
				 QStringLiteral("2x1 mm² + 1x0.22 mm²"));
		for (const char *none : {"", "0", "grey", "18 AWG", "1.5 mm² grey", "2x0.75 + 1x1",
								 "7x0.2 mm²", "4G1.5"})
			QCOMPARE(Cable::plainSection(QString::fromUtf8(none)), QString());
		for (const QString &usual : Cable::usualSections())
			QCOMPARE(Cable::plainSection(usual), usual);
	}

		/// Each wire shows the section of its own core, follows it to
		/// another core and through undo; the core table shows what is
		/// typed before OK
	void mixedSectionsOnWires()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		const QList<CableCrossing> crossings = fourWires(folio);
		QCOMPARE(crossings.size(), 4);
		Cable *cable = drawFiveG(folio, crossings);
		QVERIFY(cable);
		const QString before = cable->crossSection();
		const auto wires = [&]() {
			QStringList sections;
			for (const CableCrossing &crossing : crossings)
				sections << crossing.conductor->properties().m_wire_section;
			return sections.join(QLatin1Char('|'));
		};
		const QString wires_before = wires();
		const QString typed = QStringLiteral("2x0.75 mm² + 3x0.22 mm²");

		CablePropertiesDialog dialog(cable, folio);
		auto *table = dialog.findChild<QTableWidget *>();
		auto *field = dialog.findChild<QLineEdit *>(QStringLiteral("cross_section"));
		QVERIFY(table && field);
		const auto cell = [table](int row) {
			return qobject_cast<QComboBox *>(table->cellWidget(row, 2));
		};
		const auto shown = [&]() {
			QStringList sections;
			for (int i = 0; i < table->rowCount(); ++i) sections << cell(i)->currentText();
			return sections.join(QLatin1Char('|'));
		};
		const auto type = [&](int row, const QString &text) {
			cell(row)->setEditText(text);
			emit cell(row)->lineEdit()->editingFinished();
		};
			// One size for all, then the two which differ
		field->setText(QStringLiteral("0.22 mm²"));
		QCOMPARE(shown(), QStringLiteral("0.22 mm²|0.22 mm²|0.22 mm²|0.22 mm²|0.22 mm²"));
		const int thick = cell(0)->findText(QStringLiteral("0.75 mm²"));
		QVERIFY(thick >= 0);
		cell(0)->setCurrentIndex(thick);
		emit cell(0)->activated(thick);
		type(1, QStringLiteral("0.75"));
		QCOMPARE(shown(), QStringLiteral("0.75 mm²|0.75 mm²|0.22 mm²|0.22 mm²|0.22 mm²"));
		QCOMPARE(field->text(), typed);
			// What is no size is refused; an emptied core has none
		type(2, QStringLiteral("grey"));
		QCOMPARE(field->text(), typed);
		QCOMPARE(cell(2)->currentText(), QStringLiteral("0.22 mm²"));
		type(4, QStringLiteral("0"));
		QCOMPARE(cell(4)->currentText(), QString());
		type(4, QStringLiteral("0.22"));
		type(4, QString());
		QCOMPARE(shown(), QStringLiteral("0.75 mm²|0.75 mm²|0.22 mm²|0.22 mm²|"));
		type(4, QStringLiteral("0.22 mm²"));
		QCOMPARE(field->text(), typed);
			// Text a list cannot hold is not lost by setting one core
		for (const QString &other : {QStringLiteral("1.5 mm² Cu"), QStringLiteral("7x0.2 mm²"),
									 QStringLiteral("2x0.75 + 6x0.22")}) {
			field->setText(other);
			QVERIFY(!cell(0)->isEnabled());
			QVERIFY(!cell(0)->toolTip().isEmpty());
			type(0, QStringLiteral("4"));
			QCOMPARE(field->text(), other);
			cell(0)->setEditText(other);
		}
		field->setText(typed);
		QVERIFY(cell(0)->isEnabled());
			// Only a size can be typed in a row
		cell(3)->setFocus();
		cell(3)->lineEdit()->clear();
		QTest::keyClicks(cell(3)->lineEdit(), QStringLiteral("18 AWG"));
		QCOMPARE(cell(3)->currentText(), QStringLiteral("18 "));
		cell(3)->lineEdit()->clear();
		QTest::keyClicks(cell(3)->lineEdit(), QStringLiteral("0,22mm"));
		QVERIFY(cell(3)->lineEdit()->hasAcceptableInput());
		emit cell(3)->lineEdit()->editingFinished();
			// Half a unit ends the typing, and the row shows what it had
		cell(3)->lineEdit()->clear();
		QTest::keyClicks(cell(3)->lineEdit(), QStringLiteral("2.5 m"));
		QVERIFY(cell(3)->lineEdit()->hasAcceptableInput());
		emit cell(3)->lineEdit()->editingFinished();
		QCOMPARE(cell(3)->currentText(), QStringLiteral("0.22 mm²"));
		QCOMPARE(field->text(), typed);
			// The wheel scrolls the form, it changes no size
		for (QComboBox *box : {cell(0), qobject_cast<QComboBox *>(field->parentWidget())}) {
			QVERIFY(box);
			QWheelEvent wheel(QPointF(5, 5), box->mapToGlobal(QPointF(5, 5)), QPoint(),
							  QPoint(0, -120), Qt::NoButton, Qt::NoModifier,
							  Qt::NoScrollPhase, false);
			QApplication::sendEvent(box, &wheel);
			QCOMPARE(field->text(), typed);
				// Nor do the arrow keys: they open the list
			QTest::keyClick(box, Qt::Key_Down);
			box->hidePopup();
			QCOMPARE(field->text(), typed);
		}
		dialog.resize(560, 700);
		dialog.grab().save(shot(QStringLiteral("core-table-mixed.png")));
			// Typed, and OK pressed without leaving the cell
		cell(4)->setEditText(QStringLiteral("0.5"));
		cell(4)->setEditText(QStringLiteral("0.34"));
		QCOMPARE(field->text(), typed);
		QCOMPARE(cable->crossSection(), before);
		dialog.accept();

		const QString mixed = QStringLiteral("0.75 mm²|0.75 mm²|0.22 mm²|0.22 mm²");
		const QString accepted = QStringLiteral("2x0.75 mm² + 2x0.22 mm² + 1x0.34 mm²");
		QCOMPARE(cable->crossSection(), accepted);
		QCOMPARE(wires(), mixed);
		folio->undoStack().undo();
		QCOMPARE(wires(), wires_before);
		folio->undoStack().redo();
		QCOMPARE(wires(), mixed);

			// The first wire moves to the free fifth core
		CableCore moved = cable->core(0);
		cable->removeCore(0);
		moved.core = 4;
		cable->setCore(moved);
		QCOMPARE(wires(), QStringLiteral("0.34 mm²|0.75 mm²|0.22 mm²|0.22 mm²"));

			// Opened again: the same sections, and the list as typed
		QFile file(m_dir.filePath(QStringLiteral("mixed.qet")));
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write(project.toXml().toByteArray());
		file.close();
		QETProject again(file.fileName());
		QCOMPARE(again.state(), QETProject::Ok);
		QCOMPARE(again.cables().size(), 1);
		QCOMPARE(again.cables().first()->crossSection(), accepted);
		QStringList opened;
		for (Conductor *wire : again.diagrams().first()->conductors())
			opened << wire->properties().m_wire_section;
		opened.sort();
		QCOMPARE(opened.join(QLatin1Char('|')), QStringLiteral("0.22 mm²|0.22 mm²|0.34 mm²|0.75 mm²"));

			// A type with another number of cores: the list fits no more
		cable->setCoreCount(6);
		QCOMPARE(wires(), QStringList({accepted, accepted, accepted, accepted}).join(QLatin1Char('|')));
	}

	void settingsCheckbox()
	{
		QVERIFY(!QetSettings::cableCoresByRole());
		GeneralConfigurationPage page;
		auto *box = page.findChild<QCheckBox *>(QStringLiteral("m_cable_cores_by_role_cb"));
		QVERIFY(box);
		QVERIFY(!box->isChecked());
		box->setChecked(true);
		page.applyConf();
		QVERIFY(QetSettings::cableCoresByRole());
	}

	void standardRuleButton()
	{
		SelectAutonumW editor(3);
		QVERIFY(!editor.isModified());
		auto *button = editor.findChild<QPushButton *>(QStringLiteral("m_standard_rule_pb"));
		QVERIFY(button);
		button->click();
		QVERIFY(editor.isModified());
		QVERIFY(editor.isValid());
		NumerotationContext filled = editor.toNumContext();
		QCOMPARE(autonum::numerotationContextToFormula(filled),
				 QStringLiteral("-%idW%sequf_1"));
		editor.resize(700, 400);
		editor.grab().save(shot(QStringLiteral("standard-rule.png")));
			// Only on the cable editor
		SelectAutonumW wires(1);
		QVERIFY(!wires.findChild<QPushButton *>(QStringLiteral("m_standard_rule_pb")));
	}

	void standardCableRule()
	{
		NumerotationContext rule = SelectAutonumW::standardCableRule();
		QCOMPARE(autonum::numerotationContextToFormula(rule),
				 QStringLiteral("-%idW%sequf_1"));
	}
};

int main(int argc, char **argv)
{
	QStandardPaths::setTestModeEnabled(true);
	return QetAppTest::run<tst_cablecoreroles>(argc, argv);
}

#include "tst_cablecoreroles.moc"
