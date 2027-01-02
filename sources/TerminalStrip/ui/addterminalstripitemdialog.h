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
#ifndef ADDTERMINALSTRIPITEMDIALOG_H
#define ADDTERMINALSTRIPITEMDIALOG_H

#include <QDialog>
#include <QHash>
#include <QPointer>
#include <QUuid>
#include <QVector>
#include <Qt>

class Diagram;
class Element;
class QETProject;
class SheetTitleWidget;
class TerminalStrip;
struct TerminalPlanSheet;

namespace Ui {
	class AddTerminalStripItemDialog;
}

/**
 * @brief The AddTerminalStripItemDialog class
 * Choose which terminal plan of the project to place on a folio, and
 * place it: the whole strip, or one part of it when the project asks
 * for a strip to be broken into parts no wider than a width set in the
 * project settings. The list holds one line per part and the plans of
 * the connectors drawn as a device, and says for each of them whether
 * it is already placed somewhere.
 */
class AddTerminalStripItemDialog : public QDialog
{
		Q_OBJECT
		friend class tst_connectordeviceplan;
		friend class tst_terminalstripbreak;

	public:
		static void openDialog(Diagram *diagram, QWidget *parent = nullptr);

	private:
		explicit AddTerminalStripItemDialog(Diagram *diagram, QWidget *parent = nullptr);
		~AddTerminalStripItemDialog();

		TerminalStrip *selectedTerminalStrip() const;
		Element *selectedDevice() const;
		int selectedDrawStyle() const;

		/**
		 * @brief The PlanRow struct
		 * One line of the list: the plan of one strip (or one part of
		 * it) or of one connector drawn as a device.
		 */
		struct PlanRow
		{
				//A terminal strip, or a connector drawn as a device
				//when device is set
			QPointer<TerminalStrip> strip;
			QPointer<Element> device;
				//The terminals this line draws: the first one and how
				//many follow it, -1 for the whole strip
			int first{0};
			int count{-1};
				//Which part of the strip this line stands for, of how
				//many parts: 1 of 1 for a line which stands for a whole
				//strip or for a connector drawn as a device
			int section_index{0};
			int section_total{1};
			QString label;
			bool placed{false};
		};

		int selectedRow() const;
		QSizeF newSheetRoom() const;
		QRectF sheetRoom(const Diagram *folio) const;
		qreal breakWidth() const;
		qreal breakHeight() const;
		TerminalPlanSheet newSheet() const;
		Diagram *addSheet(const PlanRow &row) const;
		void fillTable();
		void applyFilters();
		void updatePlacedStates();

			/// A plan which is on a folio already: of the terminals of a
			/// strip, all from first on with a count of -1, or of a device
		struct PlacedPlan
		{
			QUuid device;
			QUuid strip;
			int first{0};
			int count{-1};
		};
		QVector<PlacedPlan> placedPlans() const;
		void placeRow(const PlanRow &row, Diagram *folio);
			/// The sheet title typed in the dialog, with its variables
			/// read from @a row -- the plan placed on that sheet.
			/// Nothing when no title was typed, and no command at all
			/// when the sheet already carries this very title
		void setSheetTitle(Diagram *folio, const PlanRow &row) const;
			/// What the variables of a sheet title read on the sheet
			/// @a row is placed on: the strip the plan draws, its
			/// plant and place, and the label the list shows
		static QHash<QString, QString> titleValues(const PlanRow &row);
		void updateButtons();
			/// Where on @p folio the plan is placed: the point chosen
			/// in the dialog, the drawing of the plan (@p body) aligned
			/// at it inside the drawing area of the folio and clear of
			/// a title block at its bottom, or at its right when the
			/// plan is kept on the sheet
		QPointF placementPos(Diagram *folio, const QRectF &body, const QRectF &bounding) const;

	private slots:
		void place();
		void choosePlacement();

	private:
		QPointer<Diagram> m_diagram;
		QVector<PlanRow> m_rows;
			/// The point of the folio the plan is placed at, the nine
			/// points of the text alignment dialog. Top left, where
			/// terminal strips were always placed, until it is changed
		Qt::Alignment m_placement{Qt::AlignTop | Qt::AlignLeft};
			/// The sheet title of the sheets a plan is placed on,
			/// with the variables of that plan beside it
		SheetTitleWidget *m_sheet_title = nullptr;
		Ui::AddTerminalStripItemDialog *ui;
};

#endif // ADDTERMINALSTRIPITEMDIALOG_H
