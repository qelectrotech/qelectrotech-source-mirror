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
#ifndef CONDUCTOR_H
#define CONDUCTOR_H
#include <autoNum/assignvariables.h>
#include <conductorproperties.h>
#include <dataBase/conductorlayout.h>
#include <dataBase/conductorpath.h>
#include <properties/potentialtypes.h>

#include <QElapsedTimer>
#include <QGraphicsPathItem>
#include <QPointer>
#include <QSet>
#include <QUuid>

#include <optional>

class ConductorProfile;
class ConductorSegmentProfile;
class Diagram;
class projectDataBase;
class Terminal;
class ConductorSegment;
class ConductorTextItem;
class ConductorDefinitionMark;
class ConductorEndLabels;
class Element;
class QETDiagramEditor;
class NumerotationContext;
class QetGraphicsHandlerItem;
class QUndoCommand;

typedef QPair<QPointF, Qt::Corner> ConductorBend;
typedef QHash<Qt::Corner, ConductorProfile> ConductorProfilesGroup;
/**
	This class represents a conductor, i.e. a wire between two element
	terminals.
*/
class Conductor : public QGraphicsObject
{
	Q_OBJECT

	Q_PROPERTY(QPointF pos READ pos WRITE setPos)
	Q_PROPERTY(int animPath READ fakePath WRITE updatePathAnimate)
	Q_PROPERTY(ConductorProperties properties READ properties WRITE setProperties)
	Q_PROPERTY(autonum::sequentialNumbers sequenceNum READ sequenceNum WRITE setSequenceNum)

	signals:
		void propertiesChange();
			/// The function of this wire changed: a project chaining its
			/// folio reports by that function looks its chains over again.
			/// The wire is given with it, so only the reports it ends on
			/// are looked at (QETProject::reportKeySourceChanged())
		void functionChanged(Conductor *conductor);
	
	public:
		Conductor(Terminal *, Terminal *);
		~Conductor() override;

		bool isValid() const;
	
	private:
		Conductor(const Conductor &);

	public:
		enum { Type = UserType + 1001 };
		enum Highlight { None, Normal, Alert };

		Terminal *terminal1;
		Terminal *terminal2;
	
	public:
		/**
			@brief type
			Enable the use of qgraphicsitem_cast
			to safely cast a QGraphicsItem into a conductor.
			@return the QGraphicsItem type
		*/
		int type() const override { return Type; }
		Diagram *diagram() const;
		ConductorTextItem *textItem() const;
		QUuid uuid() const {return m_uuid;}
		void newUuid();	//create new uuid for this conductor
		void setUuid(const QUuid &uuid);	//saved from now on
		void updatePath(const QRectF & = QRectF());
		void routeAgain();
		void translateRoute(const QPointF &movement);
		void takeRoute();
		void restoreProfiles(const ConductorProfilesGroup &profiles);

		//This method do nothing, it's only made to be used with Q_PROPERTY
		//It's used to anim the path when is change
		void updatePathAnimate(const int = 1) {updatePath();}
		int fakePath() {return 1;}

		void paint(
				QPainter *,
				const QStyleOptionGraphicsItem *,
				QWidget *) override;
		QRectF boundingRect() const override;
		QPainterPath shape() const override;
		virtual QPainterPath nearShape() const;
			/// Its two ends on the same point: see endsTouch()
		bool endsTouch() const;
		qreal length() const;
		ConductorSegment *middleSegment();
		QPointF posForText(Qt::Orientations &flag);
		void refreshText();
		void setPath(const QPainterPath &path);
		QPainterPath path() const;

	public:
		static bool valideXml (QDomElement &);
		static bool outlinesLightWires();
		static void setOutlinesLightWires(bool outline);
		static bool drawsCoreColors();
		static void setDrawsCoreColors(bool draw);
		static QUndoCommand *followDrawingStandard(
				const QList<Conductor *> &conductors, bool iec);
		bool fromXml (QDomElement &);
		QDomElement toXml (
				QDomDocument &,
				QHash<Terminal *,
				int> &,
				const QSet<QUuid> &shared_uuids = QSet<QUuid>()) const;
	private:
		bool pathFromXml(const QDomElement &);
		int segmentsFromXml(const QDomElement &parent);
		void routedPathFromXml(const QDomElement &);
		bool routedEndsMatch(const QDomElement &routed) const;

	public:
		QVector <QPointF> handlerPoints() const;
		QList<QPointF> scenePoints() const;
		QList<QPointF> automaticScenePoints();
		const QList<ConductorSegment *> segmentsList() const;
		bool moveSegment(int index, qreal dx, qreal dy);
		bool canSetPathPoints(const QList<QPointF> &scene_points) const;
		bool setPathPoints(const QList<QPointF> &scene_points);

		void setPropertyToPotential(
				const ConductorProperties &property,
				bool only_text = false);
		void setProperties(const ConductorProperties &properties);
		ConductorProperties properties() const;
			/// The medium this conductor carries: electrical, a pipe or a
			/// signal (ConductorProperties::m_medium). Set once, by the
			/// terminal it starts from or by the file
		TerminalData::Medium medium() const {return m_properties.m_medium;}
			/// The first wire of @p conductors, the only ones with a
			/// potential; nullptr when there are only pipes and signals
		static Conductor *firstWire(const QList<Conductor *> &conductors);
			/// This wire's own copy of its properties, whatever the store holds
		ConductorProperties ownProperties() const {return m_properties;}
			/// Where this wire sits and how its text was placed, from its own
			/// members, never from the store
		ConductorLayout ownLayout() const;
		void storeLayout();
			/// The segments toXml() writes for this wire (none if the user
			/// did not reshape it), from its own members, never from the store
		ConductorPath ownPath() const;
			/// The saved path toXml() writes for this wire in a project that
			/// keeps wire shapes (none if reshaped, or not kept)
		ConductorRoutedPath ownRoutedPath() const;
		void storePath();
			/// The shape this wire has is the one saved in the <routed>
			/// block of its file, not one routed in this session: see toXml()
		bool hasRoutedPath() const {return m_routed_path && !modified_path;}
		void forgetRoutedPath();
			/// The points this wire is drawn through
		QList<QPointF> pathPoints() const {return segmentsToPoints();}
			/// The saved path a wire remembers (rememberRoutedPath()):
			/// what Reset conductors takes away and its undo gives back
		struct SavedRoute {
			QList<QPointF> points;   ///< in scene coordinates
			QPointF end1, end2;
			Qet::Orientation o1 = Qet::North, o2 = Qet::North;
		};
			/// Whether this wire remembers a saved path, drawn now or not
		bool hasSavedRoute() const {return m_routed_points.size() >= 2;}
		SavedRoute savedRoute() const;
		void restoreSavedRoute(const SavedRoute &route);
			/// The order wires were made in this session: a project's are
			/// made in the order its file lists them
		quint64 creationRank() const {return m_creation_rank;}
			/// Records which cable core this conductor shows and writes the
			/// label that assignment generates (15W1:br) into its cable
			/// field. Deliberately not routed through
			/// setPropertyToPotential(): a core of a cable belongs to this
			/// conductor alone and must never spill over a pass-through
			/// terminal onto the neighbouring half conductor.
		void setCableReference(const QString &label,
							   const QUuid &cable_uuid,
							   int slot,
							   const QString &section = QString());

		void setProfile(const ConductorProfile &, Qt::Corner);
		ConductorProfile profile(Qt::Corner) const;
		void setProfiles(const ConductorProfilesGroup &);
		ConductorProfilesGroup profiles() const;
		void calculateTextItemPosition();
		void updateDefinitionMark();
		void updateEndLabels();
		QList<Conductor *> cornerChain();
		void updateTextVisibility();
		virtual Highlight highlight() const;
		virtual void setHighlighted(Highlight);
		QSet<Conductor *> relatedPotentialConductors(
				const bool all_diagram = true,
				QList <Terminal *> *t_list=nullptr,
				const bool ignore_function_separation = false,
				const bool stop_at_report_links = false);
		QSet<Conductor *> functionSeparatedConductors(
				const bool all_diagram = true);
		void applySeparatedNodeProperties(ConductorProperties &properties);
		void applySeparatedNodePropertiesIfEmpty();
		void applyNextPotentialType();
		QETDiagramEditor* diagramEditor() const;
		void editProperty ();

		autonum::sequentialNumbers sequenceNum () const
		{return m_autoNum_seq;}
			/// Replace the numbers without redrawing the text; the project
			/// database follows
		void replaceSequenceNum(const autonum::sequentialNumbers& sn);
		void setSequenceNum(const autonum::sequentialNumbers& sn);
		void storeSequence();

		QList<QPointF> junctions() const;
		QPainterPath paintedPath() const;
		QColor drawnColor() const;
		bool potentialTypeFormat(PotentialType *type) const;
		qreal drawnWidth() const;

	private:
		qreal textClearance() const;
		bool textCrossesOtherWires(
				std::optional<QSet<Conductor *>> &potential);
		bool textCoversSymbols() const;
		void placeTextsCrossed();
		void slideTextOffOtherWires(const QPointF &anchor,
									Qt::Orientations orientation);
		void setUpConnectionForFormula(
				QString old_formula, QString new_formula);
		autonum::sequentialNumbers m_autoNum_seq;

	public:
		void setFreezeLabel(bool freeze);
		bool isAutomatic() const { return m_automatic; }
		void setAutomatic(bool automatic);
			/// Drawn grey while its symbol is dragged: an automatic wire
			/// is worked out anew once the symbol is put down
		bool isPreview() const { return m_preview; }
		void setPreview(bool preview) { if (m_preview != preview) { m_preview = preview; update(); } }
		bool hidesPlaceholder() const;
		bool isFreezeLabel() const { return m_freeze_label; }
		bool markReplacesText() const;
	
	public slots:
		void displayedTextChanged();
	
	protected:
		void mouseDoubleClickEvent(
				QGraphicsSceneMouseEvent *event) override;
		void mousePressEvent(QGraphicsSceneMouseEvent *event) override;
		void mouseReleaseEvent(
				QGraphicsSceneMouseEvent *event) override;
		void hoverEnterEvent(QGraphicsSceneHoverEvent *event) override;
		void hoverLeaveEvent(QGraphicsSceneHoverEvent *event) override;
		QVariant itemChange(
				GraphicsItemChange, const QVariant &) override;
		bool sceneEventFilter(
				QGraphicsItem *watched, QEvent *event) override;

	private:
		void adjustHandlerPos();
		
		void handlerMousePressEvent(
				QetGraphicsHandlerItem *qghi,
				QGraphicsSceneMouseEvent *event);
		void handlerMouseMoveEvent(
				QetGraphicsHandlerItem *qghi,
				QGraphicsSceneMouseEvent *event);
		void handlerMouseReleaseEvent(
				QetGraphicsHandlerItem *qghi,
				QGraphicsSceneMouseEvent *event);
		void addHandler();
		void removeHandler();
		
		
		QVector<QetGraphicsHandlerItem *> m_handler_vector;
		int m_vector_index = -1;
			/// When and where the wire itself was last pressed: a press on
			/// a handle right after it is the second click of a double-click
		QElapsedTimer m_last_press;
		QPointF m_last_press_pos;
		bool m_mouse_over;
			///Hop path cache for paintedPath(), valid while no conductor geometry changed
		mutable QPainterPath m_hops_path;
		mutable quint64 m_hops_generation = 0;
		mutable int m_hops_mode = -1;
			/// Functional properties
		ConductorProperties m_properties;
			/// Text input for non simple, non-singleline conductors
		ConductorTextItem *m_text_item;
		ConductorDefinitionMark *m_definition_mark = nullptr;
		ConductorEndLabels *m_end_labels = nullptr;
			/// Segments composing the conductor
		ConductorSegment *segments;
			/// Attributes related to mouse interaction
		bool m_moving_segment;
		int moved_point;
		qreal m_previous_z_value;
		ConductorSegment *m_moved_segment;
		QPointF before_mov_text_pos_;
			/// Whether the conductor was manually modified by users
		bool modified_path;
			/// Profiles were given before it was on a folio (setProfiles())
		bool m_profiles_waiting = false;
			/// Whether the current path is the saved one (hasRoutedPath())
		bool m_routed_path = false;
			/// The path saved in the file's <routed> block, in scene
			/// coordinates, and the ends it runs between: drawn again
			/// whenever the ends are back there (useRoutedPath()), so that
			/// undoing a move or a reshape gives back the saved shape. Empty
			/// when there is none, or after Reset conductors
		QList<QPointF> m_routed_points;
		QPointF m_routed_end1, m_routed_end2;
		Qet::Orientation m_routed_o1 = Qet::North, m_routed_o2 = Qet::North;
		void rememberRoutedPath();
		bool useRoutedPath(const QPointF &, Qet::Orientation, const QPointF &, Qet::Orientation);
			/// Whether the current profile should be saved as soon as possible
		bool has_to_save_profile;
			/// conductor profile: "photography" of what the conductor is supposed to look
			/// like - there is one profile per kind of traject
		ConductorProfilesGroup conductor_profiles;
			/// Define whether and how the conductor should be highlighted
		Highlight must_highlight_;
		bool m_valid;
			/// Null once its terminal is gone: a step that is undone and
			/// then dropped can delete a symbol before the wires it added
		QPointer<Terminal> m_terminal1_alive;
		QPointer<Terminal> m_terminal2_alive;
		bool m_freeze_label = false;
			/// Made by AutoConnect: removed again when its ends leave the line
		bool m_automatic = false;
		bool m_preview = false;
		QUuid m_uuid;
			/// false when m_uuid was synthesized by fromXml() because the
			/// file had none -- toXml() must not persist that value, or
			/// every reload mints and saves a new random one (see #754).
		bool m_persist_uuid = true;
		quint64 m_creation_rank = 0;
		void uuidChanged(const QUuid &old_uuid);
		projectDataBase *placedStore() const;
		void storeProperties();

			/// QPen et QBrush objects used to draw conductors
		static QPen conductor_pen;
		static QBrush conductor_brush;
		static bool pen_and_brush_initialized;
		QPainterPath m_path;
	
	private:
		void segmentsToPath();
		void saveProfile(bool = true);
		bool keepsRoute() const;
		const ConductorProfile *keptRoute() const;
		void applyKeptRoute();
		void followRoute(const ConductorProfile &route);
		void generateConductorPath(const QPointF &, Qet::Orientation, const QPointF &, Qet::Orientation, bool go_round = false);
		bool turnsAtTerminals() const;
		void updateConductorPath(const QPointF &, Qet::Orientation, const QPointF &, Qet::Orientation);
		uint segmentsCount(QET::ConductorSegmentType = QET::Both) const;
		QList<QPointF> segmentsToPoints() const;
		bool hasDoubledBackStub() const;
		void dropDoubledBackStubs();
		QList<ConductorBend> bends() const;
		bool bendMakesJunction(const Conductor *, const QPointF &, Qt::Corner) const;

		void pointsToSegments(const QList<QPointF>&);
		Qt::Corner currentPathType() const;
		void deleteSegments();
		static int getCoeff(const qreal &, const qreal &);
		static int getSign(const qreal &);
		QHash<ConductorSegmentProfile *, qreal> shareOffsetBetweenSegments(const qreal &offset, const QList<ConductorSegmentProfile *> &, const qreal & = 0.01) const;
		static QPointF extendTerminal(const QPointF &, Qet::Orientation, qreal = 10);
		static Qt::Corner movementType(const QPointF &, const QPointF &);
		static QPointF movePointIntoPolygon(const QPointF &, const QPainterPath &);
};

Conductor * longestConductorInPotential (Conductor *conductor, bool all_diagram = false);
QList <Conductor *> relatedConductors (const Conductor *conductor);


//return true if @a is between or at @b and @c.
template <typename T>
bool isBetween (const T a, const T b, const T c) {
	return (b <= c)? (a >= b && a <= c) : (a <= b && a >= c);
}

#endif
