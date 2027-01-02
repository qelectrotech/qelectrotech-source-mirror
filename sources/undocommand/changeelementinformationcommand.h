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
#ifndef CHANGEELEMENTINFORMATIONCOMMAND_H
#define CHANGEELEMENTINFORMATIONCOMMAND_H

#include <diagramcontext.h>

#include <QUndoCommand>
#include <QUuid>
#include <QPointer>

#include <memory>

class Element;
class QETProject;

/**
	@brief The ChangeElementInformationCommand class
	This class manage undo/redo to change the element information.
*/
class ChangeElementInformationCommand : public QUndoCommand
{
	public:
		ChangeElementInformationCommand(
				Element *elmt,
				const DiagramContext &old_info,
				const DiagramContext &new_info,
				QUndoCommand *parent = nullptr);

		ChangeElementInformationCommand(QMap<QPointer<Element>, QPair<DiagramContext, DiagramContext>> map,
										QUndoCommand *parent = nullptr);

			///The terminal does not go to the strip its new label names:
			///the caller puts it in one
		void setStaysInStrip() {m_stays = true;}

		int id() const override {return 1;}
		bool mergeWith(const QUndoCommand *other) override;
		void undo() override;
		void redo() override;

	private:
		void updateProjectDB();
		std::unique_ptr<QUndoCommand> followLabels() const;

	private:
		QMap<QPointer<Element>, QPair<DiagramContext, DiagramContext>> m_map;
		QMap<QPointer<Element>, QPointer<Element>> m_unlinked_reports;
		bool m_first_redo = true;
		bool m_linked_footprints = false;
		bool m_stays = false;
			///The terminals gone to the strips of their new labels: not a
			///child, which mergeWith() could not replace
		std::unique_ptr<QUndoCommand> m_strips;
};

/**
	@brief The ChangeStoredElementInformationCommand class
	Change the information of a symbol given by its uuid, built or not
	(lazy folios): through the symbol when it is built, through the
	project database when it is not (projectDataBase::canEditUnbuilt()).
*/
class ChangeStoredElementInformationCommand : public QUndoCommand
{
	public:
		ChangeStoredElementInformationCommand(QETProject *project, const QUuid &element,
											  const DiagramContext &old_info,
											  const DiagramContext &new_info,
											  QUndoCommand *parent = nullptr);
		void undo() override;
		void redo() override;

	private:
		QPointer<QETProject> m_project;
		QUuid m_element;
		DiagramContext m_old_info, m_new_info;
		bool m_first_redo = true;
};

#endif // CHANGEELEMENTINFORMATIONCOMMAND_H
