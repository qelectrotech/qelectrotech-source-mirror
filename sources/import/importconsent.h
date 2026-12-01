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
#ifndef IMPORTCONSENT_H
#define IMPORTCONSENT_H

#include <QCoreApplication>
#include <QString>

class QDialog;
class QWidget;

/**
	@brief The notice the project imports show before they read anything,
	like the one of the EPLAN part import (.edz, see
	ElementsCollectionWidget::confirmEdzImportTerms): the user confirms
	that they may read and convert the project and that elements built
	from third-party symbols are not published or redistributed unless
	the source allows it. The user must tick the acknowledgement box
	before the Import button is enabled; the notice is shown on every
	import.
*/
class ImportConsent
{
	Q_DECLARE_TR_FUNCTIONS(ImportConsent)

	public:
		/// what is imported
		enum class Source { Wscad, Splan, EplanProject };

		/// the window title of the notice
		static QString title(Source source);
		/// the text of the notice
		static QString text(Source source);
		/// the notice as a dialog, not shown yet (the tests look into it)
		static QDialog *dialog(QWidget *parent, Source source);
		/// shows the notice; true when the user accepted it
		static bool confirm(QWidget *parent, Source source);
};

#endif // IMPORTCONSENT_H
