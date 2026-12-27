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
#include <qet.h>
#include "qetproject.h"
#include "shield/shieldshapeitem.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/GraphicsItem/terminalstripdrawer.h"
#include "TerminalStrip/GraphicsItem/realisticterminalstripdrawer.h"
#include "TerminalStrip/GraphicsItem/trueterminalstrip.h"
#include "itemgroups.h"
#include "PropertiesEditor/propertieseditorwidget.h"
#include "factory/propertieseditorfactory.h"
#include "ui/shieldpropertieswidget.h"
#include "undocommand/rotateselectioncommand.h"
#include "undocommand/addgraphicsobjectcommand.h"
#include "undocommand/deleteqgraphicsitemcommand.h"

#include <QApplication>
#include <QDomDocument>
#include <QGraphicsSceneMouseEvent>
#include <QImage>
#include <QInputDialog>
#include <QMessageBox>
#include <QPainter>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

class tst_shieldtool : public QObject
{
		Q_OBJECT

	private:
		/**
			Answers a question the tool puts up while it is up. A test
			has nobody to answer one, and a closed question gives the
			answer which refuses: the shield is not drawn where the user
			would have had to decide. @a say_yes answers with Yes
			instead -- a shield drawn where no cable runs yet is only
			drawn on Yes.
		*/
		struct DialogCloser
		{
			QTimer timer;
			bool say_yes{false};

			DialogCloser(bool yes = false) : say_yes(yes)
			{
				timer.setInterval(50);
				QObject::connect(&timer, &QTimer::timeout, [this]() {
					for (QWidget *w : QApplication::topLevelWidgets()) {
						if (auto *box = qobject_cast<QMessageBox *>(w)) {
							if (!say_yes) {
								box->reject();
							} else if (auto *button =
									   box->button(QMessageBox::Yes)) {
									//A click is what a question box
									//answers to: accept() does not
									//say Yes
								button->click();
							}
						} else if (auto *in = qobject_cast<QInputDialog *>(w)) {
							say_yes ? in->accept() : in->reject();
						}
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
<terminal x="0" y="0" orientation="n"/><terminal x="0" y="20" orientation="s"/></description></definition>)"));
			return collection->addElementDefinition(
						QStringLiteral("import"), QStringLiteral("clamp"),
						definition.documentElement());
		}

		///A symbol which is no terminal (link_type simple), with
		///terminals to wire to: what a shield lands on when it goes to
		///the earth rather than to a terminal of a strip
		static bool addPlainSymbol(QETProject &project)
		{
			XmlElementCollection *collection = project.embeddedElementCollection();
			if (!collection)
				return false;
			if (collection->exist(QStringLiteral("import/plain.elmt")))
				return true;

			QDomDocument definition;
			definition.setContent(QStringLiteral(
				R"(<definition type="element" link_type="simple" width="10" height="20" hotspot_x="0" hotspot_y="0">
<names><name lang="en">plain</name></names>
<description><rect x="0" y="0" width="10" height="20" style="line-style:normal;line-weight:normal;filling:none;color:black"/>
<terminal x="0" y="0" orientation="n"/><terminal x="0" y="20" orientation="s"/></description></definition>)"));
			return collection->addElementDefinition(
						QStringLiteral("import"), QStringLiteral("plain"),
						definition.documentElement());
		}

		///Two halves of a Folienverweis: the factory builds the report
		///element from the link type, and one half only links to the
		///other kind
		static bool addReportSymbols(QETProject &project)
		{
			XmlElementCollection *collection = project.embeddedElementCollection();
			if (!collection)
				return false;
			const QList<QPair<QString, QString>> kinds{
				{QStringLiteral("report_next"), QStringLiteral("next_report")},
				{QStringLiteral("report_prev"), QStringLiteral("previous_report")}};
			for (const auto &kind : kinds) {
				const QString path = QStringLiteral("import/%1.elmt").arg(kind.first);
				if (collection->exist(path))
					continue;
				QDomDocument definition;
				definition.setContent(QStringLiteral(
					R"(<definition type="element" link_type="%1" width="20" height="10" hotspot_x="10" hotspot_y="5">
<names><name lang="en">report</name></names>
<description><rect x="0" y="0" width="20" height="10" style="line-style:normal;line-weight:normal;filling:none;color:black"/>
<terminal x="0" y="5" orientation="w"/></description></definition>)").arg(kind.second));
				if (!collection->addElementDefinition(QStringLiteral("import"),
													  kind.first,
													  definition.documentElement()))
					return false;
			}
			return true;
		}

		///Put a symbol of @a kind ("clamp" is a terminal, "plain" is
		///not) on @a diagram at @a pos
		static Element *place(Diagram *diagram, const QPointF &pos,
							  const QString &kind = QStringLiteral("clamp"))
		{
			int state = 0;
			Element *element = ElementFactory::Instance()->createElement(
						ElementsLocation(
							QStringLiteral("embed://import/%1.elmt").arg(kind),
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
				if (auto *shield = dynamic_cast<ShieldShapeItem *>(item)) {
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

		///The piece standing at @a pos, when exactly one does
		static Element *elementAt(Diagram *diagram, const QPointF &pos)
		{
			Element *found = nullptr;
			int hits = 0;
			for (QGraphicsItem *item : diagram->items()) {
				if (auto *element = dynamic_cast<Element *>(item)) {
					if (element->pos() == pos) {
						found = element;
						++hits;
					}
				}
			}
			return hits == 1 ? found : nullptr;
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
		//Ring and connection point are one thing to the user: one group
		//selects, moves, turns, copies and deletes them together
		void shieldAndConnectionPointAreOneGroup()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			const QPointF anchor(60, 100), cursor(300, 100);
			DialogCloser closer;
			drawShield(diagram, anchor, cursor);

			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield);
			QVERIFY(shield->connectionPoint());
			const QUuid group = ItemGroups::groupOf(shield);
			QVERIFY(!group.isNull());
			QCOMPARE(ItemGroups::groupOf(shield->connectionPoint()), group);
		}

		//A wire of a shield is drawn the way a shield is drawn:
		//black and dash-dot, the pattern of the ring and not a
		//colour of its own -- whatever the wire would have been
		//drawn as otherwise
		void theWireOfAShieldIsDrawnAsOne()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			const QPointF anchor(60, 100), cursor(300, 100);
			DialogCloser closer;
			drawShield(diagram, anchor, cursor);

			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield && shield->connectionPoint());
			Element *connection_point = shield->connectionPoint();
			Element *other = place(diagram, QPointF(60, 200));
			QVERIFY(other);
			QVERIFY(!connection_point->terminals().isEmpty());
			QVERIFY(!other->terminals().isEmpty());

				//The wire is made, and with it the shield styles it
			auto *wire = new Conductor(connection_point->terminals().first(),
									   other->terminals().first());
			diagram->addItem(wire);
				//The wire is styled once its creation is through, so
				//the event loop gets its turn first
			QCoreApplication::processEvents();
				//Black and dash-dot, the pattern of the ring and
				//not a colour of its own
			QCOMPARE(wire->ownProperties().style, Qt::DashDotLine);
			QVERIFY(!wire->ownProperties().m_bicolor);
			QCOMPARE(wire->ownProperties().color, QColor(Qt::black));
		}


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

			const QPointF anchor(60, 100), cursor(300, 100);
			DialogCloser closer;
			drawShield(diagram, anchor, cursor);

			QCOMPARE(diagram->undoStack().count() - before, 1);
			QCOMPARE(shapeCount(diagram), 1);

			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield);
			QCOMPARE(shield->cableUuid(), cable->uuid());

				//One grid step of the drag is the line to the connection
			//point: the ring starts where that step ends
			const QRectF ring = shield->rect().normalized();
			QCOMPARE(ring.left() - anchor.x(), qreal(gridStep(true)));
			QCOMPARE(ring.right(), cursor.x());
				//One grid field across the long side, centred on the
				//cable it is drawn along -- a drag to the side gives a
				//ring, not a line
			QCOMPARE(ring.height(), qreal(gridStep(false)));
			QCOMPARE(ring.center().y(), anchor.y());
			QCOMPARE(DiagramEventAddShield::cablesUnder(diagram, ring).size(), 1);

				//The connection point stands where the first click landed,
				//and its terminal faces off the ring: a ring drawn across
				//the cable has it upwards
			Element *connection_point = shield->connectionPoint();
			QVERIFY(connection_point);
			QCOMPARE(connection_point->pos(), anchor);
			QCOMPARE(connection_point->orientation(), 0);
				//Where a wire would attach is the first click itself,
				//and turning the symbol turns only what QET draws for
				//the terminal: the point stays where it was clicked
			QVERIFY(!connection_point->terminals().isEmpty());
			QCOMPARE(connection_point->terminals().first()->dockConductor(), anchor);
			connection_point->setRotation(90);
			QCOMPARE(connection_point->terminals().first()->dockConductor(), anchor);
			connection_point->setRotation(0);
			QCOMPARE(connection_point->terminals().first()->dockConductor(), anchor);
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

			const QPointF anchor(60, 100), cursor(300, 100);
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
			QVERIFY(shield->connectionPoint());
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

			const QPointF anchor(60, 100), cursor(300, 100);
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

		//Turning the selection turns the ring with it: the ring is part
		//of the shield, and the rotate action used to step over every
		//shape, leaving the connection point circling a ring which did
		//not move
		void turningTheShieldTurnsTheRing()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			const QPointF anchor(60, 100), cursor(300, 100);
			DialogCloser closer;
			drawShield(diagram, anchor, cursor);

			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield && shield->connectionPoint());
			Element *connection_point = shield->connectionPoint();
			const QPointF anshluss_before = connection_point->pos();

			shield->setSelected(true);
			connection_point->setSelected(true);
			RotateSelectionCommand turn(diagram, 90, nullptr, true);
			QVERIFY(turn.isValid());
			turn.redo();

			QCOMPARE(shield->rotation(), 90.0);
			QCOMPARE(connection_point->rotation(), 90.0);
				//The connection point went along with the ring
			QVERIFY(connection_point->pos() != anshluss_before);
				//and the line between them is still drawn
			QVERIFY(!shield->lineStart().isNull());
		}

		//The properties window tells a shield from an ordinary shape.
		//The two share their item type, so a cast which compares only
		//that type hands a plain ellipse to the shield's window, which
		//reads members an ellipse does not have -- that crashed.
		void thePropertiesWindowTellsAShieldFromAShape()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			const QPointF anchor(60, 100), cursor(300, 100);
			DialogCloser closer;
			drawShield(diagram, anchor, cursor);
			QVERIFY(onlyShield(diagram));

			auto *plain = new QetShapeItem(QPointF(400, 400), QPointF(460, 460),
										   QetShapeItem::Ellipse);
			diagram->addItem(plain);

			QScopedPointer<PropertiesEditorWidget> shield_editor(
						PropertiesEditorFactory::propertiesEditor(
							QList<QGraphicsItem *>{onlyShield(diagram)}));
			QVERIFY(qobject_cast<ShieldPropertiesWidget *>(shield_editor.data()));

			QScopedPointer<PropertiesEditorWidget> shape_editor(
						PropertiesEditorFactory::propertiesEditor(
							QList<QGraphicsItem *>{plain}));
			QVERIFY(!qobject_cast<ShieldPropertiesWidget *>(shape_editor.data()));
			delete plain;
		}

		//A click on the shield selects it and its connection point
		//together, because the two are one group -- and the dock at the
		//side must still show the shield's window, not a window about
		//several kinds of item
		void theDockShowsTheShieldWindowForAWholeShield()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			const QPointF anchor(60, 100), cursor(300, 100);
			DialogCloser closer;
			drawShield(diagram, anchor, cursor);
			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield && shield->connectionPoint());

				//What one click on it leaves selected
			shield->setSelected(true);
			shield->connectionPoint()->setSelected(true);
			const QList<QGraphicsItem *> selected = diagram->selectedItems();
			QCOMPARE(selected.size(), 2);

			QScopedPointer<PropertiesEditorWidget> editor(
						PropertiesEditorFactory::propertiesEditor(selected));
			QVERIFY2(qobject_cast<ShieldPropertiesWidget *>(editor.data()),
					 qPrintable(QStringLiteral("got: %1").arg(
									editor ? editor->metaObject()->className()
										   : QStringLiteral("nothing"))));
		}

		//The automatic wiring of the project reaches the connection
		//point: a free terminal in the same line, facing it, gets its
		//wire while the shield is drawn. The wiring has to be switched
		//on for the project -- it is off unless a project says
		//otherwise -- and the connection point has to face the terminal,
		//which is what its direction is for.
		void theAutomaticWiringReachesTheConnectionPoint()
		{
			QETProject project;
			project.setLiveAutoConnect(true);
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

				//A free terminal in the line of where the connection
				//point will stand, facing down at it: a ring drawn
				//across the cable has its connection point facing up
			Element *partner = place(diagram, QPointF(60, 20));
			QVERIFY(partner && !partner->terminals().isEmpty());
			Terminal *facing = nullptr;
			for (Terminal *terminal : partner->terminals()) {
				if (terminal->orientation() == Qet::South)
					facing = terminal;
			}
			QVERIFY(facing);
			QCOMPARE(facing->dockConductor(), QPointF(60, 40));

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			const QPointF anchor(60, 100), cursor(300, 100);
			DialogCloser closer;
			drawShield(diagram, anchor, cursor);

			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield && shield->connectionPoint());
			QVERIFY2(!shield->connectionPoint()->terminals().first()->conductors().isEmpty(),
					 "the automatic wiring did not reach the connection point");
		}

		//The connection point follows the button which switches the
		//automatic creation of conductors on and off -- the same rule
		//and the same button the placement of any other symbol follows.
		//Off, a shield is drawn unwired; on, its connection point finds
		//the free terminal in line with it.
		void theConnectionPointFollowsTheAutomaticConductorButton()
		{
			QETProject project;
			QVERIFY(!project.liveAutoConnect());
				//The button off first, so both ways of wiring are off
			project.setAutoConductor(false);
			QVERIFY(!project.autoConductor());
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

			Element *partner = place(diagram, QPointF(60, 20));
			QVERIFY(partner && !partner->terminals().isEmpty());

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			DialogCloser closer;

				//The button off: nothing is wired
			const QPointF anchor(60, 100), cursor(300, 100);
			drawShield(diagram, anchor, cursor);
			ShieldShapeItem *unwired = onlyShield(diagram);
			QVERIFY(unwired && unwired->connectionPoint());
			QVERIFY2(unwired->connectionPoint()->terminals().first()->conductors().isEmpty(),
					 "the connection point was wired although the button is off");

				//The button on: the connection point finds its terminal
			project.setAutoConductor(true);
			QVERIFY(project.autoConductor());
			Element *second_partner = place(diagram, QPointF(80, 20));
			QVERIFY(second_partner && !second_partner->terminals().isEmpty());
			drawShield(diagram, QPointF(80, 100), QPointF(300, 100));

			bool wired = false;
			for (QGraphicsItem *item : diagram->items()) {
				auto *shield = dynamic_cast<ShieldShapeItem *>(item);
				if (shield && shield != unwired && shield->connectionPoint()
					&& !shield->connectionPoint()->terminals().first()->conductors().isEmpty())
					wired = true;
			}
			QVERIFY2(wired, "the connection point was not wired with the button on");
		}

		//Sliding the connection point into the line of a free terminal
		//connects it, the way sliding any other symbol does
		void movingTheConnectionPointConnectsIt()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

				//A free terminal facing down, off to the side: out of
				//the line of the connection point for now
			Element *partner = place(diagram, QPointF(200, 20));
			QVERIFY(partner && !partner->terminals().isEmpty());

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			DialogCloser closer;
			drawShield(diagram, QPointF(60, 100), QPointF(300, 100));

			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield && shield->connectionPoint());
			QVERIFY2(shield->connectionPoint()->terminals().first()->conductors().isEmpty(),
					 "the connection point was wired although it stood off the line");

			shield->connectionPoint()->setPos(QPointF(200, 100));
			QCoreApplication::processEvents();
			QVERIFY2(!shield->connectionPoint()->terminals().first()->conductors().isEmpty(),
					 "sliding the connection point into line did not wire it");
		}

		//Turning the connection point to face a free terminal connects
		//it, the way turning any other symbol does
		void turningTheConnectionPointConnectsIt()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

				//A free terminal below, facing up: the point faces up
				//to begin with and has to be turned to reach it
			Element *partner = place(diagram, QPointF(60, 140));
			QVERIFY(partner && !partner->terminals().isEmpty());

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			DialogCloser closer;
			drawShield(diagram, QPointF(60, 100), QPointF(300, 100));

			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield && shield->connectionPoint());
			QVERIFY2(shield->connectionPoint()->terminals().first()->conductors().isEmpty(),
					 "the connection point was wired although it faced the wrong way");

			shield->connectionPoint()->setRotation(180);
			QCoreApplication::processEvents();
			QVERIFY2(!shield->connectionPoint()->terminals().first()->conductors().isEmpty(),
					 "turning the connection point did not wire it");
		}

		//The terminal a shield lands on is marked as the shield of its
		//cable in its strip -- which is what the strip draws the ring
		//from -- without anybody ticking the box by hand
		void theStripMarksTheTerminalALandShieldLandsOn()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

				//A Klemme of a strip, above where the connection point
				//will stand, facing it
			TerminalStrip *strip = project.newTerminalStrip(
						QString(), QString(), QStringLiteral("X1"));
			QVERIFY(strip);
			Element *klemme = place(diagram, QPointF(60, 20));
			QVERIFY(klemme);
			QVERIFY(strip->addTerminal(klemme));

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			DialogCloser closer;
			drawShield(diagram, QPointF(60, 100), QPointF(300, 100));

			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield && shield->connectionPoint());
			QVERIFY2(!shield->connectionPoint()->terminals().first()->conductors().isEmpty(),
					 "the connection point was not wired to the Klemme");

				//The Klemme carries the mark, in the same undo step as
				//the shield it belongs to
			const ElementData data = klemme->elementData();
			QVERIFY2(QET::infoFlagIsTrue(data.m_informations.value(
						 RealTerminal::shieldInfoKey()).toString()),
					 "the terminal of the strip was not marked");
			QCOMPARE(QUuid(data.m_informations.value(
							RealTerminal::shieldCableInfoKey()).toString()),
					 cable->uuid());

				//A shield landing on a terminal of the strip is drawn
				//as that terminal, never as PE
			QVERIFY2(!strip->shieldsOf().pe.contains(cable->uuid()),
					 "the strip said the shield of this cable goes to PE "
					 "although it lands on a terminal of the strip");
		}

		//A project saved without the mark the strip draws its ring
		//from -- the way a project saved before the mark existed reads
		//back: the wires of its shields are already standing when it is
		//opened, so nothing which fires for a wire arriving now ever
		//runs for them. The strips are told from where the shields are
		//wired instead, without anybody touching them.
		void theStripMarksALandShieldWhichIsReadBack()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

				//A Klemme of a strip, above where the connection point
				//will stand, facing it
			TerminalStrip *strip = project.newTerminalStrip(
						QString(), QString(), QStringLiteral("X1"));
			QVERIFY(strip);
			Element *klemme = place(diagram, QPointF(60, 20));
			QVERIFY(klemme);
			QVERIFY(strip->addTerminal(klemme));

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			DialogCloser closer;
			drawShield(diagram, QPointF(60, 100), QPointF(300, 100));

			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield && shield->connectionPoint());
			QVERIFY2(!shield->connectionPoint()->terminals().first()->conductors().isEmpty(),
					 "the connection point was not wired to the Klemme");
			QVERIFY2(QET::infoFlagIsTrue(klemme->elementData().m_informations
							 .value(RealTerminal::shieldInfoKey()).toString()),
					 "the terminal of the strip was not marked");

				//Take the mark away: what a project saved without it
				//reads back
			ElementData without = klemme->elementData();
			without.m_informations.addValue(RealTerminal::shieldInfoKey(),
											QString());
			without.m_informations.addValue(RealTerminal::shieldCableInfoKey(),
											QString());
			klemme->setElementData(without);
			QVERIFY2(!QET::infoFlagIsTrue(klemme->elementData().m_informations
							 .value(RealTerminal::shieldInfoKey()).toString()),
					 "the mark could not be taken away for the test");

			QTemporaryDir directory;
			QVERIFY(directory.isValid());
			QFile file(directory.filePath(QStringLiteral("shield.qet")));
			QVERIFY(file.open(QIODevice::WriteOnly));
			QVERIFY(file.write(project.toXml().toByteArray()) > 0);
			file.close();

			QETProject reopened(file.fileName());
			QCOMPARE(reopened.state(), QETProject::Ok);
				//The mark is worked out again from where the shield is
				//wired -- on the next turn of the event loop, with no
				//undo step of its own: being read is not a change
			QCoreApplication::processEvents();

			Element *marked = nullptr;
			for (Element *element : reopened.diagrams().first()->elements()) {
				if (QET::infoFlagIsTrue(element->elementData().m_informations
										.value(RealTerminal::shieldInfoKey()).toString())) {
					marked = element;
				}
			}
			QVERIFY2(marked,
					 "the terminal the shield lands on was not marked "
					 "again when the project was read back");
			QCOMPARE(QUuid(marked->elementData().m_informations
						   .value(RealTerminal::shieldCableInfoKey()).toString()),
					 cable->uuid());
		}

		//A shield whose cable comes into a strip, but whose wire ends
		//nowhere on it: the strip says that cable's shield goes to PE,
		//draws the ring around the cable with the PE symbol beside it,
		//and draws it differently from a shield landing on a terminal of
		//the strip. Both drawing styles paint the cable through
		//Helpers::drawCables(), so the schematic style is drawn here
		void theStripDrawsAGoingToPeShield()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

				//One end of the cable is a terminal of the strip: the
				//strip draws that cable, and the ring goes around it
			Element *core_end = elementAt(diagram, QPointF(100, 100));
			QVERIFY(core_end);
			TerminalStrip *strip = project.newTerminalStrip(
						QString(), QString(), QStringLiteral("X1"));
			QVERIFY(strip);
			QVERIFY(strip->addTerminal(core_end));

				//A second terminal of the strip, which the shield can
				//land on instead -- apart from the end of the cable, so
				//the two never share a terminal, and out of the line of
				//the connection point so the automatic wiring leaves
				//the shield alone until the test wires it
			Element *klemme = place(diagram, QPointF(200, 20));
			QVERIFY(klemme);
			QVERIFY(strip->addTerminal(klemme));

				//One canvas for every state of the strip, one for each
				//of the two drawing styles: the drawing reserves the
				//room the PE symbol needs itself, so a fixed rectangle
				//is what makes the pictures comparable
			QRectF canvas;
			QRectF real_canvas;
			const auto render = [&strip, &canvas, &real_canvas](
						bool realistic) {
				const auto strip_ = QSharedPointer<
						TerminalStripDrawer::TrueTerminalStrip>{
					new TerminalStripDrawer::TrueTerminalStrip{strip}};
				const auto pattern = QSharedPointer<TerminalStripLayoutPattern>{
					new TerminalStripLayoutPattern};
				if (realistic)
				{
					if (real_canvas.isEmpty()) {
						real_canvas = TerminalStripDrawer::Realistic::
								boundingRect(strip_.data(), *pattern)
								.adjusted(-8, -8, 64, 64);
					}
					QImage image{real_canvas.size().toSize() + QSize{4, 4},
								 QImage::Format_ARGB32_Premultiplied};
					image.fill(Qt::transparent);
					QPainter painter{&image};
					painter.translate(-real_canvas.topLeft()
									  + QPointF{2, 2});
					TerminalStripDrawer::Realistic::paint(
						&painter, *strip_, *pattern,
						TerminalStripLayoutPattern::DrawStyle::
							RealisticPushIn);
					return image;
				}
				TerminalStripDrawer::TerminalStripDrawer drawer{strip_,
																pattern};
				if (canvas.isEmpty()) {
					canvas = drawer.boundingRect().adjusted(-8, -8, 64, 64);
				}
				QImage image{canvas.size().toSize() + QSize{4, 4},
							 QImage::Format_ARGB32_Premultiplied};
				image.fill(Qt::transparent);
				QPainter painter{&image};
				painter.translate(-canvas.topLeft() + QPointF{2, 2});
				drawer.paint(&painter);
				return image;
			};
			const auto ink = [](const QImage &image) {
				int count{0};
				for (int y = 0 ; y < image.height() ; ++y) {
					for (int x = 0 ; x < image.width() ; ++x) {
						if (qAlpha(image.pixel(x, y)) > 0) {
							++count;
						}
					}
				}
				return count;
			};

			const QImage without{render(false)};
			const QImage real_without{render(true)};

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			DialogCloser closer;
			drawShield(diagram, QPointF(60, 100), QPointF(300, 100));

			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield && shield->connectionPoint());
			QCOMPARE(shield->cableUuid(), cable->uuid());

				//The wire of the shield ends on a piece which is no
				//terminal of any strip: the strip draws the shield as PE.
			//A symbol which is no terminal, so the earth is what the
			//shield really lands on
			QVERIFY(addPlainSymbol(*diagram->project()));
			Element *other = place(diagram, QPointF(160, 300),
								   QStringLiteral("plain"));
			QVERIFY(other);
			QVERIFY(!shield->connectionPoint()->terminals().isEmpty());
			QVERIFY(!other->terminals().isEmpty());
			auto *wire = new Conductor(shield->connectionPoint()->terminals().first(),
									   other->terminals().first());
			QVERIFY(wire->isValid());
			diagram->addItem(wire);
			QCoreApplication::processEvents();

			QVERIFY2(strip->shieldsOf().pe.contains(cable->uuid()),
					 "the strip did not say the shield of this cable goes to PE");
			const QImage with_pe{render(false)};
			QVERIFY2(ink(with_pe) > ink(without),
					 "the ring and the PE symbol were not drawn");

			//The realistic style paints the cable through the same
			//Helpers::drawCables(), so it shows them too
			const QImage real_with_pe{render(true)};
			QVERIFY2(ink(real_with_pe) > ink(real_without),
					 "the realistic style did not draw the ring and "
					 "the PE symbol");

				//Landed on a terminal of the strip instead: the strip
				//draws that terminal, and the answer changes with it
			delete wire;
			auto *landing = new Conductor(shield->connectionPoint()->terminals().first(),
										  klemme->terminals().first());
			QVERIFY(landing->isValid());
			diagram->addItem(landing);
			ShieldShapeItem::settleStripFlags(&project);
			QCoreApplication::processEvents();

			QVERIFY2(!strip->shieldsOf().pe.contains(cable->uuid()),
					 "the strip said the shield goes to PE although it "
					 "lands on a terminal of the strip");
			const QImage with_terminal{render(false)};
			QVERIFY2(ink(with_terminal) != ink(with_pe),
					 "the shield landing on a terminal is drawn like the "
					 "one which goes to PE");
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
			const QPointF anchor(60, 100), cursor(300, 100);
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
			QVERIFY(shield->connectionPoint());
			QCOMPARE(shield->connectionPoint()->pos(), anchor);
				//The group travels with both of them, so a saved
				//project still selects and turns them as one thing
			const QUuid group = ItemGroups::groupOf(shield);
			QVERIFY(!group.isNull());
			QCOMPARE(ItemGroups::groupOf(shield->connectionPoint()), group);
		}

		//A wire arriving at the connection point in the same run of
		//the event loop as the ring is taken away: the shield must not
		//ask a folio it is no longer on for its project, and the mark
		//goes with the ring
		void aWireArrivingAsTheRingGoesDoesNotAskForAFolio()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

			TerminalStrip *strip = project.newTerminalStrip(
						QString(), QString(), QStringLiteral("X1"));
			QVERIFY(strip);
			Element *klemme = place(diagram, QPointF(200, 20));
			QVERIFY(klemme);
			QVERIFY(strip->addTerminal(klemme));

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			DialogCloser closer;
			drawShield(diagram, QPointF(60, 100), QPointF(300, 100));
			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield && shield->connectionPoint());
			Element *point = shield->connectionPoint();
			QVERIFY(!point->terminals().isEmpty());

			QUndoStack *stack = project.undoStack();
				//The wire arrives -- its styling waits for the next run
				//of the event loop -- and the ring is taken away before
				//that run happens
			auto *wire = new Conductor(point->terminals().first(),
									   klemme->terminals().first());
			stack->push(new AddGraphicsObjectCommand(wire, diagram));
			DiagramContent shield_content;
			shield_content.m_shapes << shield;
			stack->push(new DeleteQGraphicsItemCommand(diagram, shield_content));
			QCoreApplication::processEvents();

			QVERIFY(!onlyShield(diagram));
			QVERIFY2(!QET::infoFlagIsTrue(klemme->elementData().m_informations
										  .value(RealTerminal::shieldInfoKey()).toString()),
					 "the mark stayed after the ring was deleted");
		}

		//An unwired connection point is not drawn as going to the
		//earth: there is nothing grounded yet. The cable is ringed all
		//the same, because a shield is drawn for it
		void anUnwiredConnectionPointIsNotDrawnAsErded()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

			Element *core_end = elementAt(diagram, QPointF(100, 100));
			QVERIFY(core_end);
			TerminalStrip *strip = project.newTerminalStrip(
						QString(), QString(), QStringLiteral("X1"));
			QVERIFY(strip);
			QVERIFY(strip->addTerminal(core_end));

				//Out of the line of the connection point, so nothing
				//wires itself while the shield is drawn
			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			DialogCloser closer;
			drawShield(diagram, QPointF(60, 100), QPointF(300, 100));
			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield && shield->connectionPoint());
			QVERIFY2(shield->connectionPoint()->terminals().first()
					 ->conductors().isEmpty(),
					 "the connection point wired itself after all");
			QCoreApplication::processEvents();

			QVERIFY2(!strip->shieldsOf().pe.contains(cable->uuid()),
					 "an unwired connection point was drawn as going to "
					 "the earth");
			QVERIFY2(strip->shieldsOf().ring.contains(cable->uuid()),
					 "a cable which has a shield was not ringed");
		}
		//A mark a shield made goes with that shield: taking its wire
		//off, or the shield itself, takes the mark -- while a mark set
		//by hand, for a cable no shield shields, is kept. Both are
		//taken the way the Delete key takes them, as a step of its own
		void theMarkGoesWithTheShieldThatMadeIt()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

			TerminalStrip *strip = project.newTerminalStrip(
						QString(), QString(), QStringLiteral("X1"));
			QVERIFY(strip);
				//Out of the line of the connection point, so nothing is
				//wired by itself and the wire below is a step of its own
			Element *klemme = place(diagram, QPointF(200, 20));
			QVERIFY(klemme);
			QVERIFY(strip->addTerminal(klemme));

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			DialogCloser closer;
			drawShield(diagram, QPointF(60, 100), QPointF(300, 100));

			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield && shield->connectionPoint());
			Element *point = shield->connectionPoint();
			QVERIFY(!point->terminals().isEmpty());
			QVERIFY(point->terminals().first()->conductors().isEmpty());

			QUndoStack *stack = project.undoStack();
			const auto marked = [&klemme]() {
				return QET::infoFlagIsTrue(
							klemme->elementData().m_informations.value(
								RealTerminal::shieldInfoKey()).toString());
			};
			QVERIFY(!marked());

				//The wire of the shield, as a step of its own: the mark
				//follows it
			auto *wire = new Conductor(point->terminals().first(),
									   klemme->terminals().first());
			stack->push(new AddGraphicsObjectCommand(wire, diagram));
			QCoreApplication::processEvents();
			QVERIFY2(marked(), "the mark did not follow the wire");

				//The wire goes, the way the Delete key takes it: so
				//does the mark it made
			DiagramContent wire_content;
			wire_content.m_other_conductors << wire;
			stack->push(new DeleteQGraphicsItemCommand(diagram, wire_content));
			QCoreApplication::processEvents();
			QVERIFY2(!marked(),
					 "the mark stayed after the shield's wire was deleted");

				//Back again: the mark comes with it
			stack->undo();
			QCoreApplication::processEvents();
			QVERIFY2(marked(), "the mark did not come back with the wire");

				//The shield itself goes: so does the mark it made
			DiagramContent shield_content;
			shield_content.m_shapes << shield;
			stack->push(new DeleteQGraphicsItemCommand(diagram, shield_content));
			QCoreApplication::processEvents();
			QVERIFY2(!marked(), "the mark stayed after the shield was deleted");

				//A mark set by hand, for a cable no shield shields, is
				//kept -- nothing of this project's contradicts it
			Cable *by_hand = project.newCable();
			by_hand->setDesignation(QStringLiteral("W2"));
			ElementData data = klemme->elementData();
			data.m_informations.addValue(RealTerminal::shieldInfoKey(),
										 QStringLiteral("true"));
			data.m_informations.addValue(RealTerminal::shieldCableInfoKey(),
										 by_hand->uuid().toString());
			klemme->setElementData(data);
			ShieldShapeItem::settleStripFlagsWithoutAStep(&project);
			QCoreApplication::processEvents();
			QVERIFY2(marked(), "a mark set by hand was taken away");
		}

		//A deferred update of the marks pushes no step of its own: a
		//step pushed there would take the redo history of whoever
		//undid something away -- undoing to before a wire of a shield
		//and redoing it has to leave the steps after it redoable
		void aDeferredMarkUpdateKeepsTheRedoHistory()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

			TerminalStrip *strip = project.newTerminalStrip(
						QString(), QString(), QStringLiteral("X1"));
			QVERIFY(strip);
				//Out of the line of the connection point, so the shield
				//is not wired by itself and the wire below is a step of
				//its own
			Element *klemme = place(diagram, QPointF(200, 20));
			QVERIFY(klemme);
			QVERIFY(strip->addTerminal(klemme));

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			DialogCloser closer;
			drawShield(diagram, QPointF(60, 100), QPointF(300, 100));
			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield && shield->connectionPoint());
			QVERIFY(shield->connectionPoint()->terminals().first()
					->conductors().isEmpty());

			QUndoStack *stack = project.undoStack();

				//The wire of the shield as a step of its own: the
				//deferred update of the marks follows it
			auto *wire = new Conductor(shield->connectionPoint()->terminals().first(),
									   klemme->terminals().first());
			stack->push(new AddGraphicsObjectCommand(wire, diagram));
			QCoreApplication::processEvents();
			QVERIFY2(QET::infoFlagIsTrue(klemme->elementData().m_informations
										 .value(RealTerminal::shieldInfoKey()).toString()),
					 "the mark did not follow the wire of the shield");

				//A step after the wire, which has to survive the
				//deferred update when the wire is redone
			int state = 0;
			Element *other = ElementFactory::Instance()->createElement(
						ElementsLocation(QStringLiteral("embed://import/clamp.elmt"),
										 &project), nullptr, &state);
			QVERIFY(other && !state);
			stack->push(new AddGraphicsObjectCommand(other, diagram,
													 QPointF(300, 20)));

				//Undo as far as the wire of the shield, whatever steps
				//stand between it and the top of the stack
			Element *point = shield->connectionPoint();
			while (!point->terminals().first()->conductors().isEmpty()
				   && stack->canUndo()) {
				stack->undo();
			}
			QCoreApplication::processEvents();
			QVERIFY(point->terminals().first()->conductors().isEmpty());

				//Redo as far as the wire again: the deferred update of
				//the marks follows it and must leave what stands after
				//it on the stack redoable
			while (point->terminals().first()->conductors().isEmpty()
				   && stack->canRedo()) {
				stack->redo();
			}
			QCoreApplication::processEvents();
			QVERIFY2(!point->terminals().first()->conductors().isEmpty(),
					 "the wire of the shield did not come back");
			QVERIFY2(stack->canRedo(),
					 "the deferred mark update took the redo history of "
					 "the steps after the wire away");
		}

		//A shield which lands on a terminal of another strip is ringed
		//around its cable, not drawn as going to the earth: only a
		//shield landing on no terminal at all goes to the earth
		void aShieldOnATerminalElsewhereIsRingedNotErded()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

				//One end of the cable is a terminal of the strip: the
				//strip draws that cable, and the ring goes around it
			Element *core_end = elementAt(diagram, QPointF(100, 100));
			QVERIFY(core_end);
			TerminalStrip *strip = project.newTerminalStrip(
						QString(), QString(), QStringLiteral("X1"));
			QVERIFY(strip);
			QVERIFY(strip->addTerminal(core_end));

				//A terminal in no strip at all, which the shield lands on
			Element *elsewhere = place(diagram, QPointF(160, 300));
			QVERIFY(elsewhere);

			const auto inkOf = [&strip]() {
				TerminalStripDrawer::TerminalStripDrawer drawer{
					QSharedPointer<TerminalStripDrawer::TrueTerminalStrip>{
						new TerminalStripDrawer::TrueTerminalStrip{strip}},
					QSharedPointer<TerminalStripLayoutPattern>{
						new TerminalStripLayoutPattern}};
				const QRectF bounds = drawer.boundingRect().adjusted(-8, -8,
																	64, 64);
				QImage image{bounds.size().toSize() + QSize{4, 4},
							 QImage::Format_ARGB32_Premultiplied};
				image.fill(Qt::transparent);
				QPainter painter{&image};
				painter.translate(-bounds.topLeft() + QPointF{2, 2});
				drawer.paint(&painter);
				painter.end();
				int count{0};
				for (int y = 0 ; y < image.height() ; ++y) {
					for (int x = 0 ; x < image.width() ; ++x) {
						if (qAlpha(image.pixel(x, y)) > 0) {
							++count;
						}
					}
				}
				return count;
			};

			const int without{inkOf()};

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			DialogCloser closer;
			drawShield(diagram, QPointF(60, 100), QPointF(300, 100));
			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield && shield->connectionPoint());
			QVERIFY(!shield->connectionPoint()->terminals().isEmpty());
			QVERIFY(!elsewhere->terminals().isEmpty());
			auto *wire = new Conductor(shield->connectionPoint()->terminals().first(),
									   elsewhere->terminals().first());
			diagram->addItem(wire);
			QCoreApplication::processEvents();

			QVERIFY2(!strip->shieldsOf().pe.contains(cable->uuid()),
					 "the strip drew the shield as going to the earth "
					 "although it lands on a terminal");
			QVERIFY2(strip->shieldsOf().ring.contains(cable->uuid()),
					 "the strip did not ring a cable which has a shield");
			QVERIFY2(inkOf() > without,
					 "the ring was not drawn around a cable whose shield "
					 "lands on a terminal of another strip");
		}
		//A shield carried to another folio leaves its old wire behind
		//on the folio it came from: that wire is not its connection any
		//more, so the strip does not draw the shield as going to the
		//earth
		void aShieldCarriedToAnotherFolioKeepsNoEarth()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

			Element *core_end = elementAt(diagram, QPointF(100, 100));
			QVERIFY(core_end);
			TerminalStrip *strip = project.newTerminalStrip(
						QString(), QString(), QStringLiteral("X1"));
			QVERIFY(strip);
			QVERIFY(strip->addTerminal(core_end));

				//A symbol which is no terminal: while the shield stands
				//here, it goes to the earth
			QVERIFY(addPlainSymbol(*diagram->project()));
			Element *earth = place(diagram, QPointF(160, 300),
								   QStringLiteral("plain"));
			QVERIFY(earth);

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			DialogCloser closer;
			drawShield(diagram, QPointF(60, 100), QPointF(300, 100));
			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield && shield->connectionPoint());
			Element *point = shield->connectionPoint();
			QVERIFY(!point->terminals().isEmpty());
			auto *wire = new Conductor(point->terminals().first(),
									   earth->terminals().first());
			diagram->addItem(wire);
			QCoreApplication::processEvents();
			QVERIFY2(strip->shieldsOf().pe.contains(cable->uuid()),
					 "the shield was not drawn as going to the earth "
					 "while it stands here");

				//Carried to another folio, with the wire left behind
			Diagram *other = project.addNewDiagram();
			other->addItem(shield);
			other->addItem(point);
			QCoreApplication::processEvents();
			QVERIFY2(!point->terminals().first()->conductors().isEmpty(),
					 "the test needs the old wire to still be standing");

			QVERIFY2(!strip->shieldsOf().pe.contains(cable->uuid()),
					 "the strip still drew the shield as going to the "
					 "earth although its wire is on another folio");
		}
		//A shield drawn before its cable takes that cable up when it
		//comes: the ring is drawn around a cable, so a shield drawn
		//first has none until one runs under it
		void aShieldDrawnBeforeItsCablePicksItUpWhenItComes()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));

				//The shield first: no cable runs under its ring yet, and
				//the question it asks is answered with Yes -- draw it
				//anyway, for an internal connection
			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			DialogCloser closer(true);
			drawShield(diagram, QPointF(60, 100), QPointF(300, 100));
			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield);
			QVERIFY2(shield->cableUuid().isNull(),
					 "the shield found a cable before one was drawn");

				//Now the cable is pulled in under the ring
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100),
							  QPointF(260, 100)));
			QCoreApplication::processEvents();
			QCOMPARE(shield->cableUuid(), cable->uuid());

				//And a strip holding that cable rings it
			Element *core_end = elementAt(diagram, QPointF(100, 100));
			QVERIFY(core_end);
			TerminalStrip *strip = project.newTerminalStrip(
						QString(), QString(), QStringLiteral("X1"));
			QVERIFY(strip);
			QVERIFY(strip->addTerminal(core_end));
			QVERIFY2(strip->shieldsOf().ring.contains(cable->uuid()),
					 "the strip does not ring a cable its shield took up");

				//The cable goes, and a new one is pulled in where the
				//old one stood: the shield says none for the cable which
				//is gone and takes the new one up -- its field still
				//names the dead cable, and that must not keep it
			QVERIFY(project.removeCable(cable));
			Cable *replacement = project.newCable();
			replacement->setDesignation(QStringLiteral("W2"));
			QVERIFY(wireCable(diagram, replacement, QPointF(120, 100),
							  QPointF(240, 100)));
			QCoreApplication::processEvents();
			QCOMPARE(shield->cableUuid(), replacement->uuid());
			QVERIFY2(strip->shieldsOf().ring.contains(replacement->uuid()),
					 "the strip does not ring the cable which replaced "
					 "the deleted one");
		}
		//The wire of a shield is no wire of the terminal it lands on:
		//the strip draws it as the shield's stub under the strip, with
		//its ring, and must not draw it above as a wire of its own
		void theWireOfAShieldIsNoWireOfTheStrip()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

			TerminalStrip *strip = project.newTerminalStrip(
						QString(), QString(), QStringLiteral("X1"));
			QVERIFY(strip);
			Element *klemme = place(diagram, QPointF(60, 20));
			QVERIFY(klemme);
			QVERIFY(strip->addTerminal(klemme));

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			DialogCloser closer;
			drawShield(diagram, QPointF(60, 100), QPointF(300, 100));
			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield && shield->connectionPoint());
			QVERIFY(!shield->connectionPoint()->terminals().first()
					->conductors().isEmpty());

			const auto reals = strip->realTerminals();
			QVERIFY(!reals.isEmpty());
			QVERIFY2(reals.first()->wires().isEmpty(),
					 "the wire of the shield was drawn as a wire of the "
					 "terminal above the strip");
		}

		//A shield behind two linked reports comes down where they run
		//to: that is no earth, and the strip draws no PE for it. An
		//unlinked report is an end, and there the shield goes to the
		//earth
		void aShieldBehindLinkedReportsIsNoEarth()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Cable *cable = project.newCable();
			cable->setDesignation(QStringLiteral("W1"));
			QVERIFY(wireCable(diagram, cable, QPointF(100, 100), QPointF(260, 100)));

			Element *core_end = elementAt(diagram, QPointF(100, 100));
			QVERIFY(core_end);
			TerminalStrip *strip = project.newTerminalStrip(
						QString(), QString(), QStringLiteral("X1"));
			QVERIFY(strip);
			QVERIFY(strip->addTerminal(core_end));

			QVERIFY(addReportSymbols(*diagram->project()));
			Element *here = place(diagram, QPointF(160, 200),
								  QStringLiteral("report_next"));
			Element *far_away = place(diagram, QPointF(300, 400),
									  QStringLiteral("report_prev"));
			QVERIFY(here && far_away);
			QVERIFY(!here->terminals().isEmpty());
			QVERIFY(!far_away->terminals().isEmpty());

			diagram->setEventInterface(new DiagramEventAddShield(diagram));
			DialogCloser closer;
			drawShield(diagram, QPointF(60, 100), QPointF(300, 100));
			ShieldShapeItem *shield = onlyShield(diagram);
			QVERIFY(shield && shield->connectionPoint());
			auto *wire = new Conductor(shield->connectionPoint()->terminals().first(),
									   here->terminals().first());
			diagram->addItem(wire);
			QCoreApplication::processEvents();

				//Not linked yet: the shield goes nowhere, and the
				//strip draws it as going to the earth
			QVERIFY2(strip->shieldsOf().pe.contains(cable->uuid()),
					 "an unlinked report was not drawn as going to the "
					 "earth");

				//Linked, and the partner runs to a terminal: the shield
				//comes down there, which is no earth
			here->linkToElement(far_away);
			Element *terminal = place(diagram, QPointF(340, 440));
			QVERIFY(terminal && !terminal->terminals().isEmpty());
			auto *far_wire = new Conductor(far_away->terminals().first(),
										   terminal->terminals().first());
			diagram->addItem(far_wire);
			QCoreApplication::processEvents();

			QVERIFY2(!strip->shieldsOf().pe.contains(cable->uuid()),
					 "the strip drew the shield as going to the earth "
					 "although it comes down on a terminal behind two "
					 "linked reports");
			QVERIFY2(strip->shieldsOf().ring.contains(cable->uuid()),
					 "the cable lost its ring");
		}
};

QET_APP_TEST_MAIN(tst_shieldtool)
#include "tst_shieldtool.moc"
