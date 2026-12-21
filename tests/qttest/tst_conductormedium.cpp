// SPDX-License-Identifier: GPL-2.0-or-later
#include "qetapptest.h"

#include "conductorproperties.h"
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "qetresult.h"

#include <QDomDocument>
#include <QFile>
#include <QTemporaryDir>

/**
	The medium a conductor carries: electrical, as every conductor was, or a
	pipe, a signal, with the words of the terminals. A conductor takes it
	from the terminal it starts from, keeps it whatever properties are
	applied to it afterwards, and saves it only when it is not electrical;
	opening a file keeps what the file says.
*/
class tst_conductormedium : public QObject
{
	Q_OBJECT

	QETProject m_project;
	Diagram *m_folio = nullptr;
	qreal m_next_y = 0;

		/// A symbol 40 x 40 of the project with a terminal west and one
		/// east, both of @p medium ("" for electrical)
	Element *symbol(const QPointF &at, const QString &medium)
	{
		auto *collection = m_project.embeddedElementCollection();
		const QString name = medium.isEmpty() ? QStringLiteral("wire") : medium;
		const QString file = QStringLiteral("import/%1.elmt").arg(name);
		if (!collection->exist(file)) {
			QDomDocument definition;
			definition.setContent(QStringLiteral(
				"<definition version=\"0.100.0\" type=\"element\" link_type=\"simple\" "
				"width=\"40\" height=\"40\" hotspot_x=\"20\" hotspot_y=\"20\">"
				"<uuid uuid=\"%1\"/><names><name lang=\"en\">S</name></names><description>"
				"<line x1=\"-10\" y1=\"0\" x2=\"10\" y2=\"0\"/>"
				"<terminal name=\"N1\" x=\"-10\" y=\"0\" orientation=\"w\" uuid=\"%2\"%4/>"
				"<terminal name=\"N2\" x=\"10\" y=\"0\" orientation=\"e\" uuid=\"%3\"%4/>"
				"</description></definition>")
					.arg(QUuid::createUuid().toString(), QUuid::createUuid().toString(),
						 QUuid::createUuid().toString(),
						 medium.isEmpty() ? QString() : QStringLiteral(" medium=\"%1\"").arg(medium)));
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
};

QET_APP_TEST_MAIN(tst_conductormedium)
#include "tst_conductormedium.moc"
