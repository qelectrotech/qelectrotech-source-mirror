// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include <QApplication>
#include <QDialog>
#include <QDomDocument>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>

#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "TerminalStrip/realterminal.h"
#include "devicetype/devicetypeassign.h"
#include "devicetype/devicetypeplacement.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetapp.h"
#include "qetproject.h"
#include "qetresult.h"
#include "ui/elementarticleswidget.h"
#include "ui/elementinfopartwidget.h"
#include "ui/elementpropertieswidget.h"

// A placed symbol takes a part of its device type: the part's terminals, on
// a project copy of its own drawing or on the type's, keeping its wires.
class tst_devicetypeassign : public QObject
{
	Q_OBJECT

	static QString define(QETProject &project, const QString &name, const QString &link_type,
						  int terminals, const QStringList &names = {}, const QString &medium = {})
	{
		QString lines;
		for (int i = 0 ; i < terminals ; ++i)
			lines += QStringLiteral("<terminal x=\"%1\" y=\"20\" orientation=\"s\" uuid=\"%2\" name=\"%3\"%4/>")
					.arg(i * 20).arg(QUuid::createUuid().toString()).arg(names.value(i))
					.arg(medium.isEmpty() ? QString() : QStringLiteral(" medium=\"%1\"").arg(medium));
		const QString kinds = link_type == QLatin1String("slave")
				? QStringLiteral("<kindInformations><kindInformation name=\"type\">simple</kindInformation>"
								 "<kindInformation name=\"state\">NO</kindInformation></kindInformations>")
				: link_type == QLatin1String("master")
				  ? QStringLiteral("<kindInformations><kindInformation name=\"type\">coil</kindInformation></kindInformations>")
				  : QString();
		QDomDocument document;
		document.setContent(QStringLiteral(
			"<definition type=\"element\" link_type=\"%1\" width=\"80\" height=\"60\" hotspot_x=\"10\" hotspot_y=\"20\">"
			"<uuid uuid=\"%2\"/><names><name lang=\"en\">%3</name></names>%4"
			"<description><line x1=\"0\" y1=\"-10\" x2=\"0\" y2=\"10\"/>%5</description></definition>")
				.arg(link_type, QUuid::createUuid().toString(), name, kinds, lines));
		project.embeddedElementCollection()->addElementDefinition(QStringLiteral("import"), name, document.documentElement());
		return QStringLiteral("embed://import/") + name + QStringLiteral(".elmt");
	}

	static Element *place(Diagram *folio, const QString &location, const QString &label, QPointF pos)
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
					ElementsLocation(location, folio->project()), nullptr, &state);
		if (state || !element) return nullptr;
		folio->addItem(element);
		element->setPos(pos);
		if (!label.isEmpty()) {
			DiagramContext info = element->elementInformations();
			info.addValue(QStringLiteral("label"), label);
			element->setElementInformations(info);
		}
		return element;
	}

	static DeviceType contactor(const QString &coil_location = QString())
	{
		DeviceType type;
		type.name = QStringLiteral("CONTR");
		type.names.insert(QStringLiteral("en"), QStringLiteral("Contactor"));
		type.informations << qMakePair(QStringLiteral("model"), QStringLiteral("CONTR"));
		DeviceType::Part coil;
		coil.role = QStringLiteral("master");
		coil.kind = QStringLiteral("coil");
		DeviceType::Symbol a;
		a.location = coil_location;
		a.pins = QStringList{QStringLiteral("A1"), QStringLiteral("A2")};
		coil.symbols << a;
		DeviceType::Part contact;
		contact.role = QStringLiteral("slave");
		contact.kind = QStringLiteral("simple");
		DeviceType::Symbol no;
		no.pins = QStringList{QStringLiteral("13"), QStringLiteral("14")};
		no.state = QStringLiteral("NO");
		DeviceType::Symbol nc;
		nc.pins = QStringList{QStringLiteral("21"), QStringLiteral("22")};
		nc.state = QStringLiteral("NC");
		contact.symbols << no << nc;
		type.parts << coil << contact;
		return type;
	}

	static QStringList pins(Element *element)
	{
		QStringList names;
		for (Terminal *terminal : element->terminals()) names << terminal->baseName();
		return names;
	}

	static DeviceTypeAssign::Choice own(const QList<DeviceTypeAssign::Choice> &choices, int part, int way)
	{
		for (const auto &choice : choices)
			if (choice.part == part && choice.way == way && choice.own_drawing) return choice;
		return DeviceTypeAssign::Choice();
	}

private slots:
	void initTestCase()
	{
		QStandardPaths::setTestModeEnabled(true);
		QCoreApplication::setOrganizationName(QStringLiteral("QElectroTech-tests"));
		QCoreApplication::setApplicationName(QStringLiteral("tst_devicetypeassign"));
	}

	void ownDrawingTakesThePartsPins()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		const QString drawing = define(project, QStringLiteral("plain"), QStringLiteral("simple"), 2);
		Element *symbol = place(folio, drawing, QStringLiteral("K1"), QPointF(100, 100));
		QVERIFY(symbol);
		const DeviceType type = contactor();
		project.setDeviceType(type);

		const auto device = DeviceTypeAssign::deviceOf(symbol, type);
		const auto choice = own(DeviceTypeAssign::choices(symbol, device), 0, 0);
		QVERIFY(choice.possible);
		QString error;
		Element *fresh = DeviceTypeAssign::apply(symbol, device, choice, &error);
		QVERIFY2(fresh, qPrintable(error));
		QVERIFY(fresh != symbol);
		QCOMPARE(pins(fresh), QStringList({QStringLiteral("A1"), QStringLiteral("A2")}));
		QCOMPARE(fresh->pos(), QPointF(100, 100));
		QCOMPARE(fresh->elementInformations().value(QStringLiteral("label")).toString(), QStringLiteral("K1"));
		QCOMPARE(fresh->elementInformations().value(QStringLiteral("model")).toString(), QStringLiteral("CONTR"));
		QCOMPARE(fresh->elementInformations().value(QStringLiteral("device_type")).toString(), type.name);
		QCOMPARE(fresh->linkType(), Element::Master);
		QCOMPARE(folio->elements().size(), 1);
			//The drawing it came from is untouched
		QVERIFY(ElementsLocation(drawing, &project).exist());
		QVERIFY(fresh->location() != ElementsLocation(drawing, &project));
	}

		//The side of a terminal strip each point was given goes along
	void keepsTheSidesOfATerminal()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		const QStringList names{QStringLiteral("1"), QStringLiteral("2")};
		Element *symbol = place(folio, define(project, QStringLiteral("block"), QStringLiteral("terminal"), 2, names),
								QStringLiteral("X1"), QPointF(100, 100));
		QVERIFY(symbol);
		DiagramContext info = symbol->elementInformations();
		info.addValue(RealTerminal::sidesInfoKey(), RealTerminal::sidesText({
				{symbol->terminals().at(0)->stableUuid(), RealTerminal::Side::Internal},
				{symbol->terminals().at(1)->stableUuid(), RealTerminal::Side::External}}));
		symbol->setElementInformations(info);
		DeviceType type;
		type.name = QStringLiteral("BLOCK");
		DeviceType::Part part;
		part.role = QStringLiteral("terminal");
		DeviceType::Symbol drawing;
		drawing.location = define(project, QStringLiteral("typed"), QStringLiteral("terminal"), 2, names);
		drawing.pins = names;
		part.symbols << drawing;
		type.parts << part;
		project.setDeviceType(type);

		const auto device = DeviceTypeAssign::deviceOf(symbol, type);
		DeviceTypeAssign::Choice theirs;
		for (const auto &choice : DeviceTypeAssign::choices(symbol, device))
			if (!choice.own_drawing) theirs = choice;
		QVERIFY(theirs.possible);
		QString error;
		Element *fresh = DeviceTypeAssign::apply(symbol, device, theirs, &error);
		QVERIFY2(fresh, qPrintable(error));
		QCOMPARE(RealTerminal::givenSide(fresh->terminals().at(0)), RealTerminal::Side::Internal);
		QCOMPARE(RealTerminal::givenSide(fresh->terminals().at(1)), RealTerminal::Side::External);
	}

	void keepsItsWiresAndUndoes()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		const QString drawing = define(project, QStringLiteral("plain"), QStringLiteral("simple"), 2);
		const QString other = define(project, QStringLiteral("other"), QStringLiteral("simple"), 2);
		Element *symbol = place(folio, drawing, QStringLiteral("K1"), QPointF(100, 100));
		Element *neighbour = place(folio, other, QStringLiteral("X1"), QPointF(100, 300));
		QVERIFY(symbol && neighbour);
		auto *wire = new Conductor(symbol->terminals().at(1), neighbour->terminals().at(0));
		folio->addItem(wire);
		ConductorProperties properties = wire->properties();
		properties.text = QStringLiteral("W42");
		wire->setProperties(properties);
		const DeviceType type = contactor();
		project.setDeviceType(type);

		const auto device = DeviceTypeAssign::deviceOf(symbol, type);
		Element *fresh = DeviceTypeAssign::apply(symbol, device, own(DeviceTypeAssign::choices(symbol, device), 0, 0));
		QVERIFY(fresh && fresh != symbol);
		QCOMPARE(folio->elements().size(), 2);
		QCOMPARE(folio->conductors().size(), 1);
		Conductor *moved = *folio->conductors().begin();
		QCOMPARE(moved->properties().text, QStringLiteral("W42"));
		QVERIFY(moved->terminal1 == fresh->terminals().at(1) || moved->terminal2 == fresh->terminals().at(1));
		QVERIFY(moved->terminal1 == neighbour->terminals().at(0) || moved->terminal2 == neighbour->terminals().at(0));

		folio->undoStack().undo();
		QCOMPARE(folio->elements().size(), 2);
		QVERIFY(folio->elements().contains(symbol));
		QCOMPARE(folio->conductors().size(), 1);
		QCOMPARE((*folio->conductors().begin())->properties().text, QStringLiteral("W42"));

		folio->undoStack().redo();
		QVERIFY(folio->elements().contains(fresh));
		QVERIFY(!folio->elements().contains(symbol));
	}

	void aTerminalWithSeveralWiresKeepsThemAll()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		const QString drawing = define(project, QStringLiteral("plain"), QStringLiteral("simple"), 2);
		const QString other = define(project, QStringLiteral("other"), QStringLiteral("simple"), 2);
		Element *symbol = place(folio, drawing, QStringLiteral("K1"), QPointF(100, 100));
		Element *one = place(folio, other, QStringLiteral("X1"), QPointF(100, 300));
		Element *two = place(folio, other, QStringLiteral("X2"), QPointF(200, 300));
		folio->addItem(new Conductor(symbol->terminals().at(0), one->terminals().at(0)));
		folio->addItem(new Conductor(symbol->terminals().at(0), two->terminals().at(0)));
		const DeviceType type = contactor();
		project.setDeviceType(type);
		const auto device = DeviceTypeAssign::deviceOf(symbol, type);
		Element *fresh = DeviceTypeAssign::apply(symbol, device, own(DeviceTypeAssign::choices(symbol, device), 0, 0));
		QVERIFY(fresh);
		QCOMPARE(folio->conductors().size(), 2);
		QCOMPARE(fresh->terminals().at(0)->conductors().size(), 2);
		folio->undoStack().undo();
		QCOMPARE(folio->conductors().size(), 2);
		QCOMPARE(symbol->terminals().at(0)->conductors().size(), 2);
	}

	void aDrawingOfTheUsersCollectionIsCopiedIntoTheProject()
	{
		QTemporaryDir collection;
		QVERIFY(collection.isValid());
		QSettings().setValue(QStringLiteral("elements-collections/custom-collection-path"), collection.path());
		QETApp::resetCollectionsPath();
		const QString folder = QDir(collection.path()).filePath(QStringLiteral("tst_assign"));
		QDir().mkpath(folder);
		const QString file = QDir(folder).filePath(QStringLiteral("LIBCOIL.elmt"));
		QFile elmt(file);
		QVERIFY(elmt.open(QIODevice::WriteOnly));
		elmt.write(QStringLiteral(
			"<definition type=\"element\" link_type=\"simple\" width=\"60\" height=\"40\" hotspot_x=\"10\" hotspot_y=\"20\">"
			"<uuid uuid=\"%1\"/><names><name lang=\"en\">LIBCOIL</name></names>"
			"<description><line x1=\"0\" y1=\"-10\" x2=\"0\" y2=\"10\"/>"
			"<terminal x=\"0\" y=\"20\" orientation=\"s\" uuid=\"%2\" name=\"\"/>"
			"<terminal x=\"20\" y=\"20\" orientation=\"s\" uuid=\"%3\" name=\"\"/>"
			"</description></definition>")
				   .arg(QUuid::createUuid().toString(), QUuid::createUuid().toString(), QUuid::createUuid().toString()).toUtf8());
		elmt.close();

		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *symbol = place(folio, define(project, QStringLiteral("plain"), QStringLiteral("simple"), 2),
								QStringLiteral("K1"), QPointF(100, 100));
		const DeviceType type = contactor(QStringLiteral("custom://tst_assign/LIBCOIL.elmt"));
		project.setDeviceType(type);
		const auto device = DeviceTypeAssign::deviceOf(symbol, type);
		DeviceTypeAssign::Choice theirs;
		for (const auto &choice : DeviceTypeAssign::choices(symbol, device))
			if (choice.part == 0 && !choice.own_drawing) theirs = choice;
		QVERIFY2(theirs.part == 0, "the drawing of the collection is not offered");
		QString error;
		Element *fresh = DeviceTypeAssign::apply(symbol, device, theirs, &error);
		QVERIFY2(fresh, qPrintable(error));
		QVERIFY(fresh->location().isProject());
		QCOMPARE(pins(fresh), QStringList({QStringLiteral("A1"), QStringLiteral("A2")}));
		QCOMPARE(fresh->linkType(), Element::Master);
		QSettings().remove(QStringLiteral("elements-collections/custom-collection-path"));
		QETApp::resetCollectionsPath();
	}

		//The copy with a part's pins is named after its drawing. Two drawings
		//ending in the same letter once shared one copy: a socket was drawn
		//as a plug
	void drawingsWithTheSameLastLetterKeepTheirOwnCopies()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		const QString plug = define(project, QStringLiteral("plug_4p"), QStringLiteral("simple"), 2);
		const QString socket = define(project, QStringLiteral("socket_4p"), QStringLiteral("simple"), 2);
		QCOMPARE(ElementsLocation(plug, &project).baseName(), QStringLiteral("plug_4p"));
		const DeviceType type = contactor();
		project.setDeviceType(type);
		QStringList names;
		for (const QString &drawing : {plug, socket}) {
			Element *symbol = place(folio, drawing, QStringLiteral("K%1").arg(names.size() + 1), QPointF(100, 100));
			const auto device = DeviceTypeAssign::deviceOf(symbol, type);
			Element *fresh = DeviceTypeAssign::apply(symbol, device, own(DeviceTypeAssign::choices(symbol, device), 0, 0));
			QVERIFY(fresh && fresh != symbol);
			names << fresh->name();
		}
		QCOMPARE(names, QStringList({QStringLiteral("plug_4p"), QStringLiteral("socket_4p")}));
	}

	void survivesSavingAndOpeningAgain()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("assigned.qet"));
		{
			QETProject project;
			Diagram *folio = project.addNewDiagram();
			const QString drawing = define(project, QStringLiteral("plain"), QStringLiteral("simple"), 2);
			Element *symbol = place(folio, drawing, QStringLiteral("K1"), QPointF(100, 100));
			Element *neighbour = place(folio, define(project, QStringLiteral("other"), QStringLiteral("simple"), 2),
									   QStringLiteral("X1"), QPointF(100, 300));
			folio->addItem(new Conductor(symbol->terminals().at(0), neighbour->terminals().at(0)));
			const DeviceType type = contactor();
			project.setDeviceType(type);
			const auto device = DeviceTypeAssign::deviceOf(symbol, type);
			QVERIFY(DeviceTypeAssign::apply(symbol, device, own(DeviceTypeAssign::choices(symbol, device), 0, 0)));
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		QETProject again(path);
		again.loadFolios();
		Diagram *folio = again.diagrams().first();
		Element *k1 = nullptr;
		for (Element *element : folio->elements())
			if (element->elementInformations().value(QStringLiteral("label")).toString() == QLatin1String("K1"))
				k1 = element;
		QVERIFY(k1);
		QCOMPARE(pins(k1), QStringList({QStringLiteral("A1"), QStringLiteral("A2")}));
		QCOMPARE(k1->conductors().size(), 1);
		QCOMPARE(k1->linkType(), Element::Master);
	}

	void thePanelOffersItOnceTheTypeIsKnown()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *symbol = place(folio, define(project, QStringLiteral("plain"), QStringLiteral("simple"), 2),
								QStringLiteral("K1"), QPointF(100, 100));
		const DeviceType type = contactor();
		project.setDeviceType(type);
		DiagramContext info = symbol->elementInformations();
		info.addValue(QStringLiteral("device_type"), type.name);
		symbol->setElementInformations(info);

		ElementArticlesWidget with_type(symbol);
		with_type.updateUi();
		auto *button = with_type.findChild<QPushButton *>(QStringLiteral("deviceTypeSymbolButton"));
		QVERIFY(button);
		QVERIFY(!button->isHidden());

		info.addValue(QStringLiteral("device_type"), QStringLiteral("NO SUCH TYPE"));
		symbol->setElementInformations(info);
		ElementArticlesWidget without(symbol);
		without.updateUi();
		QVERIFY(without.findChild<QPushButton *>(QStringLiteral("deviceTypeSymbolButton"))->isHidden());
	}

		//The buttons of the Parts tab may replace the symbol, and the window
		//showing it closes: what was typed on its other tabs is kept
	void theButtonsKeepWhatIsTypedOnTheOtherTabs_data()
	{
		QTest::addColumn<QString>("button_name");
		QTest::newRow("set this symbol") << QStringLiteral("deviceTypeSymbolButton");
		QTest::newRow("change the type") << QStringLiteral("deviceTypeChangeButton");
	}

	void theButtonsKeepWhatIsTypedOnTheOtherTabs()
	{
		QFETCH(QString, button_name);
		const auto field = [](QWidget *in, const QString &key) {
			for (ElementInfoPartWidget *row : in->findChildren<ElementInfoPartWidget *>())
				if (row->key() == key) return row;
			return static_cast<ElementInfoPartWidget *>(nullptr);
		};
		const bool choose = button_name == QLatin1String("deviceTypeSymbolButton");
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *symbol = place(folio, define(project, QStringLiteral("coil"), QStringLiteral("master"), 2),
								QString(), QPointF(100, 100));
		const DeviceType type = contactor();
		project.setDeviceType(type);

		auto *dialog = new QDialog;
		auto *properties = new ElementPropertiesWidget(symbol, dialog);
		auto *label = field(properties, QStringLiteral("label"));
		auto *model = field(properties, QStringLiteral("device_type"));
		auto *button = properties->findChild<QPushButton *>(button_name);
		QVERIFY(label && model && button);
		label->setText(QStringLiteral("K99"));
		model->setText(type.name);
		QVERIFY(symbol->elementInformations().value(QStringLiteral("label")).toString().isEmpty());

			//The menu of the parts, or the list of the types
		bool answered = false;
		QTimer::singleShot(0, dialog, [&answered, choose]() {
			if (choose) {
				auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
				if (!menu) return;
				answered = true;
				menu->setActiveAction(menu->actions().constFirst());
				QTest::keyClick(menu, Qt::Key_Return);
			} else if (auto *chooser = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
				answered = true;
				chooser->reject();
			}
		});
		button->click();
		QVERIFY(answered);

		Element *now = nullptr;
		for (Element *element : folio->elements()) now = element;
		QVERIFY(now);
		if (choose) {
			QVERIFY(now != symbol);
			QCOMPARE(pins(now), QStringList({QStringLiteral("A1"), QStringLiteral("A2")}));
		}
		QCOMPARE(now->elementInformations().value(QStringLiteral("device_type")).toString(), type.name);
		QCOMPARE(now->elementInformations().value(QStringLiteral("label")).toString(), QStringLiteral("K99"));
		delete dialog;

		while (project.undoStack()->canUndo()) project.undoStack()->undo();
		QCOMPARE(folio->elements().size(), 1);
		QVERIFY(symbol->elementInformations().value(QStringLiteral("label")).toString().isEmpty());
	}

		//A Device type field naming a type of the user's library (a part
		//picked from the material file may set it) brings the type into
		//the project in the same undo step as the information
	void aTypeOfTheLibraryComesIntoTheProject()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *symbol = place(folio, define(project, QStringLiteral("coil"), QStringLiteral("master"), 2),
								QStringLiteral("K1"), QPointF(100, 100));
		DeviceType type = contactor();
		type.name = QStringLiteral("LIBRARY CONTACTOR");
		QVERIFY(DeviceTypeLibrary::save(type));
		QVERIFY(project.deviceType(type.name).isNull());

		ElementArticlesWidget widget(symbol);
		widget.updateUi();
		ElementInfoPartWidget *model = nullptr;
		for (ElementInfoPartWidget *row : widget.findChildren<ElementInfoPartWidget *>())
			if (row->key() == QLatin1String("device_type")) model = row;
		QVERIFY(model);
		model->setText(type.name);
		QUndoCommand *undo = widget.associatedUndo();
		QVERIFY(undo);
		project.undoStack()->push(undo);
		QCOMPARE(symbol->elementInformations().value(QStringLiteral("device_type")).toString(), type.name);
		QVERIFY(!project.deviceType(type.name).isNull());

		project.undoStack()->undo();
		QVERIFY(project.deviceType(type.name).isNull());
		QVERIFY(symbol->elementInformations().value(QStringLiteral("device_type")).toString().isEmpty());

			//A device type set before, whose type never reached the project:
			//the next apply brings it, with no field changed
		DiagramContext info = symbol->elementInformations();
		info.addValue(QStringLiteral("device_type"), type.name);
		symbol->setElementInformations(info);
		ElementArticlesWidget again(symbol);
		again.updateUi();
		QUndoCommand *bring = again.associatedUndo();
		QVERIFY(bring);
		project.undoStack()->push(bring);
		QVERIFY(!project.deviceType(type.name).isNull());
		QVERIFY(DeviceTypeLibrary::remove(type.name));
	}

	void terminalsWhichDoNotFitAreNotOffered()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *symbol = place(folio, define(project, QStringLiteral("three"), QStringLiteral("simple"), 3),
								QStringLiteral("K1"), QPointF(100, 100));
		QVERIFY(symbol);
		const DeviceType type = contactor();
		const auto device = DeviceTypeAssign::deviceOf(symbol, type);
		const auto choices = DeviceTypeAssign::choices(symbol, device);
		QVERIFY(!own(choices, 0, 0).possible);
		QVERIFY(!own(choices, 0, 0).reason.isEmpty());
	}

	void aWiredSymbolKeepsItsWiresOrIsLeftAlone()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		const QString two = define(project, QStringLiteral("plain"), QStringLiteral("simple"), 2);
		const QString other = define(project, QStringLiteral("other"), QStringLiteral("simple"), 2);
		const QString four = define(project, QStringLiteral("fourway"), QStringLiteral("simple"), 4,
									{QStringLiteral("A1"), QStringLiteral("A2"), QStringLiteral("X1"), QStringLiteral("X2")});
		Element *symbol = place(folio, two, QStringLiteral("K1"), QPointF(100, 100));
		Element *neighbour = place(folio, other, QStringLiteral("X1"), QPointF(100, 300));
		folio->addItem(new Conductor(symbol->terminals().at(0), neighbour->terminals().at(0)));
		DeviceType type = contactor(four);
		project.setDeviceType(type);

		const auto device = DeviceTypeAssign::deviceOf(symbol, type);
		const auto choices = DeviceTypeAssign::choices(symbol, device);
		DeviceTypeAssign::Choice theirs;
		for (const auto &choice : choices)
			if (choice.part == 0 && !choice.own_drawing) theirs = choice;
		QVERIFY(theirs.part == 0);
		QString error;
		const int steps = folio->undoStack().count();
		QVERIFY(!DeviceTypeAssign::apply(symbol, device, theirs, &error));
		QVERIFY(!error.isEmpty());
		QVERIFY(folio->elements().contains(symbol));
		QCOMPARE(folio->conductors().size(), 1);
		QCOMPARE(folio->undoStack().count(), steps);
	}

		/// The drawing of the type has as many terminals, but electrical
		/// ones where the symbol has nozzles: its pipe has nowhere to go
	void aPipeDoesNotGoToAnElectricalTerminal()
	{
		for (const bool piped : {true, false}) {
			QETProject project;
			Diagram *folio = project.addNewDiagram();
			const QString vessel = define(project, QStringLiteral("vessel"), QStringLiteral("simple"), 2,
										  {}, QStringLiteral("pipe"));
			const QString coil = define(project, QStringLiteral("coil"), QStringLiteral("simple"), 2,
										{QStringLiteral("A1"), QStringLiteral("A2")});
			Element *symbol = place(folio, vessel, QStringLiteral("K1"), QPointF(100, 100));
			Element *neighbour = place(folio, vessel, QStringLiteral("X1"), QPointF(100, 300));
			QVERIFY(symbol && neighbour);
			if (piped)
				folio->addItem(new Conductor(symbol->terminals().at(0), neighbour->terminals().at(0)));
			DeviceType type = contactor(coil);
			project.setDeviceType(type);

			const auto device = DeviceTypeAssign::deviceOf(symbol, type);
			DeviceTypeAssign::Choice theirs;
			for (const auto &choice : DeviceTypeAssign::choices(symbol, device))
				if (choice.part == 0 && !choice.own_drawing) theirs = choice;
			QCOMPARE(theirs.part, 0);
			QString error;
			Element *fresh = DeviceTypeAssign::apply(symbol, device, theirs, &error);
			QCOMPARE(fresh == nullptr, piped);
			QCOMPARE(error.isEmpty(), !piped);
			QCOMPARE(folio->elements().contains(symbol), piped);
			QCOMPARE(folio->conductors().size(), piped ? 1 : 0);
		}
	}

		// The two ends of the line count: a signal line does not go to a
		// nozzle; the line an older version drew from a signal terminal to a
		// nozzle does, since it then joins two nozzles
	void aSignalLineDoesNotGoToANozzle()
	{
		for (const bool to_signal : {true, false}) {
			QETProject project;
			Diagram *folio = project.addNewDiagram();
			const QStringList names {QStringLiteral("A1"), QStringLiteral("A2")};
			const QString sensor = define(project, QStringLiteral("sensor"), QStringLiteral("simple"), 2,
										  {}, QStringLiteral("signal"));
			const QString pump = define(project, QStringLiteral("pump"), QStringLiteral("simple"), 2,
										names, QStringLiteral("pipe"));
			const QString other = define(project, QStringLiteral("other"), QStringLiteral("simple"), 2,
										 {}, to_signal ? QStringLiteral("signal") : QStringLiteral("pipe"));
			Element *symbol = place(folio, sensor, QStringLiteral("K1"), QPointF(100, 100));
			Element *neighbour = place(folio, other, QStringLiteral("X1"), QPointF(100, 300));
			QVERIFY(symbol && neighbour);
			folio->addItem(new Conductor(symbol->terminals().at(0), neighbour->terminals().at(0)));
			DeviceType type = contactor(pump);
			project.setDeviceType(type);

			const auto device = DeviceTypeAssign::deviceOf(symbol, type);
			DeviceTypeAssign::Choice theirs;
			for (const auto &choice : DeviceTypeAssign::choices(symbol, device))
				if (choice.part == 0 && !choice.own_drawing) theirs = choice;
			QCOMPARE(theirs.part, 0);
			QString error;
			Element *fresh = DeviceTypeAssign::apply(symbol, device, theirs, &error);
			QCOMPARE(fresh == nullptr, to_signal);
			QCOMPARE(folio->conductors().size(), 1);
		}
	}

		// A wire an older version joined to a nozzle does not keep the symbol
		// at its other end from taking a drawing of the type
	void anOlderWireOnANozzleStays()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		const QStringList names {QStringLiteral("A1"), QStringLiteral("A2")};
		const QString plain = define(project, QStringLiteral("plain"), QStringLiteral("simple"), 2);
		const QString coil = define(project, QStringLiteral("coil"), QStringLiteral("simple"), 2, names);
		const QString vessel = define(project, QStringLiteral("vessel"), QStringLiteral("simple"), 2,
									  {}, QStringLiteral("pipe"));
		Element *symbol = place(folio, plain, QStringLiteral("K1"), QPointF(100, 100));
		Element *neighbour = place(folio, vessel, QStringLiteral("X1"), QPointF(100, 300));
		QVERIFY(symbol && neighbour);
		folio->addItem(new Conductor(symbol->terminals().at(0), neighbour->terminals().at(0)));
		DeviceType type = contactor(coil);
		project.setDeviceType(type);

		const auto device = DeviceTypeAssign::deviceOf(symbol, type);
		DeviceTypeAssign::Choice theirs;
		for (const auto &choice : DeviceTypeAssign::choices(symbol, device))
			if (choice.part == 0 && !choice.own_drawing) theirs = choice;
		QCOMPARE(theirs.part, 0);
		QString error;
		QVERIFY2(DeviceTypeAssign::apply(symbol, device, theirs, &error), qPrintable(error));
		QCOMPARE(folio->conductors().size(), 1);
	}

	void aContactChoosesNoOrNcAndLinksToItsCoil()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		const QString coil_drawing = define(project, QStringLiteral("coil"), QStringLiteral("master"), 2,
											{QStringLiteral("A1"), QStringLiteral("A2")});
		const QString contact_drawing = define(project, QStringLiteral("contact"), QStringLiteral("simple"), 2);
		Element *coil = place(folio, coil_drawing, QStringLiteral("K1"), QPointF(100, 100));
		Element *contact = place(folio, contact_drawing, QStringLiteral("K1"), QPointF(300, 100));
		QVERIFY(coil && contact);
		DiagramContext info = coil->elementInformations();
		info.addValue(QStringLiteral("device_type"), QStringLiteral("CONTR"));
		coil->setElementInformations(info);
		const DeviceType type = contactor(coil_drawing);
		project.setDeviceType(type);

		const auto device = DeviceTypeAssign::deviceOf(contact, type);
		const auto choices = DeviceTypeAssign::choices(contact, device);
		const auto nc = own(choices, 1, 1);
		QVERIFY(nc.possible);
		QVERIFY2(nc.text.contains(QStringLiteral("NC")), qPrintable(nc.text));
		QString error;
		Element *fresh = DeviceTypeAssign::apply(contact, device, nc, &error);
		QVERIFY2(fresh, qPrintable(error));
		QCOMPARE(pins(fresh), QStringList({QStringLiteral("21"), QStringLiteral("22")}));
		QCOMPARE(fresh->linkType(), Element::Slave);
		QVERIFY(fresh->linkedElements().contains(coil));
	}

		//A symbol already drawn with the part's terminals is kept, but is
		//still made of the type: it takes the type and its data
	void aSymbolWithThePartsPinsTakesTheType()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		Element *symbol = place(folio, define(project, QStringLiteral("coil"), QStringLiteral("master"), 2,
											  {QStringLiteral("A1"), QStringLiteral("A2")}),
								QStringLiteral("K1"), QPointF(100, 100));
		QVERIFY(symbol);
		DeviceType type = contactor();
		type.informations << qMakePair(QStringLiteral("label"), QStringLiteral("not this one"));
		project.setDeviceType(type);
		const DiagramContext before = symbol->elementInformations();
		const int unchanged = folio->undoStack().count();

		const auto device = DeviceTypeAssign::deviceOf(symbol, type);
		QCOMPARE(DeviceTypeAssign::apply(symbol, device, own(DeviceTypeAssign::choices(symbol, device), 0, 0)), symbol);
		QCOMPARE(symbol->elementInformations().value(QStringLiteral("device_type")).toString(), type.name);
		QCOMPARE(symbol->elementInformations().value(QStringLiteral("model")).toString(), QStringLiteral("CONTR"));
		QCOMPARE(symbol->elementInformations().value(QStringLiteral("label")).toString(), QStringLiteral("K1"));

			//One undo step, and none when there is nothing left to give
		const int steps = folio->undoStack().count();
		QCOMPARE(steps, unchanged + 1);
		const auto again = DeviceTypeAssign::deviceOf(symbol, type);
		QCOMPARE(DeviceTypeAssign::apply(symbol, again, own(DeviceTypeAssign::choices(symbol, again), 0, 0)), symbol);
		QCOMPARE(folio->undoStack().count(), steps);
		folio->undoStack().undo();
		QVERIFY(symbol->elementInformations() == before);
	}

	void aContactWithThePartsPinsLinksToItsCoil()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		const QString coil_drawing = define(project, QStringLiteral("coil"), QStringLiteral("master"), 2,
											{QStringLiteral("A1"), QStringLiteral("A2")});
		Element *coil = place(folio, coil_drawing, QStringLiteral("K1"), QPointF(100, 100));
		QVERIFY(coil);
		DiagramContext info = coil->elementInformations();
		info.addValue(QStringLiteral("device_type"), QStringLiteral("CONTR"));
		coil->setElementInformations(info);
		const DeviceType type = contactor(coil_drawing);
		project.setDeviceType(type);
			//The type's own contact, 13-14, put on the folio by hand
		const auto device = DeviceTypeCheck::checkDevice(coil);
		const ElementsLocation drawing = DeviceTypePlacement::symbolFor(device, 1, 0,
				ElementsLocation(define(project, QStringLiteral("contact"), QStringLiteral("slave"), 2), &project));
		Element *contact = place(folio, drawing.toString(), QStringLiteral("K1"), QPointF(300, 100));
		QVERIFY(contact);
		QVERIFY(contact->linkedElements().isEmpty());

		const auto now = DeviceTypeAssign::deviceOf(contact, type);
		const auto no = own(DeviceTypeAssign::choices(contact, now), 1, 0);
		QVERIFY(no.possible);
		const int steps = folio->undoStack().count();
		QCOMPARE(DeviceTypeAssign::apply(contact, now, no), contact);
		QVERIFY(contact->linkedElements().contains(coil));
		QCOMPARE(folio->undoStack().count(), steps + 1);
		folio->undoStack().undo();
		QVERIFY(contact->linkedElements().isEmpty());
		folio->undoStack().redo();
		QVERIFY(contact->linkedElements().contains(coil));
	}

	void aMasterKeepsItsContacts()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		const QString coil_drawing = define(project, QStringLiteral("coil"), QStringLiteral("master"), 2);
		const QString contact_drawing = define(project, QStringLiteral("contact"), QStringLiteral("slave"), 2,
											   {QStringLiteral("13"), QStringLiteral("14")});
		Element *coil = place(folio, coil_drawing, QStringLiteral("K1"), QPointF(100, 100));
		Element *contact = place(folio, contact_drawing, QString(), QPointF(300, 100));
		QVERIFY(coil && contact);
		coil->linkToElement(contact);
		QVERIFY(contact->linkedElements().contains(coil));
		const DeviceType type = contactor();
		project.setDeviceType(type);

		const auto device = DeviceTypeAssign::deviceOf(coil, type);
		Element *fresh = DeviceTypeAssign::apply(coil, device, own(DeviceTypeAssign::choices(coil, device), 0, 0));
		QVERIFY(fresh && fresh != coil);
		QVERIFY(contact->linkedElements().contains(fresh));

			//One step back gives the coil and its link
		folio->undoStack().undo();
		QVERIFY(folio->elements().contains(coil));
		QVERIFY(contact->linkedElements().contains(coil));
	}
};

QTEST_MAIN(tst_devicetypeassign)
#include "tst_devicetypeassign.moc"
