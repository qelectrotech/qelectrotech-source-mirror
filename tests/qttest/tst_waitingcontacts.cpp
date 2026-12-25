// SPDX-License-Identifier: GPL-2.0-or-later
#include "qetapptest.h"

#include <ElementsCollection/elementslocation.h>
#include <ElementsCollection/xmlelementcollection.h>
#include <autoNum/elementautonumschemecommand.h>
#include <dataBase/projectdatabase.h>
#include <devicebyid.h>
#include <diagram.h>
#include <diagramcontent.h>
#include <duplicatelabels.h>
#include <factory/elementfactory.h>
#include <qetgraphicsitem/dynamicelementtextitem.h>
#include <qetgraphicsitem/element.h>
#include <qetapp.h>
#include <qetinformation.h>
#include <qetproject.h>
#include <qetresult.h>
#include <devicetype/devicetype.h>
#include <devicetype/devicetypecheck.h>
#include <devicetype/devicetypelink.h>
#include <projectcheck/checkfixes.h>
#include <ui/elementinfopartwidget.h>
#include <ui/elementinfowidget.h>
#include <ui/elementpropertieswidget.h>
#include <undocommand/addgraphicsobjectcommand.h>
#include <undocommand/changeelementinformationcommand.h>
#include <undocommand/deleteqgraphicsitemcommand.h>
#include <undocommand/linkelementcommand.h>
#include <undocommand/removediagramcommand.h>
#include <diagramcommands.h>
#include <diagramevent/macrolabels.h>
#include <qetgraphicsitem/structureboxitem.h>
#include <replacesymbols.h>
#include <ui/placelabelpartdialog.h>

#include <QAction>
#include <QScopeGuard>
#include <QDialog>
#include <QDomDocument>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPushButton>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QUndoStack>
#include <QVBoxLayout>
#include <QtTest>

/**
	Contacts waiting for the device of their ID (WaitingContacts), in a
	project where they may (QETProject::contactsFollowId()).
*/
class tst_waitingcontacts : public QObject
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

		//A coil with no label and a contact, each on its folio
	struct Plant
	{
		QETProject project;
		Diagram *first = nullptr, *second = nullptr;
		Element *coil = nullptr, *contact = nullptr;
		QString coil_symbol, contact_symbol;

		explicit Plant(bool follow = true, const QString &more = QString())
		{
			first = project.addNewDiagram();
			second = project.addNewDiagram();
			coil_symbol = define(project, QStringLiteral("coil"), QStringLiteral("master"), QStringLiteral("coil"), more);
			contact_symbol = define(project, QStringLiteral("contact"), QStringLiteral("slave"), QStringLiteral("simple"),
									QStringLiteral("<kindInformation name=\"state\">NO</kindInformation>"));
			coil = place(first, coil_symbol, QPointF(100, 100));
			contact = place(second, contact_symbol, QPointF(100, 300));
			showLabel(contact);
			project.setContactsFollowId(follow);
			project.undoStack()->clear();
		}
	};

	static void showLabel(Element *element)
	{
		auto *text = new DynamicElementTextItem(element);
		text->setTextFrom(DynamicElementTextItem::ElementInfo);
		text->setInfoName(QStringLiteral("label"));
		element->addDynamicTextItem(text);
	}
	static QString shown(Element *element) {return element->dynamicTextItems().first()->toPlainText();}

	static QUndoCommand *labelled(Element *element, const QString &label)
	{
		const DiagramContext old = element->elementInformations();
		DiagramContext info = old;
		info.addValue(QStringLiteral("label"), label);
		return new ChangeElementInformationCommand(element, old, info);
	}
	static void remove(Element *element)
	{
		DiagramContent content;
		content.m_elements << element;
		element->diagram()->undoStack().push(new DeleteQGraphicsItemCommand(element->diagram(), content));
	}
	static void type(Element *contact, const QString &id)
	{
		ElementPropertiesWidget panel(contact);
		panel.setLiveEdit(true);
		auto *edit = panel.findChild<QLineEdit *>(QStringLiteral("m_id_field"));
		edit->selectAll();
		if (id.isEmpty()) QTest::keyClick(edit, Qt::Key_Delete);
		else QTest::keyClicks(edit, id);
		QTest::keyClick(edit, Qt::Key_Return);
	}

  private slots:
	void initTestCase() {QETProject::setBackupEnabled(false);}

	void theSettingIsSavedOnlyWhenOn()
	{
		Plant plant(false);
		QVERIFY(!plant.project.contactsFollowId());
		QVERIFY(!plant.project.toXml().toString().contains(QStringLiteral("contact_ids")));
			//Off: an ID no device has is not kept, and a label the file has
			//from before is not shown
		type(plant.contact, "K9");
		QCOMPARE(plant.project.undoStack()->count(), 0);
		const QString before = shown(plant.contact);
		plant.first->undoStack().push(labelled(plant.contact, "K1"));
		QCOMPARE(shown(plant.contact), before);
		plant.first->undoStack().push(labelled(plant.coil, "K1"));
		QVERIFY(plant.contact->isFree());

			//On: shown, but the coil there already has not just got its ID
		plant.project.setContactsFollowId(true);
		QCOMPARE(shown(plant.contact), QStringLiteral("K1"));
		plant.first->undoStack().push(labelled(plant.contact, "K1"));
		QVERIFY(plant.contact->isFree());
		QTemporaryDir dir;
		plant.project.setFilePath(dir.filePath(QStringLiteral("ids.qet")));
		QVERIFY(plant.project.write().isOk());
		QETProject back(dir.filePath(QStringLiteral("ids.qet")));
		QVERIFY(back.contactsFollowId());
		plant.project.setContactsFollowId(false);
		QCOMPARE(shown(plant.contact), QString());
	}

	void linkedWhenTheCoilGetsTheId()
	{
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		type(plant.contact, "K1");
		QCOMPARE(DeviceById::waitingId(plant.contact), QStringLiteral("K1"));
		QCOMPARE(shown(plant.contact), QStringLiteral("K1"));
		QCOMPARE(stack->count(), 1);

			//Another ID, then the one it waits for: one step
		stack->push(labelled(plant.coil, "K2"));
		QVERIFY(plant.contact->isFree());
		Element *other = place(plant.first, plant.coil_symbol, QPointF(300, 100));
		stack->push(labelled(other, "-K1"));
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({other}));
		QCOMPARE(stack->count(), 3);
		QCOMPARE(shown(plant.contact), QStringLiteral("-K1"));
		QVERIFY(DeviceById::waitingId(plant.contact).isEmpty());

		for (int i = 0 ; i < 2 ; ++i) {
			stack->undo();
			QVERIFY(plant.contact->isFree());
			QCOMPARE(shown(plant.contact), QStringLiteral("K1"));
			stack->redo();
			QCOMPARE(plant.contact->linkedElements(), QList<Element *>({other}));
			QCOMPARE(shown(plant.contact), QStringLiteral("-K1"));
		}
			//Several steps at once, as picked in the undo list
		stack->setIndex(0);
		QVERIFY(plant.contact->isFree());
		QCOMPARE(shown(plant.contact), QString());
		stack->setIndex(3);
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({other}));
			//Undone and something else done: the link is gone with its step
		stack->undo();
		stack->push(labelled(place(plant.first, plant.coil_symbol, QPointF(500, 100)), "K5"));
		QVERIFY(plant.contact->isFree());
		QCOMPARE(stack->count(), 3);
		stack->undo();
		stack->redo();
		QVERIFY(plant.contact->isFree());
			//Renamed: its contacts stay its own
		stack->push(labelled(other, "K1"));
		stack->push(labelled(other, "K7"));
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({other}));
		QCOMPARE(shown(plant.contact), QStringLiteral("K7"));
	}

	void otherStepsWithTheSameContact()
	{
			//One step gives both their ID; the coil is then deleted, and
			//the contact given another ID
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		type(plant.contact, "K9");
		stack->beginMacro(QStringLiteral("both"));
		stack->push(labelled(plant.contact, "K1"));
		stack->push(labelled(plant.coil, "K1"));
		stack->endMacro();
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));
		remove(plant.coil);
		type(plant.contact, "K3");
		QCOMPARE(stack->count(), 4);

		const auto check = [&](int at) {
			const bool linked = at == 2;
			QCOMPARE(plant.contact->linkedElements(), linked ? QList<Element *>({plant.coil}) : QList<Element *>());
			QCOMPARE(DeviceById::waitingId(plant.contact), QStringList({"", "K9", "", "K1", "K3"}).at(at));
			QCOMPARE(shown(plant.contact), QStringList({"", "K9", "K1", "K1", "K3"}).at(at));
		};
		for (int to : {3, 2, 1, 0, 1, 2, 3, 4, 0, 4, 2, 4, 1, 3, 0, 2, 0, 3, 1, 4}) {
			stack->setIndex(to);
			QCOMPARE(stack->index(), to);
			check(to);
			if (QTest::currentTestFailed()) return;
		}
	}

	void placedWithItsLabel()
	{
		Plant plant;
		type(plant.contact, "K1");
		int state = 0;
		Element *coil = ElementFactory::Instance()->createElement(
					ElementsLocation(plant.coil_symbol, &plant.project), nullptr, &state);
		DiagramContext info = coil->elementInformations();
		info.addValue(QStringLiteral("label"), QStringLiteral("K1"));
		coil->setElementInformations(info);
		plant.project.undoStack()->push(new AddGraphicsObjectCommand(coil, plant.first, QPointF(300, 100)));
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({coil}));
		plant.project.undoStack()->undo();
		QVERIFY(plant.contact->isFree());
		QCOMPARE(shown(plant.contact), QStringLiteral("K1"));
		plant.project.undoStack()->redo();
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({coil}));
	}

	void severalDevicesAreNotGuessed()
	{
		Plant plant;
		type(plant.contact, "K1");
		Element *other = place(plant.first, plant.coil_symbol, QPointF(300, 100));
		QUndoStack *stack = plant.project.undoStack();
		stack->beginMacro(QStringLiteral("two"));
		stack->push(labelled(plant.coil, "K1"));
		stack->push(labelled(other, "K1"));
		stack->endMacro();
		QVERIFY(plant.contact->isFree());
		QCOMPARE(shown(plant.contact), QStringLiteral("K1"));

			//Enter on the ID it waits for asks which
		bool asked = false;
		QTimer::singleShot(0, qApp, [&asked]() {
			auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
			if (!dialog) return;
			asked = dialog->comboBoxItems().size() == 2;
			dialog->accept();
		});
		ElementPropertiesWidget panel(plant.contact);
		panel.setLiveEdit(true);
		QTest::keyClick(panel.findChild<QLineEdit *>(QStringLiteral("m_id_field")), Qt::Key_Return);
		QVERIFY(asked);
		QVERIFY(!plant.contact->isFree());
		QVERIFY(DeviceById::waitingId(plant.contact).isEmpty());
	}

	void deletedCoilIsWaitedFor()
	{
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		stack->push(labelled(plant.coil, "K1"));
		type(plant.contact, "K1");
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));
		remove(plant.coil);
		QVERIFY(plant.contact->isFree());
		QCOMPARE(shown(plant.contact), QStringLiteral("K1"));
		stack->undo();
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));
		QVERIFY(plant.contact->elementInformations().value(QStringLiteral("label")).toString().isEmpty());
		stack->redo();
		QCOMPARE(shown(plant.contact), QStringLiteral("K1"));
		Element *next = place(plant.first, plant.coil_symbol, QPointF(300, 100));
		stack->push(labelled(next, "K1"));
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({next}));

			//Another place has a K1 too: the full ID is kept
		Element *far = place(plant.first, plant.coil_symbol, QPointF(500, 100),
							 {{QStringLiteral("location"), QStringLiteral("CP2")}});
		stack->push(labelled(far, "K1"));
		const DiagramContext old = next->elementInformations();
		DiagramContext info = old;
		info.addValue(QStringLiteral("location"), QStringLiteral("CP1"));
		stack->push(new ChangeElementInformationCommand(next, old, info));
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({next}));
		remove(next);
		QCOMPARE(DeviceById::waitingId(plant.contact), QStringLiteral("+CP1-K1"));
		QCOMPARE(shown(plant.contact), QStringLiteral("+CP1-K1"));
	}

	void unlinkedByHandWaitsForNone()
	{
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		type(plant.contact, "K1");
		stack->push(labelled(plant.coil, "K1"));
		auto *unlink = new LinkElementCommand(plant.contact);
		unlink->unlinkAll();
		stack->push(unlink);
		QCOMPARE(shown(plant.contact), QString());
		QVERIFY(DeviceById::waitingId(plant.contact).isEmpty());
			//Emptying the field of one which waits
		type(plant.contact, "K8");
		QCOMPARE(shown(plant.contact), QStringLiteral("K8"));
		type(plant.contact, QString());
		QCOMPARE(shown(plant.contact), QString());
		stack->undo();
		QCOMPARE(shown(plant.contact), QStringLiteral("K8"));
	}

	void theLabelIsStillBeingTyped()
	{
			//K1 on the way to K12 is not the ID of the coil
		Plant plant;
		type(plant.contact, "K1");
		Element *second = place(plant.second, plant.contact_symbol, QPointF(200, 300));
		type(second, "K12");
		QLineEdit edit;
		connect(&edit, &QLineEdit::textEdited, &edit, [&plant](const QString &text) {
			plant.project.undoStack()->push(labelled(plant.coil, text));
		});
		edit.show();
		edit.activateWindow();
		QVERIFY(QTest::qWaitForWindowActive(&edit));
		edit.setFocus();
		QTest::keyClicks(&edit, "K1");
		QVERIFY(plant.contact->isFree());
		QTest::keyClicks(&edit, "2");
		QTest::keyClick(&edit, Qt::Key_Return);
		QVERIFY(plant.contact->isFree());
		QCOMPARE(second->linkedElements(), QList<Element *>({plant.coil}));
		plant.project.undoStack()->undo();
		QVERIFY(second->isFree());
		QCOMPARE(DeviceById::waitingId(second), QStringLiteral("K12"));
	}

	void undoneWithTheCursorInTheLabel_data()
	{
		QTest::addColumn<bool>("on");
		QTest::newRow("contacts wait") << true;
		QTest::newRow("option off") << false;
	}

	void undoneWithTheCursorInTheLabel()
	{
			//Ctrl+Z in the label of the coil, just entered: the step of the
			//project, with its link, and not the letters only. With the
			//option off the field takes back the letters, as before
		QFETCH(bool, on);
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		type(plant.contact, "K5");
		plant.project.setContactsFollowId(on);

		QMainWindow window;
		QAction *undo = stack->createUndoAction(&window), *redo = stack->createRedoAction(&window);
		undo->setShortcut(QKeySequence::Undo);
		redo->setShortcut(QKeySequence::Redo);
		window.addActions({undo, redo});
		auto *info = new ElementInfoWidget(plant.coil);
		info->setLiveEdit(true);
		window.setCentralWidget(info);
		window.show();
		window.activateWindow();
		QVERIFY(QTest::qWaitForWindowActive(&window));
		QLineEdit *label = nullptr;
		for (ElementInfoPartWidget *part : info->findChildren<ElementInfoPartWidget *>())
			if (part->key() == QLatin1String("label")) label = part->findChild<QLineEdit *>();
		QVERIFY(label);
		label->setFocus();
		const int steps = stack->index();

			//Not entered yet: the letters
		QTest::keyClicks(label, "K7");
		QTest::keySequence(label, QKeySequence::Undo);
		QCOMPARE(label->text(), QString());
		QCOMPARE(stack->index(), steps + 1);

		QTest::keyClicks(label, "K5");
		QTest::keyClick(label, Qt::Key_Return);
		QCOMPARE(plant.contact->isFree(), !on);
		QCOMPARE(label->text(), QStringLiteral("K5"));
		QTest::keySequence(label, QKeySequence::Undo);
		QCOMPARE(label->text(), QString());
		QCOMPARE(stack->index(), on ? steps : steps + 1);
		QVERIFY(plant.contact->isFree());
		QCOMPARE(plant.coil->elementInformations().value("label").toString(), QString());
		if (!on) return;
		QCOMPARE(DeviceById::waitingId(plant.contact), QStringLiteral("K5"));
		QCOMPARE(shown(plant.contact), QStringLiteral("K5"));
		QTest::keySequence(label, QKeySequence::Redo);
		QCOMPARE(label->text(), QStringLiteral("K5"));
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));
	}

	void theFieldIsGoneBeforeTheCoil()
	{
			//The ID was typed in a window which is closed by now
		Plant plant;
		auto *edit = new QLineEdit;
		edit->show();
		edit->activateWindow();
		QVERIFY(QTest::qWaitForWindowActive(edit));
		edit->setFocus();
		QTest::keyClicks(edit, "K5");
		QVERIFY(edit->isModified());
		auto *wait = new LinkElementCommand(plant.contact);
		wait->setWaitingId(QStringLiteral("K5"));
		plant.project.undoStack()->push(wait);
		QCOMPARE(DeviceById::waitingId(plant.contact), QStringLiteral("K5"));
		delete edit;
		plant.project.undoStack()->push(labelled(plant.coil, "K5"));
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));
	}

	void thePanelFollowsUndo()
	{
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		type(plant.contact, "K5");
		ElementPropertiesWidget panel(plant.contact);
		panel.setLiveEdit(true);
		auto *field = panel.findChild<QLineEdit *>(QStringLiteral("m_id_field"));
		QVERIFY(field);
		QCOMPARE(field->text(), QStringLiteral("K5"));
		field->setText(QString());
		QTest::keyClicks(field, "K8");
		QTest::keyClick(field, Qt::Key_Return);
		QCOMPARE(DeviceById::waitingId(plant.contact), QStringLiteral("K8"));
		QCOMPARE(field->text(), QStringLiteral("K8"));
		stack->undo();
		QCOMPARE(field->text(), QStringLiteral("K5"));
		stack->undo();
		QCOMPARE(field->text(), QString());
		stack->redo();
		QCOMPARE(field->text(), QStringLiteral("K5"));
			//Not what is being typed
		QTest::keyClicks(field, "1");
		stack->undo();
		QCOMPARE(field->text(), QStringLiteral("K51"));
	}

	void foliosNotBuiltYet()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("lazy.qet"));
		QUuid contact, coil;
		{
			Plant plant;
			type(plant.contact, "K1");
			contact = plant.contact->uuid();
			coil = plant.coil->uuid();
			plant.project.setFilePath(path);
			QVERIFY(plant.project.write().isOk());
		}
		QETProject project(path);
		QVERIFY(project.unloadedFolioCount() > 0);
		Element *master = project.buildSymbol(coil);
		QVERIFY(master);
		QVERIFY(!project.folios().at(1)->isLoaded());
			//The first step after opening
		project.undoStack()->push(labelled(master, "K1"));
		QCOMPARE(master->linkedElements().size(), 1);
		QCOMPARE(master->linkedElements().first()->uuid(), contact);
		QCOMPARE(shown(master->linkedElements().first()), QStringLiteral("K1"));
		project.undoStack()->undo();
		QCOMPARE(shown(project.buildSymbol(contact)), QStringLiteral("K1"));
	}

	void aWaitingIdIsNotInUse()
	{
		Plant plant;
		type(plant.contact, "K1");
		Element *second = place(plant.second, plant.contact_symbol, QPointF(200, 300));
		type(second, "K1");
		QVERIFY(DuplicateLabels::find(&plant.project).isEmpty());
		QVERIFY(!ElementAutoNumSchemeCommand::labelsHeldBesides(&plant.project, plant.coil)
				.contains(QStringLiteral("K1")));
			//Both are linked by the one step
		plant.project.undoStack()->push(labelled(plant.coil, "K1"));
		QCOMPARE(plant.coil->linkedElements().size(), 2);
		plant.project.undoStack()->undo();
		QVERIFY(plant.coil->linkedElements().isEmpty());
	}

	void waitingForAPlaceToo()
	{
			//The coil has the label all along: it gets the ID with its
			//location, its own or that of its folio
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		stack->push(labelled(plant.coil, "K1"));
		type(plant.contact, "+CP1-K1");
		QCOMPARE(shown(plant.contact), QStringLiteral("+CP1-K1"));
		stack->push(labelled(place(plant.first, plant.coil_symbol, QPointF(300, 100)), "K2"));
		QVERIFY(plant.contact->isFree());
		const DiagramContext old = plant.coil->elementInformations();
		DiagramContext info = old;
		info.addValue(QStringLiteral("location"), QStringLiteral("CP1"));
		stack->push(new ChangeElementInformationCommand(plant.coil, old, info));
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));
		stack->undo();
		QVERIFY(plant.contact->isFree());
		QCOMPARE(DeviceById::waitingId(plant.contact), QStringLiteral("+CP1-K1"));
	}

		//At its own place the ID is shown without it, and still is the full
		//one: a coil with the label at another place is another device
	void waitingAtItsOwnPlace()
	{
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		const auto put = [stack](Element *element, const char *location) {
			const DiagramContext old = element->elementInformations();
			DiagramContext info = old;
			info.addValue(QStringLiteral("location"), QLatin1String(location));
			stack->push(new ChangeElementInformationCommand(element, old, info));
		};
		put(plant.contact, "FIELD");
		type(plant.contact, "+field-K1");
		QCOMPARE(shown(plant.contact), QStringLiteral("K1"));
		QCOMPARE(DeviceById::waitingId(plant.contact), QStringLiteral("+FIELD-K1"));
		QSqlQuery listed = plant.project.dataBase()->newQuery(
					QStringLiteral("SELECT label FROM element_info WHERE element_uuid = '%1'").arg(plant.contact->uuid().toString()));
		QVERIFY(listed.next());
		QCOMPARE(listed.value(0).toString(), QStringLiteral("K1"));
		QVERIFY(QETInformation::elementCustomInfoKeys(plant.contact->elementInformations().keys()).isEmpty());
		{
			ElementPropertiesWidget panel(plant.contact);
			QCOMPARE(panel.findChild<QLineEdit *>(QStringLiteral("m_id_field"))->text(), QStringLiteral("+FIELD-K1"));
		}
			//Entered again it is no other ID: no step
		const int steps = stack->count();
		type(plant.contact, "+FIELD-K1");
		QCOMPARE(stack->count(), steps);

		put(plant.coil, "CP1");
		stack->push(labelled(plant.coil, "K1"));
		QVERIFY(plant.contact->isFree());
			//The place of the contact put right
		put(plant.contact, "CP1");
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));
		stack->undo();
		QVERIFY(plant.contact->isFree());
		QCOMPARE(DeviceById::waitingId(plant.contact), QStringLiteral("+FIELD-K1"));
		QCOMPARE(shown(plant.contact), QStringLiteral("K1"));
			//Or that of the coil
		put(plant.coil, "FIELD");
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));
		QVERIFY(!plant.contact->elementInformations().contains(QStringLiteral("waits_at_own_place")));
		stack->undo();
		QCOMPARE(DeviceById::waitingId(plant.contact), QStringLiteral("+FIELD-K1"));
			//That took the label too, one step with the place; back at CP1
			//it is another device
		stack->push(labelled(plant.coil, "K1"));
		QVERIFY(plant.contact->isFree());
			//The label alone still is any device with it
		type(plant.contact, "");
		type(plant.contact, "K1");
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));
	}

	void waitingAtItsOwnPlaceOnAFolioNotBuilt()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("lazy.qet"));
		QUuid contact, coil;
		{
			Plant plant;
			TitleBlockProperties title = plant.second->border_and_titleblock.exportTitleBlock();
			title.locmach = QStringLiteral("FIELD");
			plant.second->border_and_titleblock.importTitleBlock(title);
			type(plant.contact, "+FIELD-K1");
			QCOMPARE(shown(plant.contact), QStringLiteral("K1"));
			contact = plant.contact->uuid();
			coil = plant.coil->uuid();
			plant.project.setFilePath(path);
			QVERIFY(plant.project.write().isOk());
		}
		QETProject project(path);
		Element *master = project.buildSymbol(coil);
		QVERIFY(master);
		QVERIFY(!project.folios().at(1)->isLoaded());
		QUndoStack *stack = project.undoStack();
		stack->push(labelled(master, "K1"));
		QVERIFY(master->linkedElements().isEmpty());
		const DiagramContext old = master->elementInformations();
		DiagramContext info = old;
		info.addValue(QStringLiteral("location"), QStringLiteral("FIELD"));
		stack->push(new ChangeElementInformationCommand(master, old, info));
		QCOMPARE(master->linkedElements().size(), 1);
		QCOMPARE(master->linkedElements().first()->uuid(), contact);
		stack->undo();
		QCOMPARE(DeviceById::waitingId(project.buildSymbol(contact)), QStringLiteral("+FIELD-K1"));
	}

	static void located(Element *element, const char *location)
	{
		const DiagramContext old = element->elementInformations();
		DiagramContext info = old;
		info.addValue(QStringLiteral("location"), QLatin1String(location));
		element->diagram()->undoStack().push(new ChangeElementInformationCommand(element, old, info));
	}

		//In the properties window: an ID no device has, then unlinked
	void unlinkedAfterAnUnknownId()
	{
		Plant plant;
		plant.first->undoStack().push(labelled(plant.coil, "K1"));
		type(plant.contact, "K1");
		QVERIFY(!plant.contact->isFree());
		ElementPropertiesWidget panel(plant.contact);
		auto *edit = panel.findChild<QLineEdit *>(QStringLiteral("m_id_field"));
		edit->selectAll();
		QTest::keyClicks(edit, "K99");
		QTest::keyClick(edit, Qt::Key_Return);
		auto *unlink = panel.findChild<QPushButton *>(QStringLiteral("m_unlink_pb"));
		QVERIFY(unlink);
		unlink->click();
		panel.apply();
		QVERIFY(plant.contact->isFree());
		QCOMPARE(DeviceById::waitingId(plant.contact), QString());
	}

		//Enter in a window: the field is entered first, then OK pressed
	void theLabelIsEnteredInAWindow()
	{
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		type(plant.contact, "K1");
		QDialog window;
		auto *layout = new QVBoxLayout(&window);
		auto *edit = new QLineEdit;
		auto *ok = new QPushButton;
		layout->addWidget(edit);
		layout->addWidget(ok);
		ok->setDefault(true);
		connect(ok, &QPushButton::clicked, &window, [&]() {
			stack->push(labelled(plant.coil, edit->text()));
			window.accept();
		});
		window.show();
		window.activateWindow();
		QVERIFY(QTest::qWaitForWindowActive(&window));
		edit->setFocus();
		QTest::keyClicks(edit, "K1");
		QTest::keyClick(edit, Qt::Key_Return);
		QTRY_COMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));
		stack->undo();
		QVERIFY(plant.contact->isFree());
	}

		//Linked while the option was off, it kept the ID it waited for
	void aLinkedContactWaitsAgain()
	{
		Plant plant;
		type(plant.contact, "K9");
		plant.project.setContactsFollowId(false);
		auto *link = new LinkElementCommand(plant.contact);
		link->setLink(plant.coil);
		plant.project.undoStack()->push(link);
		plant.project.setContactsFollowId(true);
		QVERIFY(!plant.contact->isFree());
		type(plant.contact, "K9");
		QVERIFY(plant.contact->isFree());
		QCOMPARE(DeviceById::waitingId(plant.contact), QStringLiteral("K9"));
	}

		//The deleted coil had no place, and another place has its label
	void aDeletedCoilWithNoPlace()
	{
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		stack->push(labelled(plant.coil, "K1"));
		type(plant.contact, "K1");
		Element *far = place(plant.first, plant.coil_symbol, QPointF(500, 100),
							 {{QStringLiteral("location"), QStringLiteral("CP2")}});
		stack->push(labelled(far, "K1"));
		remove(plant.coil);
		QCOMPARE(shown(plant.contact), QStringLiteral("K1"));
		stack->push(labelled(far, "K2"));
		stack->push(labelled(far, "K1"));
		QVERIFY(plant.contact->isFree());
		Element *next = place(plant.first, plant.coil_symbol, QPointF(300, 100));
		stack->push(labelled(next, "K1"));
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({next}));
	}

		//A device in a box has the prefix of the box in its ID, which has no
		//plant or location then
	void theCoilIsInABox()
	{
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		const auto box = [&plant](const QString &prefix, const QPointF &pos) {
			auto *item = new StructureBoxItem(pos, pos + QPointF(150, 150));
			plant.first->addItem(item);
			item->setPrefix(prefix);
		};
		box(QStringLiteral("-A1"), QPointF(50, 50));
		box(QStringLiteral("-B2"), QPointF(250, 50));
		Element *other = place(plant.first, plant.coil_symbol, QPointF(300, 100));
		type(plant.contact, "-A1-K1");
		stack->push(labelled(other, "K1"));
		QVERIFY(plant.contact->isFree());
		stack->push(labelled(plant.coil, "K1"));
		QCOMPARE(DeviceById::idOf(plant.coil), QStringLiteral("-A1-K1"));
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));

			//Deleted and drawn again, and typed while it is there
		remove(plant.coil);
		QVERIFY(plant.contact->isFree());
		Element *next = place(plant.first, plant.coil_symbol, QPointF(120, 100));
		stack->push(labelled(next, "K1"));
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({next}));
		type(plant.contact, "-B2-K1");
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({other}));
	}

		//The coil has its label, and gets the ID by the box drawn around it
	void aBoxIsDrawnAroundTheCoil()
	{
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		stack->push(labelled(plant.coil, "K1"));
		type(plant.contact, "-A1-K1");
		QVERIFY(plant.contact->isFree());
		auto *box = new StructureBoxItem(QPointF(50, 50), QPointF(200, 200));
		box->setPrefix(QStringLiteral("-A1"));
		stack->push(new AddGraphicsObjectCommand(box, plant.first));
		QCOMPARE(DeviceById::idOf(plant.coil), QStringLiteral("-A1-K1"));
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));
		stack->undo();
		QVERIFY(plant.contact->isFree());
	}

		//Linked by hand with the option off, a contact which waited keeps
		//nothing of it: the ID would count as a label of its own
	void linkedWithTheOptionOff()
	{
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		stack->push(labelled(plant.coil, "K1"));
		type(plant.contact, "K9");
		Element *other = place(plant.first, plant.coil_symbol, QPointF(300, 100));
		plant.project.setContactsFollowId(false);
		stack->push(labelled(other, "K9"));
		auto *link = new LinkElementCommand(plant.contact);
		link->setLink(plant.coil);
		stack->push(link);
		const auto label = [&plant]() {
			return plant.contact->elementInformations()
					.value(QStringLiteral("label")).toString();
		};
		QCOMPARE(label(), QString());
		QVERIFY(ProjectCheck::run(&plant.project,
				ProjectCheck::Kind::DuplicateLabels).findings.isEmpty());
		stack->undo();
		QCOMPARE(label(), QStringLiteral("K9"));
		stack->redo();
		QCOMPARE(label(), QString());
	}

		//Given a label of its own after that, it keeps this one
	void labelledWithTheOptionOff()
	{
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		type(plant.contact, "K9");
		plant.project.setContactsFollowId(false);
		stack->push(labelled(plant.contact, "OWN"));
		auto *link = new LinkElementCommand(plant.contact);
		link->setLink(plant.coil);
		stack->push(link);
		QCOMPARE(plant.contact->elementInformations()
				 .value(QStringLiteral("label")).toString(), QStringLiteral("OWN"));
	}

		//With the option off nothing shows the ID it waited for: it is no
		//label in use
	void theOldIdIsFreeWithTheOptionOff()
	{
		Plant plant;
		type(plant.contact, "K5");
		plant.project.setContactsFollowId(false);
		QVERIFY(!ElementAutoNumSchemeCommand::labelsHeldBesides(
					&plant.project, plant.coil).contains(QStringLiteral("K5")));
		QVERIFY(!MacroLabels::taken(plant.first).contains(QStringLiteral("-K5")));
		plant.project.undoStack()->push(labelled(plant.coil, "K5"));
		QVERIFY(ProjectCheck::run(&plant.project,
				ProjectCheck::Kind::DuplicateLabels).findings.isEmpty());
	}

		//A label which is the contact's own stays, as it always did
	void anOwnLabelStaysWithTheOptionOff()
	{
		Plant plant(false);
		QUndoStack *stack = plant.project.undoStack();
		stack->push(labelled(plant.coil, "K1"));
		stack->push(labelled(plant.contact, "OWN"));
		auto *link = new LinkElementCommand(plant.contact);
		link->setLink(plant.coil);
		stack->push(link);
		QCOMPARE(plant.contact->elementInformations()
				 .value(QStringLiteral("label")).toString(), QStringLiteral("OWN"));
	}

		//As theFieldIsGoneBeforeTheCoil(), with a contact waiting already
	void anotherOneStartsToWait()
	{
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		stack->push(labelled(plant.coil, "K1"));
		Element *second = place(plant.second, plant.contact_symbol, QPointF(200, 300));
		type(second, "K9");
		auto *edit = new QLineEdit;
		edit->show();
		edit->activateWindow();
		QVERIFY(QTest::qWaitForWindowActive(edit));
		edit->setFocus();
		QTest::keyClicks(edit, "x");
		auto *wait = new LinkElementCommand(plant.contact);
		wait->setWaitingId(QStringLiteral("+CP1-K1"));
		stack->push(wait);
		delete edit;
		located(plant.coil, "CP1");
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));
	}

		//The project check goes by the place of the ID too
	void theCheckOffersTheRightDevice()
	{
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		located(plant.contact, "FIELD");
		type(plant.contact, "+FIELD-K1");
		located(plant.coil, "CP1");
		stack->push(labelled(plant.coil, "K1"));
		const auto offered = [&plant]() {
			const auto kind = ProjectCheck::Kind::UnlinkedContacts;
			const auto found = ProjectCheck::run(&plant.project, kind).findings;
			return found.isEmpty() ? QStringLiteral("nothing found")
								   : CheckFixes::label(&plant.project, kind, found.first());
		};
		QCOMPARE(offered(), QString());
			//There already when the contact starts to wait: not linked by itself
		type(plant.contact, "");
		plant.project.setContactsFollowId(false);
		stack->push(labelled(plant.contact, "K1"));
		plant.project.setContactsFollowId(true);
		QVERIFY(plant.contact->isFree());
		QVERIFY2(offered().contains(QStringLiteral("K1")), qPrintable(offered()));
	}

		//The lists show the ID as it is, not behind the contact's own place
	void anIdAtAnotherPlaceInTheLists()
	{
		Plant plant;
		const auto listed = [&plant]() {
			QSqlQuery query = plant.project.dataBase()->newQuery(QStringLiteral(
				"SELECT structure_id FROM qet_devices WHERE device_uuid = '%1'").arg(plant.contact->uuid().toString()));
			return query.next() ? query.value(0).toString() : QString();
		};
		located(plant.contact, "FIELD");
		type(plant.contact, "+CP2-K1");
		QCOMPARE(listed(), QStringLiteral("+CP2-K1"));
		QVERIFY(QETInformation::elementCustomInfoKeys(plant.contact->elementInformations().keys()).isEmpty());
		type(plant.contact, "K1");
		QCOMPARE(listed(), QStringLiteral("+FIELD-K1"));
	}

		//A text changed while its contact waits
	void aTextIsGivenTheLabel()
	{
		Plant plant;
		type(plant.contact, "K1");
		DynamicElementTextItem *text = plant.contact->dynamicTextItems().first();
		text->setTextFrom(DynamicElementTextItem::CompositeText);
		text->setCompositeText(QStringLiteral("Relay %{label}"));
		QCOMPARE(text->toPlainText(), QStringLiteral("Relay K1"));
		text->setCompositeText(QStringLiteral("Of %{label}"));
		QCOMPARE(text->toPlainText(), QStringLiteral("Of K1"));
		text->setTextFrom(DynamicElementTextItem::ElementInfo);
		QCOMPARE(text->toPlainText(), QStringLiteral("K1"));
		text->setInfoName(QStringLiteral("comment"));
		text->setPlainText(QStringLiteral("old"));
		text->setInfoName(QStringLiteral("label"));
		QCOMPARE(text->toPlainText(), QStringLiteral("K1"));
	}

		//One waiting takes no contact of the device's type
	void aWaitingContactTakesNoPart()
	{
		Plant plant;
		QUndoStack *stack = plant.project.undoStack();
		DeviceType relay;
		relay.name = QStringLiteral("RELAY");
		relay.parts = {
			{QStringLiteral("master"), QStringLiteral("coil"), QString(), {{plant.coil_symbol, {QString()}, {}}}},
			{QStringLiteral("slave"), QStringLiteral("simple"), QStringLiteral("NO"),
			 {{plant.contact_symbol, {QStringLiteral("13")}, {}}}}};
		plant.project.setDeviceType(relay);
		plant.project.setFollowDeviceTypes(true);
		DiagramContext info = plant.coil->elementInformations();
		info.addValue(QStringLiteral("device_type"), relay.name);
		plant.coil->setElementInformations(info);
		stack->push(labelled(plant.coil, "K1"));
		plant.project.setContactsFollowId(false);
		stack->push(labelled(plant.contact, "K1"));
		plant.project.setContactsFollowId(true);
		QCOMPARE(DeviceById::waitingId(plant.contact), QStringLiteral("K1"));
		Element *second = place(plant.second, plant.contact_symbol, QPointF(200, 300));
		QVERIFY(!DeviceTypeLink::refuses(plant.coil, second));
		QVERIFY(!DeviceTypeLink::refuses(plant.coil, plant.contact));
	}

		//Of a device not drawn yet, its waiting contacts are what is known
	void aDeviceNotDrawnIsCheckedByItsContacts()
	{
		Plant plant;
		DeviceType relay;
		relay.name = QStringLiteral("RELAY");
		plant.project.setDeviceType(relay);
		type(plant.contact, QStringLiteral("K1"));
		QCOMPARE(DeviceById::waitingLabel(plant.contact), QStringLiteral("K1"));
		DiagramContext info = plant.contact->elementInformations();
		info.addValue(QStringLiteral("device_type"), relay.name);
		plant.contact->setElementInformations(info);
		const auto devices = DeviceTypeCheck::check(&plant.project);
		QCOMPARE(devices.size(), 1);
		QCOMPARE(devices.first().label, QStringLiteral("K1"));
		QCOMPARE(devices.first().symbols.size(), 1);
	}

		/// The ID is not the label of a device: the coil may take it, and
		/// the contact's place is not that of the coil
	void theCoilPlacedMayTakeTheId()
	{
		Plant plant;
		type(plant.contact, "K1");
		QVERIFY(!MacroLabels::taken(plant.first).contains(QStringLiteral("-K1")));
		DiagramContext info = plant.contact->elementInformations();
		info.addValue(QStringLiteral("location"), QStringLiteral("FIELD"));
		plant.contact->setElementInformations(info);
		plant.project.undoStack()->push(PlaceLabelPartDialog::apply(
				plant.coil, QStringLiteral("K1"), MaterialRecord()));
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));
		QCOMPARE(plant.coil->elementInformations().value(QStringLiteral("label")).toString(),
				 QStringLiteral("K1"));
		QVERIFY(plant.coil->elementInformations().value(QStringLiteral("location")).toString().isEmpty());
			//Now it is the coil's
		QVERIFY(MacroLabels::taken(plant.first).contains(QStringLiteral("-K1")));
	}

		/// Only the ID waited for is free for a device: not the label of a
		/// linked contact or of a report
	void otherLabelsStayInUse()
	{
		Plant plant;
		plant.contact->linkToElement(plant.coil);
		DiagramContext info = plant.contact->elementInformations();
		info.addValue(QStringLiteral("label"), QStringLiteral("K5"));
		plant.contact->setElementInformations(info);
		Element *other = place(plant.first, plant.coil_symbol, QPointF(300, 100));
		QVERIFY(ElementAutoNumSchemeCommand::labelsHeldBesides(&plant.project, other)
				.contains(QStringLiteral("K5")));
	}

		/// A composite text keeps the ID when the project is opened
	void aCompositeTextShowsTheIdAfterOpening()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("composite.qet"));
		QUuid uuid;
		{
			Plant plant;
			auto *text = plant.contact->dynamicTextItems().first();
			text->setTextFrom(DynamicElementTextItem::CompositeText);
			text->setCompositeText(QStringLiteral("coil %{label}"));
			type(plant.contact, "K5");
			QCOMPARE(shown(plant.contact), QStringLiteral("coil K5"));
			text->refreshLabelConnection();
			QCOMPARE(shown(plant.contact), QStringLiteral("coil K5"));
			uuid = plant.contact->uuid();
			plant.project.setFilePath(path);
			QVERIFY(plant.project.write().isOk());
		}
		QETProject project(path);
		QCOMPARE(shown(project.buildSymbol(uuid)), QStringLiteral("coil K5"));
	}

		/// Linked and let go from the coil's side is one step: done again,
		/// the contact waits for none
	void letGoFromTheCoilAndDoneAgain()
	{
		Plant plant;
		type(plant.contact, "K5");
		QUndoStack *stack = plant.project.undoStack();
		auto *link = new LinkElementCommand(plant.coil);
		link->setLink(QList<Element *>({plant.contact}));
		stack->push(link);
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));
		auto *unlink = new LinkElementCommand(plant.coil);
		unlink->unlinkAll();
		stack->push(unlink);
		QCOMPARE(stack->count(), 2);
		QVERIFY(DeviceById::waitingId(plant.contact).isEmpty());
		stack->undo();
		QCOMPARE(DeviceById::waitingId(plant.contact), QStringLiteral("K5"));
		stack->redo();
		QVERIFY(DeviceById::waitingId(plant.contact).isEmpty());
	}

		/// The contacts of the devices on a deleted folio wait for them
	void theFolioOfTheCoilIsDeleted_data()
	{
		QTest::addColumn<bool>("built");
		QTest::newRow("folios built") << true;
		QTest::newRow("folios not built yet") << false;
	}
	void theFolioOfTheCoilIsDeleted()
	{
		QFETCH(bool, built);
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("folio.qet"));
		QUuid contact, coil;
		{
			Plant plant;
			plant.project.undoStack()->push(labelled(plant.coil, "K1"));
			type(plant.contact, "K1");
			contact = plant.contact->uuid();
			coil = plant.coil->uuid();
			plant.project.setFilePath(path);
			QVERIFY(plant.project.write().isOk());
		}
		QETProject project(path);
		if (built) project.loadFolios();
		QUndoStack *stack = project.undoStack();
		stack->push(new RemoveDiagramCommand(&project, project.folios().first()));
		Element *left = project.buildSymbol(contact);
		QVERIFY(left && left->isFree());
		QCOMPARE(DeviceById::waitingId(left), QStringLiteral("K1"));
		QCOMPARE(shown(left), QStringLiteral("K1"));
		for (int i = 0 ; i < 2 ; ++i) {
			stack->undo();
			QCOMPARE(left->linkedElements().size(), 1);
			QCOMPARE(left->linkedElements().first()->uuid(), coil);
			QVERIFY(left->elementInformations().value(QStringLiteral("label")).toString().isEmpty());
			stack->redo();
			QVERIFY(left->isFree());
			QCOMPARE(shown(left), QStringLiteral("K1"));
		}
			//The next one with the ID is linked
		Element *next = place(left->diagram(), QStringLiteral("embed://import/coil.elmt"), QPointF(300, 100));
		stack->push(labelled(next, "K1"));
		QCOMPARE(left->linkedElements(), QList<Element *>({next}));
	}

		/// Without the option a deleted folio leaves the contacts as before
	void aDeletedFolioWithTheOptionOff()
	{
		Plant plant(false);
		plant.contact->linkToElement(plant.coil);
		const DiagramContext before = plant.contact->elementInformations();
		plant.project.undoStack()->push(new RemoveDiagramCommand(&plant.project, plant.first));
		QCOMPARE(plant.contact->elementInformations(), before);
		QCOMPARE(plant.contact->allLinkedElements(), QList<Element *>({plant.coil}));
		plant.project.undoStack()->undo();
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));
	}

		/// A coil replaced by another symbol: its contacts go to that one.
		/// A waiting contact replaced waits for the same device
	void theSymbolsAreReplaced()
	{
		Plant plant;
			//As the editor does: the new symbol is found by the project's number
		QETApp::registerProject(&plant.project);
		const auto forget = qScopeGuard([&plant] {QETApp::unregisterProject(&plant.project);});
		QUndoStack *stack = plant.project.undoStack();
		stack->push(labelled(plant.coil, "K1"));
		type(plant.contact, "K1");
		const QString other = define(plant.project, QStringLiteral("coil2"),
									 QStringLiteral("master"), QStringLiteral("coil"));
		auto result = ReplaceSymbols::build(plant.first, {plant.coil},
											ElementsLocation(other, &plant.project));
		QVERIFY2(result.command, qPrintable(result.problem));
		stack->push(result.command);
		QCOMPARE(plant.contact->linkedElements().size(), 1);
		QVERIFY(plant.contact->linkedElements().first() != plant.coil);
		QCOMPARE(shown(plant.contact), QStringLiteral("K1"));
		stack->undo();
		QCOMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));
		stack->redo();
		QVERIFY(!plant.contact->isFree() && plant.contact->linkedElements().first() != plant.coil);

		Element *waiting = place(plant.second, plant.contact_symbol, QPointF(300, 300),
								 {{QStringLiteral("location"), QStringLiteral("FIELD")}});
		type(waiting, "+FIELD-K7");
		QCOMPARE(DeviceById::waitingId(waiting), QStringLiteral("+FIELD-K7"));
		const QString nc = define(plant.project, QStringLiteral("nc"), QStringLiteral("slave"),
								  QStringLiteral("simple"),
								  QStringLiteral("<kindInformation name=\"state\">NC</kindInformation>"));
		result = ReplaceSymbols::build(plant.second, {waiting}, ElementsLocation(nc, &plant.project));
		QVERIFY2(result.command, qPrintable(result.problem));
		stack->push(result.command);
		QStringList ids;
		for (Element *element : plant.second->elements())
			if (element != plant.contact) ids << DeviceById::waitingId(element);
		QCOMPARE(ids, QStringList({"+FIELD-K7"}));

			//A coil put in its place is the device: its label is in use
		waiting = place(plant.first, plant.contact_symbol, QPointF(500, 300));
		type(waiting, "K9");
		QCOMPARE(DeviceById::waitingId(waiting), QStringLiteral("K9"));
		QVERIFY(DeviceById::holdsKeptId(waiting));
		QVERIFY(!MacroLabels::taken(plant.first).contains(QStringLiteral("-K9")));
		result = ReplaceSymbols::build(plant.first, {waiting}, ElementsLocation(other, &plant.project));
		QVERIFY2(result.command, qPrintable(result.problem));
		stack->push(result.command);
		Element *coil = nullptr;
		for (Element *element : plant.first->elements())
			if (element->elementInformations().value(QStringLiteral("label")).toString()
					== QLatin1String("K9")) coil = element;
		QVERIFY(coil && coil->linkType() == Element::Master);
		QVERIFY(!DeviceById::holdsKeptId(coil));
		QVERIFY(MacroLabels::taken(plant.first).contains(QStringLiteral("-K9")));
	}

		/// A copy keeps neither the ID nor how it was kept
	void aCopyForgetsHowItWaited()
	{
		Plant plant;
		DiagramContext info = plant.contact->elementInformations();
		info.addValue(QStringLiteral("location"), QStringLiteral("FIELD"));
		plant.contact->setElementInformations(info);
		type(plant.contact, "+FIELD-K7");
		plant.second->clearSelection();
		plant.contact->setSelected(true);
		QDomDocument copied = plant.second->toXml(false);
		DiagramContent pasted;
		plant.first->fromXml(copied, QPointF(400, 400), false, &pasted);
		QCOMPARE(pasted.m_elements.size(), 1);
		plant.project.undoStack()->push(new PasteDiagramCommand(plant.first, pasted));
		const DiagramContext after = pasted.m_elements.first()->elementInformations();
		QVERIFY(after.value(QStringLiteral("label")).toString().isEmpty());
		QVERIFY(!after.contains(QStringLiteral("waits_at_own_place")));
	}

		/// Saved with the cursor still in the label of the coil: the link
		/// made when it is left is a change to save
	void savedWhileTheLabelIsTyped()
	{
		QTemporaryDir dir;
		Plant plant;
		type(plant.contact, "K5");
		QWidget window;
		auto *layout = new QVBoxLayout(&window);
		auto *field = new QLineEdit(&window), *next = new QLineEdit(&window);
		layout->addWidget(field);
		layout->addWidget(next);
		window.show();
		window.activateWindow();
		field->setFocus();
		QTRY_VERIFY(field->hasFocus());
		QTest::keyClicks(field, QStringLiteral("K5"));
		plant.project.undoStack()->push(labelled(plant.coil, "K5"));
		QVERIFY(plant.contact->isFree());
		plant.project.setFilePath(dir.filePath(QStringLiteral("typed.qet")));
		QVERIFY(plant.project.write().isOk());
		plant.project.undoStack()->setClean();
		QVERIFY(!plant.project.projectWasModified());
		next->setFocus();
		QTRY_COMPARE(plant.contact->linkedElements(), QList<Element *>({plant.coil}));
		QVERIFY(plant.project.projectWasModified());
	}

	void aFullDeviceIsLeftToTheUser()
	{
		Plant plant(true, QStringLiteral("<kindInformation name=\"max_slaves\">1</kindInformation>"));
		type(plant.contact, "K1");
		Element *second = place(plant.second, plant.contact_symbol, QPointF(200, 300));
		type(second, "K1");
		plant.project.undoStack()->push(labelled(plant.coil, "K1"));
		QCOMPARE(plant.coil->linkedElements().size(), 1);
		QCOMPARE(int(plant.contact->isFree()) + int(second->isFree()), 1);
	}
};

QET_APP_TEST_MAIN(tst_waitingcontacts)
#include "tst_waitingcontacts.moc"
