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
#ifndef DELETEQGRAPHICSITEMCOMMAND_H
#define DELETEQGRAPHICSITEMCOMMAND_H

#include "../devicebyid.h"
#include <diagramcontent.h>
#include <TerminalStrip/physicalterminal.h>

#include <QHash>
#include <QUndoCommand>

class Diagram;
class ElementTextItemGroup;
class Terminal;
class QetGraphicsTableItem;
class TerminalStrip;
class TerminalStripBridge;
class RealTerminal;

class DeleteQGraphicsItemCommand : public QUndoCommand
{
	public:
		DeleteQGraphicsItemCommand(Diagram *diagram, const DiagramContent &content, QUndoCommand * parent = nullptr);
		~DeleteQGraphicsItemCommand() override;
		static bool hasNonDeletableTerminal(const DiagramContent &content);
		static bool hasMultiLevelTerminal(const DiagramContent &content);

	private:
		DeleteQGraphicsItemCommand(const DeleteQGraphicsItemCommand &);
		void setPotentialsOfRemovedElements();
		Terminal *terminalInSamePotential(Terminal *terminal, Conductor *conductor_to_exclude);

	public:
		void undo() override;
		void redo() override;

		// attributes
	private:
			/// A terminal symbol's place in its terminal block, kept to
			/// put the terminal back there on undo. A block of one level
			/// goes with it; a level of a bigger block leaves and the
			/// block stays
		struct LeftTerminal {
			QPointer<TerminalStrip> strip;
			QSharedPointer<PhysicalTerminal> physical;
			int position{0};
				///Every level the block had, and the one the deletion
				///takes -- the level numbering of a multi-level terminal
				///is its position in this list
			QVector<QSharedPointer<RealTerminal>> levels;
			QSharedPointer<RealTerminal> leaving;
				///The further drawings joined to the levels of the block
				///(issue #2136)
			QVector<PhysicalTerminal::JoinedDrawing> joined;
				///Set by the redo: the block left the strip with its
				///last level
			bool left_strip{false};
		};
			/// A bridge the deleted terminals leave: every member it
			/// had, to put back on undo, the ones the deletion takes
			/// with it, and whether the bridge left the strip with too
			/// few terminals to be a bridge any more
		struct LeftBridge {
			QPointer<TerminalStrip> strip;
			QSharedPointer<TerminalStripBridge> bridge;
			QVector<QSharedPointer<RealTerminal>> terminals;
			QVector<QSharedPointer<RealTerminal>> leaving;
			bool dissolved{false};
		};
		QList<LeftTerminal> m_left_terminals;
		QList<LeftBridge> m_left_bridges;
		DiagramContent m_removed_contents;
		Diagram *m_diagram;
		QHash <Element *, QList<Element *> > m_link_hash; /// keep linked element for each removed element linked to other element.
			/// The contacts a deleted device leaves waiting for it: the own
			/// label they had, and the ID they wait for
		QHash <Element *, QPair<DeviceById::KeptId, DeviceById::KeptId>> m_left_waiting;
		QHash <DynamicElementTextItem *, Element *> m_elmt_text_hash; /// Keep the parent element of each deleted dynamic element text item
		QHash <DynamicElementTextItem *, ElementTextItemGroup *> m_grp_texts_hash; ///Keep the parent group of each deleted element text item
		QList <std::pair<Terminal *, Terminal *>> m_connected_terminals;
			/// The folio of each removed table. A Diagram, not a QGraphicsScene:
			/// addItem() and removeItem() are not virtual there, and only
			/// Diagram's keep the project database up to date
		QHash <QetGraphicsTableItem *, QPointer<Diagram>> m_table_scene_hash;
		bool m_remove_linked_table = false;
};

#endif // DELETEQGRAPHICSITEMCOMMAND_H
