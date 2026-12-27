// SPDX-License-Identifier: GPL-2.0-or-later
#include "qetapptest.h"

#include <ElementsCollection/elementslocation.h>
#include <ElementsCollection/xmlelementcollection.h>
#include <devicebyid.h>
#include <devicetype/devicetype.h>
#include <diagram.h>
#include <factory/elementfactory.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/structureboxitem.h>
#include <qetgraphicsitem/terminal.h>
#include <qetproject.h>
#include <qetresult.h>
#include <ui/contactgroupselectiondialog.h>
#include <ui/elementpropertieswidget.h>
#include <ui/linksingleelementwidget.h>
#include <undocommand/linkelementcommand.h>
#include <utils/qetsettings.h>

#include <QAction>
#include <QCompleter>
#include <QDialog>
#include <QDomDocument>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSqlQuery>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QUndoStack>
#include <QVBoxLayout>
#include <QtTest>

/**
	Linking a contact to its device by typing the ID of the device
	(DeviceById and the field of LinkSingleElementWidget): its label, or
	its label with its place. Several devices with the ID: the user says
	which, it is never guessed.
*/
class tst_devicebyid : public QObject
{
	Q_OBJECT

	static QString define(QETProject &project, const QString &name, const QString &link_type,
						  const QString &kind, const QString &more = QString())
	{
		QDomDocument document;
		document.setContent(QStringLiteral(
			"<definition type=\"element\" link_type=\"%1\" width=\"40\" height=\"40\" hotspot_x=\"10\" hotspot_y=\"20\">"
			"<uuid uuid=\"%2\"/><names><name lang=\"en\">%3</name></names>"
			"<kindInformations><kindInformation name=\"type\">%4</kindInformation>%5</kindInformations>"
			"<description><line x1=\"0\" y1=\"-10\" x2=\"0\" y2=\"10\"/>"
			"<terminal x=\"0\" y=\"10\" orientation=\"s\" uuid=\"%6\" name=\"\"/></description></definition>")
				.arg(link_type, QUuid::createUuid().toString(), name, kind, more,
					 QUuid::createUuid().toString()));
		project.embeddedElementCollection()->addElementDefinition(QStringLiteral("import"), name, document.documentElement());
		return QStringLiteral("embed://import/") + name + QStringLiteral(".elmt");
	}

	static Element *place(Diagram *folio, const QString &location, QPointF pos,
						  const QMap<QString, QString> &values = {})
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
					ElementsLocation(location, folio->project()), nullptr, &state);
		if (state || !element) return nullptr;
		folio->addItem(element);
		element->setPos(pos);
		DiagramContext info = element->elementInformations();
		for (auto it = values.cbegin() ; it != values.cend() ; ++it) info.addValue(it.key(), it.value());
		element->setElementInformations(info);
		return element;
	}

		//Two folios. K1 at CP1 and at CP2, K2 at CP1, a PLC card K3 and a
		//coil with no label; a contact at CP2 on the first folio
	struct Plant
	{
		QETProject project;
		Diagram *first = nullptr, *second = nullptr;
		Element *k1_cp1 = nullptr, *k1_cp2 = nullptr, *k2 = nullptr, *contact = nullptr;
		QString coil, slave;

		Plant()
		{
			first = project.addNewDiagram();
			second = project.addNewDiagram();
			coil = define(project, QStringLiteral("coil"), QStringLiteral("master"), QStringLiteral("coil"));
			slave = define(project, QStringLiteral("contact"), QStringLiteral("slave"), QStringLiteral("simple"),
						   QStringLiteral("<kindInformation name=\"state\">NO</kindInformation>"));
			const QString card = define(project, QStringLiteral("card"), QStringLiteral("master"), QStringLiteral("plc"));
			k1_cp1 = device(first, coil, QPointF(100, 100), QStringLiteral("K1"), QStringLiteral("CP1"));
			k2 = device(first, coil, QPointF(200, 100), QStringLiteral("-K2"), QStringLiteral("CP1"));
			device(first, card, QPointF(300, 100), QStringLiteral("K3"), QStringLiteral("CP1"));
			place(first, coil, QPointF(400, 100));
			k1_cp2 = device(second, coil, QPointF(100, 100), QStringLiteral("K1"), QStringLiteral("CP2"));
			contact = place(first, slave, QPointF(100, 300),
				{{QStringLiteral("plant"), QStringLiteral("F")}, {QStringLiteral("location"), QStringLiteral("CP2")}});
				//The steps counted are those of the ID typed, not of the folios added
			project.undoStack()->clear();
		}

		static Element *device(Diagram *folio, const QString &symbol, QPointF pos,
							   const QString &label, const QString &location)
		{
			return place(folio, symbol, pos, {{QStringLiteral("label"), label},
				{QStringLiteral("plant"), QStringLiteral("F")}, {QStringLiteral("location"), location}});
		}
	};

	static QStringList ids(const QList<DeviceById::Device> &devices)
	{
		QStringList list;
		for (const DeviceById::Device &device : devices) list << device.id;
		return list;
	}

	static QLineEdit *field(QWidget *widget) {return widget->findChild<QLineEdit *>(QStringLiteral("m_id_field"));}
	static QLabel *message(QWidget *widget) {return widget->findChild<QLabel *>(QStringLiteral("m_id_message"));}

		//As typed by hand: the old text selected, the new one, Enter
	static void type(QWidget *widget, const QString &id)
	{
		QLineEdit *edit = field(widget);
		edit->selectAll();
		if (id.isEmpty()) QTest::keyClick(edit, Qt::Key_Delete);
		else QTest::keyClicks(edit, id);
		QTest::keyClick(edit, Qt::Key_Return);
	}

		//Answer the next question once it is open. @p seen counts them
	static void answer(int row, QStringList *rows, int *seen)
	{
		QTimer::singleShot(0, qApp, [row, rows, seen]() {
			auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
			if (!dialog) return;
			++*seen;
			*rows = dialog->comboBoxItems();
			if (row < 0) {
				dialog->reject();
				return;
			}
			dialog->setTextValue(rows->value(row));
			dialog->accept();
		});
	}

  private slots:
	void initTestCase() {QETProject::setBackupEnabled(false);}
	void init() {QetSettings::setDuplicateLabelsCaseSensitive(false);}

	void whatIsAnIdOfADevice_data()
	{
		QTest::addColumn<QString>("label");
		QTest::addColumn<QString>("id");
		QTest::addColumn<QString>("typed");
		QTest::addColumn<bool>("is");
		const QString k1 = QStringLiteral("K1"), full = QStringLiteral("=F+CP1-K1");
		QTest::newRow("label") << k1 << full << "K1" << true;
		QTest::newRow("label with sign") << k1 << full << "-K1" << true;
		QTest::newRow("label kept with sign") << "-K1" << full << "K1" << true;
		QTest::newRow("spaces around") << k1 << full << " K1 " << true;
		QTest::newRow("other case") << k1 << full << "k1" << true;
		QTest::newRow("location") << k1 << full << "+CP1-K1" << true;
		QTest::newRow("full") << k1 << full << "=F+CP1-K1" << true;
		QTest::newRow("other location") << k1 << full << "+CP2-K1" << false;
		QTest::newRow("other plant") << k1 << full << "=G+CP1-K1" << false;
		QTest::newRow("part of a label") << k1 << full << "K" << false;
		QTest::newRow("longer label") << k1 << full << "K11" << false;
		QTest::newRow("part of a location") << k1 << "=F+CP-1-K1" << "-1-K1" << false;
		QTest::newRow("nothing") << k1 << full << "" << false;
		QTest::newRow("sign alone") << k1 << full << "-" << false;
		QTest::newRow("higher levels") << k1 << "==A=F++S+CP1-K1" << "==A=F++S+CP1-K1" << true;
		QTest::newRow("without the ==") << k1 << "==A=F++S+CP1-K1" << "=F++S+CP1-K1" << true;
		QTest::newRow("without the ++") << k1 << "==A=F++S+CP1-K1" << "+CP1-K1" << true;
		QTest::newRow("half a ==") << k1 << "==A=F++S+CP1-K1" << "=A=F++S+CP1-K1" << false;
	}
	void whatIsAnIdOfADevice()
	{
		QFETCH(QString, label);
		QFETCH(QString, id);
		QFETCH(QString, typed);
		QFETCH(bool, is);
		DeviceById::Device device;
		device.label = label;
		device.id = id;
		QCOMPARE(DeviceById::matches(device, typed, Qt::CaseInsensitive), is);
	}

	void devicesOfAProject()
	{
		Plant plant;
		QVERIFY(plant.contact && plant.k1_cp2);
			//No PLC card, no coil without a label; its own place first
		QCOMPARE(ids(DeviceById::devicesFor(plant.contact)),
				 QStringList({"=F+CP2-K1", "=F+CP1-K1", "=F+CP1-K2"}));
		QCOMPARE(ids(DeviceById::find(DeviceById::devicesFor(plant.contact), "K2")), QStringList("=F+CP1-K2"));
		QCOMPARE(ids(DeviceById::find(DeviceById::devicesFor(plant.contact), "+CP1-K1")), QStringList("=F+CP1-K1"));
		QCOMPARE(ids(DeviceById::find(DeviceById::devicesFor(plant.contact), "K1")), QStringList({"=F+CP2-K1", "=F+CP1-K1"}));
		QVERIFY(DeviceById::find(DeviceById::devicesFor(plant.contact), "K3").isEmpty());
			//Letter case as the duplicate check has it
		QCOMPARE(DeviceById::find(DeviceById::devicesFor(plant.contact), "k2").size(), 1);
		QetSettings::setDuplicateLabelsCaseSensitive(true);
		QVERIFY(DeviceById::find(DeviceById::devicesFor(plant.contact), "k2").isEmpty());
	}

	void aBoxAndItsLevels()
	{
			//A box gives its place, and its level before the label: once,
			//also when the label has it already
		Plant plant;
		Element *inside = place(plant.first, plant.coil, QPointF(500, 100),
								{{QStringLiteral("label"), QStringLiteral("K7")}});
		Element *named = place(plant.first, plant.coil, QPointF(540, 100),
							   {{QStringLiteral("label"), QStringLiteral("-A1-K8")}});
		auto *box = new StructureBoxItem(QPointF(450, 50), QPointF(600, 160));
		box->setLocation(QStringLiteral("CP-9"));
		box->setPrefix(QStringLiteral("A1"));
		plant.first->addItem(box);
		QCOMPARE(DeviceById::idOf(inside), QStringLiteral("+CP-9-A1-K7"));
		QCOMPARE(DeviceById::idOf(named), QStringLiteral("+CP-9-A1-K8"));
			//The database, which gives the ID on folios not built, says the same
		for (Element *master : {inside, named, plant.k1_cp1, plant.k2}) {
			QSqlQuery query = plant.project.dataBase()->newQuery(QStringLiteral(
				"SELECT structure_id FROM qet_devices WHERE device_uuid = '%1'").arg(master->uuid().toString()));
			QVERIFY(query.next());
			QCOMPARE(query.value(0).toString(), DeviceById::idOf(master));
		}
	}

	void typedInThePanel()
	{
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		ElementPropertiesWidget panel(plant.contact);
		panel.setLiveEdit(true);
		QVERIFY(field(&panel));
		QVERIFY(field(&panel)->text().isEmpty());

		type(&panel, "K2");
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.k2}));
		QCOMPARE(stack->count(), 1);
		QTRY_COMPARE(field(&panel)->text(), QStringLiteral("=F+CP1-K2"));

			//Another ID: it goes to that device, in one step
		type(&panel, "+CP1-K1");
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.k1_cp1}));
		QVERIFY(plant.k2->linkedElements().isEmpty());

			//Its own ID again changes nothing
		const int steps = stack->index();
		type(&panel, "=F+CP1-K1");
		QCOMPARE(stack->index(), steps);
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.k1_cp1}));

			//No such device: said, and the link it has stays
		type(&panel, "K9");
		QVERIFY(!message(&panel)->isHidden());
		QVERIFY(message(&panel)->text().contains("K9"));
		QCOMPARE(stack->index(), steps);
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.k1_cp1}));

			//Emptied: unlinked
		type(&panel, QString());
		QVERIFY(plant.contact->isFree());
		while (stack->canUndo()) stack->undo();
		QVERIFY(plant.contact->isFree());
		QVERIFY(plant.k2->linkedElements().isEmpty() && plant.k1_cp1->linkedElements().isEmpty());
	}

	void undoKeyInTheField()
	{
			//With nothing typed to take back, Ctrl+Z in the field undoes the link
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		QWidget window;
		auto *layout = new QVBoxLayout(&window);
		auto *panel = new ElementPropertiesWidget(plant.contact);
		panel->setLiveEdit(true);
		layout->addWidget(panel);
		QAction *undo = stack->createUndoAction(&window);
		undo->setShortcuts(QKeySequence::Undo);
		QAction *redo = stack->createRedoAction(&window);
		redo->setShortcuts(QKeySequence::Redo);
		window.addActions({undo, redo});
		window.show();
		window.activateWindow();
		QVERIFY(QTest::qWaitForWindowActive(&window));

		field(panel)->setFocus();
		QTest::keyClicks(field(panel), "K2");
		QTest::keyClick(field(panel), Qt::Key_Return);
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.k2}));
		QTRY_COMPARE(field(panel)->text(), QStringLiteral("=F+CP1-K2"));
		field(panel)->setFocus();
		QTest::keySequence(field(panel), QKeySequence::Undo);
		QVERIFY(plant.contact->isFree());
		QTRY_VERIFY(field(panel)->text().isEmpty());
		field(panel)->setFocus();
		QTest::keySequence(field(panel), QKeySequence::Redo);
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.k2}));
		QTRY_COMPARE(field(panel)->text(), QStringLiteral("=F+CP1-K2"));

			//While an ID is being typed, it takes back what was typed
		field(panel)->setFocus();
		QTest::keyClicks(field(panel), "9");
		QTest::keySequence(field(panel), QKeySequence::Undo);
		QCOMPARE(field(panel)->text(), QStringLiteral("=F+CP1-K2"));
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.k2}));
	}

	void movingIsUndone()
	{
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		plant.contact->linkToElement(plant.k2);
		{
			ElementPropertiesWidget panel(plant.contact);
			panel.setLiveEdit(true);
			QCOMPARE(field(&panel)->text(), QStringLiteral("=F+CP1-K2"));
			type(&panel, "+CP2-K1");
		}
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.k1_cp2}));
		QCOMPARE(stack->count(), 1);
		stack->undo();
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.k2}));
		QVERIFY(plant.k1_cp2->linkedElements().isEmpty());
		stack->redo();
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.k1_cp2}));
		QVERIFY(plant.k2->linkedElements().isEmpty());
	}

	void severalDevicesAreAsked()
	{
		Plant plant;
		ElementPropertiesWidget panel(plant.contact);
		panel.setLiveEdit(true);
		QStringList rows;
		int seen = 0;

			//Cancelled: not linked, not even to the one of its own place
		answer(-1, &rows, &seen);
		type(&panel, "K1");
		QCOMPARE(seen, 1);
		QCOMPARE(rows.size(), 2);
		QVERIFY(rows.at(0).startsWith("=F+CP2-K1") && rows.at(0).contains('2'));
		QVERIFY(rows.at(1).startsWith("=F+CP1-K1"));
		QVERIFY(plant.contact->isFree());
		QCOMPARE(plant.project.undoStack()->count(), 0);

		answer(1, &rows, &seen);
		type(&panel, "K1");
		QCOMPARE(seen, 2);
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.k1_cp1}));
	}

	void aSuggestionIsPicked()
	{
		Plant plant;
		ElementPropertiesWidget panel(plant.contact);
		panel.setLiveEdit(true);
		QTest::keyClicks(field(&panel), "K1");
		QCompleter *completer = field(&panel)->completer();
		QVERIFY(completer);
		QCOMPARE(completer->completionCount(), 2);
		completer->setCurrentRow(1);
		QCOMPARE(completer->currentCompletion(), QStringLiteral("=F+CP1-K1"));
		field(&panel)->setText(completer->currentCompletion());
		emit completer->activated(completer->currentCompletion());
		QTRY_COMPARE(plant.contact->linkedElements(), QList<Element *>({plant.k1_cp1}));
		QCOMPARE(plant.project.undoStack()->count(), 1);
	}

	void typedInTheWindow()
	{
			//The properties window links with its OK button, in one step
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		ElementPropertiesWidget window(plant.contact);
		type(&window, "K2");
		QVERIFY(plant.contact->isFree());
		QVERIFY(message(&window)->text().contains("=F+CP1-K2"));
		window.apply();
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.k2}));
		QCOMPARE(stack->count(), 1);

			//Typed over before OK: what was chosen first is forgotten
		ElementPropertiesWidget again(plant.contact);
		type(&again, "+CP1-K1");
		type(&again, "K9");
		again.apply();
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.k2}));
		QCOMPARE(stack->count(), 1);

		type(&again, "+CP1-K1");
		again.apply();
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.k1_cp1}));
		stack->undo();
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.k2}));

		ElementPropertiesWidget last(plant.contact);
		type(&last, QString());
		QVERIFY(!plant.contact->isFree());
		last.apply();
		QVERIFY(plant.contact->isFree());
	}

	void enterDoesNotCloseTheWindow()
	{
		Plant plant;
		QDialog dialog;
		auto *layout = new QVBoxLayout(&dialog);
		auto *window = new ElementPropertiesWidget(plant.contact);
		auto *ok = new QPushButton(QStringLiteral("OK"));
		ok->setDefault(true);
		connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
		layout->addWidget(window);
		layout->addWidget(ok);
		dialog.show();
		QVERIFY(QTest::qWaitForWindowExposed(&dialog));
		field(window)->setFocus();
		type(window, "K2");
		QVERIFY(dialog.isVisible());
			//Nothing more to look up: Enter is the window's again
		QTest::keyClick(field(window), Qt::Key_Return);
		QVERIFY(!dialog.isVisible());
	}

	void aFolioNotBuiltYet()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("plant.qet"));
		QUuid contact, coil;
		{
			Plant plant;
			for (int i = 0 ; i < 2 ; ++i) plant.project.addNewDiagram();
			contact = plant.contact->uuid();
			coil = plant.k1_cp2->uuid();
			plant.project.setFilePath(path);
			QVERIFY(plant.project.write().isOk());
		}
		QETProject project(path);
		project.buildFolioToShow(project.folios().first());
		Element *slave = nullptr;
		for (Element *element : project.folios().first()->elements())
			if (element->uuid() == contact) slave = element;
		QVERIFY(slave);
		const int unbuilt = project.unloadedFolioCount();
		QVERIFY(unbuilt >= 1 && !project.folios().at(1)->isLoaded());

			//Found with nothing built, as on built folios
		QCOMPARE(ids(DeviceById::devicesFor(slave)), QStringList({"=F+CP2-K1", "=F+CP1-K1", "=F+CP1-K2"}));
		QCOMPARE(project.unloadedFolioCount(), unbuilt);
			//Linked: its folio is built, and only it
		ElementPropertiesWidget panel(slave);
		panel.setLiveEdit(true);
		type(&panel, "+CP2-K1");
		QCOMPARE(slave->linkedElements().size(), 1);
		QCOMPARE(slave->linkedElements().first()->uuid(), coil);
		QCOMPARE(project.unloadedFolioCount(), unbuilt - 1);
	}

	void aFullDeviceTypeIsRefused()
	{
		Plant plant;
		DeviceType type_of_k2;
		type_of_k2.name = QStringLiteral("RELAY");
		type_of_k2.parts = {
			{QStringLiteral("master"), QStringLiteral("coil"), QString(), {{plant.coil, {QString()}, {}}}},
			{QStringLiteral("slave"), QStringLiteral("simple"), QStringLiteral("NO"), {{plant.slave, {QStringLiteral("13")}, {}}}}};
		plant.project.setDeviceType(type_of_k2);
		plant.project.setFollowDeviceTypes(true);
		DiagramContext info = plant.k2->elementInformations();
		info.addValue(QStringLiteral("device_type"), type_of_k2.name);
		plant.k2->setElementInformations(info);
		Element *other = place(plant.first, plant.slave, QPointF(200, 300));
		{
			ElementPropertiesWidget panel(plant.contact);
			panel.setLiveEdit(true);
			type(&panel, "K2");
				//Linked, and it takes the free part's terminal: the symbol is replaced
			QTRY_VERIFY(!plant.contact->scene());
		}
		QCOMPARE(plant.k2->linkedElements().size(), 1);

		ElementPropertiesWidget panel(other);
		panel.setLiveEdit(true);
		int warned = 0;
		QTimer::singleShot(0, qApp, [&warned]() {
			if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
				++warned;
				box->accept();
			}
		});
		type(&panel, "K2");
		QCOMPARE(warned, 1);
		QVERIFY(other->isFree());
		QCOMPARE(plant.k2->linkedElements().size(), 1);
	}

	void aFullDeviceIsAskedAbout()
	{
		Plant plant;
		const QString small = define(plant.project, QStringLiteral("small"), QStringLiteral("master"),
			QStringLiteral("coil"), QStringLiteral("<kindInformation name=\"max_slaves\">1</kindInformation>"));
		Element *k4 = Plant::device(plant.first, small, QPointF(500, 100), QStringLiteral("K4"), QStringLiteral("CP1"));
		k4->linkToElement(place(plant.first, plant.slave, QPointF(200, 300)));
		for (const auto button : {QMessageBox::No, QMessageBox::Yes}) {
			ElementPropertiesWidget panel(plant.contact);
			panel.setLiveEdit(true);
			QTimer::singleShot(0, qApp, [button]() {
				if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
					box->button(button)->click();
			});
			type(&panel, "K4");
			QCOMPARE(plant.contact->isFree(), button == QMessageBox::No);
		}
		QCOMPARE(k4->linkedElements().size(), 2);
	}

	void contactGroupsAreAskedAndUndone()
	{
			//Two devices with numbered contacts: K5 has 13 and 23, K6 has 43
		Plant plant;
		const auto group = [](const char *label) {
			ElementData::SlaveContactGroup contact;
			contact.labels = QStringList(QString::fromLatin1(label));
			return contact;
		};
		const auto grouped = [&](const char *name, qreal x, const QVector<ElementData::SlaveContactGroup> &groups) {
			Element *device = Plant::device(plant.first, plant.coil, QPointF(x, 100),
											QString::fromLatin1(name), QStringLiteral("CP1"));
			ElementData data = device->elementData();
			data.m_slave_contact_groups_enabled = true;
			data.m_slave_contact_groups = groups;
			device->setElementData(data);
			return device;
		};
		Element *k5 = grouped("K5", 500, {group("13"), group("23")});
		Element *k6 = grouped("K6", 600, {group("43")});
		auto *link = new LinkElementCommand(plant.contact);
		link->setLink(k5);
		link->setGroupIndex(1);
		plant.project.undoStack()->push(link);
		Terminal *pin = plant.contact->terminals().first();
		QCOMPARE(pin->name(), QStringLiteral("23"));

		{
			ElementPropertiesWidget panel(plant.contact);
			panel.setLiveEdit(true);
			int asked = 0;
			QTimer::singleShot(0, qApp, [&asked]() {
				if (auto *dialog = qobject_cast<ContactGroupSelectionDialog *>(QApplication::activeModalWidget())) {
					++asked;
					auto *table = dialog->findChild<QTableWidget *>();
					table->selectRow(0);
					emit table->cellDoubleClicked(0, 0);
				}
			});
			type(&panel, "K6");
			QCOMPARE(asked, 1);
		}
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({k6}));
		QCOMPARE(pin->name(), QStringLiteral("43"));
		plant.project.undoStack()->undo();
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({k5}));
		QCOMPARE(k5->groupIndexForElement(plant.contact), 1);
		QCOMPARE(pin->name(), QStringLiteral("23"));
		plant.project.undoStack()->redo();
		QCOMPARE(pin->name(), QStringLiteral("43"));

			//To a device without groups: the terminal has its own name again
		{
			ElementPropertiesWidget panel(plant.contact);
			panel.setLiveEdit(true);
			type(&panel, "K2");
		}
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.k2}));
		QCOMPARE(pin->name(), QString());
		plant.project.undoStack()->undo();
		QCOMPARE(pin->name(), QStringLiteral("43"));
	}

	void onlyContactsHaveTheField()
	{
		Plant plant;
		LinkSingleElementWidget contact(plant.contact);
		QVERIFY(!field(&contact)->isHidden());
		const QString channel = define(plant.project, QStringLiteral("channel"), QStringLiteral("slave"),
									   QStringLiteral("plc"));
		Element *point = place(plant.first, channel, QPointF(300, 300));
		QVERIFY(point);
		QCOMPARE(point->elementData().m_slave_type, ElementData::PLCSlave);
		LinkSingleElementWidget plc(point);
		QVERIFY(field(&plc)->isHidden());
		const QString arrow = define(plant.project, QStringLiteral("arrow"), QStringLiteral("next_report"), QString());
		Element *report = place(plant.first, arrow, QPointF(400, 300));
		QVERIFY(report);
		LinkSingleElementWidget link(report);
		QVERIFY(field(&link)->isHidden());
	}
};

QET_APP_TEST_MAIN(tst_devicebyid)
#include "tst_devicebyid.moc"
