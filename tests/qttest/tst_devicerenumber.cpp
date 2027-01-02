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
/*
	DeviceRenumber: the devices of a project numbered again by the letters of
	their labels, with no numbering scheme.
*/
#include "qetapptest.h"

#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "autoNum/devicerenumber.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "qetdiagrameditor.h"
#include "qetgraphicsitem/element.h"
#include "devicebyid.h"
#include "qetproject.h"
#include "utils/qetsettings.h"

#include <QAction>
#include <QDialog>
#include <QDomDocument>
#include <QMenu>
#include <QTimer>
#include <QUndoStack>
#include <QUuid>

class tst_devicerenumber : public QObject
{
	Q_OBJECT

	QScopedPointer<QETProject> m_owned;
	QETProject *m_project = nullptr;

	Element *symbol(Diagram *folio, const QString &link, const QString &label, const QPointF &at)
	{
		auto *collection = m_project->embeddedElementCollection();
		const QString name = QStringLiteral("copied_") + link;
		if (!collection->exist(QStringLiteral("import/%1.elmt").arg(name))) {
			QDomDocument definition;
			definition.setContent(QStringLiteral(
R"(<definition type="element" link_type="%1" width="20" height="40" hotspot_x="10" hotspot_y="20">
<uuid uuid="%2"/><names><name lang="en">Copied</name></names>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" uuid="%3"/><terminal x="0" y="20" orientation="s" uuid="%4"/>
</description></definition>)")
				.arg(link, QUuid::createUuid().toString(), QUuid::createUuid().toString(),
					 QUuid::createUuid().toString()));
			if (!collection->addElementDefinition(QStringLiteral("import"), name, definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
				ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(name), m_project),
				nullptr, &state);
		if (state || !element) return nullptr;
		folio->addItem(element);
		element->setPos(at);
		DiagramContext info = element->elementInformations();
		info.addValue(QStringLiteral("label"), label);
		info.addValue(QStringLiteral("comment"), QStringLiteral("about ") + label);
		element->setElementInformations(info);
		return element;
	}

	static QString of(const Element *element) {return element->actualLabel();}

	void renumber(DeviceRenumber::Order order = DeviceRenumber::Order::Columns)
	{
		auto *command = DeviceRenumber::command(m_project, DeviceRenumber::plan(m_project, order));
		QVERIFY(command);
		m_project->undoStack()->push(command);
	}

	static void set(Element *element, const QString &key, const QString &value)
	{
		DiagramContext info = element->elementInformations();
		info.addValue(key, value);
		element->setElementInformations(info);
	}

	Diagram *folio(const QString &location = QString())
	{
		Diagram *diagram = m_project->addNewDiagram();
		auto properties = diagram->border_and_titleblock.exportTitleBlock();
		properties.locmach = location;
		diagram->border_and_titleblock.importTitleBlock(properties);
		return diagram;
	}

	private slots:
		void initTestCase() {QETProject::setBackupEnabled(false);}
		void init()
		{
			m_owned.reset(new QETProject);
			m_project = m_owned.data();
		}
		void cleanup() {m_owned.reset();}

			/// Folio by folio, column by column; one undo step
		void gapsAndOrder()
		{
			const auto simple = QStringLiteral("simple");
			Diagram *one = folio(), *two = folio();
			Element *late = symbol(two, simple, "K1", {100, 100});
			Element *right = symbol(one, simple, "K3", {300, 100});
			Element *left = symbol(one, simple, "K9", {100, 400});
			Element *button = symbol(one, simple, "-S7", {200, 100});
			Element *lamp = symbol(two, simple, "-S7", {200, 100});
			Element *terminal = symbol(one, QStringLiteral("terminal"), "X1:5", {400, 100});
			m_project->undoStack()->clear();
			renumber();
			QCOMPARE(QStringList({of(left), of(right), of(late)}), QStringList({"K1", "K2", "K3"}));
				// a button and its lamp stay one device, and the sign stays
			QCOMPARE(QStringList({of(button), of(lamp)}), QStringList({"-S1", "-S1"}));
			QCOMPARE(of(terminal), QStringLiteral("X1:5"));
			QCOMPARE(left->elementInformations().value("comment").toString(), QStringLiteral("about K9"));
			QCOMPARE(m_project->undoStack()->count(), 1);
			QVERIFY(DeviceRenumber::plan(m_project, DeviceRenumber::Order::Columns).changes.isEmpty());
			m_project->undoStack()->undo();
			QCOMPARE(QStringList({of(left), of(right), of(late), of(lamp)}), QStringList({"K9", "K3", "K1", "-S7"}));
			m_project->undoStack()->redo();
			QCOMPARE(of(left), QStringLiteral("K1"));
		}

		void rowByRow()
		{
			const auto simple = QStringLiteral("simple");
			Diagram *one = folio();
			Element *low = symbol(one, simple, "K05", {100, 400});
			Element *high = symbol(one, simple, "K7", {300, 100});
			renumber(DeviceRenumber::Order::Rows);
			QCOMPARE(QStringList({of(high), of(low)}), QStringList({"K01", "K02"}));
		}

			/// The coil gives a device its place, not a symbol drawn before it
		void theCoilCounts()
		{
			Diagram *one = folio(), *two = folio();
			Element *extra = symbol(one, "simple", "K8", {100, 100});
			Element *other = symbol(one, "master", "K9", {200, 100});
			Element *coil = symbol(two, "master", "K8", {100, 100});
			renumber();
			QCOMPARE(QStringList({of(other), of(coil), of(extra)}), QStringList({"K1", "K2", "K2"}));
		}

		void eachPlaceHasItsCount()
		{
			Element *a = symbol(folio("A"), "simple", "K4", {100, 100});
			Element *b = symbol(folio("B"), "simple", "K4", {100, 100});
			renumber();
			QCOMPARE(QStringList({of(a), of(b)}), QStringList({"K1", "K1"}));
		}

			/// What is left alone keeps its label for itself
		void keptLabelsAreNotGivenTwice()
		{
			Diagram *one = folio();
			Element *a = symbol(one, "simple", "K7", {100, 100});
			Element *frozen = symbol(one, "simple", "K2", {200, 100});
			frozen->freezeLabel(true);
			Element *formula = symbol(one, "simple", QString(), {300, 100});
			set(formula, "formula", "K%id");
			Element *b = symbol(one, "simple", "K8", {400, 100});
			Element *plain = symbol(one, "simple", "PUMP", {500, 100});
			QCOMPARE(of(formula), QStringLiteral("K1"));
			const auto plan = DeviceRenumber::plan(m_project, DeviceRenumber::Order::Columns);
			QCOMPARE(plan.frozen, QList<Element *>{frozen});
			QCOMPARE(plan.followed, QList<Element *>{formula});
			QCOMPARE(plan.unnumbered, QList<Element *>{plain});
			renumber();
			QCOMPARE(QStringList({of(frozen), of(formula), of(plain)}), QStringList({"K2", "K1", "PUMP"}));
			QCOMPARE(QStringList({of(a), of(b)}), QStringList({"K3", "K4"}));
		}

			/// Pins and parts go with their device; a strip's name is taken
		void pinsPartsAndStrips()
		{
			Diagram *one = folio();
			auto at = [&, x = 0](const char *link, const char *label) mutable {
				return symbol(one, QLatin1String(link), QLatin1String(label), {qreal(x += 50), 100});
			};
			Element *alone = at("simple", "X5:3");
			Element *relay = at("simple", "K5"), *part = at("simple", "K5.1"), *pin = at("simple", "K5.1:2");
			Element *numbered = at("simple", "S3.7"), *second = at("simple", "S3.9");
			at("terminal", "X1:1");
			m_project->newTerminalStrip(QString(), QString(), QStringLiteral("-X2"));
			Element *plug = at("simple", "X7");
			renumber();
			QCOMPARE(of(alone), QStringLiteral("X5:3"));
			QCOMPARE(QStringList({of(relay), of(part), of(pin)}), QStringList({"K1", "K1.1", "K1.1:2"}));
				// by folio and number, with no S3 drawn: numbered as before
			QCOMPARE(QStringList({of(numbered), of(second)}), QStringList({"S3.1", "S3.2"}));
			QCOMPARE(of(plug), QStringLiteral("X3"));
		}

			/// A part with a frozen label keeps that of its device, drawn or not
		void frozenPartsHoldTheirDevice()
		{
			Diagram *one = folio();
			auto at = [&, x = 0](const char *label) mutable {
				return symbol(one, QStringLiteral("simple"), QLatin1String(label), {qreal(x += 50), 100});
			};
			Element *pin = at("X1:3"), *plug = at("X5"), *its_pin = at("X5:3");
			pin->freezeLabel(true);
			Element *relay = at("K7"), *other = at("K9"), *part = at("K9.1");
			part->freezeLabel(true);
			renumber();
			QCOMPARE(QStringList({of(pin), of(plug), of(its_pin)}), QStringList({"X1:3", "X2", "X2:3"}));
			QCOMPARE(QStringList({of(relay), of(other), of(part)}), QStringList({"K1", "K9", "K9.1"}));
		}

			/// A part gets no label a strip has, or a contact that waits
			/// for its device
		void partsTakeNoOtherLabel()
		{
			Diagram *one = folio();
			m_project->newTerminalStrip(QString(), QString(), QStringLiteral("X1.1"));
			Element *contact = symbol(one, QStringLiteral("slave"), QString(), {500, 100});
			DeviceById::setWaitingId(contact, QStringLiteral("K1.1:2"));
			QVERIFY(DeviceById::holdsKeptId(contact));
			auto at = [&, x = 0](const char *label) mutable {
				return symbol(one, QStringLiteral("simple"), QLatin1String(label), {qreal(x += 50), 100});
			};
			Element *plug = at("X5"), *socket = at("X5.1");
			Element *relay = at("K5"), *part = at("K5.1"), *pin = at("K5.1:2");
			renumber();
			QCOMPARE(QStringList({of(plug), of(socket)}), QStringList({"X2", "X2.1"}));
			QCOMPARE(QStringList({of(relay), of(part), of(pin)}), QStringList({"K2", "K2.1", "K2.1:2"}));
		}

			/// A pin goes with the device when its part is not drawn; a part
			/// with the name of a strip stays, and its device with it
		void partsAreNotLeftBehind()
		{
			Diagram *one = folio();
			m_project->newTerminalStrip(QString(), QString(), QStringLiteral("X5.1"));
			auto at = [&, x = 0](const char *label) mutable {
				return symbol(one, QStringLiteral("simple"), QLatin1String(label), {qreal(x += 50), 100});
			};
			Element *relay = at("K5"), *pin = at("K5.1:2"), *plug = at("X5"), *socket = at("X5.1");
			renumber();
			QCOMPARE(QStringList({of(relay), of(pin)}), QStringList({"K1", "K1.1:2"}));
			QCOMPARE(QStringList({of(plug), of(socket)}), QStringList({"X5", "X5.1"}));
		}

			/// In the Numbering menu only with the setting; its windows
			/// number the project
		void theMenuEntry()
		{
			auto *editor = QetAppTest::editor();
			QVERIFY(QetAppTest::view());
			QAction *action = nullptr;
			for (QAction *candidate : editor->findChildren<QAction *>())
				if (candidate->text() == QLatin1String("Renumber devices...")) action = candidate;
			QVERIFY(action);
			QMenu *menu = nullptr;
			for (QMenu *candidate : editor->findChildren<QMenu *>())
				if (candidate->actions().contains(action)) menu = candidate;
			QVERIFY(menu);
			QetSettings::setRenumberDevicesByLabel(false);
			emit menu->aboutToShow();
			QVERIFY(!action->isVisible());
			QetSettings::setRenumberDevicesByLabel(true);
			emit menu->aboutToShow();
			QVERIFY(action->isVisible());

			m_project = QetAppTest::diagram()->project();
			Element *relay = symbol(QetAppTest::diagram(), "simple", "K6", {100, 100});
			int windows = 0;
			QTimer accept;
			connect(&accept, &QTimer::timeout, this, [&windows]() {
				if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
					++windows;
					dialog->accept();
				}
			});
			accept.start(50);
			action->trigger();
			accept.stop();
			QCOMPARE(windows, 2);
			QCOMPARE(of(relay), QStringLiteral("K1"));
			QetSettings::setRenumberDevicesByLabel(false);
		}
};

QET_APP_TEST_MAIN(tst_devicerenumber)
#include "tst_devicerenumber.moc"
