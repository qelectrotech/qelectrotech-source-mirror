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
#ifndef PANELCOMMANDS_H
#define PANELCOMMANDS_H

#include "paneldata.h"

#include <QDomDocument>
#include <QPointer>
#include <QUndoCommand>

class QETProject;
class QetShapeItem;

/**
	@brief Give a shape another meaning in a cabinet layout or other
	manufacturing data, as one undo step.
*/
class ChangePanelDataCommand : public QUndoCommand
{
	public:
		ChangePanelDataCommand(QetShapeItem *shape, const PanelData &new_data,
							   QUndoCommand *parent = nullptr);
		void undo() override;
		void redo() override;

	private:
		QPointer<QetShapeItem> m_shape;
		PanelData m_old, m_new;
};

/**
	@brief The definition of a layout element in the project's embedded
	collection, there as long as the step that placed the element is
	done: undo takes it (and the folder, when the step made it) out
	again, redo puts it back. Made a child before the command that adds
	the element, so the element leaves the folio before its definition
	goes and comes back after it.
*/
class EmbedPanelElementCommand : public QUndoCommand
{
	public:
		EmbedPanelElementCommand(QETProject *project, const QString &dir_path, const QString &file_name,
								 const QDomElement &definition, bool made_dir,
								 QUndoCommand *parent = nullptr);
		void undo() override;
		void redo() override;

	private:
		QPointer<QETProject> m_project;
		QString m_dir_path, m_file_name;
		QDomDocument m_definition;
		bool m_made_dir;
};

#endif // PANELCOMMANDS_H
