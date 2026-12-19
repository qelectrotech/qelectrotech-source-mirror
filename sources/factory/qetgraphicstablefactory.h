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
#ifndef QETGRAPHICSTABLEFACTORY_H
#define QETGRAPHICSTABLEFACTORY_H

#include <QString>
#include <QVector>

class Diagram;
class QetGraphicsTableItem;
class AddTableDialog;
class Element;

/**
	@brief The QetGraphicsTableFactory class
*/
class QetGraphicsTableFactory
{
	public:
		QetGraphicsTableFactory();

		static void createAndAddNomenclature(Diagram *diagram);
		static void createAndAddSummary(Diagram *diagram);
		static void createAndAddCableList(Diagram *diagram);
		static void createAndAddTerminalList(Diagram *diagram);
			/// The project's revision history, as a table on @p diagram
		static void createAndAddRevisionTable(Diagram *diagram);
			/// A list of the project database (a ListQueryWidget::Kind), as a table on @p diagram
		static void createAndAddListTable(Diagram *diagram, int kind);
			/// The terminals of @p element, one row per terminal and wire,
			/// as a table on @p diagram (IEC 61082-1 11.2, #1971)
		static void createAndAddPinTable(Diagram *diagram, Element *element);
			// Public so a caller that has already built and configured an
			// AddTableDialog itself (never shown or exec'd -- the two
			// methods above always exec() one, which the scripting API
			// cannot use headlessly) can create a table from it directly.
			// create() only reads settings already on the dialog; nothing
			// about it depends on the dialog having been shown.
		static void create(Diagram *diagram, AddTableDialog *dialog);
			/// How many rows a page of a grouped list takes, so that a
			/// page never starts inside a group (@see rowsOnPage()).
			/// Public for the tests.
		static int rowsOnPage(const QVector<QString> &groups, int start, int fit);

			/// Fit the whole chain @p table belongs to the way it was
			/// made: every table of it to its own sheet and to the
			/// group boundaries of the rows it shows. True when it did
			/// something -- a list whose rows are grouped, the terminal
			/// list -- and false for one with no groups to keep, whose
			/// tables are left the way they are
		static bool refitChain(QetGraphicsTableItem *table);
	private:
		static QetGraphicsTableItem *newTable(
				Diagram *diagram,
				AddTableDialog *dialog,
				QetGraphicsTableItem *previous_table = nullptr);
};

#endif // QETGRAPHICSTABLEFACTORY_H
