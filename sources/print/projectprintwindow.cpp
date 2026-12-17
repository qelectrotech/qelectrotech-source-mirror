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
#include "../drawinglayers/drawinglayers.h"
#include "projectprintwindow.h"
#include "pdfpagesetupdialog.h"
#include "printdrawing.h"
#include <qetdiagrameditor.h>

#include <diagram.h>
#include <pdf_links.h>
#include <qeticons.h>
#include <qetinformation.h>
#include <qetproject.h>
#include <qetversion.h>
#include <qetgraphicsitem/crossrefitem.h>
#include <qetgraphicsitem/dynamicelementtextitem.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/elementtextitemgroup.h>

#include "ui_projectprintwindow.h"

// Private Qt PDF engine for drawHyperlink() is not a public API.
// Availability of Qt::GuiPrivate is verified at configure time in CMakeLists.txt.
#include <private/qpdf_p.h>

#include <QMarginsF>
#include <QPageSetupDialog>
#include <QPainter>
#include <QPrintDialog>
#include <QCloseEvent>
#include <QComboBox>
#include <QHeaderView>
#include <QTableWidget>
#include <QPrintPreviewWidget>
#include <QTabWidget>
#include <QFile>
#include <QRegularExpression>
#include <QMap>
#include <QMessageBox>
#include <QTimer>
#include <QVector>
#include <QBuffer>
#include <QDir>
#include <QDomDocument>
#include <QFileDialog>
#include <QSaveFile>
#include <QSvgGenerator>
#include <QTemporaryDir>

/**
 * @brief ProjectPrintWindow::ProjectPrintWindow
 * Use this static function to properly launch the print dialog.
 * @param project : project to print
 * @param format : native format to print in physical printer, or pdf format to export in pdf
 * @param parent : parent widget
 */
void ProjectPrintWindow::launchDialog(QETProject *project, QPrinter::OutputFormat format, QWidget *parent)
{
	auto printer_ = new QPrinter(QPrinter::HighResolution);
	printer_->setDocName(ProjectPrintWindow::docName(project));
	printer_->setPageOrientation(QPageLayout::Landscape);

	if (format == QPrinter::NativeFormat) //To physical printer
	{
		QPrintDialog print_dialog(printer_, parent);
#ifdef Q_OS_MACOS
		print_dialog.setWindowFlags(Qt::Sheet);
#endif
		print_dialog.setWindowTitle(tr("Print options", "window title"));
		print_dialog.setOption(QAbstractPrintDialog::PrintShowPageSize, true);
		if (print_dialog.exec() == QDialog::Rejected) {
			delete  printer_;
			return;
		}
	}
	else //To pdf file
	{
		auto dir_path = project->currentDir();
		QString file_name = QDir::toNativeSeparators(QDir::cleanPath(dir_path + "/" + printer_->docName()));
		if (!file_name.endsWith(".pdf")) {
			file_name.append(".pdf");
		}
		printer_->setCreator(QString("QElectroTech %1").arg(QetVersion::displayedVersion()));
		printer_->setOutputFileName(file_name);
		printer_->setOutputFormat(QPrinter::PdfFormat);
	}

	auto w = new ProjectPrintWindow(project, printer_, parent);
	w->setAttribute(Qt::WA_DeleteOnClose);
	w->showMaximized();
}

QString ProjectPrintWindow::docName(QETProject *project)
{
	QString doc_name;
	if (!project->filePath().isEmpty()) {
		doc_name = QFileInfo(project->filePath()).completeBaseName();
	} else if (!project->title().isEmpty()) {
		doc_name = project->title();
		doc_name = QET::stringToFileName(doc_name);
	}

	if (doc_name.isEmpty()) {
		doc_name = tr("project", "string used to generate a filename");
	}

	return doc_name;
}

/**
 * @brief ProjectPrintWindow::ProjectPrintWindow
 * Constructor, don't use this class directly, instead use ProjectPrintWindow::launchDialog static function.
 * @param project
 * @param printer : QPrinter to use. Note that ProjectPrintWindow take ownerchip of @printer
 * @param parent
 */
ProjectPrintWindow::ProjectPrintWindow(QETProject *project, QPrinter *printer, QWidget *parent) :
	QMainWindow(parent),
	ui(new Ui::ProjectPrintWindow),
	m_project(project),
	m_printer(printer)
{
	ui->setupUi(this);

	loadPageSetupForCurrentPrinter();

	m_preview = new QPrintPreviewWidget(m_printer);
	connect(m_preview, &QPrintPreviewWidget::paintRequested, this, &ProjectPrintWindow::requestPaint);
	ui->m_vertical_layout->addWidget(m_preview);

	m_preview_timer = new QTimer(this);
	m_preview_timer->setSingleShot(true);
	m_preview_timer->setInterval(250);
	connect(m_preview_timer, &QTimer::timeout, m_preview, &QPrintPreviewWidget::updatePreview);

	setUpDiagramList();
	setUpLayersTab();

	if (m_printer->outputFormat() == QPrinter::NativeFormat) //Print to physical printer
	{
		setWindowTitle(tr("Print preview", "window title"));
		auto print_button = new QPushButton(QET::Icons::DocumentPrint, tr("Print"));
		ui->m_button_box->addButton(print_button, QDialogButtonBox::ActionRole);
		connect(print_button, &QPushButton::clicked, this, &ProjectPrintWindow::print);
	}
	else	//export to pdf
	{
		setWindowTitle(tr("Export to PDF", "window title"));
		auto pdf_button = new QPushButton(QET::Icons::PDF, tr("Export in pdf"));
		ui->m_button_box->addButton(pdf_button, QDialogButtonBox::ActionRole);
		connect(pdf_button, &QPushButton::clicked, this, &ProjectPrintWindow::exportToPDF);
        auto svg_button = new QPushButton(QStringLiteral("Esporta in SVG"), this);
        svg_button->setToolTip(QStringLiteral("Esporta le pagine selezionate in SVG vettoriale"));
        ui->m_button_box->addButton(svg_button, QDialogButtonBox::ActionRole);
        connect(svg_button, &QPushButton::clicked, this, &ProjectPrintWindow::exportToSVG);
	}
	ui->m_component_info_cb->setVisible(m_printer->outputFormat() == QPrinter::PdfFormat);
	ui->m_embed_project_cb->setVisible(m_printer->outputFormat() == QPrinter::PdfFormat);
	ui->m_mark_jump_targets_cb->setVisible(m_printer->outputFormat() == QPrinter::PdfFormat);
	ui->m_bookmarks_cb->setVisible(m_printer->outputFormat() == QPrinter::PdfFormat);
	setUpLayerGroups();
	if (m_project) {
		const DrawingLayers::Set print_set = m_project->drawingLayers().forPrinting();
		m_active_print_layers = print_set;
		if (print_set != m_project->drawingLayers()) {
			m_project->loadFolios();
			++m_layer_revision;
			for (Diagram *folio : m_project->folios()) {
				DrawingLayers::applyTo(folio, print_set);
				m_folio_layer_revision.insert(folio, m_layer_revision);
			}
			m_layers_changed = true;
		}
	}

	auto exp = ExportProperties::defaultPrintProperties();
	ui->m_draw_border_cb->setChecked(exp.draw_border);
	ui->m_draw_titleblock_cb->setChecked(exp.draw_titleblock);
	ui->m_draw_terminal_cb->setChecked(exp.draw_terminals);
	ui->m_draw_terminal_names_cb->setChecked(exp.draw_terminal_names);
	ui->m_keep_conductor_color_cb->setChecked(exp.draw_colored_conductors);

	QSettings settings;
	ui->m_component_info_cb->setChecked(settings.value("print/default/componentinfo", false).toBool());
	ui->m_mark_jump_targets_cb->setChecked(settings.value("print/default/markjumptargets", false).toBool());
	ui->m_bookmarks_cb->setChecked(settings.value("print/default/bookmarks", false).toBool());
	ui->m_fit_in_page_cb->setChecked(settings.value("print/default/fitinpage", true).toBool());
	ui->m_use_full_page_cb->setChecked(settings.value("print/default/fullpage", false).toBool());
		//To scale is only for a project drawn in millimetres, where it is
		//the default.
	const bool mm_project = m_project->scale() == QETProject::Scale::Mm;
	ui->m_to_scale_cb->setVisible(mm_project);
	ui->m_to_scale_label->setVisible(mm_project);
		//The module M of the project is in the texts
	const QString module_mm = QString::number(m_project->moduleMm(), 'f', 1);
	ui->m_to_scale_cb->setText(ui->m_to_scale_cb->text().arg(module_mm));
	ui->m_to_scale_label->setText(ui->m_to_scale_label->text().arg(10).arg(module_mm));
	ui->m_to_scale_cb->setChecked(
		mm_project && settings.value("print/default/toscale", true).toBool());
	ui->m_centre_cb->setVisible(mm_project);
	ui->m_centre_label->setVisible(mm_project);
	ui->m_centre_cb->setChecked(settings.value("print/default/centre", true).toBool());
	updateScaleOptions();

	ui->m_date_cb->blockSignals(true);
	ui->m_date_cb->setDate(QDate::currentDate());
	ui->m_date_cb->blockSignals(false);

	m_backup_diagram_background_color = Diagram::background_color;
	Diagram::background_color = Qt::white;
}

/**
 * @brief ProjectPrintWindow::~ProjectPrintWindow
 */
ProjectPrintWindow::~ProjectPrintWindow()
{
	restoreProjectLayers();
	delete ui;
	delete m_printer;
	Diagram::background_color = m_backup_diagram_background_color;
}

void ProjectPrintWindow::closeEvent(QCloseEvent *event)
{
	restoreProjectLayers();
	Diagram::background_color = m_backup_diagram_background_color;
	QMainWindow::closeEvent(event);
}

void ProjectPrintWindow::restoreProjectLayers()
{
	if (m_preview_timer) {
		m_preview_timer->stop();
	}
	// Restore the folios' layer visibility to the project's actual settings
	if (m_layers_changed && m_project) {
		const DrawingLayers::Set &project_layers = m_project->drawingLayers();
		for (Diagram *folio : m_project->folios()) {
			if (folio && m_folio_layer_revision.contains(folio)) {
				DrawingLayers::applyTo(folio, project_layers);
			}
		}
		m_folio_layer_revision.clear();
		m_layers_changed = false;
	}
}

void ProjectPrintWindow::setUpLayersTab()
{
	if (!m_project) return;

	// Move the existing left sidebar ("Sheets to print") into Tab 0 of a QTabWidget
	QLayoutItem *left_item = ui->m_vertical_layout->takeAt(0);
	auto *tabs = new QTabWidget(this);
	tabs->setObjectName(QStringLiteral("m_print_sidebar_tabs"));
	tabs->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Expanding);

	auto *pages_tab = new QWidget(tabs);
	if (left_item && left_item->layout()) {
		QLayout *pages_layout = left_item->layout();
		pages_layout->setContentsMargins(4, 4, 4, 4);
		pages_tab->setLayout(pages_layout);
	}
	ui->label_3->setVisible(false);
	tabs->addTab(pages_tab, tr("Sheets to print"));

	// Tab 1: Layers (shows every layer with Show and Print checkmarks)
	auto *layers_tab = new QWidget(tabs);
	auto *layers_layout = new QVBoxLayout(layers_tab);
	layers_layout->setContentsMargins(4, 4, 4, 4);

	m_print_layers_table = new QTableWidget(0, 3, layers_tab);
	m_print_layers_table->setObjectName(QStringLiteral("m_print_layers_table"));
	m_print_layers_table->setHorizontalHeaderLabels({tr("Layer"), tr("Show"), tr("Print")});
	m_print_layers_table->verticalHeader()->setVisible(false);
	m_print_layers_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
	m_print_layers_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	m_print_layers_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
	m_print_layers_table->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_print_layers_table->setSelectionMode(QAbstractItemView::SingleSelection);
	m_print_layers_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	m_print_layers_table->setAlternatingRowColors(true);
	layers_layout->addWidget(m_print_layers_table, 1);

	auto *check_all_layers = new QPushButton(tr("Check all"), layers_tab);
	auto *uncheck_all_layers = new QPushButton(tr("Uncheck all"), layers_tab);
	layers_layout->addWidget(check_all_layers);
	layers_layout->addWidget(uncheck_all_layers);

	tabs->addTab(layers_tab, tr("Layers"));
	ui->m_vertical_layout->insertWidget(0, tabs);

	syncLayersTab(m_project->drawingLayers());

	connect(m_print_layers_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
		if (!m_syncing_layers_tab && item && (item->column() == 1 || item->column() == 2)) {
			applySelectedPrintLayers();
		}
	});
	connect(check_all_layers, &QPushButton::clicked, this, [this]() {
		if (!m_print_layers_table) return;
		m_syncing_layers_tab = true;
		for (int r = 0; r < m_print_layers_table->rowCount(); ++r) {
			if (auto *show_it = m_print_layers_table->item(r, 1)) show_it->setCheckState(Qt::Checked);
			if (auto *print_it = m_print_layers_table->item(r, 2)) print_it->setCheckState(Qt::Checked);
		}
		m_syncing_layers_tab = false;
		applySelectedPrintLayers();
	});
	connect(uncheck_all_layers, &QPushButton::clicked, this, [this]() {
		if (!m_print_layers_table) return;
		m_syncing_layers_tab = true;
		for (int r = 0; r < m_print_layers_table->rowCount(); ++r) {
			if (auto *print_it = m_print_layers_table->item(r, 2)) print_it->setCheckState(Qt::Unchecked);
		}
		m_syncing_layers_tab = false;
		applySelectedPrintLayers();
	});
}

void ProjectPrintWindow::syncLayersTab(const DrawingLayers::Set &set)
{
	if (!m_print_layers_table) return;
	m_syncing_layers_tab = true;
	m_print_layers_table->setRowCount(0);
	for (const DrawingLayers::Layer &l : set.layers) {
		const int row = m_print_layers_table->rowCount();
		m_print_layers_table->insertRow(row);

		const QString label = l.description.isEmpty()
			? l.name
			: QStringLiteral("%1 - %2").arg(l.name, l.description);
		auto *name_item = new QTableWidgetItem(label);
		name_item->setData(Qt::UserRole, l.name);
		name_item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
		if (l.color.isValid()) {
			QPixmap pm(12, 12);
			pm.fill(l.color);
			name_item->setIcon(QIcon(pm));
		}
		m_print_layers_table->setItem(row, 0, name_item);

		auto *show_item = new QTableWidgetItem();
		show_item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
		show_item->setCheckState(l.visible ? Qt::Checked : Qt::Unchecked);
		m_print_layers_table->setItem(row, 1, show_item);

		auto *print_item = new QTableWidgetItem();
		print_item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
		print_item->setCheckState(l.printable ? Qt::Checked : Qt::Unchecked);
		m_print_layers_table->setItem(row, 2, print_item);
	}
	m_syncing_layers_tab = false;
}

void ProjectPrintWindow::applySelectedPrintLayers()
{
	if (!m_project || !m_print_layers_table) return;
	DrawingLayers::Set set = m_project->drawingLayers();
	for (int r = 0; r < m_print_layers_table->rowCount(); ++r) {
		QTableWidgetItem *name_item = m_print_layers_table->item(r, 0);
		QTableWidgetItem *show_item = m_print_layers_table->item(r, 1);
		QTableWidgetItem *print_item = m_print_layers_table->item(r, 2);
		if (!name_item || !show_item || !print_item) continue;
		const QString name = name_item->data(Qt::UserRole).toString();
		const bool shown = (show_item->checkState() == Qt::Checked);
		const bool printable = (print_item->checkState() == Qt::Checked);
		for (DrawingLayers::Layer &l : set.layers) {
			if (l.name == name) {
				l.visible = shown;
				l.printable = printable;
				break;
			}
		}
	}
	m_active_print_layers = set.forPrinting();
	++m_layer_revision;
	m_layers_changed = true;
	schedulePreviewUpdate();
}

void ProjectPrintWindow::applyPendingPrintLayers(const QList<Diagram *> &diagrams)
{
	if (!m_layers_changed || m_layer_revision == 0) return;
	for (Diagram *folio : diagrams) {
		if (!folio) continue;
		if (m_folio_layer_revision.value(folio, 0) != m_layer_revision) {
			DrawingLayers::applyTo(folio, m_active_print_layers);
			m_folio_layer_revision.insert(folio, m_layer_revision);
		}
	}
}

void ProjectPrintWindow::schedulePreviewUpdate()
{
	if (m_preview_timer) {
		m_preview_timer->start();
	} else if (m_preview) {
		m_preview->updatePreview();
	}
}

void ProjectPrintWindow::flushPendingPreviewChanges()
{
	if (m_preview_timer && m_preview_timer->isActive()) {
		m_preview_timer->stop();
	}
	applyPendingPrintLayers(selectedDiagram());
}

/**
 * @brief ProjectPrintWindow::setUpLayerGroups
 * The layer groups of the project to choose from, for this print only;
 * shown when the project has some.
 */
void ProjectPrintWindow::setUpLayerGroups()
{
	const auto &groups = m_project->drawingLayers().groups;
	if (groups.isEmpty()) return;
	m_layer_group_cb = new QComboBox(this);
	m_layer_group_cb->setObjectName(QStringLiteral("m_layer_group_cb"));
	m_layer_group_cb->addItem(tr("Layers as shown"));
	for (const auto &group : groups) m_layer_group_cb->addItem(group.name);
	ui->verticalLayout->addWidget(m_layer_group_cb);
	connect(m_layer_group_cb, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
		m_project->loadFolios();
		DrawingLayers::Set set = m_project->drawingLayers();
		if (index > 0) set = set.showing(set.groups.at(index - 1));
		syncLayersTab(set);
		const DrawingLayers::Set print_set = set.forPrinting();
		m_active_print_layers = print_set;
		++m_layer_revision;
		for (Diagram *folio : m_project->folios()) {
			DrawingLayers::applyTo(folio, print_set);
			m_folio_layer_revision.insert(folio, m_layer_revision);
		}
		m_layers_changed = true;
		schedulePreviewUpdate();
	});
}

/**
 * @brief ProjectPrintWindow::printToScale
 * @return true if the sheets are printed to scale (10 px = M): only
 * for a project drawn in millimetres, and when the option is checked.
 */
bool ProjectPrintWindow::printToScale() const
{
	return m_project->scale() == QETProject::Scale::Mm
		&& ui->m_to_scale_cb->isChecked();
}

/**
 * @brief ProjectPrintWindow::printToScalePxPerMm
 * @return the project's pixels per millimetre (QETProject::pxPerMm())
 * when the sheets are printed to scale, else 0
 */
qreal ProjectPrintWindow::printToScalePxPerMm() const
{
	return printToScale() ? m_project->paperPxPerMm() : 0;
}

/**
 * @brief ProjectPrintWindow::fitInPage
 * @return true if each sheet is fitted to one page. To scale takes over
 * from it.
 */
bool ProjectPrintWindow::fitInPage() const
{
	return !printToScale() && ui->m_fit_in_page_cb->isChecked();
}

/**
 * @brief ProjectPrintWindow::centreOnSheet
 * @return true if a sheet printed to scale is centred on its page, and a
 * PDF written to scale has pages of A sizes (QetPrint::folioPageLayout())
 */
bool ProjectPrintWindow::centreOnSheet() const
{
	return printToScale() && ui->m_centre_cb->isChecked();
}

/**
 * @brief ProjectPrintWindow::updateScaleOptions
 * Fit to page does not apply while printing to scale, centring only then.
 */
void ProjectPrintWindow::updateScaleOptions()
{
	ui->m_fit_in_page_cb->setEnabled(!printToScale());
	ui->m_centre_cb->setEnabled(printToScale());
}

/**
 * @brief ProjectPrintWindow::requestPaint
 * @param slot called when m_preview emit paintRequested
 */
void ProjectPrintWindow::requestPaint()
{
		//The printer keeps its own resolution: QetPrint::render() keeps the
		//texts in proportion, and a lower one made Windows round every
		//line to a screen pixel (#1596).

	if (!m_project->folios().count()) {
		return;
	}

	// Build diagram -> first physical PDF page number map (1-based)
	// Must be done before the print loop since page numbers depend on order
	QMap<Diagram*, int> diagramPageMap;
	m_outline.clear();
	{
		int pageNum = 1;
		for (auto diagram : selectedDiagram()) {
			diagramPageMap.insert(diagram, pageNum);
			m_outline << qMakePair(pageNum - 1, PdfLinks::outlineTitle(diagram));
			// Each diagram may span multiple pages if not fit_page
			if (!fitInPage()) {
				auto option = exportProperties();
				bool full_page = m_printer->fullPage();
				int h = horizontalPagesCount(diagram, option, full_page);
				int v = verticalPagesCount(diagram, option, full_page);
				pageNum += h * v;
			} else {
				pageNum += 1;
			}
		}
	}

	// A PDF export turns each page to its folio's orientation (#1480): a
	// portrait folio gets a portrait page instead of being shrunk onto a
	// landscape one. Only the real export, with one page per folio: the
	// preview draws every page at one paper size, and only Qt's PDF engine
	// accepts a new page layout once printing has started.
	const bool per_folio_orientation = m_printing
		&& m_printer->outputFormat() == QPrinter::PdfFormat
		&& fitInPage();
	const auto chosen_orientation = m_printer->pageLayout().orientation();
		//A PDF written to scale has a page the size of each folio
	const bool per_folio_page = pagePerFolio();
	const QPageLayout chosen_layout = m_printer->pageLayout();
	const auto diagrams = selectedDiagram();
	applyPendingPrintLayers(diagrams);
	if (per_folio_orientation && !diagrams.isEmpty()) {
		setOrientationForDiagram(diagrams.first());
	}
	if (per_folio_page && !diagrams.isEmpty()) {
		setPageForFolio(diagrams.first());
	}

	bool first = true;
	QPainter painter(m_printer);
	int annotIndex = 0;

	// A real PDF export uses the QPdfEngine; the on-screen preview uses a
	// preview paint engine. We only post-process when actually writing a PDF.
	const bool pdfExport =
		(m_printer->outputFormat() == QPrinter::PdfFormat)
		&& (dynamic_cast<QPdfEngine*>(painter.paintEngine()) != nullptr);
// plc-user: added because of "Warning: unused variable 'pdfExport'":
// should be fixed by original author by evaluating function-result!
	(void)pdfExport;

	for (auto diagram : diagrams)
	{
		if (first) {
			first = false;
		} else {
			if (per_folio_orientation) {
				setOrientationForDiagram(diagram);
			}
			if (per_folio_page) {
				setPageForFolio(diagram);
			}
			m_printer->newPage();
		}
		printDiagram(diagram, fitInPage(), &painter, m_printer, diagramPageMap, annotIndex);
	}

	if (per_folio_orientation) {
		m_printer->setPageOrientation(chosen_orientation);
	}
	if (per_folio_page) {
		m_printer->setPageLayout(chosen_layout);
	}

	// Note: do NOT call painter.end() or pdfConvertUriToGoTo() here.
	// We are inside the paintRequested slot: the QPrintPreviewWidget still
	// owns the paint cycle.  On macOS arm64 (Metal/CALayer compositor),
	// closing the QPainter manually inside this slot leaves the backing
	// store in an undefined state, producing a black screen after export.
	// pdfConvertUriToGoTo() is deferred to print() via QTimer::singleShot(0).
}

/**
 * @brief ProjectPrintWindow::pagePerFolio
 * @return true while a PDF file is written to scale: each page is then the
 * size of its folio, drawn 1:1, instead of tiles of the paper chosen. A
 * physical printer has paper of its own and keeps tiling.
 */
bool ProjectPrintWindow::pagePerFolio() const
{
	return m_printing
		&& m_printer->outputFormat() == QPrinter::PdfFormat
		&& printToScale();
}

/**
 * @brief ProjectPrintWindow::pageLayoutForFolio
 * @param diagram
 * @return the page @diagram is printed on when a PDF is written to scale:
 * as large as the folio on paper, at the pixels per millimetre of the
 * project, without margins. As the command line export does, a folio wider
 * than high is a landscape page.
 */
QPageLayout ProjectPrintWindow::pageLayoutForFolio(Diagram *diagram) const
{
	return QetPrint::folioPageLayout(
		diagramRect(diagram, exportProperties()).size(),
		printToScalePxPerMm(), centreOnSheet());
}

/**
 * @brief ProjectPrintWindow::pageLayoutOf
 * @param diagram
 * @return the page @diagram is printed on: a page of its own in a PDF
 * written to scale, else the paper of the printer
 */
QPageLayout ProjectPrintWindow::pageLayoutOf(Diagram *diagram) const
{
	if (!pagePerFolio())
		return m_printer->pageLayout();
	QPageLayout layout = pageLayoutForFolio(diagram);
	layout.setMode(m_printer->pageLayout().mode());
	return layout;
}

/**
 * @brief ProjectPrintWindow::folioRectOnPage
 * @param diagram : a folio printed to scale on one page
 * @return where @diagram is drawn on its page, in the device pixels of the
 * printer: centred (QetPrint::folioRectOnPage()) if centreOnSheet(), else
 * at the top left
 */
QRectF ProjectPrintWindow::folioRectOnPage(Diagram *diagram) const
{
	const QSizeF folio = QRectF(diagramRect(diagram, exportProperties())).size();
	const qreal px_per_mm = printToScalePxPerMm();
	const int resolution = m_printer->resolution();
	if (!centreOnSheet())
		return QRectF(QPointF(),
			      folio * QetPrint::pixelsPerUnit(resolution, px_per_mm));
	return QetPrint::folioRectOnPage(folio, pageLayoutOf(diagram),
					 resolution, px_per_mm);
}

/**
 * @brief ProjectPrintWindow::setPageForFolio
 * Make the next page as large as @diagram on paper, see pageLayoutForFolio().
 * @param diagram
 */
void ProjectPrintWindow::setPageForFolio(Diagram *diagram)
{
	m_printer->setPageLayout(pageLayoutForFolio(diagram));
}

/**
 * @brief ProjectPrintWindow::setOrientationForDiagram
 * Turn the next page to portrait or landscape, as @diagram is drawn.
 * @param diagram
 */
void ProjectPrintWindow::setOrientationForDiagram(Diagram *diagram)
{
	const QRect rect = diagramRect(diagram, exportProperties());
	m_printer->setPageOrientation(rect.height() > rect.width()
									  ? QPageLayout::Portrait
									  : QPageLayout::Landscape);
}

/**
 * @brief ProjectPrintWindow::printDiagram
 * Print @diagram on the @printer
 * @param diagram
 * @param fit_page
 * @param printer
 */
void ProjectPrintWindow::printDiagram(Diagram *diagram, bool fit_page, QPainter *painter, QPrinter *printer, const QMap<Diagram*, int> &diagramPageMap, int &annotIndex)
{

	////Prepare the print////
	// Deselect all
	diagram->deselectAll();
	// Disable focus flags
	QList<QGraphicsItem *> focusable_items;
	for (auto qgi : diagram->items()) {
		if (qgi->flags() & QGraphicsItem::ItemIsFocusable) {
			focusable_items << qgi;
			qgi->setFlag(QGraphicsItem::ItemIsFocusable, false);
		}
	}
	// Disable interaction
	for (auto view : diagram->views()) {
		view->setInteractive(false);
	}
	auto option = exportProperties();
	saveReloadDiagramParameters(diagram, option, true);
	////Prepare end////


	auto full_page = printer->fullPage();
	const qreal px_per_mm = printToScalePxPerMm();
	auto diagram_rect = QRectF(diagramRect(diagram, option));
    // A null painter is used only by the SVG export. Share the same
    // source rectangles, target rectangles and tiling as print preview.
    const auto renderPage = [&](const QRectF &target, const QRectF &source) {
        if (painter) {
            QetPrint::render(diagram, painter, target, source);
        } else if (m_svg_export_error.isEmpty()) {
            if (!writeSvgPage(diagram, printer, target, source))
                m_svg_export_error = QStringLiteral("Impossibile scrivere una pagina SVG.");
        }
    };
    if (fit_page) {
        const auto page = printer->pageLayout();
        const QRect deviceRect = full_page
            ? page.fullRectPixels(printer->resolution())
            : page.paintRectPixels(printer->resolution());
        const QSize deviceSize = painter
            ? QSize(painter->device()->width(), painter->device()->height())
            : deviceRect.size();
        renderPage(QRectF(QPointF(), QSizeF(deviceSize)), diagram_rect);
	} else {
			//Print on one or several pages, tiled in folio coordinates
			//like the page count: device pixels grow with the printer's
			//resolution, the folio and its printed size do not.
		QSizeF page_size = QetPrint::pageSizeInDrawingUnits(
					     printer->pageLayout(), full_page, px_per_mm);
			//The page of a PDF written to scale is the folio itself, to
			//the rounding of the page size: draw all of it
		if (pagePerFolio())
			page_size = diagram_rect.size();
		const int h_pages_count = horizontalPagesCount(diagram, option, full_page);
		const int v_pages_count = verticalPagesCount(diagram, option, full_page);
		const qreal pixels_per_unit = QetPrint::pixelsPerUnit(
					printer->resolution(), px_per_mm);

			//To scale on one page: where on it, centred or at the top left
		const bool one_page = px_per_mm > 0
			&& h_pages_count == 1 && v_pages_count == 1;
		bool first_ = true;
		for (int i = 0 ; i < v_pages_count ; ++i) {
			for (int j = 0 ; j < h_pages_count ; ++j) {
				if (first_)
                    first_ = false;
                else if (painter)
                    printer->newPage();
				const QPointF offset(j * page_size.width(), i * page_size.height());
				const QSizeF size(
					qMin(page_size.width(),  diagram_rect.width()  - offset.x()),
					qMin(page_size.height(), diagram_rect.height() - offset.y()));
				const QRectF target = one_page
					? folioRectOnPage(diagram)
					: QRectF(QPointF(), size * pixels_per_unit);
				renderPage(target, QRectF(diagram_rect.topLeft() + offset, size));
			}
		}
	}

	////Inject PDF cross-reference links////
		//Printed to scale, a folio that needs no more than one page is drawn
		//at one fixed scale, at the top left or centred, so its links can
		//be placed like those of a folio fitted to its page. A folio tiled
		//over several pages gets none: a link rectangle cannot be split
		//over the pages, nor can the frame a link zooms to.
	const auto tiledPages = [&](Diagram *dg) {
		return horizontalPagesCount(dg, exportProperties(), full_page)
			* verticalPagesCount(dg, exportProperties(), full_page);
	};
		//Only to scale: a pixel project printed without fitting keeps no
		//links, exactly as before
	const bool links_wanted = fit_page
		|| (px_per_mm > 0 && tiledPages(diagram) == 1);
	if (painter && printer->outputFormat() == QPrinter::PdfFormat && links_wanted) {
		auto *pdfEngine = dynamic_cast<QPdfEngine*>(painter->paintEngine());
		if (pdfEngine) {

			// QGraphicsScene::render() fait save()/restore() : worldTransform()
			// est revenu a l'identite ici. On reconstruit DONC explicitement la
			// transform appliquee par :
			//   diagram->render(painter, QRectF(), diagram_rect, KeepAspectRatio)
			// cible vide => taille du device ; source = diagram_rect ; centre.
			// The target render() used for an empty one: the device's
			// size. Not painter->viewport(), which is set once when the
			// painter opens and misses a page turned since (#1480).
			const QRectF target(0, 0, painter->device()->width(),
								painter->device()->height());
			const QRectF source = QRectF(diagram_rect); // meme source que render()

			// render() ANCRE en haut-gauche (pas de centrage) :
			//   translate(target.topLeft) . scale(s,s) . translate(-source.topLeft)
			// On reproduit EXACTEMENT ca — surtout PAS de (target-source*s)/2.
			// To scale, the folio at the fixed scale of the printed unit,
			// where it was drawn on its page: at the top left or centred.
			const QTransform fit = fit_page                // scene -> pixels device
				? PdfLinks::fitToPage(source, target)
				: PdfLinks::fitToPage(source, folioRectOnPage(diagram));

			// IMPORTANT : QPdfEngine::drawHyperlink() applique lui-meme
			// pageMatrix() (echelle 72/resolution + inversion de Y + marges).
			// On lui passe donc le rectangle en PIXELS DEVICE, sans aucune
			// conversion en points ni flip de notre cote.
			const QRectF pageBounds(0, 0, target.width(), target.height());

			// ---- Device-pixels -> PDF points, replicating QPdfEnginePrivate::pageMatrix()
			// (same geometry for every page: same printer, page size and margins). ----
			const qreal pt_scale = 72.0 / printer->resolution();
			const qreal fullH_pt = printer->pageLayout().fullRectPoints().height();
			const bool  fullPageMode =
				(printer->pageLayout().mode() == QPageLayout::FullPageMode);
			const QRect paintPx =
				printer->pageLayout().paintRectPixels(printer->resolution());
			auto devToPdf = [=](const QPointF &d) -> QPointF {
				qreal dx = d.x(), dy = d.y();
				if (!fullPageMode) { dx += paintPx.left(); dy += paintPx.top(); }
				return QPointF(pt_scale * dx, fullH_pt - pt_scale * dy);
			};
				//With one page per folio, a link's target is on a page of
				//its own, as high as its folio: the Y flip and the margins
				//are those of that page, not of the one the link is on
			const bool own_pages = pagePerFolio();
			const QPageLayout::Mode page_mode = printer->pageLayout().mode();
			const int resolution = printer->resolution();
			auto devToPdfOf = [=](Diagram *dg) -> std::function<QPointF(const QPointF &)> {
				QPageLayout layout = pageLayoutForFolio(dg);
				layout.setMode(page_mode);
				return PdfLinks::devToPdfOnPage(layout, resolution);
			};

			PdfLinks::PageGeometry geom;
			geom.sceneToDevice = fit;
			geom.target        = target;
			geom.pageBounds    = pageBounds;
			geom.devToPdf      = devToPdf;
			if (own_pages)
				geom.devToPdfOf = devToPdfOf;
			geom.sourceRectOf  = [this](Diagram *dg) {
				return QRectF(diagramRect(dg, exportProperties()));
			};
				//Where another folio, the target of a link, sits on its
				//page: not framed when it is tiled over several pages
			geom.sceneToDeviceOf = [this, fit_page, target, tiledPages](Diagram *dg, QTransform *out) {
				const QRectF src = QRectF(diagramRect(dg, exportProperties()));
				if (src.width() <= 0.0 || src.height() <= 0.0) return false;
				if (fit_page) {
					*out = PdfLinks::fitToPage(src, target);
					return true;
				}
				if (tiledPages(dg) != 1)
					return false;
				*out = PdfLinks::fitToPage(src, folioRectOnPage(dg));
				return true;
			};
			PdfLinks::injectCrossRefLinks(
				pdfEngine, diagram, geom, diagramPageMap,
				printer->outputFileName());

			////Collect component info for popup annotations////
			if (ui->m_component_info_cb->isChecked()) {
				for (auto *item : diagram->items()) {
					auto *el = qgraphicsitem_cast<Element*>(item);
					if (!el) continue;

					// Skip reports and slaves
					auto lt = el->linkType();
					if (lt & Element::AllReport) continue;
					if (lt == Element::Slave) continue;

					auto info = el->elementInformations();
					if (info.count() == 0) continue;

					// Build info text
					QStringList lines;
					for (const auto &key : {QStringLiteral("label"),
											 QStringLiteral("manufacturer"),
											 QStringLiteral("designation"),
											 QStringLiteral("description")}) {
						if (info.contains(key) && !info.value(key).toString().isEmpty())
							lines << QETInformation::translatedInfoKey(key) + ": " + info.value(key).toString();
					}
					for (const QString &key : info.keys()) {
						if (key == "formula" || key == QETInformation::ELMT_FORMULA_ID) continue;
						QString translated = QETInformation::translatedInfoKey(key);
						if (lines.contains(translated + ": " + info.value(key).toString())) continue;
						if (info.value(key).toString().isEmpty()) continue;
						lines << translated + ": " + info.value(key).toString();
					}
					if (lines.isEmpty()) continue;

					// Compute element rect in device pixels
					QRectF elemScene = el->mapRectToScene(el->boundingRect());
					QRectF devRect = fit.mapRect(elemScene);

					PdfLinks::ComponentInfo ci;
					ci.contents = lines.join("\n");
					m_componentInfoList.append(ci);

					// Create a link annotation as placeholder — post-processing
					// will convert it to an invisible text annotation with the actual content
					pdfEngine->drawHyperlink(devRect, QUrl(QString("http://componentinfo.local/%1").arg(annotIndex++)));
				}
			}
			////Component info end////
		}
	}
	////PDF links end////

	////Print is finished, restore diagram and graphics item properties
	for (auto view : diagram->views()) {
		view->setInteractive(true);
	}
	for (auto qgi : focusable_items) {
		qgi->setFlag(QGraphicsItem::ItemIsFocusable, true);
	}
	saveReloadDiagramParameters(diagram, option, false);
}

/**
 * @brief ProjectPrintWindow::diagramRect
 * @param diagram
 * @param option
 * @return The rectangle of diagram to be printed
 */
QRect ProjectPrintWindow::diagramRect(Diagram *diagram, const ExportProperties &option) const
{
	auto diagram_rect = diagram->border_and_titleblock.borderAndTitleBlockRect();
	if (!option.draw_titleblock) {
		auto titleblock_rect = diagram->border_and_titleblock.titleBlockRect();
		if (diagram->border_and_titleblock.titleBlockEdge() == Qt::BottomEdge)
			diagram_rect.setHeight(diagram_rect.height() - titleblock_rect.height());
		else
			diagram_rect.setWidth(diagram_rect.width() - titleblock_rect.width());
	}

		//Adjust the border of diagram to 1px (width of the line)
	diagram_rect.adjust(0,0,1,1);

	return (diagram_rect.toAlignedRect());
}

/**
 * @brief ProjectPrintWindow::horizontalPagesCount
 * @param diagram : diagram to print
 * @param option : option used to render
 * @param full_page : full page or not
 * @return The width of the "poster" in number of page for print the diagram
 * with the orientation and the paper format used by the actual printer
 */
int ProjectPrintWindow::horizontalPagesCount(
		Diagram *diagram, const ExportProperties &option, bool full_page) const
{
	if (pagePerFolio())
		return 1;
	const QSizeF printable_area = QetPrint::pageSizeInDrawingUnits(
					      m_printer->pageLayout(), full_page,
					      printToScalePxPerMm());
	const QRect diagram_rect = diagramRect(diagram, option);
	if (printable_area.width() <= 0)
		return(1);

	int h_pages_count = qMax(1, int(ceil(qreal(diagram_rect.width()) / printable_area.width())));
	return(h_pages_count);
}

/**
 * @brief ProjectPrintWindow::verticalPagesCount
 * @param diagram : diagram to print
 * @param option : option used to render
 * @param full_page : full page or not
 * @return The height of the "poster" in number of pages for print the diagram
 * with the orientation and paper format used by the actual printer
 */
int ProjectPrintWindow::verticalPagesCount(
		Diagram *diagram, const ExportProperties &option, bool full_page) const
{
	if (pagePerFolio())
		return 1;
	const QSizeF printable_area = QetPrint::pageSizeInDrawingUnits(
					      m_printer->pageLayout(), full_page,
					      printToScalePxPerMm());
	const QRect diagram_rect = diagramRect(diagram, option);
	if (printable_area.height() <= 0)
		return(1);

	int v_pages_count = qMax(1, int(ceil(qreal(diagram_rect.height()) / printable_area.height())));
	return(v_pages_count);
}

ExportProperties ProjectPrintWindow::exportProperties() const
{
	ExportProperties exp;
	exp.draw_border             = ui->m_draw_border_cb->isChecked();
	exp.draw_titleblock         = ui->m_draw_titleblock_cb->isChecked();
	exp.draw_terminals          = ui->m_draw_terminal_cb->isChecked();
	exp.draw_terminal_names     = ui->m_draw_terminal_names_cb->isChecked();
	exp.draw_colored_conductors = ui->m_keep_conductor_color_cb->isChecked();
	exp.draw_grid = false;
	exp.draw_guides = false;

	return exp;
}

void ProjectPrintWindow::setUpDiagramList()
{
	auto layout = new QVBoxLayout();
	auto widget = new QWidget();
	widget->setLayout(layout);
	widget->setMinimumSize(170, 0);
	widget->setMaximumSize(470, 10000);
	widget->setSizePolicy(QSizePolicy(QSizePolicy::Minimum, QSizePolicy::Minimum));
	ui->m_diagram_list->setWidget(widget);

	for (auto diagram : m_project->diagrams())
	{
		auto title = diagram->title();
		if (title.isEmpty()) {
			title = tr("Untitled sheet");
		}

		auto checkbox = new QCheckBox(title);
		checkbox->setSizePolicy(QSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum));
		checkbox->setChecked(true);
		layout->addWidget(checkbox, 0, Qt::AlignLeft | Qt::AlignTop);
		connect(checkbox, &QCheckBox::clicked, this, &ProjectPrintWindow::schedulePreviewUpdate);
		m_diagram_list_hash.insert(diagram, checkbox);
	}
	layout->addStretch();
}

QString ProjectPrintWindow::settingsSectionName(const QPrinter *printer)
{
	QPrinter::OutputFormat printer_format = printer -> outputFormat();
	if (printer_format == QPrinter::NativeFormat) {
		return(printer -> printerName().replace(" ", "_"));
	} else if (printer_format == QPrinter::PdfFormat) {
		return("QET_PDF_Printing");
	}
	return(QString());
}

void ProjectPrintWindow::loadPageSetupForCurrentPrinter()
{
	QSettings settings;
	QString	  printer_section = settingsSectionName(m_printer);

	while (! settings.group().isEmpty()) settings.endGroup();
	settings.beginGroup("printers");
	if (! settings.childGroups().contains(printer_section))
	{
		settings.endGroup();
		return;
	}

	settings.beginGroup(printer_section);

	if (settings.contains("orientation"))
	{
		QString value = settings.value("orientation", "landscape").toString();
		m_printer->setPageOrientation(
			value == "landscape" ? QPageLayout::Landscape :
								   QPageLayout::Portrait);
	}
	if (settings.contains("papersize"))
	{
		int value = settings.value("papersize", QPageSize::A4).toInt();
		if (value == QPageSize::Custom)
		{
			bool w_ok, h_ok;
			int	 w = settings.value("customwidthmm", -1).toInt(&w_ok);
			int	 h = settings.value("customheightmm", -1).toInt(&h_ok);
			if (w_ok && h_ok && w != -1 && h != -1)
			{
				m_printer->setPageSize(QPageSize(
					QSizeF(w, h),
					QPageSize::Millimeter,
					"Custom",
					QPageSize::FuzzyMatch));
			}
		}
		else if (value < QPageSize::Custom)
		{
			QPageSize var;
			var.id(value);
			m_printer->setPageSize(var);
		}
	}

	qreal margins[4];
	margins[0] = m_printer->pageLayout().margins().left();
	margins[1] = m_printer->pageLayout().margins().top();
	margins[2] = m_printer->pageLayout().margins().right();
	margins[3] = m_printer->pageLayout().margins().bottom();
	QStringList margins_names(
		QStringList() << "left"
					  << "top"
					  << "right"
					  << "bottom");
	for (int i = 0; i < 4; ++i)
	{
		bool  conv_ok;
		qreal value = settings.value("margin" + margins_names.at(i), -1.0)
						  .toReal(&conv_ok);
		if (conv_ok && value != -1.0) margins[i] = value;
	}
	m_printer->setPageMargins(
		QMarginsF(margins[0], margins[1], margins[2], margins[3]),
		QPageLayout::Millimeter);

	m_printer->setFullPage(
		settings.value("fullpage", "false").toString() == "true");

	settings.endGroup();
	settings.endGroup();
}

void ProjectPrintWindow::savePrintProperties()
{
	QSettings settings;
	exportProperties().toSettings(settings, "print/default");
	settings.setValue("print/default/componentinfo", ui->m_component_info_cb->isChecked());
	settings.setValue("print/default/markjumptargets", ui->m_mark_jump_targets_cb->isChecked());
	settings.setValue("print/default/bookmarks", ui->m_bookmarks_cb->isChecked());
	settings.setValue("print/default/fitinpage", ui->m_fit_in_page_cb->isChecked());
	if (m_project->scale() == QETProject::Scale::Mm) {
		settings.setValue("print/default/toscale", ui->m_to_scale_cb->isChecked());
		settings.setValue("print/default/centre", ui->m_centre_cb->isChecked());
	}
	settings.setValue("print/default/fullpage", ui->m_use_full_page_cb->isChecked());
	settings.sync();
}

void ProjectPrintWindow::savePageSetupForCurrentPrinter()
{
	QSettings settings;
	QString printer_section = settingsSectionName(m_printer);

	while (!settings.group().isEmpty()) settings.endGroup();
	settings.beginGroup("printers");
	settings.beginGroup(printer_section);

	settings.setValue(
		"orientation",
		m_printer->pageLayout().orientation() == QPageLayout::Portrait ?
			"portrait" :
			"landscape");
	settings.setValue(
		"papersize",
		int(m_printer->pageLayout().pageSize().id()));
	if (m_printer->pageLayout().pageSize().id() == QPageSize::Custom)
	{
		QSizeF size =
			m_printer->pageLayout().pageSize().size(QPageSize::Millimeter);
		settings.setValue("customwidthmm", size.width());
		settings.setValue("customheightmm", size.height());
	}
	else
	{
		settings.remove("customwidthmm");
		settings.remove("customheightmm");
	}
	settings.setValue("marginleft", m_printer->pageLayout().margins().left());
	settings.setValue("margintop", m_printer->pageLayout().margins().top());
	settings.setValue("marginright", m_printer->pageLayout().margins().right());
	settings.setValue(
		"marginbottom",
		m_printer->pageLayout().margins().bottom());
	settings.setValue("fullpage", m_printer->fullPage() ? "true" : "false");
	settings.endGroup();
	settings.endGroup();
	settings.sync();
}

/**
 * @brief ProjectPrintWindow::saveReloadDiagramParameters
 * Save or restore the parameter of @diagram
 * @param diagram
 * @param options
 * @param save
 */
void ProjectPrintWindow::saveReloadDiagramParameters(Diagram *diagram, const ExportProperties &options, bool save)
{
	static ExportProperties state_exportProperties;

	if (save) {
		state_exportProperties = diagram -> applyProperties(options);
	} else {
		diagram -> applyProperties(state_exportProperties);
	}
}

QList<Diagram *> ProjectPrintWindow::selectedDiagram() const
{
	QList<Diagram *> selected_diagram;
	for (auto diagram : m_project->diagrams()) {
		auto cb = m_diagram_list_hash[diagram];
		if (cb && cb->isChecked()) {
			selected_diagram << diagram;
		}
	}

	return selected_diagram;
}

void ProjectPrintWindow::exportToPDF()
{
	auto file_name = QFileDialog::getSaveFileName(this, tr("Export as : "), m_printer->outputFileName(), tr("File (*.pdf)"));
	if (file_name.isEmpty()) {
		return;
	}
	m_printer->setOutputFileName(file_name);
	m_printer->setOutputFormat(QPrinter::PdfFormat);
	print();
}


// Export the same geometry used by print preview to standard SVG files.
void ProjectPrintWindow::exportToSVG()
{
    if (!m_project || m_printing || !m_svg_export_dir.isEmpty())
        return;

    flushPendingPreviewChanges();
    const auto diagrams = selectedDiagram();
    if (diagrams.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Esporta in SVG"),
                                 QStringLiteral("Selezionare almeno un foglio."));
        return;
    }
    if (!QETDiagramEditor::confirmOutsideSheet(this, diagrams))
        return;

    const QString destination = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Cartella di destinazione SVG"), m_project->currentDir());
    if (destination.isEmpty())
        return;

    // Unique output directory: never overwrite existing SVG files.
    QTemporaryDir output(QDir(destination).filePath(QStringLiteral("QElectroTech_SVG_XXXXXX")));
    if (!output.isValid()) {
        QMessageBox::warning(this, QStringLiteral("Esporta in SVG"), output.errorString());
        return;
    }

    applyPendingPrintLayers(diagrams);
    m_svg_export_dir = output.path();
    m_svg_export_error.clear();
    m_svg_page = 0;
    const QMap<Diagram *, int> noLinks;
    int annotationIndex = 0;
    for (auto *diagram : diagrams) {
        printDiagram(diagram, fitInPage(), nullptr, m_printer, noLinks, annotationIndex);
        if (!m_svg_export_error.isEmpty())
            break;
    }

    m_svg_export_dir.clear();
    if (!m_svg_export_error.isEmpty() || m_svg_page == 0) {
        QMessageBox::warning(this, QStringLiteral("Esporta in SVG"),
            m_svg_export_error.isEmpty() ? QStringLiteral("Nessuna pagina esportata.") : m_svg_export_error);
        return;
    }
    output.setAutoRemove(false);
    QMessageBox::information(this, QStringLiteral("Esporta in SVG"),
        QStringLiteral("%1 pagine SVG esportate in:\n%2").arg(m_svg_page).arg(output.path()));
}

bool ProjectPrintWindow::writeSvgPage(Diagram *diagram, QPrinter *printer,
                                      const QRectF &target, const QRectF &source)
{
    if (source.isEmpty() || target.isEmpty())
        return false;

    const QPageLayout layout = printer->pageLayout();
    const int dpi = printer->resolution();
    const QRectF full(layout.fullRectPixels(dpi));
    const QRectF paint = printer->fullPage() ? full : QRectF(layout.paintRectPixels(dpi));
    const QSizeF paperMm = layout.fullRect(QPageLayout::Millimeter).size();
    if (full.isEmpty() || paint.isEmpty() || paperMm.isEmpty())
        return false;

    // Record the same intermediate SVG as the working PDF/preview fix.
    QByteArray data;
    QBuffer buffer(&data);
    if (!buffer.open(QIODevice::WriteOnly))
        return false;
    {
        QSvgGenerator gen;
        gen.setOutputDevice(&buffer);
        gen.setSize(source.size().toSize().expandedTo(QSize(1, 1)));
        const QRectF local(QPointF(), source.size());
        gen.setViewBox(local);
        gen.setTitle(diagram->title());
        QPainter recorder;
        if (!recorder.begin(&gen))
            return false;
        diagram->render(&recorder, local, source, Qt::KeepAspectRatio);
        if (!recorder.end())
            return false;
    }
    buffer.close();

    // Embed the SVG inside a page-sized SVG viewport. Explicit SVG clipping
    // preserves margins and tiled page boundaries in SVG-capable editors.
    QDomDocument inner;
    if (!inner.setContent(data, QDomDocument::ParseOption::PreserveSpacingOnlyNodes))
        return false;
    if (inner.documentElement().tagName() != QStringLiteral("svg"))
        return false;

    const qreal factor = qMin(target.width() / source.width(),
                              target.height() / source.height());
    const QRectF placed(target.topLeft() + paint.topLeft(), source.size() * factor);
    const QRectF clip = target.translated(paint.topLeft()).intersected(paint).intersected(full);
    if (clip.isEmpty())
        return false;
    const auto num = [](qreal n) { return QString::number(n, 'g', 15); };
    const auto rectAttrs = [&](QDomElement &el, const QRectF &r) {
        el.setAttribute(QStringLiteral("x"), num(r.x()));
        el.setAttribute(QStringLiteral("y"), num(r.y()));
        el.setAttribute(QStringLiteral("width"), num(r.width()));
        el.setAttribute(QStringLiteral("height"), num(r.height()));
    };
    QDomDocument doc;
    doc.appendChild(doc.createProcessingInstruction(QStringLiteral("xml"), QStringLiteral("version=\"1.0\" encoding=\"UTF-8\"")));
    auto svg = doc.createElement(QStringLiteral("svg"));
    svg.setAttribute(QStringLiteral("xmlns"), QStringLiteral("http://www.w3.org/2000/svg"));
    svg.setAttribute(QStringLiteral("version"), QStringLiteral("1.1"));
    svg.setAttribute(QStringLiteral("width"), num(paperMm.width()) + QStringLiteral("mm"));
    svg.setAttribute(QStringLiteral("height"), num(paperMm.height()) + QStringLiteral("mm"));
    svg.setAttribute(QStringLiteral("viewBox"), QStringLiteral("0 0 %1 %2").arg(num(full.width()), num(full.height())));
    svg.setAttribute(QStringLiteral("preserveAspectRatio"), QStringLiteral("xMinYMin meet"));
    doc.appendChild(svg);
    auto defs = doc.createElement(QStringLiteral("defs"));
    auto clipPath = doc.createElement(QStringLiteral("clipPath"));
    clipPath.setAttribute(QStringLiteral("id"), QStringLiteral("qet_export_page_clip"));
    clipPath.setAttribute(QStringLiteral("clipPathUnits"), QStringLiteral("userSpaceOnUse"));
    auto rect = doc.createElement(QStringLiteral("rect"));
    rectAttrs(rect, clip);
    clipPath.appendChild(rect);
    defs.appendChild(clipPath);
    svg.appendChild(defs);
    auto group = doc.createElement(QStringLiteral("g"));
    group.setAttribute(QStringLiteral("clip-path"), QStringLiteral("url(#qet_export_page_clip)"));
    svg.appendChild(group);
    auto nested = doc.importNode(inner.documentElement(), true).toElement();
    rectAttrs(nested, placed);
    nested.setAttribute(QStringLiteral("preserveAspectRatio"), QStringLiteral("xMinYMin meet"));
    nested.setAttribute(QStringLiteral("overflow"), QStringLiteral("hidden"));
    group.appendChild(nested);

    QString title = diagram->title().simplified();
    title.replace(QRegularExpression(QStringLiteral("[^\\p{L}\\p{N} _-]")), QStringLiteral("_"));
    title = title.left(90);
    if (title.isEmpty())
        title = QStringLiteral("Foglio");
    const QString name = QStringLiteral("%1 - %2.svg")
        .arg(m_svg_page + 1, 3, 10, QLatin1Char('0')).arg(title);
    QSaveFile file(QDir(m_svg_export_dir).filePath(name));
    const QByteArray bytes = doc.toByteArray(-1);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return false;
    ++m_svg_page;
    return true;
}

void ProjectPrintWindow::on_m_draw_border_cb_clicked()          { schedulePreviewUpdate(); }
void ProjectPrintWindow::on_m_draw_titleblock_cb_clicked()      { schedulePreviewUpdate(); }
void ProjectPrintWindow::on_m_keep_conductor_color_cb_clicked() { schedulePreviewUpdate(); }
void ProjectPrintWindow::on_m_draw_terminal_cb_clicked()        { schedulePreviewUpdate(); }
void ProjectPrintWindow::on_m_draw_terminal_names_cb_clicked()  { schedulePreviewUpdate(); }
void ProjectPrintWindow::on_m_component_info_cb_clicked()       { schedulePreviewUpdate(); }
void ProjectPrintWindow::on_m_fit_in_page_cb_clicked()          { schedulePreviewUpdate(); }
void ProjectPrintWindow::on_m_to_scale_cb_clicked()
{
	updateScaleOptions();
	schedulePreviewUpdate();
}
void ProjectPrintWindow::on_m_centre_cb_clicked()             { schedulePreviewUpdate(); }
void ProjectPrintWindow::on_m_use_full_page_cb_clicked()
{
	m_printer->setFullPage(ui->m_use_full_page_cb->isChecked());
	schedulePreviewUpdate();
}

void ProjectPrintWindow::on_m_zoom_out_action_triggered() {
	m_preview->zoomOut(4.0/3.0);
}

void ProjectPrintWindow::on_m_zoom_in_action_triggered() {
	m_preview->zoomIn(4.0/3.0);
}

void ProjectPrintWindow::on_m_adjust_width_action_triggered() {
	m_preview->fitToWidth();
}

void ProjectPrintWindow::on_m_adjust_page_action_triggered() {
	m_preview->fitInView();
}

void ProjectPrintWindow::on_m_landscape_action_triggered() {
	m_preview->setLandscapeOrientation();
}

void ProjectPrintWindow::on_m_portrait_action_triggered() {
	m_preview->setPortraitOrientation();
}

void ProjectPrintWindow::on_m_first_page_action_triggered() {
	m_preview->setCurrentPage(1);
}

void ProjectPrintWindow::on_m_previous_page_action_triggered()
{
	auto previous_page = m_preview->currentPage() - 1;
	m_preview->setCurrentPage(std::max(previous_page, 0));
}

void ProjectPrintWindow::on_m_next_page_action_triggered()
{
	auto next_page = m_preview->currentPage() + 1;
	m_preview->setCurrentPage(std::min(next_page, m_preview->pageCount()));
}

void ProjectPrintWindow::on_m_last_page_action_triggered() {
	m_preview->setCurrentPage(m_preview->pageCount());
}

void ProjectPrintWindow::on_m_display_single_page_action_triggered() {
	m_preview->setSinglePageViewMode();
}

void ProjectPrintWindow::on_m_display_two_page_action_triggered() {
	m_preview->setFacingPagesViewMode();
}

void ProjectPrintWindow::on_m_display_all_page_action_triggered() {
	m_preview->setAllPagesViewMode();
}

void ProjectPrintWindow::on_m_page_setup_triggered()
{
#if defined(Q_OS_WINDOWS) || defined(Q_OS_MACOS)
		//There QPageSetupDialog is the system's dialog, which only
		//works with a physical printer: for a PDF it shows nothing.
	if (m_printer->outputFormat() == QPrinter::PdfFormat)
	{
		PdfPageSetupDialog d(m_printer->pageLayout(), this);
		if (d.exec() == QDialog::Accepted) {
			m_printer->setPageLayout(d.pageLayout());
			m_preview->updatePreview();
		}
		return;
	}
#endif
	QPageSetupDialog d(m_printer, this);
	if (d.exec() == QDialog::Accepted) {
		m_preview->updatePreview();
	}
}

void ProjectPrintWindow::on_m_check_all_pb_clicked()
{
	for (auto cb : m_diagram_list_hash.values()) {
		cb->setChecked(true);
	}
	schedulePreviewUpdate();
}

void ProjectPrintWindow::on_m_uncheck_all_clicked()
{
	for (auto cb : m_diagram_list_hash.values()) {
		cb->setChecked(false);
	}
	schedulePreviewUpdate();
}

void ProjectPrintWindow::print()
{
	flushPendingPreviewChanges();
		//What lies outside the sheet of the folios chosen here
	if (!QETDiagramEditor::confirmOutsideSheet(this, selectedDiagram()))
		return;
	const bool isPdf = (m_printer->outputFormat() == QPrinter::PdfFormat);
	const QString pdfFile = isPdf ? m_printer->outputFileName() : QString();

	m_printing = true;
	m_preview->print();   // triggers requestPaint() synchronously; painter
	                      // is created/destroyed inside that call
	m_printing = false;

	savePageSetupForCurrentPrinter();
	savePrintProperties();

	if (isPdf && !pdfFile.isEmpty()) {
		// Defer post-processing and window close to the next event-loop
		// iteration.  This lets the macOS arm64 Metal compositor finish
		// compositing the backing store before the window is destroyed,
		// which prevents the black screen observed on Apple Silicon under
		// macOS Sequoia (QPrintPreviewWidget + CALayer timing issue).
		const QList<QPair<int, QString>> outline = m_outline;
		QTimer::singleShot(0, this, [this, pdfFile, outline]() {
			// Convert component-info link annotations into invisible text annotations
			if (ui->m_component_info_cb->isChecked() && !m_componentInfoList.isEmpty()) {
				PdfLinks::convertComponentInfoAnnotations(pdfFile, m_componentInfoList);
				m_componentInfoList.clear();
			}

			// Convert URI link annotations into native internal GoTo/FitR
			// actions so cross-references jump inside the document.
			PdfLinks::convertUriToGoTo(pdfFile,
									   ui->m_mark_jump_targets_cb->isChecked());
			PdfLinks::removeUnusedPdfxNamespace(pdfFile);
			if (ui->m_bookmarks_cb->isChecked())
				PdfLinks::addOutline(pdfFile, outline);

			// The project file as an attachment of the PDF
			if (ui->m_embed_project_cb->isChecked()
				&& !PdfLinks::embedProject(pdfFile, m_project))
				QMessageBox::warning(this, tr("Export to PDF"),
					tr("The PDF was written, but the project file could not be put into it."));

			this->close();
		});
	} else {
		this->close();
	}
}

void ProjectPrintWindow::on_m_date_cb_userDateChanged(const QDate &date)
{
	auto index = ui->m_date_from_cb->currentIndex();
		// 0 = all date
		// 1 = from the date
		// 2 = at the date

	if (index) { on_m_uncheck_all_clicked();  }
	else       { on_m_check_all_pb_clicked(); }


	for (auto diagram : m_diagram_list_hash.keys())
	{
		auto diagram_date = diagram->border_and_titleblock.date();
		if ( (index == 1 && diagram_date >= date) ||
			 (index == 2 && diagram_date == date) )
			m_diagram_list_hash.value(diagram)->setChecked(true);
	}

	schedulePreviewUpdate();
}

void ProjectPrintWindow::on_m_date_from_cb_currentIndexChanged(int index)
{
	Q_UNUSED(index)

	ui->m_date_cb->setEnabled(index);
	ui->m_apply_date_pb->setEnabled(index);
	on_m_date_cb_userDateChanged(ui->m_date_cb->date());

}

void ProjectPrintWindow::on_m_apply_date_pb_clicked() {
	on_m_date_cb_userDateChanged(ui->m_date_cb->date());
}
