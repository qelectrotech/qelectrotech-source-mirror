/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech. If not, see <http://www.gnu.org/licenses/>.
*/
#ifndef COPYFRAGMENT_H
#define COPYFRAGMENT_H

#include "bridge/bridgecopy.h"
#include "bridge/bridgemanager.h"
#include "cable/cablecopy.h"
#include "cable/cablepart.h"

#include <QList>
#include <QPointF>

#include <memory>

class Diagram;
class DiagramContent;
class QDomElement;
class QUndoCommand;

/**
	@brief Putting a copy fragment down on a folio.

	A copy is made of a folio's own XML plus the two blocks which hold
	what a folio's items are not: the cable lines, which the cable owns
	(CableCopy), and the bridge lines, whose bridge belongs to the
	project (BridgeCopy). Diagram::fromXml() builds them only when its
	caller asks to be handed them, and what they become afterwards --
	which wire each colour label takes, which terminals each line
	crosses, the commands which put them on the undo stack -- is the
	same at every place a fragment is put down: a template placed on a
	folio, a folio duplicated, a plant copied, a script pasting. This
	holds that once, so none of them can leave a part of it out and
	come out with a copy which has lost its cable.

	Read what a fragment holds with read(), hand the lines the place
	they ended up at with putDown(), push the commands it returns
	together with your own paste command, then settle(). A placement
	which is called off before any of that takes everything back with
	discard().
*/
namespace CopyFragment
{
	/**
		@brief What a fragment's cable and bridge lines became.

		Held by whoever put the fragment down for as long as the
		placement lasts, from the read to the commands being on the
		undo stack.
	*/
	struct Lines
	{
			///The cable lines built, not yet given the wires they
			///stand on; empty once putDown() has run
		QList<CablePart *> cables;
			///The bridge lines built, not yet landed; empty once
			///putDown() has run, whether they landed or were refused
		QList<Bridge *> bridges;
			///The colour labels of each line and the wires they were
			///given, filled by putDown()
		QList<CableCopy::Wired> wired;
			///Held from the read until the commands are on the undo
			///stack: a copy still answers to the symbols it was made
			///of until then, so no end of a bridge may follow them
			///(BridgeManager::ReadingGuard)
		std::shared_ptr<BridgeManager::ReadingGuard> reading;
	};

	/**
		Build what @p fragment holds on @p diagram at @p position: the
		items into @p content, and the cable lines and bridge lines it
		carries, moved into place with the rest. Nothing is asked and no
		wire is taken yet: that needs the place the lines have really
		been put at, which only the caller knows.
		@param diagram the folio which is about to hold the fragment
		@param fragment the &lt;diagram&gt; element of the copy, by value
		because QDomDocument::documentElement() hands out a handle and
		Diagram::fromXml() wants a reference it may adjust
		@param position where the top left of the copy is put, or a null
		point to leave it where it was saved
		@param content filled with the items read
		@param shared_cables the cables the sections came from, shared
		by a caller reading several fragments as one copy: then a cable
		running over two of them stays one cable in the copy
		@return the lines the fragment carried, still to be put down
	*/
	Lines read(Diagram *diagram, QDomElement fragment,
			   const QPointF &position, DiagramContent &content,
			   QHash<QUuid, Cable *> *shared_cables = nullptr);

	/**
		Give every colour label of @p lines the wire it stands on and
		every bridge line the terminals it crosses, and build the
		commands which put those lines on the undo stack. What the rules
		of a bridge refuse leaves that line out of the commands, taken
		back off the folio whole.
		@param diagram the folio the lines are on
		@param lines what read() built; emptied of what it holds, since
		nothing of it is left to take back
		@param content the items which came with the fragment, whose
		wires the colour labels are matched against
		@return the commands to push together with your own paste
		command, then to settle()
	*/
	QList<QUndoCommand *> putDown(Diagram *diagram, Lines &lines,
								  const DiagramContent &content);

	/**
		Call once the commands are on the undo stack: its first run may
		have renewed the identity of the pasted wires (PasteDiagramCommand),
		and a cable binds a wire by its identity, so the cores are
		pointed at them again and the cable fields written out once more.
		Nothing is asked and nothing moves here.
		@param lines what putDown() wired
	*/
	void settle(const Lines &lines);

	/**
		Put @p lines down and take the whole of it -- the items in
		@p first, the lines with them -- as one single step of the
		folio's undo stack, then settle them: one Ctrl+Z takes all of it
		back in one go.
		@param diagram the folio the fragment is put down on
		@param lines what read() built
		@param content the items which came with the fragment
		@param first the caller's own step for those items, may be null
		when the fragment brought lines but no items of its own
	*/
	void push(Diagram *diagram, Lines &lines, const DiagramContent &content,
			  QUndoCommand *first);

	/**
		///Put @p lines down and run their commands without putting
		///them on the undo stack, for a copy which has no step of its
		///own -- a folio duplicated from the project tree is not
		///undoable, and its lines still have to be held by the project
		///and its cables numbered by the rule like any other. The
		///commands are run once and thrown away, the way the numbering
		///of such a copy already is
		///(ElementAutoNumSchemeCommand::numberPasted()).
		@param diagram the folio the fragment is put down on
		@param lines what read() built
		@param content the items which came with the fragment
	*/
	void commit(Diagram *diagram, Lines &lines, const DiagramContent &content);

	/**
		Take everything @p lines still holds back off the folio, for a
		placement which was called off before putDown(): nothing was
		written for it, so there is no step to take it away. Does
		nothing once putDown() has run.
		@param diagram the folio it was built on
		@param lines what read() built
	*/
	void discard(Diagram *diagram, Lines &lines);
}

#endif // COPYFRAGMENT_H
