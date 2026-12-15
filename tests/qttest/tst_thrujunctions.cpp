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

#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "diagram.h"
#include "diagramcontext.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetinformation.h"
#include "qetproject.h"
#include "wiringlistdb.h"

#include <QSettings>
#include <QtTest>

/**
	IEC 61082-1 (7.1.3.1, figures 29 and 32): a T-joint drawn with a 45°
	stroke says where the wires really meet. The slanted wire is the one
	that feeds the joint (connectionsymbols.h: "a T-junction whose slant
	shows the feeding side"), and the device on the branch takes both
	wires: the feed lands there and goes on from there to the other side.
	The library's Thru left and Thru right are junctions whose chain (#1500)
	says the same, so the lists name the devices the drawing shows wired
	together:

	- Thru left: left (slanted, the feed), then the branch, then right;
	- Thru right: right (slanted, the feed), then the branch, then left.

	Splice is a part of its own, with a label, bought and numbered: it
	stays a terminal. The symbols are read from the source tree's
	collection, as placing them from the library does.
*/
class tst_thrujunctions : public QObject
{
	Q_OBJECT

	QETProject *m_project = nullptr;
	Diagram *m_diagram = nullptr;

		/// A device with one connection, labelled @p label
	Element *device(const QString &label, const QPointF &pos)
	{
		auto *collection = m_project->embeddedElementCollection();
		const QString name = QStringLiteral("device");
		if (!collection->exist(QStringLiteral("import/device.elmt"))) {
			QDomDocument document;
			document.setContent(QStringLiteral(
				"<definition type=\"element\" link_type=\"simple\" "
				"width=\"20\" height=\"20\" hotspot_x=\"0\" hotspot_y=\"10\">"
				"<names><name lang=\"en\">device</name></names>"
				"<description>"
				"<rect x=\"0\" y=\"0\" width=\"20\" height=\"20\" "
				"style=\"line-style:normal;line-weight:normal;filling:none;color:black\"/>"
				"<terminal x=\"0\" y=\"10\" orientation=\"w\"/>"
				"</description></definition>"));
			collection->addElementDefinition(QStringLiteral("import"), name,
											 document.documentElement());
		}
		Element *element = create(QStringLiteral("embed://import/device.elmt"), pos);
		if (!element) return nullptr;
		DiagramContext info = element->elementInformations();
		info.addValue(QETInformation::ELMT_LABEL, label);
		info.remove(QStringLiteral("formula"));
		element->setElementInformations(info);
		return element;
	}

	Element *create(const QString &location, const QPointF &pos)
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			location.startsWith(QLatin1String("common://"))
				? ElementsLocation(location)
				: ElementsLocation(location, m_project),
			nullptr, &state);
		if (state || !element) return nullptr;
		m_diagram->addItem(element);
		element->setPos(pos);
		return element;
	}

		/// The connection of @p element named @p name
	static Terminal *named(Element *element, const QString &name)
	{
		for (Terminal *terminal : element->terminals())
			if (terminal->name() == name)
				return terminal;
		return nullptr;
	}

		/// Each pair of devices the wiring list wires together, as
		/// "A-B" with the labels in order, sorted
	QStringList wiredPairs()
	{
		int unassigned = 0;
		QString error;
		const QVector<WiringListRow> rows =
			wiringListRows(m_project, &unassigned, &error);
		if (!error.isEmpty() || unassigned)
			return {QStringLiteral("error: %1, %2 unassigned").arg(error).arg(unassigned)};
		QStringList pairs;
		for (const WiringListRow &row : rows) {
			QStringList ends {row.from_element_label, row.to_element_label};
			ends.sort();
			const QString pair = ends.join(QLatin1Char('-'));
			if (!pairs.contains(pair)) pairs << pair;
		}
		pairs.sort();
		return pairs;
	}

		/// The devices a wire on @p connection of @p joint really ends
		/// at, past the joint, as the cable list and the terminal plan
		/// find them
	static QStringList endsPast(Element *joint, const QString &connection)
	{
		QStringList labels;
		Terminal *at = named(joint, connection);
		if (!at) return {QStringLiteral("no connection")};
		for (Terminal *end : endsPastJunctions(at))
			labels << end->parentElement()->elementInformations()
					  .value(QETInformation::ELMT_LABEL).toString();
		labels.sort();
		return labels;
	}

		/// The library symbol @p file with the devices L, R and B wired
		/// to its left, right and branch connections, or null
	Element *wire(const QString &file)
	{
		Element *joint = create(QStringLiteral(
			"common://10_electric/10_allpole/114_connections/%1.elmt").arg(file),
			QPointF(400, 200));
		if (!joint) return nullptr;
		const QHash<QString, Element *> devices {
			{QStringLiteral("1"), device(QStringLiteral("L"), QPointF(200, 200))},
			{QStringLiteral("2"), device(QStringLiteral("R"), QPointF(600, 200))},
			{QStringLiteral("3"), device(QStringLiteral("B"), QPointF(400, 400))}};
		for (auto it = devices.cbegin() ; it != devices.cend() ; ++it) {
			Terminal *at = named(joint, it.key());
			if (!at || !it.value()) return nullptr;
			m_diagram->addItem(new Conductor(it.value()->terminals().first(), at));
		}
		return joint;
	}

private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
	}

	void init()
	{
		m_project = new QETProject;
		m_diagram = m_project->addNewDiagram();
	}

	void cleanup()
	{
		delete m_project;
		m_project = nullptr;
		m_diagram = nullptr;
	}

	void thruLeftTakesBothWiresAtTheBranch()
	{
		Element *joint = wire(QStringLiteral("thruleft"));
		QVERIFY(joint);
		QVERIFY(joint->linkType() & Element::Junction);
		QCOMPARE(wiredPairs(),
				 QStringList({QStringLiteral("B-L"), QStringLiteral("B-R")}));
			//The feed comes from the left, the slanted side: the branch
			//is reached from there, and passes the wire on to the right
		QCOMPARE(endsPast(joint, QStringLiteral("1")), QStringList{QStringLiteral("B")});
		QCOMPARE(endsPast(joint, QStringLiteral("3")), QStringList{QStringLiteral("L")});
		QCOMPARE(endsPast(joint, QStringLiteral("2")), QStringList{QStringLiteral("B")});
	}

	void thruRightTakesBothWiresAtTheBranch()
	{
		Element *joint = wire(QStringLiteral("thruright"));
		QVERIFY(joint);
		QVERIFY(joint->linkType() & Element::Junction);
		QCOMPARE(wiredPairs(),
				 QStringList({QStringLiteral("B-L"), QStringLiteral("B-R")}));
			//The mirror image: the feed comes from the right
		QCOMPARE(endsPast(joint, QStringLiteral("2")), QStringList{QStringLiteral("B")});
		QCOMPARE(endsPast(joint, QStringLiteral("3")), QStringList{QStringLiteral("R")});
		QCOMPARE(endsPast(joint, QStringLiteral("1")), QStringList{QStringLiteral("B")});
	}

		/// A splice is a part: labelled, numbered, in the parts list
	void spliceStaysATerminal()
	{
		Element *joint = wire(QStringLiteral("splice"));
		QVERIFY(joint);
		QVERIFY(joint->linkType() & Element::Terminale);
	}
};

/// The common collection is the source tree's
static void useSourceCollection()
{
	QSettings().setValue(
		QStringLiteral("elements-collections/common-collection-path"),
		QStringLiteral(QET_ELEMENTS_DIR));
}

QET_APP_TEST_MAIN_PREPARED(tst_thrujunctions, useSourceCollection)
#include "tst_thrujunctions.moc"
