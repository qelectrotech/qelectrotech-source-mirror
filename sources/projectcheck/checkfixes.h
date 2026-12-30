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
// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef CHECKFIXES_H
#define CHECKFIXES_H

#include "../projectcheck.h"

#include <QString>
#include <QVector>

class QETProject;

/**
	@brief The CheckFixes namespace
	The corrections of the Check panel: for a finding whose right answer
	is plain from the project, what puts it right, as one step on the
	project's undo stack. The checks themselves change nothing
	(ProjectCheck); this is where a finding is put right, only when the
	user asks for it.

	The corrections:
	- a folio report linked to no other report (Open wire ends): link it
	  to the one free report of the other direction on another folio that
	  shares its key, the label or the function of its wire, as chained
	  reports do (QETProject::ReportLinkKey); when none shares it, to the
	  one with the same number on its wire, unless both reports have a
	  key and the two differ. Only when each is the one report that fits
	  the other: a second one on either side leaves the choice to the
	  user, but for a star, which takes several;
	- a contact linked to no coil or main function: link it to the one
	  device of its label;
	- a device with no label which follows an element numbering: give it
	  the first free number of that numbering.
*/
namespace CheckFixes
{
		/// What fixing @p finding of the check @p kind does, translated;
		/// empty when it has no correction
	QString label(QETProject *project, ProjectCheck::Kind kind,
				  const ProjectCheck::Finding &finding);
		/// Fix @p finding of the check @p kind, one undo step on the
		/// project's stack.
		/// @return what was done, empty when it could not be fixed
	QString apply(QETProject *project, ProjectCheck::Kind kind,
				  const ProjectCheck::Finding &finding);
		/// Fix every finding of @p findings that has a correction, one undo
		/// step for all. Two reports are left to apply() when only the
		/// number of their wires says they go together, or when their wires
		/// differ and the user must say which to keep: @p left is how many
		/// findings those are.
		/// @return how many corrections were made
	int applyAll(QETProject *project, ProjectCheck::Kind kind,
				 const QVector<ProjectCheck::Finding> &findings, int *left = nullptr);
}

#endif // CHECKFIXES_H
