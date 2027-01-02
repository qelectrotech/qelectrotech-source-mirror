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
#include "diagramevent/diagrameventaddelement.h"
#include "diagramevent/diagrameventaddmacro.h"
#include "devicetype/devicetype.h"
#include "devicetype/devicetypeplacement.h"
#include "ElementsCollection/elementcollectionhandler.h"
#include "ElementsCollection/elementpickerpopup.h"
#include "ElementsCollection/elementscollectionwidget.h"
#include "autoconnect.h"
#include "bomexport.h"
#include "elementdialog.h"
#include "materiallist/materiallist.h"
#include "materiallist/materialselectiondialog.h"
#include "materiallist/partplacement.h"
#include "panel/panelbuilder.h"
#include "panel/panellayout.h"
#include "projectcheck.h"
#include "projectcheck/checksettings.h"
#include "projectcheck/livecheck.h"
#include "devicetype/devicetypecheck.h"
#include "factory/elementfactory.h"
#include "properties/terminallabel.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/structureboxitem.h"
#include "qetgraphicsitem/terminal.h"
#include "qfilenameedit.h"
#include "qetgraphicsitem/terminalelement.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/terminalstripautoimport.h"
#include "qetinformation.h"
#include "qetproject.h"
#include "shortcutbarsettings.h"
#include "ui/partspaneldockwidget.h"
#include "ui/devicetypechooser.h"
#include "undocommand/changeelementinformationcommand.h"
#include "ui/placelabelpartdialog.h"
#include "utils/qetsettings.h"
#include "qetapptest.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QDialogButtonBox>
#include <QDropEvent>
#include <QGraphicsSceneMouseEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardItemModel>
#include <QTimer>
#include <QToolButton>
#include <QMenu>
#include <QToolButton>
#include <QTreeView>
#include <QTreeWidget>
#include <QUndoStack>
#include <QUuid>

/**
	A part of the materials lists placed on a folio: from the list's
	manager, the shortcut bar and the Parts panel.
*/
class tst_partplacement : public QObject
{
	Q_OBJECT

	private slots:
		void initTestCase();
		void init();
		void whyAPartCannotBePlaced();
		void headComesFirst();
		void projectTypeWithAnOldSymbolPath();
		void placedInOneStep();
		void placedPartKnowsItsSymbol();
		void otherProjectsKnowItToo();
		void lastCommandPlacesThePartAgain();
		void everyClickPlacesThePart();
		void withoutPartNothingChanges();
		void idsNameParts();
		void duplicateHasItsOwnId();
		void managerPlaces();
		void doubleClickStillEdits();
		void symbolFirst();
		void symbolOnThePointerIsNotSaved();
		void contactsComeWithThePart();
		void secondCoilIsADuplicate();
		void drawnSymbolsAreFoundFirst();
		void secondSymbolJoinsTheDevice();
		void lampOfAPlacedPart();
		void severalPartsForOneDevice();
		void anotherPartReplacesTheFirst();
		void suggestionIsTheLineChosen();
		void terminalsJoinTheirStrip();
		void partOfAnotherTypeIsFound();
		void labelOfAnotherDeviceIsAsked();
		void takenTerminalIsAsked();
		void unknownPartIsAsked();
		void placedTerminalHasItsSides();
		void aRowIsAskedOnce();
		void aRowFollowsItsFirstLabel();
		void freeLabelIsFreeEverywhere();
		void numberedTerminalJoinsItsStrip();
		void stripIsTheOneCountedIn();
		void importKeepsToTheseStrips();
		void sortedStripsKeepTheirTerminals();
		void joiningAsksForTheNumber_data();
		void joiningAsksForTheNumber();
		void bothSettingsKeepThePlants();
		void everySymbolToFinishIsShown();
		void contactReadsTheOtherWayRound();
		void ordersAddUpTheParts();
		void partOnThePanel();
		void shortcutBar();
		void panelFindsParts();
		void panelFollowsTheLists();
		void panelDrag();

	private:
		static MaterialRecord part(const QString &number);
		static void click(Diagram *folio, const QPointF &pos);
		static QList<Element *> placed(Diagram *folio);
		static QStringList pins(Element *element);
		static QString info(Element *element, const QString &key);
		static void selectRow(QTreeWidget *tree, const QString &number);

		QTemporaryDir m_dir;
};

namespace
{
	void writeSymbol(const QString &name, const QString &link, const QString &kinds, int terminals,
					 bool top = false)
	{
		QString drawn;
		for (int i = 0 ; i < terminals ; ++i)
			drawn += QStringLiteral("<terminal x=\"%1\" y=\"20\" orientation=\"s\" uuid=\"%2\" name=\"t%3\"/>")
					.arg(i * 10).arg(QUuid::createUuid().toString()).arg(i);
		if (top)
			drawn += QStringLiteral("<terminal x=\"0\" y=\"-20\" orientation=\"n\" uuid=\"%1\" name=\"top\"/>")
					.arg(QUuid::createUuid().toString());
		QFile file(QETApp::customElementsDir() + QLatin1Char('/') + name + QStringLiteral(".elmt"));
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write(QStringLiteral(
			"<definition type=\"element\" version=\"0.100\" link_type=\"%1\" width=\"80\" height=\"60\" "
			"hotspot_x=\"10\" hotspot_y=\"20\"><uuid uuid=\"%2\"/><names><name lang=\"en\">%3</name></names>"
			"%4<description><line x1=\"0\" y1=\"-10\" x2=\"0\" y2=\"10\"/>%5</description></definition>")
			.arg(link, QUuid::createUuid().toString(), name, kinds, drawn).toUtf8());
	}

		/// The symbol @p name put on @p folio, of any project
	Element *drawnOn(Diagram *folio, const QString &name, qreal x)
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("custom://%1.elmt").arg(name)), nullptr, &state);
		if (state || !element) return nullptr;
		folio->addItem(element);
		element->setPos(x, 200);
		return element;
	}

	void setPlant(Diagram *folio, const QString &plant)
	{
		TitleBlockProperties title = folio->border_and_titleblock.exportTitleBlock();
		title.plant = plant;
		folio->border_and_titleblock.importTitleBlock(title);
	}

	DeviceType::Part drawn(const QString &role, const QString &kind, const QString &symbol,
						   const QStringList &pins)
	{
		DeviceType::Part part;
		part.role = role;
		part.kind = kind;
		DeviceType::Symbol way;
		way.location = QStringLiteral("custom://") + symbol + QStringLiteral(".elmt");
		way.pins = pins;
		part.symbols << way;
		return part;
	}

	void saveType(const QString &name, const QList<DeviceType::Part> &parts)
	{
		DeviceType type;
		type.name = name;
		type.names.insert(QStringLiteral("en"), name);
		type.parts = parts;
		QVERIFY(DeviceTypeLibrary::save(type));
	}
}

void tst_partplacement::initTestCase()
{
	QETProject::setBackupEnabled(false);
	QVERIFY(m_dir.isValid());
	QVERIFY(QDir().mkpath(QETApp::customElementsDir()));
	writeSymbol(QStringLiteral("pp_coil"), QStringLiteral("master"),
				QStringLiteral("<kindInformations><kindInformation name=\"type\">coil</kindInformation></kindInformations>"), 2);
	writeSymbol(QStringLiteral("pp_contact"), QStringLiteral("slave"),
				QStringLiteral("<kindInformations><kindInformation name=\"type\">simple</kindInformation>"
							   "<kindInformation name=\"state\">NO</kindInformation></kindInformations>"), 2);
	writeSymbol(QStringLiteral("pp_term"), QStringLiteral("terminal"),
				QStringLiteral("<kindInformations><kindInformation name=\"type\">generic</kindInformation>"
							   "<kindInformation name=\"function\">generic</kindInformation></kindInformations>"), 2);
	writeSymbol(QStringLiteral("pp_one"), QStringLiteral("simple"), QString(), 1);
	writeSymbol(QStringLiteral("pp_through"), QStringLiteral("terminal"),
				QStringLiteral("<kindInformations><kindInformation name=\"type\">generic</kindInformation>"
							   "<kindInformation name=\"function\">generic</kindInformation></kindInformations>"), 1, true);
	writeSymbol(QStringLiteral("pp_box"), QStringLiteral("simple"), QString(), 4);
		//The contact is listed before the coil, with as many pins
	saveType(QStringLiteral("PP-CONTACTOR"),
			 {drawn(QStringLiteral("slave"), QStringLiteral("simple"), QStringLiteral("pp_contact"),
					{QStringLiteral("13"), QStringLiteral("14")}),
			  drawn(QStringLiteral("master"), QStringLiteral("coil"), QStringLiteral("pp_coil"),
					{QStringLiteral("A1"), QStringLiteral("A2")})});
	saveType(QStringLiteral("PP-SENSOR"),
			 {drawn(QStringLiteral("simple"), QStringLiteral("simple"), QStringLiteral("pp_box"),
					{QStringLiteral("1"), QStringLiteral("4"), QStringLiteral("2"), QStringLiteral("3")})});
	writeSymbol(QStringLiteral("pp_no"), QStringLiteral("simple"), QString(), 2);
	writeSymbol(QStringLiteral("pp_nc"), QStringLiteral("simple"), QString(), 2);
	const auto contact = [](const QString &symbol, const QString &one, const QString &two) {
		return drawn(QStringLiteral("simple"), QStringLiteral("simple"), symbol, {one, two});
	};
	saveType(QStringLiteral("PP-SWITCH"),
			 {contact(QStringLiteral("pp_nc"), QStringLiteral("11"), QStringLiteral("12")),
			  contact(QStringLiteral("pp_nc"), QStringLiteral("21"), QStringLiteral("22")),
			  contact(QStringLiteral("pp_no"), QStringLiteral("33"), QStringLiteral("34"))});
	writeSymbol(QStringLiteral("pp_lamp"), QStringLiteral("simple"), QString(), 2);
	saveType(QStringLiteral("PP-LIT"),
			 {contact(QStringLiteral("pp_no"), QStringLiteral("13"), QStringLiteral("14")),
			  contact(QStringLiteral("pp_no"), QStringLiteral("23"), QStringLiteral("24")),
			  contact(QStringLiteral("pp_lamp"), QStringLiteral("X1"), QStringLiteral("X2"))});
	saveType(QStringLiteral("PP-MISSING"),
			 {drawn(QStringLiteral("simple"), QStringLiteral("simple"), QStringLiteral("pp_nowhere"),
					{QStringLiteral("1")})});
		//Its coil is missing: its contact does not stand for it
	saveType(QStringLiteral("PP-HEADLESS"),
			 {drawn(QStringLiteral("slave"), QStringLiteral("simple"), QStringLiteral("pp_contact"),
					{QStringLiteral("13"), QStringLiteral("14")}),
			  drawn(QStringLiteral("master"), QStringLiteral("coil"), QStringLiteral("pp_nowhere"),
					{QStringLiteral("A1"), QStringLiteral("A2")})});

	const auto write = [this](const QString &name, const QByteArray &content) {
		QFile file(m_dir.filePath(name));
		return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
	};
	QVERIFY(write(QStringLiteral("own.csv"),
		"manufacturer;manufacturer_reference;description;device_type;voltage_rating;category\n"
		"Acme;CON-9;Contactor 9 A;PP-CONTACTOR;24 V;contactor\n"
		"Acme;NOTYPE;Bracket;;;accessory\n"
		"Acme;UNKNOWN;Thing;PP-NONE;;other\n"
		"Acme;MISSING;Thing;PP-MISSING;;other\n"
		"Acme;HEADLESS;Contactor;PP-HEADLESS;;contactor\n"));
	QVERIFY(write(QStringLiteral("library.csv"),
		"manufacturer;manufacturer_reference;description;device_type;category\n"
		"ifm;SM 7/0%1;Flow sensor;PP-SENSOR;Flow sensors\n"
		"ifm;SWITCH;Pull switch;PP-SWITCH;Limit switches\n"));
	MaterialList::setConfiguredPath(m_dir.filePath(QStringLiteral("own.csv")));
	MaterialList::setOtherLists({{m_dir.filePath(QStringLiteral("library.csv")),
								  QStringLiteral("Library"), true}});
	QVERIFY(QetAppTest::view());
}

void tst_partplacement::init()
{
	ShortcutBarSettings::setIds(ShortcutBarSettings::Canvas,
								ShortcutBarSettings::defaultIds(ShortcutBarSettings::Canvas));
	Diagram *folio = QetAppTest::diagram();
	folio->clearEventInterface();
	while (folio->undoStack().canUndo()) folio->undoStack().undo();
	QVERIFY(placed(folio).isEmpty());
}

MaterialRecord tst_partplacement::part(const QString &number)
{
	for (const MaterialRecord &record : PartPlacement::parts().records)
		if (record.value(QStringLiteral("manufacturer_reference")) == number) return record;
	return MaterialRecord();
}

void tst_partplacement::click(Diagram *folio, const QPointF &pos)
{
	auto *event = qobject_cast<DiagramEventAddElement *>(folio->eventInterface());
	QVERIFY(event && event->isRunning());
	QGraphicsSceneMouseEvent move(QEvent::GraphicsSceneMouseMove);
	move.setScenePos(pos);
	event->mouseMoveEvent(&move);
	QGraphicsSceneMouseEvent release(QEvent::GraphicsSceneMouseRelease);
	release.setButton(Qt::LeftButton);
	release.setScenePos(pos);
	event->mouseReleaseEvent(&release);
}

	/// The elements of @p folio, without the one following the mouse
QList<Element *> tst_partplacement::placed(Diagram *folio)
{
	QList<Element *> list = folio->elements();
	if (auto *event = qobject_cast<DiagramEventAddElement *>(folio->eventInterface()))
		list.removeAll(event->pendingElement());
	return list;
}

QStringList tst_partplacement::pins(Element *element)
{
	QStringList names;
	for (Terminal *terminal : element->terminals()) names << terminal->baseName();
	names.sort();
	return names;
}

QString tst_partplacement::info(Element *element, const QString &key)
{
	return element->elementInformations().value(key).toString();
}

void tst_partplacement::selectRow(QTreeWidget *tree, const QString &number)
{
	const auto items = tree->findItems(number, Qt::MatchContains | Qt::MatchRecursive, 0)
			+ tree->findItems(number, Qt::MatchContains | Qt::MatchRecursive, 1);
	QVERIFY2(!items.isEmpty(), qPrintable(number));
	tree->setCurrentItem(items.first());
}

void tst_partplacement::whyAPartCannotBePlaced()
{
	QVERIFY(PartPlacement::drawingOf(part(QStringLiteral("CON-9"))).reason.isEmpty());
	QVERIFY(PartPlacement::drawingOf(part(QStringLiteral("CON-9"))).isPossible());
	const QMap<QString, QString> says = {
		{QStringLiteral("NOTYPE"), QStringLiteral("NOTYPE")},
		{QStringLiteral("UNKNOWN"), QStringLiteral("PP-NONE")},
		{QStringLiteral("MISSING"), QStringLiteral("custom://pp_nowhere.elmt")},
		{QStringLiteral("HEADLESS"), QStringLiteral("custom://pp_nowhere.elmt")}};
	for (auto it = says.cbegin() ; it != says.cend() ; ++it) {
		const auto drawing = PartPlacement::drawingOf(part(it.key()));
		QVERIFY(!drawing.isPossible());
		QVERIFY2(drawing.reason.contains(it.value()), qPrintable(drawing.reason));
		QVERIFY(PartPlacement::icon(part(it.key())).isNull());
		QString reason;
		QVERIFY(!PartPlacement::begin(part(it.key()), QetAppTest::diagram(), QPointF(), &reason));
		QCOMPARE(reason, drawing.reason);
	}
}

void tst_partplacement::headComesFirst()
{
	QCOMPARE(PartPlacement::drawingOf(part(QStringLiteral("CON-9"))).part, 1);
	QVERIFY(!PartPlacement::icon(part(QStringLiteral("CON-9"))).isNull());
}

void tst_partplacement::projectTypeWithAnOldSymbolPath()
{
		//The library's folder was renamed since the project took the type
	QETProject project;
	DeviceType old = DeviceTypeLibrary::load(QStringLiteral("PP-SENSOR"));
	old.parts[0].symbols[0].location = QStringLiteral("custom://before/pp_box.elmt");
	project.setDeviceType(old);
	auto drawing = PartPlacement::drawingOf(part(QStringLiteral("SM 7/0%1")), &project);
	QVERIFY(drawing.isPossible());
	QCOMPARE(DeviceTypePlacement::drawingOf(drawing.type, 0, 0, &project).toString(),
			 QStringLiteral("custom://pp_box.elmt"));

		//With other pins it is another part: not taken
	old.parts[0].symbols[0].pins = QStringList({QStringLiteral("1"), QStringLiteral("2"),
												QStringLiteral("3"), QStringLiteral("5")});
	project.setDeviceType(old);
	drawing = PartPlacement::drawingOf(part(QStringLiteral("SM 7/0%1")), &project);
	QVERIFY(!drawing.isPossible());
	QVERIFY(drawing.reason.contains(QStringLiteral("custom://before/pp_box.elmt")));
}

void tst_partplacement::placedInOneStep()
{
	Diagram *folio = QetAppTest::diagram();
	QVERIFY(QetAppTest::view()->startPartPlacement(part(QStringLiteral("CON-9")), QPointF(100, 100)));
	const int before = folio->undoStack().index();
	click(folio, QPointF(200, 200));
	folio->clearEventInterface();
	QCOMPARE(folio->undoStack().index(), before + 1);
	QCOMPARE(placed(folio).size(), 1);
	Element *coil = placed(folio).first();
	QCOMPARE(coil->linkType(), Element::Master);
	QCOMPARE(pins(coil), QStringList({QStringLiteral("A1"), QStringLiteral("A2")}));
	QCOMPARE(info(coil, QETInformation::ELMT_MANUFACTURER_REF), QStringLiteral("CON-9"));
	QCOMPARE(info(coil, QETInformation::ELMT_MANUFACTURER), QStringLiteral("Acme"));
	QCOMPARE(info(coil, QETInformation::ELMT_DEVICE_TYPE), QStringLiteral("PP-CONTACTOR"));
	QCOMPARE(info(coil, QStringLiteral("voltage_rating")), QStringLiteral("24 V"));
	QVERIFY(!folio->project()->deviceType(QStringLiteral("PP-CONTACTOR")).isNull());

	folio->undoStack().undo();
	QVERIFY(placed(folio).isEmpty());
	QVERIFY(folio->project()->deviceType(QStringLiteral("PP-CONTACTOR")).isNull());
	folio->undoStack().redo();
	QCOMPARE(placed(folio).size(), 1);
	QCOMPARE(info(placed(folio).first(), QETInformation::ELMT_MANUFACTURER_REF), QStringLiteral("CON-9"));
}

	/// What a part's symbol is a copy of goes along to another project:
	/// pasted, dragged from its collection, or through a template
void tst_partplacement::otherProjectsKnowItToo()
{
	Diagram *folio = QetAppTest::diagram();
	QVERIFY(QetAppTest::view()->startPartPlacement(part(QStringLiteral("CON-9")), QPointF(100, 100)));
	click(folio, QPointF(200, 200));
	folio->clearEventInterface();
	QCOMPARE(placed(folio).size(), 1);
	Element *contactor = placed(folio).first();
	const QString origin = QStringLiteral("custom://pp_coil.elmt");
	QCOMPARE(contactor->location().originalPath(), origin);
	const auto known = [](QETProject &project) {
		const auto symbols = placed(project.diagrams().first());
		return symbols.isEmpty() ? QString() : symbols.first()->location().originalPath();
	};

		//Pasted
	QETProject other;
	QETApp::registerProject(&other);
	const auto registered = qScopeGuard([&other]() {QETApp::unregisterProject(&other);});
	Diagram *target = other.addNewDiagram();
	folio->clearSelection();
	contactor->setSelected(true);
	QDomDocument copied = folio->selectionFragment();
	QVERIFY(target->fromXml(copied, QPointF(100, 100), false));
	QCOMPARE(known(other), origin);

		//Dragged from the other project's collection
	QETProject third;
	QETApp::registerProject(&third);
	const auto registered_third = qScopeGuard([&third]() {QETApp::unregisterProject(&third);});
	ElementsLocation symbol = contactor->location();
	QCOMPARE(third.importElement(symbol).originalPath(), origin);

		//Saved as a template, and placed
	bool saved = false;
	QTimer timer;
	QObject::connect(&timer, &QTimer::timeout, &timer, [&saved]() {
			//"The template has been successfully saved"
		if (auto *told = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) told->accept();
		auto *dialog = qobject_cast<ElementDialog *>(QApplication::activeModalWidget());
		if (!dialog || saved) return;
		auto *tree = dialog->findChild<QTreeView *>();
		auto *name = dialog->findChild<QFileNameEdit *>();
		for (int row = 0 ; row < tree->model()->rowCount() ; ++row) {
			tree->setCurrentIndex(tree->model()->index(row, 0));
			name->setText(QStringLiteral("pp_template"));
			if (dialog->location().collectionPath() != QLatin1String("macros://pp_template.qetmak")) continue;
			saved = true;
			dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
			return;
		}
	});
	timer.start(20);
	QVERIFY(QMetaObject::invokeMethod(QetAppTest::view(), "createTemplateFromSelection"));
	timer.stop();
	QVERIFY(saved);
	QETProject fourth;
	QETApp::registerProject(&fourth);
	const auto registered_fourth = qScopeGuard([&fourth]() {QETApp::unregisterProject(&fourth);});
	Diagram *sheet = fourth.addNewDiagram();
	{
		DiagramEventAddMacro placing{ElementsLocation(QStringLiteral("macros://pp_template.qetmak")), sheet, QPointF(50, 50)};
		QVERIFY(placing.isRunning());
		QGraphicsSceneMouseEvent release(QEvent::GraphicsSceneMouseRelease);
		release.setButton(Qt::LeftButton);
		release.setScenePos(QPointF(200, 200));
		placing.mouseReleaseEvent(&release);
	}
	QCOMPARE(known(fourth), origin);
}

	/// A part's symbol is a copy with the part's pins: it keeps the label
	/// letter of the library's, still suits the parts drawn with it, and is
	/// not mistaken for one of another folder with the same file name
void tst_partplacement::placedPartKnowsItsSymbol()
{
	const QString custom = QETApp::customElementsDir();
	for (const char *folder : {"zza", "zzb"}) QVERIFY(QDir(custom).mkpath(QLatin1String(folder)));
	const QString coil = QStringLiteral("<kindInformations><kindInformation name=\"type\">coil</kindInformation></kindInformations>");
	writeSymbol(QStringLiteral("zza/same"), QStringLiteral("master"), coil, 2);
	writeSymbol(QStringLiteral("zzb/same"), QStringLiteral("master"), coil, 2);
	for (const char *folder : {"zza", "zzb"})
		saveType(QStringLiteral("PP-") + QLatin1String(folder),
				 {drawn(QStringLiteral("master"), QStringLiteral("coil"),
						QLatin1String(folder) + QStringLiteral("/same"),
						{QStringLiteral("A1"), QStringLiteral("A2")})});
	QFile labels(custom + QStringLiteral("/qet_labels.xml"));
	QVERIFY(labels.open(QIODevice::WriteOnly));
	labels.write("<labels><category name=\"zza\"><prefix>K</prefix></category>"
				 "<category name=\"zzb\"><prefix>Q</prefix></category></labels>");
	labels.close();

	Diagram *folio = QetAppTest::diagram();
	const auto place = [folio](const QString &type) {
		MaterialRecord record = part(QStringLiteral("CON-9"));
		record.setValue(QStringLiteral("device_type"), type);
		const QList<Element *> before = placed(folio);
		if (QetAppTest::view()->startPartPlacement(record, QPointF(100, 100)))
			click(folio, QPointF(200 + 100 * before.size(), 200));
		folio->clearEventInterface();
		for (Element *element : placed(folio))
			if (!before.contains(element)) return element;
		return static_cast<Element *>(nullptr);
	};
	Element *a = place(QStringLiteral("PP-zza"));
	Element *b = place(QStringLiteral("PP-zzb"));
	QVERIFY(labels.remove());
	QVERIFY(a && b);
	QCOMPARE(a->name(), QStringLiteral("zza/same"));
	QCOMPARE(b->name(), QStringLiteral("zzb/same"));
	QCOMPARE(a->getPrefix(), QStringLiteral("K"));
	QCOMPARE(b->getPrefix(), QStringLiteral("Q"));
		//A second one takes the copy made for the first
	QCOMPARE(place(QStringLiteral("PP-zza"))->location().toString(), a->location().toString());

		//Edited in the project it is still that copy; saved to the user's
		//collection it is a symbol of its own
	ElementsLocation copy = a->location();
	QDomDocument edited;
	edited.appendChild(edited.importNode(copy.xml(), true));
	edited.documentElement().setAttribute(QStringLiteral("width"), 90);
	QVERIFY(copy.setXml(edited));
	QCOMPARE(copy.xml().attribute(QStringLiteral("width")), QStringLiteral("90"));
	QCOMPARE(copy.originalPath(), QStringLiteral("custom://zza/same.elmt"));
	ElementsLocation mine(QStringLiteral("custom://zzb"));
	ElementCollectionHandler handler;
	const ElementsLocation saved = handler.copy(copy, mine);
	QVERIFY(saved.exist());
	QVERIFY(!saved.xml().hasAttribute(QStringLiteral("copy_of")));
	QVERIFY(QFile::remove(saved.fileSystemPath()));
		//Of a symbol of the project: its path there, not with the number
		//the project has in this session
	QetAppTest::view()->startElementPlacement(
				ElementsLocation(QStringLiteral("custom://pp_coil.elmt")), QPointF(100, 100));
	click(folio, QPointF(900, 200));
	folio->clearEventInterface();
	const ElementsLocation named = DeviceTypePlacement::headSymbolFor(folio->project(),
			[]() {
				DeviceType type = DeviceTypeLibrary::load(QStringLiteral("PP-CONTACTOR"));
				type.parts[1].symbols[0].location = QStringLiteral("embed://import/pp_coil.elmt");
				return type;
			}(), 1, 0);
	QCOMPARE(named.originalPath(), QStringLiteral("embed://import/pp_coil.elmt"));

	Element *contactor = place(QStringLiteral("PP-CONTACTOR"));
	QVERIFY(contactor);
	PlaceLabelPartDialog dialog(contactor);
	auto *suits = dialog.findChild<QCheckBox *>(QStringLiteral("placePartSuits"));
	QVERIFY(suits && suits->isEnabled());
		//The type lists its contact first, with as many pins
	contactor = PlaceLabelPartDialog::applyAndPush(contactor, QStringLiteral("K1"),
												   part(QStringLiteral("CON-9")));
	QCOMPARE(pins(contactor), QStringList({QStringLiteral("A1"), QStringLiteral("A2")}));
}

	/// Enter, or "insert last", after a part: that part again, not the
	/// symbol placed before it
void tst_partplacement::lastCommandPlacesThePartAgain()
{
	Diagram *folio = QetAppTest::diagram();
	QetAppTest::view()->startElementPlacement(
				ElementsLocation(QStringLiteral("custom://pp_lamp.elmt")), QPointF(100, 100));
	folio->clearEventInterface();
	QVERIFY(QetAppTest::view()->startPartPlacement(part(QStringLiteral("CON-9")), QPointF(100, 100)));
	folio->clearEventInterface();
	QVERIFY(QMetaObject::invokeMethod(QetAppTest::editor(), "insertLastElement"));
	click(folio, QPointF(200, 200));
	folio->clearEventInterface();
	QCOMPARE(placed(folio).size(), 1);
	QCOMPARE(info(placed(folio).first(), QETInformation::ELMT_MANUFACTURER_REF), QStringLiteral("CON-9"));
}

void tst_partplacement::everyClickPlacesThePart()
{
	Diagram *folio = QetAppTest::diagram();
	const MaterialRecord sensor = part(QStringLiteral("SM 7/0%1"));
	QVERIFY(QetAppTest::view()->startPartPlacement(sensor, QPointF(100, 100)));
	click(folio, QPointF(200, 200));
	click(folio, QPointF(400, 200));
	folio->clearEventInterface();
	QCOMPARE(placed(folio).size(), 2);
	for (Element *element : placed(folio)) {
		QCOMPARE(pins(element), QStringList({QStringLiteral("1"), QStringLiteral("2"),
											 QStringLiteral("3"), QStringLiteral("4")}));
		QCOMPARE(info(element, QETInformation::ELMT_MANUFACTURER_REF), QStringLiteral("SM 7/0%1"));
	}
}

void tst_partplacement::withoutPartNothingChanges()
{
	Diagram *folio = QetAppTest::diagram();
	const int before = folio->undoStack().index();
	QVERIFY(QetAppTest::view()->startElementPlacement(
				ElementsLocation(QStringLiteral("custom://pp_box.elmt")), QPointF(100, 100)));
	click(folio, QPointF(200, 200));
	folio->clearEventInterface();
	QCOMPARE(folio->undoStack().index(), before + 1);
	QCOMPARE(placed(folio).size(), 1);
	QVERIFY(info(placed(folio).first(), QETInformation::ELMT_MANUFACTURER_REF).isEmpty());
	QCOMPARE(pins(placed(folio).first()).first(), QStringLiteral("t0"));
}

void tst_partplacement::idsNameParts()
{
	const MaterialRecord sensor = part(QStringLiteral("SM 7/0%1"));
	const QString id = PartPlacement::idOf(sensor);
	QVERIFY(ShortcutBarSettings::isPart(id));
	QVERIFY(PartPlacement::recordOf(id) == sensor);
	QCOMPARE(PartPlacement::numberOf(id), QStringLiteral("SM 7/0%1"));
	QVERIFY(PartPlacement::recordOf(QStringLiteral("part://Acme/GONE")).values.isEmpty());
	QVERIFY(PartPlacement::recordOf(QStringLiteral("custom://pp_box.elmt")).values.isEmpty());
	QVERIFY(PartPlacement::idOf(MaterialRecord()).isEmpty());
}

	/// "Duplicate" keeps the order number: the copy, pinned or dragged, is
	/// still itself
void tst_partplacement::duplicateHasItsOwnId()
{
	QFile file(MaterialList::configuredPath());
	QVERIFY(file.open(QIODevice::ReadOnly));
	const QByteArray before = file.readAll();
	file.close();
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("manufacturer;manufacturer_reference;designation;device_type\n"
			   "Acme;CON-9;C9;PP-CONTACTOR\nAcme;CON-9;C9/2;PP-SENSOR\n");
	file.close();
	MaterialRecord copy;
	for (const MaterialRecord &record : PartPlacement::parts().records)
		if (record.value(QStringLiteral("designation")) == QLatin1String("C9/2")) copy = record;
	const QString id = PartPlacement::idOf(copy);
	const MaterialRecord found = PartPlacement::recordOf(id);
	const MaterialRecord renamed = PartPlacement::recordOf(QStringLiteral("part://Acme/CON-9/GONE"));
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write(before);
	file.close();
	QCOMPARE(found.value(QStringLiteral("device_type")), QStringLiteral("PP-SENSOR"));
	QCOMPARE(PartPlacement::numberOf(id), QStringLiteral("CON-9"));
	QCOMPARE(renamed.value(QStringLiteral("device_type")), QStringLiteral("PP-CONTACTOR"));
}

void tst_partplacement::managerPlaces()
{
	const QString own = MaterialList::configuredPath();
	{
			//Opened elsewhere, it offers nothing to place
		MaterialSelectionDialog dialog(own);
		QVERIFY(!dialog.findChild<QPushButton *>(QStringLiteral("m_place_btn")));
	}
	MaterialSelectionDialog dialog(own);
	dialog.setManageMode(true);
	dialog.setPlacing(nullptr);
	auto *button = dialog.findChild<QPushButton *>(QStringLiteral("m_place_btn"));
	auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
	QVERIFY(button && tree);
	selectRow(tree, QStringLiteral("CON-9"));
	QVERIFY(!button->isEnabled());
	dialog.setPlacing(QetAppTest::diagram()->project());
	QVERIFY(button->isEnabled());
	button->click();
	QCOMPARE(dialog.result(), int(QDialog::Accepted));
	QVERIFY(dialog.recordToPlace() == part(QStringLiteral("CON-9")));

		//One which cannot be placed: told, and the window stays
	MaterialSelectionDialog other(own);
	other.setManageMode(true);
	other.setPlacing(QetAppTest::diagram()->project());
	selectRow(other.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget")), QStringLiteral("NOTYPE"));
	QString told;
	QTimer::singleShot(0, &other, [&told]() {
		if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
			told = box->text();
			box->accept();
		}
	});
	other.findChild<QPushButton *>(QStringLiteral("m_place_btn"))->click();
	QVERIFY2(told.contains(QStringLiteral("NOTYPE")), qPrintable(told));
	QVERIFY(other.recordToPlace().values.isEmpty());
}

void tst_partplacement::doubleClickStillEdits()
{
	for (const QString &number : {QStringLiteral("CON-9"), QStringLiteral("SM 7/0%1")}) {
		MaterialSelectionDialog dialog(MaterialList::configuredPath());
		dialog.setManageMode(true);
		dialog.setPlacing(QetAppTest::diagram()->project());
		auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("m_tree_widget"));
		selectRow(tree, number);
		emit tree->itemDoubleClicked(tree->currentItem(), 0);
		QVERIFY(dialog.recordToPlace().values.isEmpty());
	}
}

/// The symbol is there first, as in a schematic drawn by function: only the
/// parts it can be are offered, and it takes the pins of its own contact
void tst_partplacement::symbolFirst()
{
	Diagram *folio = QetAppTest::diagram();
	const auto place = [folio](const QString &name) {
		const QList<Element *> before = placed(folio);
		QetAppTest::view()->startElementPlacement(
					ElementsLocation(QStringLiteral("custom://") + name), QPointF(100, 100));
		click(folio, QPointF(200 + 100 * before.size(), 200));
		folio->clearEventInterface();
		for (Element *element : placed(folio))
			if (!before.contains(element)) return element;
		return static_cast<Element *>(nullptr);
	};
	Element *coil = place(QStringLiteral("pp_coil.elmt"));
	QVERIFY(coil);
	{
		PlaceLabelPartDialog dialog(coil);
		auto *suits = dialog.findChild<QCheckBox *>(QStringLiteral("placePartSuits"));
		auto *field = dialog.findChild<QLineEdit *>(QStringLiteral("placePart"));
		auto *offered = dialog.findChild<QStandardItemModel *>();
		QVERIFY(suits && field && offered && suits->isEnabled() && suits->isChecked());
			//CON-9, whose type draws this coil; not the sensor, nor the parts without a type
		emit field->textEdited(QStringLiteral("acme"));
		field->setText(QStringLiteral("acme"));
		QCOMPARE(offered->rowCount(), 1);
		suits->setChecked(false);
		emit field->textEdited(QStringLiteral("acme"));
		QCOMPARE(offered->rowCount(), 5);

			//What the part brings is read whole, its pins on the last line
		dialog.show();
		dialog.setPart(QStringLiteral("CON-9"));
		auto *info = dialog.findChild<QLabel *>(QStringLiteral("placePartInfo"));
		QVERIFY(info->text().endsWith(QStringLiteral("A1 A2")));
		QTRY_VERIFY(info->height() >= info->heightForWidth(info->width()));
	}
		//The contact comes before the coil in this type, with as many pins
	Element *given = PlaceLabelPartDialog::applyAndPush(coil, QStringLiteral("K1"),
														part(QStringLiteral("CON-9")));
	QCOMPARE(pins(given), QStringList({QStringLiteral("A1"), QStringLiteral("A2")}));

		//A switch: its NO contact takes the NO pins, though NC comes first,
		//and a second one finds no other
	Element *no = PlaceLabelPartDialog::applyAndPush(place(QStringLiteral("pp_no.elmt")),
			QStringLiteral("S1"), part(QStringLiteral("SWITCH")));
	QCOMPARE(pins(no), QStringList({QStringLiteral("33"), QStringLiteral("34")}));
	bool none_free = false;
	PlaceLabelPartDialog::applyAndPush(place(QStringLiteral("pp_no.elmt")),
			QStringLiteral("S1"), part(QStringLiteral("SWITCH")), &none_free);
	QVERIFY(none_free);
	Element *nc = PlaceLabelPartDialog::applyAndPush(place(QStringLiteral("pp_nc.elmt")),
			QStringLiteral("S1"), part(QStringLiteral("SWITCH")));
	QCOMPARE(pins(nc), QStringList({QStringLiteral("11"), QStringLiteral("12")}));
	Element *nc2 = PlaceLabelPartDialog::applyAndPush(place(QStringLiteral("pp_nc.elmt")),
			QStringLiteral("S1"), part(QStringLiteral("SWITCH")));
	QCOMPARE(pins(nc2), QStringList({QStringLiteral("21"), QStringLiteral("22")}));
}

void tst_partplacement::symbolOnThePointerIsNotSaved()
{
	Diagram *folio = QetAppTest::diagram();
	const auto saved = [folio]() {
		return folio->toXml().documentElement().firstChildElement(QStringLiteral("elements"))
				.childNodes().size();
	};
	const int before = saved();
	QetAppTest::view()->startElementPlacement(
				ElementsLocation(QStringLiteral("custom://pp_no.elmt")), QPointF(300, 300));
	QVERIFY(folio->pendingElement());
	QCOMPARE(saved(), before);
	click(folio, QPointF(300, 300));
	QCOMPARE(saved(), before + 1);
	folio->clearEventInterface();
	QCOMPARE(saved(), before + 1);
}

	/// The contacts a device type brings need no part number of their own;
	/// those of a device without a type or a part are still listed (#847)
void tst_partplacement::contactsComeWithThePart()
{
	Diagram *folio = QetAppTest::diagram();
	const auto place = [folio](const QString &name, qreal x) {
		const QList<Element *> before = placed(folio);
		QetAppTest::view()->startElementPlacement(
					ElementsLocation(QStringLiteral("custom://") + name), QPointF(100, 100));
		click(folio, QPointF(x, 200));
		folio->clearEventInterface();
		for (Element *element : placed(folio))
			if (!before.contains(element)) return element;
		return static_cast<Element *>(nullptr);
	};
	Element *contact = place(QStringLiteral("pp_contact.elmt"), 300);
	Element *coil = place(QStringLiteral("pp_coil.elmt"), 200);
	QVERIFY(contact && coil);
	contact->linkToElement(coil);
	const auto give = [folio, coil](const QString &number, const QString &type) {
		DiagramContext info = coil->elementInformations();
		info.addValue(QETInformation::ELMT_MANUFACTURER_REF, number);
		info.addValue(QETInformation::ELMT_DEVICE_TYPE, type);
		coil->setElementInformations(info);
		folio->project()->dataBase()->updateDB();
		QSet<QUuid> listed;
		for (const auto &finding : ProjectCheck::run(folio->project(),
				ProjectCheck::Kind::NoPartNumber).findings)
			for (const auto &place : finding.places) listed << place.element;
		return listed;
	};
	QVERIFY(give(QString(), QStringLiteral("PP-CONTACTOR")).contains(contact->uuid()));
	QVERIFY(give(QStringLiteral("CON-9"), QString()).contains(contact->uuid()));
	const QSet<QUuid> listed = give(QStringLiteral("CON-9"), QStringLiteral("PP-CONTACTOR"));
	QVERIFY(!listed.contains(contact->uuid()));
	QVERIFY(!listed.contains(coil->uuid()));
		//One more than the type has: a contact block, ordered apart
	Element *block = place(QStringLiteral("pp_contact.elmt"), 400);
	QVERIFY(block);
	block->linkToElement(coil);
	folio->project()->setDeviceType(DeviceTypeLibrary::load(QStringLiteral("PP-CONTACTOR")));
	DiagramContext infos = coil->elementInformations();
	infos.addValue(QETInformation::ELMT_LABEL, QStringLiteral("K1"));
	coil->setElementInformations(infos);
	const QSet<QUuid> with_block = give(QStringLiteral("CON-9"), QStringLiteral("PP-CONTACTOR"));
	QCOMPARE(int(with_block.contains(contact->uuid())) + int(with_block.contains(block->uuid())), 1);
	block->unlinkAllElements();
	contact->unlinkAllElements();
}

	/// Two contactors with one label are two devices, also when the contact
	/// of each draws another contact of their type
void tst_partplacement::secondCoilIsADuplicate()
{
	saveType(QStringLiteral("PP-TWO"),
			 {drawn(QStringLiteral("master"), QStringLiteral("coil"), QStringLiteral("pp_coil"),
					{QStringLiteral("A1"), QStringLiteral("A2")}),
			  drawn(QStringLiteral("slave"), QStringLiteral("simple"), QStringLiteral("pp_contact"),
					{QStringLiteral("13"), QStringLiteral("14")}),
			  drawn(QStringLiteral("slave"), QStringLiteral("simple"), QStringLiteral("pp_contact"),
					{QStringLiteral("23"), QStringLiteral("24")})});
	Diagram *folio = QetAppTest::diagram();
	folio->project()->setDeviceType(DeviceTypeLibrary::load(QStringLiteral("PP-TWO")));
	const auto place = [folio](const QString &name, const QPointF &pos) {
		const QList<Element *> before = placed(folio);
		QetAppTest::view()->startElementPlacement(
					ElementsLocation(QStringLiteral("custom://") + name), QPointF(100, 100));
		click(folio, pos);
		folio->clearEventInterface();
		for (Element *element : placed(folio))
			if (!before.contains(element)) return element;
		return static_cast<Element *>(nullptr);
	};
	QList<Element *> contacts;
	for (int i = 0 ; i < 2 ; ++i) {
		Element *coil = place(QStringLiteral("pp_coil.elmt"), QPointF(200 + 200 * i, 200));
		Element *contact = place(QStringLiteral("pp_contact.elmt"), QPointF(200 + 200 * i, 400));
		QVERIFY(coil && contact);
		DiagramContext infos = coil->elementInformations();
		infos.addValue(QETInformation::ELMT_LABEL, QStringLiteral("K1"));
		infos.addValue(QETInformation::ELMT_DEVICE_TYPE, QStringLiteral("PP-TWO"));
		coil->setElementInformations(infos);
		infos = contact->elementInformations();
		infos.addValue(QETInformation::ELMT_LABEL, QStringLiteral("K1"));
		contact->setElementInformations(infos);
		contact->linkToElement(coil);
		contacts << contact;
	}
	folio->project()->dataBase()->updateDB();
	const auto found = ProjectCheck::run(folio->project(), ProjectCheck::Kind::DuplicateLabels).findings.size();
	for (Element *contact : std::as_const(contacts)) contact->unlinkAllElements();
	QCOMPARE(found, 1);
}

	/// Of symbols found equally well, one a device type draws is offered
	/// first when the part is asked at placing; and Enter takes what is
	/// typed, not what was found before
void tst_partplacement::drawnSymbolsAreFoundFirst()
{
	writeSymbol(QStringLiteral("pp_aa"), QStringLiteral("simple"), QString(), 2);
	ElementsCollectionWidget collection;
	collection.reload();
	QTreeView *tree = nullptr;
	for (QTreeView *view : collection.findChildren<QTreeView *>())
		if (!view->isEnabled()) tree = view;
	QVERIFY(tree);
	QTRY_VERIFY_WITH_TIMEOUT(tree->isEnabled(), 60000);

	const QString aside = QStringLiteral("custom://pp_aa.elmt");
	const bool asked = QetSettings::askLabelAndPartPlacingSymbol();
	QetSettings::setAskLabelAndPartPlacingSymbol(false);
	auto hits = collection.rankedSearch(QStringLiteral("pp_"));
	QVERIFY(hits.size() > 2);
	QCOMPARE(hits.first().path, aside);
	QetSettings::setAskLabelAndPartPlacingSymbol(true);
	hits = collection.rankedSearch(QStringLiteral("pp_"));
	QCOMPARE(hits.first().path, QStringLiteral("custom://pp_nc.elmt"));
	QetSettings::setAskLabelAndPartPlacingSymbol(asked);

	ElementPickerPopup popup(&collection);
	QSignalSpy chosen(&popup, &ElementPickerPopup::elementChosen);
	popup.popUpAt(QPoint(10, 10));
	auto *search = popup.findChild<QLineEdit *>();
	QVERIFY(search);
	search->setText(QStringLiteral("pp_aa"));
	QTest::keyClick(&popup, Qt::Key_Return);
	QCOMPARE(chosen.size(), 1);
	QVERIFY(QFile::remove(QETApp::customElementsDir() + QStringLiteral("/pp_aa.elmt")));
}

	/// The lamp of a lit button takes the button's label and needs no part
	/// of its own; a second contact begins another device
void tst_partplacement::secondSymbolJoinsTheDevice()
{
	Diagram *folio = QetAppTest::diagram();
	const auto place = [folio](const QString &name, qreal x) {
		const QList<Element *> before = placed(folio);
		QetAppTest::view()->startElementPlacement(
					ElementsLocation(QStringLiteral("custom://") + name), QPointF(100, 100));
		click(folio, QPointF(x, 200));
		folio->clearEventInterface();
		for (Element *element : placed(folio))
			if (!before.contains(element)) return element;
		return static_cast<Element *>(nullptr);
	};
	MaterialRecord lit = part(QStringLiteral("SWITCH"));
	lit.values.insert(QStringLiteral("device_type"), QStringLiteral("PP-LIT"));
	Element *button = PlaceLabelPartDialog::applyAndPush(
				place(QStringLiteral("pp_no.elmt"), 200), QStringLiteral("S7"), lit);
	QCOMPARE(pins(button), QStringList({QStringLiteral("13"), QStringLiteral("14")}));

	QVERIFY(PlaceLabelPartDialog::proposedLabel(place(QStringLiteral("pp_no.elmt"), 300)).isEmpty());
	Element *lamp = place(QStringLiteral("pp_lamp.elmt"), 400);
	QCOMPARE(PlaceLabelPartDialog::proposedLabel(lamp), QStringLiteral("S7"));
	lamp = PlaceLabelPartDialog::applyAndPush(lamp, QStringLiteral("S7"), MaterialRecord());
	QCOMPARE(pins(lamp), QStringList({QStringLiteral("X1"), QStringLiteral("X2")}));
	Element *next = place(QStringLiteral("pp_lamp.elmt"), 500);
	QVERIFY(PlaceLabelPartDialog::proposedLabel(next).isEmpty());

	const auto listed = [folio](Element *element) {
		folio->project()->dataBase()->updateDB();
		for (const auto &finding : ProjectCheck::run(folio->project(),
				ProjectCheck::Kind::NoPartNumber).findings)
			for (const auto &place : finding.places)
				if (place.element == element->uuid()) return true;
		return false;
	};
	QVERIFY(!listed(lamp));
	QVERIFY(listed(next));

		//One device, until its lamp is drawn twice
	const auto clashes = [folio]() {
		return ProjectCheck::run(folio->project(), ProjectCheck::Kind::DuplicateLabels).findings.size();
	};
	QCOMPARE(clashes(), 0);
	PlaceLabelPartDialog::applyAndPush(next, QStringLiteral("S7"), MaterialRecord());
	QCOMPARE(clashes(), 1);
	folio->undoStack().undo();
	QCOMPARE(clashes(), 0);
	DiagramContext info = button->elementInformations();
	info.addValue(QETInformation::ELMT_MANUFACTURER_REF, QString());
	button->setElementInformations(info);
	QVERIFY(listed(lamp));
}

	/// The button placed from the Parts panel, its part accepted as it is:
	/// its lamp is offered its label. Not when another device of that label
	/// is where the lamp goes
void tst_partplacement::lampOfAPlacedPart()
{
	Diagram *folio = QetAppTest::diagram();
	const auto added = [folio](const QList<Element *> &before) {
		for (Element *element : placed(folio))
			if (!before.contains(element)) return element;
		return static_cast<Element *>(nullptr);
	};
	MaterialRecord lit = part(QStringLiteral("SWITCH"));
	lit.setValue(QStringLiteral("device_type"), QStringLiteral("PP-LIT"));
	QVERIFY(QetAppTest::view()->startPartPlacement(lit, QPointF(100, 100)));
	click(folio, QPointF(200, 200));
	folio->clearEventInterface();
	Element *button = added({});
	QVERIFY(button);
	button = PlaceLabelPartDialog::applyAndPush(button, QStringLiteral("S7"), MaterialRecord());

	QList<Element *> before = placed(folio);
	QetAppTest::view()->startElementPlacement(
				ElementsLocation(QStringLiteral("custom://pp_lamp.elmt")), QPointF(100, 100));
	click(folio, QPointF(400, 200));
	folio->clearEventInterface();
	Element *lamp = added(before);
	QVERIFY(lamp);
	QCOMPARE(PlaceLabelPartDialog::proposedLabel(lamp), QStringLiteral("S7"));

		//Another S7 in =A, where the lamp is then drawn
	before = placed(folio);
	QetAppTest::view()->startElementPlacement(
				ElementsLocation(QStringLiteral("custom://pp_no.elmt")), QPointF(100, 100));
	click(folio, QPointF(600, 200));
	folio->clearEventInterface();
	Element *other = added(before);
	QVERIFY(other);
	DiagramContext infos = other->elementInformations();
	infos.addValue(QETInformation::ELMT_LABEL, QStringLiteral("S7"));
	infos.addValue(QETInformation::ELMT_DEVICE_TYPE, QStringLiteral("PP-LIT"));
	infos.addValue(QETInformation::ELMT_PLANT, QStringLiteral("A"));
	other->setElementInformations(infos);
	QCOMPARE(PlaceLabelPartDialog::proposedLabel(lamp), QStringLiteral("S7"));
	QCOMPARE(PlaceLabelPartDialog::placeToJoin(lamp, QStringLiteral("S7")), QString());
	infos = lamp->elementInformations();
	infos.addValue(QETInformation::ELMT_PLANT, QStringLiteral("A"));
	lamp->setElementInformations(infos);
	QVERIFY(PlaceLabelPartDialog::proposedLabel(lamp).isEmpty());
}

	/// A terminal placed as X1:1 is in the strip X1, made for the first one;
	/// one undo takes both away. Only when the setting says so.
void tst_partplacement::terminalsJoinTheirStrip()
{
	Diagram *folio = QetAppTest::diagram();
	QETProject *project = folio->project();
	const auto place = [folio](qreal x, const QString &label) {
		const QList<Element *> before = placed(folio);
		QetAppTest::view()->startElementPlacement(
					ElementsLocation(QStringLiteral("custom://pp_term.elmt")), QPointF(100, 100));
		click(folio, QPointF(x, 200));
		folio->clearEventInterface();
		for (Element *element : placed(folio))
			if (!before.contains(element))
				return qobject_cast<TerminalElement *>(
							PlaceLabelPartDialog::applyAndPush(element, label, MaterialRecord()));
		return static_cast<TerminalElement *>(nullptr);
	};
	const int strips = project->terminalStrip().size();
	TerminalElement *alone = place(200, QStringLiteral("X7:1"));
	QVERIFY(alone && !alone->realTerminal()->parentStrip());

	QetSettings::setTerminalsJoinStripOfLabel(true);
	TerminalElement *first = place(300, QStringLiteral("X8:1"));
	QVERIFY(first);
	TerminalStrip *strip = first->realTerminal()->parentStrip();
	QVERIFY(strip);
	QCOMPARE(strip->name(), QStringLiteral("X8"));
	QCOMPARE(project->terminalStrip().size(), strips + 1);
	TerminalElement *second = place(400, QStringLiteral("X8:2"));
	QCOMPARE(second->realTerminal()->parentStrip(), strip);
	QCOMPARE(strip->realTerminals().size(), 2);
		//A label that names no strip
	TerminalElement *plain = place(500, QStringLiteral("9"));
	const bool joined = plain->realTerminal()->parentStrip();
	QetSettings::setTerminalsJoinStripOfLabel(false);
	QVERIFY(!joined);
	folio->undoStack().undo();	//the label of the plain one
	folio->undoStack().undo();	//its placing
	folio->undoStack().undo();	//the label of the second, and its strip
	QCOMPARE(strip->realTerminals().size(), 1);
	folio->undoStack().undo();
	folio->undoStack().undo();
	QCOMPARE(project->terminalStrip().size(), strips);
	folio->undoStack().redo();
	QCOMPARE(project->terminalStrip().size(), strips + 1);
}

	/// A contactor with the part number of a switch is a finding of the
	/// device type check, only with the setting
void tst_partplacement::partOfAnotherTypeIsFound()
{
	Diagram *folio = QetAppTest::diagram();
	const QList<Element *> before = placed(folio);
	QetAppTest::view()->startElementPlacement(
				ElementsLocation(QStringLiteral("custom://pp_coil.elmt")), QPointF(100, 100));
	click(folio, QPointF(700, 200));
	folio->clearEventInterface();
	Element *coil = nullptr;
	for (Element *element : placed(folio))
		if (!before.contains(element)) coil = element;
	QVERIFY(coil);
	coil = PlaceLabelPartDialog::applyAndPush(coil, QStringLiteral("K70"), part(QStringLiteral("CON-9")));
	QCOMPARE(info(coil, QETInformation::ELMT_DEVICE_TYPE), QStringLiteral("PP-CONTACTOR"));
	const auto found = [folio]() {
		QStringList texts;
		for (const auto &finding : ProjectCheck::run(folio->project(),
				ProjectCheck::Kind::DeviceTypes).findings)
			if (finding.text.contains(QLatin1String("K70"))
				&& finding.text.contains(QLatin1String("PP-SWITCH"))) texts << finding.text;
		return texts;
	};
	const auto give = [coil](const QString &number) {
		DiagramContext information = coil->elementInformations();
		information.addValue(QETInformation::ELMT_MANUFACTURER_REF, number);
		coil->setElementInformations(information);
	};
	QetSettings::setCheckPartsFitDeviceTypes(true);
	const QStringList right = found();
	give(QStringLiteral("switch"));
	const QStringList wrong = found();
		//Accepting another finding of the same coil does not accept this one
	QStringList same_ids;
	int of_coil = 0;
	for (auto finding : ProjectCheck::run(folio->project(), ProjectCheck::Kind::DeviceTypes).findings) {
		if (!finding.text.contains(QLatin1String("K70"))) continue;
		++of_coil;
		same_ids << CheckSettings::findingId(ProjectCheck::Kind::DeviceTypes, finding);
	}
	QVERIFY(of_coil > 1);
	same_ids.removeDuplicates();
	QCOMPARE(same_ids.size(), of_coil);
		//Nothing is known of a part no list has, or has without a type
	give(QStringLiteral("NOT-LISTED"));
	const QStringList unlisted = found();
	give(QStringLiteral("NOTYPE"));
	const QStringList untyped = found();
	give(QStringLiteral("SWITCH"));
	QetSettings::setCheckPartsFitDeviceTypes(false);
	QVERIFY(right.isEmpty());
	QCOMPARE(wrong.size(), 1);
	QVERIFY(wrong.first().contains(QLatin1String("PP-CONTACTOR")));
	QVERIFY(unlisted.isEmpty());
	QVERIFY(untyped.isEmpty());
	QVERIFY(found().isEmpty());
}

	/// A second coil named K1 is asked about, only with the setting; No
	/// gives the next free label. The lamp of a lit button is not asked.
void tst_partplacement::labelOfAnotherDeviceIsAsked()
{
	Diagram *folio = QetAppTest::diagram();
	const auto place = [folio](const QString &symbol, qreal x) {
		const QList<Element *> before = placed(folio);
		QetAppTest::view()->startElementPlacement(
					ElementsLocation(QStringLiteral("custom://") + symbol), QPointF(100, 100));
		click(folio, QPointF(x, 200));
		folio->clearEventInterface();
		for (Element *element : placed(folio))
			if (!before.contains(element)) return element;
		return static_cast<Element *>(nullptr);
	};
		//OK pressed with this label; how often it asked, and what is left
	int asked = 0;
	const auto ok = [&asked](Element *symbol, const QString &label, const MaterialRecord &part,
							 QMessageBox::StandardButton answer, QString *left) {
		PlaceLabelPartDialog dialog(symbol);
		if (!part.values.isEmpty()) dialog.setRecord(part);
		dialog.setLabel(label);
		asked = 0;
		QTimer timer;
		QObject::connect(&timer, &QTimer::timeout, &timer, [&asked, answer]() {
			if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
				++asked;
				box->button(answer)->click();
			}
		});
		timer.start(10);
		dialog.accept();
		*left = dialog.label();
		return dialog.result() == int(QDialog::Accepted);
	};
	QString left;
	Element *coil = PlaceLabelPartDialog::applyAndPush(place(QStringLiteral("pp_coil.elmt"), 200),
			QStringLiteral("K1"), part(QStringLiteral("CON-9")));
	QVERIFY(coil);
	Element *second = place(QStringLiteral("pp_coil.elmt"), 300);
	QVERIFY(ok(second, QStringLiteral("K1"), MaterialRecord(), QMessageBox::No, &left));
	QCOMPARE(asked, 0);

	QetSettings::setAskLabelInUse(true);
	const bool taken = ok(second, QStringLiteral("K1"), MaterialRecord(), QMessageBox::No, &left);
	const int asked_no = asked;
	const QString offered = left;
		//The same part again is another contactor
	const bool meant = ok(second, QStringLiteral("K1"), part(QStringLiteral("CON-9")), QMessageBox::Yes, &left);
	const int asked_yes = asked;
	const bool free = ok(second, QStringLiteral("K7"), MaterialRecord(), QMessageBox::No, &left);
	const int asked_free = asked;

	MaterialRecord lit;
	lit.setValue(QStringLiteral("manufacturer_reference"), QStringLiteral("LIT"));
	lit.setValue(QStringLiteral("device_type"), QStringLiteral("PP-LIT"));
	PlaceLabelPartDialog::applyAndPush(place(QStringLiteral("pp_no.elmt"), 400), QStringLiteral("S1"), lit);
	const bool lamp = ok(place(QStringLiteral("pp_lamp.elmt"), 500), QStringLiteral("S1"),
						 MaterialRecord(), QMessageBox::No, &left);
	const int asked_lamp = asked;
	QetSettings::setAskLabelInUse(false);

	QCOMPARE(asked_no, 1);
	QVERIFY(!taken);
	QCOMPARE(offered, QStringLiteral("K2"));
	QCOMPARE(asked_yes, 1);
	QVERIFY(meant);
	QCOMPARE(asked_free, 0);
	QVERIFY(free);
	QCOMPARE(asked_lamp, 0);
	QVERIFY(lamp);
}

	/// A terminal number already used is asked about: No gives the next
	/// free one, Yes uses it again
void tst_partplacement::takenTerminalIsAsked()
{
	QETProject project;
	Diagram *folio = project.addNewDiagram();
	Element *first = drawnOn(folio, QStringLiteral("pp_term"), 100);
	Element *second = drawnOn(folio, QStringLiteral("pp_term"), 200);
	QVERIFY(first && second);
	PlaceLabelPartDialog::applyAndPush(first, QStringLiteral("X1:1"), MaterialRecord());
	for (const auto answer : {QMessageBox::No, QMessageBox::Yes}) {
		PlaceLabelPartDialog dialog(second);
		dialog.setLabel(QStringLiteral("X1:1"));
		int asked = 0;
		QTimer timer;
		QObject::connect(&timer, &QTimer::timeout, &timer, [&asked, answer]() {
			if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
				++asked;
				box->button(answer)->click();
			}
		});
		timer.start(10);
		dialog.accept();
		QCOMPARE(asked, 1);
		QCOMPARE(dialog.result() == int(QDialog::Accepted), answer == QMessageBox::Yes);
		QCOMPARE(dialog.label(), answer == QMessageBox::Yes ? QStringLiteral("X1:1")
															: QStringLiteral("X1:2"));
	}
}

	/// A part number of no list: lost without the setting; with it No
	/// goes back to the window, Yes gives the symbol the number
void tst_partplacement::unknownPartIsAsked()
{
	QETProject project;
	Element *box = drawnOn(project.addNewDiagram(), QStringLiteral("pp_box"), 100);
	QVERIFY(box);
	int asked = 0;
	const auto ok = [&asked, box](const QString &number, QMessageBox::StandardButton answer,
								  MaterialRecord *record) {
		PlaceLabelPartDialog dialog(box);
		dialog.setPart(number);
		asked = 0;
		QTimer timer;
		QObject::connect(&timer, &QTimer::timeout, &timer, [&asked, answer]() {
			if (auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
				++asked;
				message->button(answer)->click();
			}
		});
		timer.start(10);
		dialog.accept();
		*record = dialog.record();
		return dialog.result() == int(QDialog::Accepted);
	};
	MaterialRecord record;
	QVERIFY(ok(QStringLiteral("NEW-1"), QMessageBox::No, &record));
	QCOMPARE(asked, 0);
	QVERIFY(record.values.isEmpty());

	QetSettings::setAskUnknownPart(true);
	const auto off = qScopeGuard([]() {QetSettings::setAskUnknownPart(false);});
	QVERIFY(!ok(QStringLiteral("NEW-1"), QMessageBox::No, &record));
	QCOMPARE(asked, 1);
	QVERIFY(ok(QStringLiteral("NOTYPE"), QMessageBox::No, &record));
	QCOMPARE(asked, 0);
	QVERIFY(ok(QString(), QMessageBox::No, &record));
	QCOMPARE(asked, 0);
	QVERIFY(ok(QStringLiteral("NEW-1"), QMessageBox::Yes, &record));
	QCOMPARE(asked, 1);
	box = PlaceLabelPartDialog::applyAndPush(box, QStringLiteral("B1"), record);
	QCOMPARE(info(box, QETInformation::ELMT_MANUFACTURER_REF), QStringLiteral("NEW-1"));
}

	/// With the setting, the first point is internal and the second
	/// external; a side given before stays, and so does a project
	/// without sides
void tst_partplacement::placedTerminalHasItsSides()
{
	using Side = RealTerminal::Side;
	const auto sides = [](Element *terminal) {
		return QList<Side>({RealTerminal::sideOf(terminal->terminals().first()),
							RealTerminal::sideOf(terminal->terminals().last())});
	};
	const QList<Side> none({Side::Automatic, Side::Automatic});
	QETProject project;
	project.setTerminalSides(true);
	Diagram *folio = project.addNewDiagram();
	const auto place = [folio](int i) {
		return PlaceLabelPartDialog::applyAndPush(drawnOn(folio, QStringLiteral("pp_term"), 100 * i),
				QStringLiteral("X1:%1").arg(i), MaterialRecord());
	};
	QCOMPARE(sides(place(1)), none);

	QetSettings::setTerminalsPlacedWithSides(true);
	const auto off = qScopeGuard([]() {QetSettings::setTerminalsPlacedWithSides(false);});
	const int before = folio->undoStack().index();
	Element *second = place(2);
	QCOMPARE(sides(second), QList<Side>({Side::Internal, Side::External}));
	QCOMPARE(folio->undoStack().index(), before + 1);
	folio->undoStack().undo();
	QCOMPARE(sides(second), none);

	Element *given = drawnOn(folio, QStringLiteral("pp_term"), 300);
	DiagramContext infos = given->elementInformations();
	infos.addValue(RealTerminal::sidesInfoKey(), RealTerminal::sidesText(
			{{given->terminals().first()->stableUuid(), Side::External}}));
	given->setElementInformations(infos);
	PlaceLabelPartDialog::applyAndPush(given, QStringLiteral("X1:3"), MaterialRecord());
	QCOMPARE(sides(given), QList<Side>({Side::External, Side::Automatic}));

	project.setTerminalSides(false);
	QCOMPARE(sides(place(4)), none);
}

	/// Three terminals dragged across three lines: one window, one part,
	/// three labels, and a wire to each
void tst_partplacement::aRowIsAskedOnce()
{
	Diagram *folio = QetAppTest::diagram();
	QETProject *project = folio->project();
	QVERIFY(project->autoConductor());
	QList<Element *> above;
	for (int i = 0 ; i < 3 ; ++i) {
		QetAppTest::view()->startElementPlacement(
					ElementsLocation(QStringLiteral("custom://pp_one.elmt")), QPointF(100, 100));
		click(folio, QPointF(200 + 100 * i, 100));
		folio->clearEventInterface();
	}
	above = placed(folio);
	QCOMPARE(above.size(), 3);

	QVERIFY(!QetSettings::askLabelAndPartForRow());
	AutoConnect::setDragPlacesWithAutoConductor(true);
	QetSettings::setAskLabelAndPartPlacingSymbol(true);
	const auto off = qScopeGuard([]() {
		AutoConnect::setDragPlacesWithAutoConductor(false);
		QetSettings::setAskLabelAndPartForRow(false);
		QetSettings::setAskLabelAndPartPlacingSymbol(false);
	});
	int asked = 0;
	QTimer timer;
	QObject::connect(&timer, &QTimer::timeout, &timer, [&asked]() {
		if (auto *dialog = qobject_cast<PlaceLabelPartDialog *>(QApplication::activeModalWidget())) {
			++asked;
			dialog->setLabel(QStringLiteral("X5:1"));
			dialog->setPart(QStringLiteral("NOTYPE"));
			dialog->accept();
		}
	});
	timer.start(10);
	DiagramEventAddElement *event = nullptr;
	const auto mouse = [&event](QEvent::Type type, const QPointF &pos) {
		QGraphicsSceneMouseEvent m(type);
		m.setScenePos(pos);
		m.setButton(type == QEvent::GraphicsSceneMouseMove ? Qt::NoButton : Qt::LeftButton);
		m.setButtons(type == QEvent::GraphicsSceneMouseRelease ? Qt::NoButton : Qt::LeftButton);
		if (type == QEvent::GraphicsSceneMousePress) event->mousePressEvent(&m);
		else if (type == QEvent::GraphicsSceneMouseMove) event->mouseMoveEvent(&m);
		else event->mouseReleaseEvent(&m);
	};
	const auto drag = [&]() {
		QetAppTest::view()->startElementPlacement(
					ElementsLocation(QStringLiteral("custom://pp_through.elmt")), QPointF(100, 100));
		event = qobject_cast<DiagramEventAddElement *>(folio->eventInterface());
		QVERIFY(event && event->isRunning());
		mouse(QEvent::GraphicsSceneMousePress, QPointF(180, 300));
		mouse(QEvent::GraphicsSceneMouseMove, QPointF(500, 300));
		mouse(QEvent::GraphicsSceneMouseRelease, QPointF(500, 300));
		folio->clearEventInterface();
	};
		//The window for each symbol alone asks nothing for a row
	drag();
	QTest::qWait(50);
	QCOMPARE(placed(folio).size(), 6);
	QCOMPARE(asked, 0);
	folio->undoStack().undo();
	QCOMPARE(placed(folio).size(), 3);

	QetSettings::setAskLabelAndPartForRow(true);
	drag();
	QTRY_COMPARE(asked, 1);
	QTest::qWait(50);
	QCOMPARE(asked, 1);
	QStringList labels;
	for (Element *element : placed(folio)) {
		if (above.contains(element)) continue;
		labels << info(element, QETInformation::ELMT_LABEL);
		QCOMPARE(info(element, QETInformation::ELMT_MANUFACTURER_REF), QStringLiteral("NOTYPE"));
	}
	labels.sort();
	QCOMPARE(labels, QStringList({QStringLiteral("X5:1"), QStringLiteral("X5:2"), QStringLiteral("X5:3")}));
	QCOMPARE(folio->conductors().size(), 3);
}

	/// The others of a row go on from what was typed for the first; a part
	/// chosen instead of the one placed leaves nothing of that; the
	/// device type is asked once, and undone at once
void tst_partplacement::aRowFollowsItsFirstLabel()
{
	const auto row = [](Diagram *folio, const QString &symbol, const QString &label, const MaterialRecord &given,
							 const QString &number, int *types = nullptr) {
		QList<QPointer<Element>> symbols;
		for (int i = 0 ; i < 3 ; ++i) symbols << drawnOn(folio, symbol, 100 * i);
		if (!given.values.isEmpty())
			for (auto &one : symbols)
				one = PlaceLabelPartDialog::applyAndPush(one, QString(), given);
		QTimer timer;
		QObject::connect(&timer, &QTimer::timeout, &timer, [&]() {
			QWidget *window = QApplication::activeModalWidget();
			if (auto *dialog = qobject_cast<PlaceLabelPartDialog *>(window)) {
				dialog->setLabel(label);
				dialog->setPart(number);
				dialog->accept();
			} else if (auto *chooser = qobject_cast<DeviceTypeChooser *>(window)) {
				if (types) ++*types;
				chooser->accept();
			}
		});
		timer.start(10);
		PlaceLabelPartDialog::askForRow(symbols, nullptr, given);
		QStringList labels;
		for (Element *element : placed(folio))
			if (!labels.contains(info(element, QETInformation::ELMT_LABEL)))
				labels << info(element, QETInformation::ELMT_LABEL);
		labels.removeAll(QString());
		labels.sort();
		return labels;
	};
	QETProject coils, boxes, terminals, parts, typed;
	Diagram *f1 = coils.addNewDiagram(), *f2 = boxes.addNewDiagram(), *f3 = terminals.addNewDiagram(),
			*f4 = parts.addNewDiagram(), *f5 = typed.addNewDiagram();
	QCOMPARE(row(f1, QStringLiteral("pp_coil"), QStringLiteral("KM1"), MaterialRecord(), QString()),
			 QStringList({QStringLiteral("KM1"), QStringLiteral("KM2"), QStringLiteral("KM3")}));
	QCOMPARE(row(f2, QStringLiteral("pp_box"), QStringLiteral("F09"), MaterialRecord(), QString()),
			 QStringList({QStringLiteral("F09"), QStringLiteral("F10"), QStringLiteral("F11")}));
	PlaceLabelPartDialog::applyAndPush(drawnOn(f3, QStringLiteral("pp_term"), 900),
			QStringLiteral("X1:1"), MaterialRecord());
	QCOMPARE(row(f3, QStringLiteral("pp_term"), QStringLiteral("X5:PE"), MaterialRecord(), QString()),
			 QStringList({QStringLiteral("X1:1"), QStringLiteral("X5:1"), QStringLiteral("X5:2"), QStringLiteral("X5:PE")}));

	row(f4, QStringLiteral("pp_coil"), QStringLiteral("K1"), part(QStringLiteral("CON-9")), QStringLiteral("NOTYPE"));
	QCOMPARE(placed(f4).size(), 3);
	for (Element *element : placed(f4)) {
		QCOMPARE(info(element, QETInformation::ELMT_MANUFACTURER_REF), QStringLiteral("NOTYPE"));
		QCOMPARE(info(element, QETInformation::ELMT_DEVICE_TYPE), QString());
	}

	typed.setFollowDeviceTypes(true);
	int types = 0;
	row(f5, QStringLiteral("pp_coil"), QStringLiteral("K1"), MaterialRecord(), QString(), &types);
	QCOMPARE(types, 1);
	QSet<QString> given;
	for (Element *element : placed(f5)) given << info(element, QETInformation::ELMT_DEVICE_TYPE);
	QCOMPARE(given.size(), 1);
	QVERIFY(!given.contains(QString()));
	f5->undoStack().undo();
	for (Element *element : placed(f5)) {
		QCOMPARE(info(element, QETInformation::ELMT_DEVICE_TYPE), QString());
		QVERIFY(info(element, QETInformation::ELMT_LABEL).startsWith(QLatin1Char('K')));
	}
}

	/// The label offered after a No is one OK takes: with its sign, and not
	/// that of a device in another plant. A lamp of the device is not asked
	/// about when its part names no device type
void tst_partplacement::freeLabelIsFreeEverywhere()
{
	QETProject project;
	Diagram *folio = project.addNewDiagram();
	Diagram *other = project.addNewDiagram();
	setPlant(other, QStringLiteral("B"));
	PlaceLabelPartDialog::applyAndPush(drawnOn(folio, QStringLiteral("pp_coil"), 100), QStringLiteral("-K1"), MaterialRecord());
	Element *near = drawnOn(folio, QStringLiteral("pp_coil"), 200);
	Element *far = drawnOn(other, QStringLiteral("pp_coil"), 200);
	QetSettings::setAskLabelInUse(true);
	const auto off = qScopeGuard([]() {QetSettings::setAskLabelInUse(false);});
	for (Element *symbol : {near, far}) {
		PlaceLabelPartDialog dialog(symbol);
		dialog.setLabel(QStringLiteral("-K1"));
		int asked = 0;
		QTimer timer;
		QObject::connect(&timer, &QTimer::timeout, &timer, [&asked]() {
			if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
				++asked;
				box->button(QMessageBox::No)->click();
			}
		});
		timer.start(10);
		dialog.accept();
		QCOMPARE(asked, 1);
		QCOMPARE(dialog.label(), QStringLiteral("-K2"));
		dialog.accept();
		QCOMPARE(asked, 1);
		QCOMPARE(dialog.result(), int(QDialog::Accepted));
	}
	MaterialRecord lit;
	lit.setValue(QStringLiteral("manufacturer_reference"), QStringLiteral("LIT"));
	lit.setValue(QStringLiteral("device_type"), QStringLiteral("PP-LIT"));
	PlaceLabelPartDialog::applyAndPush(drawnOn(folio, QStringLiteral("pp_no"), 300), QStringLiteral("S1"), lit);
	QVERIFY(!PlaceLabelPartDialog::labelInUse(drawnOn(folio, QStringLiteral("pp_lamp"), 400),
			QStringLiteral("S1"), part(QStringLiteral("NOTYPE"))));
}

	/// OK on the label a numbering gave a terminal changes no label, and
	/// still gives its strip and its sides, in one step
void tst_partplacement::numberedTerminalJoinsItsStrip()
{
	QETProject project;
	project.setTerminalSides(true);
	Diagram *folio = project.addNewDiagram();
	auto *terminal = qobject_cast<TerminalElement *>(drawnOn(folio, QStringLiteral("pp_term"), 100));
	QVERIFY(terminal);
	DiagramContext infos = terminal->elementInformations();
	infos.addValue(QETInformation::ELMT_LABEL, QStringLiteral("X1:1"));
	terminal->setElementInformations(infos);
	const int before = folio->undoStack().index();
	PlaceLabelPartDialog::applyAndPush(terminal, QStringLiteral("X1:1"), MaterialRecord());
	QCOMPARE(folio->undoStack().index(), before);

	QetSettings::setTerminalsJoinStripOfLabel(true);
	QetSettings::setTerminalsPlacedWithSides(true);
	const auto off = qScopeGuard([]() {
		QetSettings::setTerminalsJoinStripOfLabel(false);
		QetSettings::setTerminalsPlacedWithSides(false);
	});
	PlaceLabelPartDialog::applyAndPush(terminal, QStringLiteral("X1:1"), MaterialRecord());
	QVERIFY(terminal->realTerminal()->parentStrip());
	QCOMPARE(RealTerminal::sideOf(terminal->terminals().first()), RealTerminal::Side::Internal);
	QCOMPARE(folio->undoStack().index(), before + 1);
		//Nothing left to do is no step
	PlaceLabelPartDialog::applyAndPush(terminal, QStringLiteral("X1:1"), MaterialRecord());
	QCOMPARE(folio->undoStack().index(), before + 1);
}

	/// x1 and -X1 are X1; the X1 of another plant is another strip
void tst_partplacement::stripIsTheOneCountedIn()
{
	QETProject project;
	Diagram *folio = project.addNewDiagram();
	Diagram *other = project.addNewDiagram();
	setPlant(folio, QStringLiteral("A"));
	setPlant(other, QStringLiteral("B"));
	QetSettings::setTerminalsJoinStripOfLabel(true);
	const auto off = qScopeGuard([]() {QetSettings::setTerminalsJoinStripOfLabel(false);});
	const auto strip = [](Diagram *on, qreal x, const QString &label) {
		auto *terminal = qobject_cast<TerminalElement *>(PlaceLabelPartDialog::applyAndPush(
				drawnOn(on, QStringLiteral("pp_term"), x), label, MaterialRecord()));
		return terminal->realTerminal()->parentStrip();
	};
	TerminalStrip *first = strip(folio, 100, QStringLiteral("X1:1"));
	QVERIFY(first);
	QCOMPARE(strip(folio, 200, QStringLiteral("x1:2")), first);
	QCOMPARE(strip(folio, 300, QStringLiteral("-X1:3")), first);
	TerminalStrip *second = strip(other, 100, QStringLiteral("X1:1"));
	QVERIFY(second && second != first);
	QCOMPARE(strip(other, 200, QStringLiteral("X1:2")), second);
	QCOMPARE(project.terminalStrip().size(), 2);
		//Re-grouping leaves them where placing put them
	TerminalStripAutoImport::importFreeTerminals(&project, true);
	QCOMPARE(project.terminalStrip().size(), 2);
	QCOMPARE(first->realTerminals().size(), 3);
	QCOMPARE(second->realTerminals().size(), 2);

		//In a box of the same plant, another X1 again
	auto *box = new StructureBoxItem(QPointF(500, 100), QPointF(800, 400));
	folio->addItem(box);
	box->setPrefix(QStringLiteral("A1"));
	TerminalStrip *boxed = strip(folio, 600, QStringLiteral("X1:1"));
	QVERIFY(boxed && boxed != first && boxed != second);
	QCOMPARE(strip(folio, 650, QStringLiteral("X1:2")), boxed);
	QCOMPARE(strip(folio, 350, QStringLiteral("X1:4")), first);
}

	/// Assigning and re-grouping with the setting on: one empty strip is not
	/// for two plants, and a terminal given another plant leaves its strip
void tst_partplacement::importKeepsToTheseStrips()
{
	QetSettings::setTerminalsJoinStripOfLabel(true);
	const auto off = qScopeGuard([]() {QetSettings::setTerminalsJoinStripOfLabel(false);});
	QETProject project;
	project.newTerminalStrip(QString(), QString(), QStringLiteral("X1"));
	QList<TerminalElement *> terminals;
	for (const char *plant : {"A", "B"}) {
		Diagram *folio = project.addNewDiagram();
		setPlant(folio, QLatin1String(plant));
		for (int i = 1 ; i < 3 ; ++i) {
			auto *terminal = qobject_cast<TerminalElement *>(drawnOn(folio, QStringLiteral("pp_term"), 100 * i));
			DiagramContext infos = terminal->elementInformations();
			infos.addValue(QETInformation::ELMT_LABEL, QStringLiteral("X1:%1").arg(i));
			terminal->setElementInformations(infos);
			terminals << terminal;
		}
	}
	const auto strip = [&terminals](int i) {return terminals.at(i)->realTerminal()->parentStrip();};
	TerminalStripAutoImport::importFreeTerminals(&project, false);
	QCOMPARE(project.terminalStrip().size(), 2);
	QVERIFY(strip(0) && strip(2) && strip(0) != strip(2));
	QCOMPARE(strip(1), strip(0));
	QCOMPARE(strip(3), strip(2));
	QCOMPARE(TerminalStripAutoImport::importFreeTerminals(&project, true).terminals, 0);

		//The empty strip of a plant is for that plant, and the one without
		//a plant for the terminals without
	QETProject third;
	TerminalStrip *of_a = third.newTerminalStrip(QStringLiteral("A"), QString(), QStringLiteral("X1"));
	QList<TerminalElement *> drawn_there;
	for (const char *plant : {"", "A"}) {
		Diagram *sheet = third.addNewDiagram();
		setPlant(sheet, QLatin1String(plant));
		auto *terminal = qobject_cast<TerminalElement *>(drawnOn(sheet, QStringLiteral("pp_term"), 100));
		DiagramContext label = terminal->elementInformations();
		label.addValue(QETInformation::ELMT_LABEL, QStringLiteral("X1:1"));
		terminal->setElementInformations(label);
		drawn_there << terminal;
	}
	TerminalStripAutoImport::importFreeTerminals(&third, false);
	QCOMPARE(third.terminalStrip().size(), 2);
	QCOMPARE(drawn_there.last()->realTerminal()->parentStrip(), of_a);
	QVERIFY(drawn_there.first()->realTerminal()->parentStrip());
	QVERIFY(drawn_there.first()->realTerminal()->parentStrip() != of_a);

		//Strips of a plant, and one terminal given another
	QETProject other;
	Diagram *folio = other.addNewDiagram();
	setPlant(folio, QStringLiteral("A"));
	TerminalElement *last = nullptr;
	for (int i = 1 ; i < 4 ; ++i)
		last = qobject_cast<TerminalElement *>(PlaceLabelPartDialog::applyAndPush(
				drawnOn(folio, QStringLiteral("pp_term"), 100 * i), QStringLiteral("X1:%1").arg(i), MaterialRecord()));
	QCOMPARE(other.terminalStrip().size(), 1);
	TerminalStrip *first = last->realTerminal()->parentStrip();
	DiagramContext infos = last->elementInformations();
	infos.addValue(QETInformation::ELMT_PLANT, QStringLiteral("B"));
	last->setElementInformations(infos);
	TerminalStripAutoImport::importFreeTerminals(&other, true);
	QCOMPARE(other.terminalStrip().size(), 2);
	QVERIFY(last->realTerminal()->parentStrip() != first);
	QCOMPARE(first->realTerminals().size(), 2);
}

void tst_partplacement::joiningAsksForTheNumber_data()
{
	QTest::addColumn<bool>("label_names_strip");
	QTest::newRow("as it is placed") << false;
	QTest::newRow("its label names the strip") << true;
}

	/// With both settings a strip is made for the plant of the folio, as
	/// with the one for placing alone
void tst_partplacement::bothSettingsKeepThePlants()
{
	QetSettings::setTerminalsJoinStripOfLabel(true);
	QetSettings::setTerminalLabelNamesStrip(true);
	const auto off = qScopeGuard([]() {
		QetSettings::setTerminalsJoinStripOfLabel(false);
		QetSettings::setTerminalLabelNamesStrip(false);
	});
	QETProject project;
	QList<TerminalElement *> terminals;
	for (const char *plant : {"A", "B"}) {
		Diagram *folio = project.addNewDiagram();
		setPlant(folio, QLatin1String(plant));
		for (const char *label : {"X1:1", "X1:2"}) {
			auto *terminal = qobject_cast<TerminalElement *>(
						drawnOn(folio, QStringLiteral("pp_term"), 100 * (terminals.size() + 1)));
			PlaceLabelPartDialog::applyAndPush(terminal, QLatin1String(label), MaterialRecord());
			terminals << terminal;
		}
	}
	const auto strip = [&terminals](int i) {return terminals.at(i)->realTerminal()->parentStrip();};
	QCOMPARE(project.terminalStrip().size(), 2);
	QCOMPARE(strip(0)->installation(), QStringLiteral("A"));
	QCOMPARE(strip(1), strip(0));
	QCOMPARE(strip(2)->installation(), QStringLiteral("B"));
	QCOMPARE(strip(3), strip(2));

		//Relabelled in one step: the strip X2 of each plant
	QMap<QPointer<Element>, QPair<DiagramContext, DiagramContext>> changes;
	for (int i : {1, 3}) {
		const DiagramContext before = terminals.at(i)->elementInformations();
		DiagramContext after = before;
		after.addValue(QETInformation::ELMT_LABEL, QStringLiteral("X2:1"));
		changes.insert(terminals.at(i), {before, after});
	}
	project.undoStack()->push(new ChangeElementInformationCommand(changes));
	QCOMPARE(project.terminalStrip().size(), 4);
	QCOMPARE(strip(1)->installation(), QStringLiteral("A"));
	QCOMPARE(strip(3)->installation(), QStringLiteral("B"));
	project.undoStack()->undo();
	QCOMPARE(project.terminalStrip().size(), 2);
	QCOMPARE(strip(1), strip(0));
}

	/// Re-grouping with the strips sorted too: a strip found whatever its case
	/// and sign gets its terminals in order, that of another plant its own
void tst_partplacement::sortedStripsKeepTheirTerminals()
{
	QetSettings::setTerminalsJoinStripOfLabel(true);
	const auto off = qScopeGuard([]() {QetSettings::setTerminalsJoinStripOfLabel(false);});
	QETProject project;
	const auto drawn = [&project](Diagram *folio, int x, const char *label) {
		auto *terminal = qobject_cast<TerminalElement *>(drawnOn(folio, QStringLiteral("pp_term"), x));
		DiagramContext infos = terminal->elementInformations();
		infos.addValue(QETInformation::ELMT_LABEL, QLatin1String(label));
		terminal->setElementInformations(infos);
		return terminal;
	};
	const auto labels = [](TerminalStrip *strip) {
		QStringList list;
		for (const auto &real : strip->realTerminals()) list << real->label();
		return list.join(QLatin1Char(' '));
	};
	Diagram *folio = project.addNewDiagram();
	Diagram *other = project.addNewDiagram();
	setPlant(folio, QStringLiteral("A"));
	setPlant(other, QStringLiteral("B"));
	TerminalStrip *of_a = project.newTerminalStrip(QStringLiteral("A"), QString(), QStringLiteral("-X1"));
	auto *one = drawn(folio, 100, "X1:1");
	drawn(folio, 200, "x1:2");
	auto *three = drawn(folio, 300, "X1:3");
	auto *of_b = drawn(other, 100, "X1:1");
	QVERIFY(of_a->addTerminal(three->realTerminal()));
	QVERIFY(of_a->addTerminal(one->realTerminal()));
	QCOMPARE(labels(of_a), QStringLiteral("X1:3 X1:1"));
	const int before = project.undoStack()->index();

	TerminalStripAutoImport::importFreeTerminals(&project, true, true);
	QCOMPARE(labels(of_a), QStringLiteral("X1:1 x1:2 X1:3"));
	QCOMPARE(project.terminalStrip().size(), 2);
	QVERIFY(of_b->realTerminal()->parentStrip() && of_b->realTerminal()->parentStrip() != of_a);
	QCOMPARE(project.undoStack()->index(), before + 1);
	project.undoStack()->undo();
	QCOMPARE(labels(of_a), QStringLiteral("X1:3 X1:1"));
	QCOMPARE(project.terminalStrip().size(), 1);
	project.undoStack()->redo();
	QCOMPARE(labels(of_a), QStringLiteral("X1:1 x1:2 X1:3"));
}

	/// X1:1 drawn again on a wire with another number: which one stays is
	/// asked, as everywhere else
void tst_partplacement::joiningAsksForTheNumber()
{
	QFETCH(bool, label_names_strip);
	QetSettings::setTerminalLabelNamesStrip(label_names_strip);
	const auto names_off = qScopeGuard([]() {QetSettings::setTerminalLabelNamesStrip(false);});
	QETProject project;
	project.setTerminalsJoinByLabel(true);
	project.setJoinedTerminalsOneCircuit(true);
	Diagram *folio = project.addNewDiagram();
	QetSettings::setTerminalsJoinStripOfLabel(true);
	const auto off = qScopeGuard([]() {QetSettings::setTerminalsJoinStripOfLabel(false);});
	int asked = 0;
	for (int i = 1 ; i < 3 ; ++i) {
		Element *terminal = drawnOn(folio, QStringLiteral("pp_term"), 300 * i);
		Element *end = drawnOn(folio, QStringLiteral("pp_one"), 300 * i + 100);
		auto *wire = new Conductor(terminal->terminals().first(), end->terminals().first());
		folio->addItem(wire);
		ConductorProperties properties = wire->properties();
		properties.text = QString::number(i);
		wire->setProperties(properties);
		QTimer timer;
		QObject::connect(&timer, &QTimer::timeout, &timer, [&asked]() {
			if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
				++asked;
				dialog->reject();
			}
		});
		timer.start(10);
		PlaceLabelPartDialog::applyAndPush(terminal, QStringLiteral("X1:1"), MaterialRecord());
		QCOMPARE(asked, i - 1);
	}
}

	/// Three terminals of a strip with no part number: the status bar
	/// counts three, and its menu leads to each
void tst_partplacement::everySymbolToFinishIsShown()
{
	Diagram *folio = QetAppTest::diagram();
	for (int i = 1 ; i < 4 ; ++i) {
		const QList<Element *> before = placed(folio);
		QetAppTest::view()->startElementPlacement(
					ElementsLocation(QStringLiteral("custom://pp_term.elmt")), QPointF(100, 100));
		click(folio, QPointF(100 * i, 200));
		folio->clearEventInterface();
		for (Element *element : placed(folio))
			if (!before.contains(element))
				PlaceLabelPartDialog::applyAndPush(element, QStringLiteral("X9:%1").arg(i), MaterialRecord());
	}
	folio->project()->dataBase()->updateDB();
	auto *button = QetAppTest::editor()->findChild<QToolButton *>(QStringLiteral("unfinished_button"));
	QVERIFY(button);
	QVERIFY(button->isHidden());
	QetSettings::setCheckWhileDrawing(true);
	QetSettings::setListUnfinishedWhileDrawing(true);
	const auto off = qScopeGuard([]() {
		QetSettings::setCheckWhileDrawing(false);
		QetSettings::setListUnfinishedWhileDrawing(false);
		QetAppTest::editor()->updateLiveCheck();
	});
	QetAppTest::editor()->updateLiveCheck();
	auto *check = folio->project()->findChild<LiveCheck *>();
	QVERIFY(check);
	check->setQuietTime(10);
	QTRY_VERIFY(!button->isHidden());
	int all = 0;
	for (const auto &one : check->unfinished()) all += LiveCheck::countOf(one.finding);
	QCOMPARE(button->text().section(QLatin1Char(' '), 0, 0).toInt(), all);

	QVERIFY(QMetaObject::invokeMethod(button->menu(), "aboutToShow"));
	QMenu *strip = nullptr;
	for (QMenu *menu : button->menu()->findChildren<QMenu *>())
		if (menu->title().startsWith(QStringLiteral("X9:"))) strip = menu;
	QVERIFY(strip);
	QCOMPARE(strip->actions().size(), 3);
	QVERIFY(strip->menuAction()->isVisible());
	folio->clearSelection();
	strip->actions().at(1)->trigger();
	QCOMPARE(folio->selectedItems().size(), 1);
	const auto *shown = qgraphicsitem_cast<Element *>(folio->selectedItems().first());
	strip->actions().at(2)->trigger();
	QCOMPARE(folio->selectedItems().size(), 1);
	QVERIFY(folio->selectedItems().first() != static_cast<const QGraphicsItem *>(shown));
}

	/// The numbers of a contact swapped by hand: 14 13 is still the
	/// contact 13 14 of its device type
void tst_partplacement::contactReadsTheOtherWayRound()
{
	QETProject project;
	project.setFollowDeviceTypes(true);
	project.setContactsFollowId(true);
	Diagram *folio = project.addNewDiagram();
	Element *coil = drawnOn(folio, QStringLiteral("pp_coil"), 100);
	Element *contact = drawnOn(folio, QStringLiteral("pp_contact"), 200);
	QVERIFY(coil && contact);
	coil = PlaceLabelPartDialog::applyAndPush(coil, QStringLiteral("K1"), part(QStringLiteral("CON-9")));
	contact = PlaceLabelPartDialog::applyAndPush(contact, QStringLiteral("K1"), MaterialRecord());
	QCOMPARE(pins(contact), QStringList({QStringLiteral("13"), QStringLiteral("14")}));
	QVERIFY(DeviceTypeCheck::checkDevice(coil).complete());

	Terminal *one = contact->terminals().at(0), *two = contact->terminals().at(1);
	const QString first = one->name(), second = two->name();
	TerminalLabel label = one->label();
	label.m_name = second;
	contact->setTerminalLabel(one->stableUuid(), label);
	label = two->label();
	label.m_name = first;
	contact->setTerminalLabel(two->stableUuid(), label);
	QCOMPARE(one->name(), second);
	QCOMPARE(two->name(), first);
	QVERIFY(DeviceTypeCheck::checkDevice(coil).complete());
}

	/// Two contactors with the same accessory: two lines, two of each
void tst_partplacement::ordersAddUpTheParts()
{
	QETProject project;
	Diagram *folio = project.addNewDiagram();
	for (int i = 1 ; i < 3 ; ++i) {
		Element *coil = drawnOn(folio, QStringLiteral("pp_coil"), 100 * i);
		QVERIFY(coil);
		PlaceLabelPartDialog::applyAndPush(coil, QStringLiteral("K%1").arg(i),
				part(QStringLiteral("CON-9")), nullptr, {part(QStringLiteral("NOTYPE"))});
	}
	project.dataBase()->updateDB();
	QSqlQuery query = project.dataBase()->newQuery(BomExport::groupedQuery());
	QStringList lines;
	while (query.next())
		lines << query.value(QStringLiteral("part_number")).toString() + QLatin1Char('|')
				+ query.value(QStringLiteral("quantity")).toString();
	lines.sort();
	QCOMPARE(lines, QStringList({QStringLiteral("CON-9|2"), QStringLiteral("NOTYPE|2")}));
}

	/// A device of the schematic, given a part with a size, is offered for
	/// the panel until it is there, as a box of that size
void tst_partplacement::partOnThePanel()
{
	QETProject project;
	Diagram *folio = project.addNewDiagram();
	Diagram *panel = project.addNewDiagram();
	MaterialRecord sized = part(QStringLiteral("CON-9"));
	sized.setValue(QStringLiteral("width"), QStringLiteral("45"));
	sized.setValue(QStringLiteral("height"), QStringLiteral("80"));
	Element *coil = drawnOn(folio, QStringLiteral("pp_coil"), 100);
	QVERIFY(coil);
	PlaceLabelPartDialog::applyAndPush(coil, QStringLiteral("K1"), sized);
	PanelData data = PanelData::defaults(PanelData::Surface);
	data.mm_per_unit = 1;
	QetShapeItem *plate = PanelBuilder::addSurface(panel, 600, 800, data);
	QVERIFY(plate);
	const auto devices = PanelBuilder::candidates(panel);
	QCOMPARE(devices.size(), 1);
	QCOMPARE(devices.first().label, QStringLiteral("K1"));
	QVERIFY(!devices.first().placed);
	QCOMPARE(PanelBuilder::placeDevices(plate, devices), 1);
	QVERIFY(PanelBuilder::candidates(panel).first().placed);
	const auto on_panel = PanelLayout(plate).devices();
	QCOMPARE(on_panel.size(), 1);
	QCOMPARE(on_panel.first().rect_mm.size(), QSizeF(45, 80));
}

	/// A device made of three parts: each has its line in the parts list,
	/// and its number in the device list
void tst_partplacement::severalPartsForOneDevice()
{
	Diagram *folio = QetAppTest::diagram();
	QetAppTest::view()->startElementPlacement(
				ElementsLocation(QStringLiteral("custom://pp_coil.elmt")), QPointF(100, 100));
	click(folio, QPointF(200, 200));
	folio->clearEventInterface();
	Element *coil = placed(folio).first();
	PlaceLabelPartDialog dialog(coil);
	auto *list = dialog.findChild<QListWidget *>(QStringLiteral("placeMoreParts"));
	auto *remove = dialog.findChild<QPushButton *>(QStringLiteral("placePartRemove"));
	auto *add = dialog.findChild<QPushButton *>(QStringLiteral("placePartAdd"));
	QVERIFY(list && remove && add && add->isEnabled() && list->isHidden());
	dialog.setPart(QStringLiteral("CON-9"));
	dialog.addPart(part(QStringLiteral("UNKNOWN")));
	dialog.addPart(part(QStringLiteral("NOTYPE")));
	dialog.addPart(part(QStringLiteral("MISSING")));
	QCOMPARE(list->count(), 3);
	list->setCurrentRow(0);
	remove->click();
	QCOMPARE(dialog.moreParts().size(), 2);
	dialog.addPart(part(QStringLiteral("UNKNOWN")));
	dialog.addPart(part(QStringLiteral("UNKNOWN")));
	QVERIFY(!add->isEnabled());
	dialog.addPart(part(QStringLiteral("UNKNOWN")));
	QCOMPARE(dialog.moreParts().size(), 4);

	const int before = folio->undoStack().index();
	coil = PlaceLabelPartDialog::applyAndPush(coil, QStringLiteral("K1"), dialog.record(),
			nullptr, {part(QStringLiteral("NOTYPE")), part(QStringLiteral("MISSING"))});
	QCOMPARE(folio->undoStack().index(), before + 1);
	QCOMPARE(info(coil, QETInformation::ELMT_MANUFACTURER_REF), QStringLiteral("CON-9"));
	QCOMPARE(info(coil, QETInformation::ELMT_MANUFACTURER_REF_AUX1), QStringLiteral("NOTYPE"));
	QCOMPARE(info(coil, QETInformation::ELMT_MANUFACTURER_REF_AUX2), QStringLiteral("MISSING"));
	QCOMPARE(info(coil, QETInformation::ELMT_DEVICE_TYPE), QStringLiteral("PP-CONTACTOR"));

	folio->project()->dataBase()->updateDB();
	QSqlQuery query = folio->project()->dataBase()->newQuery(
				QStringLiteral("SELECT articles FROM qet_device_list WHERE label = 'K1'"));
	QVERIFY(query.next());
	QCOMPARE(query.value(0).toString(), QStringLiteral("CON-9,NOTYPE,MISSING"));
	query = folio->project()->dataBase()->newQuery(BomExport::groupedQuery());
	QStringList lines;
	while (query.next()) lines << query.value(QStringLiteral("part_number")).toString();
	for (const char *number : {"CON-9", "NOTYPE", "MISSING"})
		QCOMPARE(lines.count(QLatin1String(number)), 1);
}

	/// A symbol placed as a part, then given another one or none in the
	/// window: nothing of the first is left
void tst_partplacement::anotherPartReplacesTheFirst()
{
	Diagram *folio = QetAppTest::diagram();
	const MaterialRecord first = part(QStringLiteral("CON-9"));
	const auto answered = [folio, &first](const QString &number) {
		while (!placed(folio).isEmpty()) folio->undoStack().undo();
		QetAppTest::view()->startPartPlacement(first, QPointF(100, 100));
		click(folio, QPointF(200, 200));
		folio->clearEventInterface();
		QTimer::singleShot(0, [number]() {
			auto *dialog = qobject_cast<PlaceLabelPartDialog *>(QApplication::activeModalWidget());
			if (!dialog) return;
			dialog->setLabel(QStringLiteral("K9"));
			dialog->setPart(number);
			dialog->accept();
		});
		PlaceLabelPartDialog::askFor(placed(folio).first(), nullptr, first);
		return placed(folio).first();
	};
	Element *coil = answered(QStringLiteral("NOTYPE"));
	QCOMPARE(info(coil, QETInformation::ELMT_LABEL), QStringLiteral("K9"));
	QCOMPARE(info(coil, QETInformation::ELMT_MANUFACTURER_REF), QStringLiteral("NOTYPE"));
	QVERIFY(info(coil, QETInformation::ELMT_DEVICE_TYPE).isEmpty());
	QVERIFY(info(coil, QStringLiteral("voltage_rating")).isEmpty());

	coil = answered(QString());
	QCOMPARE(info(coil, QETInformation::ELMT_LABEL), QStringLiteral("K9"));
	QVERIFY(info(coil, QETInformation::ELMT_MANUFACTURER_REF).isEmpty());
	QVERIFY(info(coil, QETInformation::ELMT_MANUFACTURER).isEmpty());
	QVERIFY(info(coil, QETInformation::ELMT_DEVICE_TYPE).isEmpty());

	coil = answered(QStringLiteral("CON-9"));
	QCOMPARE(info(coil, QETInformation::ELMT_MANUFACTURER_REF), QStringLiteral("CON-9"));
	QCOMPARE(info(coil, QETInformation::ELMT_DEVICE_TYPE), QStringLiteral("PP-CONTACTOR"));
}

	/// Two lists have one number: the line clicked is taken
void tst_partplacement::suggestionIsTheLineChosen()
{
	QFile file(MaterialList::configuredPath());
	QVERIFY(file.open(QIODevice::ReadOnly));
	const QByteArray before = file.readAll();
	file.close();
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("manufacturer;manufacturer_reference;description;device_type\n"
			   ";CON-9;No maker;\nAcme;CON-9;Contactor 9 A;PP-CONTACTOR\n");
	file.close();
	Diagram *folio = QetAppTest::diagram();
	QetAppTest::view()->startElementPlacement(
				ElementsLocation(QStringLiteral("custom://pp_coil.elmt")), QPointF(100, 100));
	click(folio, QPointF(200, 200));
	folio->clearEventInterface();
	PlaceLabelPartDialog dialog(placed(folio).first());
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write(before);
	file.close();
	dialog.show();
	auto *field = dialog.findChild<QLineEdit *>(QStringLiteral("placePart"));
	QTest::keyClicks(field, QStringLiteral("CON"));
	auto *completer = dialog.findChild<QCompleter *>();
	QVERIFY(completer);
	QCOMPARE(completer->completionModel()->rowCount(), 1);
	emit completer->activated(completer->completionModel()->index(0, 0));
	QCOMPARE(dialog.record().value(QStringLiteral("device_type")), QStringLiteral("PP-CONTACTOR"));
}

void tst_partplacement::shortcutBar()
{
	const MaterialRecord contactor = part(QStringLiteral("CON-9"));
	const QString id = PartPlacement::idOf(contactor);
	QMenu menu;
	QAction *add = PartPlacement::addPinAction(&menu, contactor);
	QVERIFY(add->isEnabled());
	add->trigger();
	QCOMPARE(ShortcutBarSettings::ids(ShortcutBarSettings::Canvas).last(), id);
	QVERIFY(!PartPlacement::addPinAction(&menu, part(QStringLiteral("NOTYPE")))->isEnabled());

	const QString gone = QStringLiteral("part://Acme/GONE-1");
	ShortcutBarSettings::setPinned(gone, true);
	ElementPickerPopup popup(nullptr);
	QSignalSpy chosen(&popup, &ElementPickerPopup::partChosen);
	popup.popUpShortcutBar(QPoint(10, 10), ShortcutBarSettings::Canvas);
	QToolButton *tile = nullptr, *gone_tile = nullptr;
	for (QToolButton *button : popup.findChildren<QToolButton *>()) {
		if (button->toolTip().startsWith(QLatin1String("CON-9"))) tile = button;
		if (button->toolTip().startsWith(QLatin1String("GONE-1"))) gone_tile = button;
	}
	QVERIFY(tile && gone_tile);
	QVERIFY(tile->isEnabled() && !tile->icon().isNull());
	QVERIFY(!gone_tile->isEnabled());
	tile->click();
	QCOMPARE(chosen.size(), 1);
	QVERIFY(chosen.first().first().value<MaterialRecord>() == contactor);

	PartPlacement::addPinAction(&menu, contactor)->trigger();
	QVERIFY(!ShortcutBarSettings::isPinned(id));
	QVERIFY(ShortcutBarSettings::isPinned(gone));
}

void tst_partplacement::panelFindsParts()
{
	PartsPanelDockWidget panel;
	panel.refresh();
	auto *view = panel.findChild<PartsPanelView *>();
	auto *model = qobject_cast<PartsPanelModel *>(view->model());
	QCOMPARE(model->rowCount(), 7);
	auto *search = panel.findChild<QLineEdit *>(QStringLiteral("partsPanelSearch"));
	search->setText(QStringLiteral("flow ifm"));
	QTRY_COMPARE(model->rowCount(), 1);
	QCOMPARE(model->index(0, 0).data().toString(), QStringLiteral("SM 7/0%1"));

	QSignalSpy asked(&panel, &PartsPanelDockWidget::placeRequested);
	QTest::keyClick(search, Qt::Key_Return);
	QCOMPARE(asked.size(), 1);
	emit view->doubleClicked(model->index(0, 0));
	QCOMPARE(asked.size(), 2);

	search->clear();
	auto *category = panel.findChild<QComboBox *>(QStringLiteral("partsPanelCategory"));
	category->setCurrentIndex(category->findData(QStringLiteral("contactor")));
	emit category->activated(category->currentIndex());
	QCOMPARE(model->rowCount(), 2);
		//A category of the list's own, by its own name
	QVERIFY(category->findData(QStringLiteral("Flow sensors")) > 0);
}

	/// A list changed while the panel is in use: the category chosen still
	/// goes with the right parts
void tst_partplacement::panelFollowsTheLists()
{
	PartsPanelDockWidget panel;
	panel.refresh();
	auto *model = qobject_cast<PartsPanelModel *>(panel.findChild<PartsPanelView *>()->model());
	auto *category = panel.findChild<QComboBox *>(QStringLiteral("partsPanelCategory"));
	category->setCurrentIndex(category->findData(QStringLiteral("Flow sensors")));
	emit category->activated(category->currentIndex());
	QCOMPARE(model->rowCount(), 1);

	QFile file(MaterialList::configuredPath());
	QVERIFY(file.open(QIODevice::ReadOnly));
	const QByteArray before = file.readAll();
	file.close();
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write(before + "Acme;EXTRA;Thing;;;other\n");
	file.close();
	emit category->activated(category->currentIndex());
	const int found = model->rowCount();
	const QString number = model->index(0, 0).data().toString();
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write(before);
	file.close();
	QCOMPARE(found, 1);
	QCOMPARE(number, QStringLiteral("SM 7/0%1"));
}

void tst_partplacement::panelDrag()
{
	PartsPanelModel model;
	model.setParts({part(QStringLiteral("CON-9")), part(QStringLiteral("NOTYPE"))});
	QVERIFY(model.flags(model.index(0, 0)) & Qt::ItemIsDragEnabled);
	QVERIFY(!(model.flags(model.index(1, 0)) & Qt::ItemIsDragEnabled));

	DiagramView *view = QetAppTest::view();
	Diagram *folio = view->diagram();
	const auto items = folio->items().size();
	QScopedPointer<QMimeData> mime(model.mimeData({model.index(0, 0)}));
		//As a real drag: entered, moved, dropped
	QDragEnterEvent enter(QPoint(50, 50), Qt::CopyAction, mime.data(), Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(view->viewport(), &enter);
	QVERIFY(enter.isAccepted());
	QDragMoveEvent move(QPoint(50, 50), Qt::CopyAction, mime.data(), Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(view->viewport(), &move);
	QVERIFY(move.isAccepted());
	QDropEvent drop(QPointF(50, 50), Qt::CopyAction, mime.data(), Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(view->viewport(), &drop);
	QTRY_VERIFY(qobject_cast<DiagramEventAddElement *>(folio->eventInterface()));
	click(folio, QPointF(200, 200));
	folio->clearEventInterface();
	QCOMPARE(placed(folio).size(), 1);
	QCOMPARE(info(placed(folio).first(), QETInformation::ELMT_MANUFACTURER_REF), QStringLiteral("CON-9"));
		//The number was not dropped as a text as well
	folio->undoStack().undo();
	QCOMPARE(folio->items().size(), items);
}

QET_APP_TEST_MAIN(tst_partplacement)

#include "tst_partplacement.moc"
