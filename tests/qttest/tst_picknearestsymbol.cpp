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
#include "diagram.h"
#include "diagramview.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "factory/elementfactory.h"
#include "qetapptest.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/elementtextitemgroup.h"
#include "qetgraphicsitem/qgraphicsitemutility.h"
#include "qetproject.h"

#include <QDomDocument>
#include <QScopeGuard>
#include <QSettings>
#include <QTest>

/**
	Where symbols overlap, the mouse takes the one whose drawing is nearest
	(QGIUtility::pickNearestSymbol()): the frame of a symbol, which catches
	the mouse, is mostly larger than what is drawn in it. Only with the
	preference on.
*/
class tst_picknearestsymbol : public QObject
{
	Q_OBJECT

	DiagramView *m_view = nullptr;
	Diagram *m_diagram = nullptr;
	int m_types = 0;

		/// A symbol of @p size, its insertion point in the middle, that
		/// draws @p parts; each one lies over those before it
	Element *symbol(const QSize &size, const QString &parts, const QPointF &pos)
	{
		QETProject *project = m_diagram->project();
		const QString name = QStringLiteral("pick%1").arg(++m_types);
		QDomDocument definition;
		definition.setContent(QStringLiteral(
			R"(<definition type="element" link_type="simple" uuid="%1" width="%2" height="%3" hotspot_x="%4" hotspot_y="%5">
<names><name lang="en">Test</name></names><description>%6</description></definition>)")
			.arg(QUuid::createUuid().toString()).arg(size.width()).arg(size.height())
			.arg(size.width() / 2).arg(size.height() / 2).arg(parts));
		if (!project->embeddedElementCollection()->addElementDefinition(
				QStringLiteral("import"), name, definition.documentElement()))
			return nullptr;
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
				ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(name), project),
				nullptr, &state);
		if (state || !element) return nullptr;
		m_diagram->addItem(element);
		element->setPos(pos);
		element->setZValue(m_types);
		return element;
	}

	static QString line(int x1, int y1, int x2, int y2)
	{ return QStringLiteral(R"(<line x1="%1" y1="%2" x2="%3" y2="%4"/>)").arg(x1).arg(y1).arg(x2).arg(y2); }

		/// What a click of the left button there selects, a symbol
	Element *clicked(const QPointF &scene_pos)
	{
		m_diagram->clearSelection();
		QTest::mouseClick(m_view->viewport(), Qt::LeftButton, Qt::NoModifier,
						  m_view->mapFromScene(scene_pos));
		const QList<QGraphicsItem *> selected = m_diagram->selectedItems();
		return selected.size() == 1
				? qgraphicsitem_cast<Element *>(selected.first()) : nullptr;
	}

private slots:
	void initTestCase()
	{
		m_view = QetAppTest::view();
		QVERIFY(m_view);
		m_diagram = m_view->diagram();
	}

	void init()
	{
		QGIUtility::setPickNearestSymbol(true);
	}

	void cleanup()
	{
		QGIUtility::setPickNearestSymbol(false);
		QSettings().remove(QStringLiteral("diagrameditor/pick_nearest_symbol"));
		m_diagram->clearSelection();
		for (Element *element : m_diagram->elements()) {
			m_diagram->removeItem(element);
			delete element;
		}
	}

		// Two contacts side by side, the frame of the right one over the
		// line of the left one
	void theLineUnderTheMouseWins()
	{
		Element *left = symbol({40, 40}, line(0, -20, 0, 20), {200, 200});
		Element *right = symbol({40, 40}, line(0, -20, 0, 20), {215, 200});
		QVERIFY(left && right);

		QCOMPARE(clicked({200, 200}), left);
		QCOMPARE(clicked({215, 200}), right);
			//The right-click menu goes by the same symbol
		QCOMPARE(m_diagram->pickAt({200, 200}, m_view->transform()), left);
			//Nothing drawn near: the topmost, as ever
		QCOMPARE(clicked({230, 200}), right);
	}

	void offTheTopmostIsTaken()
	{
		QGIUtility::setPickNearestSymbol(false);
		Element *left = symbol({40, 40}, line(0, -20, 0, 20), {200, 200});
		Element *right = symbol({40, 40}, line(0, -20, 0, 20), {215, 200});
		QVERIFY(left && right);
		QCOMPARE(clicked({200, 200}), right);
		QCOMPARE(clicked({215, 200}), right);
	}

	void aLoneSymbolIsTakenByItsFrame()
	{
		Element *lone = symbol({60, 60}, line(-28, -28, 28, -28), {200, 200});
		QVERIFY(lone);
		QCOMPARE(clicked({200, 200}), lone);
		QCOMPARE(clicked({225, 225}), lone);
	}

		// About as near to both: the topmost
	void aTieIsForTheTopmost()
	{
		Element *under = symbol({40, 40}, line(-20, 0, 20, 0), {200, 200});
		Element *over = symbol({40, 40}, line(0, -20, 0, 20), {200, 200});
		QVERIFY(under && over);
		QCOMPARE(clicked({200, 200}), over);
		QCOMPARE(clicked({215, 200}), under);
		QCOMPARE(clicked({200, 215}), over);
	}

		// A frame drawn round a small symbol, turned or not
	void aSmallSymbolUnderALargeOne_data()
	{
		QTest::addColumn<qreal>("angle");
		QTest::newRow("upright") << 0.;
		QTest::newRow("turned") << 90.;
	}

	void aSmallSymbolUnderALargeOne()
	{
		QFETCH(qreal, angle);
		Element *small = symbol({10, 10}, line(-3, 0, 3, 0), {200, 200});
		Element *large = symbol({120, 80}, line(-58, -38, 58, -38) + line(-58, 38, 58, 38),
								{200, 200});
		QVERIFY(small && large);
		small->setRotation(angle);
		large->setRotation(angle);
		QCOMPARE(clicked({200, 200}), small);
			//On the upper line of the large one, and in its empty middle
		QCOMPARE(clicked(large->mapToScene(QPointF(20, -38))), large);
		QCOMPARE(clicked(large->mapToScene(QPointF(30, 0))), large);
	}

		// The label of a symbol that has none shows nothing, yet it lies
		// over the line of the other. One that shows something is clicked
	void anEmptyLabelIsNotInTheWay()
	{
		Element *left = symbol({60, 40}, line(20, -20, 20, 20), {200, 200});
		Element *right = symbol({60, 40}, line(20, -20, 20, 20), {230, 200});
		QVERIFY(left && right);
		auto *label = new DynamicElementTextItem(right);
		label->setText(QString());
		right->addDynamicTextItem(label);
		label->setPos(-12, -10);
		const QPointF on_line(220, 200);
		QVERIFY(label->sceneBoundingRect().contains(on_line));
		QCOMPARE(clicked(on_line), left);

		label->setText(QStringLiteral("K1 K1"));
		QCOMPARE(clicked(on_line), right);

			//Its frame is drawn, empty or not
		label->setText(QString());
		QCOMPARE(clicked(on_line), left);
		label->setFrame(true);
		QVERIFY(clicked(on_line) != left);
		label->setFrame(false);

			//Off, the empty one takes the click for its symbol
		QGIUtility::setPickNearestSymbol(false);
		QCOMPARE(clicked(on_line), right);
	}

		// A label being typed in keeps its box, empty or not
	void anEmptyLabelBeingEditedKeepsItsBox()
	{
		Element *left = symbol({60, 40}, line(20, -20, 20, 20), {200, 200});
		Element *right = symbol({60, 40}, line(20, -20, 20, 20), {230, 200});
		QVERIFY(left && right);
		auto *label = new DynamicElementTextItem(right);
		label->setText(QString());
		right->addDynamicTextItem(label);
		label->setPos(-12, -10);
		const QPointF on_line = label->mapFromScene(QPointF(220, 200));
		QVERIFY(!label->contains(on_line));
		label->setTextInteractionFlags(Qt::TextEditorInteraction);
		QVERIFY(label->contains(on_line));
		label->setTextInteractionFlags(Qt::NoTextInteraction);
	}

		// Nor is a group of empty texts, unless its frame is drawn
	void anEmptyGroupIsNotInTheWay()
	{
		Element *left = symbol({60, 40}, line(20, -20, 20, 20), {200, 200});
		Element *right = symbol({60, 40}, line(20, -20, 20, 20), {230, 200});
		QVERIFY(left && right);
		ElementTextItemGroup *group = right->addTextGroup(QStringLiteral("texts"));
		for (int i = 0; i < 2; ++i) {
			auto *label = new DynamicElementTextItem(right);
			label->setText(QString());
			right->addDynamicTextItem(label);
			QVERIFY(right->addTextToGroup(label, group));
		}
		group->setPos(-14, -14);
		const QPointF on_line = group->sceneBoundingRect().center();
		left->setPos(on_line - QPointF(20, 0));
		QCOMPARE(clicked(on_line), left);
		group->setFrame(true);
		QVERIFY(clicked(on_line) != left);
	}

		// The right-click menu looks up a point, a click a pixel: one symbol
		// for both, whatever the zoom
	void zoomedInTheMenuIsForTheSameSymbol()
	{
		Element *left = symbol({40, 40}, line(0, -20, 0, 20), {200, 200});
		Element *right = symbol({40, 40}, line(0, -20, 0, 20), {215, 200});
		QVERIFY(left && right);
		const QTransform before = m_view->transform();
		const auto back = qScopeGuard([this, before]() {m_view->setTransform(before);});
		for (const qreal zoom : {0.5, 2.0, 4.0}) {
			m_view->setTransform(QTransform::fromScale(zoom, zoom));
			m_view->centerOn(200, 200);
			QCOMPARE(clicked({200, 200}), left);
			QCOMPARE(m_diagram->pickAt({200, 200}, m_view->transform()), left);
		}
	}

		// Symbols drawn larger or smaller: compared as they are drawn
	void scaledSymbols()
	{
		Element *large = symbol({40, 40}, line(0, -20, 0, 20), {200, 200});
		Element *over = symbol({40, 40}, line(0, -20, 0, 20), {214, 200});
		QVERIFY(large && over);
		large->setSymbolScale(3);
		QCOMPARE(large->scale(), 3.);
			//9 from the line of the large one, 5 from the other
		QCOMPARE(clicked({209, 200}), over);

		Element *under = symbol({40, 40}, line(0, -20, 0, 20), {400, 200});
		Element *small = symbol({80, 80}, line(30, -20, 30, 20), {400, 200});
		QVERIFY(under && small);
		small->setSymbolScale(0.5);
		QCOMPARE(clicked({400, 200}), under);
	}

		// What is seen: the dot of a T-junction, not its own drawing, and
		// the lines of the terminals
	void whatIsDrawnCounts()
	{
		const QString terminals = QStringLiteral(
			R"(<terminal x="0" y="-20" orientation="n"/><terminal x="0" y="20" orientation="s"/><terminal x="20" y="0" orientation="e"/>)");
		Element *junction = symbol({60, 60}, line(-25, -20, -25, 20) + terminals, {200, 200});
		Element *over = symbol({80, 80}, line(-38, -38, 38, -38), {200, 200});
		QVERIFY(junction && over);
			//On the line of the terminal at the right: a wire starts there
		const QGraphicsItem *at = m_diagram->pickAt({218, 200}, m_view->transform());
		QVERIFY(at);
		QCOMPARE(at->topLevelItem(), junction);
		QCOMPARE(clicked({175, 200}), junction);
		QCOMPARE(clicked({200, 200}), over);
		junction->setShownAsDot(true);
		QCOMPARE(clicked({200, 200}), junction);
		QCOMPARE(clicked({175, 200}), over);
	}

		// A PLC card goes by its table, and by its lines without one: an
		// empty part of its frame is no drawing
	void aPlcCardIsWhatIsDrawnOfIt()
	{
		Element *under = symbol({40, 40}, line(0, -20, 0, 20), {200, 200});
		Element *card = symbol({200, 200}, line(-90, -90, 90, -90), {200, 200});
		QVERIFY(under && card);
		ElementData data = card->elementData();
		data.m_type = ElementData::Master;
		data.m_master_type = ElementData::PLC;
		card->setElementData(data);
		QCOMPARE(clicked({200, 190}), under);
		QCOMPARE(clicked({150, 110}), card);

			//Its table starts at the insertion point
		auto plc = data.plcMasterData();
		plc.ios.append(ElementData::PlcIO());
		plc.showHeaders = true;
		data.setPlcMasterData(plc);
		card->setElementData(data);
		QCOMPARE(clicked({200, 190}), under);
		QCOMPARE(clicked({200, 204}), card);
	}

		// A selection rectangle goes by the frames
	void anAreaTakesBoth()
	{
		Element *left = symbol({40, 40}, line(0, -20, 0, 20), {200, 200});
		Element *right = symbol({40, 40}, line(0, -20, 0, 20), {215, 200});
		QVERIFY(left && right);
		const QList<QGraphicsItem *> found = m_diagram->items(QRectF(195, 190, 10, 10));
		QVERIFY(found.contains(left));
		QVERIFY(found.contains(right));
	}
};

QET_APP_TEST_MAIN(tst_picknearestsymbol)
#include "tst_picknearestsymbol.moc"
