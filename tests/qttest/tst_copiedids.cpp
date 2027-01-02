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
	QetSettings::copiesGetNextIds(): a duplicated folio, and what is pasted,
	gets the next free labels and wire numbers. Symbols which shared a label
	share the new one, terminals go on in their strip. Without the setting
	the copies have no label, as before.
*/
#include "qetapptest.h"

#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstripautoimport.h"
#include "autoNum/wirenumberpattern.h"
#include "diagram.h"
#include "diagramcommands.h"
#include "elementspanel.h"
#include "elementspanelwidget.h"
#include "factory/elementfactory.h"
#include "projectview.h"
#include "qetgraphicsitem/ViewItem/projectdbmodel.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetmessagebox.h"
#include "qetproject.h"
#include "utils/qetsettings.h"

#include <QDomDocument>
#include <QScopeGuard>
#include <QSettings>
#include <QTreeWidgetItem>
#include <QUndoStack>
#include <QUuid>

class tst_copiedids : public QObject
{
	Q_OBJECT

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

	static void wire(Element *from, Element *to, const QString &number)
	{
		auto *conductor = new Conductor(from->terminals().at(1), to->terminals().at(0));
		from->diagram()->addItem(conductor);
		ConductorProperties properties = conductor->properties();
		properties.text = number;
		conductor->setProperties(properties);
	}

	static QStringList labels(const QList<Element *> &elements)
	{
		QStringList list;
		for (Element *element : elements) list << element->actualLabel();
		list.sort();
		return list;
	}

	static QStringList numbers(const QList<Conductor *> &wires)
	{
		QStringList list;
		for (Conductor *conductor : wires) list << conductor->properties().text;
		list.sort();
		return list;
	}

		/// K1, the button and the lamp S2, X1:1 and X1:2, a symbol
		/// without a label, wires 1 and 2
	Diagram *draw()
	{
		Diagram *folio = m_project->folios().first();
		Element *coil = symbol(folio, QStringLiteral("simple"), QStringLiteral("K1"), {100, 100});
		Element *button = symbol(folio, QStringLiteral("simple"), QStringLiteral("S2"), {200, 100});
		symbol(folio, QStringLiteral("simple"), QStringLiteral("S2"), {300, 100});
		Element *one = symbol(folio, QStringLiteral("terminal"), QStringLiteral("X1:1"), {100, 200});
		symbol(folio, QStringLiteral("terminal"), QStringLiteral("X1:2"), {200, 300});
		symbol(folio, QStringLiteral("simple"), QString(), {400, 100});
		wire(button, coil, QStringLiteral("1"));
		wire(coil, one, QStringLiteral("2"));
		TerminalStripAutoImport::importFreeTerminals(m_project);
		WireNumberPattern::setSettings(m_project, WireNumberPattern::oneCount());
		return folio;
	}

	Diagram *duplicated(Diagram *source)
	{
		auto *widget = QetAppTest::editor()->findChild<ElementsPanelWidget *>();
		ElementsPanel &panel = widget->elementsPanel();
		panel.reload();
		for (QTreeWidgetItemIterator it(&panel) ; *it ; ++it) {
			panel.clearSelection();
			(*it)->setSelected(true);
			const QList<Diagram *> chosen = panel.selectedDiagrams();
			if (chosen.size() == 1 && chosen.first() == source) break;
		}
		if (panel.selectedDiagrams() != QList<Diagram *>{source}) return nullptr;
		const int before = int(m_project->folios().size());
		widget->duplicateDiagram();
		return m_project->folios().size() == before + 1 ? m_project->folios().last() : nullptr;
	}

	private slots:
		void initTestCase()
		{
			QETProject::setBackupEnabled(false);
			QET::QetMessageBox::setNonInteractive(true);
			QVERIFY(QetAppTest::view());
		}

		void init()
		{
			QVERIFY(QetAppTest::editor()->newProject());
			m_project = QetAppTest::editor()->currentProjectView()->project();
			if (m_project->folios().isEmpty()) m_project->addNewDiagram();
			QetSettings::setCopiesGetNextIds(true);
			QetSettings::setTerminalsJoinStripOfLabel(true);
		}

		void cleanup()
		{
			QetSettings::setCopiesGetNextIds(false);
			QetSettings::setTerminalsJoinStripOfLabel(false);
		}

		void copyHasNoIdsWithoutTheSetting()
		{
			QetSettings::setCopiesGetNextIds(false);
			Diagram *copy = duplicated(draw());
			QVERIFY(copy);
			QCOMPARE(labels(copy->elements()).join(QString()), QString());
			QCOMPARE(numbers(copy->conductors()).join(QString()), QString());
		}

		void duplicatedFolioGoesOn()
		{
			Diagram *source = draw();
			QCOMPARE(source->conductors().size(), 2);
			Diagram *copy = duplicated(source);
			QVERIFY(copy);
			QCOMPARE(labels(source->elements()), QStringList({QString(), "K1", "S2", "S2", "X1:1", "X1:2"}));
			QCOMPARE(labels(copy->elements()), QStringList({QString(), "K2", "S3", "S3", "X1:3", "X1:4"}));
			QCOMPARE(numbers(source->conductors()), QStringList({"1", "2"}));
			QCOMPARE(numbers(copy->conductors()), QStringList({"3", "4"}));
			for (Element *element : copy->elements())
				if (element->actualLabel() == QLatin1String("K2"))
					QCOMPARE(element->elementInformations().value(QStringLiteral("comment")).toString(),
							 QStringLiteral("about K1"));
			QCOMPARE(m_project->terminalStrip().size(), 1);
			QStringList strip;
			for (const auto &real : m_project->terminalStrip().first()->realTerminals())
				strip << real->label();
			QCOMPARE(strip, QStringList({"X1:1", "X1:2", "X1:3", "X1:4"}));

				//A copy of the copy goes on from there
			Diagram *third = duplicated(copy);
			QVERIFY(third);
			QCOMPARE(labels(third->elements()), QStringList({QString(), "K3", "S4", "S4", "X1:5", "X1:6"}));
			QCOMPARE(numbers(third->conductors()), QStringList({"5", "6"}));
		}

			/// Undoing the new folio takes its terminals out of the strip
		void undoneCopyLeavesNoTerminals()
		{
			Diagram *source = draw();
			m_project->undoStack()->clear();
			QVERIFY(duplicated(source));
			TerminalStrip *strip = m_project->terminalStrip().first();
			QCOMPARE(strip->realTerminals().size(), 4);
			const int folios = int(m_project->folios().size());
			QCOMPARE(m_project->undoStack()->count(), 1);
			m_project->undoStack()->undo();
			QCOMPARE(m_project->folios().size(), folios - 1);
			QCOMPARE(strip->realTerminals().size(), 2);
			m_project->undoStack()->redo();
			QCOMPARE(m_project->folios().size(), folios);
			QCOMPARE(strip->realTerminals().size(), 4);
		}

			/// A list on a folio is told of the new labels, and of their undo
		void openListShowsTheNewLabels()
		{
			Diagram *source = draw();
			ProjectDBModel model(m_project);
			model.setQuery(QStringLiteral("SELECT label FROM element_nomenclature_view"));
			const auto listed = [&model] {
				QStringList list;
				for (int row = 0 ; row < model.rowCount() ; ++row) {
					const QString label = model.index(row, 0).data().toString();
					if (!label.isEmpty()) list << label;
				}
				list.sort();
				return list;
			};
			const QStringList drawn({"K1", "S2", "S2", "X1:1", "X1:2"});
			const QStringList both({"K1", "K2", "S2", "S2", "S3", "S3", "X1:1", "X1:2", "X1:3", "X1:4"});
			QCOMPARE(listed(), drawn);
			for (QGraphicsItem *item : source->items()) item->setSelected(true);
			QDomDocument clipboard = source->toXml(false, true);
			source->clearSelection();
			Diagram *target = m_project->addNewDiagram();
			DiagramContent content;
			target->fromXml(clipboard, QPointF(300, 300), false, &content);
			m_project->undoStack()->push(new PasteDiagramCommand(target, content));
			QCoreApplication::processEvents();
			QCOMPARE(listed(), both);
			m_project->undoStack()->undo();
			QCoreApplication::processEvents();
			QCOMPARE(listed(), drawn);

				// One device alone: no wire and no terminal brings an update
			for (Element *element : source->elements())
				if (element->actualLabel() == QLatin1String("K1")) element->setSelected(true);
			clipboard = source->toXml(false, true);
			source->clearSelection();
			DiagramContent one;
			target->fromXml(clipboard, QPointF(300, 300), false, &one);
			m_project->undoStack()->push(new PasteDiagramCommand(target, one));
			QCOMPARE(labels(target->elements()), QStringList(QStringLiteral("K2")));
			QCoreApplication::processEvents();
			QCOMPARE(listed(), QStringList({"K1", "K2", "S2", "S2", "X1:1", "X1:2"}));
			m_project->undoStack()->undo();

			QVERIFY(duplicated(source));
			QCoreApplication::processEvents();
			QCOMPARE(listed(), both);
		}

			/// A label worked out from the place is right by itself
		void formulaOfThePlaceIsKept()
		{
			Diagram *source = m_project->folios().first();
			Element *element = symbol(source, QStringLiteral("simple"), QString(), {100, 100});
			DiagramContext info = element->elementInformations();
			info.addValue(QStringLiteral("formula"), QStringLiteral("K%id"));
			element->setElementInformations(info);
			QCOMPARE(element->actualLabel(), QStringLiteral("K1"));
			Diagram *copy = duplicated(source);
			QVERIFY(copy);
			QCOMPARE(labels(copy->elements()), QStringList(QStringLiteral("K%1").arg(m_project->folios().size())));
		}

		void pastedPartGoesOn()
		{
			Diagram *source = draw();
			for (QGraphicsItem *item : source->items()) item->setSelected(true);
			QDomDocument clipboard = source->toXml(false, true);
			source->clearSelection();
			Diagram *target = m_project->addNewDiagram();
			DiagramContent content;
			target->fromXml(clipboard, QPointF(300, 300), false, &content);
			QCOMPARE(content.m_elements.size(), 6);
			m_project->undoStack()->push(new PasteDiagramCommand(target, content));
			const QStringList next({QString(), "K2", "S3", "S3", "X1:3", "X1:4"});
			QCOMPARE(labels(target->elements()), next);
			QCOMPARE(numbers(target->conductors()), QStringList({"3", "4"}));
			TerminalStrip *strip = m_project->terminalStrip().first();
			QCOMPARE(strip->realTerminals().size(), 4);

			m_project->undoStack()->undo();
			QVERIFY(target->elements().isEmpty());
			QCOMPARE(strip->realTerminals().size(), 2);
			m_project->undoStack()->redo();
			QCOMPARE(labels(target->elements()), next);
			QCOMPARE(numbers(target->conductors()), QStringList({"3", "4"}));
			QCOMPARE(strip->realTerminals().size(), 4);
		}

			/// The pin has no number to count up: the copy stays in the strip
		void aPinWithoutNumberKeepsItsStrip()
		{
			Diagram *source = m_project->folios().first();
			symbol(source, QStringLiteral("terminal"), QStringLiteral("X1:PE"), {100, 100});
			symbol(source, QStringLiteral("terminal"), QStringLiteral("X1:1a"), {200, 100});
			const Diagram *copy = duplicated(source);
			QVERIFY(copy);
			QCOMPARE(labels(copy->elements()), QStringList({"X1:2a", "X1:PE1"}));
		}

			/// A name typed for a wire stays, and none where none is to be, whether
			/// copies lose their labels otherwise or not
		void namedWiresKeepTheirNames_data()
		{
			QTest::addColumn<bool>("erase");
			QTest::newRow("erased") << true;
			QTest::newRow("kept") << false;
		}
		void namedWiresKeepTheirNames()
		{
			QFETCH(bool, erase);
			const QString key = QStringLiteral("diagramcommands/erase-label-on-copy");
			QSettings().setValue(key, erase);
			const auto back = qScopeGuard([&key]() {QSettings().remove(key);});
			Diagram *source = draw();
			Element *from = symbol(source, QStringLiteral("simple"), QStringLiteral("F1"), {500, 100});
			Element *to = symbol(source, QStringLiteral("simple"), QStringLiteral("F2"), {600, 100});
			wire(from, to, QStringLiteral("+24V"));
			Element *locked = symbol(source, QStringLiteral("simple"), QStringLiteral("F3"), {700, 100});
			Element *end = symbol(source, QStringLiteral("simple"), QStringLiteral("F4"), {800, 100});
			wire(locked, end, QStringLiteral("L1"));
			Element *bare = symbol(source, QStringLiteral("simple"), QStringLiteral("F5"), {900, 100});
			wire(bare, symbol(source, QStringLiteral("simple"), QStringLiteral("F6"), {1000, 100}), QString());
			for (Conductor *conductor : source->conductors()) {
				const QString text = conductor->properties().text;
				if (text.isEmpty() || text == QLatin1String("L1")) conductor->setFreezeLabel(true);
			}

			const Diagram *copy = duplicated(source);
			QVERIFY(copy);
				//A folio starts after as many numbers as the one before has wires
			QCOMPARE(numbers(copy->conductors()), QStringList({"", "+24V", "6", "7", "L1"}));

			for (QGraphicsItem *item : source->items()) item->setSelected(true);
			QDomDocument clipboard = source->toXml(false, true);
			source->clearSelection();
			Diagram *target = m_project->addNewDiagram();
			DiagramContent content;
			target->fromXml(clipboard, QPointF(300, 300), false, &content);
			m_project->undoStack()->push(new PasteDiagramCommand(target, content));
			QCOMPARE(numbers(target->conductors()), QStringList({"", "+24V", "11", "12", "L1"}));
		}

			/// A frozen number is counted up with its whole net, and stays
			/// frozen; so is a number another project gave
		void frozenAndForeignNumbersGoOn()
		{
			Diagram *source = m_project->folios().first();
			QList<Element *> row;
			for (int i = 0 ; i < 5 ; ++i)
				row << symbol(source, QStringLiteral("terminal"), QStringLiteral("X1:%1").arg(i + 1), {100.0 * i, 100});
			wire(row.at(0), row.at(1), QStringLiteral("1"));
			wire(row.at(1), row.at(2), QStringLiteral("1"));
			wire(row.at(3), row.at(4), QStringLiteral("25.01"));
			source->conductors().first()->setFreezeLabel(true);
				//One wire of a net left without the number of the net
			QList<Element *> net;
			for (int i = 0 ; i < 3 ; ++i)
				net << symbol(source, QStringLiteral("terminal"), QStringLiteral("X2:%1").arg(i + 1), {100.0 * i, 300});
			wire(net.at(0), net.at(1), QStringLiteral("2"));
			wire(net.at(1), net.at(2), QString());
			for (Conductor *conductor : source->conductors())
				if (conductor->properties().text.isEmpty()) conductor->setFreezeLabel(true);
				//A net without any, as one wire of it is frozen so
			net.clear();
			for (int i = 0 ; i < 3 ; ++i)
				net << symbol(source, QStringLiteral("terminal"), QStringLiteral("X3:%1").arg(i + 1), {100.0 * i, 500});
			wire(net.at(0), net.at(1), QStringLiteral("none"));
			wire(net.at(1), net.at(2), QString());
			for (Conductor *conductor : source->conductors()) {
				if (conductor->properties().text != QLatin1String("none")) continue;
				ConductorProperties properties = conductor->properties();
				properties.text.clear();
				conductor->setProperties(properties);
				conductor->setFreezeLabel(true);
			}
			WireNumberPattern::setSettings(m_project, WireNumberPattern::oneCount());
			const Diagram *copy = duplicated(source);
			QVERIFY(copy);
			QCOMPARE(numbers(copy->conductors()), QStringList({"", "", "", "5", "5", "6", "7"}));
			int frozen = 0;
			for (const Conductor *conductor : copy->conductors()) frozen += conductor->isFreezeLabel();
			QCOMPARE(frozen, 3);
		}

			/// Wires of one net with other texts: the numbers among them are
			/// counted up together, whatever else is there
		void mixedNetsAreNumbered_data()
		{
			QTest::addColumn<QStringList>("texts"); // "!" before it: frozen, "=": by formula
			QTest::addColumn<QStringList>("copied");
			QTest::newRow("name and number") << QStringList({"L1", "1"}) << QStringList({"2", "L1"});
			QTest::newRow("name by formula and number") << QStringList({"=L1", "1"}) << QStringList({"2", "L1"});
			QTest::newRow("frozen name") << QStringList({"!L1", "1"}) << QStringList({"2", "L1"});
			QTest::newRow("name, number, none") << QStringList({"L1", "1", ""}) << QStringList({"2", "2", "L1"});
			QTest::newRow("name, number, frozen none") << QStringList({"L1", "!1", "!"}) << QStringList({"", "2", "L1"});
			QTest::newRow("name and none") << QStringList({"L1", ""}) << QStringList({"", "L1"});
			QTest::newRow("number and none") << QStringList({"1", "_"}) << QStringList({"2", "2"});
			QTest::newRow("none and frozen none") << QStringList({"", "!"}) << QStringList({"", ""});
			QTest::newRow("none") << QStringList({"", ""}) << QStringList({"2", "2"});
			QTest::newRow("foreign number and name") << QStringList({"25.01", "L1"}) << QStringList({"2", "L1"});
		}
		void mixedNetsAreNumbered()
		{
			QFETCH(QStringList, texts);
			QFETCH(QStringList, copied);
			Diagram *source = m_project->folios().first();
			WireNumberPattern::setSettings(m_project, WireNumberPattern::oneCount());
			QList<Element *> net;
			for (int i = 0 ; i <= texts.size() ; ++i)
				net << symbol(source, QStringLiteral("terminal"), QStringLiteral("X1:%1").arg(i + 1), {100.0 * i, 100});
				//Named first: setting one text may set it for the net
			for (int i = 0 ; i < texts.size() ; ++i)
				wire(net.at(i), net.at(i + 1), QStringLiteral("at%1").arg(i));
			for (Conductor *conductor : source->conductors()) {
				ConductorProperties properties = conductor->properties();
				QString text = texts.at(properties.text.mid(2).toInt());
				const bool frozen = text.startsWith(QLatin1Char('!'));
				if (frozen) text.remove(0, 1);
				if (text.startsWith(QLatin1Char('='))) {
					text.remove(0, 1);
					properties.m_formula = text;
				}
				properties.text = text;
				conductor->setProperties(properties);
				conductor->setFreezeLabel(frozen);
			}
			const QString key = QStringLiteral("diagramcommands/erase-label-on-copy");
			const auto back = qScopeGuard([&key]() {QSettings().remove(key);});
			const QStringList before = numbers(source->conductors());
			for (const bool erase : {true, false}) {
				QSettings().setValue(key, erase);
				const Diagram *copy = duplicated(source);
				QVERIFY(copy);
				QStringList got = numbers(copy->conductors());
				if (!erase) got.replaceInStrings(QStringLiteral("3"), QStringLiteral("2"));
				QCOMPARE(got, copied);
				QCOMPARE(numbers(source->conductors()), before);
			}
		}

			/// A spare terminal is on no folio; its number is taken
		void sparesAreCounted()
		{
			Diagram *source = draw();
			ElementData spare;
			spare.m_informations.addValue(QStringLiteral("label"), QStringLiteral("X1:3"));
			m_project->terminalStrip().first()->addTerminal(RealTerminal::createSpare(spare));
			const Diagram *copy = duplicated(source);
			QVERIFY(copy);
			QCOMPARE(labels(copy->elements()), QStringList({QString(), "K2", "S3", "S3", "X1:4", "X1:5"}));
		}

		void zerosBeforeTheNumberStay()
		{
			Diagram *source = m_project->folios().first();
			symbol(source, QStringLiteral("simple"), QStringLiteral("K09"), {100, 100});
			symbol(source, QStringLiteral("terminal"), QStringLiteral("X1:01"), {200, 100});
			const Diagram *copy = duplicated(source);
			QVERIFY(copy);
			QCOMPARE(labels(copy->elements()), QStringList({"K10", "X1:02"}));
		}

			/// 9 before 10, also on a computer without a language set
		void nineComesBeforeTen()
		{
			const QLocale language;
			const auto back = qScopeGuard([&language]() {QLocale::setDefault(language);});
			QLocale::setDefault(QLocale::c());
			Diagram *source = m_project->folios().first();
			symbol(source, QStringLiteral("terminal"), QStringLiteral("X1:9"), {100, 100});
			symbol(source, QStringLiteral("terminal"), QStringLiteral("X1:10"), {200, 100});
			const Diagram *copy = duplicated(source);
			QVERIFY(copy);
			QMap<qreal, QString> labels;
			for (Element *element : copy->elements())
				labels.insert(element->x(), element->actualLabel());
			QCOMPARE(labels.values(), QStringList({"X1:11", "X1:12"}));
		}

			/// Nor does the sign before a label put 10 before 9
		void theSignDoesNotCount()
		{
			Diagram *source = m_project->folios().first();
			symbol(source, QStringLiteral("simple"), QStringLiteral("K9"), {100, 100});
			symbol(source, QStringLiteral("simple"), QStringLiteral("-K10"), {200, 100});
			const Diagram *copy = duplicated(source);
			QVERIFY(copy);
			QMap<qreal, QString> labels;
			for (Element *element : copy->elements())
				labels.insert(element->x(), element->actualLabel().remove(QLatin1Char('-')));
			QCOMPARE(labels.values(), QStringList({"K11", "K12"}));
		}

			/// On the same folio the formula gives the label there is already
		void formulaOfTheSamePlaceIsCounted()
		{
			Diagram *source = m_project->folios().first();
			Element *element = symbol(source, QStringLiteral("simple"), QString(), {100, 100});
			DiagramContext info = element->elementInformations();
			info.addValue(QStringLiteral("formula"), QStringLiteral("K%id"));
			element->setElementInformations(info);
			QCOMPARE(element->actualLabel(), QStringLiteral("K1"));
			element->setSelected(true);
			QDomDocument clipboard = source->toXml(false, true);
			source->clearSelection();
			DiagramContent content;
			source->fromXml(clipboard, QPointF(300, 300), false, &content);
			m_project->undoStack()->push(new PasteDiagramCommand(source, content));
			QCOMPARE(labels(source->elements()), QStringList({"K1", "K2"}));
		}
};

QET_APP_TEST_MAIN(tst_copiedids)
#include "tst_copiedids.moc"
