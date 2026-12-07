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
#include "conductorproperties.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/conductortextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"

#include <QDomDocument>
#include <QStandardPaths>
#include <QtTest>

/**
	IEC 61082-1 (7.1.3.5): a text on a connecting line must not cross a
	line. With "Keep wire texts off other wires" in the project properties,
	a wire text placed automatically that would cross another wire slides
	along its own wire to the nearest free place. Off, as before, it stays
	in the middle.
*/
class tst_wiretextclear : public QObject
{
	Q_OBJECT

		/// A symbol 20 px wide with a connection on each side
	static Element *place(QETProject &project, Diagram *diagram, const QPointF &pos)
	{
		auto *collection = project.embeddedElementCollection();
		if (!collection->exist(QStringLiteral("import/pass.elmt"))) {
			QDomDocument document;
			document.setContent(QStringLiteral(
				"<definition type=\"element\" link_type=\"simple\" width=\"20\" height=\"20\" "
				"hotspot_x=\"0\" hotspot_y=\"10\"><names><name lang=\"en\">pass</name></names>"
				"<description><rect x=\"0\" y=\"0\" width=\"20\" height=\"20\" "
				"style=\"line-style:normal;line-weight:normal;filling:none;color:black\"/>"
				"<terminal x=\"0\" y=\"10\" orientation=\"w\"/>"
				"<terminal x=\"20\" y=\"10\" orientation=\"e\"/>"
				"</description></definition>"));
			collection->addElementDefinition(QStringLiteral("import"),
				QStringLiteral("pass"), document.documentElement());
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/pass.elmt"), &project),
			nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(pos);
		return element;
	}

		/// A horizontal wire at height 110 from x = 120 to x = 400, its
		/// text "X-1234", about 30 px long, in the middle, at x = 260
	static Conductor *across(QETProject &project, Diagram *diagram,
							 const QString &text = QStringLiteral("X-1234"))
	{
		Element *a = place(project, diagram, QPointF(100, 100));
		Element *b = place(project, diagram, QPointF(400, 100));
		if (!a || !b) return nullptr;
		auto *conductor = new Conductor(a->terminals().at(1), b->terminals().at(0));
		diagram->addItem(conductor);
		ConductorProperties properties = conductor->properties();
		properties.text = text;
		conductor->setProperties(properties);
		return conductor;
	}

		/// A vertical wire at @p x from y = 60 to y = 190, through the
		/// wire across(): turned a quarter, a symbol has its connections
		/// 10 px left of its origin
	static Conductor *upright(QETProject &project, Diagram *diagram, int x)
	{
		Element *top = place(project, diagram, QPointF(x + 10, 40));
		Element *bottom = place(project, diagram, QPointF(x + 10, 160));
		if (!top || !bottom) return nullptr;
		top->setRotation(90);
		bottom->setRotation(90);
		Terminal *from = top->terminals().at(0)->scenePos().y() > top->terminals().at(1)->scenePos().y()
			? top->terminals().at(0) : top->terminals().at(1);
		Terminal *to = bottom->terminals().at(0)->scenePos().y() < bottom->terminals().at(1)->scenePos().y()
			? bottom->terminals().at(0) : bottom->terminals().at(1);
		auto *conductor = new Conductor(from, to);
		diagram->addItem(conductor);
		ConductorProperties properties = conductor->properties();
		properties.text = QString();
		conductor->setProperties(properties);
		const QRectF drawn = conductor->mapToScene(conductor->path()).boundingRect();
		if (!qFuzzyCompare(drawn.left(), qreal(x)) || drawn.width() > 0
			|| drawn.top() > 110 || drawn.bottom() < 110)
			return nullptr;
		return conductor;
	}

	static QRectF textRect(Conductor *conductor)
	{
		ConductorTextItem *text = conductor->textItem();
		return text->mapRectToScene(text->writtenRect());
	}

	static bool crosses(Conductor *conductor, qreal x)
	{
		const QRectF r = textRect(conductor);
		return r.left() <= x + 1 && r.right() >= x - 1;
	}

private slots:
	void initTestCase() {QETProject::setBackupEnabled(false);}

	void offTheTextStaysInTheMiddle()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *wire = across(project, diagram);
		QVERIFY(wire && upright(project, diagram, 250));
		wire->calculateTextItemPosition();
		QVERIFY(crosses(wire, 250));
		QVERIFY(qAbs(textRect(wire).center().x() - 260) < 3);
	}

	void onTheTextSlidesOff()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *wire = across(project, diagram);
		QVERIFY(wire && upright(project, diagram, 250));
		const QRectF middle = textRect(wire);
		project.setWireTextsClear(true);
		QVERIFY(project.projectProperties().contains(QETProject::wireTextsClearKey()));
		QVERIFY(!crosses(wire, 250));
			//Beside its wire, on the same side, and the nearest free place
		QCOMPARE(textRect(wire).top(), middle.top());
		QVERIFY(textRect(wire).left() > 250);
		QVERIFY(textRect(wire).left() - middle.left() <= 20);
		QVERIFY(textRect(wire).right() <= 400);

			//Off again: back in the middle, no property
		project.setWireTextsClear(false);
		QVERIFY(!project.projectProperties().contains(QETProject::wireTextsClearKey()));
		QCOMPARE(textRect(wire), middle);
	}

		/// A wire drawn across a text after it, as when a folio is built
		/// in the order of the file, moves it off too
	void wireDrawnLaterMovesTheText()
	{
		QETProject project;
		project.setWireTextsClear(true);
		Diagram *diagram = project.addNewDiagram();
		Conductor *wire = across(project, diagram);
		QVERIFY(wire);
			//Nothing in the way yet: in the middle, over x = 250
		QVERIFY(crosses(wire, 250));
		QVERIFY(upright(project, diagram, 250));
		QVERIFY(!crosses(wire, 250));
		QVERIFY(textRect(wire).right() <= 400);
	}

		/// With no free place beside the wire, the text stays in the middle
	void noFreePlaceKeepsTheMiddle()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *wire = across(project, diagram);
		QVERIFY(wire);
		for (int x = 140 ; x <= 380 ; x += 20)
			QVERIFY(upright(project, diagram, x));
		wire->calculateTextItemPosition();
		const QRectF middle = textRect(wire);
		project.setWireTextsClear(true);
		QCOMPARE(textRect(wire), middle);
	}

	void movedTextStays()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *wire = across(project, diagram);
		QVERIFY(wire && upright(project, diagram, 250));
		wire->textItem()->forceMovedByUser(true);
		const QPointF before = wire->textItem()->pos();
		project.setWireTextsClear(true);
		QCOMPARE(wire->textItem()->pos(), before);
	}

		/// A wire of the same potential has the same number: the text may
		/// lie over it
	void ownPotentialIsNoObstacle()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *wire = across(project, diagram);
		Conductor *branch = upright(project, diagram, 250);
		QVERIFY(wire && branch);
		auto *joint = new Conductor(wire->terminal1, branch->terminal1);
		diagram->addItem(joint);
		QVERIFY(branch->relatedPotentialConductors(false).contains(wire));
		wire->calculateTextItemPosition();
		const QRectF middle = textRect(wire);
		project.setWireTextsClear(true);
		QCOMPARE(textRect(wire), middle);
	}
};

int main(int argc, char **argv)
{
	QStandardPaths::setTestModeEnabled(true);
	return QetAppTest::run<tst_wiretextclear>(argc, argv);
}

#include "tst_wiretextclear.moc"
