// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TITLEFIELDSMENU_H
#define TITLEFIELDSMENU_H

#include "../projectcheck/titleblockcheck.h"

#include <QMenu>

/**
	@brief The TitleFieldsMenu class
	The title block fields a check looks at, ticked in a menu: those the
	title blocks of the project show, and those already chosen. The menu
	stays open while fields are ticked. Used by the Check panel and by
	Project properties.
*/
class TitleFieldsMenu : public QMenu
{
	Q_OBJECT

	public:
		TitleFieldsMenu(TitleBlockCheck::Fields which, QWidget *parent = nullptr);

			/// List the fields of @p project, ticked as it says now
		void fill(QETProject *project);
			/// The fields ticked; none when it is every field, or no field
			/// at all, which both stand for the default
		QStringList fields() const;
			/// What is ticked in a few words
		QString summary() const;

	protected:
		void mouseReleaseEvent(QMouseEvent *event) override;
		void keyPressEvent(QKeyEvent *event) override;

	signals:
		void fieldsChanged();

	private:
		bool toggleActive();

		TitleBlockCheck::Fields m_which;
};

#endif // TITLEFIELDSMENU_H
