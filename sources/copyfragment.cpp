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
#include "copyfragment.h"

#include "cable/addcablecommand.h"
#include "cable/editcablecommand.h"
#include "diagram.h"
#include "diagramcontent.h"
#include "qetproject.h"

#include <QCoreApplication>
#include <QDomElement>

#include <utility>

/**
	@brief CopyFragment::read
	Build what @p fragment holds on @p diagram at @p position: the items
	into @p content, and the cable lines and bridge lines it carries.
	@param diagram the folio which is about to hold the fragment
	@param fragment the &lt;diagram&gt; element of the copy
	@param position where the top left of the copy is put, or a null
	point to leave it where it was saved
	@param content filled with the items read
	@return the lines the fragment carried, still to be put down
*/
CopyFragment::Lines CopyFragment::read(Diagram *diagram, QDomElement fragment,
									   const QPointF &position,
									   DiagramContent &content,
									   QHash<QUuid, Cable *> *shared_cables)
{
	Lines lines;
	if (!diagram) return lines;

		//Before the copies take the uuids of the originals
	if (diagram->project())
		diagram->project()->buildFoliosCopiedIn(fragment);

		//A copy answers to the symbols it was made of for as long as it
		//is being read and put down, so no end of a bridge follows them
		//onto the copy. The guard lives in the lines themselves, so it
		//lasts exactly as long as the placement does -- through the
		//caller's own work between the read and the push, and through
		//the push itself, the way DiagramView::duplicateBy() holds one.
	lines.reading = std::make_shared<BridgeManager::ReadingGuard>();

	diagram->fromXml(fragment, position, false, &content,
					 &lines.cables, &lines.bridges, shared_cables);
	return lines;
}

/**
	@brief CopyFragment::putDown
	Give every colour label of @p lines the wire it stands on and every
	bridge line the terminals it crosses, and build the commands which
	put those lines on the undo stack.
	@param diagram the folio the lines are on
	@param lines what read() built, emptied of what it holds
	@param content the items which came with the fragment
	@return the commands to push together with the paste command
*/
QList<QUndoCommand *> CopyFragment::putDown(Diagram *diagram, Lines &lines,
											const DiagramContent &content)
{
	QList<QUndoCommand *> commands;
	if (!diagram) return commands;

	lines.wired = CableCopy::wire(
				diagram, lines.cables,
				content.conductors(DiagramContent::AnyConductor));
	lines.cables.clear();

	for (const CableCopy::Wired &line : std::as_const(lines.wired))
	{
		if (!line.part) continue;
		auto *added = new AddCableCommand(line.part->cable(), line.part.data(),
										  diagram, CableCopy::ownsCable(line),
										  line.taken);
		added->setText(QCoreApplication::translate("CableCopy", "Paste a cable"));
		commands << added;
	}

		//A bridge the rules refuse is taken back whole by land(), so the
		//list holds nothing of it afterwards -- and nothing of the ones
		//which landed either, since they went into their commands
	for (Bridge *bridge : std::as_const(lines.bridges))
	{
		for (QUndoCommand *added : BridgeCopy::land(diagram, bridge)) {
			added->setText(QCoreApplication::translate("BridgeCopy", "Paste a bridge"));
			commands << added;
		}
	}
	lines.bridges.clear();

	return commands;
}

/**
	@brief CopyFragment::settle
	Point the cores putDown() wired at the wires they were given, again:
	the first run of the undo stack may have renewed the identity of a
	pasted conductor, and a cable binds a wire by its identity.
	@param lines what putDown() wired
*/
void CopyFragment::settle(const Lines &lines)
{
	CableCopy::repoint(lines.wired);
}

/**
	@brief CopyFragment::push
	Put @p lines down and take the whole of it as one single step of the
	folio's undo stack, then settle it.
	@param diagram the folio the fragment is put down on
	@param lines what read() built
	@param content the items which came with the fragment
	@param first the caller's own step for those items, may be null
*/
void CopyFragment::push(Diagram *diagram, Lines &lines,
						const DiagramContent &content, QUndoCommand *first)
{
	if (!diagram) {
		delete first;
		discard(diagram, lines);
		return;
	}

	const QList<QUndoCommand *> line_commands = putDown(diagram, lines, content);

	QList<QUndoCommand *> steps;
	if (first) steps << first;
	steps += line_commands;
	if (steps.size() == 1) {
		diagram->undoStack().push(steps.first());
	} else if (!steps.isEmpty()) {
		const QString text = first && !first->text().isEmpty()
				? first->text()
				: QCoreApplication::translate("CableCopy", "Paste a cable");
		diagram->undoStack().push(new BatchCommand(steps, text));
	}
	settle(lines);
}

/**
	@brief CopyFragment::commit
	Put @p lines down and run their commands without putting them on the
	undo stack, for a copy which has no step of its own.
	@param diagram the folio the fragment is put down on
	@param lines what read() built
	@param content the items which came with the fragment
*/
void CopyFragment::commit(Diagram *diagram, Lines &lines,
						  const DiagramContent &content)
{
	const QList<QUndoCommand *> line_commands = putDown(diagram, lines, content);
	for (QUndoCommand *command : line_commands) {
		command->redo();
		delete command;
	}
	settle(lines);
}

/**
	@brief CopyFragment::discard
	Take everything @p lines still holds back off the folio, for a
	placement which was called off before putDown().
	@param diagram the folio it was built on
	@param lines what read() built
*/
void CopyFragment::discard(Diagram *diagram, Lines &lines)
{
	const QList<CablePart *> cables = lines.cables;
	lines.cables.clear();
	for (CablePart *part : cables)
		CableCopy::discard(diagram, part);

	const QList<Bridge *> bridges = lines.bridges;
	lines.bridges.clear();
	for (Bridge *bridge : bridges)
		BridgeCopy::discard(diagram, bridge);
}
