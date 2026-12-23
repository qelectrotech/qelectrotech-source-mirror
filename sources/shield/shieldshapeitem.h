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
#ifndef SHIELDSHAPEITEM_H
#define SHIELDSHAPEITEM_H

#include <qetgraphicsitem/qetshapeitem.h>

#include <QList>
#include <QSet>
#include <QPointer>
#include <QUuid>

class Diagram;
class Element;
class QETProject;
class Conductor;
class QUndoCommand;

/**
	@brief The ShieldShapeItem class draws the shield of one cable.

	It is an ordinary ellipse of the drawing -- the dash-dot ring drawn
	around the cable -- plus what makes it a shield: which cable it
	shields, and the connection point it is wired from, which
	a short line joins to the ring.

	The line is not stored: it is worked out from where the connection point
	stands, so dragging that symbol takes the line with it, with no undo
	step of its own -- the same rule as a wire follows its terminal.
*/
class ShieldShapeItem : public QetShapeItem
{
	Q_OBJECT

	public:
		ShieldShapeItem(const QPointF &p1 = QPointF(),
						const QPointF &p2 = QPointF(),
						QGraphicsItem *parent = nullptr);
		~ShieldShapeItem() override;

			///True when @a e is a shape written as a shield: the folio
			///reads one back as a ShieldShapeItem and not as a plain
			///ellipse, the way it tells a structure box
		static bool isShieldXml(const QDomElement &e);
		bool fromXml(const QDomElement &e) override;
		QDomElement toXml(QDomDocument &document) const override;
			///The shield's own window: which way its connection point
			///faces, and which cable it shields -- not the properties
			///of an ordinary shape
		void editProperty() override;

			///The cable whose conductors this ring surrounds
		QUuid cableUuid() const {return m_cable_uuid;}
		void setCableUuid(const QUuid &uuid);

			///The identity of the connection point the shield is wired
			///from, as saved; the symbol itself once it is found
		QUuid connection_pointUuid() const {return m_connection_uuid;}
		Element *connectionPoint() const {return m_connection_point.data();}
			///Takes @a element as the connection point of this shield,
			///or none when it is null. Called by the folio when a symbol
			///arrives or leaves, and by the tool which draws the shield
		void setConnectionPoint(Element *element);

		QRectF boundingRect() const override;
		QPainterPath shape() const override;
		void paint(QPainter *painter,
				   const QStyleOptionGraphicsItem *option,
				   QWidget *widget) override;

			///Where the line to the connection point begins: the point of the
			///ring which faces it, or a null point when there is no
			///connection point to draw a line to
		QPointF lineStart() const;
			///Where the line ends: where the connection point stands
		QPointF lineEnd() const;
			///The point of the ring @a rect which faces @a towards:
			///where a line coming from there meets the ring, worked out
			///from the ellipse rather than from its bounding box, so it
			///touches the ring wherever the ring is shaped
		static QPointF ringPointTowards(const QRectF &rect, const QPointF &towards);

			///Looks the connection point up again, by its uuid and failing that
			///by where this shield last saved it standing -- a pasted
			///symbol carries a new uuid and stands where the shield says
		void resolveConnectionPoint();
			///Tell the terminal strips which terminal the shields of
			///@a project land on, so they can draw the ring there. The
			///changes go to @a step, or to a step of its own when that
			///is null -- then this pushes it too
			///@a leaving : cables of shields which are on their way out
			///of the project, so their marks go with them even though
			///they are not on a folio any more by the time this runs
		static void settleStripFlags(QETProject *project,
									QUndoCommand *step = nullptr,
									const QSet<QUuid> &leaving = {});
			///The same, applied without a step of its own: the marks are
			///read from the shields every time, so they need no history
			///of their own -- and a step pushed from a deferred call
			///would take the redo history of whoever undid something
		static void settleStripFlagsWithoutAStep(
				QETProject *project, const QSet<QUuid> &leaving = {});

			///The connection point of one of @a project's shields goes along
			///when @a moved is moved, the way a wire follows its
			///terminal. Called by Element, where the bridges are called
		static void followConnectionPoint(QETProject *project, Element *moved);

			///The element the wire from the connection point ends on:
			///where this shield comes down, or null when the connection
			///point is not wired. What a terminal strip reads to tell a
			///shield landing on one of its terminals from one which goes
			///to PE. A report is not an end: the walk goes on through
			///it, to its partner and along the wire that partner is
			///wired with, so a shield behind two linked reports comes
			///down where they run to
		Element *landingElement() const;

			///True when @a conductor is the wire from the connection
			///point of a shield. The terminal strips draw that as the
			///shield's stub under the strip, with its ring, and must
			///not draw it above as a wire of the terminal's own
		static bool isShieldWire(const Conductor *conductor);

			///The shields drawn on the folios of @a project, the ones a
			///terminal strip of that project asks to find those of its
			///own cables. Nothing when @a project is null
		static QList<ShieldShapeItem *> shieldsInProject(QETProject *project);

			///Give every shield of @a project which has no cable -- or
			///whose cable was deleted -- the one cable standing under
			///its ring: the ring is drawn around a cable, so a shield
			///drawn before its cable has none until one comes. Asked of CableManager after the cables of a
			///project changed. Only an unambiguous one is taken -- with
			///several under the ring the user names them in the
			///properties window
		static void adoptCablesUnderTheirRings(QETProject *project);

	signals:
			///The cable or the connection point changed: everything
			///worked out from them, the terminal strip first, says so
		void shieldChanged();

	protected:
		QVariant itemChange(GraphicsItemChange change,
							const QVariant &value) override;

	private:
			///The shield holds a connection point now: hear the wires
			///arriving on it and style the ones already standing there
		void tookConnectionPoint();
			///The strips are told which terminal this shield lands on,
			///for a shield read in with its project: those wires are
			///already there, so nothing which fires for a wire arriving
			///now ever runs for them. Applied without a step of its
			///own, because being read is not a change anybody made
		void settleStripFlagsOnceRead();
			///Hears the wires which arrive on the connection point, and
			///styles the ones already standing on it
		void watchConnectionPointTerminals();
			///The connection point turned or moved: it may stand in
			///line with a terminal it faces now, which is the moment
			///the project's automatic wiring connects it -- the same
			///moment a symbol placed by hand gets its wire
		void settleConnection();
			///The same, once the change this follows is through
		void settleStripFlagsLater();
		void markShieldWires();
			///A wire of a shield is drawn the way a shield is drawn:
			///black and dash-dot, the pattern of the ring and not a
			///colour of its own. Only a wire which arrives now
			///is restyled -- one read in with the project keeps what it
			///was saved with
		void markShieldWire(Conductor *conductor);
			///Hears the symbols coming and going of @a diagram, the
			///folio this shield is on, and nothing else
		void watchDiagram(Diagram *diagram);
			///Where the connection point stood, from the middle of the ring:
			///saved with the shield, and what finds the symbol again
			///when its uuid is not the one saved
		QPointF connectionPointOffset() const;

	private:
		QUuid m_cable_uuid;
		QUuid m_connection_uuid;
		QPointer<Element> m_connection_point;
		QPointF m_connection_offset;
			///The folio whose symbols this shield hears coming and going
		QPointer<Diagram> m_watched;
			///True from the moment this shield is read in until its
			///connection point is found: the search runs once, and only
			///then may the place it saved say which symbol that is
		bool m_lookup_pending = false;
};

#endif // SHIELDSHAPEITEM_H
