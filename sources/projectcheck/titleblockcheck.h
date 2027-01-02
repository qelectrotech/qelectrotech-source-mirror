// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TITLEBLOCKCHECK_H
#define TITLEBLOCKCHECK_H

#include "../projectcheck.h"

#include <QStringList>

class DiagramContext;
class QETProject;

/**
	@brief The TitleBlockCheck namespace
	The checks of the Check panel that read the folios rather than what is
	drawn on them: the fields of their title blocks, and folios with
	nothing on them.

	A field is a variable the title block template of the folio shows, so
	one that is not on the sheet is never reported. Those QElectroTech
	fills in itself (folio numbers, save dates, file names) are left out.

	Only the title blocks are read: the folios need not be built, but for
	emptyFolios().

	The fields to check are choices of the project, kept as project
	properties like the other choices of the checks (CheckSettings), only
	when they are not the default.
*/
namespace TitleBlockCheck
{
	enum class Fields {
		Filled,  ///< the fields that must not be empty; default: every one shown
		         ///< but those of the revision rows
		Same     ///< the fields with one value on every folio; default: author
	};

		/// The fields the title blocks of @p project show, in the order
		/// they are found
	QStringList shownFields(QETProject *project);
		/// The name of @p field as the user reads it, "Author"; the
		/// field itself when it is one of the user's own
	QString fieldName(const QString &field);

		/// Whether @p field belongs to the rows for the revisions, which
		/// stay empty until there is one: "a-modif", "b-date", "12-rev1".
		/// Told by the names the title blocks of QElectroTech use
	bool isRevisionField(const QString &field);

		/// The project property @p which is stored as
	QString key(Fields which);
		/// What @p which is until the project says otherwise; for Filled
		/// an empty list, which stands for every field shown but those of
		/// the revision rows
	QStringList defaultFields(Fields which);
		/// What stands in the list of fields for "check none of them", an
		/// empty list being the default. No field has this name
	QString noField();
	QStringList fields(const DiagramContext &properties, Fields which);
		/// @p properties with @p fields stored, or nothing stored when they
		/// are the default or an empty list
	DiagramContext withFields(DiagramContext properties, Fields which,
							  const QStringList &fields);

		/// Store the choice in @p project
	void setFields(QETProject *project, Fields which, const QStringList &fields);

		/// One finding for each field left empty, with the folios it is
		/// empty on
	ProjectCheck::Result emptyFields(QETProject *project);
		/// One finding for each field with several values, with the folios
		/// that do not have the most frequent one. Empty is no value
	ProjectCheck::Result differentFields(QETProject *project);
		/// The folios with nothing drawn on them. Reads the built folios
	ProjectCheck::Result emptyFolios(QETProject *project);
		/// One finding for each number several folios of one plant have
	ProjectCheck::Result sameNumbers(QETProject *project);
}

#endif // TITLEBLOCKCHECK_H
