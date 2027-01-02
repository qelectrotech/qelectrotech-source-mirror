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
#include "ElementsCollection/xmlelementcollection.h"
#include "autoNum/wirenumberpattern.h"
#include "bordertitleblock.h"
#include "diagram.h"
#include "diagramcontext.h"
#include "conductorautonumerotation.h"
#include "conductorproperties.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "utils/qetsettings.h"

#include <QUndoCommand>
#include <QUndoStack>

/**
	Wire numbers by pattern: the fields of a pattern, the settings kept
	with the project (none when never used), and the numbers a plan gives
	in fixed and in recalculate mode, as one undo step.
*/
class tst_wirenumberpattern : public QObject
{
	Q_OBJECT

	Diagram *m_diagram = nullptr;
	qreal m_x = 100;

	Element *place(const QPointF &pos)
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/wn.elmt"),
					 m_diagram->project()),
			nullptr, &state);
		if (state || !element)
			return nullptr;
		m_diagram->addItem(element);
		element->setPos(pos);
		return element;
	}

		/// A wire between two new symbols, left to right in the order
		/// the wires are made, carrying @p text
	Conductor *wire(const QString &text, bool add = true)
	{
		Element *a = place(QPointF(m_x, 100));
		Element *b = place(QPointF(m_x, 300));
		m_x += 100;
		if (!a || !b)
			return nullptr;
		auto *conductor = new Conductor(a->terminals().first(),
						b->terminals().first());
		ConductorProperties properties = conductor->properties();
		properties.text = text;
		conductor->setProperties(properties);
		if (add)
			m_diagram->addItem(conductor);
		return conductor;
	}

	void clearFolio()
	{
		m_diagram->project()->undoStack()->clear();
		for (Conductor *conductor : m_diagram->conductors()) {
			m_diagram->removeItem(conductor);
			delete conductor;
		}
		for (Element *element : m_diagram->elements()) {
			m_diagram->removeItem(element);
			delete element;
		}
		m_x = 100;
	}

	static WireNumberPattern::Settings simple()
	{
		WireNumberPattern::Settings s;
		s.pattern = QStringLiteral("W{n:3}");
		return s;
	}

	private slots:
		void initTestCase()
		{
			m_diagram = QetAppTest::diagram();
			QVERIFY(m_diagram);
			QDomDocument doc;
			doc.setContent(QStringLiteral(
				R"(<definition type="element" link_type="simple" width="10" height="10" hotspot_x="0" hotspot_y="5">
<names><name lang="en">wn</name></names><description>
<terminal x="0" y="0" orientation="s" name="1"/></description></definition>)"));
			QVERIFY(m_diagram->project()->embeddedElementCollection()
				->addElementDefinition(QStringLiteral("import"),
						       QStringLiteral("wn"),
						       doc.documentElement()));
		}

		void cleanup()
		{
			clearFolio();
		}

		void lettersCountLikeColumns()
		{
			QCOMPARE(WireNumberPattern::letters(0), QString());
			QCOMPARE(WireNumberPattern::letters(1), QStringLiteral("A"));
			QCOMPARE(WireNumberPattern::letters(26), QStringLiteral("Z"));
			QCOMPARE(WireNumberPattern::letters(27), QStringLiteral("AA"));
			QCOMPARE(WireNumberPattern::letters(702), QStringLiteral("ZZ"));
			QCOMPARE(WireNumberPattern::letters(703), QStringLiteral("AAA"));
		}

		void formatReplacesTheFields()
		{
			WireNumberPattern::Context c;
			c.page = QStringLiteral("200");
			c.column = QStringLiteral("3");
			c.row = QStringLiteral("B");
			c.location = QStringLiteral("S1");
			c.plant = QStringLiteral("A2");
			QCOMPARE(WireNumberPattern::format(
				QStringLiteral("{page}.{n:2}"), c, 1),
				QStringLiteral("200.01"));
			QCOMPARE(WireNumberPattern::format(
				QStringLiteral("{page}{row}{column}-{n}"), c, 12),
				QStringLiteral("200B3-12"));
			QCOMPARE(WireNumberPattern::format(
				QStringLiteral("{plant}+{location}/{n:A}"), c, 27),
				QStringLiteral("A2+S1/AA"));
			QCOMPARE(WireNumberPattern::format(
				QStringLiteral("{n:a}"), c, 2),
				QStringLiteral("b"));
				//An unknown field is written as it is
			QCOMPARE(WireNumberPattern::format(
				QStringLiteral("{foo}{n}"), c, 5),
				QStringLiteral("{foo}5"));
		}

		void problemNamesWhatIsWrong()
		{
			QVERIFY(WireNumberPattern::problem(
				QStringLiteral("{page}.{n:2}")).isEmpty());
			QVERIFY(!WireNumberPattern::problem(
				QStringLiteral("{page}")).isEmpty());
			QVERIFY(!WireNumberPattern::problem(
				QStringLiteral("{foo}{n}")).isEmpty());
		}

		void settingsAreKeptWithTheProject()
		{
			QETProject *project = m_diagram->project();
			const auto has_keys = [project]() {
				for (const QString &key : project->projectProperties().keys())
					if (WireNumberPattern::isKey(key))
						return true;
				return false;
			};
				//A project that never used them has none
			QVERIFY(!has_keys());
			QVERIFY(WireNumberPattern::settings(project)
				== WireNumberPattern::Settings());

			WireNumberPattern::Settings s;
			s.active = true;
			s.pattern = QStringLiteral("{location}{n:3}");
			s.scope = WireNumberPattern::Scope::Location;
			s.reserve = 10;
			s.order = WireNumberPattern::Order::Rows;
			s.mode = WireNumberPattern::Mode::Recalculate;
			s.start = 0;
			WireNumberPattern::setSettings(project, s);
			QVERIFY(has_keys());
			QVERIFY(WireNumberPattern::settings(project) == s);

				//Back to the defaults: nothing stored again
			WireNumberPattern::setSettings(project,
						       WireNumberPattern::Settings());
			QVERIFY(!has_keys());
		}

		void fixedGivesTheFirstFreeNumber()
		{
			Conductor *hand = wire(QStringLiteral("L1"));
			Conductor *taken = wire(QStringLiteral("W001"));
			Conductor *fresh = wire(QStringLiteral("_"));
			QVERIFY(hand && taken && fresh);

			const WireNumberPattern::Plan plan =
				WireNumberPattern::plan(m_diagram->project(), simple());
			QCOMPARE(plan.potentials, 3);
			QCOMPARE(plan.kept, 2);
			QCOMPARE(plan.changes.size(), 1);
			QCOMPARE(plan.changes.first().wires,
				 QList<Conductor *>{fresh});
			QCOMPARE(plan.changes.first().new_text,
				 QStringLiteral("W002"));

			QUndoStack *stack = m_diagram->project()->undoStack();
			QUndoCommand *command = WireNumberPattern::command(plan);
			QVERIFY(command);
			stack->push(command);
			QCOMPARE(fresh->properties().text, QStringLiteral("W002"));
			QCOMPARE(hand->properties().text, QStringLiteral("L1"));
			stack->undo();
			QCOMPARE(fresh->properties().text, QStringLiteral("_"));

				//Nothing to change, no undo step
			QVERIFY(!WireNumberPattern::command(WireNumberPattern::Plan()));
		}

		void recalculateNumbersInOrderAndKeepsNames()
		{
			Conductor *first = wire(QStringLiteral("W007"));
			Conductor *hand = wire(QStringLiteral("+24V"));
			Conductor *frozen = wire(QStringLiteral("W001"));
			frozen->setFreezeLabel(true);
			Conductor *last = wire(QStringLiteral("_"));
			QVERIFY(first && hand && frozen && last);

			WireNumberPattern::Settings s = simple();
			s.mode = WireNumberPattern::Mode::Recalculate;
			const WireNumberPattern::Plan plan =
				WireNumberPattern::plan(m_diagram->project(), s);
			QCOMPARE(plan.kept, 2);
			QCOMPARE(plan.changes.size(), 2);
				//W001 is the frozen wire's: the next ones follow
			QCOMPARE(plan.changes.at(0).wires, QList<Conductor *>{first});
			QCOMPARE(plan.changes.at(0).new_text, QStringLiteral("W002"));
			QCOMPARE(plan.changes.at(1).wires, QList<Conductor *>{last});
			QCOMPARE(plan.changes.at(1).new_text, QStringLiteral("W003"));
		}

		void aWireJustDrawnIsNumbered()
		{
			Conductor *numbered = wire(QStringLiteral("_"));
				//Not on the folio yet, as when it is being drawn
			Conductor *drawn = wire(QStringLiteral("_"), false);
			QVERIFY(numbered && drawn);
			QVERIFY(!drawn->diagram());

			const WireNumberPattern::Plan plan = WireNumberPattern::plan(
				m_diagram->project(), simple(), {drawn});
				//Fixed: the wire drawn only, the other is left alone
			QCOMPARE(plan.changes.size(), 1);
			QCOMPARE(plan.changes.first().wires,
				 QList<Conductor *>{drawn});
			QCOMPARE(plan.changes.first().new_text,
				 QStringLiteral("W001"));
			m_diagram->addItem(drawn);
		}

			/// A wire going on through a folio report has the number
			/// of the wire it goes on from, on the next folio too
		void numberGoesOnThroughAReport()
		{
			QETProject project;
			Diagram *folios[] = {project.addNewDiagram(), project.addNewDiagram()};
			const auto symbol = [&project](Diagram *folio, const QString &kind, qreal y) {
				auto *collection = project.embeddedElementCollection();
				const QString file = QStringLiteral("import/%1.elmt").arg(kind);
				if (!collection->exist(file)) {
					QDomDocument doc;
					doc.setContent(QStringLiteral(
						R"(<definition type="element" link_type="%1" width="10" height="10" hotspot_x="0" hotspot_y="5">
<names><name lang="en">%1</name></names><description>
<terminal x="0" y="0" orientation="s" name="1"/></description></definition>)").arg(kind));
					collection->addElementDefinition(QStringLiteral("import"), kind, doc.documentElement());
				}
				int state = 0;
				Element *element = ElementFactory::Instance()->createElement(
					ElementsLocation(QStringLiteral("embed://") + file, &project), nullptr, &state);
				if (state || !element) return static_cast<Element *>(nullptr);
				folio->addItem(element);
				element->setPos(100, y);
				return element;
			};
			const auto join = [](Element *a, Element *b) {
				auto *c = new Conductor(a->terminals().first(), b->terminals().first());
				a->diagram()->addItem(c);
				return c;
			};
			Element *out = symbol(folios[0], QStringLiteral("next_report"), 300);
			Element *in = symbol(folios[1], QStringLiteral("previous_report"), 100);
			QVERIFY(out && in);
			Conductor *before = join(symbol(folios[0], QStringLiteral("simple"), 100), out);
			ConductorProperties properties = before->properties();
			properties.text = QStringLiteral("7");
			before->setProperties(properties);
			out->linkToElement(in);
			Conductor *after = join(in, symbol(folios[1], QStringLiteral("simple"), 300));
			properties = after->properties();
			properties.text = QStringLiteral("_");
			after->setProperties(properties);
			Conductor *other = join(symbol(folios[1], QStringLiteral("simple"), 400),
						symbol(folios[1], QStringLiteral("simple"), 500));
			properties = other->properties();
			properties.text = QStringLiteral("_");
			other->setProperties(properties);

				//As the wires drawn by hand are numbered
			WireNumberPattern::Settings numbering = WireNumberPattern::oneCount();
			numbering.active = true;
			WireNumberPattern::setSettings(&project, numbering);
			ConductorAutoNumerotation(after, folios[1]).numerate();
			ConductorAutoNumerotation(other, folios[1]).numerate();
			QCOMPARE(before->properties().text, QStringLiteral("7"));
			QCOMPARE(after->properties().text, QStringLiteral("7"));
				//A wire of its own has another number
			QVERIFY(other->properties().text.toInt() > 0);
			QVERIFY(other->properties().text != QStringLiteral("7"));
		}

			/// Review of #2079: a wire drawn in recalculate mode numbers
			/// itself only, the other wires keep their numbers
		void aWireJustDrawnInRecalculateNumbersOnlyItself()
		{
			Conductor *five = wire(QStringLiteral("W005"));
			Conductor *nine = wire(QStringLiteral("W009"));
			Conductor *drawn = wire(QStringLiteral("_"), false);
			QVERIFY(five && nine && drawn);

			WireNumberPattern::Settings s = simple();
			s.mode = WireNumberPattern::Mode::Recalculate;
			const WireNumberPattern::Plan plan = WireNumberPattern::plan(
				m_diagram->project(), s, {drawn});
			QCOMPARE(plan.changes.size(), 1);
			QCOMPARE(plan.changes.first().wires,
				 QList<Conductor *>{drawn});
			QCOMPARE(plan.changes.first().new_text,
				 QStringLiteral("W001"));
			m_diagram->addItem(drawn);
		}

			/// Review of #2079: names typed by hand stay in recalculate
			/// mode, also with no fixed text around the counter
		void recalculateKeepsNamesTypedByHand_data()
		{
			QTest::addColumn<QString>("pattern");
				//A counter with nothing around it (the plant and
				//the location are empty here) cannot tell 230 from
				//a number it gave: the dialog says so
			QTest::addColumn<bool>("digits_kept");
			QTest::newRow("plant") << QStringLiteral("{plant}{n}") << false;
			QTest::newRow("page") << QStringLiteral("{page}{n}") << true;
			QTest::newRow("page dot") << QStringLiteral("{page}.{n:2}") << true;
			QTest::newRow("location") << QStringLiteral("{location}{n:3}") << false;
			QTest::newRow("row") << QStringLiteral("{row}{n}") << true;
		}

		void recalculateKeepsNamesTypedByHand()
		{
			QFETCH(QString, pattern);
			QFETCH(bool, digits_kept);
			QStringList names{
				QStringLiteral("PE"), QStringLiteral("N"),
				QStringLiteral("L1"), QStringLiteral("+24V"),
				QStringLiteral("0")};
			if (digits_kept)
				names << QStringLiteral("230");
			for (const QString &name : std::as_const(names))
				QVERIFY(wire(name));
			if (!digits_kept)
				QVERIFY(wire(QStringLiteral("230")));
			Conductor *fresh = wire(QStringLiteral("_"));
			QVERIFY(fresh);

			WireNumberPattern::Settings s;
			s.pattern = pattern;
			s.mode = WireNumberPattern::Mode::Recalculate;
			const WireNumberPattern::Plan plan =
				WireNumberPattern::plan(m_diagram->project(), s);
			QCOMPARE(plan.kept, int(names.size()));
			bool fresh_numbered = false;
			for (const WireNumberPattern::Change &change : plan.changes) {
				QVERIFY2(!names.contains(change.old_text),
					 qPrintable(change.old_text));
				if (change.wires == QList<Conductor *>{fresh})
					fresh_numbered = true;
			}
			QVERIFY(fresh_numbered);
		}

			/// A number the pattern gave before is numbered anew in
			/// recalculate mode, a counter below the first number is not
		void recalculateRenumbersWhatThePatternGave()
		{
			Conductor *given = wire(QStringLiteral("W007"));
			Conductor *below = wire(QStringLiteral("W000"));
			QVERIFY(given && below);
			WireNumberPattern::Settings s = simple();
			s.mode = WireNumberPattern::Mode::Recalculate;
			const WireNumberPattern::Plan plan =
				WireNumberPattern::plan(m_diagram->project(), s);
			QCOMPARE(plan.changes.size(), 1);
			QCOMPARE(plan.changes.first().wires,
				 QList<Conductor *>{given});
			QCOMPARE(plan.changes.first().new_text,
				 QStringLiteral("W001"));
		}

			/// With the setting, a higher first number takes the wires
			/// numbered from the old one along; frozen wires, names and
			/// the number 0 stay
		void aHigherFirstNumberTakesTheLowerOnes()
		{
			Conductor *one = wire(QStringLiteral("1"));
			Conductor *two = wire(QStringLiteral("2"));
			Conductor *frozen = wire(QStringLiteral("3"));
			QVERIFY(one && two && frozen);
			frozen->setFreezeLabel(true);
			for (const QString &name : {QStringLiteral("0"),
						    QStringLiteral("L1"), QStringLiteral("PE")})
				QVERIFY(wire(name));
			QETProject *project = m_diagram->project();
			WireNumberPattern::Settings s;
			s.pattern = QStringLiteral("{n}");
			s.mode = WireNumberPattern::Mode::Recalculate;
			s.start = 100;

			QVERIFY(!QetSettings::renumberWiresBelowFirst());
			QVERIFY(WireNumberPattern::plan(project, s).changes.isEmpty());

			QetSettings::setRenumberWiresBelowFirst(true);
			const auto plan = WireNumberPattern::plan(project, s);
			s.mode = WireNumberPattern::Mode::Fixed;
			const auto fixed = WireNumberPattern::plan(project, s);
			QetSettings::setRenumberWiresBelowFirst(false);
			QVERIFY(fixed.changes.isEmpty());
			QCOMPARE(plan.kept, 4);
			QCOMPARE(plan.changes.size(), 2);
			QUndoStack *stack = project->undoStack();
			stack->push(WireNumberPattern::command(plan));
			QCOMPARE(one->properties().text, QStringLiteral("100"));
			QCOMPARE(two->properties().text, QStringLiteral("101"));
			QCOMPARE(frozen->properties().text, QStringLiteral("3"));
			stack->undo();
			QCOMPARE(one->properties().text, QStringLiteral("1"));
		}

			/// Review of #2079: {page} is the folio number, not "1/3"
		void pageIsTheFolioNumberWithoutTheTotal()
		{
			BorderTitleBlock &block = m_diagram->border_and_titleblock;
			const QString folio = block.folio();
			block.setFolio(QStringLiteral("%id/%total"));
			block.setFolioData(1, 3, QString(), DiagramContext());
			QCOMPARE(block.finalfolio(), QStringLiteral("1/3"));
			Conductor *fresh = wire(QStringLiteral("_"));
			QVERIFY(fresh);

			WireNumberPattern::Settings s;
			s.pattern = QStringLiteral("{page}.{n:2}");
			const WireNumberPattern::Plan plan =
				WireNumberPattern::plan(m_diagram->project(), s);
			block.setFolio(folio);
			block.setFolioData(1, 1, QString(), DiagramContext());
			QCOMPARE(plan.changes.size(), 1);
			QCOMPARE(plan.changes.first().new_text,
				 QStringLiteral("1.01"));
		}

			/// Review of #2079: the width of {n:N} has a limit
		void counterWidthHasALimit()
		{
			QVERIFY(WireNumberPattern::problem(
				QStringLiteral("{n:9}")).isEmpty());
			QVERIFY(!WireNumberPattern::problem(
				QStringLiteral("{n:10}")).isEmpty());
			QVERIFY(!WireNumberPattern::problem(
				QStringLiteral("{n:99999999999}")).isEmpty());
			QCOMPARE(WireNumberPattern::format(
				QStringLiteral("{n:99999999999}"),
				WireNumberPattern::Context(), 1).size(), 9);
		}

			/// Patterns that cannot tell their numbers from a name typed
			/// by hand: the dialog says so
		void counterAloneIsNamed()
		{
			QVERIFY(WireNumberPattern::counterStandsAlone(
				QStringLiteral("{n:A}")));
			QVERIFY(WireNumberPattern::counterStandsAlone(
				QStringLiteral("{plant}{n}")));
			QVERIFY(!WireNumberPattern::counterStandsAlone(
				QStringLiteral("W{n:3}")));
			QVERIFY(!WireNumberPattern::counterStandsAlone(
				QStringLiteral("{page}.{n:2}")));
		}
};

QET_APP_TEST_MAIN(tst_wirenumberpattern)
#include "tst_wirenumberpattern.moc"
