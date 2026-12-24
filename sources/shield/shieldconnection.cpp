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
#include "shieldconnection.h"

#include <ElementsCollection/elementslocation.h>
#include <ElementsCollection/xmlelementcollection.h>
#include <NameList/nameslist.h>
#include <autoconnect.h>
#include <conductorautonumerotation.h>
#include <qetgraphicsitem/conductor.h>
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
		return QStringLiteral("connection.elmt");
	}

		/**
		@brief definitionFor
		@return the symbol of a shield's connection point: one terminal
		and nothing drawn, because QET draws the connection point itself
		-- the short stub of the terminal, in the colour of the wire once
		one is attached. The terminal sits on the origin of the symbol,
		which is where the shield's line ends and what the first click
		placed, so turning the symbol turns the stub and the point itself
		stays where it was clicked.
		@param version : the design version written into the symbol, so
		QET can tell its own connection point from one which carries an
		older drawing
	*/
	QDomElement definitionFor(QDomDocument &document, const QString &version)
	{
		QDomElement definition = document.createElement(QStringLiteral("definition"));
		definition.setAttribute(QStringLiteral("version"),
								QetVersion::currentVersion().toString());
		definition.setAttribute(QStringLiteral("type"), QStringLiteral("element"));
			//No terminal: the point a shield is wired from stays out of the
			//terminal lists and out of the terminal strips
		definition.setAttribute(QStringLiteral("link_type"), QStringLiteral("simple"));
			//Ten pixels square with the hotspot at its centre: the
			//frame QET keeps for the symbol is then centred on the
			//connection point, so what is picked is that point and
			//nothing around it
		definition.setAttribute(QStringLiteral("width"), 10);
		definition.setAttribute(QStringLiteral("height"), 10);
		definition.setAttribute(QStringLiteral("hotspot_x"), 5);
		definition.setAttribute(QStringLiteral("hotspot_y"), 5);
		document.appendChild(definition);

		QDomElement uuid = document.createElement(QStringLiteral("uuid"));
		uuid.setAttribute(QStringLiteral("uuid"), QUuid::createUuid().toString());
		definition.appendChild(uuid);

			//English, German and French: English is what every other
			//language falls back to (NamesList::name), so a language
			//without one of these still gets a name
		QDomElement names = document.createElement(QStringLiteral("names"));
		const QList<QPair<QString, QString>> labels{
			{QStringLiteral("en"), QStringLiteral("Shield connection")},
			{QStringLiteral("de"), QStringLiteral("Schirmanschluss")},
			{QStringLiteral("fr"), QStringLiteral("Connexion de blindage")}};
		for (const auto &label : labels) {
			QDomElement name = document.createElement(QStringLiteral("name"));
			name.setAttribute(QStringLiteral("lang"), label.first);
			name.appendChild(document.createTextNode(label.second));
			names.appendChild(name);
		}
		definition.appendChild(names);

		QDomElement informations = document.createElement(
					QStringLiteral("elementInformations"));
		QDomElement mark = document.createElement(QStringLiteral("elementInformation"));
		mark.setAttribute(QStringLiteral("name"), QStringLiteral("shield_connection"));
		mark.setAttribute(QStringLiteral("show"), QStringLiteral("0"));
		mark.appendChild(document.createTextNode(version));
		informations.appendChild(mark);
		definition.appendChild(informations);

		QDomElement description = document.createElement(QStringLiteral("description"));

		QDomElement terminal = document.createElement(QStringLiteral("terminal"));
		terminal.setAttribute(QStringLiteral("uuid"), QUuid::createUuid().toString());
		terminal.setAttribute(QStringLiteral("name"), QStringLiteral("1"));
		terminal.setAttribute(QStringLiteral("x"), 0);
		terminal.setAttribute(QStringLiteral("y"), 0);
		terminal.setAttribute(QStringLiteral("orientation"), QStringLiteral("n"));
		terminal.setAttribute(QStringLiteral("type"), QStringLiteral("Generic"));
		description.appendChild(terminal);

		definition.appendChild(description);
		return definition;
	}

	/**
		@brief storedVersion
		@return the design version @a definition carries, or an empty
		string when it is not QET's own connection point
	*/
	QString storedVersion(const QDomElement &definition)
	{
		const QDomNodeList infos = definition.elementsByTagName(
					QStringLiteral("elementInformation"));
		for (int i = 0 ; i < infos.size() ; ++i) {
			const QDomElement info = infos.at(i).toElement();
			if (info.attribute(QStringLiteral("name"))
				== QLatin1String("shield_connection"))
				return info.text();
		}
		return QString();
	}

		/**
			The design version QET draws the connection point with, raised
			whenever the drawing changes. A project which holds an older
			one -- or none at all, written by an earlier build -- gets the
			drawing QET has now the next time a shield is drawn there; one
			which carries this version is left alone, whether QET wrote it
			or the user redrew it, so a project keeps the symbol it has.
		*/
	const QString connectionVersion = QStringLiteral("2");
}

/**
	@brief ShieldConnection::locationIn
	@return where the symbol lives in @a project's embedded collection,
	written there the first time a shield needs one. Null when the
	project holds no collection to write to, or is read only: a shield
	then has no connection point, and says so rather than half drawing
	one.
*/
ElementsLocation ShieldConnection::locationIn(QETProject *project)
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
	const QDomElement stored = collection->element(path);
	if (stored.isNull()) {
		QDomDocument document;
		if (!collection->addElementDefinition(directory, symbolFileName(),
											  definitionFor(document, connectionVersion)))
			return ElementsLocation();
		project->setModified(true);
	} else if (storedVersion(stored) != connectionVersion) {
			//QET's own connection point with an older drawing, or one
			//written before it carried a version at all: written again,
			//so the shield drawn here is the one QET draws now
		QDomDocument document;
		if (collection->replaceElementDefinition(
					path, definitionFor(document, connectionVersion)))
			project->setModified(true);
	}
	return ElementsLocation(path, project);
}

/**
	@brief ShieldConnection::wireConnectionPoint
	Wire @a element the way a symbol placed by hand is wired: the
	project's automatic wiring when it keeps wires up to date, and
	otherwise the button which switches the automatic creation of
	conductors on and off -- the aligned free terminals of whatever is
	placed, with the wire numbered like any other. Commands go to
	@a step, which is also where the wire leaves again when it is
	undone.
*/
void ShieldConnection::wireConnectionPoint(QETProject *project, Diagram *diagram,
										  Element *element, QUndoCommand *step)
{
	if (!project || !diagram || !element || !step)
		return;

	if (AutoConnect::isOn(diagram)) {
		AutoConnect::update(diagram, {element}, {}, step);
		return;
	}
	if (!project->autoConductor())
		return;

	for (const auto &pair : element->AlignedFreeTerminals())
	{
		auto *wire = new Conductor(pair.first, pair.second);
		new AddGraphicsObjectCommand(wire, diagram, QPointF(), step);
		wire->applySeparatedNodePropertiesIfEmpty();

		ConductorAutoNumerotation numeration(wire, diagram, step);
		numeration.numerate();
		if (diagram->freezeNewConductors()
			|| project->isFreezeNewConductors())
			wire->setFreezeLabel(true);
	}
}

/**
	@brief ShieldConnection::place
	Put the connection point of a shield on @a diagram at @a pos, turned
	by @a orientation quarter turns, as part of the undo step @a step.
	The symbol joins the folio before it is wired, the way every symbol
	placed by hand does, so the automatic wiring finds it there.
	@return the symbol, or nullptr when it could not be built -- the
	caller then draws the shield without a connection point.
*/
Element *ShieldConnection::place(QETProject *project, Diagram *diagram,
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

		//The connection point is wired the way a symbol placed by hand
		//is wired, with the same two rules and in the same order: the
		//project's automatic wiring when it keeps wires up to date, and
		//otherwise the button which switches the automatic creation of
		//conductors on and off. Both are the project's to switch, so a
		//shield connects when the other connections do, and stays
		//unwired when they do not.
	wireConnectionPoint(project, diagram, element, step);

	return element;
}
