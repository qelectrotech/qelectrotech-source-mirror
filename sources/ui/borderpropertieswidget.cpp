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
#include "borderpropertieswidget.h"

#include <diagram.h>
#include <qetapp.h>
#include <qetunits.h>
#include <titleblocktemplate.h>
#include "ui_borderpropertieswidget.h"

#include <QGridLayout>
#include <QLabel>
#include <QSettings>

#include <cmath>
#include <iterator>
#include <tuple>

namespace {
	/// ISO 216 A sizes in mm, landscape
	struct PaperSize { const char *name; int width_mm; int height_mm; };
	const PaperSize paper_sizes[] = {
		{"A0", 1189, 841},
		{"A1",  841, 594},
		{"A2",  594, 420},
		{"A3",  420, 297},
		{"A4",  297, 210},
		{"A5",  210, 148}
	};

	/// The PDF export draws one scene unit as one pixel at 96 dpi
	const qreal default_px_per_mm = 96.0 / 25.4;

	/// The PDF export rounds a page within 3 pt of a paper size to that
	/// size. At 96 dpi, 3 px left over are 2.25 pt, and 4 px already
	/// round to 3.0 pt and miss.
	const int exact_fit_96dpi = 3;

	/// What a folio may leave of its paper, in pixels, with @p px_per_mm
	/// pixels to the millimetre: 2.5 pt, under the 3 pt of the rounding.
	/// 3 px at 96 dpi, as ever, for the pixels of a project not drawn to
	/// scale and for no project.
	int exactFit(qreal px_per_mm)
	{
		if (qFuzzyCompare(px_per_mm, default_px_per_mm))
			return exact_fit_96dpi;
		constexpr qreal margin_pt = 2.5;
		return qMax(0, int(std::floor(margin_pt / 72.0 * 25.4 * px_per_mm)));
	}

	/// Smallest column width or row height a paper size may give
	const int min_cell = 10;

	/// Fewest columns or rows a folio may have: BorderTitleBlock raises
	/// any lower count to 3 (MIN_COLUMN_COUNT, MIN_ROW_COUNT)
	const int min_count = 3;

	/// Setting: a paper size keeps the number of columns and rows
	const char keep_cells_key[] = "diagrameditor/paper_keeps_cell_count";

	/**
		@brief fitCells
		Split @p available pixels into cells close to @p current pixels.
		First choice: cells within 15 %, then 30 %, of the current size
		that leave at most @p exact_fit pixels, the closest to the current
		size. Failing that, cells within 15 % that leave the fewest pixels.
		@return the number of cells and their size
	*/
	QPair<int, int> fitCells(int available, int current, int min_size, int max_count,
							 int exact_fit)
	{
		current = qMax(current, min_size);
		auto size_for = [&](int count, double spread) {
			const int size = available / count;
			return (size < min_size || qAbs(size - current) > current * spread)
					? 0 : size;
		};

		for (double spread : {0.15, 0.30})
		{
			QPair<int, int> best(0, 0);
			for (int count = min_count ; count <= max_count ; ++count)
			{
				const int size = size_for(count, spread);
				if (size && available - count * size <= exact_fit &&
					(!best.first || qAbs(size - current) < qAbs(best.second - current)))
					best = qMakePair(count, size);
			}
			if (best.first) return best;
		}

		QPair<int, int> best(0, 0);
		std::tuple<int, int> best_score(available, available);
		for (int count = min_count ; count <= max_count ; ++count)
		{
			const int size = size_for(count, 0.15);
			const std::tuple<int, int> score(available - count * size,
											 qAbs(size - current));
			if (size && score < best_score) {
				best_score = score;
				best = qMakePair(count, size);
			}
		}
		if (best.first) return best;

			//No size near the current one when the cell count is capped
		const int count = qBound(min_count, qRound(double(available) / current), max_count);
		return qMakePair(count, available / count);
	}
}

/**
	@brief BorderPropertiesWidget::BorderPropertiesWidget
	default constructor
	@param bp properties
	@param parent paretn widget
*/
BorderPropertiesWidget::BorderPropertiesWidget(const BorderProperties &bp, QWidget *parent) :
	QWidget(parent),
	ui(new Ui::BorderPropertiesWidget)
{
	ui->setupUi(this);

	ui->m_paper_cb->addItem(tr("Custom"));
	for (const PaperSize &paper : paper_sizes)
		ui->m_paper_cb->addItem(QString::fromLatin1(paper.name));
	ui->m_orientation_cb->addItem(tr("Landscape"));
	ui->m_orientation_cb->addItem(tr("Portrait"));

	m_folio_size_label = new QLabel(this);
	m_folio_size_label->setWordWrap(true);
	if (auto *grid = qobject_cast<QGridLayout *>(ui->border_gb->layout()))
		grid->addWidget(m_folio_size_label, grid->rowCount(), 0, 1, grid->columnCount());

	if (TitleBlockTemplate *tbt = QETApp::defaultTitleBlockTemplate())
		m_titleblock_height = tbt->height();

	ui->m_keep_cells_cb->setChecked(
				QSettings().value(QLatin1String(keep_cells_key), false).toBool());
	connect(ui->m_keep_cells_cb, &QCheckBox::toggled, this, [this](bool keep) {
		QSettings().setValue(QLatin1String(keep_cells_key), keep);
		if (m_paper_picked)
			applyPaperSize();
		else
			showMatchingPaperSize();
	});

		//activated() is only emitted for a choice the user makes
	auto paper_picked = [this]() {
		m_paper_picked = ui->m_paper_cb->currentIndex() > 0;
		applyPaperSize();
	};
	connect(ui->m_paper_cb, qOverload<int>(&QComboBox::activated),
			this, paper_picked);
	connect(ui->m_orientation_cb, qOverload<int>(&QComboBox::activated),
			this, paper_picked);
	for (QSpinBox *sb : {ui->m_colums_count_sp, ui->m_columns_width_sp,
						 ui->m_rows_count_sp, ui->m_rows_height_sp})
		connect(sb, qOverload<int>(&QSpinBox::valueChanged),
				this, [this]() {
					if (!m_updating) {
						m_wanted_column_width = ui->m_columns_width_sp->value();
						m_wanted_row_height = ui->m_rows_height_sp->value();
						m_wanted_column_count = ui->m_colums_count_sp->value();
						m_wanted_row_count = ui->m_rows_count_sp->value();
					}
					showMatchingPaperSize();
				});

	setProperties(bp);
}

/**
	@brief BorderPropertiesWidget::~BorderPropertiesWidget
	default destructor
*/
BorderPropertiesWidget::~BorderPropertiesWidget()
{
	delete ui;
}

/**
	@brief BorderPropertiesWidget::setProperties
	Set the current properties to edit
	@param bp properties to edit
*/
void BorderPropertiesWidget::setProperties(const BorderProperties &bp)
{
	m_properties = bp;
	ui -> m_colums_count_sp    ->setValue   (m_properties.columns_count);
	ui -> m_columns_width_sp   ->setValue   (m_properties.columns_width);
	ui -> m_display_columns_cb ->setChecked (m_properties.display_columns);
	ui -> m_rows_count_sp      ->setValue   (m_properties.rows_count);
	ui -> m_rows_height_sp     ->setValue   (m_properties.rows_height);
	ui -> m_display_rows_cb    ->setChecked (m_properties.display_rows);
		//A spin box already showing the value says nothing
	m_wanted_column_width = ui->m_columns_width_sp->value();
	m_wanted_row_height   = ui->m_rows_height_sp->value();
	m_wanted_column_count = ui->m_colums_count_sp->value();
	m_wanted_row_count    = ui->m_rows_count_sp->value();
	showMatchingPaperSize();
}

/**
	@brief BorderPropertiesWidget::properties
	@return the edited border properties
*/
const BorderProperties &BorderPropertiesWidget::properties ()
{
	m_properties.columns_count   = ui -> m_colums_count_sp    -> value();
	m_properties.columns_width   = ui -> m_columns_width_sp   -> value();
	m_properties.display_columns = ui -> m_display_columns_cb -> isChecked();
	m_properties.rows_count      = ui -> m_rows_count_sp      -> value();
	m_properties.rows_height     = ui -> m_rows_height_sp     -> value();
	m_properties.display_rows    = ui -> m_display_rows_cb    -> isChecked();
	return m_properties;
}

/**
	@brief BorderPropertiesWidget::setReadOnly
	Enable or disable this widget
	@param ro true-disable / false-enable
*/
void BorderPropertiesWidget::setReadOnly(const bool &ro)
{
	ui->border_gb->setDisabled(ro);
}

/**
	@brief BorderPropertiesWidget::setTitleBlockSize
	Tell the widget the title block the folio uses: its height counts in
	the size of the page. If the user picked a paper size in this widget,
	the columns and rows are fitted again so the folio keeps that size;
	otherwise they are left alone.
	@param height : height of the title block template
	@param edge : edge of the folio the title block sits on
	@param align : align of the folio the title block sits on
*/
void BorderPropertiesWidget::setTitleBlockSize(int height, Qt::Edge edge, Qt::Alignment align)
{
	m_titleblock_height = height;
	m_titleblock_edge = edge;
	m_titleblock_align = align;
	if (m_paper_picked)
		applyPaperSize();
	else
		showMatchingPaperSize();
}

/**
	@brief BorderPropertiesWidget::setPxPerMm
	Set how many pixels a millimetre of paper is, which the paper sizes
	are converted with. A project drawn to scale uses QETProject::pxPerMm();
	without it the paper is 96 dpi, as the PDF export draws it. Folios
	that exist are not resized: only a paper size picked afterwards
	changes the columns and rows.
	@param px_per_mm : pixels per millimetre, or 0 for 96 dpi
*/
void BorderPropertiesWidget::setPxPerMm(qreal px_per_mm)
{
	m_px_per_mm = px_per_mm > 0 ? px_per_mm : default_px_per_mm;
	if (m_paper_picked)
		applyPaperSize();
	else
		showMatchingPaperSize();
}

/**
	@brief BorderPropertiesWidget::mmToPx
	@param mm : paper length in millimetres
	@return the length in pixels, with the current pixels per millimetre
*/
int BorderPropertiesWidget::mmToPx(int mm) const
{
	return qRound(mm * m_px_per_mm);
}

/**
	@brief BorderPropertiesWidget::sheetMarginMm
	@return what a paper size leaves free on each edge of the sheet:
	QetUnits::sheetMarginMm in a project drawn to scale, which is printed
	centred on its sheet, and nothing in pixels, where the folio is the
	page of the PDF export as ever.
*/
int BorderPropertiesWidget::sheetMarginMm() const
{
	return qFuzzyCompare(m_px_per_mm, default_px_per_mm) ? 0
							     : QetUnits::sheetMarginMm;
}

/**
	@brief BorderPropertiesWidget::applyPaperSize
	Set the columns and rows so the folio, title block included, has the
	size of the chosen paper, less its margins in a project drawn to scale
	(fitPaperSize()). The column width and row height stay close to the
	current ones, or the number of columns and rows stays the same if
	"Keep the number of columns and rows" is ticked.
*/
void BorderPropertiesWidget::applyPaperSize()
{
	const int index = ui->m_paper_cb->currentIndex() - 1;
	ui->m_orientation_cb->setEnabled(index >= 0);
	if (index < 0) return;

	int columns, column_width, rows, row_height;
	if (!fitPaperSize(index, ui->m_orientation_cb->currentIndex() == 0,
					  columns, column_width, rows, row_height))
	{
			//The title block leaves no room on this paper
		showMatchingPaperSize();
		return;
	}

	m_updating = true;
	ui->m_colums_count_sp->setValue(columns);
	ui->m_columns_width_sp->setValue(column_width);
	ui->m_rows_count_sp->setValue(rows);
	ui->m_rows_height_sp->setValue(row_height);
	m_updating = false;
		//The spin boxes said nothing while they were set
	showFolioSize();
}

/**
	@brief BorderPropertiesWidget::fitPaperSize
	Compute the columns and rows that give the folio, title block
	included, the size of a paper, with cells close to the current ones,
	or with the current number of cells if "Keep the number of columns
	and rows" is ticked. In a project drawn to scale the folio is the paper less
	sheetMarginMm() on each edge.
	@param index : index of the paper in paper_sizes
	@param landscape : true for landscape, false for portrait
	@return false if the paper is too small for the title block
*/
bool BorderPropertiesWidget::fitPaperSize(int index, bool landscape,
										  int &columns, int &column_width,
										  int &rows, int &row_height) const
{
	const PaperSize &paper = paper_sizes[index];
	const int margins = 2 * sheetMarginMm();
	const int page_width  = mmToPx((landscape ? paper.width_mm  : paper.height_mm) - margins);
	const int page_height = mmToPx((landscape ? paper.height_mm : paper.width_mm) - margins);

		//The page is one pixel larger than the border, for its line
	int width  = page_width  - 1 - qRound(m_properties.rows_header_width);
	int height = page_height - 1 - qRound(m_properties.columns_header_height);
	if (m_titleblock_edge == Qt::BottomEdge && m_titleblock_align.testFlag(Qt::AlignTop))
		height -= m_titleblock_height;
	else if (m_titleblock_edge == Qt::RightEdge && m_titleblock_align.testFlag(Qt::AlignTop))
		width -= m_titleblock_height;
	if (width < min_cell * min_count || height < min_cell * min_count)
		return false;

	if (ui->m_keep_cells_cb->isChecked())
	{
			//The cells take what the paper gives, whole pixels: the folio
			//may end up to a pixel per cell short of the paper
		columns = qBound(min_count, m_wanted_column_count,
						 ui->m_colums_count_sp->maximum());
		rows = qBound(min_count, m_wanted_row_count,
					  ui->m_rows_count_sp->maximum());
		column_width = width / columns;
		row_height = height / rows;
		return column_width >= min_cell && row_height >= min_cell;
	}

	const QPair<int, int> c = fitCells(width,
									   m_wanted_column_width,
									   min_cell,
									   ui->m_colums_count_sp->maximum(),
									   exactFit(m_px_per_mm));
	const QPair<int, int> r = fitCells(height,
									   m_wanted_row_height,
									   min_cell,
									   ui->m_rows_count_sp->maximum(),
									   exactFit(m_px_per_mm));
	columns = c.first;
	column_width = c.second;
	rows = r.first;
	row_height = r.second;
	return true;
}

/**
	@brief BorderPropertiesWidget::showMatchingPaperSize
	Show the paper size the folio has, or "Custom" if it has none: the
	folio has a paper size when choosing it would change nothing.
*/
void BorderPropertiesWidget::showMatchingPaperSize()
{
	if (m_updating) return;
	m_paper_picked = false;

	int found = 0;
	int orientation = ui->m_orientation_cb->currentIndex();
	for (int i = 0 ; i < int(std::size(paper_sizes)) && !found ; ++i)
	{
		for (int o = 0 ; o < 2 ; ++o)
		{
			int columns, column_width, rows, row_height;
			if (fitPaperSize(i, o == 0, columns, column_width, rows, row_height) &&
				columns      == ui->m_colums_count_sp->value() &&
				column_width == ui->m_columns_width_sp->value() &&
				rows         == ui->m_rows_count_sp->value() &&
				row_height   == ui->m_rows_height_sp->value())
			{
				found = i + 1;
				orientation = o;
				break;
			}
		}
	}
	ui->m_paper_cb->setCurrentIndex(found);
	ui->m_orientation_cb->setCurrentIndex(orientation);
	ui->m_orientation_cb->setEnabled(found > 0);
	showFolioSize();
}

/**
	@brief BorderPropertiesWidget::showFolioSize
	Show the size of the folio, title block included, and for a folio that
	has no paper size the smallest paper that holds it and what is left
	over, so the last row can be made to end at the title block.
*/
void BorderPropertiesWidget::showFolioSize()
{
	int width  = qRound(m_properties.rows_header_width) + 1
			+ ui->m_colums_count_sp->value() * ui->m_columns_width_sp->value();
	int height = qRound(m_properties.columns_header_height) + 1
			+ ui->m_rows_count_sp->value() * ui->m_rows_height_sp->value();
	if (m_titleblock_edge == Qt::BottomEdge)
		height += m_titleblock_height;
	else
		width += m_titleblock_height;
	const auto mm = [this](int px) { return qRound(px / m_px_per_mm); };

	QString text = tr("Folio size: %1 × %2 mm").arg(mm(width)).arg(mm(height));
	if (ui->m_paper_cb->currentIndex() > 0 && sheetMarginMm() > 0)
		text += tr(", %1 mm in from each edge of the sheet").arg(sheetMarginMm());
	else if (ui->m_paper_cb->currentIndex() == 0)
	{
		const PaperSize *best = nullptr;
		bool best_landscape = true;
		for (const PaperSize &paper : paper_sizes)
		{
			for (bool landscape : {true, false})
			{
				const int pw = mmToPx(landscape ? paper.width_mm  : paper.height_mm);
				const int ph = mmToPx(landscape ? paper.height_mm : paper.width_mm);
				if (pw >= width && ph >= height &&
					(!best || paper.width_mm * paper.height_mm < best->width_mm * best->height_mm))
				{
					best = &paper;
					best_landscape = landscape;
				}
			}
		}
		if (best)
		{
			const int pw = mmToPx(best_landscape ? best->width_mm  : best->height_mm);
			const int ph = mmToPx(best_landscape ? best->height_mm : best->width_mm);
			text += tr(". Smallest paper that holds it: %1 %2, %3 mm free across and %4 mm free down")
					.arg(QString::fromLatin1(best->name),
						 best_landscape ? tr("landscape") : tr("portrait"))
					.arg(mm(pw - width)).arg(mm(ph - height));
		}
		else
			text += tr(". It is larger than A0");
	}
	m_folio_size_label->setText(text);
}
