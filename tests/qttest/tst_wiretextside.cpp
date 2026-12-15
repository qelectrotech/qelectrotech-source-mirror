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

#include <QComboBox>
#include <QDomDocument>
#include <QStandardPaths>
#include <QtTest>

/**
	IEC 61082-1 (7.1.3.5) puts the text of a conductor above it when it is
	horizontal and to its left when it is vertical. QElectroTech has always
	put it below and to the right. Choosing the IEC drawing standard in the
	project properties gives new conductors the IEC side, where the side
	is still the old default; nothing else changes.
*/
class tst_wiretextside : public QObject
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

	static QRectF textRect(Conductor *conductor)
	{
		ConductorTextItem *text = conductor->textItem();
		return text->mapRectToScene(text->writtenRect());
	}

	static QLineF line(Conductor *conductor)
	{
		const QRectF r = conductor->mapToScene(conductor->path()).boundingRect();
		return QLineF(r.topLeft(), r.bottomRight());
	}

	static void pick(QETProject &project, const QString &name)
	{
		QWidget parent;
		ProjectPropertiesDialog dialog(&project, &parent);
		auto *main_page = parent.findChild<ProjectMainConfigPage *>();
		auto *folio_page = parent.findChild<NewDiagramPage *>();
		QVERIFY(main_page && folio_page);
		auto *standard = main_page->findChild<QComboBox *>(QStringLiteral("drawingStandard"));
		QVERIFY(standard);
		standard->setCurrentIndex(standard->findData(name));
		emit standard->activated(standard->currentIndex());
		main_page->applyConf();
		folio_page->applyConf();
	}

private slots:
	void initTestCase() {QETProject::setBackupEnabled(false);}

	void sidesFollowTheStandard()
	{
		ConductorProperties side;
		QCOMPARE(side.m_horizontal_alignment, Qt::AlignBottom);
		QCOMPARE(side.m_vertical_alignment, Qt::AlignRight);
		QVERIFY(side.followDrawingStandard(true));
		QCOMPARE(side.m_horizontal_alignment, Qt::AlignTop);
		QCOMPARE(side.m_vertical_alignment, Qt::AlignLeft);
		QVERIFY(!side.followDrawingStandard(true));
		QVERIFY(side.followDrawingStandard(false));
		QCOMPARE(side.m_horizontal_alignment, Qt::AlignBottom);
		QCOMPARE(side.m_vertical_alignment, Qt::AlignRight);
	}

		/// A side of the user's own, the IEC one already, is kept
	void aSideAlreadyChosenIsKept()
	{
		ConductorProperties side;
		side.m_vertical_alignment = Qt::AlignLeft;
		QVERIFY(side.followDrawingStandard(true));
		QCOMPARE(side.m_horizontal_alignment, Qt::AlignTop);
		QCOMPARE(side.m_vertical_alignment, Qt::AlignLeft);
	}

	void horizontalTextIsAbove()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		ConductorProperties side;
		side.followDrawingStandard(true);
		Conductor *conductor = wire(project, diagram, false, side);
		QVERIFY(conductor);
		const QLineF l = line(conductor);
		QCOMPARE(l.p1().y(), l.p2().y());
		QVERIFY2(textRect(conductor).bottom() < l.p1().y(),
				 qPrintable(QStringLiteral("text bottom %1, wire %2")
							.arg(textRect(conductor).bottom()).arg(l.p1().y())));
	}

	void verticalTextIsLeft()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		ConductorProperties side;
		side.followDrawingStandard(true);
		Conductor *conductor = wire(project, diagram, true, side);
		QVERIFY(conductor);
		const QLineF l = line(conductor);
		QCOMPARE(l.p1().x(), l.p2().x());
		QVERIFY2(textRect(conductor).right() < l.p1().x(),
				 qPrintable(QStringLiteral("text right %1, wire %2")
							.arg(textRect(conductor).right()).arg(l.p1().x())));
	}

		/// As before, the text is below and to the right, as always
	void asBeforeTextIsBelowAndRight()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		Conductor *across = wire(project, diagram, false, ConductorProperties());
		QVERIFY(across);
		QVERIFY(textRect(across).top() > line(across).p1().y());
		Diagram *other = project.addNewDiagram();
		Conductor *upright = wire(project, other, true, ConductorProperties());
		QVERIFY(upright);
		QVERIFY(textRect(upright).left() > line(upright).p1().x());
	}

	void dialogGivesNewWiresTheIecSide()
	{
		QETProject project;
		project.setDefaultConductorProperties(ConductorProperties());
			//A wire drawn on a folio takes the folio's own defaults
		Diagram *folio = project.addNewDiagram();
		ConductorProperties own;
		own.m_vertical_alignment = Qt::AlignLeft;
		Diagram *chosen = project.addNewDiagram();
		chosen->defaultConductorProperties = own;

		pick(project, QETProject::drawingStandardName(QETProject::DrawingStandard::Iec));
		QCOMPARE(project.defaultConductorProperties().m_horizontal_alignment, Qt::AlignTop);
		QCOMPARE(project.defaultConductorProperties().m_vertical_alignment, Qt::AlignLeft);
		QCOMPARE(folio->defaultConductorProperties.m_horizontal_alignment, Qt::AlignTop);
		QCOMPARE(folio->defaultConductorProperties.m_vertical_alignment, Qt::AlignLeft);
		QCOMPARE(chosen->defaultConductorProperties.m_horizontal_alignment, Qt::AlignTop);

		pick(project, QString());
		QCOMPARE(project.defaultConductorProperties().m_horizontal_alignment, Qt::AlignBottom);
		QCOMPARE(project.defaultConductorProperties().m_vertical_alignment, Qt::AlignRight);
		QCOMPARE(folio->defaultConductorProperties.m_horizontal_alignment, Qt::AlignBottom);
		QCOMPARE(folio->defaultConductorProperties.m_vertical_alignment, Qt::AlignRight);
	}

		/// Opening the properties and pressing OK moves no side
	void openingTheDialogChangesNothing()
	{
		QETProject project;
		project.addNewDiagram();
		project.setDrawingStandard(QETProject::DrawingStandard::Iec);
		project.setDefaultConductorProperties(ConductorProperties());
		{
			QWidget parent;
			ProjectPropertiesDialog dialog(&project, &parent);
			auto *main_page = parent.findChild<ProjectMainConfigPage *>();
			auto *folio_page = parent.findChild<NewDiagramPage *>();
			QVERIFY(main_page && folio_page);
			main_page->applyConf();
			folio_page->applyConf();
		}
		QCOMPARE(project.defaultConductorProperties().m_horizontal_alignment, Qt::AlignBottom);
		QCOMPARE(project.defaultConductorProperties().m_vertical_alignment, Qt::AlignRight);
		QCOMPARE(project.diagrams().first()->defaultConductorProperties.m_horizontal_alignment,
				 Qt::AlignBottom);
	}
};

int main(int argc, char **argv)
{
	QStandardPaths::setTestModeEnabled(true);
	return QetAppTest::run<tst_wiretextside>(argc, argv);
}

#include "tst_wiretextside.moc"
