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
#ifndef DIAGRAMEVENTADDPASTE_H
#define DIAGRAMEVENTADDPASTE_H

#include "diagrameventinterface.h"
#include <diagramcontent.h>
#include <autoNum/elementautonumschemecommand.h>
#include <bridge/bridgemanager.h>

#include <QHash>
#include <QPointer>
#include <QSet>
#include <QUuid>

#include <optional>

class Bridge;
class CablePart;
class QGraphicsLineItem;
class QStatusBar;

/**
	@brief The DiagramEventAddPaste class
	Paste the clipboard as a placement you can still move.

	The pasted items are added straight away and follow the cursor until a
	left click drops them; Escape or a right click takes them away again.
	This is the same interaction as placing a new element, so a paste behaves
	like every other "put something on the folio" action.

	The items are the real ones from the start, not a preview: Diagram::fromXml
	creates them, this class moves them, and PasteDiagramCommand is pushed only
	once they are dropped. That keeps one copy of the paste logic rather than
	two, and means a cancelled paste leaves nothing on the undo stack.
*/
class DiagramEventAddPaste : public DiagramEventInterface
{
		Q_OBJECT

	public:
			///Items with a position of their own. Conductors are left out
			///deliberately: they are drawn from their terminals, so they
			///follow when the elements they attach to move.
		static const int MovableItems =
				DiagramContent::Elements
				| DiagramContent::TextFields
				| DiagramContent::Images
				| DiagramContent::Shapes
				| DiagramContent::Tables
				| DiagramContent::TerminalStrip;

			///Where the group starts, relative to what was copied.
		enum PastePlacement {
				///Move the group so its top left lands at \a start_pos
				///(normally the cursor): Ctrl+V, the copy appears under
				///the pointer and follows it.
			UnderCursor,
				///Leave the group at its original XML position and warp
				///the OS cursor to the group's origin so the baseline
				///matches what is on screen: Ctrl+Shift+V, "paste at the
				///origin point".
			AtOrigin,
				///Leave the group at its original XML position and move it
				///by the cursor's step from \a start_pos: a copy dragged
				///off the original with Ctrl held.
			InPlace
		};

		DiagramEventAddPaste(Diagram *diagram, const QPointF &start_pos,
				     PastePlacement placement = UnderCursor,
				     const QString &fragment = QString(),
				     bool moves_pointer = true);
		~DiagramEventAddPaste() override;

		void mouseMoveEvent    (QGraphicsSceneMouseEvent *event) override;
		void mousePressEvent   (QGraphicsSceneMouseEvent *event) override;
		void mouseReleaseEvent (QGraphicsSceneMouseEvent *event) override;
		void keyPressEvent     (QKeyEvent *event) override;
		bool handlesShortcutOverride(QKeyEvent *event) const override;
		void init() override;
		bool setAside() override;
		void putBack() override;

			///@return true if the clipboard holds something this can paste.
		static bool clipboardHasDiagram();
			///Settings > General: a symbol dragged with Ctrl held leaves a
			///copy of the selection to put down, instead of toggling it;
			///off by default
		static bool ctrlDragCopies();
		static void setCtrlDragCopies(bool copies);
			///Settings > General: Duplicate (Ctrl+D) hangs the copy on the
			///mouse until a click, instead of stamping it at the
			///configured spacing; off by default
		static bool duplicateFollowsMouse();
		static void setDuplicateFollowsMouse(bool follows);
			///What is carried and how, to carry it on to another folio.
			///A copy dragged off its original (InPlace) stays on its folio
		QString fragment() const {return m_fragment;}
		PastePlacement placement() const {return m_placement;}
		bool xIsLocked() const {return m_lock_x;}
		bool yIsLocked() const {return m_lock_y;}
		void setLocks(bool x, bool y);

	private:
		void moveTo(const QPointF &scene_pos);
		void updateEffectivePosition();
		void updateHelpLines();
		void removeHelpLines();
		bool matchesShortcut(const QKeyEvent *event, const QString &action_id) const;
		void commit();
		void cancel();
		void showHint();
		void removeItems();

	DiagramContent m_content;
		///What is carried, as Diagram::toXml() writes it
	QString m_fragment;
		///The paste moves what was cut, see CutPaste::isMove()
	bool m_move = false;
		///The cut it moves, to see on dropping that it still waits
	QUuid m_cut;
		///The cable lines the same fragment carried, if any. They are
		///not part of a DiagramContent -- the cable owns them -- so
		///they travel beside it: moved with the rest of the paste,
		///wired where it lands, and taken away whole if it never lands.
	QList<CablePart *> m_cables;
		///The bridge lines the same fragment carried, if any. The
		///bridge owns them and the project holds the bridge, so they
		///travel beside the content as well: moved with the rest of
		///the paste, landed where it is put down, and taken away whole
		///if it never lands.
	QList<Bridge *> m_bridges;
		///The cable and bridge lines among them, as plain items. Their setPos() is
		///a translation rather than a move: CablePart works in scene
		///coordinates and keeps itself at the origin, folding whatever
		///it is handed into its own geometry and into the colour labels
		///it carries (CablePart::itemChange, BridgePart::itemChange). Everything else in
		///m_relative_pos is given a place to stand; these are given a
		///step to take.
	QSet<QGraphicsItem *> m_step_items;
		///The step already handed to those lines. They take the
		///difference to the new one, because for them a setPos() is an
		///addition: handing them the baseline-relative position on every
		///mouse move would add it again each time and let the line run
		///away from the rest of the paste.
	QPointF m_step_delta;
		/// The numberings the pasted copy carries
	QList<ElementAutoNumSchemeCommand::Scheme> m_copied_schemes;
		///The information of each pasted symbol as it was copied, while
		///its label is shown erased (issue #2122): handed back to it just
		///before PasteDiagramCommand erases it for good, which needs the
		///formula to find the numbering the copy follows.
	QList<QPair<QPointer<Element>, DiagramContext>> m_copied_information;
		///Each movable item's position relative to the group's top left,
		///taken once so repeated moves cannot accumulate rounding drift.
	QHash<QGraphicsItem *, QPointF> m_relative_pos;
		///What setAside() took off the folio, in stacking order, and
		///whether it was selected
	QList<QPair<QGraphicsItem *, bool>> m_aside;
		///Where this paste starts: UnderCursor moves the group to
		///start_pos, AtOrigin leaves it at its original XML position.
	PastePlacement m_placement{UnderCursor};
		///Where the group's grid-snapped top left sits when the paste
		///started, in scene coordinates -- under the cursor for
		///UnderCursor, the copy's own origin for AtOrigin.
	QPointF m_group_origin;
		///Cursor position (scene coords) the delta-based movement in
		///moveTo() measures from. Equal to m_group_origin: either the
		///group was put there (UnderCursor) or the cursor was warped
		///there (AtOrigin).
	QPointF m_initial_cursor;
		///Whether m_initial_cursor holds a usable baseline. A flag rather
		///than testing m_initial_cursor.isNull(), which cannot tell "not
		///set yet" from a baseline that is legitimately scene (0,0).
	bool m_baseline_captured{false};
		///Whether the X or Y movement axis is currently locked.
	bool m_lock_x{false};
	bool m_lock_y{false};
		///The latest cursor position received from mouseMoveEvent.
	QPointF m_current_pos;
		///The original source folio position (grid-snapped top-left) of the copied items.
	QPointF m_original_pos;
		///Guide lines indicating remaining movement axes during paste placement.
	QGraphicsLineItem *m_help_line_x{nullptr};
	QGraphicsLineItem *m_help_line_y{nullptr};
	QPointer<QStatusBar> m_status_bar;
		///Taken once there is a copy to place, and held until this
		///placement is over: a copy answers to the symbol it was made
		///of until the undo step gives it an identity of its own, so
		///no end of a bridge may follow it while it is carried about.
		///Empty when there was nothing to place -- a tool left
		///standing on the folio must not stop every symbol from
		///taking its ends along (BridgeManager::ReadingGuard)
	std::optional<BridgeManager::ReadingGuard> m_reading;
	bool m_finished{false};
};

#endif // DIAGRAMEVENTADDPASTE_H
