// SPDX-License-Identifier: GPL-2.0-or-later
#include "qetapptest.h"

#include "autobreakconductor.h"
#include "autoconnect.h"
#include "diagram.h"
#include "diagramcontent.h"
#include "editor/elementscene.h"
#include "editor/graphicspart/partterminal.h"
#include "editor/ui/qetelementeditor.h"
#include "editor/ui/terminaleditor.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "factory/elementfactory.h"
#include "properties/terminaldata.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "qetresult.h"
#include "scripting/qetscriptapi.h"
#include "undocommand/deleteqgraphicsitemcommand.h"
#include "utils/conductorcreator.h"
#include "wiringrules.h"

#include <QComboBox>
#include <QDomDocument>
#include <QFile>
#include <QGraphicsLineItem>
#include <QGraphicsObject>
#include <QGraphicsSceneMouseEvent>
#include <QImage>
#include <QPainter>
#include <QPolygonF>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QToolTip>
#include <QUndoStack>

// The medium a terminal connects: electrical, as QET always did, or for a
// process symbol a pipe or a signal. The attribute "medium" of a
// <terminal> says it and is only written when it is not electrical, so an
// element that says nothing is read and saved exactly as before.
class tst_terminalmedium : public QObject
{
	Q_OBJECT

		// TerminalData::toXml() reads the position of the item it belongs to
	class Holder : public QGraphicsObject
	{
		public:
			QRectF boundingRect() const override { return {}; }
			void paint(QPainter *, const QStyleOptionGraphicsItem *, QWidget *) override {}
	};

		// A symbol 40 x 40 with two terminals N1 (west) and N2 (east), both
		// with the medium @p medium ("" for none)
	static QDomElement definition(QDomDocument &doc, const QString &uuid,
				      const QString &medium)
	{
		const QString attr = medium.isEmpty()
				? QString()
				: QStringLiteral(" medium=\"%1\"").arg(medium);
		doc.setContent(QStringLiteral(
			"<definition version=\"0.100.0\" type=\"element\" link_type=\"simple\" "
			"width=\"40\" height=\"40\" hotspot_x=\"20\" hotspot_y=\"20\">"
			"<uuid uuid=\"{%1}\"/><names><name lang=\"en\">S</name></names>"
			"<description>"
			"<line x1=\"-10\" y1=\"0\" x2=\"10\" y2=\"0\" end1=\"none\" end2=\"none\" "
			"length1=\"1.5\" length2=\"1.5\" style=\"line-style:normal;line-weight:normal;"
			"filling:none;color:black\" antialias=\"false\"/>"
			"<terminal name=\"N1\" x=\"-10\" y=\"0\" orientation=\"w\" type=\"Generic\"%2/>"
			"<terminal name=\"N2\" x=\"10\" y=\"0\" orientation=\"e\" type=\"Generic\"%2/>"
			"</description></definition>").arg(uuid, attr));
		return doc.documentElement();
	}

		// A symbol 40 x 40, its hotspot in the middle, with the
		// <terminal>s @p terminals
	static QDomElement symbolWith(QDomDocument &doc, const QString &uuid,
				      const QString &terminals)
	{
		doc.setContent(QStringLiteral(
			"<definition version=\"0.100.0\" type=\"element\" link_type=\"simple\" "
			"width=\"40\" height=\"40\" hotspot_x=\"20\" hotspot_y=\"20\">"
			"<uuid uuid=\"{%1}\"/><names><name lang=\"en\">S</name></names>"
			"<description>%2</description></definition>").arg(uuid, terminals));
		return doc.documentElement();
	}

	QETProject m_project;
	Diagram *m_folio = nullptr;
	ElementsLocation m_electrical, m_pipe;
		// west electrical and east signal; the other way round; a nozzle
		// on the bottom left corner, facing west, the body above its line
	ElementsLocation m_electrical_signal, m_signal_electrical, m_corner_nozzle;

		// the terminal at the other end of the wire @p c from @p t
	static Terminal *across(const Conductor *c, const Terminal *t)
	{
		return c->terminal1 == t ? c->terminal2 : c->terminal1;
	}

		// whether a wire joins @p a and @p b
	static bool joined(const Terminal *a, const Terminal *b)
	{
		for (const Conductor *c : a->conductors())
			if (across(c, a) == b) return true;
		return false;
	}

	ElementsLocation add(const QString &file, const QDomElement &definition)
	{
		m_project.embeddedElementCollection()->addElementDefinition(
					QStringLiteral("import/medium"), file, definition);
		return ElementsLocation(QStringLiteral("embed://import/medium/") + file, &m_project);
	}

	Element *place(const ElementsLocation &location, const QPointF &pos)
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(location, nullptr, &state);
		if (!element || state) return nullptr;
		m_folio->addItem(element);
		element->setPos(pos);
		return element;
	}

	private slots:
		void initTestCase()
		{
			m_project.embeddedElementCollection()->createDir(
						QStringLiteral("import"), QStringLiteral("medium"), NamesList());
			QDomDocument a, b;
			m_electrical = add("electrical.elmt",
					   definition(a, "61111111-1111-1111-1111-111111111111", ""));
			m_pipe = add("pipe.elmt",
				     definition(b, "62222222-2222-2222-2222-222222222222", "pipe"));
			QVERIFY(m_electrical.exist() && m_pipe.exist());
			QDomDocument c, d, e;
			m_electrical_signal = add("electrical_signal.elmt", symbolWith(c,
				"63333333-3333-3333-3333-333333333333",
				"<terminal name=\"1\" x=\"-10\" y=\"0\" orientation=\"w\" type=\"Generic\"/>"
				"<terminal name=\"S1\" x=\"10\" y=\"0\" orientation=\"e\" type=\"Generic\" medium=\"signal\"/>"));
			m_signal_electrical = add("signal_electrical.elmt", symbolWith(d,
				"64444444-4444-4444-4444-444444444444",
				"<terminal name=\"S1\" x=\"-10\" y=\"0\" orientation=\"w\" type=\"Generic\" medium=\"signal\"/>"
				"<terminal name=\"1\" x=\"10\" y=\"0\" orientation=\"e\" type=\"Generic\"/>"));
			m_corner_nozzle = add("corner_nozzle.elmt", symbolWith(e,
				"65555555-5555-5555-5555-555555555555",
				"<terminal name=\"N1\" x=\"-20\" y=\"20\" orientation=\"w\" type=\"Generic\" medium=\"pipe\"/>"));
			QVERIFY(m_electrical_signal.exist() && m_signal_electrical.exist() && m_corner_nozzle.exist());
			m_folio = m_project.addNewDiagram();
		}

			// ---- the data of the terminal ----
		void readsTheMedium_data()
		{
			QTest::addColumn<QString>("word");
			QTest::addColumn<int>("expected");
			QTest::addColumn<bool>("warns");
			QTest::newRow("absent")      << QString()    << int(TerminalData::Electrical) << false;
			QTest::newRow("electrical")  << "electrical" << int(TerminalData::Electrical) << false;
			QTest::newRow("pipe")        << "pipe"       << int(TerminalData::Pipe)       << false;
			QTest::newRow("signal")      << "signal"     << int(TerminalData::Signal)     << false;
				// a word QET does not know: read as electrical, and said
			QTest::newRow("unknown")     << "steam"      << int(TerminalData::Electrical) << true;
			QTest::newRow("capitalised") << "Pipe"       << int(TerminalData::Electrical) << true;
		}

		void readsTheMedium()
		{
			QFETCH(QString, word);
			QFETCH(int, expected);
			QFETCH(bool, warns);
			if (warns) {
				QTest::ignoreMessage(QtWarningMsg, qPrintable(
					QStringLiteral("Unknown medium \"%1\", read as electrical").arg(word)));
			}
			QDomDocument doc;
			QDomElement e = doc.createElement(QStringLiteral("terminal"));
			e.setAttribute(QStringLiteral("x"), 0);
			e.setAttribute(QStringLiteral("y"), 0);
			e.setAttribute(QStringLiteral("orientation"), QStringLiteral("n"));
			if (!word.isNull())
				e.setAttribute(QStringLiteral("medium"), word);
			TerminalData data;
			QVERIFY(data.fromXml(e));
			QCOMPARE(int(data.m_medium), expected);
		}

			// The words of the format, one by one: they are part of the
			// files and must never change
		void theWordsOfTheFormat()
		{
			QCOMPARE(TerminalData::mediumToString(TerminalData::Electrical),
				 QStringLiteral("electrical"));
			QCOMPARE(TerminalData::mediumToString(TerminalData::Pipe), QStringLiteral("pipe"));
			QCOMPARE(TerminalData::mediumToString(TerminalData::Signal), QStringLiteral("signal"));
		}

		void writesTheMediumOnlyWhenNotElectrical_data()
		{
			QTest::addColumn<int>("medium");
			QTest::addColumn<QString>("written");
			QTest::newRow("electrical") << int(TerminalData::Electrical) << QString();
			QTest::newRow("pipe")       << int(TerminalData::Pipe)       << "pipe";
			QTest::newRow("signal")     << int(TerminalData::Signal)     << "signal";
		}

		void writesTheMediumOnlyWhenNotElectrical()
		{
			QFETCH(int, medium);
			QFETCH(QString, written);
			Holder holder;
			TerminalData data(&holder);
			data.m_medium = TerminalData::Medium(medium);
			QDomDocument doc;
			const QDomElement e = data.toXml(doc);
			QCOMPARE(e.hasAttribute(QStringLiteral("medium")), !written.isNull());
			if (!written.isNull())
				QCOMPARE(e.attribute(QStringLiteral("medium")), written);
		}

			// Read back what was written: the medium survives a save of the
			// element editor (PartTerminal delegates to TerminalData)
		void roundTrip()
		{
			for (TerminalData::Medium m : {TerminalData::Electrical, TerminalData::Pipe,
						       TerminalData::Signal}) {
				Holder holder;
				TerminalData out(&holder);
				out.m_medium = m;
				QDomDocument doc;
				const QDomElement e = out.toXml(doc);
				TerminalData in;
				QVERIFY(in.fromXml(e));
				QCOMPARE(in.m_medium, m);
			}
		}

			// ---- the terminal of the element editor ----
		void theEditorKeepsTheMedium()
		{
			QDomDocument doc;
			doc.setContent(QStringLiteral(
				"<terminal name=\"S1\" x=\"0\" y=\"-15\" orientation=\"n\" "
				"type=\"Generic\" medium=\"signal\"/>"));
			PartTerminal part(nullptr);
			part.fromXml(doc.documentElement());
			QCOMPARE(part.medium(), TerminalData::Signal);

				// through the property of the QObject, as the undo command of
				// the editor (QPropertyUndoCommand) sets it
			QObject &object = part;
			QSignalSpy changed(&part, &PartTerminal::mediumChanged);
			QVERIFY(object.setProperty("medium", int(TerminalData::Pipe)));
			QCOMPARE(part.medium(), TerminalData::Pipe);
			QCOMPARE(changed.count(), 1);
			QDomDocument out;
			QCOMPARE(part.toXml(out).attribute(QStringLiteral("medium")),
				 QStringLiteral("pipe"));

				// back to electrical: nothing written, as before
			QVERIFY(object.setProperty("medium", int(TerminalData::Electrical)));
			QDomDocument out2;
			QVERIFY(!part.toXml(out2).hasAttribute(QStringLiteral("medium")));
				// the name and the type are untouched
			QCOMPARE(part.terminalName(), QStringLiteral("S1"));
			QCOMPARE(part.terminalType(), TerminalData::Generic);
		}

			// The list of the terminal panel: the medium and the name it
			// suggests change in one undo step; the type and the potential
			// are hidden for a terminal of another medium, shown again for
			// an electrical one
		void thePanelChangesTheMediumInOneStep()
		{
			QETElementEditor window;
			const auto reset = qScopeGuard([&window] {
				window.elementScene()->reset();
			});
			ElementScene *scene = window.elementScene();
			auto *nozzle = new PartTerminal(&window);
			nozzle->setTerminalName(QStringLiteral("N1"));
			nozzle->setMedium(TerminalData::Pipe);
			auto *terminal = new PartTerminal(&window);
			terminal->setTerminalName(QStringLiteral("S1"));
			terminal->setMedium(TerminalData::Signal);
			scene->addItems({nozzle, terminal});

			TerminalEditor panel(&window);
			QVERIFY(panel.setPart(terminal));
			auto *medium = panel.findChild<QComboBox *>(QStringLiteral("m_medium_cb"));
			auto *type = panel.findChild<QComboBox *>(QStringLiteral("m_type_cb"));
			QVERIFY(medium && type);
			QCOMPARE(medium->currentData().toInt(), int(TerminalData::Signal));
			QVERIFY(!type->isVisibleTo(&panel));

			const auto choose = [medium](TerminalData::Medium m) {
				medium->setCurrentIndex(medium->findData(int(m)));
				emit medium->activated(medium->currentIndex());
			};
			QUndoStack &stack = scene->undoStack();
			const int before = stack.count();
			choose(TerminalData::Pipe);
			QCOMPARE(terminal->medium(), TerminalData::Pipe);
				// N1 is taken by the other nozzle
			QCOMPARE(terminal->terminalName(), QStringLiteral("N2"));
			QCOMPARE(stack.count(), before + 1);
			QVERIFY(!type->isVisibleTo(&panel));

			stack.undo();
			QCOMPARE(terminal->medium(), TerminalData::Signal);
			QCOMPARE(terminal->terminalName(), QStringLiteral("S1"));
			QCOMPARE(medium->currentData().toInt(), int(TerminalData::Signal));
				// and redone, both again
			stack.redo();
			QCOMPARE(terminal->medium(), TerminalData::Pipe);
			QCOMPARE(terminal->terminalName(), QStringLiteral("N2"));
			QCOMPARE(medium->currentData().toInt(), int(TerminalData::Pipe));
			stack.undo();

				// electrical: the name is kept, the type is shown again
			choose(TerminalData::Electrical);
			QCOMPARE(terminal->medium(), TerminalData::Electrical);
			QCOMPARE(terminal->terminalName(), QStringLiteral("S1"));
			QVERIFY(type->isVisibleTo(&panel));

				// an electrical name follows no convention: an electrical
				// terminal S1 turned into a nozzle keeps it
			const int before_nozzle = stack.count();
			choose(TerminalData::Pipe);
			QCOMPARE(terminal->medium(), TerminalData::Pipe);
			QCOMPARE(terminal->terminalName(), QStringLiteral("S1"));
			QCOMPARE(stack.count(), before_nozzle + 1);
		}

			// ---- the name a terminal gets with its medium ----
		void suggestsAName_data()
		{
			QTest::addColumn<int>("from");
			QTest::addColumn<int>("to");
			QTest::addColumn<QString>("current");
			QTest::addColumn<QStringList>("taken");
			QTest::addColumn<QString>("expected");
			const int e = TerminalData::Electrical, p = TerminalData::Pipe,
				  s = TerminalData::Signal;
				// the convention of the old medium: replaced
			QTest::newRow("signal S1 becomes a nozzle")
					<< s << p << "S1" << QStringList{"N1", "N2"} << "N3";
			QTest::newRow("nozzle N2 becomes a signal")
					<< p << s << "N2" << QStringList{"N1", "S1"} << "S2";
			QTest::newRow("nozzle becomes a signal")
					<< p << s << "N1" << QStringList{"N2"} << "S1";
			QTest::newRow("no name, nozzle")       << e << p << "" << QStringList{} << "N1";
			QTest::newRow("no name, signal")       << e << s << "" << QStringList{} << "S1";
				// an electrical name follows no convention: kept
			QTest::newRow("electrical S1 becomes a nozzle")
					<< e << p << "S1" << QStringList{} << "S1";
			QTest::newRow("electrical N1 becomes a signal")
					<< e << s << "N1" << QStringList{} << "N1";
				// nor does the name of the convention of another medium
			QTest::newRow("signal named N1 becomes a nozzle")
					<< s << p << "N1" << QStringList{} << "N1";
				// a letter of no medium: a name of the author
			QTest::newRow("E1 kept")               << s << p << "E1" << QStringList{} << "E1";
				// the same medium: nothing changes
			QTest::newRow("N1 stays a nozzle")     << p << p << "N1" << QStringList{"N2"} << "N1";
				// chosen by the author: kept
			QTest::newRow("free name kept")        << s << p << "Suction" << QStringList{} << "Suction";
			QTest::newRow("number kept")           << s << p << "1" << QStringList{} << "1";
			QTest::newRow("lower case kept")       << s << p << "s1" << QStringList{} << "s1";
				// electrical names follow no convention: nothing is renamed
			QTest::newRow("back to electrical")    << p << e << "N1" << QStringList{} << "N1";
			QTest::newRow("no name, electrical")   << p << e << "" << QStringList{} << "";
		}

		void suggestsAName()
		{
			QFETCH(int, from);
			QFETCH(int, to);
			QFETCH(QString, current);
			QFETCH(QStringList, taken);
			QFETCH(QString, expected);
			QCOMPARE(TerminalData::suggestedName(TerminalData::Medium(from),
							     TerminalData::Medium(to),
							     current, taken),
				 expected);
		}

			// ---- how a terminal looks ----
		void eachMediumHasItsOwnStem()
		{
				// an electrical terminal looks as it always did
			QCOMPARE(Terminal::stemColor(TerminalData::Electrical), QColor(Qt::red));
			const QList<QColor> colors{
				Terminal::stemColor(TerminalData::Electrical),
				Terminal::stemColor(TerminalData::Pipe),
				Terminal::stemColor(TerminalData::Signal)};
			for (int i = 0; i < colors.size(); ++i) {
				for (int j = i + 1; j < colors.size(); ++j)
					QVERIFY2(colors.at(i) != colors.at(j), "two media share a color");
					// nor the colors the hover gives while a wire is drawn,
					// nor the blue of the docking point
				QVERIFY(colors.at(i) != Terminal::allowedColor);
				QVERIFY(colors.at(i) != Terminal::warningColor);
				QVERIFY(colors.at(i) != Terminal::neutralColor);
			}
		}

			// ---- a placed element ----
		void aPlacedElementKnowsTheMediumOfItsTerminals()
		{
			Element *electrical = place(m_electrical, QPointF(0, 0));
			Element *pipe = place(m_pipe, QPointF(100, 0));
			QVERIFY(electrical && pipe);
			QCOMPARE(electrical->terminals().size(), 2);
			QCOMPARE(pipe->terminals().size(), 2);
			for (Terminal *t : electrical->terminals())
				QCOMPARE(t->medium(), TerminalData::Electrical);
			for (Terminal *t : pipe->terminals())
				QCOMPARE(t->medium(), TerminalData::Pipe);
		}

			// ---- joining terminals of different media ----
			// Two terminals are joined only when they connect the same
			// medium, with or without rules, the master switch off too
		void onlyTheSameMediumIsJoined()
		{
			Element *electrical = place(m_electrical, QPointF(0, 200));
			Element *pipe = place(m_pipe, QPointF(100, 200));
			Element *both = place(m_signal_electrical, QPointF(200, 200));
			Element *electrical_too = place(m_electrical, QPointF(0, 250));
			Element *pipe_too = place(m_pipe, QPointF(100, 250));
			Element *both_too = place(m_signal_electrical, QPointF(200, 250));
			QVERIFY(electrical && pipe && both && electrical_too && pipe_too && both_too);
			const auto signal = [](Element *symbol) -> Terminal * {
				for (Terminal *t : symbol->terminals())
					if (t->medium() == TerminalData::Signal) return t;
				return nullptr;
			};
			const QList<Terminal *> ends {electrical->terminals().at(0),
						      pipe->terminals().at(0), signal(both)};
			const QList<Terminal *> others {electrical_too->terminals().at(0),
							pipe_too->terminals().at(0), signal(both_too)};
			QVERIFY(ends.at(2) && others.at(2));
			const auto reset = qScopeGuard([] { WiringRules::setMasterEnabled(true); });
			QVERIFY(m_project.wiringRules().isDefault());
			for (const bool master : {true, false}) {
				WiringRules::setMasterEnabled(master);
				for (int i = 0 ; i < ends.size() ; ++i) {
					for (int j = 0 ; j < others.size() ; ++j) {
						QCOMPARE(ends.at(i)->sameMediumAs(others.at(j)), i == j);
						QCOMPARE(ends.at(i)->canBeLinkedTo(others.at(j)), i == j);
					}
				}
			}
			QVERIFY(!ends.at(0)->sameMediumAs(nullptr));
		}

			// A nozzle takes one pipe, whatever the wiring rules; an
			// electrical terminal takes as many wires as before
		void aNozzleTakesOnePipe()
		{
			for (const bool nozzles : {true, false}) {
				const ElementsLocation &symbol = nozzles ? m_pipe : m_electrical;
				const qreal y = nozzles ? 270 : 280;
				Element *first = place(symbol, QPointF(0, y));
				Element *second = place(symbol, QPointF(100, y));
				Element *third = place(symbol, QPointF(200, y));
				QVERIFY(first && second && third);
				Terminal *end = first->terminals().at(1);
				QVERIFY(end->hasRoomForWire());
				m_folio->addItem(new Conductor(end, second->terminals().at(0)));
				QCOMPARE(end->wireLimit(), nozzles ? 1 : 0);
				QCOMPARE(end->hasRoomForWire(), !nozzles);
				QCOMPARE(end->canBeLinkedTo(third->terminals().at(0)), !nozzles);
				QCOMPARE(third->terminals().at(0)->canBeLinkedTo(end), !nozzles);
			}
		}

			// Let go on a terminal which refuses it, no line is made and the
			// reason is told; a click on a nozzle tells nothing
		void aRefusedLineSaysWhy()
		{
			Element *electrical = place(m_electrical, QPointF(0, 2600));
			Element *pipe = place(m_pipe, QPointF(100, 2600));
			Element *pipe_too = place(m_pipe, QPointF(200, 2600));
			Element *pipe_three = place(m_pipe, QPointF(300, 2600));
			Element *both = place(m_signal_electrical, QPointF(400, 2600));
			QVERIFY(electrical && pipe && pipe_too && pipe_three && both);
			const auto drag = [this](Terminal *from, Terminal *to) {
				QToolTip::hideText();
				QTRY_VERIFY(QToolTip::text().isEmpty());
				for (const QEvent::Type type : {QEvent::GraphicsSceneMousePress,
								QEvent::GraphicsSceneMouseRelease}) {
					const QPointF pos = (type == QEvent::GraphicsSceneMousePress
							     ? from : to)->dockConductor();
					QGraphicsSceneMouseEvent event(type);
					event.setScenePos(pos);
					event.setPos(from->mapFromScene(pos));
					event.setButton(Qt::LeftButton);
					m_folio->sendEvent(from, &event);
				}
			};
			const QString no_wire = QStringLiteral("A wire cannot be connected to a nozzle");
			const QString one_pipe = QStringLiteral("a nozzle takes one pipe");

			drag(electrical->terminals().at(1), pipe->terminals().at(0));
			QVERIFY2(QToolTip::text().contains(no_wire), qPrintable(QToolTip::text()));
			drag(pipe->terminals().at(0), electrical->terminals().at(1));
			QVERIFY2(QToolTip::text().contains(no_wire), qPrintable(QToolTip::text()));
			QVERIFY(electrical->terminals().at(1)->conductors().isEmpty());

				// a signal, from either side: which media these are
			Terminal *signal = both->terminals().at(0);
			if (signal->medium() != TerminalData::Signal) signal = both->terminals().at(1);
			QCOMPARE(signal->medium(), TerminalData::Signal);
			for (Terminal *end : {electrical->terminals().at(1), pipe->terminals().at(0)}) {
				const QString media = QStringLiteral("different media (%1, %2)");
				drag(signal, end);
				QVERIFY2(QToolTip::text().contains(media.arg(Terminal::mediumName(TerminalData::Signal),
									     Terminal::mediumName(end->medium()))),
					 qPrintable(QToolTip::text()));
				drag(end, signal);
				QVERIFY2(QToolTip::text().contains(media.arg(Terminal::mediumName(end->medium()),
									     Terminal::mediumName(TerminalData::Signal))),
					 qPrintable(QToolTip::text()));
				QVERIFY(end->conductors().isEmpty());
			}
			QVERIFY(signal->conductors().isEmpty());

			drag(pipe->terminals().at(1), pipe_too->terminals().at(0));
			QVERIFY(joined(pipe->terminals().at(1), pipe_too->terminals().at(0)));
			drag(pipe_three->terminals().at(0), pipe->terminals().at(1));
			QVERIFY2(QToolTip::text().contains(one_pipe), qPrintable(QToolTip::text()));
			QVERIFY(pipe_three->terminals().at(0)->conductors().isEmpty());

			drag(pipe->terminals().at(1), pipe->terminals().at(1));
			QVERIFY2(!QToolTip::text().contains(one_pipe), qPrintable(QToolTip::text()));
			QToolTip::hideText();
		}

			// A script wires as a hand does: never two media, nor a second
			// pipe on a nozzle
		void aScriptJoinsTwoMediaAsAHandDoes()
		{
			Element *electrical = place(m_electrical, QPointF(0, 300));
			Element *pipe = place(m_pipe, QPointF(100, 300));
			Element *pipe_too = place(m_pipe, QPointF(200, 300));
			Element *pipe_three = place(m_pipe, QPointF(300, 300));
			Element *both = place(m_signal_electrical, QPointF(400, 300));
			QVERIFY(electrical && pipe && pipe_too && pipe_three && both);
			QetScriptApi api(&m_project);
			const int folio = m_project.folioIndex(m_folio);
			const auto join = [&](Element *a, int i, Element *b, int j) {
				return api.addConductor(folio, a->uuid().toString(), i, b->uuid().toString(), j);
			};

			QVERIFY(!join(electrical, 1, pipe, 0));
			QVERIFY(!join(pipe, 0, electrical, 1));
			QVERIFY(electrical->terminals().at(1)->conductors().isEmpty());
			QVERIFY(join(pipe, 1, pipe_too, 0));
			QVERIFY(!join(pipe, 1, pipe_three, 0));
			QCOMPARE(pipe->terminals().at(1)->conductors().size(), 1);

			int signal = 0;
			while (both->terminals().at(signal)->medium() != TerminalData::Signal) ++signal;
			for (Element *other : {electrical, pipe_three}) {
				QVERIFY(!join(other, 1, both, signal));
				QVERIFY(!join(both, signal, other, 1));
				QVERIFY(other->terminals().at(1)->conductors().isEmpty());
			}
		}

			// ---- QElectroTech's own wiring never joins two media ----
			// The automatic wiring of aligned terminals never joins two
			// media, rule or not; it still joins two terminals of the same
			// medium, two electrical ones as always
		void alignedTerminalsOfDifferentMediaAreNotWired()
		{
			Element *electrical = place(m_electrical, QPointF(0, 400));
			Element *pipe = place(m_pipe, QPointF(100, 400));
			Element *electrical_too = place(m_electrical, QPointF(0, 600));
			Element *electrical_three = place(m_electrical, QPointF(100, 600));
			QVERIFY(electrical && pipe && electrical_too && electrical_three);
				// the east terminal of the first (x 10) faces the west one
				// of the second (x 90)
			const auto pairs = [](Element *from, Element *to) {
				int n = 0;
				for (const auto &pair : from->AlignedFreeTerminals())
					if (pair.second->parentElement() == to) ++n;
				return n;
			};
			QCOMPARE(pairs(electrical, pipe), 0);
			QCOMPARE(pairs(electrical_too, electrical_three), 1);
		}

			// Automatic connections: the first terminal that faces a
			// terminal ends its line, whatever its medium. Of another
			// medium, no wire, and none either past it to a terminal of
			// the same medium beyond, which a refresh would take away
		void automaticConnectionsStopAtAnotherMedium()
		{
				// the nozzle (x 80) on the line from the east terminal of
				// the first (x 10) to the west one of the last (x 190); the
				// body of its symbol above the line does not bar it
			Element *left = place(m_electrical, QPointF(0, 1000));
			Element *corner = place(m_corner_nozzle, QPointF(100, 980));
			Element *right = place(m_electrical, QPointF(200, 1000));
			QVERIFY(left && corner && right);
			Terminal *nozzle = corner->terminals().first();
			QVERIFY(!AutoConnect::partner(left->terminals().at(1)));
			QVERIFY(!AutoConnect::partner(nozzle));
			QVERIFY(!AutoConnect::partner(right->terminals().at(0)));

				// the same, a nozzle on the left: the two nozzles connect
			Element *pipe = place(m_pipe, QPointF(0, 1200));
			Element *corner_too = place(m_corner_nozzle, QPointF(100, 1180));
			QVERIFY(pipe && corner_too);
			QCOMPARE(AutoConnect::partner(pipe->terminals().at(1)),
				 corner_too->terminals().first());
		}

			// An automatic wire between two media, made before the rule or
			// left by a symbol of another medium put in place of one, is
			// taken away at the next refresh; one of the same medium stays
		void anAutomaticWireBetweenTwoMediaIsTakenAway()
		{
			Element *electrical = place(m_electrical, QPointF(0, 1300));
			Element *pipe = place(m_pipe, QPointF(100, 1300));
			Element *electrical_too = place(m_electrical, QPointF(0, 1350));
			Element *electrical_three = place(m_electrical, QPointF(100, 1350));
			QVERIFY(electrical && pipe && electrical_too && electrical_three);
			Terminal *wire_end = electrical->terminals().at(1);
			Terminal *nozzle = pipe->terminals().at(0);
			auto *mixed = new Conductor(wire_end, nozzle);
			auto *same = new Conductor(electrical_too->terminals().at(1),
						   electrical_three->terminals().at(0));
			for (Conductor *c : {mixed, same}) {
				c->setAutomatic(true);
				m_folio->addItem(c);
			}

			auto *step = new QUndoCommand();
			AutoConnect::update(m_folio, {}, {}, step);
			m_folio->undoStack().push(step);
			QVERIFY(!joined(wire_end, nozzle));
			QVERIFY(joined(electrical_too->terminals().at(1),
				       electrical_three->terminals().at(0)));
		}

			// The green help line of a free terminal shows the terminal it
			// would be wired to automatically: never one of another medium
		void theHelpLineShowsTheSameMediumOnly()
		{
			Element *electrical = place(m_electrical, QPointF(0, 2200));
			Element *pipe = place(m_pipe, QPointF(100, 2200));
			Element *electrical_too = place(m_electrical, QPointF(0, 2300));
			Element *electrical_three = place(m_electrical, QPointF(100, 2300));
			QVERIFY(electrical && pipe && electrical_too && electrical_three);
			const bool auto_conductor = m_project.autoConductor();
			m_project.setAutoConductor(true);
			const auto reset = qScopeGuard([this, auto_conductor] {
				m_project.setAutoConductor(auto_conductor);
			});

				// the color of the help line of @p t once painted
			const auto help_line_color = [](Terminal *t) {
				t->drawHelpLine(true);
				QImage image(10, 10, QImage::Format_ARGB32);
				QPainter painter(&image);
				t->paint(&painter, nullptr, nullptr);
				painter.end();
				for (QGraphicsItem *child : t->childItems())
					if (auto *line = qgraphicsitem_cast<QGraphicsLineItem *>(child))
						return line->pen().color();
				return QColor();
			};
			QCOMPARE(help_line_color(electrical->terminals().at(1)), QColor(Qt::darkBlue));
			QCOMPARE(help_line_color(electrical_too->terminals().at(1)), QColor(Qt::darkGreen));
		}

			// A symbol put on a wire cuts it only when its terminals on
			// both sides connect the medium of the wire. When one side is
			// of another medium, the wire is left whole rather than cut
			// with a loose end; two electrical terminals cut it as before
		void aSymbolPutOnAWireIsJoinedByItsMediumOnly_data()
		{
			QTest::addColumn<int>("symbol");
			QTest::newRow("signal on the east side") << 0;
			QTest::newRow("signal on the west side") << 1;
			QTest::newRow("two electrical")          << 2;
		}

		void aSymbolPutOnAWireIsJoinedByItsMediumOnly()
		{
			QFETCH(int, symbol);
			static int row = 0;
			const qreal y = 1400 + 100 * row++;
			m_project.setAutoBreakConductor(true);
			const auto off = qScopeGuard([this] { m_project.setAutoBreakConductor(false); });

			Element *left = place(m_electrical, QPointF(0, y));
			Element *right = place(m_electrical, QPointF(200, y));
			QVERIFY(left && right);
			Terminal *left_end = left->terminals().at(1);
			Terminal *right_end = right->terminals().at(0);
			auto *wire = new Conductor(left_end, right_end);
			m_folio->addItem(wire);

			const ElementsLocation symbols[] = {m_electrical_signal, m_signal_electrical,
							    m_electrical};
			Element *put = place(symbols[symbol], QPointF(100, y));
			QVERIFY(put);
			Terminal *west = put->terminals().at(0);
			Terminal *east = put->terminals().at(1);
			auto *step = new QUndoCommand();
			QList<Conductor *> handled;
			QSet<Terminal *> used;
			autoBreakConductors(m_folio, put, step, handled, used);
			m_folio->undoStack().push(step);

			if (symbol == 2) {
					// cut: each side joined to the end of the wire it faces
				QVERIFY(joined(west, left_end));
				QVERIFY(joined(east, right_end));
				QVERIFY(!joined(left_end, right_end));
				return;
			}
				// left whole, the symbol joined to nothing
			QVERIFY(joined(left_end, right_end));
			QVERIFY(west->conductors().isEmpty());
			QVERIFY(east->conductors().isEmpty());
		}

			// The lasso joins the terminals it surrounds, never two media,
			// even when the terminal it would join the others to, on the
			// symbol furthest left, is of another medium
		void theLassoNeverJoinsTwoMedia()
		{
			Element *electrical = place(m_electrical, QPointF(0, 1700));
			Element *pipe = place(m_pipe, QPointF(100, 1700));
			Element *pipe_too = place(m_pipe, QPointF(200, 1700));
			QVERIFY(electrical && pipe && pipe_too);
			Terminal *wire_end = electrical->terminals().at(1);
			Terminal *nozzle = pipe->terminals().at(0);
			Terminal *nozzle_east = pipe->terminals().at(1);
			Terminal *other_nozzle = pipe_too->terminals().at(0);

				// from x 5 to 195: the electrical terminal at x 10 and the
				// three nozzles at x 90, 110 and 190
			ConductorCreator::create(m_folio, QPolygonF(QRectF(5, 1695, 190, 10)));
			QVERIFY(wire_end->conductors().isEmpty());
				// of the three nozzles, two are joined: each takes one pipe
			int ends = 0;
			for (Terminal *t : {nozzle, nozzle_east, other_nozzle}) {
				QVERIFY(t->conductors().size() <= 1);
				for (const Conductor *c : t->conductors()) {
					QVERIFY(across(c, t)->sameMediumAs(t));
					++ends;
				}
			}
			QCOMPARE(ends, 2);
		}

			// Two media in one lasso: each is joined apart, and the lasso
			// undoes as one step
		void theLassoJoinsEachMediumApartInOneStep()
		{
			Element *electrical = place(m_electrical, QPointF(0, 3000));
			Element *electrical_too = place(m_electrical, QPointF(100, 3000));
			Element *pipe = place(m_pipe, QPointF(0, 3100));
			Element *pipe_too = place(m_pipe, QPointF(100, 3100));
			QVERIFY(electrical && electrical_too && pipe && pipe_too);
			Terminal *a = electrical->terminals().at(1);
			Terminal *b = electrical_too->terminals().at(0);
			Terminal *c = pipe->terminals().at(1);
			Terminal *d = pipe_too->terminals().at(0);

			QUndoStack &stack = m_folio->undoStack();
			const int before = stack.count();
			ConductorCreator::create(m_folio, QPolygonF(QRectF(5, 2995, 90, 110)));
			QVERIFY(joined(a, b));
			QVERIFY(joined(c, d));
			QVERIFY(a->conductors().size() == 1 && c->conductors().size() == 1);
			QCOMPARE(stack.count(), before + 1);
			stack.undo();
			QVERIFY(a->conductors().isEmpty() && c->conductors().isEmpty());
			stack.redo();
		}

			// Removing a symbol whose terminal held two wires joins their
			// other ends, as before, but never two media: they had been
			// joined by hand. Each medium is joined apart, to its own
			// terminal furthest left, even when the terminal furthest left
			// of all is of another medium
		void removingASymbolNeverJoinsTwoMedia_data()
		{
			QTest::addColumn<bool>("pipe_left");
			QTest::addColumn<bool>("pipe_below");
			QTest::addColumn<bool>("with_right");
			QTest::newRow("electrical and pipe")     << false << true  << false;
			QTest::newRow("two electrical")          << false << false << false;
			QTest::newRow("pivot of another medium") << true  << false << true;
		}

		void removingASymbolNeverJoinsTwoMedia()
		{
			QFETCH(bool, pipe_left);
			QFETCH(bool, pipe_below);
			QFETCH(bool, with_right);
			static int row = 0;
			const qreal x = 400 * row++;
			Element *left = place(pipe_left ? m_pipe : m_electrical, QPointF(x, 1900));
			Element *middle = place(m_electrical, QPointF(x + 100, 1900));
			Element *below = place(pipe_below ? m_pipe : m_electrical, QPointF(x + 100, 2000));
			QVERIFY(left && middle && below);
			Terminal *hub = middle->terminals().at(0);
			Terminal *left_end = left->terminals().at(1);
			Terminal *below_end = below->terminals().at(0);
			DiagramContent content;
			content.m_elements << middle;
			for (Terminal *end : {left_end, below_end}) {
				auto *wire = new Conductor(end, hub);
				m_folio->addItem(wire);
				content.m_other_conductors << wire;
			}
			Terminal *right_end = nullptr;
			if (with_right) {
				Element *right = place(m_electrical, QPointF(x + 200, 1900));
				QVERIFY(right);
				right_end = right->terminals().at(0);
				auto *wire = new Conductor(right_end, hub);
				m_folio->addItem(wire);
				content.m_other_conductors << wire;
			}

			m_folio->undoStack().push(new DeleteQGraphicsItemCommand(m_folio, content));
			QCOMPARE(joined(left_end, below_end), pipe_left == pipe_below);
			if (with_right) {
					// the two electrical ends, the pipe left alone
				QVERIFY(joined(below_end, right_end));
				QVERIFY(left_end->conductors().isEmpty());
			}
		}

			// A script is told why two terminals are not joined
	void aScriptIsToldWhy()
	{
		Element *wire = place(m_electrical, QPointF(0, 2500));
		Element *valve = place(m_pipe, QPointF(200, 2500));
		Element *vessel = place(m_pipe, QPointF(400, 2500));
		QVERIFY(wire && valve && vessel);
		m_folio->addItem(new Conductor(valve->terminals().at(1), vessel->terminals().at(0)));
		QetScriptApi api(&m_project);
		QStringList log;
		api.setLive(&log);
		const int folio = m_project.folioIndex(m_folio);
		const auto refused = [&](Element *a, int i, Element *b, int j) {
			log.clear();
			return api.addConductor(folio, a->uuid().toString(), i, b->uuid().toString(), j)
					? QStringLiteral("joined") : log.join(QLatin1Char('\n'));
		};
		QVERIFY2(refused(wire, 1, valve, 0).contains(QStringLiteral("different media")), qPrintable(log.join(QString())));
		QVERIFY2(refused(vessel, 1, valve, 1).contains(QStringLiteral("a nozzle takes one pipe")), qPrintable(log.join(QString())));
	}

		// A project saved and opened again: its placed symbols keep the
			// medium of each terminal
		void aSavedProjectKeepsTheMediaOfItsTerminals()
		{
			const auto count = [](Diagram *folio) {
				QMap<int, int> media;
				for (Element *e : folio->elements())
					for (Terminal *t : e->terminals())
						++media[int(t->medium())];
				return media;
			};
			const QMap<int, int> before = count(m_folio);
			QVERIFY(before.value(TerminalData::Pipe) > 0);

			QTemporaryDir dir;
			QVERIFY(dir.isValid());
			const QString path = dir.filePath(QStringLiteral("media.qet"));
			QFile file(path);
			QVERIFY(file.open(QIODevice::WriteOnly));
			file.write(m_project.toXml().toByteArray());
			file.close();

			QETProject reopened(path);
			QCOMPARE(reopened.state(), QETProject::Ok);
			QCOMPARE(reopened.folios().size(), 1);
			Diagram *folio = reopened.folios().first();
			folio->ensureLoaded();
			QCOMPARE(count(folio), before);
		}

			// Every format keeps the medium of the terminals (fixture: two
			// pumps with nozzles, an electrical and a signal terminal). Its
			// wiring rules hold refuse_mixed_media, a setting of an older
			// version: the project opens all the same, its other rules kept
		void everyFormatKeepsTheMedia_data()
		{
			QTest::addColumn<QString>("file");
			for (const char *ext : {"qet", "qetz", "qetdb"})
				QTest::newRow(ext) << QStringLiteral("medium.") + QLatin1String(ext);
		}

		void everyFormatKeepsTheMedia()
		{
			QFETCH(QString, file);
			const auto check = [](QETProject &project) {
				QCOMPARE(project.state(), QETProject::Ok);
				QVERIFY(project.projectWiringRules().own);
				QCOMPARE(project.folios().size(), 1);
				Diagram *folio = project.folios().first();
				folio->ensureLoaded();
				QMap<int, int> media;
				for (Element *e : folio->elements())
					for (Terminal *t : e->terminals())
						++media[int(t->medium())];
				QCOMPARE(media.value(TerminalData::Electrical), 2);
				QCOMPARE(media.value(TerminalData::Pipe), 4);
				QCOMPARE(media.value(TerminalData::Signal), 2);
			};

			QTemporaryDir dir;
			QVERIFY(dir.isValid());
				//a copy: saving never touches the fixture
			const QString copy = dir.filePath(QStringLiteral("copy.qet"));
			QVERIFY(QFile::copy(QFINDTESTDATA("fixtures/terminal_medium.qet"), copy));
			const QString path = dir.filePath(file);
			{
				QETProject project(copy);
				check(project);
				if (QTest::currentTestFailed()) return;
				project.setFilePath(path);
				QVERIFY(project.write().isOk());
			}
			QETProject again(path);
			check(again);
		}
};

QET_APP_TEST_MAIN(tst_terminalmedium)
#include "tst_terminalmedium.moc"
