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
#ifndef ELEMENT_H
#define ELEMENT_H

#include <ElementsCollection/elementslocation.h>
#include <NameList/nameslist.h>
#include <autoNum/assignvariables.h>
#include <diagramcontext.h>
#include <dataBase/elementplacement.h>
#include <qet.h>
#include "qetgraphicsitem.h"
#include <properties/elementdata.h>
#include <properties/terminallabel.h>

#include <QColor>
#include <QHash>
#include <optional>
#include <QSet>
#include <QPicture>
#include <algorithm>

class QETProject;
class Terminal;
class Conductor;
class DynamicElementTextItem;
class ElementTextItemGroup;
class QUndoCommand;

/**
	This is the base class for electrical elements.
*/
class projectDataBase;

class Element : public QetGraphicsItem
{
	friend class DiagramEventAddElement;
	friend class DynamicElementTextItem;
	friend class ElementTextItemGroup;

	Q_OBJECT
	Q_PROPERTY(bool horizontalMirror READ hasHorizontalMirror WRITE setHorizontalMirror NOTIFY mirrorChanged)
	Q_PROPERTY(bool verticalMirror READ hasVerticalMirror WRITE setVerticalMirror NOTIFY mirrorChanged)
	Q_PROPERTY(QVariantMap potentialSources READ potentialSourcesMap WRITE setPotentialSourcesMap)
	Q_PROPERTY(bool shownAsDot READ isShownAsDot WRITE setShownAsDot)
	Q_PROPERTY(qreal symbolScale READ symbolScale WRITE setSymbolScale)
	Q_PROPERTY(QString layer READ layer WRITE setLayer)
	Q_PROPERTY(bool reportStar READ isReportStar WRITE setReportStar)
	Q_PROPERTY(QString pairOf READ pairOfText WRITE setPairOfText)

	public:
			/**
				@brief The kind enum
				Used to know the kind of this element
				(master, slave, report ect...)
			*/
		enum kind {
            Simple = 1,
            NextReport = 2,
            PreviousReport = 4,
            AllReport = 6,
            Master = 8,
            Slave = 16,
            Terminale = 32,
            Thumbnail = 64,
            ConductorDefinition = 128,
            Junction = 256};

		/**
		 * @brief The LinkInfo struct
		 * Stores link data for element connections.
		 * For slave elements, group_index indicates which contact group
		 * of the master this slave is assigned to (-1 = no group assigned).
		 */
		struct LinkInfo {
			QUuid uuid;
			int group_index = -1;  ///< Index into master's slaveContactGroups, -1 = not assigned

			LinkInfo() = default;
			LinkInfo(const QUuid &u, int gi = -1) : uuid(u), group_index(gi) {}
		};

		Element(const ElementsLocation &location,
			QGraphicsItem * = nullptr,
			int *state = nullptr,
			Element::kind link_type = Element::Simple);
		~Element() override;
	private:
		bool definitionGeometryMatches(const QDomElement &definition,
									   bool check_frame = true) const;
		Element(const Element &);

		// attributes
	public:
			/**
				Enable the use of qgraphicsitem_cast
				to safely cast a QGraphicsItem into an Element.
				@return the QGraphicsItem type
			*/
		enum { Type = UserType + 1000 };
		int type() const override { return Type; }

	signals:
		void linkedElementChanged(); //This signal is emitted when the linked elements with this element change
		void elementInfoChange(
				DiagramContext old_info,
				DiagramContext new_info);
			/// This copy of the symbol gave one of its terminals a name or
			/// a drawing of its own, or took it back off -- from the
			/// properties, from an undo or from anywhere else
		void terminalLabelsChanged();
		void textAdded(DynamicElementTextItem *deti);
		void textRemoved(DynamicElementTextItem *deti);
		void textsGroupAdded(ElementTextItemGroup *group);
		void textsGroupAboutToBeRemoved(ElementTextItemGroup *group);
		void textAddedToGroup(
				DynamicElementTextItem *text,
				ElementTextItemGroup *group);
		void textRemovedFromGroup(
				DynamicElementTextItem *text,
				ElementTextItemGroup *group);
		void mirrorChanged();
			/// The table of this PLC master has other cells: its
			/// entries or its layout changed, or a slave got another
			/// entry
		void plcTableChanged();

	public slots:
		void updateConductorTexts();
		void updateTerminalStripTexts();
		void watchConductorText(Conductor *conductor);

	public:
		QList<Terminal *> terminals() const;
		QList<Conductor *> conductors() const;
		QList<QPair<Terminal *,Terminal *>> AlignedFreeTerminals() const;

		void clearPendingLinks() {
			tmp_uuids_link.clear();
			m_group_index_map.clear();
		}

			//METHODS related to information
		DiagramContext elementInformations()const;
			/// This symbol's own copy of its information, whatever the store holds
		DiagramContext ownInformations() const {return m_data.m_informations;}
		virtual void setElementInformations(DiagramContext dc);
			/// Whether this symbol's information is read from and written
			/// to its project's store (default true). Off for a pasted copy
			/// while it is carried under the cursor: it still has the uuid
			/// of the symbol it was copied from, so it keeps to its own
			/// copy (issue #2122).
		void setStoresInformation(bool stores) {m_stores_information = stores;}

		ElementData elementData() const;
		void setElementData (ElementData data);

		/**
		 * @brief kindInformations
		 * @deprecated
		 * use elementData function instead
		 * @return
		 */
		DiagramContext kindInformations() const;
			/// A symbol that only steers the drawing (kind information
			/// drawing_aid="true"): drawn light grey, never printed
		bool isDrawingAid() const;
			/// This symbol's own copy of its kind information, whatever the store holds
		DiagramContext ownKindInformations() const {return m_kind_informations;}
			/// Where this symbol comes from and sits, from its own members,
			/// never from the store
		ElementPlacement ownPlacement() const;
		void storePlacement();
			/// This symbol's texts and text groups as it saves them, in an
			/// <element> made in @p document, from its own items
		QDomElement ownTextsXml(QDomDocument &document) const;
			/// What this symbol saves that no other table holds, in an
			/// <element> made in @p document, from its own members
		QDomElement ownValuesXml(QDomDocument &document) const;
			/// The potential types set on terminals of this placed symbol,
			/// for a project that takes them from where the potential
			/// starts (PotentialTypes::Mode::AtSource): Terminal::stableUuid()
			/// to type name. Saved in the project, never in the definition.
		QHash<QUuid, QString> potentialSources() const {return m_potential_sources;}
		void setPotentialSources(const QHash<QUuid, QString> &sources);
			/// The same, keyed by the uuid as text, for QPropertyUndoCommand
		QVariantMap potentialSourcesMap() const;
		void setPotentialSourcesMap(const QVariantMap &sources);
			/// The names of this placed symbol's terminals and how they
			/// are drawn, Terminal::stableUuid() to label: the values of
			/// this copy only, the definition keeping its own. Saved in
			/// the project, never in the definition
		QHash<QUuid, TerminalLabel> terminalLabels() const {return m_terminal_labels;}
			/// Give the terminal @p terminal, of this placed symbol, the
			/// name and the drawing of @p label
		void setTerminalLabel(const QUuid &terminal, const TerminalLabel &label);
			/// Take back what the definition says about the terminal
			/// @p terminal of this placed symbol
		void removeTerminalLabel(const QUuid &terminal);
		void setMovable(bool movable) override;
		QString layer() const;
		void setLayer(const QString &layer);
		//@kind_information_ is used to store more information
		//about the herited class like contactelement for know
		// kind of contact (simple tempo) or number of contact show by the element.

		autonum::sequentialNumbers sequenceStruct() const
		{return m_autoNum_seq;}
			/// Replace the numbers and tell the project database
		void setSequenceStruct(const autonum::sequentialNumbers &numbers);
		void storeSequence();
		void setUpFormula(bool code_letter = true, QUndoCommand *parent_undo = nullptr);
		void setFormulaSchemeId(const QUuid &id);
		void setPrefix(QString);
		QString getPrefix() const;
		void freezeLabel(bool freeze);
		bool isFreezeLabel() const {return m_freeze_label;}
		void freezeNewAddedElement();
		QString actualLabel() const;
			/**
				Work the label out again and keep it in the copy this
				symbol stores, when the two differ: that copy follows a
				renumbered sheet only when something writes it back.
				@return whether the stored label was out of date
			*/
		bool refreshStoredLabel();
			/**
				What the drawing shows of the label and of the terminal
				number, the terminal labelling of the project being
				read (@sa QETProject::terminalLabelSplit). The label itself
				is never changed by any of them.
			*/
		QString labelForDisplay();
		QString terminalNumberForDisplay();
		QString conductorTextForDisplay();
		QString conductorInfoForDisplay(const QString &info_name);
		bool showsTerminalStripInfo(const QString &info_name) const;
		QString terminalStripInfoForDisplay(const QString &info_name) const;
		void addDisplayValues(DiagramContext &dc);
		QString infoForDisplay(const QString &info_name,
							   const Element *drawn_on = nullptr);
		QString designationForDisplay(const QString &label,
									  const Element *drawn_on = nullptr) const;
		bool hasTerminalNumberText() const;
		bool labelShown() const;
		bool outsideBox() const;
			/**
				The fields which draw the label draw it again: called when
				what they show of the label has changed under them, a
				field for the terminal number added or removed, or the
				terminal labelling setting of the project switched (@sa
				QETProject::terminalLabelSplit).
			*/
		void refreshLabelFields();

		QString name() const override;
		QString englishName() const;
		ElementsLocation location() const;
		/// Result of Element::reloadPicture()
		enum class ReloadPictureResult {
			Reloaded,          ///< drawing replaced by the current definition
			Unavailable,       ///< definition missing or unreadable, old drawing kept
			GeometryChanged    ///< size, hotspot or terminals changed, old drawing kept
		};
		ReloadPictureResult reloadPicture(bool adopt_frame = false);
		bool canUseFootprintDrawing(const ElementsLocation &location) const;
		bool setFootprintDrawing(const ElementsLocation &location);
		bool followMovedOrigin();
		bool followMovedTerminals(const QDomElement &previous);
			/// Whether updating the elements from the collections moves a
			/// placed symbol whose insertion point moved, so that its
			/// terminals stay where they are: off unless set
		static bool updateFollowsMovedOrigin();
		static void setUpdateFollowsMovedOrigin(bool follows);
			/// Whether saving a symbol in the element editor moves the
			/// terminals of the placed ones to where it has them now:
			/// off unless set
		static bool editFollowsMovedTerminals();
		static void setEditFollowsMovedTerminals(bool follows);
		virtual void setHighlighted(bool);
		void showAsJumpTarget();
		bool isShownAsJumpTarget() const { return m_jump_highlight > 0; }
		Element *jumpTarget() const;
		static void jumpTo(Element *target);
		void displayHelpLine(bool b = true);
		QSize size() const;
		QPixmap pixmap();
		QPoint setHotspot(QPoint);
		QPoint hotspot() const;
			/// The area the symbol is drawn on, in its own coordinates
		QRectF drawingRect() const;
		void editProperty() override;
		static bool valideXml(QDomElement &);
		static QUuid savedTerminalUuid(const QList<QDomElement> &records, int index);
		virtual bool fromXml(
				QDomElement &,
				QHash<int,
				Terminal *> &);
		virtual QDomElement toXml(
				QDomDocument &,
				QHash<Terminal *,
				int> &) const;
		QUuid uuid() const;
		int orientation() const;
		bool hasHorizontalMirror() const {return m_horizontal_mirror;}
		bool hasVerticalMirror() const {return m_vertical_mirror;}
		bool isMirrored() const {return m_horizontal_mirror || m_vertical_mirror;}
		void setHorizontalMirror(bool mirror);
		void setVerticalMirror(bool mirror);
		QTransform mirrorTransform() const;
		bool hasUprightSymbolTexts() const;
		QTransform symbolTextsTransform() const;
		void updateSymbolPictures(bool force = false);
		void updateThinWeight();
		bool thinWeightInMm() const {return m_thin_px > 0;}
		qreal thinWeightPx() const {return m_thin_px;}
		qreal isoWeightsPxPerMm() const {return m_iso_px_per_mm;}
		void keepReadable(QGraphicsItem *child) const;

			//METHODS related to texts
		void addDynamicTextItem(DynamicElementTextItem *deti = nullptr);
		void removeDynamicTextItem(DynamicElementTextItem *deti);
		QList<DynamicElementTextItem *> dynamicTextItems() const;
		ElementTextItemGroup *addTextGroup(const QString &name);
		void addTextGroup(ElementTextItemGroup *group);
		void removeTextGroup(ElementTextItemGroup *group);
		ElementTextItemGroup *textGroup(const QString &name) const;
		QList<ElementTextItemGroup *> textGroups() const;
		bool addTextToGroup(
				DynamicElementTextItem *text,
				ElementTextItemGroup *group);
		bool removeTextFromGroup(
				DynamicElementTextItem *text,
				ElementTextItemGroup *group);

			//METHODS related to linked element
		bool isFree() const;
		virtual void linkToElement(Element *) {}
		virtual void unlinkAllElements() {}
		virtual void unlinkElement(Element *) {}
		virtual void initLink(QETProject *);
			/// The links this symbol was read with (its file's links_uuids),
			/// until it is linked: the project database writes its link rows
			/// from them while it holds none for it (opening)
		QList<std::pair<QUuid, int>> savedLinkList() const;
		void dropSavedLinks() {tmp_uuids_link.clear();}
		void restoreLinkOrder(const QList<QUuid> &order);
			/**
				Resolve tmp_uuids_link against a caller-supplied candidate
				list instead of a project-wide search (bugtracker #607).
				Used right after an XML round-trip (paste, folio
				duplication) and before the pasted/duplicated elements'
				uuids are renewed: at that moment a copy's tmp_uuids_link
				still holds its source's original partner uuid, which
				still matches the not-yet-renewed uuid of that partner's
				own copy if it was carried along in the same batch.
				Resolving only within @p candidates -- not the whole
				project -- is what stops a linked pair pasted together
				from matching an original element left elsewhere that
				happens to still carry that same soon-to-be-replaced
				uuid. If only one half of a linked group is in
				@p candidates, its entry finds no match and is dropped,
				same as initLink(QETProject *) leaving an unresolvable
				link unlinked.
			*/
		void initLink(const QList<Element *> &candidates);
		QList<Element *> linkedElements () const;
			/**
				@brief Element::allLinkedElements
				@return every partner this element keeps, the ones whose
				folio left the project included, in the order it saves
				them in.

				linkedElements() is the list to show and to count, and it
				leaves those away (standsInProject()). This one is the
				list itself: undo() has to put back what was really
				there, and the link commands act on it.
			*/
		QList<Element *> allLinkedElements () const;
			/// linkedElements() with a master's pair cross-references (@sa
			/// pairOf()): the partners its links are saved with, each with
			/// the contact group it stands in.
		QList<Element *> savedLinkPartners () const;
			/**
				Whether this element still stands on a folio of its own
				project.

				A folio taken out of the project is detached rather than
				destroyed -- undo() puts it back -- so its elements keep
				their links while they are away. Those links may not be
				counted or shown by the elements that stay: a master
				which goes on counting a contact whose folio is gone is
				full, takes no new one, and lists a partner nobody can
				see any more.
			*/
		bool standsInProject() const;

		int groupIndexForElement(Element *elmt) const;
		void setGroupIndexForElement(Element *elmt, int index);
			/**
				@brief Element::linkedSlaveForIo
				@param io_idx index of a PLC contact group of this master
				@return the slave drawn in that contact group, or nullptr
				when no linked slave stands in it any more. Both drawings
				of the PLC table (Element::drawPlcTable and
				CrossRefItem::drawAsPlcTable) ask here, so the contact
				they show and the contact they let click on are the same.
			*/
		Element *linkedSlaveForIo(int io_idx) const;
			/// Where this PLC master stands, by the project's "plc"
			/// cross reference formula: what %{plc_crossref} of a slave
			/// linked to it shows. Empty when it stands on no folio.
		QString plcCrossRefText(const Diagram *seen_from = nullptr) const;
		void applyContactGroupLabels(Element *slave, int index) const;

		/**
		 * @brief linkType
		 * use elementData function instead
		 * @return
		 */
		virtual kind linkType() const {return m_link_type;} // return the linkable type
			/// A corner only turns a wire: QElectroTech's own corner
			/// symbol, or any symbol whose definition says so with the
			/// kind information "corner" set to "true"
		bool isCorner() const {return m_corner;}
			/// A T-junction drawn as its lines and a dot where they meet,
			/// instead of its own drawing
		bool isShownAsDot() const {return m_shown_as_dot;}
		void setShownAsDot(bool dot);
			/// How much bigger or smaller than its definition this
			/// symbol is drawn on the folio, about its hotspot; 1 as
			/// always. Only for a symbol without terminals (canBeScaled()):
			/// any other stays at 1
		qreal symbolScale() const {return scale();}
		void setSymbolScale(qreal factor);
		bool canBeScaled() const;
		static constexpr qreal min_symbol_scale = 0.05;
		static constexpr qreal max_symbol_scale = 20;
		std::optional<QPointF> dotPoint() const;
			/// A folio report linked to every report of the other kind
			/// it is given, not only to one (a star: one +24V going out
			/// to many sheets). Only a report uses it; kept with the project.
		bool isReportStar() const {return m_report_star;}
		virtual void setReportStar(bool star);
			/// A pair cross-reference (EPLAN's "Paarquerverweis"): this
			/// contact only shows the contact @p pairOf() is, wired on
			/// another folio. Linked to the same master, it is left out of
			/// the master's linkedElements() -- its contact mirror, counts
			/// and lists -- and the two point at each other
			/// (@sa PairRepresentation). Null for any other element.
		QUuid pairOf() const {return m_pair_of;}
		bool isPairRepresentation() const {return !m_pair_of.isNull();}
		void setPairOf(const QUuid &real);
		QString pairOfText() const {return m_pair_of.isNull() ? QString() : m_pair_of.toString();}
		void setPairOfText(const QString &real) {setPairOf(QUuid(real));}
		/**
			@brief Element::takesConductorColor
			Whether this symbol draws the colours of its own definition in
			the colour of the conductors connected to it, as its definition
			says with the kind information "takes_conductor_color". A
			symbol whose definition does not say so is drawn as it always
			was.
		*/
		bool takesConductorColor() const {return m_takes_conductor_color;}
		/**
			@brief Element::conductorColor
			@return the colour the conductors connected to this symbol are
			drawn in, when they all share it and the symbol takes it
			(takesConductorColor()). Invalid otherwise, so the symbol is
			drawn as its definition draws it: nothing connected yet, or
			conductors of two different colours.
		*/
		QColor conductorColor() const;
		/**
			@brief Element::updateConductorPicture
			Take the drawing of the symbol again when the colour of its
			conductors changed: the drawing is a QPicture baked with the
			colour it was taken in. Does nothing while the drawing already
			shows that colour.
		*/
		void updateConductorPicture();
		/**
		 * @brief takesSchemeNumber
		 * Whether this element is given a number by an element numbering
		 * scheme (@sa ElementData::takesSchemeNumber): a slave, a report or
		 * a conductor definition is not numbered.
		 * @return true when the element numbering schemes apply to it
		 */
		bool takesSchemeNumber() const;
		/**
		 * @brief linkTypeToString
		 * use elementData function instead
		 * @return
		 */
		QString linkTypeToString() const;

		void newUuid() {setUuid(QUuid::createUuid());} 	//create new uuid for this element
		void setUuid(const QUuid &uuid);

	protected:
		void drawAxes(QPainter *, const QStyleOptionGraphicsItem *);
		void setSize(int, int);

	private:
		void drawHighlight(
				QPainter *,
				const QStyleOptionGraphicsItem *);
		bool buildFromXml(const QDomElement &, int * = nullptr);
		bool parseElement(const QDomElement &dom);
		bool parseInput(const QDomElement &dom_element);
		DynamicElementTextItem *parseDynamicText(
				const QDomElement &dom_element);
		Terminal *parseTerminal(const QDomElement &dom_element);
		void matchMovedTerminals(const QList<QDomElement> &records,
								 const QSet<int> &matched_records,
								 const QSet<Terminal *> &matched_terminals,
								 QHash<int, Terminal *> &id_adr);

	public:
		Terminal *terminalFromOldPlace(const QUuid &old_place_uuid) const;
		bool terminalWasMoved(const Terminal *terminal) const;

	private:
			/// How far, in x and y, a terminal may have moved from where
			/// a project saved it and still be recognised
		static constexpr qreal moved_terminal_reach = 5.0;
			/// Terminals paired with a saved one that was elsewhere,
			/// and the uuid derived from that old place
		QHash<QUuid, Terminal *> m_old_place_terminals;
		QSet<Terminal *> m_moved_terminals;

		//Reimplemented from QGraphicsItem
	public:
		void paint(
				QPainter *,
				const QStyleOptionGraphicsItem *,
				QWidget *) override;
		QRectF boundingRect() const override;
		bool contains(const QPointF &point) const override;
		bool collidesWithPath(
				const QPainterPath &path,
				Qt::ItemSelectionMode mode = Qt::IntersectsItemShape) const override;
		qreal distanceToDrawing(const QPointF &point, qreal reach) const;
		bool leftToNearerSymbol(const QPointF &point) const;
		bool leftToNearerSymbol(const QPainterPath &path) const;
	protected:
		void mouseMoveEvent(QGraphicsSceneMouseEvent *event) override;
		void mouseReleaseEvent(
				QGraphicsSceneMouseEvent *event) override;
		void mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event) override;
		void hoverEnterEvent(QGraphicsSceneHoverEvent *) override;
		void hoverLeaveEvent(QGraphicsSceneHoverEvent *) override;
		QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

	protected:
			//ATTRIBUTES related to linked element
		QList <Element *> connected_elements;
		QList <LinkInfo>  tmp_uuids_link;
		bool m_corner = false;
		QHash <Element *, int> m_group_index_map;  ///< Maps linked elements to their group index (for slave->master links)
		QUuid             m_uuid;
		kind              m_link_type = Element::Simple;

			//ATTRIBUTES related to informations
		DiagramContext m_kind_informations;
		autonum::sequentialNumbers m_autoNum_seq;
		bool m_freeze_label = false;
		bool m_shown_as_dot = false;
		bool m_report_star = false;
		QUuid m_pair_of;
		/// From the kind information "takes_conductor_color", see
		/// takesConductorColor()
		bool m_takes_conductor_color = false;
		/// The colour m_picture, m_low_zoom_picture and the readable
		/// pair were taken in, see conductorColor()
		QColor m_conductor_picture_color;
		void drawAsDot(QPainter *painter, const QPointF &meet) const;
		QHash<QUuid, QString> m_potential_sources;
			/// The names of the terminals and how they are drawn, as
			/// this placed symbol gives them (@see terminalLabels())
		QHash<QUuid, TerminalLabel> m_terminal_labels;
		QString m_F_str;

	ElementsLocation m_location;
	QList <Terminal *> m_terminals;
		/// The thin line weight of the symbol in px, 0.18 mm because the
		/// folio belongs to a project drawn to scale; 0 as always
	qreal m_thin_px = 0;
		/// The px per mm the other weights of the symbol are drawn at
		/// (0.25, 0.5 and 1.0 mm) when the project asks for it; 0 as always
	qreal m_iso_px_per_mm = 0;
	QPicture m_picture;
	QPicture m_low_zoom_picture;
		/// The drawing with its texts kept readable, when the symbol's
		/// mirror or turn would not leave them so (m_readable_transform)
	QPicture m_readable_picture;
	QPicture m_readable_low_zoom_picture;
	QTransform m_readable_transform;
		/// What the drawings cover beyond the symbol's frame, if
		/// anything: see boundingRect()
	QRectF m_drawn_rect;
	void updateDrawnRect();
	ElementData m_data;
	QList<QPointF> m_plc_table_positions;  // Positions of plc_table parts in the element definition

	void drawPlcTable(QPainter *painter) const;
	void setMirror(bool horizontal, bool vertical);
	void applyMirrorTransform();
	void keepChildrenReadable() const;

	public:
		/// Positions where the PLC IO table is drawn (from the .elmt file).
		QList<QPointF> plcTablePositions() const { return m_plc_table_positions; }

	private:
		QString designationOf(const QString &label,
							  const Element *drawn_on = nullptr) const;
		void storeInformation();
		projectDataBase *placedStore() const;
			/// @p informations with the label worked out from its formula
			/// again, the way the drawing shows it (@sa actualLabel())
		DiagramContext withActualLabel(DiagramContext informations) const;
		void appendTextsXml(QDomDocument &document, QDomElement &element) const;
		void appendDataXml(QDomDocument &document, QDomElement &element) const;
		void appendTerminalLabelsXml(QDomDocument &document, QDomElement &element) const;
			/// Tell the project's database that @p terminal reads the
			/// name it has now (@see setTerminalLabel())
		void storeTerminalName(const Terminal *terminal) const;
		void scheduleTextsStore();
		void connectTextStore(DynamicElementTextItem *deti);
		void connectTextStore(ElementTextItemGroup *group);
			/// Set while the texts are being written: taking a group's
			/// texts out to write them moves them, which is no change
		mutable bool m_writing_texts = false;
			/// @see setStoresInformation()
		bool m_stores_information = true;
		bool m_must_highlight = false;
		int m_jump_highlight = 0;  ///< pending jump-target highlights, see showAsJumpTarget()
		bool m_jump_cursor = false;
		QSize   dimensions;
		QPoint  hotspot_coord;
		bool m_mouse_over = false;
		bool m_horizontal_mirror = false;
		bool m_vertical_mirror = false;
		QString m_prefix;
		QList <DynamicElementTextItem *> m_dynamic_text_list;
		QList <ElementTextItemGroup *> m_texts_group;

};

bool comparPos(const Element * elmt1, const Element * elmt2);

inline bool Element::isFree() const
{
	return linkedElements().isEmpty();
}

/**
	Indicate the current orientation of this element
	O = 0°
	1 = 90°
	2 = 180°
	3 = 270°
	@return the current orientation of this element
*/
inline int Element::orientation() const
{
	return(QET::correctAngle(rotation())/90);
}

/**
	@brief Element::uuid
	@return the uuid of this element
*/
inline QUuid Element::uuid() const
{return m_uuid;}

/**
	@brief Element::linkedElements
	@return the list of linked elements, sorted by position. A sorted copy:
	the element's own list keeps the order it is saved in.

	Only the partners which still stand on a folio of their own project
	are in it -- see standsInProject(). The element's own list keeps the
	ones which are away, so undo() finds them again; they are simply not
	counted, listed or written out until their folio comes back.
*/
inline QList <Element *> Element::linkedElements() const
{
	QList <Element *> sorted;
	sorted.reserve(connected_elements.size());
	for (Element *elmt : connected_elements)
		if (elmt && elmt->standsInProject()
				&& !(m_link_type == Master && !elmt->m_pair_of.isNull()))
			sorted << elmt;
	std::sort(sorted.begin(), sorted.end(), comparPos);
	return sorted;
}

inline QList <Element *> Element::savedLinkPartners() const
{
	QList <Element *> sorted;
	sorted.reserve(connected_elements.size());
	for (Element *elmt : connected_elements)
		if (elmt && elmt->standsInProject())
			sorted << elmt;
	std::sort(sorted.begin(), sorted.end(), comparPos);
	return sorted;
}

/**
	@brief Element::allLinkedElements
	@return every partner this element keeps, sorted by position like
	linkedElements() returns them, the partners whose folio left the
	project included.
*/
inline QList <Element *> Element::allLinkedElements () const
{
	QList <Element *> all = connected_elements;
	std::sort(all.begin(), all.end(), comparPos);
	return all;
}

#endif
