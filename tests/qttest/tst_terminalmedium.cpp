// SPDX-License-Identifier: GPL-2.0-or-later
#include "qetapptest.h"

#include "diagram.h"
#include "editor/elementscene.h"
#include "editor/graphicspart/partterminal.h"
#include "editor/ui/qetelementeditor.h"
#include "editor/ui/terminaleditor.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "factory/elementfactory.h"
#include "properties/terminaldata.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"

#include <QComboBox>
#include <QDomDocument>
#include <QFile>
#include <QGraphicsObject>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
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

	QETProject m_project;
	Diagram *m_folio = nullptr;
	ElementsLocation m_electrical, m_pipe;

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
};

QET_APP_TEST_MAIN(tst_terminalmedium)
#include "tst_terminalmedium.moc"
