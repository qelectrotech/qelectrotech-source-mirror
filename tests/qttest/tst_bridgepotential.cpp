// SPDX-License-Identifier: GPL-2.0-or-later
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
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/terminalstripbridge.h"
#include "TerminalStrip/terminalstriplabels.h"
#include "TerminalStrip/ui/terminalstripeditor.h"
#include "duplicatelabels.h"
#include "qetgraphicsitem/terminalelement.h"
#include "TerminalStrip/UndoCommand/addterminaltostripcommand.h"
#include "TerminalStrip/UndoCommand/addterminalstripcommand.h"
#include "TerminalStrip/UndoCommand/bridgeterminalscommand.h"
#include "TerminalStrip/UndoCommand/jointerminalscommand.h"
#include "bridge/bridgemanager.h"
#include "bridge/bridgecreatedialog.h"
#include "bridge/bridge.h"
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "diagramcontext.h"
#include "conductorautonumerotation.h"
#include "conductorproperties.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/conductortextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "qetresult.h"

#include <QApplication>
#include <QColor>
#include <QDialog>
#include <QDomDocument>
#include <QGraphicsSceneMouseEvent>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSharedPointer>
#include <QTimer>
#include <QUndoStack>
#include <QTemporaryDir>

/**
	Project → Bridges join the circuit (#2048): with the box ticked, the
	terminals a bridge joins are one potential, in the drawing
	(Conductor::relatedPotentialConductors()) and in the project database
	(projectDataBase::potentialGroups()) alike; with it off, a bridge joins
	nothing, as before.

	fixtures/bridge_tracks.qet holds the strip X1 with four terminal
	blocks; the last two (a1111111…, a2222222…) carry no wire and no
	bridge. Each test wires them, one wire each, to two different pins of
	the power contactor -- a symbol that passes no potential -- so the
	only thing that could join the two wires is a bridge.
*/
class tst_bridgepotential : public QObject
{
	Q_OBJECT

	struct Fixture
	{
		QSharedPointer<RealTerminal> first, second;
		Conductor *first_wire = nullptr, *second_wire = nullptr;
		Diagram *folio = nullptr;
	};

	static Element *elementOf(QETProject &project, const QString &uuid_start)
	{
		for (Diagram *diagram : project.diagrams())
			for (Element *element : diagram->elements())
				if (element->uuid().toString().startsWith(uuid_start))
					return element;
		return nullptr;
	}

		//Wire the two free terminals of X1 to two pins of the contactor
	static Fixture wire(QETProject &project)
	{
		Fixture f;
		TerminalStrip *strip = project.terminalStrip().value(0);
		Element *contactor = elementOf(project, QStringLiteral("{6b7684d2"));
			//Two pins of the contactor no wire of the fixture uses: a wire
			//already there would bring its own potential and number
		QList<Terminal *> free_pins;
		if (contactor)
			for (Terminal *pin : contactor->terminals())
				if (pin->conductors().isEmpty()) free_pins << pin;
		if (!strip || free_pins.size() < 2) return f;
		for (const auto &real : strip->realTerminals()) {
			if (!real || !real->element()) continue;
			const QString uuid = real->element()->uuid().toString();
			if (uuid.startsWith(QStringLiteral("{a1111111"))) f.first = real;
			if (uuid.startsWith(QStringLiteral("{a2222222"))) f.second = real;
		}
		if (!f.first || !f.second) return f;
		f.folio = contactor->diagram();
		f.first_wire = new Conductor(f.first->element()->terminals().first(),
									 free_pins.at(0));
		f.second_wire = new Conductor(f.second->element()->terminals().first(),
									  free_pins.at(1));
		f.folio->addItem(f.first_wire);
		f.folio->addItem(f.second_wire);
		return f;
	}

		//Answer the next modal dialog, OK or Cancel, and say whether one
		//came at all: a dialog nobody answers would hang the test. The
		//flag it hands back is set to true when the test is over, and
		//the helper touches nothing after that -- one still running when
		//the next test starts would eat that test's dialog
	static QSharedPointer<bool> answerNextDialog(bool accept,
												 QSharedPointer<bool> asked,
												 int tries = 5)
	{
		auto stop = QSharedPointer<bool>::create(false);
		QTimer::singleShot(25, qApp, [accept, asked, stop, tries]() {
			if (*stop) {
				return;
			}
			auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
			if (!dialog) {
				if (tries > 0) answerNextDialog(accept, asked, tries - 1);
				return;
			}
			*asked = true;
			accept ? dialog->accept() : dialog->reject();
		});
		return stop;
	}

	static void showOneTextPerPotential(const Fixture &f)
	{
		for (Conductor *wire : {f.first_wire, f.second_wire}) {
			ConductorProperties properties = wire->properties();
			properties.text = QStringLiteral("101");
			properties.type = ConductorProperties::Multi;
			properties.m_show_text = true;
			wire->setProperties(properties);
		}
		f.folio->defaultConductorProperties.m_one_text_per_folio = true;
	}

		//The wire texts shown at the two terminals once the project is
		//saved and opened again: at once, an export waits for nothing
	static int shownAfterReopening(QETProject &project)
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("again.qet"));
		project.setFilePath(path);
		if (!project.write().isOk()) return -1;
		QETProject again(path);
		int visible = 0;
		for (const QString &uuid : {QStringLiteral("{a1111111"),
									QStringLiteral("{a2222222")}) {
			Element *symbol = elementOf(again, uuid);
			if (!symbol) return -1;
			for (Conductor *wire : symbol->terminals().first()->conductors())
				visible += wire->textItem()->isVisible();
		}
		return visible;
	}

		//Answers every number question while it lives, however slow the
		//machine is, and none after: no retry is left for the next one
	struct Answers
	{
		int asked = 0;
		bool accept = true;
		QTimer timer;
		explicit Answers(bool accept_ = true) : accept(accept_)
		{
			QObject::connect(&timer, &QTimer::timeout, &timer, [this] {
				if (auto *dialog = qobject_cast<QDialog *>(
							QApplication::activeModalWidget())) {
					++asked;
					accept ? dialog->accept() : dialog->reject();
				}
			});
			timer.start(20);
		}
	};

	static void number(Conductor *wire, const QString &text)
	{
		ConductorProperties properties = wire->properties();
		properties.text = text;
		wire->setProperties(properties);
	}

	static bool joinedInDrawing(const Fixture &f)
	{
		return f.first_wire->relatedPotentialConductors(true).contains(f.second_wire);
	}

	static bool joinedInDatabase(QETProject &project, const Fixture &f)
	{
		project.dataBase()->updateDB();
		const auto groups = project.dataBase()->potentialGroups();
		return groups.group_of.contains(f.first_wire->uuid())
			&& groups.group_of.value(f.first_wire->uuid())
				== groups.group_of.value(f.second_wire->uuid());
	}

		//A terminal of X1 in no bridge, which the first one can be joined
		//to; its bridges are taken away
	static QSharedPointer<RealTerminal> levelToJoin(QETProject &project,
													const Fixture &f)
	{
		TerminalStrip *strip = project.terminalStrip().first();
		for (const auto &real : strip->realTerminals()) {
			if (!real || !real->element() || real == f.first || real == f.second) {
				continue;
			}
			for (const auto &bridge : strip->bridgesOf(real)) {
				strip->unBridge(bridge->realTerminals());
			}
			if (strip->bridgesOf(real).isEmpty()
				&& strip->canJoinTerminals(real, {f.first})) {
				return real;
			}
		}
		return {};
	}

	/// The terminals of the two blocks as a bridge names them
	static QList<BridgeTerminal> landings(const Fixture &f)
	{
		QList<BridgeTerminal> list;
		for (const auto &real : {f.first, f.second}) {
			BridgeTerminal landing;
			landing.element = real->element()->uuid();
			landing.terminal =
					real->element()->terminals().first()->stableUuid().toString();
			list << landing;
		}
		return list;
	}

private slots:

	void offByDefault()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		QCOMPARE(project.state(), QETProject::Ok);
		QVERIFY(!project.bridgesJoinPotential());
	}

		//A terminal symbol joined to another as one more drawing of its
		//terminal (issue #2136) is in that terminal's bridges: bridging
		//the terminal it draws joins its wire too
	void aJoinedSymbolIsInTheBridgedPotential()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		TerminalStrip *strip = project.terminalStrip().first();
		const auto level = levelToJoin(project, f);
		QVERIFY2(level, "a terminal of X1 the first one can be joined to");
		QVERIFY(strip->joinTerminals(level, {f.first}));
		const int track = strip->availableBridgeTracks({level, f.second}).value(0);
		QVERIFY(track > 0);
		QUndoStack stack;
		stack.push(new CreateStripBridgeCommand(strip, {level, f.second}, track, Qt::red));
		QVERIFY(!strip->bridgesOf(level).isEmpty());

		QVERIFY2(!joinedInDrawing(f), "off: nothing joins them");
		project.setBridgesJoinPotential(true);
		QVERIFY2(joinedInDrawing(f), "on: the joined symbol's wire is in the bridged potential");
		QVERIFY2(f.second_wire->relatedPotentialConductors(true).contains(f.first_wire),
				 "from either side");
		QVERIFY2(joinedInDatabase(project, f), "and the database says the same");
	}


		//Joined symbols are one circuit when the project says so: in the
		//drawing and in the database, bridges ticked or not
	void joinedSymbolsAreOneCircuitOnlyWhenTicked()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		TerminalStrip *strip = project.terminalStrip().first();
		strip->unBridge({f.first, f.second});
		QVERIFY(strip->joinTerminals(f.first, {f.second}));
		QVERIFY(!project.joinedTerminalsOneCircuit());
		project.setBridgesJoinPotential(true);
		QVERIFY2(!joinedInDrawing(f), "bridges ticked: no bridge here");
		QVERIFY(!joinedInDatabase(project, f));
		project.setBridgesJoinPotential(false);

		project.setJoinedTerminalsOneCircuit(true);
		QVERIFY(joinedInDrawing(f));
		QVERIFY(f.second_wire->relatedPotentialConductors(true)
				.contains(f.first_wire));
		QVERIFY(joinedInDatabase(project, f));

			//Two symbols of one terminal, neither its own: both joined to
			//a third
		QVERIFY(strip->unjoinTerminals({f.second}));
		QVERIFY(!joinedInDrawing(f));
		QVERIFY(!joinedInDatabase(project, f));
		const auto level = levelToJoin(project, f);
		QVERIFY(level);
		QVERIFY(strip->joinTerminals(level, {f.first, f.second}));
		QVERIFY(joinedInDrawing(f));
		QVERIFY(joinedInDatabase(project, f));

			//Function separation keeps its sides, and so the circuits, apart
		DiagramContext info = f.second->element()->elementInformations();
		info.addValue(QStringLiteral("potential_isolating"), QStringLiteral("true"));
		f.second->element()->setElementInformations(info);
		QVERIFY(!joinedInDrawing(f));
		QVERIFY(!joinedInDatabase(project, f));
	}

		//Joining two wires with different numbers asks which one to keep
	void joiningAsksForTheNumber()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		number(f.first_wire, QStringLiteral("101"));
		number(f.second_wire, QStringLiteral("102"));
		const QList<Element *> symbols {f.first->element(), f.second->element()};
		for (const bool on : {false, true}) {
			project.setJoinedTerminalsOneCircuit(on);
			Answers answers;
			BridgeManager::JoinedNumber answer;
			QVERIFY(BridgeManager::chooseJoinedNumber(
						&project, symbols, &answer, nullptr,
						BridgeManager::Joint::OneTerminal));
			QCOMPARE(answers.asked, on ? 1 : 0);
			QCOMPARE(answer.isEmpty(), !on);
		}
	}

		//The first symbol of the block has no wire; the number of the one
		//joined to it already counts
	void joiningAsksWhenTheFirstSymbolHasNoWire()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		number(f.first_wire, QStringLiteral("101"));
		number(f.second_wire, QStringLiteral("102"));
		project.setJoinedTerminalsOneCircuit(true);
		const auto level = levelToJoin(project, f);
		QVERIFY(level);
		for (Terminal *pin : level->element()->terminals())
			for (Conductor *wire : pin->conductors()) {
				wire->diagram()->removeItem(wire);
				delete wire;
			}
		QVERIFY(project.terminalStrip().first()->joinTerminals(level, {f.first}));

		Answers answers;
		BridgeManager::JoinedNumber answer;
		QVERIFY(BridgeManager::chooseJoinedNumber(
					&project, {level->element(), f.second->element()},
					&answer, nullptr,
						BridgeManager::Joint::OneTerminal));
		QCOMPARE(answers.asked, 1);
		QVERIFY(answer.wires.contains(f.first_wire));
		QVERIFY(answer.wires.contains(f.second_wire));
	}

		//The terminal block manager joins two terminals whose circuits
		//meet: one number on all of it, in one undo step, and nothing at
		//all when the second question is cancelled
	void sameLabelJoinsMeetOnOneNumber()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		TerminalStrip *strip = project.terminalStrip().first();
		QVector<QSharedPointer<RealTerminal>> rest;
		for (const auto &real : strip->realTerminals()) {
			if (!real || !real->element()) continue;
			for (const auto &bridge : strip->bridgesOf(real))
				strip->unBridge(bridge->realTerminals());
			if (real != f.first && real != f.second) rest << real;
		}
		QVERIFY(rest.size() >= 2);
			//first and second: 101 and 102; the others: 102, over a wire
			//from second, and 103
		const auto lone = [](const QSharedPointer<RealTerminal> &real) {
			for (Terminal *pin : real->element()->terminals())
				for (Conductor *wire : pin->conductors()) {
					wire->diagram()->removeItem(wire);
					delete wire;
				}
			return real->element()->terminals().first();
		};
		Terminal *third = lone(rest.at(0)), *fourth = lone(rest.at(1));
		Terminal *far_end = f.second_wire->terminal1->parentElement()
						== f.second->element() ? f.second_wire->terminal2
											   : f.second_wire->terminal1;
		f.folio->removeItem(f.second_wire);
		delete f.second_wire;
		auto *second_wire = new Conductor(
					f.second->element()->terminals().first(), third);
		auto *last_wire = new Conductor(fourth, far_end);
		f.folio->addItem(second_wire);
		f.folio->addItem(last_wire);
		const QList<Conductor *> wires {f.first_wire, second_wire, last_wire};
		const QStringList before {QStringLiteral("101"), QStringLiteral("102"),
								  QStringLiteral("103")};
		for (int i = 0 ; i < 3 ; ++i) number(wires.at(i), before.at(i));
		const auto label = [](const QSharedPointer<RealTerminal> &real,
							  const QString &text) {
			DiagramContext info = real->element()->elementInformations();
			info.addValue(QStringLiteral("label"), text);
			info.addValue(QStringLiteral("formula"), text);
			real->element()->setElementInformations(info);
		};
		label(f.first, QStringLiteral("X1:91"));
		label(f.second, QStringLiteral("X1:91"));
		label(rest.at(0), QStringLiteral("X1:92"));
		label(rest.at(1), QStringLiteral("X1:92"));
		project.setJoinedTerminalsOneCircuit(true);
		QCOMPARE(strip->sameLabelJoins().size(), 2);
		const auto numbers = [&wires]() {
			QStringList list;
			for (const Conductor *wire : wires) list << wire->properties().text;
			return list;
		};

		TerminalStripEditor editor(&project);
		editor.setCurrentStrip(strip);
		QPushButton *button = nullptr;
		for (auto *found : editor.findChildren<QPushButton *>())
			if (found->text() == QStringLiteral("Join terminals with the same label..."))
				button = found;
		QVERIFY(button);

			//Yes to the list, then the first number offered; @p cancelled
			//says which number question is cancelled instead
		int questions = 0, cancelled = 2;
		QTimer answers;
		connect(&answers, &QTimer::timeout, &answers, [&questions, &cancelled]() {
			QWidget *modal = QApplication::activeModalWidget();
			if (auto *box = qobject_cast<QMessageBox *>(modal)) {
				box->button(QMessageBox::Yes)->click();
			} else if (auto *dialog = qobject_cast<QDialog *>(modal)) {
				++questions == cancelled ? dialog->reject() : dialog->accept();
			}
		});
		answers.start(20);
		const int steps = project.undoStack()->count();
		button->click();
			//The terminal cancelled is left out, the other joined: one step
		QCOMPARE(questions, 2);
		QCOMPARE(project.undoStack()->count(), steps + 1);
		QCOMPARE(strip->sameLabelJoins().size(), 1);
			//The middle wire is on both terminals: it took the number of
			//the one joined, the wire at the other end kept its own
		const QStringList partly = numbers();
		const bool first_joined = partly.at(0) == partly.at(1);
		QVERIFY(first_joined != (partly.at(1) == partly.at(2)));
		QCOMPARE(partly.at(first_joined ? 2 : 0),
				 before.at(first_joined ? 2 : 0));
		project.undoStack()->undo();
		QCOMPARE(numbers(), before);
		QCOMPARE(strip->sameLabelJoins().size(), 2);

		questions = 0;
		cancelled = 0;
		button->click();
		answers.stop();
		QCOMPARE(questions, 2);
		QCOMPARE(project.undoStack()->count(), steps + 1);
		QVERIFY(strip->sameLabelJoins().isEmpty());
		const QStringList after = numbers();
		QCOMPARE(after.count(after.first()), 3);
		QVERIFY(f.first_wire->relatedPotentialConductors(true)
				.contains(last_wire));

		project.undoStack()->undo();
		QCOMPARE(numbers(), before);
		QCOMPARE(strip->sameLabelJoins().size(), 2);
	}

	static void unwire(const QSharedPointer<RealTerminal> &real)
	{
		for (Terminal *pin : real->element()->terminals())
			for (Conductor *wire : pin->conductors()) {
				wire->diagram()->removeItem(wire);
				delete wire;
			}
	}

		//The first symbol of the block has function separation: it is kept
		//apart, the symbols joined to it are one circuit all the same
	void joiningAsksPastASeparatedFirstSymbol()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		number(f.first_wire, QStringLiteral("101"));
		number(f.second_wire, QStringLiteral("102"));
		project.setJoinedTerminalsOneCircuit(true);
		const auto level = levelToJoin(project, f);
		QVERIFY(level);
		DiagramContext info = level->element()->elementInformations();
		info.addValue(QStringLiteral("potential_isolating"), QStringLiteral("true"));
		level->element()->setElementInformations(info);
		QVERIFY(project.terminalStrip().first()->joinTerminals(level, {f.first}));

		Answers answers;
		BridgeManager::JoinedNumber answer;
		QVERIFY(BridgeManager::chooseJoinedNumber(
					&project, {level->element(), f.second->element()},
					&answer, nullptr,
						BridgeManager::Joint::OneTerminal));
		QCOMPARE(answers.asked, 1);
		QVERIFY(answer.wires.contains(f.first_wire));
		QVERIFY(answer.wires.contains(f.second_wire));
	}

		//Bridges join the circuit and the block is in one: the symbol
		//joined to it is on the bridge, whatever joined terminals are
	void joiningABridgedTerminalAsks()
	{
		for (const bool bridged : {false, true}) {
			QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
			const Fixture f = wire(project);
			QVERIFY(f.first_wire && f.second_wire);
			TerminalStrip *strip = project.terminalStrip().first();
			const auto level = levelToJoin(project, f);
			QVERIFY(level);
				//first and second bridged, or not; the wire of second goes
				//to the symbol about to be joined to first
			unwire(level);
			Terminal *far_end = f.second_wire->terminal1->parentElement()
							== f.second->element() ? f.second_wire->terminal2
												   : f.second_wire->terminal1;
			unwire(f.second);
			auto *wire = new Conductor(level->element()->terminals().first(), far_end);
			f.folio->addItem(wire);
			number(f.first_wire, QStringLiteral("101"));
			number(wire, QStringLiteral("102"));
			project.setBridgesJoinPotential(true);
			if (bridged) QVERIFY(strip->setBridge({f.first, f.second}));

			Answers answers;
			BridgeManager::JoinedNumber answer;
			QVERIFY(BridgeManager::chooseJoinedNumber(
						&project, {f.first->element(), level->element()},
						&answer, nullptr,
						BridgeManager::Joint::OneTerminal));
			QCOMPARE(answers.asked, bridged ? 1 : 0);
				//What was asked about is what the join does
			QVERIFY(strip->joinTerminals(f.first, {level}));
			QCOMPARE(f.first_wire->relatedPotentialConductors(true).contains(wire),
					 bridged);
		}
	}

		//A bridge drawn on the folio meets a joined symbol that has no
		//wire: the drawing and the database both go on over it
	void aBridgeAndAJoinMeetAtAnUnwiredSymbol()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		TerminalStrip *strip = project.terminalStrip().first();
		const auto middle = levelToJoin(project, f);
		QVERIFY(middle);
		unwire(middle);
		QVERIFY(strip->joinTerminals(f.first, {middle}));
		BridgePartData part;
		part.uuid = QUuid::createUuid();
		part.diagram = middle->element()->diagram()->uuid();
		Bridge *bridge = project.newBridge();
		bridge->addPart(part);
		BridgeTerminal a, b;
		a.element = middle->element()->uuid();
		a.terminal = middle->element()->terminals().first()->stableUuid().toString();
		b.element = f.second->element()->uuid();
		b.terminal = f.second->element()->terminals().first()->stableUuid().toString();
		bridge->setTerminals({a, b});

		project.setBridgesJoinPotential(true);
		QVERIFY(!joinedInDrawing(f));
		QVERIFY(!joinedInDatabase(project, f));
		project.setJoinedTerminalsOneCircuit(true);
		QVERIFY(joinedInDrawing(f));
		QVERIFY(joinedInDatabase(project, f));
	}

		//A terminal put in a strip joins the one with its label: the
		//number is asked for before the command is pushed, and a cancelled
		//question leaves the terminal in the strip, not joined
	void aTerminalAddedByLabelAsks()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		number(f.first_wire, QStringLiteral("101"));
		number(f.second_wire, QStringLiteral("102"));
		TerminalStrip *strip = project.terminalStrip().first();
		for (const auto &real : {f.first, f.second}) {
			DiagramContext info = real->element()->elementInformations();
			info.addValue(QStringLiteral("label"), QStringLiteral("X1:91"));
			info.addValue(QStringLiteral("formula"), QStringLiteral("X1:91"));
			real->element()->setElementInformations(info);
		}
		QVERIFY(strip->removeTerminal(f.second));
		project.setTerminalsJoinByLabel(true);
		project.setJoinedTerminalsOneCircuit(true);
		const auto numbers = [&f] {
			return QStringList {f.first_wire->properties().text,
								f.second_wire->properties().text};
		};
		const QStringList before = numbers();

		for (const bool accept : {false, true}) {
			Answers answers(accept);
			auto *command = new AddTerminalToStripCommand(f.second, strip);
			command->askForNumbers(nullptr);
			QCOMPARE(answers.asked, 1);
				//Asking alone changes nothing
			QVERIFY(!f.second->parentStrip());
			QCOMPARE(numbers(), before);
			project.undoStack()->push(command);
			QCOMPARE(f.second->parentStrip(), strip);
			QCOMPARE(f.second->isJoinedDrawing(), accept);
			QCOMPARE(numbers().first() == numbers().last(), accept);
			QCOMPARE(joinedInDrawing(f), accept);
			project.undoStack()->undo();
			QVERIFY(!f.second->parentStrip());
			QCOMPARE(numbers(), before);
			project.undoStack()->redo();
			QCOMPARE(numbers().first() == numbers().last(), accept);
			project.undoStack()->undo();
		}

			//Joined where they are, as ticking the option in the menu does
		QVERIFY(strip->addTerminal(f.second->element()));
		for (const bool accept : {false, true}) {
			Answers answers(accept);
			QCOMPARE(JoinTerminalsCommand::pushSameLabelJoins(
						 strip, project.undoStack()), accept ? 1 : 0);
			QCOMPARE(answers.asked, 1);
			QCOMPARE(f.second->isJoinedDrawing(), accept);
			QCOMPARE(numbers().first() == numbers().last(), accept);
		}
	}

		//One text per potential: the join leaves one text of the two, and
		//taking it back shows both again
	void oneTextFollowsTheJoin()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		QCOMPARE(f.first->element()->diagram(), f.second->element()->diagram());
		showOneTextPerPotential(f);
		project.setJoinedTerminalsOneCircuit(true);
		const auto shown = [&f] {
			return int(f.first_wire->textItem()->isVisible())
					+ int(f.second_wire->textItem()->isVisible());
		};
		QCOMPARE(shown(), 2);
		TerminalStrip *strip = project.terminalStrip().first();
		QVERIFY(strip->joinTerminals(f.first, {f.second}));
		QTRY_COMPARE(shown(), 1);
		QVERIFY(strip->unjoinTerminals({f.second}));
		QTRY_COMPARE(shown(), 2);
		QVERIFY(strip->joinTerminals(f.first, {f.second}));
		QTRY_COMPARE(shown(), 1);

		QCOMPARE(shownAfterReopening(project), 1);

			//Function separation: two circuits again, both numbered
		for (const bool apart : {true, false}) {
			DiagramContext info = f.second->element()->elementInformations();
			info.addValue(QStringLiteral("potential_isolating"),
						  apart ? QStringLiteral("true")
								: QStringLiteral("false"));
			f.second->element()->setElementInformations(info);
			QTRY_COMPARE(shown(), apart ? 2 : 1);
		}

			//The strip deleted, and back
		project.undoStack()->push(
					new RemoveTerminalStripCommand(strip, &project));
		QTRY_COMPARE(shown(), 2);
		project.undoStack()->undo();
		QTRY_COMPARE(shown(), 1);

		project.setJoinedTerminalsOneCircuit(false);
		QCOMPARE(shown(), 2);
	}

		//The same over a bridge of the strip
	void oneTextFollowsTheBridge()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		showOneTextPerPotential(f);
		const auto shown = [&f] {
			return int(f.first_wire->textItem()->isVisible())
					+ int(f.second_wire->textItem()->isVisible());
		};
		project.setBridgesJoinPotential(true);
		QCOMPARE(shown(), 2);
		TerminalStrip *strip = project.terminalStrip().first();
		QVERIFY(strip->setBridge({f.first, f.second}));
		QTRY_COMPARE(shown(), 1);
		QCOMPARE(shownAfterReopening(project), 1);
		project.setBridgesJoinPotential(false);
		QCOMPARE(shown(), 2);
	}

		//A bridge drawn on a folio holds the symbol it lands on: another
		//symbol of that terminal is on its circuit only when the project
		//says so, one of a strip bridge always
	void aDrawnBridgeAsksForItsOwnSymbolOnly()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		number(f.first_wire, QStringLiteral("101"));
		number(f.second_wire, QStringLiteral("102"));
		project.setBridgesJoinPotential(true);
		QVERIFY(project.terminalStrip().first()
				->joinTerminals(f.first, {f.second}));
		using Joint = BridgeManager::Joint;
		const auto asked = [&project, &f](Joint joint) {
			Answers answers;
			BridgeManager::JoinedNumber answer;
			BridgeManager::chooseJoinedNumber(
						&project, {f.first->element()}, &answer, nullptr,
						joint);
			return answers.asked;
		};
		QCOMPARE(asked(Joint::DrawnBridge), 0);
		QCOMPARE(asked(Joint::StripBridge), 1);
	}

		//Joined, two symbols wired apart are one terminal: no duplicate
	void aJoinedSymbolIsNoDuplicateLabel()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		TerminalStrip *strip = project.terminalStrip().first();
		strip->unBridge({f.first, f.second});
		for (const auto &real : {f.first, f.second}) {
			DiagramContext info = real->element()->elementInformations();
			info.addValue(QStringLiteral("label"), QStringLiteral("X1:77"));
			info.addValue(QStringLiteral("formula"), QString());
			info.addValue(QStringLiteral("plant"), QStringLiteral("P1"));
			info.addValue(QStringLiteral("location"), QStringLiteral("L1"));
			real->element()->setElementInformations(info);
		}
		const auto reported = [&]() {
			for (const auto &group : DuplicateLabels::find(&project))
				for (const auto &occurrence : group.occurrences)
					if (occurrence.item.data() == f.second->element()) return true;
			return false;
		};
		QVERIFY(reported());
		QVERIFY(strip->joinTerminals(f.first, {f.second}));
		QVERIFY(!reported());
	}

		//The bar of a bridge is drawn at the joined symbols too
	void theBridgeBarIsDrawnAtAJoinedSymbol()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		TerminalStrip *strip = project.terminalStrip().first();
		const auto level = levelToJoin(project, f);
		QVERIFY(level);
		QVERIFY(strip->joinTerminals(level, {f.first}));
		const int track = strip->availableBridgeTracks({level, f.second}).value(0);
		QUndoStack stack;
		stack.push(new CreateStripBridgeCommand(strip, {level, f.second}, track, Qt::red));
		auto *drawn = qobject_cast<TerminalElement *>(f.first->element());
		auto *next = qobject_cast<TerminalElement *>(f.second->element());
		QVERIFY(drawn && next && drawn->diagram() == next->diagram());
			//Side by side, away from the other terminals
		drawn->setRotation(0);
		next->setRotation(0);
		drawn->setPos(2000, 2000);
		next->setPos(2100, 2000 + drawn->rowY() - next->rowY());
		project.setTerminalStripBridgesShown(true);
		TerminalStripLabels::refresh(drawn->diagram());
		QVERIFY(!drawn->bridgeLine().isNull());
			//...and the other way round, the joined one second
		drawn->setPos(2200, 2000 + next->rowY() - drawn->rowY());
		next->setPos(2100, 2000);
		TerminalStripLabels::refresh(drawn->diagram());
		QVERIFY(!next->bridgeLine().isNull());
	}
		//A bridge of the terminal strip editor: nothing when off, one
		//potential when on, nothing again when off
	void stripBridgeJoinsOnlyWhenTicked()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		QVERIFY(project.terminalStrip().first()->setBridge({f.first, f.second}));

		QVERIFY2(!joinedInDrawing(f), "off: a bridge joins nothing in the drawing");
		QVERIFY2(!joinedInDatabase(project, f), "off: nor in the database");

		project.setBridgesJoinPotential(true);
		QVERIFY2(joinedInDrawing(f), "on: the bridged wires are one potential");
		QVERIFY2(f.second_wire->relatedPotentialConductors(true).contains(f.first_wire),
				 "from either side");
		QVERIFY2(joinedInDatabase(project, f), "and the database says the same");

		project.setBridgesJoinPotential(false);
		QVERIFY(!joinedInDrawing(f));
		QVERIFY(!joinedInDatabase(project, f));
	}

		//Unbridged terminals stay apart with the box ticked: it is the
		//bridge that joins them, not the setting
	void noBridgeNoJoin()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		project.setBridgesJoinPotential(true);
		QVERIFY(!joinedInDrawing(f));
		QVERIFY(!joinedInDatabase(project, f));
	}

		//A block whose function separation is ticked is never joined: the
		//bridge cannot say which of its sides it sits on
	void functionSeparatedBlockIsNotJoined()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		QVERIFY(project.terminalStrip().first()->setBridge({f.first, f.second}));
		DiagramContext info = f.second->element()->elementInformations();
		info.addValue(QStringLiteral("potential_isolating"), QStringLiteral("true"));
		f.second->element()->setElementInformations(info);

		project.setBridgesJoinPotential(true);
		QVERIFY(!joinedInDrawing(f));
		QVERIFY(!joinedInDatabase(project, f));
	}

		//A bridge drawn on the folio, which the strip has not taken in
		//(that happens only when the strip is sorted)
	void drawnBridgeJoinsOnlyWhenTicked()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		QVERIFY(!project.terminalStrip().first()->isBridged(f.first));

		BridgePartData part;
		part.uuid = QUuid::createUuid();
		part.diagram = f.folio->uuid();
		part.p1 = f.first->element()->terminals().first()->dockConductor();
		part.p2 = f.second->element()->terminals().first()->dockConductor();
		Bridge *bridge = project.newBridge();
		bridge->addPart(part);
		BridgeTerminal a, b;
		a.element = f.first->element()->uuid();
		a.terminal = f.first->element()->terminals().first()->stableUuid().toString();
		b.element = f.second->element()->uuid();
		b.terminal = f.second->element()->terminals().first()->stableUuid().toString();
		bridge->setTerminals({a, b});

		QVERIFY(!joinedInDrawing(f));
		QVERIFY(!joinedInDatabase(project, f));
		project.setBridgesJoinPotential(true);
		QVERIFY2(joinedInDrawing(f), "a drawn bridge joins the circuit too");
		QVERIFY2(joinedInDatabase(project, f), "and the database follows it");
	}

		//A wire drawn to a bridged block takes the number of the wire on
		//the block it is bridged to -- the reason the user ticks the box
	void newWireTakesTheBridgedNumber_data()
	{
		QTest::addColumn<bool>("join");
		QTest::newRow("off") << false;
		QTest::newRow("on") << true;
	}
	void newWireTakesTheBridgedNumber()
	{
		QFETCH(bool, join);
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
			//Only the first block keeps a wire: the second one is about to
			//get its first
		Terminal *second_pin = f.second_wire->terminal1;
		Terminal *contactor_pin = f.second_wire->terminal2;
		f.folio->removeItem(f.second_wire);
		delete f.second_wire;
		f.second_wire = nullptr;

		ConductorProperties numbered = f.first_wire->properties();
		numbered.text = QStringLiteral("101");
		f.first_wire->setProperties(numbered);
		QVERIFY(project.terminalStrip().first()->setBridge({f.first, f.second}));
		project.setBridgesJoinPotential(join);

		auto *fresh = new Conductor(second_pin, contactor_pin);
		f.folio->addItem(fresh);
		ConductorAutoNumerotation(fresh, f.folio, nullptr).numerate();
		if (join)
			QCOMPARE(fresh->properties().text, QStringLiteral("101"));
		else
			QVERIFY(fresh->properties().text != QStringLiteral("101"));
	}

		//The drawing crosses a bridge the way the number does: a wire
		//drawn from another symbol onto a terminal a bridge joins takes
		//the colour, the line style and the function of the wires behind
		//it, not only their number
	void newWireTakesTheBridgedColour()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
			//Only the first block keeps a wire: the second one is about
			//to get its first, drawn there by hand
		Terminal *second_pin = f.second_wire->terminal1;
		Terminal *contactor_pin = f.second_wire->terminal2;
		f.folio->removeItem(f.second_wire);
		delete f.second_wire;
		f.second_wire = nullptr;

		ConductorProperties coloured = f.first_wire->properties();
		coloured.color = QColor(Qt::blue);
		coloured.m_function = QStringLiteral("L1");
		coloured.m_tension_protocol = QStringLiteral("24V");
		f.first_wire->setProperties(coloured);

			//The way a bridge is drawn over the two blocks
		Bridge *bridge = project.newBridge();
		for (const auto &real : {f.first, f.second}) {
			BridgeTerminal landing;
			landing.element = real->element()->uuid();
			landing.terminal =
					real->element()->terminals().first()->stableUuid().toString();
			bridge->addTerminal(landing);
		}
		bridge->addPart(BridgePartData{
			QUuid::createUuid(), f.folio->uuid(),
			f.first->element()->scenePos(), f.second->element()->scenePos()});
		project.setBridgesJoinPotential(true);

			//A wire drawn from another symbol to the bridged terminal:
			//the terminal of the contactor the wire would start on ends
			//the drag of the wire tool onto the block
		QGraphicsSceneMouseEvent release(QEvent::GraphicsSceneMouseRelease);
		release.setButton(Qt::LeftButton);
		release.setButtons(Qt::LeftButton);
		release.setScenePos(second_pin->dockConductor());
		f.folio->sendEvent(contactor_pin, &release);

		Conductor *fresh = nullptr;
		for (Conductor *wire : second_pin->conductors()) {
			if (wire->terminal1 == contactor_pin || wire->terminal2 == contactor_pin) {
				fresh = wire;
			}
		}
		QVERIFY2(fresh, "the drag made a wire to the bridged terminal");
		QCOMPARE(fresh->properties().m_tension_protocol, QStringLiteral("24V"));
		QCOMPARE(fresh->properties().m_function, QStringLiteral("L1"));
		QCOMPARE(fresh->properties().color, QColor(Qt::blue));
	}

		//A wire drawn onto a block a bridge joins, where the block says
		//"function separation": with the box ticked the node's drawing
		//reaches it the way its voltage does, so a new line is not born
		//black. Without the box a bridge is documentation only and gives
		//nothing to anybody
	void newWireTakesTheBridgedColourWithoutAPotential_data()
	{
		QTest::addColumn<bool>("join");
		QTest::newRow("bridges join the circuit") << true;
		QTest::newRow("a bridge is documentation only") << false;
	}
	void newWireTakesTheBridgedColourWithoutAPotential()
	{
		QFETCH(bool, join);
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		Terminal *second_pin = f.second_wire->terminal1;
		Terminal *contactor_pin = f.second_wire->terminal2;
		f.folio->removeItem(f.second_wire);
		delete f.second_wire;
		f.second_wire = nullptr;

			//A symbol built with a function separation: the wires it
			//holds are nobody's potential, and only what the node
			//describes crosses it
		for (const auto &real : {f.first, f.second}) {
			DiagramContext info = real->element()->elementInformations();
			info.addValue(QStringLiteral("potential_isolating"),
						  QStringLiteral("true"));
			real->element()->setElementInformations(info);
		}

		ConductorProperties coloured = f.first_wire->properties();
		coloured.color = QColor(Qt::blue);
		coloured.m_function = QStringLiteral("L1");
		f.first_wire->setProperties(coloured);

		Bridge *bridge = project.newBridge();
		for (const auto &real : {f.first, f.second}) {
			BridgeTerminal landing;
			landing.element = real->element()->uuid();
			landing.terminal =
					real->element()->terminals().first()->stableUuid().toString();
			bridge->addTerminal(landing);
		}
		bridge->addPart(BridgePartData{
			QUuid::createUuid(), f.folio->uuid(),
			f.first->element()->scenePos(), f.second->element()->scenePos()});
		project.setBridgesJoinPotential(join);

		QGraphicsSceneMouseEvent release(QEvent::GraphicsSceneMouseRelease);
		release.setButton(Qt::LeftButton);
		release.setButtons(Qt::LeftButton);
		release.setScenePos(second_pin->dockConductor());
		f.folio->sendEvent(contactor_pin, &release);

		Conductor *fresh = nullptr;
		for (Conductor *wire : second_pin->conductors()) {
			if (wire->terminal1 == contactor_pin || wire->terminal2 == contactor_pin) {
				fresh = wire;
			}
		}
		QVERIFY2(fresh, "the drag made a wire to the bridged terminal");
		if (join) {
			QCOMPARE(fresh->properties().color, QColor(Qt::blue));
		} else {
			QVERIFY2(fresh->properties().color != QColor(Qt::blue),
					 "without the box a bridge gives nothing to anybody");
		}
			//The function stays with the wire it is written on: what a
			//bridge and a function separation let through is what the
			//node describes, and the function describes one wire
		QCOMPARE(fresh->properties().m_function, QString());
	}

		//Wires drawn differently: where the project has bridges join the
		//circuit the user is asked which one the bridge takes, and the
		//answer is written onto all of them. Without the box a bridge is
		//documentation only: nobody is asked, and nothing is written
	void differentDrawingsAskWhichTheBridgeTakes_data()
	{
		QTest::addColumn<bool>("join");
		QTest::newRow("bridges join the circuit") << true;
		QTest::newRow("a bridge is documentation only") << false;
	}
	void differentDrawingsAskWhichTheBridgeTakes()
	{
		QFETCH(bool, join);
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);

		ConductorProperties blue = f.first_wire->properties();
		blue.color = QColor(Qt::blue);
		blue.m_tension_protocol = QStringLiteral("24V");
		f.first_wire->setProperties(blue);
		ConductorProperties red = f.second_wire->properties();
		red.color = QColor(Qt::red);
		red.m_tension_protocol = QStringLiteral("24V");
		f.second_wire->setProperties(red);

		const QList<BridgeTerminal> pins = landings(f);
		project.setBridgesJoinPotential(join);
		const QList<BridgeInformation> candidates =
				BridgeManager::informationSets(&project, pins);

		const QSharedPointer<bool> asked(new bool(false));
		auto stop = answerNextDialog(true, asked);
		bool take = false;
		const BridgeInformation chosen =
				BridgeCreateDialog::askForInformation(candidates, &take);
			//Stopped before the wait, so that no retry of the helper
			//runs on after this test and eats the next test's dialog
		*stop = true;
		QTest::qWait(150);

		if (!join) {
				//Without the box nothing says how the wires are drawn:
				//the sets carry the voltage alone and agree on it, so
				//there is nothing to ask about and nothing to write
			QCOMPARE(candidates.size(), 1);
			QVERIFY2(!*asked, "without the box nobody is asked");
			QCOMPARE(f.first_wire->properties().color, QColor(Qt::blue));
			QCOMPARE(f.second_wire->properties().color, QColor(Qt::red));
			return;
		}
		QCOMPARE(candidates.size(), 2);
		QVERIFY2(*asked, "two drawings: the user is asked");
		QVERIFY(take);
		QVERIFY(chosen.carries_drawing);

		auto *command = new QUndoCommand();
		BridgeManager::writeInformation(&project, pins, chosen, command);
		f.folio->undoStack().push(command);

		QCOMPARE(f.first_wire->properties().color, chosen.drawing.color);
		QCOMPARE(f.second_wire->properties().color, chosen.drawing.color);
	}

		//Wires which carry no voltage at all, on blocks a function
		//separation is ticked on: where the project has bridges join
		//the circuit, how the node draws itself is still what the
		//bridge carries, and it reaches the wires it sits on
	void theDrawingTravelsWithoutAVoltage()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
			//A symbol built with a function separation, the way a
			//terminal block built for it carries itself
		for (const auto &real : {f.first, f.second}) {
			DiagramContext info = real->element()->elementInformations();
			info.addValue(QStringLiteral("potential_isolating"),
						  QStringLiteral("true"));
			real->element()->setElementInformations(info);
		}

		ConductorProperties coloured = f.first_wire->properties();
		coloured.color = QColor(Qt::blue);
		f.first_wire->setProperties(coloured);
		QVERIFY(f.first_wire->properties().m_tension_protocol.isEmpty());

		const QList<BridgeTerminal> pins = landings(f);
		project.setBridgesJoinPotential(true);
		const QList<BridgeInformation> candidates =
				BridgeManager::informationSets(&project, pins);
		QCOMPARE(candidates.size(), 2);

		BridgeInformation chosen;
		for (const BridgeInformation &set : candidates) {
			if (set.carries_drawing && set.drawing.color == QColor(Qt::blue)) {
				chosen = set;
			}
		}
		QVERIFY2(chosen.carries_drawing,
				 "a wire drawn in blue is what the bridge takes over");
		QVERIFY2(chosen.tension.isEmpty(),
				 "and it says nothing of the voltage: there is none");

		auto *command = new QUndoCommand();
		BridgeManager::writeInformation(&project, pins, chosen, command);
		f.folio->undoStack().push(command);

		QCOMPARE(f.second_wire->properties().color, QColor(Qt::blue));
	}

		//Two numbers meeting over a new bridge: asked once, one number for
		//all, and one undo puts the bridge and both numbers back
	void numbersMeetingAreAsked()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		number(f.first_wire, QStringLiteral("101"));
		number(f.second_wire, QStringLiteral("205"));
		project.setBridgesJoinPotential(true);
		TerminalStrip *strip = project.terminalStrip().first();

		auto asked = QSharedPointer<bool>::create(false);
		auto stop = answerNextDialog(true, asked);
		BridgeManager::JoinedNumber answer;
		const bool returned = BridgeManager::chooseJoinedNumber(
					&project, {f.first->element(), f.second->element()}, &answer);
		*stop = true;
		QVERIFY(returned);
		QVERIFY2(*asked, "two numbers meet: the user is asked");
		QVERIFY(!answer.isEmpty());

		auto *command = new QUndoCommand();
		new BridgeTerminalsCommand(strip, {f.first, f.second}, command);
		BridgeManager::giveJoinedNumber(answer, command);
		project.undoStack()->push(command);

		const QString chosen = f.first_wire->properties().text;
		QVERIFY(chosen == QStringLiteral("101") || chosen == QStringLiteral("205"));
		QCOMPARE(f.second_wire->properties().text, chosen);
		QVERIFY(strip->isBridged(f.first));

		project.undoStack()->undo();
		QCOMPARE(f.first_wire->properties().text, QStringLiteral("101"));
		QCOMPARE(f.second_wire->properties().text, QStringLiteral("205"));
		QVERIFY(!strip->isBridged(f.first));
	}

		//Cancel: nothing to build
	void cancellingTheQuestionBuildsNothing()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		number(f.first_wire, QStringLiteral("101"));
		number(f.second_wire, QStringLiteral("205"));
		project.setBridgesJoinPotential(true);

		auto asked = QSharedPointer<bool>::create(false);
		auto stop = answerNextDialog(false, asked);
		BridgeManager::JoinedNumber answer;
		const bool returned = BridgeManager::chooseJoinedNumber(
					&project, {f.first->element(), f.second->element()}, &answer);
		*stop = true;
		QVERIFY(!returned);
		QVERIFY(*asked);
		QVERIFY(answer.isEmpty());
	}

		//Nothing asked: box off, one number only, or a function-separated
		//block on one side
	void noQuestionWhenNothingClashes_data()
	{
		QTest::addColumn<bool>("join");
		QTest::addColumn<QString>("second_number");
		QTest::addColumn<bool>("separated");
		QTest::newRow("box off") << false << QStringLiteral("205") << false;
		QTest::newRow("same number") << true << QStringLiteral("101") << false;
		QTest::newRow("no number") << true << QString() << false;
		QTest::newRow("separated") << true << QStringLiteral("205") << true;
	}
	void noQuestionWhenNothingClashes()
	{
		QFETCH(bool, join);
		QFETCH(QString, second_number);
		QFETCH(bool, separated);
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		const Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
		number(f.first_wire, QStringLiteral("101"));
		number(f.second_wire, second_number);
		if (separated) {
			DiagramContext info = f.second->element()->elementInformations();
			info.addValue(QStringLiteral("potential_isolating"), QStringLiteral("true"));
			f.second->element()->setElementInformations(info);
		}
		project.setBridgesJoinPotential(join);

		auto asked = QSharedPointer<bool>::create(false);
		auto stop = answerNextDialog(false, asked, 8);
		BridgeManager::JoinedNumber answer;
		QVERIFY(BridgeManager::chooseJoinedNumber(
					&project, {f.first->element(), f.second->element()}, &answer));
		*stop = true;
		QVERIFY2(!*asked, "nothing clashes: nobody is asked");
		QVERIFY(answer.isEmpty());
	}

		//A bridge to a spare block joins nothing new: a potential that
		//carries two numbers already is not asked about again (review of
		//the branch: the question counted numbers, not potentials)
	void spareBlockAsksNothing()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		Fixture f = wire(project);
		QVERIFY(f.first_wire && f.second_wire);
			//The second block becomes the spare one; its contactor pin
			//joins the first wire's potential through a second wire
		Terminal *spare_pin = f.second_wire->terminal2;
		f.folio->removeItem(f.second_wire);
		delete f.second_wire;
		f.second_wire = nullptr;
		Terminal *first_pin = f.first->element()->terminals().last();
		auto *mixed = new Conductor(first_pin, spare_pin);
		f.folio->addItem(mixed);
		number(f.first_wire, QStringLiteral("101"));
		number(mixed, QStringLiteral("102"));
		project.setBridgesJoinPotential(true);
		QVERIFY(f.first_wire->relatedPotentialConductors(true).contains(mixed));

		auto asked = QSharedPointer<bool>::create(false);
		auto stop = answerNextDialog(false, asked, 8);
		BridgeManager::JoinedNumber answer;
		QVERIFY(BridgeManager::chooseJoinedNumber(
					&project, {f.first->element(), f.second->element()}, &answer));
		*stop = true;
		QVERIFY2(!*asked, "one potential only: nothing to choose between");
		QVERIFY(answer.isEmpty());
	}

		//Saved only when ticked, and read back
	void savedAndReadBack()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString off_path = dir.filePath(QStringLiteral("off.qet"));
		const QString on_path = dir.filePath(QStringLiteral("on.qet"));
		{
			QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
			project.setFilePath(off_path);
			QVERIFY(project.write().isOk());
			project.setBridgesJoinPotential(true);
			project.setJoinedTerminalsOneCircuit(true);
			project.setFilePath(on_path);
			QVERIFY(project.write().isOk());
		}
		QFile off_file(off_path);
		QVERIFY(off_file.open(QIODevice::ReadOnly));
		QDomDocument off_doc;
		QVERIFY(bool(off_doc.setContent(&off_file)));
		QVERIFY2(off_doc.elementsByTagName(QStringLiteral("bridge_potential")).isEmpty(),
				 "a project that never ticked it saves as before");

		QETProject off(off_path);
		QVERIFY(!off.bridgesJoinPotential());
		QVERIFY(!off.joinedTerminalsOneCircuit());
		QETProject on(on_path);
		QCOMPARE(on.state(), QETProject::Ok);
		QVERIFY(on.bridgesJoinPotential());
		QVERIFY(on.joinedTerminalsOneCircuit());
		QVERIFY(!on.terminalsJoinByLabel());
	}
};

QET_APP_TEST_MAIN(tst_bridgepotential)
#include "tst_bridgepotential.moc"
