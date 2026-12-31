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
	The texts which a terminal strip plan writes in a fixed room: the
	cross-reference on each terminal and the name in the header. Too long
	for that room, they are broken and cut off, unless the user has them
	shrunk.
*/
#include "qetapptest.h"

#include "TerminalStrip/GraphicsItem/terminalstripdrawer.h"
#include "TerminalStrip/GraphicsItem/terminalstripitem.h"
#include "TerminalStrip/GraphicsItem/trueterminalstrip.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "autoNum/assignvariables.h"
#include "cable/cable.h"
#include "diagram.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "ui/configpage/generalconfigurationpage.h"
#include "utils/qetsettings.h"

#include <QCheckBox>
#include <QPaintEngine>
#include <QPainter>
#include <QSet>
#include <QStyleOptionGraphicsItem>

namespace
{
		//A painter which draws nothing and keeps the texts it is given
	struct Text {QString text; int pixels; QRectF place;};

	class Recorder : public QPaintEngine
	{
		public:
			Recorder() : QPaintEngine(QPaintEngine::AllFeatures) {}
			bool begin(QPaintDevice *) override {return true;}
			bool end() override {return true;}
			void updateState(const QPaintEngineState &) override {}
			void drawPixmap(const QRectF &, const QPixmap &, const QRectF &) override {}
			void drawPolygon(const QPointF *, int, PolygonDrawMode) override {}
			Type type() const override {return User;}
			void drawTextItem(const QPointF &at, const QTextItem &item) override
			{
				const QRectF box(at.x(), at.y() - item.ascent(), item.width(),
								 item.ascent() + item.descent());
				texts << Text{item.text(), item.font().pixelSize(),
							  painter()->transform().mapRect(box)};
			}
			QList<Text> texts;
	};

	class Recording : public QPaintDevice
	{
		public:
			QPaintEngine *paintEngine() const override {return &m_engine;}
			mutable Recorder m_engine;
		protected:
			int metric(PaintDeviceMetric metric) const override
			{
				switch (metric) {
					case PdmWidth: case PdmHeight: return 2000;
					case PdmDepth: return 32;
					case PdmDevicePixelRatio: return 1;
					case PdmDpiX: case PdmDpiY:
					case PdmPhysicalDpiX: case PdmPhysicalDpiY: return 96;
					default: return QPaintDevice::metric(metric);
				}
			}
	};
}

class tst_stripplantexts : public QObject
{
	Q_OBJECT

	QETProject *m_project = nullptr;

private slots:
	void init();
	void cleanup();

	void referencesOnOneLine_data();
	void referencesOnOneLine();
	void referencesOfNarrowTerminals();
	void aReferenceTooLongForAnySize();
	void oneTooLongLeavesTheOthers();
	void aTerminalWithoutReferenceDoesNotCount();
	void headerFitsItsBox_data();
	void headerFitsItsBox();
	void headerFitsItsBoxIsKept();
	void detailsOfACable();
	void detailsOfACableOnThePlan_data();
	void detailsOfACableOnThePlan();
};

void tst_stripplantexts::init()
{
	const QString fixture = QFINDTESTDATA("fixtures/every_feature.qet");
	QVERIFY(!fixture.isEmpty());
	m_project = new QETProject(fixture);
	QCOMPARE(m_project->state(), QETProject::Ok);
}

void tst_stripplantexts::cleanup()
{
	delete m_project;
	m_project = nullptr;
}

void tst_stripplantexts::referencesOnOneLine_data()
{
	QTest::addColumn<QString>("folio");
	QTest::addColumn<bool>("fits");
	QTest::newRow("short") << "4" << true;
	QTest::newRow("long") << "178 of 178" << false;
}

	//The reference of a terminal, "178 of 178-C8": broken over lines until
	//the user wants it on one, then as large as the room along the terminal
void tst_stripplantexts::referencesOnOneLine()
{
	QFETCH(QString, folio);
	QFETCH(bool, fits);
	QVERIFY(!QetSettings::stripReferencesOnOneLine());
	for (Diagram *diagram : m_project->diagrams()) {
		diagram->border_and_titleblock.setFolio(folio);
		diagram->border_and_titleblock.setFolioData(1, 1);
	}
	TerminalStrip *strip = m_project->terminalStrip().first();
	const TerminalStripLayoutPattern pattern;
	auto *item = new TerminalStripItem(strip);
	m_project->diagrams().first()->addItem(item);
	QStringList references;
	for (const auto &real : strip->realTerminals())
		references << autonum::AssignVariables::genericXref(real->element());
	QVERIFY(references.first().startsWith(folio));

	const auto draw = [item](Recording &device) {
		QPainter painter(&device);
		QStyleOptionGraphicsItem option;
		item->paint(&painter, &option, nullptr);
	};
	const auto written = [&references](const Recording &device) {
		QList<Text> list;
		for (const auto &text : device.m_engine.texts)
			if (references.contains(text.text.trimmed())) list << text;
		return list;
	};
	Recording off, on;
	draw(off);
	QetSettings::setStripReferencesOnOneLine(true);
	draw(on);
	QetSettings::setStripReferencesOnOneLine(false);

	QCOMPARE(written(off).size(), fits ? references.size() : 0);
	QCOMPARE(written(on).size(), references.size());
	for (const auto &text : written(on)) {
		QCOMPARE(text.pixels, written(on).first().pixels);
		QVERIFY(text.place.height() <= pattern.m_xref_text_height + 0.1);
		QVERIFY(text.place.width() <= pattern.m_terminal_rect.first().width());
	}
		//A short one is written as before
	if (fits) {
		for (int i = 0 ; i < references.size() ; ++i)
			QCOMPARE(written(on).at(i).place, written(off).at(i).place);
	}

	for (const bool wanted : {true, false}) {
		GeneralConfigurationPage page;
		auto *box = page.findChild<QCheckBox *>(
			QStringLiteral("m_strip_references_one_line"));
		QVERIFY(box);
		QCOMPARE(box->isChecked(), !wanted);
		box->setChecked(wanted);
		page.applyConf();
		QCOMPARE(QetSettings::stripReferencesOnOneLine(), wanted);
	}
}

	//One size for all of them, the narrowest terminal included
void tst_stripplantexts::referencesOfNarrowTerminals()
{
	TerminalStrip *strip = m_project->terminalStrip().first();
	const auto terminals = strip->realTerminals();
	QVERIFY(terminals.size() > 1);
	Element *element = terminals.first()->element();
	QVERIFY(element);
	DiagramContext infos = element->elementInformations();
	infos.addValue(RealTerminal::widthInfoKey(), QStringLiteral("2.5"));
	element->setElementInformations(infos);
	QVERIFY(terminals.first()->widthMm() > 0);
	QStringList references;
	for (const auto &real : terminals)
		references << autonum::AssignVariables::genericXref(real->element());

	auto *item = new TerminalStripItem(strip);
	m_project->diagrams().first()->addItem(item);
	QetSettings::setStripReferencesOnOneLine(true);
	Recording device;
	{
		QPainter painter(&device);
		QStyleOptionGraphicsItem option;
		item->paint(&painter, &option, nullptr);
	}
	QetSettings::setStripReferencesOnOneLine(false);
	QSet<int> sizes;
	int written = 0;
	for (const auto &text : device.m_engine.texts) {
		if (!references.contains(text.text.trimmed())) continue;
		sizes << text.pixels;
		++written;
	}
	QCOMPARE(written, references.size());
	QCOMPARE(sizes.size(), 1);
}

	//Longer than the room in the smallest size: broken, not cut off
void tst_stripplantexts::aReferenceTooLongForAnySize()
{
	const QString folio = QStringList(12, QStringLiteral("building")).join(' ');
	for (Diagram *diagram : m_project->diagrams()) {
		diagram->border_and_titleblock.setFolio(folio);
		diagram->border_and_titleblock.setFolioData(1, 1);
	}
	auto *item = new TerminalStripItem(m_project->terminalStrip().first());
	m_project->diagrams().first()->addItem(item);
	QetSettings::setStripReferencesOnOneLine(true);
	Recording device;
	{
		QPainter painter(&device);
		QStyleOptionGraphicsItem option;
		item->paint(&painter, &option, nullptr);
	}
	QetSettings::setStripReferencesOnOneLine(false);
	const TerminalStripLayoutPattern pattern;
	int lines = 0;
	for (const auto &text : device.m_engine.texts) {
		if (!text.text.contains(QLatin1String("building"))) continue;
		++lines;
		QVERIFY(text.place.height() <= pattern.m_xref_text_height + 0.1);
	}
	QVERIFY(lines > m_project->terminalStrip().first()->realTerminals().size());
}

	//One reference too long for any size is written as without the option;
	//the others keep their size
void tst_stripplantexts::oneTooLongLeavesTheOthers()
{
	TerminalStrip *strip = m_project->terminalStrip().first();
	Diagram *far_away = m_project->addNewDiagram();
	Element *moved = strip->realTerminals().first()->element();
	QVERIFY(moved);
	moved->diagram()->removeItem(moved);
	far_away->addItem(moved);
		//Its terminal is a narrow one
	DiagramContext infos = moved->elementInformations();
	infos.addValue(RealTerminal::widthInfoKey(), QStringLiteral("2.5"));
	moved->setElementInformations(infos);
	for (Diagram *diagram : m_project->diagrams()) {
		diagram->border_and_titleblock.setFolio(diagram == far_away
			? QStringList(12, QStringLiteral("building")).join(' ')
			: QStringLiteral("4"));
		diagram->border_and_titleblock.setFolioData(1, 1);
	}
	auto *item = new TerminalStripItem(strip);
	m_project->diagrams().first()->addItem(item);
	QList<QList<QPair<int, QString>>> drawn;
	for (const bool one_line : {false, true}) {
		QetSettings::setStripReferencesOnOneLine(one_line);
		Recording device;
		QPainter painter(&device);
		QStyleOptionGraphicsItem option;
		item->paint(&painter, &option, nullptr);
		painter.end();
		drawn << QList<QPair<int, QString>>();
		for (const auto &text : device.m_engine.texts)
			drawn.last() << qMakePair(text.pixels, text.text);
	}
	QetSettings::setStripReferencesOnOneLine(false);
	const auto has = [](const QList<QPair<int, QString>> &texts, const QString &part) {
		return std::any_of(texts.begin(), texts.end(), [&part](const auto &text) {
			return text.second.contains(part);
		});
	};
	QVERIFY(has(drawn.first(), QStringLiteral("building")));
	QVERIFY(has(drawn.first(), QStringLiteral("4-")));
	QCOMPARE(drawn.last(), drawn.first());
}

	//A narrow terminal on which no reference is written
void tst_stripplantexts::aTerminalWithoutReferenceDoesNotCount()
{
	TerminalStrip *strip = m_project->terminalStrip().first();
	ElementData data;
	data.m_informations.addValue(RealTerminal::widthInfoKey(),
								 QStringLiteral("2.5"));
	auto spare = RealTerminal::createSpare(data);
	QVERIFY(strip->addTerminal(spare));
	QVERIFY(spare->widthMm() > 0);
	auto *item = new TerminalStripItem(strip);
	m_project->diagrams().first()->addItem(item);
	QList<QList<int>> sizes;
	for (const bool one_line : {false, true}) {
		QetSettings::setStripReferencesOnOneLine(one_line);
		Recording device;
		QPainter painter(&device);
		QStyleOptionGraphicsItem option;
		item->paint(&painter, &option, nullptr);
		painter.end();
		sizes << QList<int>();
		for (const auto &text : device.m_engine.texts) sizes.last() << text.pixels;
	}
	QetSettings::setStripReferencesOnOneLine(false);
	QCOMPARE(sizes.last(), sizes.first());
}

void tst_stripplantexts::headerFitsItsBox_data()
{
	QTest::addColumn<QString>("installation");
	QTest::addColumn<Qt::Orientation>("orientation");
	QTest::addColumn<bool>("shrinks");
	QTest::newRow("short") << "A1" << Qt::Horizontal << false;
	QTest::newRow("long word") << "WORKSHOP" << Qt::Horizontal << true;
	QTest::newRow("many words")
		<< "one two three four five six seven eight nine ten"
		<< Qt::Horizontal << true;
		//As the header of a connector
	QTest::newRow("line breaks")
		<< "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\n15"
		<< Qt::Horizontal << true;
	QTest::newRow("many lines")
		<< QStringList(30, QStringLiteral("station")).join(' ')
		<< Qt::Horizontal << true;
	QTest::newRow("along the box") << "WORKSHOP" << Qt::Vertical << false;
}

	//The header of a plan: a word wider than its box is cut off until
	//the user wants it shrunk; what fits is written as before
void tst_stripplantexts::headerFitsItsBox()
{
	QFETCH(QString, installation);
	QFETCH(Qt::Orientation, orientation);
	QFETCH(bool, shrinks);
	QVERIFY(!QetSettings::stripHeaderFitsItsBox());
	TerminalStrip *strip = m_project->terminalStrip().first();
	strip->setInstallation(installation);
	strip->setLocation(QStringLiteral("L1"));
	auto pattern = QSharedPointer<TerminalStripLayoutPattern>::create();
	pattern->m_header_text_orientation = orientation;
	const QRectF box = pattern->m_header_rect;
	TerminalStripDrawer::TerminalStripDrawer drawer(
		QSharedPointer<TerminalStripDrawer::TrueTerminalStrip>::create(strip),
		pattern);

		//What is written in the box, which is left of the terminals
	const auto written = [&]() {
		Recording device;
		QPainter painter(&device);
		drawer.paint(&painter);
		painter.end();
		QList<Text> list;
		for (const auto &text : device.m_engine.texts)
			if (text.place.center().x() < box.right()
				&& text.place.center().y() > box.top()) list << text;
		return list;
	};
		//Every word of it, and none over the edge of the box
	const QString header = QString(installation).replace('\n', ' ')
						   + " L1 " + strip->name();
	const auto whole = [&](const QList<Text> &list) {
		QStringList lines;
		for (const auto &text : list) {
			lines << text.text.trimmed();
			if (!box.adjusted(-0.5, -0.5, 0.5, 0.5).contains(text.place))
				return false;
		}
		return lines.join(' ') == header;
	};
	const auto off = written();
	QetSettings::setStripHeaderFitsItsBox(true);
	const auto on = written();
	QetSettings::setStripHeaderFitsItsBox(false);

	QVERIFY(!off.isEmpty() && !on.isEmpty());
	QCOMPARE(whole(off), !shrinks);
	QVERIFY(whole(on));
	if (shrinks) {
		QVERIFY(on.first().pixels < off.first().pixels);
	} else {
		QCOMPARE(on.size(), off.size());
		for (int i = 0 ; i < on.size() ; ++i)
			QCOMPARE(on.at(i).place, off.at(i).place);
	}
}

void tst_stripplantexts::headerFitsItsBoxIsKept()
{
	for (const bool wanted : {true, false}) {
		GeneralConfigurationPage page;
		auto *tick = page.findChild<QCheckBox *>(
			QStringLiteral("m_strip_header_fits"));
		QVERIFY(tick);
		QCOMPARE(tick->isChecked(), !wanted);
		tick->setChecked(wanted);
		page.applyConf();
		QCOMPARE(QetSettings::stripHeaderFitsItsBox(), wanted);
	}
}

	//Only what the cable has a value for, and a type which is the part
	//number once
void tst_stripplantexts::detailsOfACable()
{
	Cable cable;
	QVERIFY(cable.details().isEmpty());
	cable.setType(QStringLiteral("TPS 3C+E 1.5"));
	cable.setManufacturerReference(QStringLiteral("TPS 3C+E 1.5"));
	QCOMPARE(cable.details(), QStringList{QStringLiteral("TPS 3C+E 1.5")});
	cable.setManufacturerReference(QStringLiteral("4711"));
	cable.setLength(QStringLiteral("12 m"));
	cable.setCoreCount(4);
	cable.setCoreColors({QStringLiteral("RD"), QStringLiteral("WH")});
	CableCore core;
	core.core = 0;
	core.conductor = QUuid::createUuid();
	cable.setCore(core);
	QCOMPARE(cable.details(), (QStringList{
		QStringLiteral("TPS 3C+E 1.5"), QStringLiteral("4711"),
		QStringLiteral("Length: 12 m"),
		QStringLiteral("Free cores: WH, 3, 4")}));
	cable.setCoreCount(49);
	QCOMPARE(cable.details().last(), QStringLiteral("48 of 49 cores free"));
}

void tst_stripplantexts::detailsOfACableOnThePlan_data()
{
	using Style = TerminalStripLayoutPattern::DrawStyle;
	QTest::addColumn<int>("style");
	QTest::newRow("schematic") << int(Style::Schematic);
	QTest::newRow("realistic") << int(Style::RealisticScrew);
}

	//The details are under the plan, once for the cable, broken between
	//the words and inside the room the plan takes, whatever its style
void tst_stripplantexts::detailsOfACableOnThePlan()
{
	QFETCH(int, style);
	auto *strip = m_project->terminalStrip().first();
	const auto terminal = [&](const QString &uuid) {
		for (const auto &real : strip->realTerminals()) {
			if (real && real->element()
				&& real->element()->uuid() == QUuid(uuid)) {
				return real->element();
			}
		}
		return static_cast<Element *>(nullptr);
	};
	Element *a = terminal("{891b70f2-2822-41c3-9f94-28efb448b5c4}");
	Element *b = terminal("{4861e268-d344-413e-a86f-034ea5ada16c}");
	Element *coil = nullptr;
	for (Diagram *diagram : m_project->diagrams()) {
		for (Element *element : diagram->elements()) {
			if (element->uuid()
				== QUuid("{844f41db-a9b6-4abe-a6bf-a99debe64791}")) {
				coil = element;
			}
		}
	}
	QVERIFY(a && b && coil);
	auto *cable = m_project->newCable();
	cable->setDesignation(QStringLiteral("W1"));
	cable->setCoreCount(3);
	cable->setType(QStringLiteral("CONTROL, 6C+E, 0.6/1kV, PVC/PVC 1.5mm2, "
								  "for use in the ground and in the air"));
	cable->setLength(QStringLiteral("12 m"));
	int slot = 0;
	for (Element *element : {a, b}) {
		auto *wire = new Conductor(element->terminals().first(),
								   coil->terminals().at(slot));
		coil->diagram()->addItem(wire);
		CableCore core;
		core.core = slot;
		core.conductor = wire->uuid();
		cable->setCore(core);
		wire->setCableReference(QStringLiteral("W1"), cable->uuid(), slot++);
	}

	TerminalStripDrawer::TerminalStripDrawer drawer(
		QSharedPointer<TerminalStripDrawer::TrueTerminalStrip>::create(strip),
		QSharedPointer<TerminalStripLayoutPattern>::create());
	drawer.setDrawStyle(TerminalStripLayoutPattern::DrawStyle(style));
	const auto written = [&]() {
		Recording device;
		QPainter painter(&device);
		drawer.paint(&painter);
		painter.end();
		return device.m_engine.texts;
	};
	const auto all = [](const QList<Text> &texts) {
		QStringList words;
		for (const auto &text : texts) {
			words << text.text.trimmed();
		}
		return words.join(' ');
	};
	const QString wanted[]{cable->type(), QStringLiteral("Length: 12 m"),
						   QStringLiteral("Free cores: 3")};
	QVERIFY(!QetSettings::stripCableDetailsShown());
	const auto off = written();
	const QRectF room_off = drawer.boundingRect();
	QetSettings::setStripCableDetailsShown(true);
	const auto on = written();
	const QRectF room_on = drawer.boundingRect();
	QetSettings::setStripCableDetailsShown(false);

	for (const QString &text : wanted) {
		QCOMPARE(all(off).count(text), 0);
		QCOMPARE(all(on).count(text), 1);
	}
	QVERIFY(on.size() > off.size() + 1);
	for (int i = off.size(); i < on.size(); ++i) {
		QVERIFY(room_on.adjusted(-0.5, -0.5, 0.5, 0.5).contains(on.at(i).place));
		QVERIFY(on.at(i).place.top() > room_off.top());
	}
}

QET_APP_TEST_MAIN(tst_stripplantexts)

#include "tst_stripplantexts.moc"
