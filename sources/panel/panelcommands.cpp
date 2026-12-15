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
#include "panelcommands.h"

#include "../ElementsCollection/xmlelementcollection.h"
#include "../NameList/nameslist.h"
#include "../qetgraphicsitem/qetshapeitem.h"
#include "../qetproject.h"

#include <QCoreApplication>

ChangePanelDataCommand::ChangePanelDataCommand(QetShapeItem *shape, const PanelData &new_data,
											   QUndoCommand *parent) :
	QUndoCommand(parent),
	m_shape(shape),
	m_old(shape ? shape->panelData() : PanelData()),
	m_new(new_data)
{
	setText(QCoreApplication::translate("ChangePanelDataCommand", "edit cabinet layout data"));
}

void ChangePanelDataCommand::undo()
{
	QUndoCommand::undo();
	if (m_shape) m_shape->setPanelData(m_old);
}

void ChangePanelDataCommand::redo()
{
	if (m_shape) m_shape->setPanelData(m_new);
	QUndoCommand::redo();
}

EmbedPanelElementCommand::EmbedPanelElementCommand(QETProject *project, const QString &dir_path,
												   const QString &file_name, const QDomElement &definition,
												   bool made_dir, QUndoCommand *parent) :
	QUndoCommand(parent),
	m_project(project),
	m_dir_path(dir_path),
	m_file_name(file_name),
	m_made_dir(made_dir)
{
	m_definition.appendChild(m_definition.importNode(definition, true));
}

void EmbedPanelElementCommand::undo()
{
	XmlElementCollection *collection = m_project ? m_project->embeddedElementCollection() : nullptr;
	if (!collection) return;
	collection->removeElement(m_dir_path + QLatin1Char('/') + m_file_name);
	if (m_made_dir) {
		const QDomElement dir = collection->directory(m_dir_path);
		if (!dir.isNull() && collection->elements(dir).isEmpty() && collection->directories(dir).isEmpty())
			collection->removeDir(m_dir_path);
	}
}

void EmbedPanelElementCommand::redo()
{
	XmlElementCollection *collection = m_project ? m_project->embeddedElementCollection() : nullptr;
	if (!collection) return;
	if (!collection->exist(m_dir_path)) {
		const int slash = m_dir_path.lastIndexOf(QLatin1Char('/'));
		NamesList names;
		names.addName(QStringLiteral("en"), QStringLiteral("Cabinet layout"));
		collection->createDir(m_dir_path.left(slash), m_dir_path.mid(slash + 1), names);
	}
	if (!collection->exist(m_dir_path + QLatin1Char('/') + m_file_name))
		collection->addElementDefinition(m_dir_path, m_file_name, m_definition.documentElement());
}
