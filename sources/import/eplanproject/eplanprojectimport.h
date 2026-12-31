/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech. If not, see <http://www.gnu.org/licenses/>.
*/
#ifndef EPLANPROJECTIMPORT_H
#define EPLANPROJECTIMPORT_H

#include <QString>
#include <QStringList>

/**
	@brief The parts of "File > Import > Import EPLAN project" that need no
	window: where the import programs are, how they are called and what
	their output means. tools/eplan_import/eplan_zw1/epdz_nach_qet.py turns
	an EPLAN export archive (.epdz) into an editable project,
	zw1_nach_qet.py beside it an EPLAN project archive (.zw1); both print
	one line "PROGRESS <percent> <step>" per step and "done: <project>" at
	the end.
*/
namespace EplanProjectImport
{
	/// file name of the import program for export archives (.epdz)
	QString scriptName();
	/// file name of the import program for project archives (.zw1), which
	/// lies beside the one for export archives
	QString zw1ScriptName();
	/// whether @p path names an EPLAN project archive (.zw1)
	bool isZw1(const QString &path);
	/// whether @p path names an archive the import reads (.epdz or .zw1)
	bool isEplanArchive(const QString &path);
	/// the program that imports @p archive: @p script (the program for
	/// export archives) itself, or for a .zw1 the program beside it
	QString scriptFor(const QString &script, const QString &archive);

	/// the import program: @p chosen when it is a file, otherwise the
	/// first of the environment variable QET_EPLAN_IMPORT, the install
	/// beside @p application_dir (eplan_import/eplan_zw1/, also under
	/// ../, ../share/qelectrotech/ and ../Resources/) and a source tree the
	/// build folder lies in (tools/eplan_import/eplan_zw1/); empty when it
	/// is nowhere to be found
	QString findScript(const QString &application_dir, const QString &chosen = QString());

	/// <folder of the archive>/<name of the archive>.qet
	QString defaultTarget(const QString &archive);

	/// the command line for the program; @p unpacked is the folder the
	/// archive was already unpacked into (empty: the program unpacks it);
	/// without @p keep_parts the elements made from the EPLAN symbols live
	/// only in the project (.epdz: --no-collection; .zw1: its default,
	/// --collection keeps them)
	QStringList arguments(const QString &script, const QString &archive,
						  const QString &target, const QString &unpacked,
						  bool pdf, bool keep_parts);

	/// the path after the last "done: " of the program's output, or empty
	QString resultFromOutput(const QString &output);

	/// the text for a progress line of the program, in the language of
	/// QElectroTech; @p percent gets the percentage. Empty when @p line is
	/// no progress line.
	QString progressText(const QString &line, int *percent);
}

#endif // EPLANPROJECTIMPORT_H
