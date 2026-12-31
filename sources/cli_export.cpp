/*
	Copyright 2006-2025 The QElectroTech Team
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
#include "cli_export.h"
#include "projectlock.h"
#include "bomexport.h"
#include "xlsxexport.h"

#include "bordertitleblock.h"
#include "conductornumexport.h"
#include "labellistexport.h"
#include "conductorproperties.h"
#include "dataBase/projectdatabase.h"
#include "dataBase/qetdbfile.h"
#include "dataBase/sqlreadonly.h"
#include "diagram.h"
#include "diagramcontext.h"
#include "devicetype/devicetypecheck.h"
#include "devicetype/devicetypelist.h"
#include "editor/symbolgridcheck.h"
#include "editor/terminalnamecheck.h"
#include "dxfexport.h"
#include "ElementsCollection/librarylisting.h"
#include "import/eplandxf/eplanpartimporter.h"
#include "import/macropackage/macropackage.h"
#include "exportproperties.h"
#include "pdf_links.h"
#include "print/printdrawing.h"
#include "container/qetcontainer.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/diagramimageitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "titleblockproperties.h"
#include "utils/foliogroupselection.h"
#include "wiringlistdb.h"
#include "wiringlistexport.h"

// Private Qt PDF engine for drawHyperlink() — see pdf_links / projectprintwindow.
#include <private/qpdf_p.h>

#include <algorithm>

#include <QDir>
#include <QDirIterator>
#include <QDomDocument>
#include <QDate>
#include <QDateTime>
#include <QFile>
#include <QSaveFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QPageLayout>
#include <QPair>
#include <QPainter>
#include <QPdfWriter>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QSvgGenerator>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimeZone>
#include <QTransform>
#include <QUuid>

#include <optional>

namespace {

QTextStream out(stdout);
QTextStream err(stderr);

/// All CLI option flags, mapped to a short format name.
const QHash<QString, QString> &exportFlags()
{
	static const QHash<QString, QString> flags {
		{"--export-pdf", "pdf"},
		{"--export-png", "png"},
		{"--export-svg", "svg"},
		{"--export-dxf", "dxf"},
		{"--export-cables", "cables"},
		{"--export-wires", "wires"},
		{"--export-labels", "labels"},
		{"--export-bom", "bom"},
		{"--export-wiring", "wiring"},
		{"--export-nets", "nets"},
		{"--export-links", "links"},
		{"--check-device-types", "devicetypes"},
		{"--export-device-types", "devicetypelist"},
		{"--export-device-types-brief", "devicetypebrief"},
		{"--info", "info"},
		{"--check-elements", "check"},
		{"--export-library", "library"},
		{"--import-eplan", "importeplan"},
		{"--resave", "resave"},
		{"--recover", "recover"},
		{"--history", "history"},
		{"--history-on", "historyon"},
		{"--history-off", "historyoff"},
		{"--history-diff", "historydiff"},
		{"--last-change", "lastchange"},
		{"--history-keep", "historykeep"},
		{"--qetdb-repair", "qetdbrepair"},
		{"--revision", "revision"},
		{"--export-delivery", "delivery"},
		{"--from-database", "fromdb"},
		{"--set-titleblock", "settb"},
		{"--query", "query"},
	};
	return flags;
}

/// Says how many lines of another medium (pipes, signal lines) an electrical
/// list left out, nothing when it left none: they are no wires, and a reader
/// of a list shorter than the folios should know why.
void printOtherMedia(int count)
{
	if (count > 0)
		out << count << " line(s) of another medium (pipes, signal lines) left out.\n";
}

/// Device tag of an element ("K1", "Q55"), falling back to its name.
QString elementLabel(Element *element)
{
	const QString label = element->elementInformations()["label"].toString();
	return label.isEmpty() ? element->name() : label;
}

/// Pixel rect of a diagram's border + title block (the printable page area).
QRect diagramRect(Diagram *diagram)
{
	QRectF r = diagram->border_and_titleblock.borderAndTitleBlockRect();
	r.adjust(0, 0, 1, 1); // include the 1px border line
	return r.toAlignedRect();
}

/// A filesystem-safe per-diagram file stem: "01_Title".
QString diagramStem(Diagram *diagram, int index)
{
	QString title = diagram->title();
	title.replace(QRegularExpression("[^\\w \\-]"), "_");
	title = title.simplified();
	if (title.isEmpty())
		title = "diagram";
	return QStringLiteral("%1_%2")
		.arg(index, 2, 10, QChar('0'))
		.arg(title);
}

/// Each folio's number in the project (1 for the first): a file is named
/// after it, so a folio has the same file name whether all folios or one
/// group of them (--folio-group) are exported.
QHash<Diagram *, int> folioNumbers(QETProject &project)
{
	QHash<Diagram *, int> numbers;
	const QList<Diagram *> all = project.diagrams();
	for (int i = 0; i < all.size(); ++i)
		numbers.insert(all.at(i), i + 1);
	return numbers;
}

/// Render @p diagram into @p painter, fitting @p target to the page rect.
/// Drawn through QetPrint::render(), as the print window does: drawn
/// straight onto a device whose resolution differs from the screen's,
/// such as a 96 dpi PDF on macOS or a 72 dpi SVG elsewhere, each symbol
/// changed size around its origin and left its wires (#2164).
/// @p showTerminals: paint terminal markers (red stroke + blue docking
/// dot) and terminal names, as the interactive editor does. Off by
/// default — Terminal::paint() draws them whenever the diagram's
/// drawTerminals()/drawTerminalNames() flags are set (default true, so
/// headless export used to ship them as editor UI); the GUI export
/// dialog already defaults to clearing them via
/// Diagram::applyProperties(). Pass true (--show-terminals) to keep
/// them, e.g. to visually debug an unconnected pin.
void renderDiagram(Diagram *diagram, QPainter &painter, const QRectF &target,
					bool showTerminals = false)
{
	const QRect source = diagramRect(diagram);
	// Export without the editor grid: drawBackground() only paints it when
	// draw_grid_ is set (default true), so toggle it off around the render
	// and restore it afterwards.
	const bool was_drawing_grid = diagram->displayGrid();
	const bool was_drawing_guides = diagram->displayGuides();
	const bool was_drawing_terminals = diagram->drawTerminals();
	const bool was_drawing_terminal_names = diagram->drawTerminalNames();
	diagram->setDisplayGrid(false);
	diagram->setDisplayGuides(false);
	diagram->setDrawTerminals(showTerminals);
	diagram->setDrawTerminalNames(showTerminals);
	QetPrint::render(diagram, &painter, target, QRectF(source));
	diagram->setDisplayGrid(was_drawing_grid);
	diagram->setDisplayGuides(was_drawing_guides);
	diagram->setDrawTerminals(was_drawing_terminals);
	diagram->setDrawTerminalNames(was_drawing_terminal_names);
}

/// The time SOURCE_DATE_EPOCH names, in seconds since 1970 UTC, or an
/// invalid QDateTime when it is unset. A value that is not a whole number of
/// seconds is reported and ignored.
QDateTime sourceDateEpoch()
{
	const QByteArray value = qgetenv("SOURCE_DATE_EPOCH");
	if (value.isEmpty())
		return {};
	bool ok = false;
	const qlonglong seconds = value.toLongLong(&ok);
	if (!ok || seconds < 0) {
		err << "SOURCE_DATE_EPOCH '" << value << "' is not a number of seconds; ignored.\n";
		return {};
	}
	return QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::utc());
}

int exportPdf(QETProject &project, const QList<Diagram *> &diagrams,
			 const QString &output,
			 bool showTerminals = false, bool embedProject = false,
			 bool markJumpTargets = false, bool bookmarks = false,
			 bool linkReportArrows = false)
{
	if (diagrams.isEmpty()) {
		err << "No diagrams to export.\n";
		return 1;
	}

	// Page numbers (1-based) for cross-reference hyperlink targets: each
	// diagram is exactly one page in the CLI export (no tiling).
	QMap<Diagram *, int> pageMap;
	for (int i = 0; i < diagrams.size(); ++i)
		pageMap.insert(diagrams.at(i), i + 1);

	QPdfWriter writer(output);
	writer.setCreator("QElectroTech");
	writer.setResolution(96);

	// SOURCE_DATE_EPOCH (reproducible-builds.org) asks for the same file
	// from the same input: the time it names instead of now, and a document
	// id from what the PDF shows instead of a random one. Qt has no setter
	// for the dates, and the content is not known yet, so both are
	// rewritten once the file is written; Qt writes a fixed id until then.
	// The id does not come from the project file, whose uuids are new each
	// time a project is generated again from the same data; with
	// --embed-project the file is in the PDF, so it does. Before Qt 6.8
	// there is no document id to set: it is only written for PDF/A.
	const QDateTime sourceDate = sourceDateEpoch();
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
	if (sourceDate.isValid())
		writer.setDocumentId(PdfLinks::placeholderDocumentId());
#endif

	QPainter painter;
	bool first = true;
	for (Diagram *diagram : diagrams) {
		const QRect r = diagramRect(diagram);
		// Match the page to the diagram (in points: 1px @ 96dpi = 0.75pt).
		// QPageSize rounds a size within 3 pt of a standard sheet to the
		// sheet, but knows the sheets upright only (bar Ledger), so a wide
		// folio is matched upright and turned: otherwise an A3 landscape
		// folio became a 1190 x 841 pt page while an A3 portrait one was
		// 842 x 1191, the sheet.
		// A project drawn in millimetres has the page in mm instead: 1 px =
		// M / 10 mm (QETProject::pxPerMm()), and the page is the smallest
		// A sheet that holds the folio, which is centred on it, as the
		// print window does by default.
		const qreal px_per_mm = project.paperPxPerMm();
		writer.setPageLayout(QetPrint::folioPageLayout(
			r.size(), px_per_mm, true));

		if (first) {
			if (!painter.begin(&writer)) {
				err << "Cannot open '" << output << "' for writing.\n";
				return 1;
			}
			first = false;
		} else {
			writer.newPage();
		}
		const QRectF target = px_per_mm > 0
			? QetPrint::folioRectOnPage(r.size(), writer.pageLayout(),
						    writer.resolution(), px_per_mm)
			: QRectF(0, 0, writer.width(), writer.height());
		renderDiagram(diagram, painter, target, showTerminals);

		// Inject clickable cross-reference / folio-report hyperlinks for this
		// page.  The geometry is rebuilt from the QPdfWriter (not a QPrinter):
		// render() anchors the diagram top-left with KeepAspectRatio, and the
		// page is sized to the diagram so the scale is ~1.
		if (auto *engine = dynamic_cast<QPdfEngine *>(painter.paintEngine())) {
			const QRectF source(r);
			const qreal s = qMin(target.width()  / source.width(),
								 target.height() / source.height());
			QTransform fit;
			fit.translate(target.x(), target.y());
			fit.scale(s, s);
			fit.translate(-source.x(), -source.y());

			// Device pixels -> PDF points, replicating the engine's page matrix
			// (72/resolution scale + Y flip; zero margins -> no paint offset).
			const qreal pt_scale = 72.0 / writer.resolution();
			const qreal fullH_pt = writer.pageLayout().fullRectPoints().height();
			const bool  fullPageMode =
				(writer.pageLayout().mode() == QPageLayout::FullPageMode);
			const QRect paintPx =
				writer.pageLayout().paintRectPixels(writer.resolution());

			PdfLinks::PageGeometry geom;
			geom.sceneToDevice = fit;
			geom.target        = target;
			geom.pageBounds    = QRectF(0, 0, writer.width(), writer.height());
			geom.devToPdf = [=](const QPointF &d) -> QPointF {
				qreal dx = d.x(), dy = d.y();
				if (!fullPageMode) { dx += paintPx.left(); dy += paintPx.top(); }
				return QPointF(pt_scale * dx, fullH_pt - pt_scale * dy);
			};
			geom.sourceRectOf = [](Diagram *dg) {
				return QRectF(diagramRect(dg));
			};
			// In millimetres each folio has a sheet of its own size, so a
			// link's target is on a page that is not like this one: its
			// own page matrix, and the folio fitted to its own page. Pages
			// of pixels are all asked of this page, as ever.
			if (project.scale() == QETProject::Scale::Mm) {
				const int resolution = writer.resolution();
				const QPageLayout::Mode mode = writer.pageLayout().mode();
				auto layoutOf = [px_per_mm, mode](Diagram *dg) {
					QPageLayout layout = QetPrint::folioPageLayout(
						diagramRect(dg).size(), px_per_mm, true);
					layout.setMode(mode);
					return layout;
				};
				geom.devToPdfOf = [=](Diagram *dg) {
					return PdfLinks::devToPdfOnPage(layoutOf(dg), resolution);
				};
				geom.sceneToDeviceOf = [=](Diagram *dg, QTransform *out) {
					const QRectF src(diagramRect(dg));
					if (src.width() <= 0.0 || src.height() <= 0.0)
						return false;
					*out = PdfLinks::fitToPage(src, QetPrint::folioRectOnPage(
						src.size(), layoutOf(dg), resolution, px_per_mm));
					return true;
				};
			}
			PdfLinks::injectCrossRefLinks(engine, diagram, geom, pageMap, output,
										 linkReportArrows);
		}
	}
	painter.end();

	// Rewrite the URI link annotations into native internal GoTo actions, so
	// the cross-references jump inside the document in any PDF viewer.
	PdfLinks::convertUriToGoTo(output, markJumpTargets);
	PdfLinks::removeUnusedPdfxNamespace(output);
	if (bookmarks) {
		QList<QPair<int, QString>> outline;
		for (int i = 0; i < diagrams.size(); ++i)
			outline << qMakePair(i, PdfLinks::outlineTitle(diagrams.at(i)));
		PdfLinks::addOutline(output, outline);
	}
	if (sourceDate.isValid())
		PdfLinks::setDocumentDate(output, sourceDate);
	// --embed-project: the project inside the PDF, before the document id
	// is made from the content, so the id covers it too.
	const bool embedded = !embedProject || PdfLinks::embedProject(output, &project);
	if (sourceDate.isValid())
		PdfLinks::setDocumentIdFromContent(output);
	if (!embedded) {
		err << "Could not put the project into " << output << ".\n";
		return 1;
	}

	out << "Exported " << diagrams.size() << " page(s) -> " << output << "\n";
	return 0;
}

int exportImages(QETProject &project, const QList<Diagram *> &diagrams,
				 const QString &format,
				 const QString &out_dir, bool showTerminals = false,
				 bool svgSmallPictures = false)
{
	if (diagrams.isEmpty()) {
		err << "No diagrams to export.\n";
		return 1;
	}
	QDir().mkpath(out_dir);

	const QHash<Diagram *, int> numbers = folioNumbers(project);
	for (Diagram *diagram : diagrams) {
		const QRect r = diagramRect(diagram);
		const QString path = QDir(out_dir).filePath(
			diagramStem(diagram, numbers.value(diagram)) + "." + format);

		if (format == "svg") {
			QSvgGenerator gen;
			gen.setFileName(path);
			QetPrint::setUpSvg(gen, r.size());
			gen.setTitle(diagram->title());
			QPainter painter(&gen);
			diagram->setSmallPictures(svgSmallPictures);
			renderDiagram(diagram, painter, QRectF(QPointF(0, 0), r.size()),
						 showTerminals);
			diagram->setSmallPictures(false);
			painter.end();
		} else { // png
			QImage image(r.size(), QImage::Format_ARGB32);
			image.fill(Qt::white);
			QPainter painter(&image);
			painter.setRenderHint(QPainter::Antialiasing, true);
			renderDiagram(diagram, painter, QRectF(QPointF(0, 0), r.size()),
						 showTerminals);
			painter.end();
			if (!image.save(path)) {
				err << "Failed to write '" << path << "'.\n";
				return 1;
			}
		}
		out << "  " << path << "\n";
	}
	out << "Exported " << diagrams.size() << " diagram(s) -> " << out_dir << "\n";
	return 0;
}

/// One DXF file per diagram, written by the same code as the export dialog
/// (DxfExport) with the dialog's default options -- the export settings of
/// the preferences -- so both give the same file.
int exportDxf(QETProject &project, const QList<Diagram *> &diagrams,
			  const QString &out_dir, bool showTerminals,
			  bool dxfBlocks, bool dxfAttributes)
{
	if (diagrams.isEmpty()) {
		err << "No diagrams to export.\n";
		return 1;
	}
	QDir().mkpath(out_dir);

	ExportProperties properties = ExportProperties::defaultExportProperties();
	properties.format = QStringLiteral("DXF");
	if (showTerminals)
		properties.draw_terminals = true;
	if (dxfBlocks || dxfAttributes)
		properties.dxf_blocks = true;
	if (dxfAttributes)
		properties.dxf_attributes = true;

	bool has_images = false;
	const QHash<Diagram *, int> numbers = folioNumbers(project);
	for (Diagram *diagram : diagrams) {
		const QString path = QDir(out_dir).filePath(
			diagramStem(diagram, numbers.value(diagram)) + ".dxf");

		// Createdxf answers a file it cannot open with a message box and
		// exit(0), which headless means no message and a success code.
		QFile probe(path);
		if (!probe.open(QIODevice::WriteOnly)) {
			err << "Cannot open '" << path << "' for writing.\n";
			return 1;
		}
		probe.close();

		const QSize size = DxfExport::folioSize(diagram, properties);
		DxfExport::write(diagram, size.width(), size.height(), path, properties);

		for (QGraphicsItem *item : diagram->items()) {
			if (qgraphicsitem_cast<DiagramImageItem *>(item)) {
				has_images = true;
				break;
			}
		}
		out << "  " << path << "\n";
	}
	if (has_images)
		err << "Note: DXF has no pictures in this format; "
			   "each picture is exported as an outline box.\n";
	out << "Exported " << diagrams.size() << " diagram(s) -> " << out_dir << "\n";
	return 0;
}

/// --export-labels: one label per line for a label printer (#1878 A7)
int exportLabels(QETProject &project, const QString &output, LabelListExport::Kind kind,
				 bool full_designation)
{
	const QString kind_name = LabelListExport::kindName(kind);
	const QStringList labels = LabelListExport::labels(&project, kind, full_designation);
	// An empty list is a valid answer, so scripts exporting every kind do not
	// fail; the file is still written (empty) so a stale list from an earlier
	// run is never left behind to be printed.
	if (labels.isEmpty())
		err << "Nothing to export (no " << kind_name << " with a label).\n";
	QString error;
	if (!LabelListExport::write(labels, output, &error)) {
		err << "Cannot write '" << output << "': " << error << "\n";
		return 1;
	}
	out << "Exported " << labels.size() << " " << kind_name << " label(s) -> " << output << "\n";
	return 0;
}

int exportCsv(QETProject &project, const QString &format, const QString &output)
{
	QList<QStringList> rows; // built once, for the CSV or a workbook
	int other_media = 0;
	if (format == "cables") {
		rows = WiringListExport(&project, nullptr).toRows(nullptr, &other_media);
	} else { // wires
		const ConductorNumExport cne(&project, nullptr);
		rows = cne.wiresRows();
		other_media = cne.otherMediaCount();
	}
	const QString csv = WiringListExport::joinRows(rows);
	if (csv.isEmpty()) {
		err << "Nothing to export (empty list).\n";
		printOtherMedia(other_media);
		return 1;
	}

	if (XlsxExport::isXlsxPath(output)) {
		QString error;
		if (!XlsxExport::writeRows(output, rows, &error)) {
			err << "Cannot write '" << output << "': " << error << "\n";
			return 1;
		}
		out << "Exported " << format << " list -> " << output << "\n";
		printOtherMedia(other_media);
		return 0;
	}

	QFile file(output);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
		err << "Cannot open '" << output << "' for writing.\n";
		return 1;
	}
	QTextStream fout(&file);
	fout << csv;
	file.close();
	out << "Exported " << format << " list -> " << output << "\n";
	printOtherMedia(other_media);
	return 0;
}

/// Bill of materials from the same project database and default query as the
/// GUI nomenclature export.
int exportBom(QETProject &project, const QString &output,
			  bool includeSlaves, bool includeJunctions)
{
	project.dataBase()->updateDB();
	QSqlQuery query = project.dataBase()->newQuery(
			BomExport::defaultQuery(includeSlaves, includeJunctions));
	if (!query.exec()) {
		err << "BOM query failed: " << query.lastError().text() << "\n";
		return 1;
	}
	int rows = 0;
	QSet<int> number_columns;
	const auto csv = BomExport::toCsv(
			query, BomExport::defaultColumns(), true, &rows, &number_columns);
	QString error;
	if (!BomExport::writeCsv(output, csv, &error, number_columns)) {
		err << "Cannot write '" << output << "': " << error << "\n";
		return 1;
	}
	out << "Exported " << rows << " component(s) -> " << output << "\n";
	return 0;
}

QString csvField(const QString &value)
{
	if (value.contains(QLatin1Char(';')) || value.contains(QLatin1Char('"'))
			|| value.contains(QLatin1Char('\n')) || value.contains(QLatin1Char('\r')))
	{
		QString escaped = value;
		escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
		return QLatin1Char('"') % escaped % QLatin1Char('"');
	}
	return value;
}

/// Count terminals on @p element that no conductor connects to.
int freeTerminals(Element *element)
{
	int free = 0;
	const QList<Terminal *> terminals = element->terminals();
	for (Terminal *t : terminals)
		if (t->conductorsCount() == 0)
			++free;
	return free;
}

/// Structural ground-truth dump of a project, as JSON, to stdout (or a file).
/// Uses QET's own loaded model, so it reports what the editor actually sees:
/// per-page element / conductor counts and unconnected terminals.
int exportInfo(QETProject &project, const QString &output)
{
	const QList<Diagram *> diagrams = project.diagrams();

	int total_elements = 0, total_conductors = 0, total_free = 0;
	QJsonArray pages;
	int index = 0;
	for (Diagram *diagram : diagrams) {
		++index;
		const QList<Element *> elements = diagram->elements();
		const int conductors = diagram->conductors().size();
		int page_free = 0;
		for (Element *e : elements)
			page_free += freeTerminals(e);

		const QRect r = diagramRect(diagram);
		QJsonObject page;
		page["index"]             = index;
		page["title"]             = diagram->title();
		page["folio"]             = QStringLiteral("%1 of %2")
									 .arg(index).arg(diagrams.size());
		page["width_px"]          = r.width();
		page["height_px"]         = r.height();
		page["elements"]          = elements.size();
		page["conductors"]        = conductors;
		page["free_terminals"]    = page_free;
		pages.append(page);

		total_elements   += elements.size();
		total_conductors += conductors;
		total_free       += page_free;
	}

	QJsonObject root;
	root["project"]    = project.title();
	root["diagrams"]   = diagrams.size();
	root["elements"]   = total_elements;
	root["conductors"] = total_conductors;
	root["free_terminals"] = total_free;
	root["pages"]      = pages;

	const QByteArray json =
		QJsonDocument(root).toJson(QJsonDocument::Indented);

	if (output.isEmpty()) {
		out << QString::fromUtf8(json);
	} else {
		QFile file(output);
		if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
			err << "Cannot open '" << output << "' for writing.\n";
			return 1;
		}
		file.write(json);
		file.close();
		out << "Wrote project info -> " << output << "\n";
	}
	return 0;
}

/// Validate one .elmt file against QET's element schema.
/// @return 0 = OK, 1 = warning (loads but suspicious), 2 = failure.
int checkOneElement(const QString &path, bool grid)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		out << "FAIL  " << path << "  (cannot open)\n";
		return 2;
	}
	QDomDocument doc;
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
	if (const auto result = doc.setContent(&file); !result) {
		file.close();
		out << "FAIL  " << path << "  (XML error line "
			<< result.errorLine << ": " << result.errorMessage << ")\n";
		return 2;
	}
#else
	QString error;
	int line = 0;
	if (!doc.setContent(&file, &error, &line)) {
		file.close();
		out << "FAIL  " << path << "  (XML error line "
			<< line << ": " << error << ")\n";
		return 2;
	}
#endif
	file.close();

	const QDomElement root = doc.documentElement();
	if (root.tagName() != "definition" || root.attribute("type") != "element") {
		out << "FAIL  " << path << "  (root is not <definition type=\"element\">)\n";
		return 2;
	}

	bool w_ok = false, h_ok = false;
	const double w = root.attribute("width").toDouble(&w_ok);
	const double h = root.attribute("height").toDouble(&h_ok);
	if (!w_ok || !h_ok || w == 0 || h == 0) {
		out << "FAIL  " << path << "  (missing/zero bounding box "
			<< root.attribute("width") << "x"
			<< root.attribute("height") << ")\n";
		return 2;
	}

	const QDomNodeList terminal_nodes = root.elementsByTagName("terminal");
	const int terminals = terminal_nodes.count();
	QStringList terminal_names;
	for (int i = 0; i < terminals; ++i)
		terminal_names << terminal_nodes.at(i).toElement().attribute("name");

	// Two terminals with one name cannot be told apart in a wiring list
	// (IEC 61666), the same rule the element editor applies on save.
	const auto repeated = TerminalNameCheck::repeatedNames(terminal_names);
	if (!repeated.isEmpty()) {
		out << "FAIL  " << path << "  (repeated terminal names: "
			<< TerminalNameCheck::describe(repeated) << ")\n";
		return 2;
	}

	// QET loads the element but leaves out a shape with a "nan" or "inf"
	// coordinate, on the folio and in the element editor.
	const QDomNodeList description = root.elementsByTagName("description");
	for (QDomNode n = description.isEmpty() ? QDomNode()
					  : description.at(0).firstChild() ;
		 !n.isNull() ; n = n.nextSibling()) {
		const QDomElement shape = n.toElement();
		if (!shape.isNull() && QET::hasNonFiniteGeometry(shape)) {
			out << "WARN  " << path << "  (<" << shape.tagName()
				<< "> with a non-finite coordinate is not drawn)\n";
			return 1;
		}
	}
	// Negative dimensions are malformed but QET still loads them; surface as a
	// warning rather than a failure so this agrees with QET's own loader.
	if (w < 0 || h < 0) {
		out << "WARN  " << path << "  (negative bounding box "
			<< w << "x" << h << ", " << terminals << " terminals)\n";
		return 1;
	}

	if (terminals == 0) {
		out << "WARN  " << path << "  (loads, but 0 terminals)\n";
		return 1;
	}

	const QString type = root.attribute("link_type");
	const int unnamed = TerminalNameCheck::unnamedCount(terminal_names);
	if (unnamed && !type.endsWith("_report")
		&& type != "conductor_definition" && type != "thumbnail") {
		out << "WARN  " << path << "  (" << unnamed << " of " << terminals
			<< " terminals have no name)\n";
		return 1;
	}

	// --grid: the insertion point on a connection point, the frame and the
	// connection points on the grid (SymbolGridCheck)
	if (grid && type != "thumbnail") {
		QList<QPointF> points;
		for (int i = 0; i < terminals; ++i) {
			const QDomElement t = terminal_nodes.at(i).toElement();
			points << QPointF(t.attribute("x").toDouble(), t.attribute("y").toDouble());
		}
		const QStringList problems = SymbolGridCheck::problems(
				root.attribute("hotspot_x").toInt(), root.attribute("hotspot_y").toInt(),
				int(w), int(h), points);
		if (!problems.isEmpty()) {
			out << "WARN  " << path << "  (grid: " << problems.join("; ") << ")\n";
			return 1;
		}
	}

	out << "OK    " << path << "  (" << terminals << " terminals)\n";
	return 0;
}

/// Validate a single .elmt file or every .elmt under a directory; with
/// @p grid, also check that each symbol lines up with the folio grid.
int checkElements(const QString &path, bool grid)
{
	QStringList files;
	const QFileInfo info(path);
	if (info.isDir()) {
		QDirIterator it(path, {"*.elmt"}, QDir::Files,
						QDirIterator::Subdirectories);
		while (it.hasNext())
			files << it.next();
		files.sort();
	} else if (info.isFile()) {
		files << path;
	} else {
		err << "Not found: " << path << "\n";
		return 2;
	}

	if (files.isEmpty()) {
		err << "No .elmt files found under: " << path << "\n";
		return 2;
	}

	int warnings = 0, failures = 0;
	for (const QString &f : files) {
		const int r = checkOneElement(f, grid);
		if (r == 1) ++warnings;
		else if (r == 2) ++failures;
	}
	out << files.size() << " file(s), " << warnings
		<< " warning(s), " << failures << " failure(s)\n";
	return failures > 0 ? 1 : 0;
}

/// Map every element in the project to its 1-based folio (page) position.
QHash<Element *, int> folioIndex(QETProject &project)
{
	QHash<Element *, int> folio;
	int index = 0;
	const QList<Diagram *> diagrams = project.diagrams();
	for (Diagram *diagram : diagrams) {
		++index;
		const QList<Element *> elements = diagram->elements();
		for (Element *e : elements)
			folio.insert(e, index);
	}
	return folio;
}

/// From-to wiring list: one row per conductor, each endpoint resolved to its
/// element label and terminal name.
///
/// Most symbols leave their terminals unnamed, so each end also carries the
/// terminal's index -- the one the scripting API's addConductor() takes,
/// empty for two terminals at one point -- and its uuid, the one the project
/// file names the terminal by. These come last, after the columns the list
/// has always had, so a reader of those is not disturbed.
///
/// Reads wiring_list_view out of the project database. --export-cables produces
/// the same logical list from the document XML instead, and the two are meant
/// to agree: running both and diffing them is a direct check that the database
/// still describes the project, which is otherwise only observable through the
/// GUI.
int exportWiring(QETProject &project, const QString &output)
{
	// Read from the project database, with every end which is a junction
	// already resolved to where the junction's chain leads: the one rule
	// this export and the CSV one share, so the two lists agree (#1500).
	int unassigned_junctions = 0;
	int other_media = 0;
	QString error;
	const QVector<WiringListRow> rows =
		wiringListRows(&project, &unassigned_junctions, &error, &other_media);
	if (!error.isEmpty()) {
		err << "Wiring list query failed: " << error << "\n";
		return 1;
	}

	QString csv = WiringListRow::columns().join(";") % "\n";
	for (const WiringListRow &row : rows) {
		QStringList values;
		for (const QString &value : row.values())
			values << csvField(value);
		csv += values.join(";") % "\n";
	}

		//Written through QSaveFile so a failure part-way leaves the previous
		//file intact rather than a truncated one, and with a UTF-8 byte order
		//mark: without it Excel opens a .csv as the local 8-bit codepage and
		//mangles any accented element label. Qt writes UTF-8 by default, so
		//the bytes were already right -- the mark is what tells Excel so.
		//A .xlsx output gets a workbook of the same rows (#1990).
	if (XlsxExport::isXlsxPath(output)) {
		QString error;
		QList<QStringList> cells {WiringListRow::columns()};
		for (const WiringListRow &row : rows)
			cells << row.values();
		if (!XlsxExport::writeRows(output, cells, &error)) {
			err << "Cannot write '" << output << "': " << error << "\n";
			return 1;
		}
	} else {
		QSaveFile file(output);
		if (!file.open(QIODevice::WriteOnly)) {
			err << "Cannot open '" << output << "' for writing.\n";
			return 1;
		}
		static const char utf8_bom[] = "\xEF\xBB\xBF";
		file.write(utf8_bom, 3);
		file.write(csv.toUtf8());
		if (!file.commit()) {
			err << "Cannot write '" << output << "': " << file.errorString() << "\n";
			return 1;
		}
	}
	out << "Exported " << rows.size() << " conductor(s) -> " << output << "\n";
	printOtherMedia(other_media);
		//Said rather than left out: those rows end at the junction, which
		//is what the export would otherwise not tell anyone about
	if (unassigned_junctions > 0)
		out << unassigned_junctions << " junction(s) have rows that still "
			   "end at a junction: no source connection set, or no way on "
			   "to follow.\n";
	return 0;
}

/// Electrical nets: groups of terminals joined into one potential.
/// Walks QET's own potential graph, so each net is a connected component
/// of terminals across all folios. The ground truth for connectivity.
int exportNets(QETProject &project, const QString &output)
{
		//JSON only: each net holds a list of terminals, which is not one
		//row of a sheet. Said, rather than JSON written under a .xlsx name
		//that Excel cannot open (#2220)
	if (XlsxExport::isXlsxPath(output)) {
		err << "--export-nets writes JSON; it cannot write a workbook (.xlsx). "
			   "Use a .json output.\n";
		return 1;
	}

	const QHash<Element *, int> folio = folioIndex(project);

	QList<Conductor *> all_conductors;
	const QList<Diagram *> diagrams = project.diagrams();
	for (Diagram *diagram : diagrams)
		all_conductors << diagram->conductors();

	QSet<Conductor *> visited;
	QJsonArray nets;
	int net_no = 0;
	int other_media = 0;
	for (Conductor *c : all_conductors) {
		if (visited.contains(c))
			continue;
			// A pipe or a signal line has no potential: it is no net, not
			// even one of its own two ends
		if (c->medium() != TerminalData::Electrical) {
			++other_media;
			continue;
		}

		// The whole potential this conductor belongs to. relatedPotential-
		// Conductors() also fills t_list with every terminal in the net
		// (following folio reports and terminal blocks too).
		QList<Terminal *> t_list;
		QSet<Conductor *> group = c->relatedPotentialConductors(true, &t_list);
		group.insert(c);
		for (Conductor *g : group)
			visited.insert(g);
		if (c->terminal1) t_list << c->terminal1;
		if (c->terminal2) t_list << c->terminal2;

		// Wire number: smallest non-empty conductor text (deterministic).
		QStringList wire_nos;
		for (Conductor *g : group)
			if (!g->properties().text.isEmpty())
				wire_nos << g->properties().text;
		wire_nos.sort();

		++net_no;
		QJsonArray terminals;
		QSet<Terminal *> seen;
		for (Terminal *t : t_list) {
			if (!t || seen.contains(t))
				continue;
			seen.insert(t);
			Element *pe = t->parentElement();
			QJsonObject to;
			to["element"]  = pe ? elementLabel(pe) : QString();
			to["terminal"] = t->name();
			to["folio"]    = pe ? folio.value(pe, 0) : 0;
			terminals.append(to);
		}
		QJsonObject net;
		net["net"]       = net_no;
		net["wire_no"]   = wire_nos.value(0);
		net["terminals"] = terminals;
		nets.append(net);
	}

	QJsonObject root;
	root["project"] = project.title();
	root["nets"]    = nets.size();
	root["list"]    = nets;

	QFile file(output);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
		err << "Cannot open '" << output << "' for writing.\n";
		return 1;
	}
	file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
	file.close();
	out << "Exported " << nets.size() << " net(s) -> " << output << "\n";
	printOtherMedia(other_media);
	return 0;
}

/// Cross-references: each linkable element (coil / contact / report) and the
/// elements it links to, flagging masters/slaves with no link as unresolved.
int exportLinks(QETProject &project, const QString &output)
{
	const QHash<Element *, int> folio = folioIndex(project);

		//Built once, for the CSV or a workbook (#2220)
	QList<QStringList> rows {{"element", "link_type", "linked_to", "folio", "status"}};
	int linkable = 0, unresolved = 0;

	const QList<Diagram *> diagrams = project.diagrams();
	for (Diagram *diagram : diagrams) {
			//The scene lists its items in a different order each run: by
			//label, then uuid, so two exports of one project are the same
		QList<Element *> elements = diagram->elements();
		std::sort(elements.begin(), elements.end(),
				  [](Element *a, Element *b) {
			const QString la = elementLabel(a), lb = elementLabel(b);
			if (la != lb)
				return la < lb;
			return a->uuid().toString() < b->uuid().toString();
		});
		for (Element *e : elements) {
			if (e->linkType() == Element::Simple)
				continue;
			++linkable;

			const QList<Element *> linked = e->linkedElements();
			QStringList names;
			for (Element *le : linked)
				names << elementLabel(le) % "(f"
					   % QString::number(folio.value(le, 0)) % ")";
			names.sort();

			QString status = "linked";
			if ((e->linkType() == Element::Master
				 || e->linkType() == Element::Slave)
				&& linked.isEmpty()) {
				status = "UNRESOLVED";
				++unresolved;
			}

			rows << QStringList{elementLabel(e), e->linkTypeToString(),
								names.join(", "),
								QString::number(folio.value(e, 0)), status};
		}
	}

	if (XlsxExport::isXlsxPath(output)) {
		QString error;
		if (!XlsxExport::writeRows(output, rows, &error)) {
			err << "Cannot write '" << output << "': " << error << "\n";
			return 1;
		}
		out << "Exported " << linkable << " linkable element(s), "
			<< unresolved << " unresolved -> " << output << "\n";
		return 0;
	}

	QString csv;
	for (const QStringList &row : rows) {
		QStringList fields;
		for (const QString &value : row)
			fields << csvField(value);
		csv += fields.join(";") % "\n";
	}

	QFile file(output);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
		err << "Cannot open '" << output << "' for writing.\n";
		return 1;
	}
	QTextStream fout(&file);
	fout << csv;
	file.close();
	out << "Exported " << linkable << " linkable element(s), "
		<< unresolved << " unresolved -> " << output << "\n";
	return 0;
}

/// Each device with a device type: is it drawn the way its type says?
/// One row per device (DeviceTypeCheck::check()): its type, how many parts
/// the type has, how many symbols it is drawn with, the parts not drawn
/// (listed) and the symbols beyond the type. status: complete, incomplete,
/// or unknown when the project has no type of that name.
int exportDeviceTypeCheck(QETProject &project, const QString &output)
{
	const QHash<Element *, int> folio = folioIndex(project);
	QList<Element *> unlinked;
	const auto devices = DeviceTypeCheck::check(&project, &unlinked);

	QString csv("device;device_type;status;parts;symbols;not_drawn;beyond;missing;folio;extra\n");
	int complete = 0, incomplete = 0, unknown = 0;
	for (const auto &device : devices) {
		QString status;
		QStringList missing;
		if (!device.known()) {
			status = "unknown";
			++unknown;
		} else {
			status = device.complete() ? "complete" : "incomplete";
			++(device.complete() ? complete : incomplete);
			for (int part : device.missing)
				missing << DeviceTypeCheck::partText(device.type.parts.at(part));
		}
		Element *head = device.symbols.isEmpty() ? nullptr : device.symbols.first().data();
		csv += csvField(device.designation) % ";"
			 % csvField(device.typeName) % ";"
			 % status % ";"
			 % (device.known() ? QString::number(device.type.parts.size()) : QString()) % ";"
			 % QString::number(device.symbols.size()) % ";"
			 % (device.known() ? QString::number(device.missing.size()) : QString()) % ";"
			 % (device.known() ? QString::number(device.beyond()) : QString()) % ";"
			 % csvField(missing.join(", ")) % ";"
			 % QString::number(folio.value(head, 0)) % ";"
			 % QString::number(DeviceTypeCheck::extraContacts(device)) % "\n";
	}
		//A contact linked to no master: a row of its own, status unlinked
	for (Element *contact : unlinked) {
		csv += csvField(elementLabel(contact)) % ";"
			 % csvField(DeviceTypeCheck::typeNameOf(contact->elementInformations()))
			 % ";unlinked;;1;;;;"
			 % QString::number(folio.value(contact, 0)) % ";\n";
	}

	QFile file(output);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
		err << "Cannot open '" << output << "' for writing.\n";
		return 1;
	}
	QTextStream fout(&file);
	fout << csv;
	file.close();
	out << "Checked " << devices.size() << " device(s) with a device type: "
		<< complete << " complete, " << incomplete << " incomplete, "
		<< unknown << " of an unknown type, " << unlinked.size()
		<< " contact(s) linked to no master -> " << output << "\n";
	return 0;
}

/// The project's device types as a list (DeviceTypeList): --export-device-types
/// gives every part of each type and its symbols' terminals,
/// --export-device-types-brief one row per type with the symbols using it.
int exportDeviceTypeList(QETProject &project, const QString &output, bool brief)
{
	const QHash<QString, int> used = DeviceTypeList::usedBy(&project);
	const QList<DeviceType> types = project.deviceTypes();
	const QString csv = DeviceTypeList::csv(types, brief ? DeviceTypeList::Kind::Brief
														 : DeviceTypeList::Kind::Full,
											brief ? &used : nullptr);
	QString error;
	if (!DeviceTypeList::write(output, csv, &error)) {
		err << "Cannot write '" << output << "': " << error << "\n";
		return 1;
	}
	out << "Listed " << types.size() << " device type(s) -> " << output << "\n";
	return 0;
}

/// Round-trip: load the project and write its XML back out, so an external
/// diff can reveal markup QET silently normalises (tolerated-but-invalid XML).
/// What can be read of the damaged .qetz @p input, written to the .qet
/// @p output, and what was left out (QetContainer::recover()).
int recoverProject(const QString &input, const QString &output)
{
	QFile file(input);
	if (!file.open(QIODevice::ReadOnly)) {
		err << "Cannot read '" << input << "': " << file.errorString() << "\n";
		return 2;
	}
	const QByteArray content = file.readAll();
	if (!QetContainer::isZip(content)) {
		err << "'" << input << "' is not a .qetz project; a .qet opens as it is, or can be fixed in a text editor\n";
		return 2;
	}
	QDomDocument document;
	QStringList lost;
	QString error;
	if (!QetContainer::recover(content, &document, &lost, &error)) {
		err << "Nothing can be recovered from '" << input << "': " << error << "\n";
		return 1;
	}
	if (!QET::writeXmlFile(document, output, &error)) {
		err << "Cannot write '" << output << "': " << error << "\n";
		return 1;
	}
	out << "Recovered " << input << " -> " << output << "\n";
	if (lost.isEmpty()) {
		out << "Nothing was left out.\n";
	} else {
		out << "Left out:\n";
		for (const QString &item : std::as_const(lost))
			out << "  " << item << "\n";
	}
	return 0;
}

int resaveProject(QETProject &project, const QString &output)
{
		//A .qetdb (experimental), whatever the setting: tests and conversions
	if (QetDbFile::isDatabasePath(output)) {
		QString error;
		if (!QetDbFile::save(*project.dataBase(), output, &error)) {
			err << "Cannot write '" << output << "': " << error << "\n";
			return 1;
		}
		out << "Re-saved project -> " << output << "\n";
		return 0;
	}
	if (QETProject::isContainerPath(output)) {
		QString error;
		if (!project.writeContainerFile(output, &error)) {
			err << "Cannot write '" << output << "': " << error << "\n";
			return 1;
		}
		out << "Re-saved project -> " << output << "\n";
		return 0;
	}
		//Folios not built (lazy folios) written as read when that is
		//what building them would write (QETProject::toXml())
	QHash<int, QByteArray> kept_folios;
	const QDomDocument doc = project.toXml(&kept_folios);
		//Through a temporary file, as the GUI saves: a run stopped
		//part-way leaves the previous file
	QString error;
	if (!QET::writeXmlText(QETProject::spliceKeptFolios(doc.toString(4), kept_folios).toUtf8(), output, &error)) {
		err << "Cannot write '" << output << "': " << error << "\n";
		return 1;
	}
	out << "Re-saved project -> " << output << "\n";
	return 0;
}

/// Stamp title-block fields onto every folio (and the project default), then
/// save.  Each assignment is "key=value".  Standard keys map to the documented
/// title-block fields; "date=today" uses the current date; any other key is
/// stored as a custom title-block field.  Aimed at CI/revision workflows
/// (e.g. set revision + date before exporting a new revision).
int setTitleBlock(QETProject &project, const QString &output,
				  const QStringList &assignments)
{
	if (assignments.isEmpty()) {
		err << "No field assignments given (expected key=value).\n";
		return 2;
	}

	// Parse "key=value" assignments up front so a bad one fails before writing.
	QList<QPair<QString, QString>> fields;
	for (const QString &a : assignments) {
		const int eq = a.indexOf('=');
		if (eq <= 0) {
			err << "Bad assignment '" << a << "' (expected key=value).\n";
			return 2;
		}
		const QString key = a.left(eq);
		const QString val = a.mid(eq + 1);
		if (key.compare("date", Qt::CaseInsensitive) == 0
			&& val.compare("today", Qt::CaseInsensitive) != 0
			&& !QDate::fromString(val, Qt::ISODate).isValid()) {
			err << "Bad date '" << val << "' (expected YYYY-MM-DD or 'today').\n";
			return 2;
		}
		fields << qMakePair(key, val);
	}

	auto apply = [&](TitleBlockProperties &p) {
		for (const auto &f : fields) {
			const QString k = f.first.toLower();
			const QString &v = f.second;
			if      (k == "title")    p.title    = v;
			else if (k == "author")   p.author   = v;
			else if (k == "filename") p.filename = v;
			else if (k == "plant")    p.plant    = v;
			else if (k == "location") p.locmach  = v;
			else if (k == "revision") p.indexrev = v;
			else if (k == "version")  p.version  = v;
			else if (k == "date") {
				p.date = (v.compare("today", Qt::CaseInsensitive) == 0)
						 ? QDate::currentDate()
						 : QDate::fromString(v, Qt::ISODate);
				// An explicit date is only honoured when the folio is in
				// "use the date value" mode (not "now"/"null").
				p.useDate = TitleBlockProperties::UseDateValue;
			}
			else // unknown key -> custom title-block field
				p.context.addValue(f.first, v);
		}
	};

	// Project default (the template applied to new folios).
	TitleBlockProperties def = project.defaultTitleBlockProperties();
	apply(def);
	project.setDefaultTitleBlockProperties(def);

	// Every existing folio's own title block.
	int folios = 0;
	const QList<Diagram *> diagrams = project.diagrams();
	for (Diagram *diagram : diagrams) {
		TitleBlockProperties p =
			diagram->border_and_titleblock.exportTitleBlock();
		apply(p);
		diagram->border_and_titleblock.importTitleBlock(p);
		++folios;
	}

	if (QETProject::isContainerPath(output)) {
		QString error;
		if (!project.writeContainerFile(output, &error)) {
			err << "Cannot write '" << output << "': " << error << "\n";
			return 1;
		}
	} else {
			//Folios not built (lazy folios) written as read when that
			//is what building them would write (QETProject::toXml())
		QHash<int, QByteArray> kept_folios;
		const QDomDocument doc = project.toXml(&kept_folios);
		QString error;
		if (!QET::writeXmlText(QETProject::spliceKeptFolios(doc.toString(4), kept_folios).toUtf8(), output, &error)) {
			err << "Cannot write '" << output << "': " << error << "\n";
			return 1;
		}
	}
	out << "Stamped " << fields.size() << " field(s) on "
		<< folios << " folio(s) -> " << output << "\n";
	return 0;
}

/// One CSV field as RFC 4180 has it: quoted when it holds a comma, a quote
/// or a line break, its quotes doubled.
QString rfcCsvField(const QString &value)
{
	if (value.contains(QLatin1Char(',')) || value.contains(QLatin1Char('"'))
			|| value.contains(QLatin1Char('\n')) || value.contains(QLatin1Char('\r')))
	{
		QString escaped = value;
		escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
		return QLatin1Char('"') % escaped % QLatin1Char('"');
	}
	return value;
}

/// Run @p sql on the .qetdb @p file itself, without opening the project:
/// on a copy, once it passes the checks of an open, read-only, with the
/// public views made as TEMP views (a file saved before them answers the
/// same). @p print is given the rows.
/// @return 0, 1 with @p error saying why, or 2 when @p print failed and
/// said why itself
template <typename Print>
int queryDatabaseFile(const QString &file, const QString &sql, Print print, QString *error)
{
	QTemporaryDir dir;
	const QString copy = dir.filePath(QStringLiteral("query.qetdb"));
	if (!dir.isValid() || !QFile::copy(file, copy)) {
		*error = QStringLiteral("the file could not be read");
		return 1;
	}
	if (!QetDbFile::isReadable(copy, error)) return 1;
	const QString name = QStringLiteral("qet_query_") + QUuid::createUuid().toString();
	int result = 1;
	{
		QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
		db.setDatabaseName(copy);
		db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
		if (!db.open()) {
			*error = db.lastError().text();
		} else {
			{
				QSqlQuery views(db);
				for (QString statement : projectDataBase::publicViewStatements()) {
					statement.replace(QStringLiteral("CREATE VIEW "), QStringLiteral("CREATE TEMP VIEW "));
					if (!views.exec(statement)) {
						*error = views.lastError().text();
						break;
					}
				}
			}
				//The potential check's TEMP table and views, made on this
				//connection when the query names one
			static const QRegularExpression potential_objects(
					QStringLiteral("\\b(wire_potential_view|potential_view|potential_member|potential_mismatch)\\b"),
					QRegularExpression::CaseInsensitiveOption);
			if (error->isEmpty() && potential_objects.match(sql).hasMatch())
				projectDataBase::potentialTypeMismatchesOf(db);
			if (error->isEmpty() && projectDataBase::isReadOnlySelect(sql, error)) {
				QSqlQuery query = QETSql::execReadOnly(db, sql, error);
				if (error->isEmpty() && query.lastError().isValid())
					*error = query.lastError().text();
				if (error->isEmpty())
					result = print(file, query) ? 0 : 2;
			}
			db.close();
		}
	}
	QSqlDatabase::removeDatabase(name);
	return result;
}

/// --query: run @p sql on the project database of each of @p files in
/// turn, as qet.query() runs it (read-only, one SELECT), and print every
/// row with the file it came from first: CSV, or a JSON array of objects
/// with @p json. A .qetdb is read itself, without opening the project
/// (QET_QUERY_OPEN_PROJECT=1 opens it as the others). A file that cannot
/// be opened or queried is reported on stderr and the others still run;
/// the exit code says whether any failed.
int queryProjects(const QString &sql, const QStringList &files, bool json)
{
	QStringList columns;
	QJsonArray json_rows;
		//The rows of @p query, run on @p file; false, said on stderr, if
		//they could not all be printed
	const auto print = [&](const QString &file, QSqlQuery &query) {
		const QSqlRecord record = query.record();
		QStringList names{QStringLiteral("project")};
		for (int i = 0 ; i < record.count() ; ++i)
			names << record.fieldName(i);
		if (columns.isEmpty()) {
			columns = names;
			if (!json) {
				QStringList header;
				for (const QString &name : std::as_const(columns))
					header << rfcCsvField(name);
				out << header.join(QLatin1Char(',')) << "\n";
			}
		} else if (names != columns) {
			err << file << ": the query gives other columns than for the first file\n";
			return false;
		}
		int rows = 0;
		bool complete = true;
		while (query.next()) {
				//A query that never stops producing rows (a recursive CTE)
				//stops here, as qet.query() does
			if (++rows > projectDataBase::MaxResultRows) {
				err << file << ": result cut at " << projectDataBase::MaxResultRows
					<< " rows; add a LIMIT or a WHERE clause\n";
				complete = false;
				break;
			}
			if (json) {
				QJsonObject row{{QStringLiteral("project"), file}};
				for (int i = 0 ; i < record.count() ; ++i)
					row.insert(record.fieldName(i), QJsonValue::fromVariant(query.value(i)));
				json_rows.append(row);
			} else {
				QStringList fields{rfcCsvField(file)};
				for (int i = 0 ; i < record.count() ; ++i)
					fields << (query.isNull(i) ? QString() : rfcCsvField(query.value(i).toString()));
				out << fields.join(QLatin1Char(',')) << "\n";
			}
		}
		out.flush();
		return complete;
	};

	const bool open_every_project = qEnvironmentVariableIntValue("QET_QUERY_OPEN_PROJECT") == 1;
	bool failed = false;
	for (const QString &file : files) {
		if (!QFileInfo::exists(file)) {
			err << file << ": not found\n";
			failed = true;
			continue;
		}
		QString error;
		if (QetDbFile::isDatabasePath(file) && !open_every_project) {
			const int result = queryDatabaseFile(file, sql, print, &error);
			if (result == 1) err << file << ": " << error << "\n";
			if (result != 0) failed = true;
			continue;
		}
		QETProject project(file);
		if (project.state() != QETProject::Ok) {
			err << file << ": cannot be opened (state " << project.state() << ")\n";
			failed = true;
			continue;
		}
		QSqlQuery query = project.dataBase()->newQuery(sql, &error);
		if (error.isEmpty() && query.lastError().isValid())
			error = query.lastError().text();
		if (!error.isEmpty()) {
			err << file << ": " << error << "\n";
			failed = true;
			continue;
		}
		if (!print(file, query)) failed = true;
	}
	if (json)
		out << QJsonDocument(json_rows).toJson(QJsonDocument::Indented);
	return failed ? 1 : 0;
}

} // anonymous namespace

namespace CLIExport {

bool isExportRequest(const QStringList &args)
{
	for (const QString &a : args)
		if (exportFlags().contains(a))
			return true;
	return false;
}

int run(const QStringList &args)
{
	// --show-terminals is a standalone switch (not tied to a position),
	// so pull it out before the positional project/output arguments are
	// collected below.
	QStringList filtered = args;
	const bool showTerminals = filtered.removeAll("--show-terminals") > 0;
	const bool embedProject = filtered.removeAll("--embed-project") > 0;
	const bool markJumpTargets = filtered.removeAll("--mark-jump-targets") > 0;
	const bool bookmarks = filtered.removeAll("--bookmarks") > 0;
	const bool linkReportArrows = filtered.removeAll("--link-report-arrows") > 0;
	const bool dxfBlocks = filtered.removeAll("--dxf-blocks") > 0;
	const bool dxfAttributes = filtered.removeAll("--dxf-attributes") > 0;
	const bool svgSmallPictures = filtered.removeAll("--svg-small-pictures") > 0;
	// --no-slaves and --no-junctions leave rows out of --export-bom.
	const bool includeSlaves = filtered.removeAll("--no-slaves") == 0;
	const bool includeJunctions = filtered.removeAll("--no-junctions") == 0;
	const bool ignoreLock = filtered.removeAll("--ignore-lock") > 0;
	const bool json = filtered.removeAll("--json") > 0;
	const bool grid = filtered.removeAll("--grid") > 0;
	const bool fullDesignation = filtered.removeAll("--full-designation") > 0;
	// --folio-group G [--folio-subgroup S]: export only the folios of one
	// folio group, or of one sub-group of it (issue #730)
	std::optional<FolioGroupSelection::Choice> folioChoice;
	QString folioSubgroup;
	bool hasFolioSubgroup = false;
	for (const char *name : {"--folio-group", "--folio-subgroup"}) {
		const int i = filtered.indexOf(QLatin1String(name));
		if (i < 0)
			continue;
		if (i + 1 >= filtered.size() || filtered.at(i + 1).isEmpty()
				|| filtered.at(i + 1).startsWith(QLatin1String("--"))) {
			err << name << " needs a name.\n";
			return 2;
		}
		const QString value = filtered.at(i + 1);
		filtered.remove(i, 2);
		if (filtered.contains(QLatin1String(name))) {
			err << name << " is given more than once.\n";
			return 2;
		}
		if (qstrcmp(name, "--folio-group") == 0) {
			folioChoice = FolioGroupSelection::Choice{value, {}, false, 0};
		} else {
			folioSubgroup = value;
			hasFolioSubgroup = true;
		}
	}
	if (hasFolioSubgroup) {
		if (!folioChoice) {
			err << "--folio-subgroup needs --folio-group.\n";
			return 2;
		}
		folioChoice->subgroup = folioSubgroup;
		folioChoice->has_subgroup = true;
	}

	QString flag;
	QStringList rest;
	for (int i = 0; i < filtered.size(); ++i) {
		if (exportFlags().contains(filtered.at(i))) {
			flag = filtered.at(i);
			for (int j = i + 1; j < filtered.size(); ++j)
				rest << filtered.at(j);
			break;
		}
	}
	const QString format = exportFlags().value(flag);
	if (folioChoice && format != "pdf" && format != "png" && format != "svg"
		&& format != "dxf") {
		err << "--folio-group only applies to --export-pdf, --export-png, "
			   "--export-svg and --export-dxf.\n";
		return 2;
	}
	if (fullDesignation && format != "labels") {
		err << "--full-designation only applies to --export-labels.\n";
		return 2;
	}

	// --check-elements operates on an element file/directory, not a project.
	if (format == "check") {
		if (rest.isEmpty()) {
			err << "Usage: qelectrotech --check-elements "
				   "<element.elmt | directory> [--grid]\n";
			return 2;
		}
		return checkElements(rest.at(0), grid);
	}

	// --export-library lists the symbols and macros of a folder, not a project
	if (format == "library") {
		if (rest.size() < 2 || !QFileInfo(rest.at(0)).isDir()) {
			err << "Usage: qelectrotech --export-library <folder>"
				   " <output.csv>\n";
			return 2;
		}
		const QList<LibraryListing::Row> rows =
				LibraryListing().scan(rest.at(0));
		QString error;
		if (!LibraryListing::write(rows, rest.at(1), &error)) {
			err << "Cannot write '" << rest.at(1) << "': " << error << "\n";
			return 1;
		}
		out << "Listed " << rows.size() << " symbol(s) and macro(s) -> "
			<< rest.at(1) << "\n";
		return 0;
	}

	// --import-eplan turns manufacturer data in EPLAN formats into elements
	// of a collection folder, as File > Import > Import part... does: by
	// default the technical data with a generic symbol, the manufacturer's
	// own drawing only with --manufacturer-graphics.
	if (format == "importeplan") {
		QStringList positional;
		QHash<QString, QString> opts;
		bool force = false;
		QStringList types;   // --type may be given several times (macro package)
		AasxImportOptions aasx_options;
		EdzImportOptions edz_options;
		bool graphics = false;
		for (int i = 0; i < rest.size(); ++i) {
			const QString &a = rest.at(i);
			if (a == "--force") {
				force = true;
			} else if (a == "--all") {
				opts.insert("all", "1");
			} else if (a == "--aasx-element") {
				aasx_options.build_element = true;
			} else if (a == "--aasx-files") {
				aasx_options.copy_files = true;
			} else if (a == "--manufacturer-graphics") {
				graphics = true;
			} else if (a == "--overview") {
				edz_options.overview = true;
			} else if (a == "--single-line") {
				edz_options.single_line = true;
			} else if (a == "--no-panel-layout") {
				edz_options.panel_layout = false;
			} else if (a == "--product-picture") {
				edz_options.product_picture = true;
			} else if (a == "--merge-split") {
				edz_options.merge_split = true;
			} else if (a == "--part" && i + 1 < rest.size()) {
				edz_options.parts << rest.at(++i);
			} else if (a.startsWith("--") && i + 1 < rest.size()) {
				if (a == "--type") types << rest.at(i + 1);
				opts.insert(a.mid(2), rest.at(++i));
			} else {
				positional << a;
			}
		}
		// articles out of a manufacturer's macro package: the package is an
		// option, the collection folder the only positional argument
		if (opts.contains("macro-package")) {
			const bool all = opts.contains("all");
			if (positional.size() != 1 || (types.isEmpty() && !all)) {
				err << "Usage: qelectrotech --import-eplan <collection_dir> --macro-package <zip | folder> "
				       "(--type T [--type T2 ...] | --all) [--category C] [--manufacturer-graphics]\n";
				return 2;
			}
			MacroPackage package;
			if (!package.open(opts.value("macro-package"))) {
				err << package.errorString() << "\n";
				return 1;
			}
			if (all) {
				types.clear();
				for (const MacroPackageArticle &a : package.articles()) types << a.type();
			}
			EplanPartImporter importer;
			// the macro drawings as the other sources: generic symbols
			// unless --manufacturer-graphics
			importer.setManufacturerGraphics(graphics);
			if (graphics)
				err << "Warning: --manufacturer-graphics reproduces the manufacturer's own "
				       "drawings. They are protected by the rights of their owner: you are "
				       "responsible for the terms of use of the source, and the elements must "
				       "not be redistributed or published unless the source allows it.\n";
			const bool ok = importer.importMacroPackage(
				package, types, opts.value("category"), positional.at(0),
				[all](int done, int total, const QString &type) {
					if (all && done % 100 == 0) {
						err << done << " / " << total << "  " << type << "\n";
						err.flush();
					}
					return true;
				});
			err << types.size() << " articles: " << importer.importedCount() << " imported ("
			    << importer.writtenPaths().size() << " elements), " << importer.skippedCount()
			    << " left as they were (type folder exists), " << importer.failed().size() << " failed\n";
			for (const QString &f : importer.failed())
				err << "  failed: " << f << "\n";
			for (const QString &m : importer.messages())
				out << m << "\n";
			for (const QString &p : importer.writtenPaths())
				out << "-> " << QDir::toNativeSeparators(p) << "\n";
			out.flush();
			if (!ok) {
				err << opts.value("macro-package") << ": " << importer.errorString() << "\n";
				return 1;
			}
			return 0;
		}
		if (positional.size() < 2) {
			err << "Usage: qelectrotech --import-eplan <package.zip | folder | file.dxf | file.edz | file.dwg | file.aasx> "
			       "<collection_dir> [--category C] [--manufacturer M --type T] [--edz part.edz] "
			       "[--wspak part.wspak] [--manufacturer-graphics] [--aasx-element] [--aasx-files] [--force]\n"
			       "       [.edz: --overview] [--single-line] [--no-panel-layout] [--product-picture]\n"
			       "       [--merge-split] [--part KEY ...]\n"
			       "       qelectrotech --import-eplan <collection_dir> --macro-package <zip | folder> "
			       "(--type T [--type T2 ...] | --all) [--category C] [--manufacturer-graphics]\n"
			       "  --manufacturer-graphics  also reproduce the manufacturer's drawing "
			       "(DXF, DWG, macro); off: generic symbols from the technical data\n"
			       "  --force         also overwrite elements edited since their import\n"
			       "  --overview, --single-line  .edz: also these variants of its macros\n"
			       "  --product-picture  .edz: also an element with the product picture;\n"
			       "                  the same terms as --manufacturer-graphics apply\n"
			       "  --merge-split   .edz: also one element with all parts of a split device\n"
			       "  --part KEY      .edz: only this part (e.g. INO.GE20-4DI); repeatable\n"
			       "  --aasx-element  .aasx: also build the element from its EDZ/DXF/DWG\n"
			       "  --aasx-files    .aasx: also copy its documents and STEP model; you are\n"
			       "                  responsible for the manufacturer's terms of use and must\n"
			       "                  not republish them unless the source allows it\n";
			return 2;
		}
		EplanPartImporter importer;
		// elements edited since their import are kept unless forced
		importer.setForce(force);
		importer.setManufacturerGraphics(graphics);
		if (graphics)
			err << "Warning: --manufacturer-graphics reproduces the manufacturer's own "
			       "drawings. They are protected by the rights of their owner: you are "
			       "responsible for the terms of use of the source, and the elements must "
			       "not be redistributed or published unless the source allows it.\n";
		if (edz_options.product_picture)
			err << "Warning: --product-picture takes over the manufacturer's picture of "
			       "the part. It is protected by the rights of its owner: you are "
			       "responsible for the terms of use of the source, and the elements must "
			       "not be redistributed or published unless the source allows it.\n";
		const QString source = positional.at(0);
		const QString suffix = QFileInfo(source).suffix();
		const bool single_dxf = suffix.compare("dxf", Qt::CaseInsensitive) == 0;
		const bool edz = suffix.compare("edz", Qt::CaseInsensitive) == 0;
		const bool dwg = suffix.compare("dwg", Qt::CaseInsensitive) == 0;
		const bool aasx = suffix.compare("aasx", Qt::CaseInsensitive) == 0;
		bool ok;
		if (aasx) {
			// the Digital Nameplate of the package names manufacturer and type;
			// element, documents and 3D model only on request
			ok = importer.importAasx(source, opts.value("category", "General"), positional.at(1),
						 aasx_options);
			if (aasx_options.copy_files)
				out << "The copied documents and 3D model are the manufacturer's: you are "
				       "responsible for their terms of use; do not republish them unless the "
				       "source allows it.\n";
		} else if (dwg) {
			// manufacturer and type may come from the WSCAD Universe package instead
			ok = importer.importDwg(source, opts.value("wspak"), opts.value("manufacturer"),
						opts.value("category", "General"), opts.value("type"),
						positional.at(1));
		} else if (edz || single_dxf) {
			if (opts.value("manufacturer").isEmpty() || opts.value("type").isEmpty()) {
				err << "--import-eplan: " << (edz ? "an .edz part" : "a single DXF")
				    << " needs --manufacturer and --type\n";
				return 2;
			}
			ok = edz ? importer.importEdz(source, opts.value("manufacturer"),
						      opts.value("category", "General"), opts.value("type"),
						      positional.at(1), edz_options)
				 : importer.importDxf(source, opts.value("edz"), opts.value("manufacturer"),
						      opts.value("category", "General"), opts.value("type"),
						      positional.at(1));
		} else {
			ok = importer.importPackage(source, opts.value("category"), positional.at(1));
		}
		for (const QString &m : importer.messages())
			out << m << "\n";
		for (const QString &p : importer.writtenPaths())
			out << "-> " << QDir::toNativeSeparators(p) << "\n";
		if (!importer.keptPaths().isEmpty())
			out << importer.keptPaths().size() << " element(s) kept as they are; --force overwrites them\n";
		out.flush();
		if (!ok) {
			err << source << ": " << importer.errorString() << "\n";
			return 1;
		}
		return 0;
	}

	// --recover reads what it can of a damaged .qetz, which a project
	// cannot be opened from.
	if (format == "recover") {
		if (rest.size() < 2) {
			err << "Usage: qelectrotech --recover <damaged.qetz> <output.qet>\n";
			return 2;
		}
		return recoverProject(rest.at(0), rest.at(1));
	}

	// --history lists the saves a .qetdb keeps; --history-on and
	// --history-off make it keep them or drop them (QETDB-S6-SCOPE.md)
	if (format == "history" || format == "historyon" || format == "historyoff") {
		if (rest.isEmpty() || !QetDbFile::isDatabasePath(rest.at(0))) {
			err << "Usage: qelectrotech " << flag << " <project.qetdb>\n";
			return 2;
		}
		QString error;
		if (format == "history") {
			const QStringList lines = QetDbFile::history(rest.at(0), &error);
			if (lines.isEmpty()) {
				err << rest.at(0) << ": " << error << "\n";
				return 1;
			}
			for (const QString &line : lines)
				out << line << "\n";
			out.flush();
			return 0;
		}
		if (!QetDbFile::setHistory(rest.at(0), format == "historyon", &error)) {
			err << "Cannot change the history of " << rest.at(0) << ": " << error << "\n";
			return 1;
		}
		return 0;
	}

	// --history-diff says what changed between two of a .qetdb's revisions
	// (QETDB-S6-SCOPE.md S6-3)
	if (format == "historydiff") {
		bool from_number = false, to_number = false;
		const qint64 from = rest.value(1).toLongLong(&from_number);
		const qint64 to = rest.value(2).toLongLong(&to_number);
		if (rest.size() < 3 || !from_number || !to_number || !QetDbFile::isDatabasePath(rest.at(0))) {
			err << "Usage: qelectrotech --history-diff <project.qetdb> <revision> <later revision>\n";
			return 2;
		}
		QString error;
		const QStringList lines = QetDbFile::historyDiff(rest.at(0), from, to, &error);
		if (lines.isEmpty()) {
			err << rest.at(0) << ": " << error << "\n";
			return 1;
		}
		for (const QString &line : lines)
			out << line << "\n";
		out.flush();
		return 0;
	}

	// --history-keep keeps only a .qetdb's last saves (QETDB-S6-SCOPE.md S6-6)
	if (format == "historykeep") {
		bool number = false;
		const int saves = rest.value(1).toInt(&number);
		if (rest.size() < 2 || !number || !QetDbFile::isDatabasePath(rest.at(0))) {
			err << "Usage: qelectrotech --history-keep <project.qetdb> <saves, 0 for all>\n";
			return 2;
		}
		QString error;
		if (!QetDbFile::setHistoryLimit(rest.at(0), saves, &error)) {
			err << "Cannot limit the history of " << rest.at(0) << ": " << error << "\n";
			return 1;
		}
		return 0;
	}

	// --qetdb-repair writes a .qetdb with its damaged pages rebuilt from the
	// repair data it keeps, never the file itself (QETDB-S4C-PLAN.md P5).
	// Exit 0: a sound file written; 1: not repairable; 3: another program
	// changed it, written only with --back-to-save
	if (format == "qetdbrepair") {
		const bool back = rest.contains(QStringLiteral("--back-to-save"));
		rest.removeAll(QStringLiteral("--back-to-save"));
		if (rest.size() < 2 || !QetDbFile::isDatabasePath(rest.at(0)) || !QetDbFile::isDatabasePath(rest.at(1))
				|| QFileInfo(rest.at(0)).absoluteFilePath() == QFileInfo(rest.at(1)).absoluteFilePath()) {
			err << "Usage: qelectrotech --qetdb-repair <damaged.qetdb> <repaired.qetdb> [--back-to-save]\n";
			return 2;
		}
		QString error;
		QetDbFile::Repair found;
		const bool ok = QetDbFile::repair(rest.at(0), rest.at(1), &found, &error, back);
		out << "repair data: " << (found.parity ? (found.scanned ? "yes, read from its pages" : "yes") : "none") << "\n";
		if (found.edited) out << "another program changed it since its save\n";
		out << "damaged pages: " << found.bad_pages << "\n";
		if (found.header) out << "header rebuilt\n";
		if (found.parity_damaged) out << "its repair data was damaged: written again\n";
		if (found.beyond) out << "groups beyond repair: " << found.beyond << "\n";
		if (ok)
			out << "written: " << rest.at(1)
				<< (found.back_to_save ? " (back to the saved state)"
									   : found.repaired() ? " (repaired)" : " (nothing to repair)") << "\n";
		out.flush();
		if (ok) return 0;
		err << "Not written: " << error << "\n";
		return found.edited && !back ? 3 : 1;
	}

	// --last-change says which save last changed a symbol, a wire or a
	// folio (QETDB-S6-SCOPE.md S6-5)
	if (format == "lastchange") {
		if (rest.size() < 2 || !QetDbFile::isDatabasePath(rest.at(0))) {
			err << "Usage: qelectrotech --last-change <project.qetdb> <uuid>\n";
			return 2;
		}
		QString error;
		const QString line = QetDbFile::lastChange(rest.at(0), rest.at(1), &error);
		if (!error.isEmpty()) {
			err << rest.at(0) << ": " << error << "\n";
			return 1;
		}
		out << (line.isEmpty() ? QStringLiteral("not changed by a save it keeps") : line) << "\n";
		out.flush();
		return 0;
	}

	// --revision writes a .qetdb as it was at one of its revisions;
	// --export-delivery writes it without its history (QETDB-S6-SCOPE.md)
	if (format == "revision" || format == "delivery") {
		const int needed = format == "revision" ? 3 : 2;
		bool number = true;
		const qint64 ord = format == "revision" ? rest.value(1).toLongLong(&number) : 0;
		if (rest.size() < needed || !number || !QetDbFile::isDatabasePath(rest.at(0))
				|| !QetDbFile::isDatabasePath(rest.at(needed - 1))) {
			err << (format == "revision"
					? "Usage: qelectrotech --revision <project.qetdb> <number> <output.qetdb>\n"
					: "Usage: qelectrotech --export-delivery <project.qetdb> <output.qetdb>\n");
			return 2;
		}
		QString error;
		bool same_digest = false;
		const bool ok = format == "revision"
				? QetDbFile::writeRevision(rest.at(0), ord, rest.at(2), &error, &same_digest)
				: QetDbFile::exportDelivery(rest.at(0), rest.at(1), &error);
		if (!ok) {
			err << "Cannot write " << rest.at(needed - 1) << " from " << rest.at(0) << ": " << error << "\n";
			return 1;
		}
		if (format == "revision")
			out << "Revision " << ord << " written to " << rest.at(2) << "; content digest "
				<< (same_digest ? "the one it was saved with" : "differs from the one it was saved with")
				<< "\n";
		out.flush();
		return 0;
	}

	// --from-database writes a project from the working copy a QElectroTech
	// that ended left behind, which a project cannot be opened from.
	if (format == "fromdb") {
		if (rest.size() < 2) {
			err << "Usage: qelectrotech --from-database <working-copy.sqlite> <output.qet>\n";
			return 2;
		}
		QString error;
		if (!projectDataBase::writeWorkingCopy(rest.at(0), rest.at(1), &error)) {
			err << "Cannot write " << rest.at(1) << " from " << rest.at(0) << ": " << error << "\n";
			return 1;
		}
		return 0;
	}

	// --query runs one query on many projects, each opened in turn.
	if (format == "query") {
		if (rest.size() < 2) {
			err << "Usage: qelectrotech --query <SQL> <project>... [--json]\n";
			return 2;
		}
		return queryProjects(rest.at(0), rest.mid(1), json);
	}

		//The list asked for, before the project is opened
	LabelListExport::Kind label_kind = LabelListExport::Devices;
	if (format == "labels" && !LabelListExport::kindFromString(rest.value(2), &label_kind)) {
		err << "Usage: qelectrotech --export-labels <project.qet> <output.csv|.xlsx> "
			   "devices|terminals|cables|wires [--full-designation]\n";
		return 2;
	}

	const QString input = rest.value(0);
	if (input.isEmpty()) {
		err << "Usage: qelectrotech " << flag << " <project.qet> <output>\n";
		return 2;
	}
	if (!QFileInfo::exists(input)) {
		err << "Project not found: " << input << "\n";
		return 2;
	}

	QETProject project(input);
	if (project.state() != QETProject::Ok) {
		err << "Failed to open project: " << input
			<< " (state " << project.state() << ")\n";
		return 1;
	}

	// --info writes JSON to stdout, or to an optional output file.
	if (format == "info")
		return exportInfo(project, rest.value(1));

	const QString output = rest.value(1);
	if (output.isEmpty()) {
		err << "Usage: qelectrotech " << flag
			<< " <project.qet> <output>\n";
		return 2;
	}
		//Only the drawings build the folios: diagrams() builds every
		//folio, which the other verbs leave to lazy loading
	const bool drawing = format == "pdf" || format == "png"
			|| format == "svg" || format == "dxf";
	QList<Diagram *> folios;
	if (drawing)
		folios = project.diagrams();
	if (drawing && folioChoice) {
		folios = FolioGroupSelection::select(folios, *folioChoice);
		if (folios.isEmpty()) {
			err << "No folio in group '" << folioChoice->text() << "'.";
			const QList<FolioGroupSelection::Choice> there =
				FolioGroupSelection::choices(project.diagrams());
			if (there.isEmpty()) {
				err << " The project has no folio groups.\n";
			} else {
				err << " Its groups are:\n";
				for (const FolioGroupSelection::Choice &c : there) {
					err << "  --folio-group \"" << c.group << "\"";
					if (c.has_subgroup)
						err << " --folio-subgroup \"" << c.subgroup << "\"";
					err << "  (" << c.count << " folio(s))\n";
				}
			}
			return 2;
		}
	}
	if (format == "pdf")
		return exportPdf(project, folios, output, showTerminals, embedProject,
						 markJumpTargets, bookmarks, linkReportArrows);
	if (embedProject)
		err << "--embed-project applies to --export-pdf only; ignored.\n";
	if (markJumpTargets)
		err << "--mark-jump-targets applies to --export-pdf only; ignored.\n";
	if (bookmarks)
		err << "--bookmarks applies to --export-pdf only; ignored.\n";
	if (linkReportArrows)
		err << "--link-report-arrows applies to --export-pdf only; ignored.\n";
	if (format == "dxf")
		return exportDxf(project, folios, output, showTerminals, dxfBlocks, dxfAttributes);
	if (format == "cables" || format == "wires")
		return exportCsv(project, format, output);
	if (format == "labels")
		return exportLabels(project, output, label_kind, fullDesignation);
	if (format == "bom")
		return exportBom(project, output, includeSlaves, includeJunctions);
	if (format == "wiring")
		return exportWiring(project, output);
	if (format == "nets")
		return exportNets(project, output);
	if (format == "links")
		return exportLinks(project, output);
	if (format == "devicetypes")
		return exportDeviceTypeCheck(project, output);
	if (format == "devicetypelist" || format == "devicetypebrief")
		return exportDeviceTypeList(project, output, format == "devicetypebrief");
		//The verbs that write a project file leave alone one that someone
		//has open (their lock beside it), unless told to: the read-only
		//verbs above never look at locks
	if ((format == "resave" || format == "settb") && !ignoreLock) {
		const ProjectLock::Holder holder = ProjectLock::liveHolder(output);
		if (holder.valid) {
			err << "'" << output << "' is open by " << holder.user << " on "
				<< holder.host << " (lock file " << ProjectLock::lockPathFor(output)
				<< "). Not writing it; close it there, write to another file, "
				   "or pass --ignore-lock.\n";
			return 1;
		}
	}
	if (format == "resave")
		return resaveProject(project, output);
	if (format == "settb")
		return setTitleBlock(project, output, rest.mid(2));
	return exportImages(project, folios, format, output, showTerminals,
						svgSmallPictures);
}

} // namespace CLIExport
