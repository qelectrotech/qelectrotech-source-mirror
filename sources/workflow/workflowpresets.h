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

#include "utils/configprofile.h"

#include <QList>
#include <QString>
#include <QStringList>

/**
	Workflows (discussion #2351): saved settings to pick from a list.

	Three come with QElectroTech. Each sets what matters for its way of
	working and leaves every other setting alone. The others are the
	user's: settings files as "Save settings as..." writes them, kept in
	folder(). Once one is used, every setting can be changed as usual;
	a workflow only changes when it is saved again.
*/
namespace WorkflowPresets
{
	enum class Kind {
		FreeDrawing,	///< draw first, nothing automatic
		Structured,	///< plants, locations and references first
		PartsDriven	///< pick the part, the symbol follows
	};

	QList<Kind> kinds();
	QString name(Kind kind);
	QString description(Kind kind);
		/// The settings each kind gives a value, besides the defaults
		/// for new projects
	QStringList keys();
	bool use(Kind kind);

	QString mine();
	bool hasMine();
	bool isMine(const QString &name);
	QString folder();
	QStringList saved();
	QString file(const QString &name);
	bool isValidName(const QString &name);
	bool isReadyMade(const QString &name);
	QList<ConfigProfile::Part> savedParts(const QString &name);
	bool save(const QString &name, const QList<ConfigProfile::Part> &parts);
	bool remove(const QString &name);

	bool needsRestart(const QString &path);
	bool canUse(const QString &path);
	bool use(const QString &path);
}

#endif // WORKFLOWPRESETS_H
