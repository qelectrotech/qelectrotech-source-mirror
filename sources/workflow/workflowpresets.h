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
#ifndef WORKFLOWPRESETS_H
#define WORKFLOWPRESETS_H

#include "qetproject.h"

#include <QList>
#include <QString>

class QSettings;

/**
	Ways of working (discussion #2351): each gives a value to the settings
	that belong together. Applying one changes those settings and no other.
	The options kept in a project are set for new projects only.
*/
namespace WorkflowPresets
{
	enum class Kind {
		Standard,	///< QElectroTech as installed
		FreeDrawing,	///< draw first, nothing automatic
		Structured,	///< plants, locations and references first
		PartsDriven	///< pick the part, the symbol follows
	};

	QList<Kind> kinds();
	QString name(Kind kind);
	QString description(Kind kind);

		/// One setting a way of working gives another value than it has
	struct Change {
		QString key;		///< the settings key
		QString label;		///< as the settings name it
		QString before;		///< its value now, as shown
		QString after;		///< its value after, as shown
		bool new_projects = false; ///< only new projects follow it
	};

	QList<Change> changes(Kind kind, QETProject::DrawingStandard standard);
	QETProject::DrawingStandard drawingStandard();
	QETProject::DrawingStandard suggestedStandard(Kind kind);

	void apply(Kind kind, QETProject::DrawingStandard standard);
	bool canUndo();
	void undo();

		/// Every setting a way of working gives a value, for the tests
	QStringList keys();
}

#endif // WORKFLOWPRESETS_H
