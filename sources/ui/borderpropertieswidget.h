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
#ifndef BORDERPROPERTIESWIDGET_H
#define BORDERPROPERTIESWIDGET_H

#include <borderproperties.h>

#include <QWidget>

class QLabel;

namespace Ui {
	class BorderPropertiesWidget;
}

/**
	@brief The BorderPropertiesWidget class
	this widget edit the properties of a border
*/
class BorderPropertiesWidget : public QWidget
{
		Q_OBJECT

	public:
		explicit BorderPropertiesWidget(const BorderProperties &bp, QWidget *parent = nullptr);
		~BorderPropertiesWidget() override;

		void setProperties(const BorderProperties &bp);
		const BorderProperties &properties();
		void setReadOnly (const bool &ro);
		void setTitleBlockSize(int height, Qt::Edge edge, Qt::Alignment align);
		void setPxPerMm(qreal px_per_mm);

	private:
		void applyPaperSize();
		void showMatchingPaperSize();
		void showFolioSize();
		int mmToPx(int mm) const;
		int sheetMarginMm() const;
		bool fitPaperSize(int index, bool landscape,
						  int &columns, int &column_width,
						  int &rows, int &row_height) const;

		Ui::BorderPropertiesWidget *ui;
		QLabel *m_folio_size_label = nullptr;
		BorderProperties m_properties;
			/// height of the title block the folio is drawn with, the
			/// edge and align it sits on: it counts in the size of the page
		int m_titleblock_height = 0;
		Qt::Edge m_titleblock_edge = Qt::BottomEdge;
		Qt::Alignment m_titleblock_align = Qt::AlignTop;
			/// true while the widget itself changes the spin boxes
		bool m_updating = false;
			/// true once the user picked a paper size, until the columns or
			/// rows are edited by hand
		bool m_paper_picked = false;
			/// pixels per millimetre of paper: 96 dpi, or QETProject::pxPerMm()
			/// in a project drawn to scale
		qreal m_px_per_mm = 96.0 / 25.4;
			/// the column width and row height last set by hand: a paper
			/// size is fitted from these, not from what a previous paper
			/// size left, so A4, A3 and A4 again gives the first A4 back
		int m_wanted_column_width = 0;
		int m_wanted_row_height = 0;
			/// the column and row counts last set by hand: kept when a
			/// paper size is picked with "Keep the number of columns and
			/// rows" ticked
		int m_wanted_column_count = 0;
		int m_wanted_row_count = 0;
};

#endif // BORDERPROPERTIESWIDGET_H
