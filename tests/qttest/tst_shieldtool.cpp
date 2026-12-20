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
/*
	The shield drawn around a cable: the ring which begins one grid step
	out from the first click, so that first step stays the line to the
	connection point the click placed; the cable worked out from the
	conductors the ring surrounds; one undo step which takes all of it
	away; and the shield read back from a saved project as a shield.

	A question the tool puts to the user has nobody to answer it here:
	what comes up is closed at once, and a closed question gives the
	answering no -- so a shield which should have been drawn is refused
	and says so in an assertion rather than the test hanging on a dialog.
*/
#include "qetapptest.h"
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "cable/cable.h"
#include "cable/cablemanager.h"
#include "diagramevent/diagrameventaddshield.h"
#include "diagramevent/diagrameventaddshape.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "foliogrid.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "shield/shieldshapeitem.h"

#include <QApplication>
#include <QDomDocument>
#include <QGraphicsSceneMouseEvent>
#include <QInputDialog>
#include <QMessageBox>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

class tst_shieldtool : public QObject
{
		Q_OBJECT

	private:
		/**
			Closes a question the tool puts up while it is up. A test has
			nobody to answer one, and a closed question gives the answer
			which refuses: the shield is not drawn where the user would
			have had to decide.
		*/
		struct DialogCloser
		{
			QTimer timer;

			DialogCloser()
			{
				timer.setInterval(50);
				QObject::connect(&timer, &QTimer::timeout, []() {
					for (QWidget *w : QApplication::topLevelWidgets()) {
						if (auto *box = qobject_cast<QMessageBox *>(w))
							box->reject();
						else if (auto *in = qobject_cast<QInputDialog *>(w))
							in->reject();
					}
				});
				timer.start();
			}
			~DialogCloser() { timer.stop(); }
		};

		///One press or one move of the mouse, handed to the folio, which
		///hands it to the tool running on it
		static void send(Diagram *diagram, QEvent::Type type, const QPointF &pos)
		{
			QGraphicsSceneMouseEvent event(type);
			event.setScenePos(pos);
				//A move with no button held is how the tools see the
				//mouse between the two clicks
			const bool press = type == QEvent::GraphicsSceneMousePress;
			event.setButton(press ? Qt::LeftButton : Qt::NoButton);
			event.setButtons(press ? Qt::LeftButton : Qt::NoButton);
			QCoreApplication::sendEvent(diagram, &event);
		}

		///The step the grid snaps to, read the way the folio reads it
		static int gridStep(bool abscissa)
		{
			QSettings settings;
			const QString key = abscissa ? FolioGrid::x_key : FolioGrid::y_key;
			return FolioGrid::step(settings.value(key),
								   abscissa ? Diagram::xGrid : Diagram::yGrid);
		}

		/**
			A fresh project holds no symbols of its own: put the terminal
			the fixture wires into its embedded collection, so the two
			ends of a conductor are ordinary terminals of the drawing.
			Already there is fine too: one symbol is all the fixture
			needs, and the tests each bring a project of their own.
		*/
		static bool addTerminalSymbol(QETProject &project)
		{
			XmlElementCollection *collection = project.embeddedElementCollection();
			if (!collection)
				return false;
			if (collection->exist(QStringLiteral("import/clamp.elmt")))
				return true;

			QDomDocument definition;
			definition.setContent(QStringLiteral(
				R"(<definition type="element" link_type="terminal" width="10" height="20" hotspot_x="0" hotspot_y="0">
<names><name lang="en">clamp</name></names>
<description><rect x="0" y="0" width="10" height="20" style="line-style:normal;line-weight:normal;filling:none;color:black"/>
<terminal x="5" y="0" orientation="n"/><terminal x="5" y="20" orientation="s"/></description></definition>)"));
			return collection->addElementDefinition(
						QStringLiteral("import"), QStringLiteral("clamp"),
						definition.documentElement());
		}

		static Element *place(Diagram *diagram, const QPointF &pos)
		{
			int state = 0;
			Element *element = ElementFactory::Instance()->createElement(
						ElementsLocation(
							QStringLiteral("embed://import/clamp.elmt"),
							diagram->project()),
						nullptr, &state);
			if (state || !element) {
				delete element;
				return nullptr;
			}
			diagram->addItem(element);
			element->setPos(pos);
			return element;
		}

		/**
			Two terminal symbols wired by one conductor, and that
			conductor made a core of @a cable: what a shield is drawn
			around, so the tool has exactly one cable to find and nobody
			has to be asked.
		*/
		static Conductor *wireCable(Diagram *diagram, Cable *cable,
									const QPointF &from, const QPointF &to)
		{
			if (!addTerminalSymbol(*diagram->project()))
				return nullptr;

			Element *first = place(diagram, from);
			Element *second = place(diagram, to);
			if (!first || !second || first->terminals().isEmpty()
				|| second->terminals().isEmpty())
				return nullptr;

			auto *conductor = new Conductor(
						first->terminals().first(),
						second->terminals().first());
			if (!conductor->isValid()) {
				delete conductor;
				return nullptr;
			}
			diagram->addItem(conductor);
			cable->setCoreCount(1);
				//The cable is what says which conductors its cores land
				//on, and the conductor's cable field is written from it
			CableCore core;
			core.core = 0;
			core.conductor = conductor->uuid();
			cable->setCore(core);
			CableManager::refreshLabels(diagram->project());
			return conductor;
		}

		///The shield of the folio, when there is exactly one
		static ShieldShapeItem *onlyShield(Diagram *diagram)
		{
			ShieldShapeItem *found = nullptr;
			int shields = 0;
			for (QGraphicsItem *item : diagram->items()) {
				if (auto *shield = qgraphicsitem_cast<ShieldShapeItem *>(item)) {
					found = shield;
					++shields;
				}
			}
			return shields == 1 ? found : nullptr;
		}

		static int shapeCount(Diagram *diagram)
		{
			int count = 0;
			for (QGraphicsItem *item : diagram->items())
				if (item->type() == QetShapeItem::Type)
					++count;
			return count;
		}

		static int elementCount(Diagram *diagram)
		{
			int count = 0;
			for (QGraphicsItem *item : diagram->items())
				if (item->type() == Element::Type)
					++count;
			return count;
		}

		///The gesture: the first click places the connection point, the
		///mouse goes to where the ring ends, the second click ends it
		static void drawShield(Diagram *diagram, const QPointF &anchor,
							   const QPointF &cursor)
		{
			send(diagram, QEvent::GraphicsSceneMousePress, anchor);
			send(diagram, QEvent::GraphicsSceneMouseMove, cursor);
			send(diagram, QEvent::GraphicsSceneMousePress, cursor);
		}

	private slots:
		void initTestCase()
		{
			QETProject::setBackupEnabled(false);
		}

		//What the tool asks about before it draws: which cables the ring
		//surrounds, answered here without anybody to ask
		void cablesUnderTheRing()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

			Cable *other = project.newCable();
			other->setDesignation(QStringLiteral("W2"));
			QVERIFY(wireCable(diagram, other, QPointF(100, 180), QPointF(260, 180)));

				//Around the first wire only: one cable
			const auto one = DiagramEventAddShield::cablesUnder(
						diagram, QRectF(150, 70, 120, 60));
			QCOMPARE(one.size(), 1);
			QCOMPARE(one.first(), cable->uuid());
				//Around the second only: the other one
			const auto other_found = DiagramEventAddShield::cablesUnder(
						diagram, QRectF(150, 150, 120, 60));
			QCOMPARE(other_found.size(), 1);
			QCOMPARE(other_found.first(), other->uuid());
				//Around both: two cables, which is what the tool asks about
			QCOMPARE(DiagramEventAddShield::cablesUnder(
						 diagram, QRectF(150, 70, 120, 140)).size(), 2);
				//Around nothing: no cable
			QVERIFY(DiagramEventAddShield::cablesUnder(
						diagram, QRectF(400, 400, 50, 50)).isEmpty());
		}

		//The gesture: the first grid step stays the line to the connection
		//point, the ring begins after it and surrounds the cable, and all
		//of it is one undo step
		void ringBeginsOneGridStepOut()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			const int before = diagram->undoStack().count();

			const QPointF anchor(140, 140), cursor(300, 60);
			DialogCloser closer;
			drawShield(diagram, anchor, cursor);

			QCOMPARE(diagram->undoStack().count() - before, 1);
			QCOMPARE(shapeCount(diagram), 1);

			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield);
			QCOMPARE(shield->cableUuid(), cable->uuid());

				//One grid step of the drag is the line to the connection
				//point: the ring starts where that step ends, and it goes
				//round the cable
			const QRectF ring = shield->rect().normalized();
			QCOMPARE(ring.left() - anchor.x(), qreal(gridStep(true)));
			QCOMPARE(ring.right(), cursor.x());
			QCOMPARE(ring.top(), cursor.y());
			QCOMPARE(ring.bottom(), anchor.y());
			QCOMPARE(DiagramEventAddShield::cablesUnder(diagram, ring).size(), 1);

				//The connection point stands where the first click landed,
				//and its terminal faces off the ring: a ring drawn across
				//the cable has it upwards
			Element *anschluss = shield->anschluss();
			QVERIFY(anschluss);
			QCOMPARE(anschluss->pos(), anchor);
			QCOMPARE(anschluss->orientation(), 0);
		}

		//One undo takes the ring and the connection point away together,
		//and one redo brings both back with the cable still theirs
		void oneUndoTakesTheShieldAway()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));
			const int symbols = elementCount(diagram);

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			const int before = diagram->undoStack().count();

			const QPointF anchor(140, 140), cursor(300, 60);
			DialogCloser closer;
			drawShield(diagram, anchor, cursor);
			QCOMPARE(diagram->undoStack().count() - before, 1);
			QVERIFY(onlyShield(diagram));
			QCOMPARE(elementCount(diagram), symbols + 1);

			diagram->undoStack().undo();
			QVERIFY(!onlyShield(diagram));
			QCOMPARE(shapeCount(diagram), 0);
			QCOMPARE(elementCount(diagram), symbols);

			diagram->undoStack().redo();
			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield);
			QCOMPARE(shield->cableUuid(), cable->uuid());
			QVERIFY(shield->anschluss());
			QCOMPARE(elementCount(diagram), symbols + 1);
		}

		//No cable under the ring, and the question answered by closing it:
		//the shield is refused, nothing is added, nothing is undoable
		void aShieldWithoutACableIsRefused()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			const int before = diagram->undoStack().count();

			const QPointF anchor(140, 140), cursor(300, 60);
			DialogCloser closer;
			drawShield(diagram, anchor, cursor);

			QVERIFY(!onlyShield(diagram));
			QCOMPARE(shapeCount(diagram), 0);
			QCOMPARE(diagram->undoStack().count(), before);
		}

		//A shape which a subclass refuses after all: it comes off the folio
		//again and nothing is added, which is what the shield relies on
		void aRefusedShapeIsNotAdded()
		{
			class RefusingShape : public DiagramEventAddShape
			{
				public:
					explicit RefusingShape(Diagram *diagram)
						: DiagramEventAddShape(diagram,
											   QetShapeItem::Rectangle) {}
				protected:
					QUndoCommand *shapeDrawn(QetShapeItem *shape) override
					{
						Q_UNUSED(shape)
						return nullptr;
					}
			};

			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			diagram->setEventInterface(new RefusingShape(diagram));
			const int before = diagram->undoStack().count();

			send(diagram, QEvent::GraphicsSceneMousePress, QPointF(140, 140));
			send(diagram, QEvent::GraphicsSceneMouseMove, QPointF(300, 60));
			send(diagram, QEvent::GraphicsSceneMousePress, QPointF(300, 60));

			QCOMPARE(shapeCount(diagram), 0);
			QCOMPARE(diagram->undoStack().count(), before);
		}

		//The shield saved with its project and read back: the ring is a
		//shield again rather than a plain ellipse, and it finds its
		//connection point again by the identity it saved
		void shieldIsSavedAndReadBack()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			const QPointF anchor(140, 140), cursor(300, 60);
			DialogCloser closer;
			drawShield(diagram, anchor, cursor);
			QVERIFY(onlyShield(diagram));

			QTemporaryDir directory;
			QVERIFY(directory.isValid());
			QFile file(directory.filePath(QStringLiteral("shield.qet")));
			QVERIFY(file.open(QIODevice::WriteOnly));
			QVERIFY(file.write(project.toXml().toByteArray()) > 0);
			file.close();

			QETProject reopened(file.fileName());
			QCOMPARE(reopened.state(), QETProject::Ok);
			QVERIFY(!reopened.diagrams().isEmpty());
			ShieldShapeItem *shield = onlyShield(reopened.diagrams().first());
			QVERIFY(shield);
			QCOMPARE(shield->cableUuid(), cable->uuid());
			QVERIFY(shield->anschluss());
			QCOMPARE(shield->anschluss()->pos(), anchor);
		}
};

QET_APP_TEST_MAIN(tst_shieldtool)
#include "tst_shieldtool.moc"
