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
#ifndef NUMBERFOLIOSCOMMAND_H
#define NUMBERFOLIOSCOMMAND_H

#include "numerotationcontext.h"

#include <QCoreApplication>
#include <QList>
#include <QPointer>
#include <QUndoCommand>

class Diagram;
class QETProject;

/**
	@brief The NumberFoliosCommand class
	Undoable numbering of folios: the folio field of each title block is given
	a number of a folio numbering, and the numbering goes on from there.

	A numbering only holds the number it gives next. Folios which have the
	numbers it gave before are numbered over from the first of those, so that
	numbering them again gives the same ones; a number only a folio left alone
	has is skipped, and is not the one given next.

	A next number typed in the numbering since is obeyed: it is one of the
	folios to number, or does not follow a number a folio has. When a folio
	left alone has it, the numbers start over, the same ones a second time.
*/
class NumberFoliosCommand : public QUndoCommand
{
	Q_DECLARE_TR_FUNCTIONS(NumberFoliosCommand)

	public:
		static NumberFoliosCommand *create(QETProject *project,
										   const QList<Diagram *> &folios,
										   const QString &title);

		void undo() override;
		void redo() override;

	private:
		struct Change
		{
			QPointer<Diagram> folio;
			QString before;
			QString after;
		};

		NumberFoliosCommand(QETProject *project, const QString &title);
		void apply(bool after);

		QETProject *m_project = nullptr;
		QString m_title;                 ///< the numbering's
		NumerotationContext m_before;    ///< what it holds before and after
		NumerotationContext m_after;
		QList<Change> m_changes;
};

#endif // NUMBERFOLIOSCOMMAND_H
