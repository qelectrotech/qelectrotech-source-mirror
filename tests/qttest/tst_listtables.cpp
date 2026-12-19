// SPDX-License-Identifier: GPL-2.0-or-later
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "dataBase/projectdatabase.h"
#include "dataBase/ui/plcquerywidget.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "factory/qetgraphicstablefactory.h"
#include "factory/ui/addtabledialog.h"
#include "factory/ui/listquerywidget.h"
#include "qetapptest.h"
#include "qetgraphicsitem/ViewItem/projectdbmodel.h"
#include "qetgraphicsitem/ViewItem/qetgraphicstableitem.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "cable/cable.h"
#include "qetproject.h"
#include "undocommand/linkelementcommand.h"
#include "ui/wiringlistdialog.h"
#include "qetresult.h"

#include <QDomDocument>
#include <QTableView>
#include <QTemporaryDir>
#include <QtTest>

/**
	The lists the project database answers, as tables on a folio
	(#1878 B9-B11): the device list, the wiring table, the PLC list and
	the signal list. Each is a database table (identifier + query), so it
	follows the project when a label changes, goes on to further linked
	tables when it is too long for its folio, and is read as an empty table
	-- nothing more -- by a QET that does not know its view.
*/
class tst_listtables : public QObject
{
	Q_OBJECT

	int m_position = 0;

	Element *symbol(Diagram *diagram, const QString &label)
	{
		auto *collection = diagram->project()->embeddedElementCollection();
		const QString kind = QStringLiteral("device");
		if (!collection->exist(QStringLiteral("import/") + kind + QStringLiteral(".elmt"))) {
			QDomDocument definition;
			if (!definition.setContent(QString(
					R"(<definition type="element" uuid="%1" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Test symbol</name></names>
<kindInformations><kindInformation name="type">simple</kindInformation></kindInformations>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" uuid="%2" name="A1"/><terminal x="0" y="20" orientation="s" uuid="%3" name="A2"/>
</description></definition>)")
					.arg(QUuid::createUuid().toString(), QUuid::createUuid().toString(),
						 QUuid::createUuid().toString())))
				return nullptr;
			if (!collection->addElementDefinition(QStringLiteral("import"), kind,
												  definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/") + kind + QStringLiteral(".elmt"),
							 diagram->project()), nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		const int position = m_position++;
		element->setPos(100 + 80 * (position % 8), 150 + 100 * (position / 8));
		setLabel(element, label);
		return element;
	}

	static void setLabel(Element *element, const QString &label)
	{
		auto info = element->elementInformations();
		info.addValue(QStringLiteral("label"), label);
		info.remove(QStringLiteral("formula"));
		element->setElementInformations(info);
	}

	static QetGraphicsTableItem *table(Diagram *diagram)
	{
		for (QGraphicsItem *item : diagram->items())
			if (auto *t = qgraphicsitem_cast<QetGraphicsTableItem *>(item))
				return t;
		return nullptr;
	}

		/// The content tab of the PLC list: the columns the case below
		/// reads, chosen the way a person chooses them (#1878 B11)
	static PlcQueryWidget *plcListWithColumns()
	{
		auto *widget = new PlcQueryWidget();
		widget->setQuery(QStringLiteral(
			"SELECT label, plc_address, plc_type, plc_function, plc_comment, "
			"plant, diagram_position FROM qet_plc_list "
			"ORDER BY structure_id, plc_uuid, entry"));
		return widget;
	}

		/// The table of @p kind on @p diagram, made as the menu makes it
	static QetGraphicsTableItem *addList(Diagram *diagram, ListQueryWidget::Kind kind,
										 bool newFolios = false)
	{
		QWidget *content = kind == ListQueryWidget::Plc
				? static_cast<QWidget *>(plcListWithColumns())
				: static_cast<QWidget *>(new ListQueryWidget(kind));
		AddTableDialog dialog(content);
		dialog.setTableName(QStringLiteral("list"));
		dialog.setAdjustTableToFolio(true);
		dialog.setAddNewTableToNewDiagram(newFolios);
		QetGraphicsTableFactory::create(diagram, &dialog);
		return table(diagram);
	}

	static QStringList column(const QAbstractItemModel *model, int col)
	{
		QStringList list;
		for (int r = 0 ; r < model->rowCount() ; ++r)
			list << model->index(r, col).data().toString();
		return list;
	}

private slots:
	void initTestCase() { QETProject::setBackupEnabled(false); }
	void init() { m_position = 0; }

		//B9: the table is the device list, and it follows a label
	void deviceTableFollowsALabel()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *a = symbol(folio, QStringLiteral("K1"));
		Element *b = symbol(folio, QStringLiteral("K2"));
		QVERIFY(a && b);
		project.dataBase()->updateDB();

		QetGraphicsTableItem *t = addList(folio, ListQueryWidget::Device);
		QVERIFY(t);
		auto *model = qobject_cast<ProjectDBModel *>(t->model());
		QVERIFY(model);
		QCOMPARE(model->identifier(), QStringLiteral("device_list"));
		QCOMPARE(model->headerData(0, Qt::Horizontal).toString(), QStringLiteral("Device"));
		QCOMPARE(column(model, 0), QStringList({QStringLiteral("-K1"), QStringLiteral("-K2")}));

		setLabel(a, QStringLiteral("Q7"));
		project.dataBase()->updateDB();
		QCOMPARE(column(model, 0), QStringList({QStringLiteral("-K2"), QStringLiteral("-Q7")}));
	}

		//The table is saved as its query and read back as the same table
	void deviceTableSurvivesSaveAndOpen()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("list.qet"));
		{
			QETProject project;
			Diagram *folio = project.addNewDiagram();
			QVERIFY(symbol(folio, QStringLiteral("K1")));
			project.dataBase()->updateDB();
			QVERIFY(addList(folio, ListQueryWidget::Device));
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		QETProject project(path);
		project.loadFolios();
		QetGraphicsTableItem *t = table(project.diagrams().first());
		QVERIFY(t);
		auto *model = qobject_cast<ProjectDBModel *>(t->model());
		QVERIFY(model);
		QCOMPARE(model->identifier(), QStringLiteral("device_list"));
		QCOMPARE(model->queryString(), ListQueryWidget::queryStr(ListQueryWidget::Device));
		QCOMPARE(column(model, 0), QStringList({QStringLiteral("-K1")}));
	}

		//Too many rows for the folio: the rest goes on to a linked table
	void longTableContinuesOnFurtherFolios()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		for (int i = 0 ; i < 60 ; ++i)
			QVERIFY(symbol(folio, QStringLiteral("K%1").arg(i + 100)));
		project.dataBase()->updateDB();
		QetGraphicsTableItem *t = addList(folio, ListQueryWidget::Device, true);
		QVERIFY(t);
		QVERIFY(t->displayNRow() < 60);
		QVERIFY(project.diagrams().size() > 1);
		QVERIFY(t->nextTable());
	}

		//B10: the wiring table is the wiring list, row for row, and adds
		//the cable and the core. Two folios, wire numbers that a plain text
		//sort would put in the wrong order (2, 10, 9), one wire on a core
	void wiringTableMatchesTheWiringListDialog()
	{
		QETProject project;
		Diagram *first = project.addNewDiagram();
		Diagram *second = project.addNewDiagram();
		QList<Conductor *> wires;
		const auto wire = [&](Diagram *folio, const QString &from, const QString &to,
							  const QString &number) {
			Element *a = symbol(folio, from);
			Element *b = symbol(folio, to);
			QVERIFY(a && b);
			QVERIFY(a->terminals().size() == 2 && b->terminals().size() == 2);
			auto *conductor = new Conductor(a->terminals().last(), b->terminals().first());
			folio->addItem(conductor);
			auto properties = conductor->properties();
			properties.text = number;
			conductor->setProperties(properties);
			wires << conductor;
		};
		wire(second, QStringLiteral("K5"), QStringLiteral("K6"), QStringLiteral("9"));
		wire(first, QStringLiteral("K1"), QStringLiteral("K2"), QStringLiteral("10"));
		wire(first, QStringLiteral("K3"), QStringLiteral("K4"), QStringLiteral("2"));
		QCOMPARE(wires.size(), 3);

		auto *w1 = new Cable(&project);
		w1->setDesignation(QStringLiteral("W1"));
		w1->setCoreCount(3);
		project.addCable(w1);
		CableCore core;
		core.core = 1;
		core.conductor = wires.at(1)->uuid();
		w1->setCore(core);
		auto properties = wires.at(1)->properties();
		properties.m_cable_uuid = w1->uuid();
		properties.m_cable = QStringLiteral("W1");
		wires.at(1)->setProperties(properties);
		project.dataBase()->updateDB();

		QetGraphicsTableItem *t = addList(first, ListQueryWidget::Wiring);
		QVERIFY(t);
		auto *model = qobject_cast<ProjectDBModel *>(t->model());
		QVERIFY(model);
		QCOMPARE(model->identifier(), QStringLiteral("wiring_table"));

		WiringListDialog dialog(&project);
		auto *view = dialog.findChild<QTableView *>();
		QVERIFY(view && view->model());
		const QAbstractItemModel *list = view->model();
		QCOMPARE(model->rowCount(), 3);
		QCOMPARE(model->rowCount(), list->rowCount());
		for (int r = 0 ; r < list->rowCount() ; ++r) {
				//Wire, sheet; each end is the dialog's component and terminal,
				//the component written as a designation (-K3)
			const auto designation = [](const QString &label) {
				return label.startsWith(QLatin1Char('-')) ? label : QLatin1Char('-') + label;
			};
			QCOMPARE(model->index(r, 0).data(), list->index(r, 0).data());
			QCOMPARE(model->index(r, 5).data(), list->index(r, 5).data());
			QCOMPARE(model->index(r, 1).data().toString(),
					 designation(list->index(r, 1).data().toString()) + QLatin1Char(':') + list->index(r, 2).data().toString());
			QCOMPARE(model->index(r, 2).data().toString(),
					 designation(list->index(r, 3).data().toString()) + QLatin1Char(':') + list->index(r, 4).data().toString());
		}
		QCOMPARE(column(model, 0), QStringList({QStringLiteral("2"), QStringLiteral("10"), QStringLiteral("9")}));
		QCOMPARE(model->index(0, 1).data().toString(), QStringLiteral("-K3:A2"));
		QCOMPARE(model->index(0, 2).data().toString(), QStringLiteral("-K4:A1"));
			//Only the wire on a core has a cable and a core (the core as the list writes it, from 1)
		QCOMPARE(column(model, 3), QStringList({QString(), QStringLiteral("W1"), QString()}));
		QCOMPARE(column(model, 4), QStringList({QString(), QStringLiteral("2"), QString()}));
		QCOMPARE(model->headerData(1, Qt::Horizontal).toString(), QStringLiteral("From"));
	}

		//B11: the PLC list has a row per entry of the PLC's I/O table, and
		//follows the table
	void plcTableFollowsTheIoTable()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		auto *collection = project.embeddedElementCollection();
		for (const QString &kind : {QStringLiteral("plc_card"), QStringLiteral("plc_point")}) {
			const bool master = kind == QLatin1String("plc_card");
			QDomDocument definition;
			QVERIFY(definition.setContent(QString(
				R"(<definition type="element" link_type="%1" uuid="%2" width="40" height="60" hotspot_x="20" hotspot_y="30">
<names><name lang="en">%3</name></names>
<kindInformations><kindInformation name="type">plc</kindInformation></kindInformations>
<description><line x1="-20" y1="-30" x2="20" y2="-30"/>
<terminal x="0" y="30" orientation="s" uuid="%4"/></description></definition>)")
				.arg(master ? QStringLiteral("master") : QStringLiteral("slave"),
					 QUuid::createUuid().toString(), kind, QUuid::createUuid().toString())));
			QVERIFY(collection->addElementDefinition(QStringLiteral("import"), kind,
													 definition.documentElement()));
		}
		const auto place = [&](const QString &kind, QPointF at) {
			int state = 0;
			Element *e = ElementFactory::Instance()->createElement(
				ElementsLocation(QStringLiteral("embed://import/") + kind + QStringLiteral(".elmt"),
								 &project), nullptr, &state);
			if (e) { folio->addItem(e); e->setPos(at); }
			return e;
		};
		Element *card = place(QStringLiteral("plc_card"), {100, 100});
		Element *point = place(QStringLiteral("plc_point"), {400, 300});
		QVERIFY(card && point);
		ElementData data = card->elementData();
		auto plc = data.plcMasterData();
		const auto entry = [](ElementData::PlcIOType type, const QString &address, const QString &function) {
			ElementData::PlcIO io;
			io.type = type;
			io.address = address;
			io.functionText = function;
			io.terminalCount = 1;
			return io;
		};
		plc.ios = {entry(ElementData::EntreeDigitale, QStringLiteral("I:3/0"), QStringLiteral("DRIVE")),
				   entry(ElementData::SortieDigitale, QStringLiteral("O:4/1"), QStringLiteral("FAN"))};
		data.setPlcMasterData(plc);
		card->setElementData(data);
		setLabel(card, QStringLiteral("A201"));
		auto *link = new LinkElementCommand(point);
		link->setLink(card);
		link->setGroupIndex(1);
		project.undoStack()->push(link);
		project.dataBase()->updateDB();

		QetGraphicsTableItem *t = addList(folio, ListQueryWidget::Plc);
		QVERIFY(t);
		auto *model = qobject_cast<ProjectDBModel *>(t->model());
		QVERIFY(model);
		QCOMPARE(model->identifier(), QStringLiteral("plc_list"));
		QCOMPARE(model->rowCount(), 2);
		QCOMPARE(column(model, 0), QStringList({QStringLiteral("A201"), QStringLiteral("A201")}));
		QCOMPARE(column(model, 1), QStringList({QStringLiteral("I:3/0"), QStringLiteral("O:4/1")}));
		QCOMPARE(column(model, 2), QStringList({QStringLiteral("DI"), QStringLiteral("DO")}));
		QCOMPARE(column(model, 3), QStringList({QStringLiteral("DRIVE"), QStringLiteral("FAN")}));
			//The point linked to the second entry is drawn on folio 1
		QCOMPARE(column(model, 6), QStringList({QString(), QStringLiteral("1")}));
		QCOMPARE(model->headerData(1, Qt::Horizontal).toString(), QStringLiteral("PLC address"));

		plc.ios.last().address = QStringLiteral("O:4/2");
		data.setPlcMasterData(plc);
		card->setElementData(data);
		project.dataBase()->updateDB();
		QCOMPARE(column(model, 1), QStringList({QStringLiteral("I:3/0"), QStringLiteral("O:4/2")}));
	}

		//B11: the signal list has a row per potential, and follows a wire number
	void signalTableFollowsTheWiring()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *a = symbol(folio, QStringLiteral("K1"));
		Element *b = symbol(folio, QStringLiteral("K2"));
		Element *c = symbol(folio, QStringLiteral("K3"));
		QVERIFY(a && b && c);
		const auto wire = [&](Element *from, Element *to, const QString &number) {
			auto *conductor = new Conductor(from->terminals().last(), to->terminals().first());
			folio->addItem(conductor);
			auto properties = conductor->properties();
			properties.text = number;
			conductor->setProperties(properties);
			return conductor;
		};
		Conductor *first = wire(a, b, QStringLiteral("24V"));
		wire(b, c, QStringLiteral("0V"));
		project.dataBase()->updateDB();

		QetGraphicsTableItem *t = addList(folio, ListQueryWidget::Signal);
		QVERIFY(t);
		auto *model = qobject_cast<ProjectDBModel *>(t->model());
		QVERIFY(model);
		QCOMPARE(model->identifier(), QStringLiteral("signal_list"));
		QCOMPARE(column(model, 0), QStringList({QStringLiteral("0V"), QStringLiteral("24V")}));
		QCOMPARE(column(model, 5), QStringList({QStringLiteral("1"), QStringLiteral("1")}));
		QCOMPARE(model->headerData(0, Qt::Horizontal).toString(), QStringLiteral("Wire numbers"));

		auto properties = first->properties();
		properties.text = QStringLiteral("L1");
		first->setProperties(properties);
		project.dataBase()->updateDB();
		QCOMPARE(column(model, 0), QStringList({QStringLiteral("0V"), QStringLiteral("L1")}));
	}

		//IEC 61082-1 11.2 (#1971): the pin table of one device, a row per
		//terminal and wire, in the order of the terminals; the far end
		//whichever side of the wire the device is on; a terminal with no
		//wire still a row. It follows a label and survives save and open
	void pinTableListsOneDevicesTerminals()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("pins.qet"));
		{
			QETProject project;
			Diagram *folio = project.addNewDiagram();
			Element *a = symbol(folio, QStringLiteral("A3"));
			Element *b = symbol(folio, QStringLiteral("K2"));
			Element *c = symbol(folio, QStringLiteral("K3"));
			Element *d = symbol(folio, QStringLiteral("K4"));
			QVERIFY(a && b && c && d);
			const auto wire = [&](Terminal *from, Terminal *to, const QString &number) {
				auto *conductor = new Conductor(from, to);
				folio->addItem(conductor);
				auto properties = conductor->properties();
				properties.text = number;
				conductor->setProperties(properties);
			};
				//A1 of -A3 is the second end of its wire, A2 the first
				//end of two; -K4 is wired, but not to -A3
			wire(c->terminals().last(), a->terminals().first(), QStringLiteral("0V"));
			wire(a->terminals().last(), b->terminals().first(), QStringLiteral("24V"));
			wire(a->terminals().last(), d->terminals().last(), QStringLiteral("25"));
			wire(b->terminals().last(), d->terminals().first(), QStringLiteral("99"));
			project.dataBase()->updateDB();

			auto *widget = new ListQueryWidget(ListQueryWidget::Pins);
			widget->setDevice(a->uuid(), QStringLiteral("-A3"));
			AddTableDialog dialog(widget);
			dialog.setTableName(QStringLiteral("pins"));
			dialog.setAdjustTableToFolio(true);
			QetGraphicsTableFactory::create(folio, &dialog);
			QetGraphicsTableItem *t = table(folio);
			QVERIFY(t);
			auto *model = qobject_cast<ProjectDBModel *>(t->model());
			QVERIFY(model);
			QCOMPARE(model->identifier(), QStringLiteral("pin_table"));
			QCOMPARE(model->headerData(0, Qt::Horizontal).toString(), QStringLiteral("Terminal"));
			QCOMPARE(model->headerData(2, Qt::Horizontal).toString(), QStringLiteral("Connected to"));
			QCOMPARE(column(model, 0), QStringList({QStringLiteral("A1"), QStringLiteral("A2"), QStringLiteral("A2")}));
			QCOMPARE(column(model, 1), QStringList({QStringLiteral("0V"), QStringLiteral("24V"), QStringLiteral("25")}));
			QCOMPARE(column(model, 2), QStringList({QStringLiteral("-K3:A2"), QStringLiteral("-K2:A1"), QStringLiteral("-K4:A2")}));
			QCOMPARE(column(model, 3), QStringList({QStringLiteral("1"), QStringLiteral("1"), QStringLiteral("1")}));

			setLabel(b, QStringLiteral("Q2"));
			project.dataBase()->updateDB();
			QCOMPARE(column(model, 2), QStringList({QStringLiteral("-K3:A2"), QStringLiteral("-Q2:A1"), QStringLiteral("-K4:A2")}));

			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		QETProject project(path);
		project.loadFolios();
		QetGraphicsTableItem *t = table(project.diagrams().first());
		QVERIFY(t);
		auto *model = qobject_cast<ProjectDBModel *>(t->model());
		QVERIFY(model);
		QCOMPARE(model->identifier(), QStringLiteral("pin_table"));
		QCOMPARE(column(model, 2), QStringList({QStringLiteral("-K3:A2"), QStringLiteral("-Q2:A1"), QStringLiteral("-K4:A2")}));
	}

		//The project database keeps the terminals that have a wire, so
		//a device with none has no row yet; a pin table naming no device
		//has none either
	void pinTableOfAnUnwiredDevice()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *a = symbol(folio, QStringLiteral("A3"));
		QVERIFY(a);
		project.dataBase()->updateDB();
		ProjectDBModel model(&project);
		model.setIdentifier(QStringLiteral("pin_table"));
		model.setQuery(ListQueryWidget::pinQueryStr(a->uuid()));
		QCOMPARE(model.rowCount(), 0);
		ProjectDBModel none(&project);
		none.setQuery(ListQueryWidget::queryStr(ListQueryWidget::Pins));
		QCOMPARE(none.rowCount(), 0);
	}

		//A QET without the view reads the saved query, finds nothing, and
		//shows an empty table: no crash, no row
	void unknownViewIsAnEmptyTable()
	{
		QETProject project;
		project.addNewDiagram();
		ProjectDBModel model(&project);
		model.setIdentifier(QStringLiteral("device_list"));
		model.setQuery(QStringLiteral("SELECT device FROM qet_view_from_the_future"));
		QCOMPARE(model.rowCount(), 0);
		QCOMPARE(model.columnCount(), 0);
	}

		//A database refresh that changes nothing shows nothing new: the
		//tables keep the geometry they already have, and nothing is
		//measured again
	void unchangedDatabaseLeavesTheTableAlone()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(symbol(folio, QStringLiteral("K1")));
		project.dataBase()->updateDB();
		QetGraphicsTableItem *t = addList(folio, ListQueryWidget::Device);
		QVERIFY(t);
		auto *model = qobject_cast<ProjectDBModel *>(t->model());
		QVERIFY(model);
		QSignalSpy changed(model, &QAbstractItemModel::dataChanged);
		QSignalSpy reset(model, &QAbstractItemModel::modelReset);
		const QSize before = t->minimumSize();
		project.dataBase()->updateDB();
		QCOMPARE(changed.count(), 0);
		QCOMPARE(reset.count(), 0);
		QCOMPARE(t->minimumSize(), before);
	}

		//New texts widen the table as if they were measured for the first
		//time, and a new font widens what was already measured
	void changedTextsAreMeasuredAgain()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *a = symbol(folio, QStringLiteral("K1"));
		QVERIFY(a);
		project.dataBase()->updateDB();
		QetGraphicsTableItem *t = addList(folio, ListQueryWidget::Device);
		QVERIFY(t);
		const int narrow = t->minimumSize().width();

		setLabel(a, QStringLiteral("a label much wider than the first one"));
		project.dataBase()->updateDB();
		const int wide = t->minimumSize().width();
		QVERIFY(wide > narrow);

		auto *model = qobject_cast<ProjectDBModel *>(t->model());
		QVERIFY(model);
		QFont big = model->data(model->index(0, 0), Qt::FontRole).value<QFont>();
		big.setPointSize(qMax(1, big.pointSize()) + 6);
		model->setData(model->index(0, 0), big, Qt::FontRole);
		QVERIFY(t->minimumSize().width() > wide);
	}
};

QET_APP_TEST_MAIN(tst_listtables)
#include "tst_listtables.moc"
