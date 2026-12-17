// SPDX-License-Identifier: GPL-2.0-or-later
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
#ifndef REVISIONQUERYWIDGET_H
#define REVISIONQUERYWIDGET_H

#include <factory/ui/tablevariables.h>

#include <QCheckBox>
#include <QCoreApplication>
#include <QLabel>
#include <QVBoxLayout>
#include <QWidget>

/**
	@brief The RevisionQueryWidget class
	What a revision table shows, in the "Add a table" dialog: the
	project's revision history (Project properties > Revisions, #1295
	rule 2), every revision, the latest last. Nothing to choose: the
	table's look is set by the dialog around it.
*/
class RevisionQueryWidget : public QWidget, public TitleVariablesSource
{
	public:
		explicit RevisionQueryWidget(QWidget *parent = nullptr) : QWidget(parent)
		{
			auto *layout = new QVBoxLayout(this);
			auto *text = new QLabel(QCoreApplication::translate("RevisionQueryWidget",
				"The table shows the project's revision history: revision, date, "
				"description, author and approver, the latest last. Edit it in "
				"Project properties > Revisions."), this);
			text->setWordWrap(true);
			layout->addWidget(text);
				//This list is a text rather than a list of informations
				//to annotate, so it names its variables in a line of
				//its own, filled when the dialog asks for them
			m_variables = new QLabel(this);
			m_variables->setObjectName(QStringLiteral("m_folio_title_variables"));
			m_variables->setWordWrap(true);
			layout->addWidget(m_variables);
			m_only_folio = new QCheckBox(QCoreApplication::translate("RevisionQueryWidget",
				"Only this sheet's revisions"), this);
			m_only_folio->setObjectName(QStringLiteral("onlyThisFolio"));
			m_only_folio->setToolTip(QCoreApplication::translate("RevisionQueryWidget",
				"List only the revisions that changed the sheet the table is on "
				"(ticked in Project properties > Revisions or in Sheet properties)"));
			layout->addWidget(m_only_folio);
			layout->addStretch();
		}
		static QString modelIdentifier() {return QStringLiteral("revisions");}
			/// @return the key of every column this list shows, as
			/// queryStr() names them: what a folio title may write as
			/// a variable. Kept in step with queryStr() by a test
		static QStringList availableKeys()
		{
			return {QStringLiteral("revision"), QStringLiteral("date"),
					QStringLiteral("description"), QStringLiteral("author"),
					QStringLiteral("approver")};
		}
			/// Name every variable this list offers, in that line.
			/// Only the "Add a table" dialog asks for it: no other
			/// dialog has a sheet title to write them for
		void showTitleVariables() override
		{
			m_variables->setText(TableVariables::line(availableKeys()));
		}
			/// @return the query: every revision, or only those that
			/// changed the table's own folio (:this_folio, #2069)
		static QString queryStr(bool only_this_folio = false)
		{
			return only_this_folio
					? QStringLiteral("SELECT revision, date, description, author, approver "
									 "FROM qet_revisions WHERE :this_folio <> '' "
									 "AND instr(folios, :this_folio) > 0 ORDER BY position")
					: QStringLiteral("SELECT revision, date, description, author, approver "
									 "FROM qet_revisions ORDER BY position");
		}
		QString query() const {return queryStr(m_only_folio->isChecked());}
		void setQuery(const QString &query)
		{
			m_only_folio->setChecked(query.contains(QStringLiteral(":this_folio")));
		}

	private:
		QCheckBox *m_only_folio = nullptr;
			/// The line naming the variables this list offers, filled
			/// by showTitleVariables()
		QLabel *m_variables = nullptr;
};

#endif // REVISIONQUERYWIDGET_H
