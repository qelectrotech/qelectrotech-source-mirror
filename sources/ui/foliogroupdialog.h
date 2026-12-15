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
#ifndef FOLIOGROUPDIALOG_H
#define FOLIOGROUPDIALOG_H

#include "foliogroupedit.h"

#include <QDialog>
#include <QMap>

class Diagram;
class QCheckBox;
class QLineEdit;

/**
	@brief The FolioGroupDialog class
	Projects panel, right-click on a folio group row: "Group properties".
	Sets the higher-level function, plant, higher-level location,
	location, document kind, group and sub-group of every folio of the
	group at once (issue #730). Each field shows the group's value (the
	one most folios have) and how many folios have their own; those keep
	theirs unless the user ticks the box.
*/
class FolioGroupDialog : public QDialog
{
	Q_OBJECT

	public:
		FolioGroupDialog(const QString &name, const QList<Diagram *> &folios,
				 QWidget *parent = nullptr);

			/// The changes asked for: the fields whose text was changed
		QList<FolioGroupEdit::Change> changes() const;
		bool changeOwn() const;

			/// Open the dialog and push the changes on the project's
			/// undo stack as one step.
		static void edit(const QString &name, const QList<Diagram *> &folios,
				 QWidget *parent);

	private:
		QList<Diagram *> m_folios;
		QMap<FolioGroupEdit::Field, QLineEdit *> m_edits;
		QMap<FolioGroupEdit::Field, QString> m_values;
		QMap<FolioGroupEdit::Field, int> m_own;
		QCheckBox *m_change_own = nullptr;
};

#endif // FOLIOGROUPDIALOG_H
