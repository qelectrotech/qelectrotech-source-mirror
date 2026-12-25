// SPDX-License-Identifier: GPL-2.0-or-later
#include "qetapptest.h"

#include "autobreakconductor.h"
#include "autoconnect.h"
#include "autoNum/numerotationcontext.h"
#include "conductorautonumerotation.h"
#include "conductorproperties.h"
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "diagramcontent.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "elementsmover.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "qetresult.h"
#include "undocommand/deleteqgraphicsitemcommand.h"
#include "ui/formulaassistantdialog.h"
#include "ui/potentialselectordialog.h"
#include "undocommand/linkelementcommand.h"
#include "utils/conductorcreator.h"
#include "wiringrules.h"

#include <QApplication>
#include <QDialogButtonBox>
#include <QDomDocument>
#include <QFile>
#include <QRadioButton>
#include <QScopeGuard>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QUndoCommand>

/**
	The medium a conductor carries: electrical, as every conductor was, or a
	pipe, a signal, with the words of the terminals. A conductor takes it
	from the terminal it starts from, keeps it whatever properties are
	applied to it afterwards, and saves it only when it is not electrical;
	opening a file keeps what the file says. Only an electrical conductor has
	a potential, and a wire number.
*/
class tst_conductormedium : public QObject
{
	Q_OBJECT

	QETProject m_project;
	Diagram *m_folio = nullptr;
	qreal m_next_y = 0;

		/// A symbol 40 x 40 of the project with a terminal west and one
		/// east, both of @p medium ("" for electrical)
	Element *symbol(const QPointF &at, const QString &medium,
					const QString &link_type = QStringLiteral("simple"))
	{
		auto *collection = m_project.embeddedElementCollection();
		const QString name = (medium.isEmpty() ? QStringLiteral("wire") : medium)
				+ QLatin1Char('_') + link_type;
		const QString file = QStringLiteral("import/%1.elmt").arg(name);
		if (!collection->exist(file)) {
			QDomDocument definition;
			definition.setContent(QStringLiteral(
				"<definition version=\"0.100.0\" type=\"element\" link_type=\"%5\" "
				"width=\"40\" height=\"40\" hotspot_x=\"20\" hotspot_y=\"20\">"
				"<uuid uuid=\"%1\"/><names><name lang=\"en\">S</name></names><description>"
				"<line x1=\"-10\" y1=\"0\" x2=\"10\" y2=\"0\"/>"
				"<terminal name=\"N1\" x=\"-10\" y=\"0\" orientation=\"w\" uuid=\"%2\"%4/>"
				"<terminal name=\"N2\" x=\"10\" y=\"0\" orientation=\"e\" uuid=\"%3\"%4/>"
				"</description></definition>")
					.arg(QUuid::createUuid().toString(), QUuid::createUuid().toString(),
						 QUuid::createUuid().toString(),
						 medium.isEmpty() ? QString() : QStringLiteral(" medium=\"%1\"").arg(medium),
						 link_type));
			if (!collection->addElementDefinition(QStringLiteral("import"), name,
												  definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://") + file, &m_project), nullptr, &state);
		if (!element || state) return nullptr;
		m_folio->addItem(element);
		element->setPos(at);
		return element;
	}

	static Terminal *west(Element *e) {return e->terminals().at(0);}
	static Terminal *east(Element *e) {return e->terminals().at(1);}

	Conductor *draw(Terminal *from, Terminal *to)
	{
		auto *conductor = new Conductor(from, to);
		m_folio->addItem(conductor);
		return conductor;
	}

		/// A conductor drawn between two new symbols, on a row of their own
	Conductor *drawBetween(const QString &from, const QString &to)
	{
		m_next_y += 100;
		Element *a = symbol({0, m_next_y}, from);
		Element *b = symbol({200, m_next_y}, to);
		return a && b ? draw(east(a), west(b)) : nullptr;
	}

	static void setText(Conductor *conductor, const QString &text)
	{
		ConductorProperties properties = conductor->properties();
		properties.text = text;
		conductor->setProperties(properties);
	}

		/// Wires drawn on the folio are numbered W1, W2...
	void numberTheWires()
	{
		NumerotationContext rule;
		rule.addValue(QStringLiteral("string"), QStringLiteral("W"));
		rule.addValue(QStringLiteral("unit"), 1, 1, 1);
		m_project.addConductorAutoNum(QStringLiteral("wires"), rule);
		m_project.setCurrentConductorAutoNum(QStringLiteral("wires"));
		m_folio->setConductorsAutonumName(QStringLiteral("wires"));
	}

	static QDomElement saved(Conductor *conductor, QDomDocument &doc)
	{
		QHash<Terminal *, int> ids;
		return conductor->toXml(doc, ids, {});
	}

	private slots:
		void initTestCase()
		{
			m_folio = m_project.addNewDiagram();
			QVERIFY(m_folio);
		}

		void thePropertiesWriteTheMediumOnlyWhenNotElectrical()
		{
			QDomDocument doc;
			ConductorProperties electrical;
			QDomElement e = doc.createElement(QStringLiteral("conductor"));
			electrical.toXml(e);
			QVERIFY(!e.hasAttribute(QStringLiteral("medium")));
				//As a file gives them: a second color never set comes back black
			electrical.fromXml(e);

			for (const auto medium : {TerminalData::Pipe, TerminalData::Signal}) {
				ConductorProperties written = electrical;
				written.m_medium = medium;
				QVERIFY(written != electrical);
				QDomElement w = doc.createElement(QStringLiteral("conductor"));
				written.toXml(w);
				QCOMPARE(w.attribute(QStringLiteral("medium")), TerminalData::mediumToString(medium));
				ConductorProperties read;
				read.fromXml(w);
				QCOMPARE(read.m_medium, medium);
				QVERIFY(read == written);
					//Read again from a wire, they are those of a wire
				read.fromXml(e);
				QVERIFY(read == electrical);
			}
		}

		void aConductorTakesTheMediumOfTheTerminalItStartsFrom_data()
		{
			QTest::addColumn<QString>("from");
			QTest::addColumn<QString>("to");
			QTest::addColumn<int>("expected");
			const QString wire, pipe = QStringLiteral("pipe"), signal = QStringLiteral("signal");
			QTest::newRow("two electrical terminals") << wire << wire << int(TerminalData::Electrical);
			QTest::newRow("two nozzles") << pipe << pipe << int(TerminalData::Pipe);
			QTest::newRow("two signal terminals") << signal << signal << int(TerminalData::Signal);
			QTest::newRow("from a nozzle") << pipe << wire << int(TerminalData::Pipe);
			QTest::newRow("to a nozzle") << wire << pipe << int(TerminalData::Electrical);
		}

		void aConductorTakesTheMediumOfTheTerminalItStartsFrom()
		{
			QFETCH(QString, from);
			QFETCH(QString, to);
			QFETCH(int, expected);
			Conductor *conductor = drawBetween(from, to);
			QVERIFY(conductor);
			QCOMPARE(int(conductor->medium()), expected);
			QCOMPARE(int(conductor->properties().m_medium), expected);
			QCOMPARE(int(m_project.dataBase()->conductorProperties(conductor->uuid()).m_medium), expected);
		}

		/// The defaults of the folio, or the properties of any other wire,
		/// never change the medium; everything else is applied
		void otherPropertiesKeepTheMedium()
		{
			Conductor *pipe = drawBetween(QStringLiteral("pipe"), QStringLiteral("pipe"));
			Conductor *wire = drawBetween(QString(), QString());
			QVERIFY(pipe && wire);

			ConductorProperties others = m_folio->defaultConductorProperties;
			others.color = Qt::blue;
			QCOMPARE(others.m_medium, TerminalData::Electrical);
			pipe->setProperties(others);
			QCOMPARE(pipe->medium(), TerminalData::Pipe);
			QCOMPARE(pipe->properties().m_medium, TerminalData::Pipe);
			QCOMPARE(pipe->properties().color, QColor(Qt::blue));

			wire->setProperties(pipe->properties());
			QCOMPARE(wire->medium(), TerminalData::Electrical);
			QCOMPARE(wire->properties().color, QColor(Qt::blue));
		}

		/// Saved and read back with its medium. A conductor saved without one
		/// is electrical, even between two nozzles and with nothing but the
		/// defaults of its folio: opening a file changes nothing
		void theFileSaysTheMedium()
		{
			Conductor *pipe = drawBetween(QStringLiteral("pipe"), QStringLiteral("pipe"));
			QVERIFY(pipe);
			Terminal *from = pipe->terminal1, *to = pipe->terminal2;
			QDomDocument doc;
			QDomElement xml = saved(pipe, doc);
			QCOMPARE(xml.attribute(QStringLiteral("medium")), QStringLiteral("pipe"));

			const auto readAgain = [&](TerminalData::Medium expected) {
				Conductor *again = draw(from, to);
				QCOMPARE(again->medium(), TerminalData::Pipe);
				again->fromXml(xml);
				QCOMPARE(again->medium(), expected);
					//what the project keeps, and what it saves again
				QCOMPARE(again->properties().m_medium, expected);
				QDomDocument other;
				QCOMPARE(saved(again, other).attribute(QStringLiteral("medium")),
						 xml.attribute(QStringLiteral("medium")));
				m_folio->removeItem(again);
				delete again;
			};
			m_folio->removeItem(pipe);
			delete pipe;
			readAgain(TerminalData::Pipe);
			if (QTest::currentTestFailed()) return;
			xml.removeAttribute(QStringLiteral("medium"));
			readAgain(TerminalData::Electrical);
		}

		/// A pipe drawn before pipes left the fields of wires alone may have
		/// some: opened, changed and saved, it keeps them, and takes no other
		void aPipeKeepsTheWireFieldsOfItsFile()
		{
			Conductor *wire = drawBetween(QString(), QString());
			Conductor *pipe = drawBetween(QStringLiteral("pipe"), QStringLiteral("pipe"));
			QVERIFY(wire && pipe);
			ConductorProperties fields = wire->properties();
			fields.m_function = QStringLiteral("feed");
			fields.m_wire_section = QStringLiteral("2.5");
			fields.m_tension_protocol = QStringLiteral("24V");
			fields.m_bus = QStringLiteral("B1");
			fields.m_end_labels = true;
			wire->setProperties(fields);
			pipe->setProperties(fields);
			QVERIFY(pipe->properties().m_function.isEmpty());

			QDomDocument doc;
			QDomElement xml = saved(wire, doc);
			xml.setAttribute(QStringLiteral("medium"), QStringLiteral("pipe"));
			const auto check = [&] {
				QDomDocument again;
				const QDomElement now = saved(pipe, again);
				const QDomNamedNodeMap attributes = xml.attributes();
				for (const char *name : {"function", "conductor_section", "tension_protocol", "bus"}) {
					const QString key = QString::fromLatin1(name);
					QVERIFY2(!xml.attribute(key).isEmpty(), name);
					QCOMPARE(now.attribute(key), xml.attribute(key));
				}
				QCOMPARE(pipe->medium(), TerminalData::Pipe);
				QVERIFY(pipe->properties().m_end_labels);
				QCOMPARE(m_project.dataBase()->conductorProperties(pipe->uuid()).m_function,
						 QStringLiteral("feed"));
			};
			QVERIFY(pipe->fromXml(xml));
			check();
			if (QTest::currentTestFailed()) return;

			ConductorProperties others = m_folio->defaultConductorProperties;
			others.color = Qt::blue;
			others.m_function = QStringLiteral("other");
			pipe->setProperties(others);
			QCOMPARE(pipe->properties().color, QColor(Qt::blue));
			check();
		}

		void aWireIsSavedAsBefore()
		{
			Conductor *wire = drawBetween(QString(), QString());
			QVERIFY(wire);
			QDomDocument doc;
			QVERIFY(!saved(wire, doc).hasAttribute(QStringLiteral("medium")));
		}

		/// The three formats keep the medium of the wires: a pipe, a signal,
		/// a wire, and a wire saved between two nozzles
		void theProjectKeepsTheMediumOfItsWires_data()
		{
			QTest::addColumn<QString>("file");
			for (const char *ext : {"qet", "qetz", "qetdb"})
				QTest::newRow(ext) << QStringLiteral("again.%1").arg(QLatin1String(ext));
		}

		void theProjectKeepsTheMediumOfItsWires()
		{
			QFETCH(QString, file);
			const auto check = [](QETProject &project) {
				QCOMPARE(project.state(), QETProject::Ok);
				QCOMPARE(project.folios().size(), 1);
				const auto uuid = [](int n) {
					return QUuid(QStringLiteral("{a7c0c0de-0203-4c1e-9e57-3f0d0f0a7a0%1}").arg(n));
				};
				const QHash<QUuid, TerminalData::Medium> expected {
					{uuid(1), TerminalData::Pipe}, {uuid(2), TerminalData::Signal},
					{uuid(3), TerminalData::Electrical}, {uuid(4), TerminalData::Electrical}};
				const auto stored = [&]() {
					for (auto it = expected.cbegin() ; it != expected.cend() ; ++it)
						QCOMPARE(project.dataBase()->conductorProperties(it.key()).m_medium, it.value());
				};
					//before its folio is built, then after
				stored();
				if (QTest::currentTestFailed()) return;
				Diagram *folio = project.folios().first();
				folio->ensureLoaded();
				QCOMPARE(folio->conductors().size(), expected.size());
				for (Conductor *c : folio->conductors())
					QCOMPARE(c->medium(), expected.value(c->uuid()));
				stored();
			};

			QTemporaryDir dir;
			QVERIFY(dir.isValid());
				//a copy: saving never touches the fixture
			const QString copy = dir.filePath(QStringLiteral("copy.qet"));
			QVERIFY(QFile::copy(QFINDTESTDATA("fixtures/conductor_medium.qet"), copy));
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

		/// Two conductors on one terminal: one potential for two wires, none
		/// for two pipes or two signals
		void onlyWiresHaveAPotential_data()
		{
			QTest::addColumn<QString>("medium");
			QTest::newRow("wires") << QString();
			QTest::newRow("pipes") << QStringLiteral("pipe");
			QTest::newRow("signals") << QStringLiteral("signal");
		}

		void onlyWiresHaveAPotential()
		{
			QFETCH(QString, medium);
			m_next_y += 100;
			Element *a = symbol({0, m_next_y}, medium);
			Element *b = symbol({200, m_next_y}, medium);
			Element *c = symbol({400, m_next_y}, medium);
			QVERIFY(a && b && c);
			Conductor *one = draw(east(a), west(b));
			Conductor *two = draw(west(b), west(c));
			const bool wires = medium.isEmpty();
			QCOMPARE(one->relatedPotentialConductors(),
					 wires ? QSet<Conductor *>{two} : QSet<Conductor *>());
			QCOMPARE(two->relatedPotentialConductors(false),
					 wires ? QSet<Conductor *>{one} : QSet<Conductor *>());

				//The project database says the same
			projectDataBase *db = m_project.dataBase();
			const auto groups = db->potentialGroups();
			QCOMPARE(groups.group_of.contains(one->uuid()), wires);
			QCOMPARE(groups.group_of.contains(two->uuid()), wires);
			const auto potential = db->potentialWires(one->uuid());
			QCOMPARE(potential.has_value(), wires);
			if (wires)
				QCOMPARE(*potential, (QSet<QUuid>{one->uuid(), two->uuid()}));

				//and so do the views made from it
			QString error;
			QSqlQuery query = db->newQuery(QStringLiteral(
				"SELECT (SELECT COUNT(*) FROM potential_member WHERE wire_uuid = '%1'), "
				"(SELECT COUNT(*) FROM potential_view WHERE potential_key IN ('%1', '%2'))")
					.arg(one->uuid().toString(), two->uuid().toString()), &error);
			QVERIFY2(error.isEmpty() && query.next(), qPrintable(error));
			QCOMPARE(query.value(0).toInt(), wires ? 1 : 0);
			QCOMPARE(query.value(1).toInt(), wires ? 1 : 0);
		}

		/// The potential of a wire goes from wire to wire as before, never
		/// through a pipe that ends on the same terminal
		void aPotentialNeverGoesThroughAPipe()
		{
			m_next_y += 100;
			Element *e1 = symbol({0, m_next_y}, QString());
			Element *e2 = symbol({200, m_next_y}, QString());
			Element *e3 = symbol({400, m_next_y}, QString());
			Element *p = symbol({600, m_next_y}, QStringLiteral("pipe"));
			Element *e4 = symbol({800, m_next_y}, QString());
			QVERIFY(e1 && e2 && e3 && p && e4);
				//Two wires meet on hub, where a pipe drawn from a nozzle ends
				//too; a third wire ends on that nozzle
			Terminal *hub = west(e2);
			Conductor *w1 = draw(east(e1), hub);
			Conductor *w2 = draw(hub, west(e3));
			Conductor *pipe = draw(west(p), hub);
			Conductor *w3 = draw(west(e4), west(p));
			QCOMPARE(pipe->medium(), TerminalData::Pipe);
			QCOMPARE(w3->medium(), TerminalData::Electrical);

			QCOMPARE(w1->relatedPotentialConductors(), QSet<Conductor *>{w2});
			QCOMPARE(w2->relatedPotentialConductors(), QSet<Conductor *>{w1});
			QVERIFY(w3->relatedPotentialConductors().isEmpty());
			QVERIFY(pipe->relatedPotentialConductors().isEmpty());

			projectDataBase *db = m_project.dataBase();
			const auto of_w1 = db->potentialWires(w1->uuid());
			QVERIFY(of_w1.has_value());
			QCOMPARE(*of_w1, (QSet<QUuid>{w1->uuid(), w2->uuid()}));
			const auto of_w3 = db->potentialWires(w3->uuid());
			QVERIFY(of_w3.has_value());
			QCOMPARE(*of_w3, QSet<QUuid>{w3->uuid()});
			QVERIFY(!db->potentialWires(pipe->uuid()).has_value());
		}

		/// A .qetdb read by itself gives the project's answer: the two wires
		/// have a potential, the pipe and the signal none
		void aSavedDatabaseKnowsWhatHasAPotential()
		{
			QTemporaryDir dir;
			QVERIFY(dir.isValid());
			const QString copy = dir.filePath(QStringLiteral("copy.qet"));
			QVERIFY(QFile::copy(QFINDTESTDATA("fixtures/conductor_medium.qet"), copy));
			const QString path = dir.filePath(QStringLiteral("saved.qetdb"));
			const auto wires = [](const projectDataBase::PotentialGroups &groups) {
				QStringList uuids;
				for (auto it = groups.group_of.cbegin() ; it != groups.group_of.cend() ; ++it)
					uuids << it.key().toString();
				uuids.sort();
				return uuids;
			};
			const QStringList expected {QStringLiteral("{a7c0c0de-0203-4c1e-9e57-3f0d0f0a7a03}"),
										QStringLiteral("{a7c0c0de-0203-4c1e-9e57-3f0d0f0a7a04}")};
			{
				QETProject project(copy);
				QCOMPARE(project.state(), QETProject::Ok);
				QCOMPARE(wires(project.dataBase()->potentialGroups()), expected);
				project.setFilePath(path);
				QVERIFY(project.write().isOk());
			}
			const QString name = QStringLiteral("tst_conductormedium_file");
			{
				QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
				db.setDatabaseName(path);
				QVERIFY(db.open());
				QCOMPARE(wires(projectDataBase::potentialGroupsOf(db)), expected);
				db.close();
			}
			QSqlDatabase::removeDatabase(name);
		}

		/// A wire number is for a wire: a pipe or a signal takes none, new or
		/// asked for again, and leaves the counter where it was
		void onlyWiresTakeAWireNumber()
		{
			numberTheWires();
			QVERIFY(ConductorAutoNumerotation::isActive(m_folio));

			for (const QString &medium : {QStringLiteral("pipe"), QStringLiteral("signal")}) {
				Conductor *line = drawBetween(medium, medium);
				QVERIFY(line);
				const ConductorProperties before = line->properties();
				QUndoCommand undo;
				ConductorAutoNumerotation(line, m_folio, &undo).numerate();
				ConductorAutoNumerotation(line, m_folio, &undo).numerateAnew({}, {});
				QCOMPARE(undo.childCount(), 0);
				QVERIFY(line->properties() == before);
			}

			Conductor *wire = drawBetween(QString(), QString());
			QVERIFY(wire);
			QUndoCommand undo;
			ConductorAutoNumerotation(wire, m_folio, &undo).numerate();
			QCOMPARE(wire->properties().text, QStringLiteral("W1"));
			ConductorAutoNumerotation(wire, m_folio, &undo).numerateAnew({}, {});
			QCOMPARE(wire->properties().text, QStringLiteral("W2"));
		}

		/// A symbol dropped on a line cuts it in two pieces which keep its
		/// properties; only the number of a wire is worth a question
		void aCutLineKeepsItsProperties_data()
		{
			QTest::addColumn<QString>("medium");
			QTest::newRow("wire") << QString();
			QTest::newRow("pipe") << QStringLiteral("pipe");
			QTest::newRow("signal") << QStringLiteral("signal");
		}

		void aCutLineKeepsItsProperties()
		{
			QFETCH(QString, medium);
			m_project.setAutoBreakConductor(true);
			Conductor *line = drawBetween(medium, medium);
			QVERIFY(line);
			ConductorProperties properties = line->properties();
			properties.text = QStringLiteral("L100");
			properties.color = Qt::blue;
			properties.m_function = QStringLiteral("feed");
			line->setProperties(properties);
			Element *valve = symbol({100, m_next_y}, medium);
			QVERIFY(valve);

			auto *step = new QUndoCommand(QStringLiteral("cut"));
			QList<Conductor *> handled;
			QSet<Terminal *> used;
			QList<BrokenConductor> broken;
			autoBreakConductors(m_folio, valve, step, handled, used, &broken);
			QCOMPARE(handled, QList<Conductor *>{line});
			QCOMPARE(broken.size(), medium.isEmpty() ? 1 : 0);
			m_folio->undoStack().push(step);
			m_folio->undoStack().undo();
			QCOMPARE(line->scene(), static_cast<QGraphicsScene *>(m_folio));
			QCOMPARE(line->properties().text, QStringLiteral("L100"));
			QVERIFY(west(valve)->conductors().isEmpty());
			m_folio->undoStack().redo();
			for (Terminal *side : {west(valve), east(valve)}) {
				QCOMPARE(side->conductors().size(), 1);
				const Conductor *piece = side->conductors().first();
				QCOMPARE(piece->medium(), line->medium());
				QCOMPARE(piece->properties().text, QStringLiteral("L100"));
				QCOMPARE(piece->properties().color, QColor(Qt::blue));
				QCOMPARE(piece->properties().m_function, medium.isEmpty() ? QStringLiteral("feed") : QString());
			}
		}

		/// A valve which has a pipe on one side, put on another line: a nozzle
		/// takes one pipe, so the line is left whole
		void aConnectedNozzleCutsNoLine_data()
		{
			QTest::addColumn<int>("side");
			QTest::newRow("free valve") << -1;
			QTest::newRow("west nozzle connected") << 0;
			QTest::newRow("east nozzle connected") << 1;
		}

		void aConnectedNozzleCutsNoLine()
		{
			QFETCH(int, side);
			m_project.setAutoBreakConductor(true);
			const QString pipe = QStringLiteral("pipe");
			Conductor *line = drawBetween(pipe, pipe);
			QVERIFY(line);
			Terminal *from = line->terminal1, *to = line->terminal2;
			Element *valve = symbol({100, m_next_y}, pipe);
			m_next_y += 100;
			Element *vessel = symbol({100, m_next_y}, pipe);
			QVERIFY(valve && vessel);
			if (side >= 0)
				draw(valve->terminals().at(side), west(vessel));

			auto *step = new QUndoCommand(QStringLiteral("cut"));
			QList<Conductor *> handled;
			QSet<Terminal *> used;
			autoBreakConductors(m_folio, valve, step, handled, used);
			m_folio->undoStack().push(step);
			QCOMPARE(handled.isEmpty(), side >= 0);
			QCOMPARE(from->conductors().size(), 1);
			QCOMPARE(from->conductors() == to->conductors(), side >= 0);
			for (int i : {0, 1})
				QCOMPARE(valve->terminals().at(i)->conductors().size(),
						 side < 0 || side == i ? 1 : 0);
		}

		/// Two pipes on one nozzle, from an older file, pass over a valve
		/// put there: a nozzle of the valve never takes both
		void twoPipesOfOneNozzleAreNotJoinedToOneNozzle()
		{
			const QString pipe = QStringLiteral("pipe");
			m_project.setAutoBreakConductor(true);
			Conductor *line = drawBetween(pipe, pipe);
			Element *farther = symbol({-200, m_next_y}, pipe);
			QVERIFY(line && farther);
			draw(east(farther), line->terminal2);
			QCOMPARE(line->terminal2->conductors().size(), 2);
			Element *valve = symbol({100, m_next_y}, pipe);
			QVERIFY(valve);

			auto *step = new QUndoCommand(QStringLiteral("cut"));
			QList<Conductor *> handled;
			QSet<Terminal *> used;
			autoBreakConductors(m_folio, valve, step, handled, used);
			m_folio->undoStack().push(step);
			QVERIFY(west(valve)->conductors().size() <= 1);
			QVERIFY(east(valve)->conductors().size() <= 1);
		}

		/// The lasso, and a script: pipes take no wire number, move no
		/// counter and leave no potential to choose; a wire takes the
		/// properties of the wires of its terminal, never those of a pipe
		void theLassoNumbersOnlyWires()
		{
			numberTheWires();
			const QString pipe = QStringLiteral("pipe");
			const auto lasso = [this](const QList<Element *> &symbols) {
				QList<Terminal *> terminals;
				for (Element *e : symbols) terminals << west(e);
				ConductorCreator creator(m_folio, terminals);
				return west(symbols.last())->conductors().value(0);
			};
			const auto row = [this](const QString &medium) {
				m_next_y += 100;
				return QList<Element *>{symbol({0, m_next_y}, medium), symbol({200, m_next_y}, medium)};
			};
			const auto nextNumber = [&]() {return lasso(row(QString()))->properties().text;};

			const QString before = nextNumber();
			QVERIFY(before.startsWith(QLatin1Char('W')));
			Conductor *line = lasso(row(pipe));
			QVERIFY(line);
			QCOMPARE(line->medium(), TerminalData::Pipe);
			QVERIFY(line->properties() == ConductorProperties::defaultsFor(
						TerminalData::Pipe, m_folio->defaultConductorProperties));
			QCOMPARE(nextNumber(), QStringLiteral("W%1").arg(before.mid(1).toInt() + 1));

				//Two pipes that differ: nothing to choose
			QList<Terminal *> nozzles;
			for (const char *text : {"L1", "L2"}) {
				Conductor *c = drawBetween(pipe, pipe);
				ConductorProperties p = c->properties();
				p.text = QString::fromLatin1(text);
				c->setProperties(p);
				nozzles << c->terminal2;
			}
			QVERIFY(!ConductorCreator::needsPotentialChoice(nozzles));

				//Nor between nozzles where wires end already: a pipe takes
				//nothing from them
			nozzles.clear();
			for (const char *text : {"X1", "X2"}) {
				Conductor *c = drawBetween(QString(), pipe);
				QCOMPARE(c->medium(), TerminalData::Electrical);
				ConductorProperties p = c->properties();
				p.text = QString::fromLatin1(text);
				c->setProperties(p);
				nozzles << c->terminal2;
			}
			QVERIFY(!ConductorCreator::needsPotentialChoice(nozzles));

				//A terminal with a pipe drawn first, then a wire
			m_next_y += 100;
			Element *hub = symbol({200, m_next_y}, QString());
			Conductor *first = draw(west(symbol({0, m_next_y}, pipe)), west(hub));
			Conductor *second = draw(west(symbol({400, m_next_y}, QString())), west(hub));
			for (auto [c, text] : {std::pair(first, "L3"), std::pair(second, "X7")}) {
				ConductorProperties p = c->properties();
				p.text = QString::fromLatin1(text);
				c->setProperties(p);
			}
			Conductor *added = lasso({hub, symbol({600, m_next_y}, QString())});
			QVERIFY(added);
			QCOMPARE(added->medium(), TerminalData::Electrical);
			QCOMPARE(added->properties().text, QStringLiteral("X7"));
		}

		/// Two terminals of different media, in any order: no conductor, no
		/// step to undo
		void twoMediaAreNotJoined()
		{
			const QStringList media {QString(), QStringLiteral("pipe"), QStringLiteral("signal")};
			for (const QString &left : media) {
				for (const QString &right : media) {
					m_next_y += 100;
					Terminal *a = east(symbol({0, m_next_y}, left));
					Terminal *b = west(symbol({200, m_next_y}, right));
					const int steps = m_folio->undoStack().count();
					ConductorCreator creator(m_folio, {a, b});
					QCOMPARE(a->isLinkedTo(b), left == right);
					if (left != right) QCOMPARE(m_folio->undoStack().count(), steps);
				}
			}
		}

		/// Three valves in line, all their nozzles in the lasso: a pipe from
		/// each valve to the next, none across a valve, one on each nozzle
		void theLassoFollowsALineOfPipes()
		{
			m_next_y += 100;
			const QString pipe = QStringLiteral("pipe");
			Element *a = symbol({0, m_next_y}, pipe);
			Element *b = symbol({200, m_next_y}, pipe);
			Element *c = symbol({400, m_next_y}, pipe);
			QVERIFY(a && b && c);
			ConductorCreator::create(m_folio, QPolygonF(QRectF(-20, m_next_y - 5, 440, 10)));
			QVERIFY(west(a)->conductors().isEmpty());
			QVERIFY(east(c)->conductors().isEmpty());
			for (const auto &[from, to] : {std::pair(a, b), std::pair(b, c)}) {
				QCOMPARE(east(from)->conductors().size(), 1);
				QCOMPARE(west(to)->conductors(), east(from)->conductors());
			}

				//Again: every nozzle between two valves has its pipe, and one
				//valve alone has nowhere to go. No empty step to undo
			const int steps = m_folio->undoStack().count();
			ConductorCreator::create(m_folio, QPolygonF(QRectF(180, m_next_y - 5, 40, 10)));
			ConductorCreator(m_folio, {west(a), west(b), east(b)});
			Element *valve = symbol({200, m_next_y + 100}, pipe);
			ConductorCreator(m_folio, {west(valve), east(valve), west(b)});
			ConductorCreator::create(m_folio, QPolygonF(QRectF(180, m_next_y + 95, 40, 10)));
			QVERIFY(valve->conductors().isEmpty());
			QCOMPARE(m_folio->undoStack().count(), steps);
			m_next_y += 100;

				//Two nozzles of one symbol asked for by name are joined, as by hand
			ConductorCreator(m_folio, {west(a), east(symbol({600, m_next_y}, pipe))});
			QCOMPARE(west(a)->conductors().size(), 1);
			Element *vessel = symbol({800, m_next_y}, pipe);
			ConductorCreator(m_folio, {west(vessel), east(vessel)});
			QCOMPARE(west(vessel)->conductors().size(), 1);
		}

		/// A valve in the middle has its pipe on both sides: the lasso joins
		/// the ones before and after it, past its nozzles
		void theLassoPassesOverConnectedNozzles()
		{
			m_next_y += 200;
			const QString pipe = QStringLiteral("pipe");
			Element *a = symbol({0, m_next_y}, pipe);
			Element *b = symbol({200, m_next_y}, pipe);
			Element *c = symbol({400, m_next_y}, pipe);
			Element *below = symbol({200, m_next_y + 100}, pipe);
			QVERIFY(a && b && c && below);
			draw(west(b), west(below));
			draw(east(b), east(below));
			m_next_y += 100;
			ConductorCreator(m_folio, {east(a), west(b), east(b), west(c)});
			QCOMPARE(east(a)->conductors().size(), 1);
			QCOMPARE(east(a)->conductors(), west(c)->conductors());
			QCOMPARE(west(b)->conductors().size(), 1);
		}

		/// The pipes QElectroTech draws between symbols which face each other,
		/// put there or moved there, take no default made for wires
		void aPipeDrawnAutomaticallyTakesNoWireDefault_data()
		{
			QTest::addColumn<bool>("moved");
			QTest::newRow("placed") << false;
			QTest::newRow("moved") << true;
		}

		void aPipeDrawnAutomaticallyTakesNoWireDefault()
		{
			QFETCH(bool, moved);
			const ConductorProperties before = m_folio->defaultConductorProperties;
			const bool auto_before = m_project.autoConductor();
			const auto restore = qScopeGuard([&] {
				m_folio->defaultConductorProperties = before;
				m_project.setAutoConductor(auto_before);
			});
			m_folio->defaultConductorProperties.text = QStringLiteral("W0");
			m_project.setAutoConductor(moved);
			for (const QString &medium : {QString(), QStringLiteral("pipe")}) {
				m_next_y += 200;
				Element *a = symbol({3000, m_next_y}, medium);
				Element *b = symbol({3200, m_next_y + (moved ? 50 : 0)}, medium);
				QVERIFY(a && b);
				if (moved) {
					m_folio->clearSelection();
					b->setSelected(true);
					ElementsMover &mover = m_folio->elementsMover();
					QVERIFY(mover.beginMovement(m_folio) > 0);
					mover.continueMovement(QPointF(0, -50));
					mover.endMovement();
				} else {
					auto *step = new QUndoCommand(QStringLiteral("join"));
					QCOMPARE(AutoConnect::connectOnce(m_folio, {b}, step), 1);
					m_folio->undoStack().push(step);
				}
				QCOMPARE(east(a)->conductors().size(), 1);
				QCOMPARE(east(a)->conductors(), west(b)->conductors());
					//The wire has the default, or the number of the folio
				QCOMPARE(east(a)->conductors().first()->properties().text.isEmpty(), !medium.isEmpty());
			}
		}

		/// A symbol removed: the two pipes of an older file on its nozzle
		/// become one; three cannot, a nozzle takes one pipe
		void theNozzlesOfARemovedSymbolTakeOnePipe()
		{
			for (const int pipes : {2, 3}) {
				m_next_y += 400;
				const QString pipe = QStringLiteral("pipe");
				Element *removed = symbol({400, m_next_y}, pipe);
				QVERIFY(removed);
				QList<Terminal *> ends;
				for (int i = 0 ; i < pipes ; ++i) {
					Element *other = symbol({100, m_next_y + 100 * i}, pipe);
					QVERIFY(other);
					ends << east(other);
					draw(ends.last(), west(removed));
				}
				DiagramContent content;
				content.m_elements << removed;
				content.m_other_conductors = removed->conductors();
				m_folio->undoStack().push(new DeleteQGraphicsItemCommand(m_folio, content));
				for (Terminal *end : std::as_const(ends))
					QCOMPARE(end->conductors().size(), pipes == 2 ? 1 : 0);
			}
		}

		/// Terminals of two media asked for together: those of the medium of
		/// the first are joined, the others left alone, all to one terminal or
		/// one after another (as when the project limits the wires of a terminal)
		void theFirstTerminalSaysTheMedium()
		{
			const auto reset = qScopeGuard([this] { m_project.setWiringRules(WiringRules::Settings()); });
			for (const int max_wires : {0, 2}) {
				WiringRules::Settings rules;
				rules.own = true;
				rules.max_wires = max_wires;
				m_project.setWiringRules(rules);
				for (const QString &other : {QStringLiteral("signal"), QStringLiteral("pipe")}) {
					m_next_y += 100;
					Element *left = symbol({0, m_next_y}, QString());
					Element *middle = symbol({200, m_next_y}, other);
					Element *right = symbol({400, m_next_y}, QString());
					QVERIFY(left && middle && right);
					ConductorCreator creator(m_folio, {west(left), west(middle), west(right)});
					QVERIFY(west(left)->isLinkedTo(west(right)));
					QCOMPARE(west(left)->conductors().size(), 1);
					QVERIFY(west(middle)->conductors().isEmpty());
				}
			}
		}

		/// The choice between two potentials is between those of the wires,
		/// whatever pipe was drawn first on the same terminal
		void aPotentialIsChosenAmongWires_data()
		{
			QTest::addColumn<QString>("link_type");
			QTest::newRow("on the same terminal") << QStringLiteral("simple");
			QTest::newRow("across a terminal element") << QStringLiteral("terminal");
			QTest::newRow("on the linked report") << QStringLiteral("next_report");
		}

		void aPotentialIsChosenAmongWires()
		{
			QFETCH(QString, link_type);
			m_next_y += 100;
			Element *left = symbol({200, m_next_y}, QString(), link_type);
			Element *right = symbol({400, m_next_y}, QString());
			QVERIFY(left && right);
			const auto wireAndPipeOn = [this](Terminal *for_pipe, Terminal *for_wire) {
				m_next_y += 100;
				setText(draw(west(symbol({0, m_next_y}, QStringLiteral("pipe"))), for_pipe),
						QStringLiteral("L8"));
				if (for_wire)
					setText(draw(west(symbol({600, m_next_y}, QString())), for_wire), QStringLiteral("X8"));
			};
			if (link_type == QLatin1String("simple")) {
				wireAndPipeOn(west(left), west(left));
			} else if (link_type == QLatin1String("terminal")) {
				wireAndPipeOn(west(left), east(left));
			} else {
				Element *other = symbol({800, m_next_y}, QString(), QStringLiteral("previous_report"));
				left->linkToElement(other);
				QVERIFY(!left->isFree());
				wireAndPipeOn(west(left), nullptr);
				wireAndPipeOn(west(other), west(other));
			}
			m_next_y += 100;
			setText(draw(west(right), west(symbol({600, m_next_y}, QString()))), QStringLiteral("X9"));

			Conductor *joining = draw(west(left), west(right));
			QCOMPARE(joining->medium(), TerminalData::Electrical);
			PotentialSelectorDialog dialog(joining);
			QStringList choices;
			for (const QRadioButton *choice : dialog.findChildren<QRadioButton *>())
				choices << choice->text();
			QCOMPARE(choices.size(), 2);
			QCOMPARE(choices.filter(QStringLiteral("X8")).size(), 1);
			QCOMPARE(choices.filter(QStringLiteral("X9")).size(), 1);
				//Looking changed nothing: the wire is still on its terminals
			QVERIFY(west(left)->conductors().contains(joining));
			QVERIFY(west(right)->conductors().contains(joining));
		}

		/// Two reports linked, each with a pipe drawn before its wire: the
		/// numbers of the wires are the ones that disagree, and are offered
		void linkedReportsLookAtTheirWires()
		{
			m_next_y += 100;
			Element *next = symbol({0, m_next_y}, QString(), QStringLiteral("next_report"));
			Element *previous = symbol({400, m_next_y}, QString(), QStringLiteral("previous_report"));
			QVERIFY(next && previous);
			int i = 0;
			for (Element *report : {next, previous}) {
				++i;
				m_next_y += 100;
				setText(draw(west(symbol({200, m_next_y}, QStringLiteral("pipe"))), west(report)),
						QStringLiteral("L7"));
				QVERIFY(!LinkElementCommand::reportLinkNeedsPotentialChoice(next, previous));
				setText(draw(west(symbol({600, m_next_y}, QString())), west(report)),
						QStringLiteral("X%1").arg(i));
			}
			QVERIFY(LinkElementCommand::reportLinkNeedsPotentialChoice(next, previous));

				//A formula that a folio report cannot carry on
			for (Conductor *c : next->conductors()) {
				if (c->medium() != TerminalData::Electrical) continue;
				ConductorProperties p = c->properties();
				p.m_formula = QStringLiteral("X1%id");
				c->setProperties(p);
			}

			next->linkToElement(previous);
			QVERIFY(!next->isFree());
			QUndoCommand undo;
			PotentialSelectorDialog dialog(next, &undo);
			QStringList choices;
			for (const QRadioButton *choice : dialog.findChildren<QRadioButton *>())
				choices << choice->text();
			QCOMPARE(choices.filter(QStringLiteral("X1")).size(), 1);
			QCOMPARE(choices.filter(QStringLiteral("X2")).size(), 1);
			QVERIFY(!next->isFree());

				//The formula typed in its place is for the wires
			bool asked = false;
			QTimer::singleShot(0, &dialog, [&asked] {
				auto *assistant = qobject_cast<FormulaAssistantDialog *>(QApplication::activeModalWidget());
				if (!assistant) return;
				asked = true;
				assistant->setFormula(QStringLiteral("N1"));
				assistant->accept();
			});
			emit dialog.findChild<QDialogButtonBox *>()->accepted();
			QVERIFY(asked);
			undo.redo();
			for (Element *report : {next, previous}) {
				QCOMPARE(report->conductors().size(), 2);
				for (const Conductor *c : report->conductors())
					QCOMPARE(c->properties().m_formula, c->medium() == TerminalData::Electrical
							? QStringLiteral("N1") : QString());
			}
		}

		/// Two folio reports are linked when they connect the same medium,
		/// and only then: a wire does not go on as a pipe on another folio.
		/// Two linked already, by an older version, stay so
		void reportsOfTwoMediaAreNeverLinked()
		{
			const QStringList media {QString(), QStringLiteral("pipe"), QStringLiteral("signal")};
			for (const QString &from : media) {
				for (const QString &to : media) {
					m_next_y += 100;
					Element *next = symbol({0, m_next_y}, from, QStringLiteral("next_report"));
					Element *previous = symbol({400, m_next_y}, to, QStringLiteral("previous_report"));
					QVERIFY(next && previous);
					QCOMPARE(LinkElementCommand::isLinkable(next, previous), from == to);
					QCOMPARE(LinkElementCommand::isLinkable(previous, next), from == to);
					next->linkToElement(previous);
					QVERIFY(!next->isFree());
					QVERIFY(LinkElementCommand::isLinkable(next, previous, true));
				}
			}
		}

		/// A file of an older version can hold a wire that ends on the
		/// terminal of a pipe: its number is still offered there
		void aWireOnAPipeTerminalOffersItsNumber()
		{
			m_next_y += 100;
			Element *one = symbol({0, m_next_y}, QString());
			Element *two = symbol({200, m_next_y}, QString());
			Element *vessel = symbol({400, m_next_y}, QStringLiteral("pipe"));
			QVERIFY(one && two && vessel);
			Conductor *there = draw(east(one), west(vessel));
			QCOMPARE(there->medium(), TerminalData::Electrical);
			setText(there, QStringLiteral("X8"));
			Element *three = symbol({200, m_next_y + 50}, QString());
			setText(draw(west(two), west(three)), QStringLiteral("X9"));
			PotentialSelectorDialog dialog(draw(west(two), west(vessel)));
			QStringList choices;
			for (const QRadioButton *choice : dialog.findChildren<QRadioButton *>())
				choices << choice->text().section(QStringLiteral("Number: "), 1);
			choices.sort();
			QCOMPARE(choices, QStringList({QStringLiteral("X8"), QStringLiteral("X9")}));
		}

		/// Two reports linked: which number to keep is asked for wires only
		void linkedReportsOfPipesAskNothing()
		{
			for (const QString &medium : {QString(), QStringLiteral("pipe"), QStringLiteral("signal")}) {
				Conductor *one = drawBetween(medium, medium);
				Conductor *two = drawBetween(medium, medium);
				QVERIFY(one && two);
				setText(one, QStringLiteral("L1"));
				setText(two, QStringLiteral("L2"));
				QCOMPARE(LinkElementCommand::reportLinkNeedsPotentialChoice(
							 one->terminal2->parentElement(), two->terminal1->parentElement()),
						 medium.isEmpty());
			}
		}

		/// A symbol removed: the wire drawn in its place takes the properties
		/// of the wire on its terminal, not those of a pipe drawn there first
		void theWireOfARemovedSymbolTakesNothingFromAPipe()
		{
			m_next_y += 100;
			Element *left = symbol({200, m_next_y}, QString());
			Element *removed = symbol({400, m_next_y}, QString());
			Element *right = symbol({600, m_next_y}, QString());
			Element *vessel = symbol({0, m_next_y}, QStringLiteral("pipe"));
			QVERIFY(left && removed && right && vessel);
			setText(draw(east(vessel), east(left)), QStringLiteral("L5"));
			setText(draw(east(left), west(removed)), QStringLiteral("X5"));
			setText(draw(west(removed), west(right)), QStringLiteral("X5"));
			DiagramContent content;
			content.m_elements << removed;
			content.m_other_conductors = removed->conductors();
			m_folio->undoStack().push(new DeleteQGraphicsItemCommand(m_folio, content));
			QCOMPARE(west(right)->conductors().size(), 1);
			const Conductor *wire = west(right)->conductors().first();
			QCOMPARE(wire->medium(), TerminalData::Electrical);
			QCOMPARE(wire->properties().text, QStringLiteral("X5"));
		}
};

QET_APP_TEST_MAIN(tst_conductormedium)
#include "tst_conductormedium.moc"
