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
#include "ui/configpage/configpages.h"
#include "ui/configpage/projectconfigpages.h"
#include "ui/projectpropertiesdialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QUndoStack>
#include <QDomDocument>
#include <QStandardPaths>
#include <QtTest>

/**
	The IEC drawing standard gives new wires the text side of IEC 61082-1
	(7.1.3.5). A box in the project properties moves the texts of the
	existing wires there too, in one step that can be undone.
*/
class tst_wiretextexisting : public QObject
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

		/// A straight wire numbered "12", horizontal or turned upright
	static Conductor *wire(QETProject &project, Diagram *diagram, bool upright,
						   const ConductorProperties &side)
	{
		Element *a = place(project, diagram, QPointF(100, 100));
		Element *b = place(project, diagram, QPointF(400, 100));
		if (!a || !b) return nullptr;
		if (upright) {
			a->setRotation(90);
			b->setRotation(90);
			a->setPos(100, 100);
			b->setPos(100, 400);
		}
		Terminal *from = a->terminals().at(1);
		Terminal *to = b->terminals().at(0);
		auto *conductor = new Conductor(from, to);
		diagram->addItem(conductor);
		ConductorProperties properties = side;
		properties.text = QStringLiteral("12");
		conductor->setProperties(properties);
		return conductor;
	}

	static ProjectMainConfigPage *mainPage(QWidget &parent)
	{
		return parent.findChild<ProjectMainConfigPage *>();
	}

private slots:
	void initTestCase() {QETProject::setBackupEnabled(false);}

	void oldSidesMoveAndUndo()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *across = wire(project, diagram, false, ConductorProperties());
		ConductorProperties own;
		own.m_horizontal_alignment = Qt::AlignTop;
		own.m_vertical_alignment = Qt::AlignLeft;
		Conductor *chosen = wire(project, project.addNewDiagram(), false, own);
		QVERIFY(across && chosen);

		QUndoCommand *undo = Conductor::followDrawingStandard({across, chosen}, true);
		QVERIFY(undo);
			//Only the wire still at the old sides
		QCOMPARE(undo->childCount(), 1);
		project.undoStack()->push(undo);
		QCOMPARE(across->properties().m_horizontal_alignment, Qt::AlignTop);
		QCOMPARE(across->properties().m_vertical_alignment, Qt::AlignLeft);
		QVERIFY(across->textItem()->mapRectToScene(across->textItem()->writtenRect()).bottom()
				< across->mapToScene(across->path()).boundingRect().top());
		project.undoStack()->undo();
		QCOMPARE(across->properties().m_horizontal_alignment, Qt::AlignBottom);
		QCOMPARE(across->properties().m_vertical_alignment, Qt::AlignRight);

		QVERIFY(!Conductor::followDrawingStandard({chosen}, true));
	}

		/// A text moved by hand stays where it was put
	void movedTextStays()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *across = wire(project, diagram, false, ConductorProperties());
		QVERIFY(across);
		across->textItem()->setPos(across->textItem()->pos() + QPointF(30, 5));
		across->textItem()->forceMovedByUser(true);
		const QPointF before = across->textItem()->pos();
		project.undoStack()->push(Conductor::followDrawingStandard({across}, true));
		QCOMPARE(across->textItem()->pos(), before);
	}

	void boxFollowsTheStandard()
	{
		QETProject project;
		project.addNewDiagram();
		QWidget parent;
		ProjectPropertiesDialog dialog(&project, &parent);
		auto *page = mainPage(parent);
		QVERIFY(page);
		auto *standard = page->findChild<QComboBox *>(QStringLiteral("drawingStandard"));
		auto *box = page->findChild<QCheckBox *>(QStringLiteral("wireTextsIecSide"));
		QVERIFY(standard && box);
		QVERIFY(!box->isEnabled());
		standard->setCurrentIndex(standard->findData(
			QETProject::drawingStandardName(QETProject::DrawingStandard::Iec)));
		QVERIFY(box->isEnabled());
		box->setChecked(true);
		standard->setCurrentIndex(standard->findData(QString()));
		QVERIFY(!box->isEnabled());
		QVERIFY(!box->isChecked());
	}

	void okMovesTheExistingWiresOnce()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *across = wire(project, diagram, false, ConductorProperties());
		QVERIFY(across);
		project.setDrawingStandard(QETProject::DrawingStandard::Iec);
		const int steps = project.undoStack()->count();
		{
				//Not ticked: nothing moves
			QWidget parent;
			ProjectPropertiesDialog dialog(&project, &parent);
			mainPage(parent)->applyConf();
		}
		QCOMPARE(across->properties().m_horizontal_alignment, Qt::AlignBottom);
		QCOMPARE(project.undoStack()->count(), steps);
		{
			QWidget parent;
			ProjectPropertiesDialog dialog(&project, &parent);
			auto *box = mainPage(parent)->findChild<QCheckBox *>(QStringLiteral("wireTextsIecSide"));
			QVERIFY(box && box->isEnabled());
			box->setChecked(true);
			mainPage(parent)->applyConf();
		}
		QCOMPARE(across->properties().m_horizontal_alignment, Qt::AlignTop);
		QCOMPARE(project.undoStack()->count(), steps + 1);
		project.undoStack()->undo();
		QCOMPARE(across->properties().m_horizontal_alignment, Qt::AlignBottom);
	}
};

int main(int argc, char **argv)
{
	QStandardPaths::setTestModeEnabled(true);
	return QetAppTest::run<tst_wiretextexisting>(argc, argv);
}

#include "tst_wiretextexisting.moc"
