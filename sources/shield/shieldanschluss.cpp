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
#include "shieldanschluss.h"

#include <ElementsCollection/elementslocation.h>
#include <ElementsCollection/xmlelementcollection.h>
#include <NameList/nameslist.h>
#include <autoconnect.h>
#include <diagram.h>
#include <factory/elementfactory.h>
#include <qetgraphicsitem/element.h>
#include <qetproject.h>
#include <qetversion.h>
#include <undocommand/addgraphicsobjectcommand.h>

#include <QDomDocument>

namespace {
	QString directoryPath()
	{
		return QStringLiteral("import/Shield");
	}

	QString symbolFileName()
	{
		return QStringLiteral("anschluss.elmt");
	}

	/**
		@brief definitionFor
		@return the symbol of a shield's connection point: a stem with a
		ring at its far end, hanging below the terminal, so the wire which
		comes to the terminal and the line which comes to the shield meet
		at it from opposite sides. One terminal, on the hotspot, facing
		up: turning the symbol turns it, and the wire goes the way it now
		faces.
	*/
	QDomElement definitionFor(QDomDocument &document)
	{
		const QString style = QStringLiteral(
					"line-style:normal;line-weight:normal;filling:none;color:black");

		QDomElement definition = document.createElement(QStringLiteral("definition"));
		definition.setAttribute(QStringLiteral("version"),
								QetVersion::currentVersion().toString());
		definition.setAttribute(QStringLiteral("type"), QStringLiteral("element"));
			//No Klemme: the point a shield is wired from stays out of the
			//terminal lists and out of the terminal strips
		definition.setAttribute(QStringLiteral("link_type"), QStringLiteral("simple"));
		definition.setAttribute(QStringLiteral("width"), 20);
		definition.setAttribute(QStringLiteral("height"), 30);
			//The terminal sits on the hotspot: the symbol's position is
			//where a wire attaches, and where the shield's line ends
		definition.setAttribute(QStringLiteral("hotspot_x"), 10);
		definition.setAttribute(QStringLiteral("hotspot_y"), 10);
		document.appendChild(definition);

		QDomElement uuid = document.createElement(QStringLiteral("uuid"));
		uuid.setAttribute(QStringLiteral("uuid"), QUuid::createUuid().toString());
		definition.appendChild(uuid);

			//Typed once, so stored once, under English, which every
			//language falls back to (NamesList::name)
		QDomElement names = document.createElement(QStringLiteral("names"));
		QDomElement name = document.createElement(QStringLiteral("name"));
		name.setAttribute(QStringLiteral("lang"), QStringLiteral("en"));
		name.appendChild(document.createTextNode(QStringLiteral("Shield connection")));
		names.appendChild(name);
		definition.appendChild(names);

		QDomElement informations = document.createElement(
					QStringLiteral("elementInformations"));
		definition.appendChild(informations);

		QDomElement description = document.createElement(QStringLiteral("description"));

		QDomElement stem = document.createElement(QStringLiteral("line"));
		stem.setAttribute(QStringLiteral("x1"), 10);
		stem.setAttribute(QStringLiteral("y1"), 10);
		stem.setAttribute(QStringLiteral("x2"), 10);
		stem.setAttribute(QStringLiteral("y2"), 18);
		stem.setAttribute(QStringLiteral("end1"), QStringLiteral("none"));
		stem.setAttribute(QStringLiteral("end2"), QStringLiteral("none"));
		stem.setAttribute(QStringLiteral("length1"), QStringLiteral("1.5"));
		stem.setAttribute(QStringLiteral("length2"), QStringLiteral("1.5"));
		stem.setAttribute(QStringLiteral("style"), style);
		stem.setAttribute(QStringLiteral("antialias"), QStringLiteral("false"));
		description.appendChild(stem);

		QDomElement ring = document.createElement(QStringLiteral("ellipse"));
		ring.setAttribute(QStringLiteral("x"), 6);
		ring.setAttribute(QStringLiteral("y"), 18);
		ring.setAttribute(QStringLiteral("width"), 8);
		ring.setAttribute(QStringLiteral("height"), 8);
		ring.setAttribute(QStringLiteral("style"), style);
		ring.setAttribute(QStringLiteral("antialias"), QStringLiteral("false"));
		description.appendChild(ring);

		QDomElement terminal = document.createElement(QStringLiteral("terminal"));
		terminal.setAttribute(QStringLiteral("uuid"), QUuid::createUuid().toString());
		terminal.setAttribute(QStringLiteral("name"), QStringLiteral("1"));
		terminal.setAttribute(QStringLiteral("x"), 10);
		terminal.setAttribute(QStringLiteral("y"), 10);
		terminal.setAttribute(QStringLiteral("orientation"), QStringLiteral("n"));
		terminal.setAttribute(QStringLiteral("type"), QStringLiteral("Generic"));
		description.appendChild(terminal);

		definition.appendChild(description);
		return definition;
	}
}

/**
	@brief ShieldAnschluss::locationIn
	@return where the symbol lives in @a project's embedded collection,
	written there the first time a shield needs one. Null when the
	project holds no collection to write to, or is read only: a shield
	then has no connection point, and says so rather than half drawing
	one.
*/
ElementsLocation ShieldAnschluss::locationIn(QETProject *project)
{
	if (!project || project->isReadOnly())
		return ElementsLocation();
	XmlElementCollection *collection = project->embeddedElementCollection();
	if (!collection)
		return ElementsLocation();

	const QString directory = directoryPath();
	if (!collection->exist(directory)) {
		NamesList directory_names;
		directory_names.addName(QStringLiteral("en"), QStringLiteral("Shield"));
		if (!collection->createDir(
					QStringLiteral("import"), QStringLiteral("Shield"),
					directory_names))
			return ElementsLocation();
	}

	const QString path = directory + QLatin1Char('/') + symbolFileName();
	if (!collection->exist(path)) {
		QDomDocument document;
		const QDomElement definition = definitionFor(document);
		if (!collection->addElementDefinition(directory, symbolFileName(), definition))
			return ElementsLocation();
		project->setModified(true);
	}
	return ElementsLocation(path, project);
}

/**
	@brief ShieldAnschluss::place
	Put the connection point of a shield on @a diagram at @a pos, turned
	by @a orientation quarter turns, as part of the undo step @a step.
	The symbol joins the folio before it is wired, the way every symbol
	placed by hand does, so the automatic wiring finds it there.
	@return the symbol, or nullptr when it could not be built -- the
	caller then draws the shield without a connection point.
*/
Element *ShieldAnschluss::place(QETProject *project, Diagram *diagram,
		const QPointF &pos, int orientation, QUndoCommand *step)
{
	if (!project || !diagram || !step)
		return nullptr;

	const ElementsLocation location = locationIn(project);
	if (location.isNull())
		return nullptr;

	int state = 0;
	Element *element = ElementFactory::Instance()->createElement(location, nullptr, &state);
	if (state || !element) {
		delete element;
		return nullptr;
	}

	element->setPos(pos);
	element->setRotation(90.0 * (orientation % 4));
	diagram->addItem(element);
	new AddGraphicsObjectCommand(element, diagram, pos, step);

		//The connection point is wired up the way any symbol placed by
		//hand is, when the project wires symbols automatically
	if (AutoConnect::isOn(diagram))
		AutoConnect::update(diagram, {element}, {}, step);

	return element;
}
