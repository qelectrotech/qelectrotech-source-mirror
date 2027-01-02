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
#include "ElementsCollection/xmlelementcollection.h"
#include "diagramtoolbarsettings.h"
#include "factory/elementfactory.h"
#include "properties/potentialtypes.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "ui/potentialtypetoolbutton.h"
#include "utils/conductorcreator.h"

#include <QGraphicsSceneMouseEvent>
#include <QMenu>
#include <QTranslator>
#include <QtTest>

/// A language where "None" is one character, as in Chinese
class ShortNone : public QTranslator
{
	public:
		bool isEmpty() const override {return false;}
		QString translate(const char *, const char *source, const char *,
			int) const override
		{
			return qstrcmp(source, "None") ? QString() : QStringLiteral("-");
		}
};

/**
	The potential type chosen on the toolbar is given to the wires drawn
	from then on, in a project whose conductors choose their own type.
	With none chosen, which is how QElectroTech starts, a wire is drawn as
	before.
*/
class tst_nextpotentialtype : public QObject
{
	Q_OBJECT

	QETProject *m_project = nullptr;
	Diagram *m_diagram = nullptr;
		/// Each pair of symbols is placed on a row of its own
	qreal m_row = 0;

	static PotentialTypes types(PotentialTypes::Mode mode, bool cores)
	{
		PotentialTypes types;
		types.setMode(mode);
		types.setShowCores(cores);
		PotentialType supply;
		supply.name = QStringLiteral("24V");
		supply.color = QColor(255, 0, 0);
		supply.wire_color = QStringLiteral("RD");
		supply.wire_section = QStringLiteral("0.5");
		supply.conductor_type = QStringLiteral("H05V-K");
		PotentialType neutral;
		neutral.name = QStringLiteral("N");
		neutral.color = QColor(0, 0, 255);
		types.setTypes({supply, neutral});
		return types;
	}

		/// The one terminal of a new symbol
	Terminal *terminal(const QPointF &pos)
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/end.elmt"),
				m_project),
			nullptr, &state);
		if (state || !element) {
			return nullptr;
		}
		m_diagram->addItem(element);
		element->setPos(pos);
		return element->terminals().value(0);
	}

		/// Press on @p from and release over @p to, as the user does
	void drag(Terminal *from, Terminal *to)
	{
		QGraphicsSceneMouseEvent press(QEvent::GraphicsSceneMousePress);
		press.setButton(Qt::LeftButton);
		press.setButtons(Qt::LeftButton);
		press.setScenePos(from->dockConductor());
		m_diagram->sendEvent(from, &press);

		QGraphicsSceneMouseEvent release(QEvent::GraphicsSceneMouseRelease);
		release.setButton(Qt::LeftButton);
		release.setScenePos(to->dockConductor());
		m_diagram->sendEvent(from, &release);
	}

		/// A wire drawn by hand between two new symbols
	Conductor *drawWire()
	{
		m_row += 60;
		Terminal *from = terminal({100, m_row});
		Terminal *to = terminal({300, m_row});
		if (!from || !to) {
			return nullptr;
		}
		drag(from, to);
		return from->conductors().value(0);
	}

private slots:
	void initTestCase()
	{
		m_diagram = QetAppTest::diagram();
		QVERIFY(m_diagram);
		m_project = m_diagram->project();
		QDomDocument definition;
		QVERIFY(definition.setContent(QStringLiteral(
			R"(<definition type="element" link_type="simple" width="20" height="20" hotspot_x="10" hotspot_y="10">
<names><name lang="en">End</name></names>
<description><line x1="0" y1="0" x2="0" y2="5"/>
<terminal x="0" y="0" orientation="n" uuid="{0b6f3f0e-4a55-4a4e-9d2f-5f6f0c2c9a11}"/>
</description></definition>)")));
		QVERIFY(m_project->embeddedElementCollection()->addElementDefinition(
			QStringLiteral("import"), QStringLiteral("end"),
			definition.documentElement()));
	}

	void init()
	{
		m_project->setPotentialTypes(
			types(PotentialTypes::Mode::PerWire, true));
		m_project->setNextPotentialType(QString());
	}

		/// Nothing chosen: the wire has the properties of the folio
	void noneByDefault()
	{
		QETProject fresh;
		QVERIFY(fresh.nextPotentialType().isEmpty());

		Conductor *wire = drawWire();
		QVERIFY(wire);
		const ConductorProperties before =
			m_diagram->defaultConductorProperties;
		QCOMPARE(wire->properties().m_potential_type, before.m_potential_type);
		QCOMPARE(wire->properties().m_wire_color, before.m_wire_color);
		QCOMPARE(wire->properties().m_wire_section, before.m_wire_section);
		QCOMPARE(wire->properties().m_conductor_type, before.m_conductor_type);
	}

		/// A wire drawn by hand has the type with its definition; the
		/// wires already there, selected or not, stay as they were
	void drawnWireTakesTheType()
	{
		Conductor *older = drawWire();
		QVERIFY(older);
		older->setSelected(true);
		const ConductorProperties before = older->properties();

		m_project->setNextPotentialType(QStringLiteral("24V"));
		Conductor *wire = drawWire();
		QVERIFY(wire);
		QCOMPARE(wire->properties().m_potential_type, QStringLiteral("24V"));
		QCOMPARE(wire->properties().m_wire_color, QStringLiteral("RD"));
		QCOMPARE(wire->properties().m_wire_section, QStringLiteral("0.5"));
		QCOMPARE(wire->properties().m_conductor_type, QStringLiteral("H05V-K"));
		QVERIFY(older->properties() == before);

			//One step: undone and done again with its type
		m_diagram->undoStack().undo();
		QVERIFY(!m_diagram->conductors().contains(wire));
		m_diagram->undoStack().redo();
		QVERIFY(m_diagram->conductors().contains(wire));
		QCOMPARE(wire->properties().m_potential_type, QStringLiteral("24V"));
	}

		/// Without the definitions of the project the wire has the type
		/// alone
	void onlyTheTypeWithoutDefinitions()
	{
		m_project->setPotentialTypes(
			types(PotentialTypes::Mode::PerWire, false));
		m_project->setNextPotentialType(QStringLiteral("24V"));
		Conductor *wire = drawWire();
		QVERIFY(wire);
		QCOMPARE(wire->properties().m_potential_type, QStringLiteral("24V"));
		QCOMPARE(wire->properties().m_wire_section,
			m_diagram->defaultConductorProperties.m_wire_section);
	}

		/// A wire joining a potential takes what that potential has
	void joinedPotentialWins()
	{
		m_project->setNextPotentialType(QStringLiteral("24V"));
		Conductor *wire = drawWire();
		QVERIFY(wire);
		m_project->setNextPotentialType(QStringLiteral("N"));
		Terminal *third = terminal({500, m_row});
		QVERIFY(third);
		drag(wire->terminal2, third);
		QCOMPARE(third->conductors().size(), 1);
		QCOMPARE(third->conductors().first()->properties().m_potential_type,
			QStringLiteral("24V"));
	}

		/// Wires drawn with the selection of several terminals
	void wiresOfSeveralTerminals()
	{
		m_project->setNextPotentialType(QStringLiteral("24V"));
		m_row += 60;
		Terminal *from = terminal({100, m_row});
		Terminal *to = terminal({300, m_row});
		QVERIFY(from && to);
		ConductorCreator creator(m_diagram, {from, to});
		QCOMPARE(from->conductors().size(), 1);
		const ConductorProperties made =
			from->conductors().first()->properties();
		QCOMPARE(made.m_potential_type, QStringLiteral("24V"));
		QCOMPARE(made.m_wire_section, QStringLiteral("0.5"));
	}

		/// No type is given in the other modes, nor one the project does
		/// not list any more; and choosing one is no change to save
	void onlyWhereAConductorChooses()
	{
		m_project->undoStack()->setClean();
		m_project->setModified(false);
		QVERIFY(!m_project->projectWasModified());
		m_project->setNextPotentialType(QStringLiteral("24V"));
		QVERIFY(!m_project->projectWasModified());
		QCOMPARE(m_project->nextPotentialType(), QStringLiteral("24V"));

		for (const auto mode : {PotentialTypes::Mode::Off,
				PotentialTypes::Mode::AtSource}) {
			m_project->setPotentialTypes(types(mode, true));
			QVERIFY(m_project->nextPotentialType().isEmpty());
			Conductor *wire = drawWire();
			QVERIFY(wire);
			QVERIFY(wire->properties().m_potential_type.isEmpty());
		}

		PotentialTypes shorter = types(PotentialTypes::Mode::PerWire, true);
		shorter.setTypes({shorter.types().last()});
		m_project->setPotentialTypes(shorter);
		QVERIFY(m_project->nextPotentialType().isEmpty());
	}

		/// The button lists the types of the project and follows its mode
	void button()
	{
		PotentialTypeToolButton button(QetAppTest::editor());
		QVERIFY(button.isEnabled());
		emit button.menu()->aboutToShow();
		QList<QAction *> choices = button.menu()->actions();
		QCOMPARE(choices.size(), 3);
		QVERIFY(choices.at(0)->isChecked());
		QCOMPARE(choices.at(1)->text(), QStringLiteral("24V"));
		choices.at(1)->trigger();
		QCOMPARE(m_project->nextPotentialType(), QStringLiteral("24V"));
		QCOMPARE(button.text(), QStringLiteral("24V"));

		emit button.menu()->aboutToShow();
		choices = button.menu()->actions();
		QVERIFY(choices.at(1)->isChecked());
		choices.at(0)->trigger();
		QVERIFY(m_project->nextPotentialType().isEmpty());

			//Changed in the project properties: no need to change folio
		m_project->setPotentialTypes(types(PotentialTypes::Mode::Off, true));
		QVERIFY(!button.isEnabled());
		m_project->setPotentialTypes(
			types(PotentialTypes::Mode::PerWire, true));
		QVERIFY(button.isEnabled());

		const QStringList ids =
			DiagramToolbarSettings::defaultIds(QStringLiteral("diagram"));
		QCOMPARE(ids.indexOf(QStringLiteral("widget:potential_type")),
			ids.indexOf(QStringLiteral("widget:conductor_color")) + 1);
	}

		/// A long name takes no more room, and stands whole in the tooltip
	void oneWidthWhateverTheName()
	{
		PotentialTypeToolButton button(QetAppTest::editor());
		const int width = button.width();
		QCOMPARE(button.minimumWidth(), button.maximumWidth());

		const QString name =
			QStringLiteral("Supply of the doors of the cabin");
		PotentialTypes longer = types(PotentialTypes::Mode::PerWire, true);
		QList<PotentialType> list = longer.types();
		list.first().name = name;
		longer.setTypes(list);
		m_project->setPotentialTypes(longer);
		m_project->setNextPotentialType(name);
		button.updateState();
		QCOMPARE(button.minimumWidth(), width);
		QCOMPARE(button.maximumWidth(), width);
		QVERIFY(button.shownText() != name);
		for (const QString &text : {name, QStringLiteral("RD"),
				QStringLiteral("0.5"), QStringLiteral("H05V-K")}) {
			QVERIFY2(button.toolTip().contains(text), qPrintable(text));
		}

			//Without the three columns the conductor gets the type alone
		longer.setShowCores(false);
		m_project->setPotentialTypes(longer);
		QVERIFY(button.toolTip().contains(name));
		QVERIFY(!button.toolTip().contains(QStringLiteral("H05V-K")));
	}

		/// A voltage and its AC or DC are read on the button itself, in a
		/// language with a short word for "None" too
	void voltagesAreNotCut()
	{
		PotentialTypeToolButton button(QetAppTest::editor());
		const int width = button.width();
		ShortNone translator;
		const auto check = [&]() {
			for (const char *name : {"24V DC", "24V AC", "230V", "230V AC",
					"400V AC"}) {
				PotentialTypes project_types =
					types(PotentialTypes::Mode::PerWire, true);
				QList<PotentialType> list = project_types.types();
				list.first().name = QLatin1String(name);
				project_types.setTypes(list);
				m_project->setPotentialTypes(project_types);
				m_project->setNextPotentialType(QLatin1String(name));
				button.updateState();
				QCOMPARE(button.shownText(), QLatin1String(name));
				QCOMPARE(button.width(), width);
			}
		};
		check();
		QCoreApplication::installTranslator(&translator);
		check();
		m_project->setNextPotentialType(QString());
		button.updateState();
		QCOMPARE(button.shownText(), QStringLiteral("-"));
		QCOMPARE(button.width(), width);
		QCoreApplication::removeTranslator(&translator);
	}

		/// The line under the name has the colour of the type
	void lineOfTheColour()
	{
		PotentialTypeToolButton button(QetAppTest::editor());
		QVERIFY(button.minimumHeight() > button.iconSize().height());
		button.resize(button.minimumSize());
		const auto line = [&button]() {
			const QImage image = button.grab().toImage();
			return image.pixelColor(image.width() / 2, image.height()
				- qRound(4 * image.devicePixelRatio()));
		};
		m_project->setPotentialTypes(types(PotentialTypes::Mode::PerWire, true));
		m_project->setNextPotentialType(QStringLiteral("N"));
		button.updateState();
		button.setEnabled(true);
		QCOMPARE(line(), QColor(0, 0, 255));

		m_project->setNextPotentialType(QString());
		button.updateState();
		QVERIFY(line() != QColor(0, 0, 255));
	}
};

QET_APP_TEST_MAIN(tst_nextpotentialtype)
#include "tst_nextpotentialtype.moc"
