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
#include "bridgecopy.h"

#include "addbridgecommand.h"
#include "bridge.h"
#include "bridgecreatedialog.h"
#include "bridgepart.h"
#include "bridgemanager.h"
#include <diagram.h>
#include <qetproject.h>

#include <QDomDocument>
#include <QColor>

namespace {
	const QString block_name = QStringLiteral("bridge_copies");
	const QString unit_tag = QStringLiteral("bridge");
	const QString line_tag = QStringLiteral("line");

	/**
		@brief collectLines
		Groups @p items by the bridge each line belongs to, so that the
		lines of one bridge travel as one unit
		@param items the lines to group
		@param units the bridges met, each once, in the order met
		@param lines the lines of each of them, aligned with @p units
	*/
	void collectLines(const QList<QGraphicsItem *> &items,
					  QList<Bridge *> &units,
					  QList<QList<BridgePart *>> &lines)
	{
		for (QGraphicsItem *item : items)
		{
			auto *part = qgraphicsitem_cast<BridgePart *>(item);
			if (!part || !part->bridge()) {
				continue;
			}
			int at = units.indexOf(part->bridge());
			if (at < 0) {
				units << part->bridge();
				lines << QList<BridgePart *>();
				at = units.size() - 1;
			}
			lines[at] << part;
		}
	}

	/**
		@brief writeUnits
		Writes @p units and their @p lines into @p document
	*/
	void writeUnits(const QList<Bridge *> &units,
					const QList<QList<BridgePart *>> &lines,
					QDomDocument &document)
	{
		if (units.isEmpty() || document.documentElement().isNull()) {
			return;
		}

		QDomElement block = document.createElement(block_name);
		document.documentElement().appendChild(block);
		for (int i = 0 ; i < units.size() ; ++i)
		{
			Bridge *bridge = units.at(i);
			QDomElement unit = document.createElement(unit_tag);
			unit.setAttribute(QStringLiteral("color"), bridge->color().name());
			unit.setAttribute(QStringLiteral("line_width"),
							  QString::number(bridge->lineWidth()));
			unit.setAttribute(QStringLiteral("max"),
							  QString::number(bridge->maxConnections()));
			unit.setAttribute(QStringLiteral("name"), bridge->name());
			unit.setAttribute(QStringLiteral("tension"), bridge->tensionText());
			block.appendChild(unit);
			for (BridgePart *part : lines.at(i))
			{
				const QLineF line = part->line();
				QDomElement line_elmt = document.createElement(line_tag);
				line_elmt.setAttribute(QStringLiteral("x1"), QString::number(line.x1()));
				line_elmt.setAttribute(QStringLiteral("y1"), QString::number(line.y1()));
				line_elmt.setAttribute(QStringLiteral("x2"), QString::number(line.x2()));
				line_elmt.setAttribute(QStringLiteral("y2"), QString::number(line.y2()));
				unit.appendChild(line_elmt);
			}
		}
	}
}

/**
	@brief BridgeCopy::write
	Puts the bridge lines selected on @a diagram into @a document, so a
	copy carries them the way it carries the elements and the texts of
	the same selection.
	@param diagram the folio being copied
	@param document the fragment the clipboard is about to hold
*/
void BridgeCopy::write(Diagram *diagram, QDomDocument &document)
{
	if (!diagram || document.documentElement().isNull()) {
		return;
	}

	QList<Bridge *> units;
	QList<QList<BridgePart *>> lines;
		//The lines of one bridge travel as one unit: what is pasted is
		//a bridge of its own holding all of them
	collectLines(diagram->selectedItems(), units, lines);

	writeUnits(units, lines, document);
}

/**
	@brief BridgeCopy::writeFolio
	Puts every bridge line @a diagram holds into @a document, for a copy
	of the whole folio rather than of a selection.

	Same as write(), and for the same reason: a folio duplicated from
	the project tree has nothing selected on it, so write() would find
	nothing there and the copy would come out without the bridge it was
	drawn with.
	@param diagram the folio being copied
	@param document the fragment the copy is made of
*/
void BridgeCopy::writeFolio(Diagram *diagram, QDomDocument &document)
{
	if (!diagram || document.documentElement().isNull()) {
		return;
	}

	QList<Bridge *> units;
	QList<QList<BridgePart *>> lines;
	collectLines(diagram->items(), units, lines);

	writeUnits(units, lines, document);
}

/**
	@brief BridgeCopy::read
	@param diagram
	@param root
	@return the bridges built, not held by the project yet
*/
QList<Bridge *> BridgeCopy::read(Diagram *diagram, const QDomElement &root)
{
	QList<Bridge *> built;
	QETProject *project = diagram ? diagram->project() : nullptr;
	if (!project) {
		return built;
	}
	const QDomElement block = root.firstChildElement(block_name);
	for (QDomElement unit = block.firstChildElement(unit_tag) ;
		 !unit.isNull() ; unit = unit.nextSiblingElement(unit_tag))
	{
		Bridge *bridge = new Bridge(project);
		bridge->setColor(QColor(unit.attribute(QStringLiteral("color"), QStringLiteral("#000000"))));
		bridge->setLineWidth(unit.attribute(QStringLiteral("line_width"), QStringLiteral("1")).toDouble());
		bridge->setMaxConnections(unit.attribute(QStringLiteral("max")).toInt());
		bridge->setName(unit.attribute(QStringLiteral("name")));
		bridge->setTensionText(unit.attribute(QStringLiteral("tension")));

		for (QDomElement line_elmt = unit.firstChildElement(line_tag) ;
			 !line_elmt.isNull() ; line_elmt = line_elmt.nextSiblingElement(line_tag))
		{
			BridgePartData data;
			data.uuid = QUuid::createUuid();
			data.diagram = diagram->uuid();
			data.p1 = QPointF(line_elmt.attribute(QStringLiteral("x1")).toDouble(),
							  line_elmt.attribute(QStringLiteral("y1")).toDouble());
			data.p2 = QPointF(line_elmt.attribute(QStringLiteral("x2")).toDouble(),
							  line_elmt.attribute(QStringLiteral("y2")).toDouble());
			bridge->addPart(data);

			auto *item = new BridgePart(data);
			item->setBridge(bridge);
			diagram->addItem(item);
		}
		if (bridge->parts().isEmpty()) {
			delete bridge;
			continue;
		}
		built << bridge;
	}
	return built;
}

/**
	@brief BridgeCopy::land
	@param diagram
	@param bridge
	@return the commands which put the lines of @p bridge down
*/
/**
	@brief BridgeCopy::discard
	Take a pasted bridge back off the folio before anything was written
	for it: the placement was called off or never finished, so there is
	nothing on the undo stack to take it away.
	@param diagram
	@param bridge
*/
void BridgeCopy::discard(Diagram *diagram, Bridge *bridge)
{
	if (!bridge) {
		return;
	}
	const QList<BridgePart *> parts = BridgePart::allParts();
	for (BridgePart *part : parts) {
		if (part && part->bridge() == bridge) {
			if (diagram && part->scene() == diagram) {
				diagram->removeItem(part);
			}
			delete part;
		}
	}
	delete bridge;
}

QList<QUndoCommand *> BridgeCopy::land(Diagram *diagram, Bridge *bridge)
{
	QList<QUndoCommand *> commands;
	QETProject *project = diagram ? diagram->project() : nullptr;
	if (!project || !bridge) {
		return commands;
	}

		//What the copy was made of says what it is: it lands on nothing
		//yet, so the wires cannot say it first
	const QString carried = bridge->tensionText();
	const QList<BridgeTerminal> after =
			BridgeManager::terminalsOfBridge(project, bridge);

		//What the rules of a bridge refuse -- its limit, its
		//Klemmleiste, the tracks already run in -- leaves the line
		//standing where it is, landing on nothing until the hand pulls
		//it into a place it may be built. It is still a bridge of its
		//own, held by the project and taken away by one undo like any
		//other: what is pasted never stays behind without a step to
		//account for it.
	int added = 0;
	for (const BridgeTerminal &terminal : after) {
		if (!terminal.reference && !bridge->hasTerminal(terminal)) {
			++added;
		}
	}
	const QStringList strips = BridgeManager::clashingStrips(project, after);
	const int column = BridgeManager::freeColumn(project, after);
	const bool refused = (added && bridge->wouldExceed(added))
			|| !strips.isEmpty() || !column;

		//What the bridge carries as information follows the terminals:
		//where what it would land on does not agree with what the copy
		//brings, the user is asked which the bridge takes -- and
		//cancelling calls this bridge off: what is not wanted is not
		//written, and nothing arrives.
	BridgeInformation information_after{carried};
	if (!refused) {
		QList<BridgeInformation> candidates =
				BridgeManager::informationSets(project, after);
		candidates.prepend(BridgeInformation{carried});
		bool take_information = false;
		information_after = BridgeCreateDialog::askForInformation(
					candidates, &take_information,
					diagram->views().isEmpty()
					? nullptr : diagram->views().constFirst());
		if (!take_information) {
			BridgeCopy::discard(diagram, bridge);
			return commands;
		}
		bridge->setColumn(column);
		bridge->setTerminals(after);
		bridge->setTensionText(information_after.tension);
	}

		//One step for the whole of it: the lines of the unit and what
		//the circle says of itself
	auto *first = static_cast<QUndoCommand *>(nullptr);
	const auto parts = bridge->parts();
	for (const BridgePartData &data : parts)
	{
		BridgePart *item = nullptr;
		for (BridgePart *candidate : BridgePart::allParts()) {
			if (candidate && candidate->partUuid() == data.uuid) {
				item = candidate;
				break;
			}
		}
		auto *command = new AddBridgeCommand(bridge, item, diagram, true,
											QList<BridgeTerminal>(),
											BridgeInformation{carried},
											information_after);
		if (!first) {
			first = command;
				//A reference which has come to this bridge finds the
				//one on the other sheet: they link with the change
			BridgeManager::pairReferences(project, bridge, command);
				//Bridge and wires say the same thing: what the bridge
				//carries goes onto the wires it sits on, in the very
				//same undo step
			BridgeManager::writeInformation(project, bridge->terminals(),
											information_after, command);
		}
		commands << command;
	}
	return commands;
}
