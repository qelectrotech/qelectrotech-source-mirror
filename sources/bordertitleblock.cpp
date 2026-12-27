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
#include "bordertitleblock.h"

#include "autoNum/assignvariables.h"
#include "bordercelllabels.h"
#include "createdxf.h"
#include "dxfexport.h"
#include <drawinglayers/drawinglayers.h>
#include "diagram.h"
#include "diagramposition.h"
#include "math.h"
#include "qetapp.h"
#include "qetversion.h"
#include "titleblocktemplate.h"
#include "titleblocktemplaterenderer.h"
#include "projectorigin.h"

#include "diagram.h"
#include "qetproject.h"
#include "dataBase/projectdatabase.h"
#include "utils/qetsettings.h"

#include <QLocale>
#include <QPainter>
#include <QRegularExpression>
#include <utility>

#define MIN_COLUMN_COUNT 3
#define MIN_ROW_COUNT 3
#define MIN_COLUMN_WIDTH 5.0
#define MIN_ROW_HEIGHT 5.0

/**
	@brief BorderTitleBlock::BorderTitleBlock
	Simple constructor:
	build a border by recovering the dimensions
	in the application configuration.

	\~French Constructeur simple :
	construit une bordure en recuperant les dimensions
	dans la configuration de l'application.
	\~ @param parent :
	\~French QObject parent de ce BorderTitleBlock
*/
BorderTitleBlock::BorderTitleBlock(QObject *parent) :
	QObject(parent)
{
	// at first, the internal titleblock template renderer uses the default titleblock template
	m_titleblock_template_renderer = new TitleBlockTemplateRenderer(this);
	m_titleblock_template_renderer -> setTitleBlockTemplate(QETApp::defaultTitleBlockTemplate());

	// dimensions par defaut du schema
	importBorder(BorderProperties());

	// contenu par defaut du cartouche
	importTitleBlock(TitleBlockProperties());

	display_titleblock_ = true;
	display_border_ = true;
	setFolioData(1, 1);
	updateRectangles();
}

/**
	@brief BorderTitleBlock::~BorderTitleBlock
	\~French Destructeur - ne fait rien
*/
BorderTitleBlock::~BorderTitleBlock()
{
}

/**
	@brief BorderTitleBlock::titleBlockRect
	@return the rectangle of the titleblock in scene coordinate.
*/
QRectF BorderTitleBlock::titleBlockRect() const
{
	if (m_edge == Qt::BottomEdge){
		// we get the reference point lower left corner of the work area
		qreal x = diagram_rect_.bottomLeft().x();
		qreal y = diagram_rect_.bottomLeft().y();
		qreal w = diagram_rect_.width();
		qreal h = m_titleblock_template_renderer -> height();
		Qt::Alignment align = titleBlockTemplateAlign();
		// if the alignment is along the bottom edge, raise the reference point to the height of the stamp and reduce it by the width of the ruler
		if(align.testFlag(Qt::AlignBottom)){
			y -= h;
			if (display_rows_){
				x += rows_header_width_;
				w -= rows_header_width_;
			}
		}
		qreal wb = m_titleblock_template_renderer -> titleBlockTemplate() -> width(qRound(w));
		qreal dw = w - wb;
		// align with the sheet border
		if (align.testFlag(Qt::AlignCenter) || align.testFlag(Qt::AlignHCenter)){
			x += dw/2;
			w = wb;
		}else if (align.testFlag(Qt::AlignRight)){
			x += dw;
			w = wb;
		}else if (align.testFlag(Qt::AlignLeft)){
			w = wb;
		}
		return QRectF(QPointF(x,y), QSize(w, h));
	}else{
		// we get the reference point lower left corner of the work area
		qreal x = diagram_rect_.topRight().x();
		qreal y = diagram_rect_.topRight().y();
		qreal w = m_titleblock_template_renderer -> height();
		qreal h = diagram_rect_.height();
		Qt::Alignment align = titleBlockTemplateAlign();
		// If aligning to the bottom edge, shift the reference point to the left by the height of the stamp, and lower its value by the height of the ruler.
		if(align.testFlag(Qt::AlignBottom)){
			x -= w;
			if (display_columns_){
				y += columns_header_height_;
				h -= columns_header_height_;
			}
		}
		qreal hb = m_titleblock_template_renderer -> titleBlockTemplate() -> width(qRound(h));
		qreal dh = h - hb;
		// align with the sheet border
		if (align.testFlag(Qt::AlignCenter) || align.testFlag(Qt::AlignHCenter)){
			y += dh/2;
			h = hb;
		}else if (align.testFlag(Qt::AlignRight)){
			h = hb;
		}else if (align.testFlag(Qt::AlignLeft)){
			y += dh;
			h = hb;
		}
		return QRectF(QPointF(x,y), QSize(w, h));
	}
}

/**
	@brief BorderTitleBlock::titleblockInformation
	@return
*/
DiagramContext BorderTitleBlock::titleblockInformation() const
{
	return m_titleblock_template_renderer->context();
}

/**
	@brief BorderTitleBlock::shownTitleblockInformation
	@return the title block's fields as drawn: in the project's active
	language, where titleblockInformation() keeps the words as written
*/
DiagramContext BorderTitleBlock::shownTitleblockInformation() const
{
	return m_titleblock_template_renderer->shownContext();
}

/**
	@brief BorderTitleBlock::setLanguages
	@param languages : the project's texts in other languages, which must
	outlive this title block
*/
void BorderTitleBlock::setLanguages(const ProjectLanguages *languages)
{
	m_titleblock_template_renderer->setLanguages(languages);
}

/**
	@brief BorderTitleBlock::titleBlockRectForQPainter
	@return The title block rect to use with the QPainter in the draw method.
	The returned rect is always horizontal
	(as displayed at the bottom of rect) only the top left change of pos
	according to the edge where the title block needs to be displayed.
	Rect according to edge:
	Bottom : top left is at the bottom left edge of the diagram rect.
	Right : top left is at the bottom right of diagram rect.
	Before using this rect you need to rotate the QPainter by -90°
	to snap the rect at the right edge of diagram.
*/
QRectF BorderTitleBlock::titleBlockRectForQPainter() const
{
	//Rect at bottom have same position and dimension of displayed rect
	QRectF titleblock = titleBlockRect();
	if (m_edge == Qt::BottomEdge)
		return titleBlockRect();
	else
		return QRectF(titleblock.bottomLeft(),
			       QSize(titleblock.height(), titleblock.width()));
}

/**
	@brief BorderTitleBlock::borderAndTitleBlockRect
	@return the bounding rectangle of diagram and titleblock.
	It's like unite outsideBorderRect and titleBlockRect.
	The rect is in scene coordinate
*/
QRectF BorderTitleBlock::borderAndTitleBlockRect() const
{
	return diagram_rect_ | titleBlockRect();
}

/**
	@brief BorderTitleBlock::columnsRect
	@return The columns rect in scene coordinate.
	If column is not displayed, return a null QRectF
*/
QRectF BorderTitleBlock::columnsRect() const
{
	if (!display_columns_) return QRectF();
	return QRectF (Diagram::margin,
		       Diagram::margin,
		       (columns_count_*columns_width_) + rows_header_width_,
		       columns_header_height_);
}

/**
	@brief BorderTitleBlock::rowsRect
	@return The rows rect in scene coordinate.
	If row is not displayed, return a null QRectF
*/
QRectF BorderTitleBlock::rowsRect() const
{
	if (!display_rows_) return QRectF();
	return QRectF (Diagram::margin,
		       Diagram::margin,
		       rows_header_width_,
		       (rows_count_*rows_height_) + columns_header_height_);
}

/**
	@brief BorderTitleBlock::outsideBorderRect
	@return The rect of outside border (diagram with columns and rows)
	The rect is in scene coordinate
*/
QRectF BorderTitleBlock::outsideBorderRect() const
{
	return QRectF (Diagram::margin,
		       Diagram::margin,
		       (columns_width_*columns_count_) + rows_header_width_,
		       (rows_height_*rows_count_) + columns_header_height_);
}

/**
	@brief BorderTitleBlock::insideBorderRect
	@return The rect of the inside border, in other word, the drawing area.
	This method take care about if rows or columns are displayed or not.
	The rect is in scene coordinate
*/
QRectF BorderTitleBlock::insideBorderRect() const
{
	qreal left = Diagram::margin;
	qreal top  = Diagram::margin;
	qreal width  = columns_width_*columns_count_;
	qreal height = rows_height_*rows_count_;

	display_rows_ ? left += rows_header_width_ : width += rows_header_width_;
	display_columns_ ? top += columns_header_height_ : height += columns_header_height_;

	return QRectF (left, top, width, height);
}

/**
	@brief BorderTitleBlock::cellsTopLeft
	Where convertPosition() and cellRect() start counting the cells.
	By default the top left of insideBorderRect(), as before.
	With QetSettings::cellFromDrawnHeaders() on, the top left of the
	first cell as draw() paints it: draw() puts the column headers after
	the row header width and the row headers after the column header
	height even when that header is hidden (CellRuler does the same, see
	cellruler.cpp), while insideBorderRect() then starts without it.
	Counting from insideBorderRect() gives the next column (row) in the
	last header width (height) of each one.
	@return the point the cells are counted from, in scene coordinate
*/
QPointF BorderTitleBlock::cellsTopLeft() const
{
	QPointF top_left = insideBorderRect().topLeft();
	if (QetSettings::cellFromDrawnHeaders()) {
		if (!display_rows_)    top_left.rx() += rows_header_width_;
		if (!display_columns_) top_left.ry() += columns_header_height_;
	}
	return top_left;
}

/**
	@brief BorderTitleBlock::titleBlockToXml
	Exports the title block current values to XML.
	@param xml_elmt the XML element attributes will be added to
*/
void BorderTitleBlock::titleBlockToXml(QDomElement &xml_elmt) {
	exportTitleBlock().toXml(xml_elmt);
}

/**
	@brief BorderTitleBlock::titleBlockFromXml
	Reads the title block values from XML.
	@param xml_elmt the XML element values will be read from
*/
void BorderTitleBlock::titleBlockFromXml(const QDomElement &xml_elmt) {
	TitleBlockProperties tbp;
	tbp.fromXml(xml_elmt);
	importTitleBlock(tbp);
}

/**
	@brief BorderTitleBlock::borderToXml
	Exports the border current settings to XML.
	@param xml_elmt the XML element attributes will be added to
*/
void BorderTitleBlock::borderToXml(QDomElement &xml_elmt) {
	xml_elmt.setAttribute("cols",        columnsCount());
	xml_elmt.setAttribute("colsize",     QString("%1").arg(columnsWidth()));
	xml_elmt.setAttribute("displaycols", columnsAreDisplayed() ? "true" : "false");

	xml_elmt.setAttribute("rows",        rowsCount());
	xml_elmt.setAttribute("rowsize",     QString("%1").arg(rowsHeight()));
	xml_elmt.setAttribute("displayrows", rowsAreDisplayed() ? "true" : "false");

	// attribut datant de la version 0.1 - laisse pour retrocompatibilite
	xml_elmt.setAttribute("height", QString("%1").arg(diagramHeight()));
}

/**
	@brief BorderTitleBlock::borderFromXml
	Reads the border settings from XML.
	@param xml_elmt the XML element values will be read from
*/
void BorderTitleBlock::borderFromXml(const QDomElement &xml_elmt) {
	bool ok;
	// columns count
	int cols_count = xml_elmt.attribute("cols").toInt(&ok);
	if (ok) setColumnsCount(cols_count);

	// columns width
	double cols_width = xml_elmt.attribute("colsize").toDouble(&ok);
	if (ok) setColumnsWidth(cols_width);

	// backward compatibility:
	//	diagrams saved with 0.1 version have a "height" attribute
	if (xml_elmt.hasAttribute("rows") && xml_elmt.hasAttribute("rowsize")) {
		// rows counts
		int rows_count = xml_elmt.attribute("rows").toInt(&ok);
		if (ok) setRowsCount(rows_count);

		// taille des lignes
		double rows_size = xml_elmt.attribute("rowsize").toDouble(&ok);
		if (ok) setRowsHeight(rows_size);
	} else {
		// hauteur du schema
		double height = xml_elmt.attribute("height").toDouble(&ok);
		if (ok) setDiagramHeight(height);
	}

	// rows and columns display
	displayColumns(xml_elmt.attribute("displaycols") != "false");
	displayRows(xml_elmt.attribute("displayrows") != "false");

	updateRectangles();
}

/**
	@brief BorderTitleBlock::exportTitleBlock
	@return the properties of the titleblock
	\~French les proprietes du cartouches
*/
TitleBlockProperties BorderTitleBlock::exportTitleBlock() const
{
	return current();
}

/**
	@brief BorderTitleBlock::localTitleBlock
	@return the properties of the titleblock this object holds itself,
	whether or not its folio is placed in a project
*/
TitleBlockProperties BorderTitleBlock::localTitleBlock() const
{
	TitleBlockProperties ip;

	ip.author = btb_author_;
	ip.date = btb_date_;
	ip.useDate = btb_useDate_;
	ip.title = btb_title_;
	ip.filename = btb_filename_;
	ip.plant = btb_plant_;
	ip.locmach = btb_locmach_;
	ip.folio_group = btb_folio_group_;
	ip.folio_subgroup = btb_folio_subgroup_;
	ip.higher_plant = btb_higher_plant_;
	ip.higher_location = btb_higher_location_;
	ip.document_kind = btb_document_kind_;
	ip.indexrev = btb_indexrev_;
	ip.version = btb_version_;
	ip.folio = btb_folio_;
	ip.template_name = titleBlockTemplateName();
	ip.display_at = m_edge;
	ip.auto_page_num = btb_auto_page_num_;
	ip.context = additional_fields_;
	ip.collection = QET::QetCollection::Embedded;

	return(ip);
}

/**
	@brief BorderTitleBlock::current
	@return the properties of the titleblock: for a folio placed in a
	project the project's store holds them, for any other this object's
	own copy.
*/
TitleBlockProperties BorderTitleBlock::current() const
{
	if (const TitleBlockProperties *s = stored())
		return *s;
	return localTitleBlock();
}

/**
	@brief BorderTitleBlock::stored
	@return the properties the project's store holds for this titleblock's
	folio, or nullptr if it is not placed. Read at once: the getters use it
	field by field, as label formulas ask for the folio and title of every
	symbol's folio, and copying the whole properties each time costs.
*/
const TitleBlockProperties *BorderTitleBlock::stored() const
{
	if (projectDataBase *store = placedStore())
		return store->storedFolioTitleBlock(m_owner_folio->uuid());
	return nullptr;
}

/**
	@brief BorderTitleBlock::storedBorder
	@return the properties the project's store holds for this folio's
	border, or nullptr if it is not placed.
*/
const BorderProperties *BorderTitleBlock::storedBorder() const
{
	if (projectDataBase *store = placedStore())
		return store->storedFolioBorder(m_owner_folio->uuid());
	return nullptr;
}

/**
	@brief BorderTitleBlock::storedFolioNumber
	@param index set to the stored folio index, when found
	@param total set to the stored folio total, when found
	@return whether the project's store holds a number for this folio
*/
bool BorderTitleBlock::storedFolioNumber(int *index, int *total) const
{
	if (projectDataBase *store = placedStore())
		return store->storedFolioNumber(m_owner_folio->uuid(), index, total);
	return false;
}

/**
	@brief BorderTitleBlock::setOwnerFolio
	@param folio : the folio this border and title block belongs to
*/
void BorderTitleBlock::setOwnerFolio(Diagram *folio)
{
	m_owner_folio = folio;
}

/**
	@brief BorderTitleBlock::placedStore
	@return the project database holding this titleblock's properties, or
	nullptr if its folio is not placed in a project
*/
projectDataBase *BorderTitleBlock::placedStore() const
{
	QETProject *project = m_owner_folio ? m_owner_folio->project() : nullptr;
	projectDataBase *store = project ? project->dataBase() : nullptr;
	return store && store->placedFolio(m_owner_folio->uuid()) == m_owner_folio
			? store : nullptr;
}

/**
	@brief BorderTitleBlock::storeTitleBlock
	Write this titleblock's properties to its project's store, once its
	folio is placed: every change of them comes through here.
*/
void BorderTitleBlock::storeTitleBlock()
{
	if (projectDataBase *store = placedStore())
		store->storeFolioTitleBlock(m_owner_folio->uuid(), localTitleBlock());
}

/**
	@brief BorderTitleBlock::storeBorder
	Write this folio's border properties to its project's store, once its
	folio is placed: every change of them comes through here.
*/
void BorderTitleBlock::storeBorder()
{
	if (projectDataBase *store = placedStore())
		store->storeFolioBorder(m_owner_folio->uuid(), exportBorder());
}

/**
	@brief BorderTitleBlock::storeFolioNumber
	Write this folio's index and total to its project's store, once its
	folio is placed: every change of them comes through here.
*/
void BorderTitleBlock::storeFolioNumber()
{
	//Read the members directly, not the getters: the getters check the
	//store first, which this call is about to update -- going through
	//them here would echo back the old stored value instead of the new
	//one, the same trap storeBorder() avoids with exportBorder().
	if (projectDataBase *store = placedStore())
		store->storeFolioNumber(m_owner_folio->uuid(), folio_index_, folio_total_);
}

/**
	@brief BorderTitleBlock::importTitleBlock
	@param ip the new properties of titleblock
*/
void BorderTitleBlock::importTitleBlock(const TitleBlockProperties &ip)
{
	btb_author_ = ip.author;
	btb_date_ = ip.date;
	btb_useDate_ = ip.useDate;
	btb_filename_ = ip.filename;
	btb_plant_ = ip.plant;
	btb_locmach_ = ip.locmach;
	btb_folio_group_ = ip.folio_group;
	btb_folio_subgroup_ = ip.folio_subgroup;
	btb_higher_plant_ = ip.higher_plant;
	btb_higher_location_ = ip.higher_location;
	btb_document_kind_ = ip.document_kind;
	btb_indexrev_ = ip.indexrev;
	btb_version_ = QetVersion::displayedVersion();
	btb_auto_page_num_ = ip.auto_page_num;
	additional_fields_ = ip.context;
	btb_title_ = ip.title;

	setFolio(ip.folio);

	if (m_edge != ip.display_at)
	{
		m_edge = ip.display_at;
		emit(displayChanged());
	}

	emit(needFolioData()); // Note: we expect additional data to be provided
	// through setFolioData(),
	// which in turn calls updateDiagramContextForTitleBlock().
	emit(needTitleBlockTemplate(ip.template_name));
	storeTitleBlock();
	emit informationChanged();
}

/**
	@brief BorderTitleBlock::exportBorder
	@return border properties
	\~French les proprietes de la bordure
*/
BorderProperties BorderTitleBlock::exportBorder()
{
		//Read the members directly, not the getters: a folio placed in a
		//project reads those back from the store, which storeBorder() is
		//about to update from this very value -- going through them here
		//would echo back the old stored value instead of the new one.
	BorderProperties bp;
	bp.columns_count = columns_count_;
	bp.columns_width = columns_width_;
	bp.columns_header_height = columns_header_height_;
	bp.display_columns = display_columns_;
	bp.rows_count = rows_count_;
	bp.rows_height = rows_height_;
	bp.rows_header_width = rows_header_width_;
	bp.display_rows = display_rows_;
	return(bp);
}

/**
	@brief BorderTitleBlock::importBorder
	@param bp : the new properties of the border
	\~French les nouvelles proprietes de la bordure
*/
void BorderTitleBlock::importBorder(const BorderProperties &bp) {
	setColumnsHeaderHeight(bp.columns_header_height);
	setColumnsCount(bp.columns_count);
	setColumnsWidth(bp.columns_width);
	displayColumns(bp.display_columns);
	setRowsHeaderWidth(bp.rows_header_width);
	setRowsCount(bp.rows_count);
	setRowsHeight(bp.rows_height);
	displayRows(bp.display_rows);
}

/**
	@brief BorderTitleBlock::titleBlockTemplate
	@return the titleblock template used to render the titleblock
	@see TitleBlockTemplateRenderer::titleBlockTemplate()
*/
const TitleBlockTemplate *BorderTitleBlock::titleBlockTemplate()
{
	return(m_titleblock_template_renderer -> titleBlockTemplate());
}

/**
	@brief BorderTitleBlock::setTitleBlockTemplate
	@param titleblock_template:
	The new titleblock template to use to render the titleblock
	@see TitleBlockTemplateRenderer::setTitleBlockTemplate()
*/
void BorderTitleBlock::setTitleBlockTemplate(
		const TitleBlockTemplate *titleblock_template) {
	m_titleblock_template_renderer -> setTitleBlockTemplate(
				titleblock_template);
	storeTitleBlock();
}

/**
	@brief BorderTitleBlock::titleBlockTemplateName
	@return The name of the template used to render the titleblock.
*/
QString BorderTitleBlock::titleBlockTemplateName() const
{
	QString tbt_name = m_titleblock_template_renderer -> titleBlockTemplate() -> name();
	return((tbt_name == "default") ? "" : tbt_name);
}

/**
	@brief BorderTitleBlock::titleBlockTemplateAlign
	@return Alignment of the template used for rendering the title block.
*/
Qt::Alignment BorderTitleBlock::titleBlockTemplateAlign() const
{
	return(m_titleblock_template_renderer -> titleBlockTemplate() -> align());
}

/**
	@brief BorderTitleBlock::titleBlockTemplateChanged
	This slot may be used to inform this class that the given title block
	template has changed.
	@param template_name : Name of the title block template that has changed
*/
void BorderTitleBlock::titleBlockTemplateChanged(const QString &template_name) {
	if (titleBlockTemplateName() != template_name) return;
	m_titleblock_template_renderer -> invalidateCache();
}

/**
	@brief BorderTitleBlock::titleBlockTemplateRemoved
	This slot has to be used to inform this class that the given title block
	template is about to be removed and is no longer accessible. This class
	will either use the provided optional TitleBlockTemplate or the default
	title block provided by QETApp::defaultTitleBlockTemplate()
	@param removed_template_name :
	Name of the title block template that has changed
	@param new_template (Optional) title block template to use instead
*/
void BorderTitleBlock::titleBlockTemplateRemoved(
		const QString &removed_template_name,
		const TitleBlockTemplate *new_template) {
	if (titleBlockTemplateName() != removed_template_name) return;

	if (new_template) {
		setTitleBlockTemplate(new_template);
	} else {
		setTitleBlockTemplate(QETApp::defaultTitleBlockTemplate());
	}
}

/**
	@brief BorderTitleBlock::displayTitleBlock
	@param di : true to display the title block, false otherwise
	\~French true pour afficher le cartouche, false sinon
*/
void BorderTitleBlock::displayTitleBlock(bool di) {
	bool change = (di != display_titleblock_);
	display_titleblock_ = di;
	if (change) emit(displayChanged());
}

/**
	@brief BorderTitleBlock::displayColumns
	@param dc : true to display the column headers, false otherwise
	\~French true pour afficher les entetes des colonnes, false sinon
*/
void BorderTitleBlock::displayColumns(bool dc) {
	bool change = (dc != display_columns_);
	display_columns_ = dc;
	if (change) {
		storeBorder();
		emit(displayChanged());
	}
}

/**
	@brief BorderTitleBlock::displayRows
	@param dr : true to display line headers, false otherwise
	\~French true pour afficher les entetes des lignes, false sinon
*/
void BorderTitleBlock::displayRows(bool dr) {
	bool change = (dr != display_rows_);
	display_rows_ = dr;
	if (change) {
		storeBorder();
		emit(displayChanged());
	}
}

/**
	@brief BorderTitleBlock::displayBorder
	@param db : true to display the border of the diagram, false otherwise
	\~French true pour afficher la bordure du schema, false sinon
	\~ @note : if the border display is deactivated,
	the rows and columns will not be drawn.
	\~French si l'affichage de la bordure est ainsi desactivee,
	les lignes et colonnes ne seront pas dessinees.
*/
void BorderTitleBlock::displayBorder(bool db) {
	bool change = (db != display_border_);
	display_border_  = db;
	if (change) emit(displayChanged());
}

/**
	@brief BorderTitleBlock::origin
	@return the corner the cells are counted from: the project's, or the one
	given to setOrigin() for a border that belongs to no built folio.
*/
ProjectOrigin::Mode BorderTitleBlock::origin() const
{
	if (m_owner_folio && m_owner_folio->project())
		return m_owner_folio->project()->origin();
	return m_origin;
}

/**
	@brief BorderTitleBlock::setOrigin
	For a border that belongs to no folio (one read from a project file);
	a folio's border follows its project.
*/
void BorderTitleBlock::setOrigin(ProjectOrigin::Mode mode)
{
	m_origin = mode;
	emit(displayChanged());
}

/**
	@brief BorderTitleBlock::columnAt
	@param i : the i-th column from the left, starting at 1
	@return the number that column carries: counted from the right when the
	origin is on the right
*/
int BorderTitleBlock::columnAt(int i) const
{
	return ProjectOrigin::reversedIsColumns(origin()) ? columns_count_ - i + 1 : i;
}

/**
	@brief BorderTitleBlock::rowAt
	@param i : the i-th row from the top, starting at 1
	@return the number of that row: counted from the bottom when the origin
	is at the bottom
*/
int BorderTitleBlock::rowAt(int i) const
{
	return ProjectOrigin::reversedIsRows(origin()) ? rows_count_ - i + 1 : i;
}

/**
	@brief BorderTitleBlock::rowLettersSkipIAndO
	@return true when the rows are labelled without I and O (IEC 61082-1
	5.7.3.4: they read like 1 and 0): a folio's border does so when its
	project is drawn to IEC, one that belongs to no folio when told to by
	setRowLettersSkipIAndO().
*/
bool BorderTitleBlock::rowLettersSkipIAndO() const
{
	if (m_owner_folio && m_owner_folio->project())
		return m_owner_folio->project()->drawingStandard()
				== QETProject::DrawingStandard::Iec;
	return m_row_letters_skip_i_and_o;
}

/**
	@brief BorderTitleBlock::setRowLettersSkipIAndO
	For a border that belongs to no folio (one read from a project file);
	a folio's border follows its project's drawing standard
	(rowLettersChanged()).
*/
void BorderTitleBlock::setRowLettersSkipIAndO(bool skip)
{
	m_row_letters_skip_i_and_o = skip;
	emit(displayChanged());
}

/**
	@brief BorderTitleBlock::rowLettersChanged
	The drawing standard of the folio's project changed, and with it the
	letters of the rows (rowLettersSkipIAndO()): repaint the border and the
	cell rulers.
*/
void BorderTitleBlock::rowLettersChanged()
{
	emit(displayChanged());
}

/**
	@brief BorderTitleBlock::rowLabel
	@param number : the number of a row, starting at 1 (see rowAt())
	@return the letters that row is labelled with
*/
QString BorderTitleBlock::rowLabel(int number) const
{
	return BorderCellLabels::rowLabel(number, rowLettersSkipIAndO());
}

/**
	@brief BorderTitleBlock::updateRectangles
	This method update the diagram rect according
	to the value of rows and columns (number and size)
*/
void BorderTitleBlock::updateRectangles()
{
	QRectF previous_diagram = diagram_rect_;
	diagram_rect_ = QRectF(Diagram::margin,
			       Diagram::margin,
			       diagramWidth(),
			       diagramHeight());
	if (diagram_rect_ != previous_diagram)
		emit(borderChanged(previous_diagram, diagram_rect_));
}

/**
	@brief BorderTitleBlock::draw
	Draw the border and the titleblock.
	@param painter : QPainter to use for draw this.
*/
void BorderTitleBlock::draw(QPainter *painter)
{
	//Set the QPainter
	painter -> save();
		//Use a pen color that contrasts with the background
	QColor border_color = Diagram::background_color.lightness() < 128
			       ? QColor(Qt::white) : QColor(Qt::black);
	QPen pen(border_color);
	painter -> setPen(pen);
	painter -> setBrush(Qt::NoBrush);

	QSettings settings;

	//Draw the borer
	if (display_border_) painter -> drawRect(diagram_rect_);

	painter -> setFont(QETApp::diagramTextsFont());

	//Draw the empty case at the top left of diagram when there is header
	if (display_border_ && (display_columns_ || display_rows_))
	{
		QRectF first_rectangle(
			diagram_rect_.topLeft().x(),
			diagram_rect_.topLeft().y(),
			rows_header_width_,
			columns_header_height_
		);
		painter -> drawRect(first_rectangle);
	}

		//Draw the nums of columns
	if (display_border_ && display_columns_) {
		const bool columns_start_at_zero =
				settings.value("border-columns_0", BorderCellLabels::defaultColumnsFromZero).toBool();
		for (int i = 1 ; i <= columns_count_ ; ++ i) {
			QRectF numbered_rectangle = QRectF(
				diagram_rect_.topLeft().x()
					+ (rows_header_width_
					   + ((i - 1) * columns_width_)),
				diagram_rect_.topLeft().y(),
				columns_width_,
				columns_header_height_
			);
			painter -> drawRect(numbered_rectangle);
			painter -> drawText(numbered_rectangle,
					    Qt::AlignVCenter
					    | Qt::AlignCenter,
				BorderCellLabels::columnLabel(
					columnAt(i), columns_start_at_zero));
		}
	}

		//Draw the nums of rows
	if (display_border_ && display_rows_) {
		for (int i = 1 ; i <= rows_count_ ; ++ i) {
			QRectF lettered_rectangle = QRectF(
				diagram_rect_.topLeft().x(),
				diagram_rect_.topLeft().y()
					+ (
						columns_header_height_
						+ ((i - 1)* rows_height_)
						),
				rows_header_width_,
				rows_height_
			);
			painter -> drawRect(lettered_rectangle);
			painter -> drawText(lettered_rectangle,
					    Qt::AlignVCenter
					    | Qt::AlignCenter,
				rowLabel(rowAt(i)));
		}
	}

		// render the titleblock, using the TitleBlockTemplate object
	if (display_titleblock_) {
		QRectF tbt_rect = titleBlockRectForQPainter();
		if (m_edge == Qt::BottomEdge)
		{
			painter -> translate(tbt_rect.topLeft());
			m_titleblock_template_renderer -> render(
						painter,
						tbt_rect.width());
			painter -> translate(-tbt_rect.topLeft());
		}
		else
		{
			painter->translate(tbt_rect.topLeft());
			painter->rotate(-90);
			m_titleblock_template_renderer -> render(
						painter,
						tbt_rect.width());
			painter->rotate(90);
			painter -> translate(-tbt_rect.topLeft());
		}
	}

	painter -> restore();
}

/**
	@brief BorderTitleBlock::drawDxf
	@param file_path
	@param color
*/
void BorderTitleBlock::drawDxf(
		QString &file_path,
		int color)
{
	// Transform to DXF scale.
	columns_header_height_ *= Createdxf::yScale;
	rows_height_           *= Createdxf::yScale;
	rows_header_width_     *= Createdxf::xScale;
	columns_width_         *= Createdxf::xScale;

	// draw the empty box that appears as soon as there is a header
	// dessine la case vide qui apparait des qu'il y a un entete
	if (display_border_ &&
		(display_columns_ ||
		 display_rows_)
		) {
		Createdxf::drawRectangle(
			file_path,
			double(diagram_rect_.topLeft().x()) * Createdxf::xScale,
			Createdxf::sheetHeight
					- double(diagram_rect_.topLeft().y())
					* Createdxf::yScale
					- columns_header_height_,
			rows_header_width_,
			columns_header_height_,
			color
		);
	}

	QSettings settings;

	// draw the numbering of the columns
	// dessine la numerotation des colonnes
	if (display_border_ &&
		display_columns_) {
	int offset = settings.value("border-columns_0", BorderCellLabels::defaultColumnsFromZero).toBool() ? -1 : 0;
		for (int i = 1 ; i <= columns_count_ ; ++ i) {
	    double xCoord = diagram_rect_.topLeft().x() * Createdxf::xScale +
					(rows_header_width_ + ((i - 1) *
					 columns_width_));
			double yCoord = Createdxf::sheetHeight
		    - diagram_rect_.topLeft().y()*Createdxf::yScale
					- columns_header_height_;
			double recWidth = columns_width_;
			double recHeight = columns_header_height_;
			Createdxf::drawRectangle(file_path, xCoord, yCoord,
						 recWidth, recHeight, color);

			Createdxf::drawTextAligned(file_path,
				QString::number(columnAt(i) + offset),
			   xCoord+recWidth/4,
			   yCoord + recHeight*0.5,
						   recHeight*0.7,
						   0,
						   0,
						   1,
						   2,
			   xCoord+recWidth/2,
			   1,
			   color);
	}
	}

	// draw line numbering
	// dessine la numerotation des lignes
	if (display_border_ && display_rows_) {
		for (int i = 1 ; i <= rows_count_ ; ++ i) {
			double xCoord = diagram_rect_.topLeft().x()
					* Createdxf::xScale;
	    double yCoord = Createdxf::sheetHeight
		    - diagram_rect_.topLeft().y()
					*Createdxf::yScale
					- (
						columns_header_height_
						+ ((i - 1)
						   * rows_height_) )
					- rows_height_;
			double recWidth = rows_header_width_;
			double recHeight = rows_height_;
			Createdxf::drawRectangle(file_path, xCoord, yCoord,
						 recWidth, recHeight, color);
			Createdxf::drawTextAligned(file_path,
				rowLabel(rowAt(i)),
			   xCoord+recWidth*0.1,
			   yCoord + recHeight*0.4,
						   recWidth*0.7,
						   0,
						   0,
						   1,
						   2,
						   xCoord+recWidth/2,
			   1,
			   color);
		}
	}

	// render the titleblock, using the TitleBlockTemplate object
	if (display_titleblock_) {
		QString tb_layer = DxfExport::Layer::TitleBlock;
		if (m_owner_folio && m_owner_folio->project()) {
			const auto dlayers = m_owner_folio->project()->drawingLayers();
			if (!dlayers.isEmpty()) {
				for (const auto &l : dlayers.layers) {
					if (l.fixed_kind == DrawingLayers::FixedKind::FrameAndTitleBlock) {
						tb_layer = DrawingLayers::dxfLayerName(l);
						break;
					}
				}
			}
		}
		Createdxf::layer = tb_layer;
			//Laid out horizontally, then turned like the QPainter in
			//draw(): a quarter turn counter-clockwise around its top
			//left, which for a title block at the right is the bottom
			//right of the diagram (issue #1339).
		QRectF rect = titleBlockRectForQPainter();
		QTransform dxf_transform;
		if (m_edge != Qt::BottomEdge)
		{
			const QPointF pivot(rect.left() * Createdxf::xScale,
					    Createdxf::sheetHeight
					    - rect.top() * Createdxf::yScale);
			dxf_transform.translate(pivot.x(), pivot.y());
			dxf_transform.rotate(90);
			dxf_transform.translate(-pivot.x(), -pivot.y());
		}
		m_titleblock_template_renderer -> renderDxf(rect,
							    rect.width(),
							    file_path,
							    color,
							    dxf_transform);
	}

	// Transform back to QET scale
	columns_header_height_ /= Createdxf::yScale;
	rows_height_		   /= Createdxf::yScale;
	rows_header_width_     /= Createdxf::xScale;
	columns_width_         /= Createdxf::xScale;

}

/**
	@brief BorderTitleBlock::setColumnsCount
	Allows you to change the number of columns.
	If this number of columns is less than the minimum required,
	it is this minimum which is used.

	\~French Permet de changer le nombre de colonnes.
	Si ce nombre de colonnes est inferieur au minimum requis,
	c'est ce minimum qui est utilise.
	\~ @param nb_c : new number of columns
	\~French nouveau nombre de colonnes
	\~ @see minNbColumns()
*/
void BorderTitleBlock::setColumnsCount(int nb_c) {
	if (nb_c == columnsCount()) return;
	columns_count_ = qMax(MIN_COLUMN_COUNT , nb_c);
	//Store first: the getters read the store, and updateRectangles() uses them
	storeBorder();
	updateRectangles();
}

/**
	@brief BorderTitleBlock::setColumnsWidth
	Change the width of the columns.
	If the width indicated is less than the minimum required,
	it is this minimum which is used.

	\~French Change la largeur des colonnes.
	Si la largeur indiquee est inferieure au minimum requis,
	c'est ce minimum qui est utilise.
	\~ @param new_cw : new column width
	\~French nouvelle largeur des colonnes
	\~ @see minColumnsWidth()
*/
void BorderTitleBlock::setColumnsWidth(const qreal &new_cw) {
	if (new_cw == columnsWidth()) return;
	columns_width_ = qMax(MIN_COLUMN_WIDTH , new_cw);
	//Store first: the getters read the store, and updateRectangles() uses them
	storeBorder();
	updateRectangles();
}

/**
	@brief BorderTitleBlock::setColumnsHeaderHeight
	Change the height of the headers containing the column numbers.
	This must remain between 5 and 50 px.

	\~French Change la hauteur des en-tetes contenant les numeros de colonnes.
	Celle-ci doit rester comprise entre 5 et 50 px.
	\~ @param new_chh : new height of column headers
	\~French nouvelle hauteur des en-tetes de colonnes
*/
void BorderTitleBlock::setColumnsHeaderHeight(const qreal &new_chh) {
	columns_header_height_ = qBound(qreal(5.0), new_chh, qreal(50.0));
	//Store first: the getters read the store, and updateRectangles() uses them
	storeBorder();
	updateRectangles();
}

/**
	@brief BorderTitleBlock::setRowsCount
	Allows you to change the number of lines.
	If this number of lines is lower than the minimum required,
	this function does nothing

	\~French Permet de changer le nombre de lignes.
	Si ce nombre de lignes est inferieur au minimum requis,
	cette fonction ne fait rien
	\~ @param nb_r : new number of lines
	\~French nouveau nombre de lignes
	\~ @see minNbRows()
*/
void BorderTitleBlock::setRowsCount(int nb_r) {
	if (nb_r == rowsCount()) return;
	rows_count_ = qMax(MIN_ROW_COUNT, nb_r);
	//Store first: the getters read the store, and updateRectangles() uses them
	storeBorder();
	updateRectangles();
}

/**
	@brief BorderTitleBlock::setRowsHeight
	Change the height of the lines.
	If the indicated height is lower than the minimum required,
	it is this minimum which is used.

	\~French Change la hauteur des lignes.
	Si la hauteur indiquee est inferieure au minimum requis,
	c'est ce minimum qui est utilise.
	\~ @param new_rh : new row height
	\~French nouvelle hauteur des lignes
	\~ @see minRowsHeight()
*/
void BorderTitleBlock::setRowsHeight(const qreal &new_rh) {
	if (new_rh == rowsHeight()) return;
	rows_height_ = qMax(MIN_ROW_HEIGHT, new_rh);
	//Store first: the getters read the store, and updateRectangles() uses them
	storeBorder();
	updateRectangles();
}

/**
	@brief BorderTitleBlock::setRowsHeaderWidth
	Change the width of the headers containing the line numbers.
	This must remain between 5 and 50 px.

	\~French Change la largeur des en-tetes contenant les numeros de lignes.
	Celle-ci doit rester comprise entre 5 et 50 px.
	\~ @param new_rhw : new width of line headers
	\~French nouvelle largeur des en-tetes des lignes
*/
void BorderTitleBlock::setRowsHeaderWidth(const qreal &new_rhw) {
	rows_header_width_ = qBound(qreal(5.0), new_rhw, qreal(50.0));
	//Store first: the getters read the store, and updateRectangles() uses them
	storeBorder();
	updateRectangles();
}

/**
	@brief BorderTitleBlock::setDiagramHeight
	This method tries to get as close as possible to the given height
	as a parameter by modifying the number of rows in progress.

	\~French Cette methode essaye de se rapprocher le plus possible de la
	hauteur donnee en parametre en modifiant le nombre de lignes en cours.
	\~ @param height :
*/
void BorderTitleBlock::setDiagramHeight(const qreal &height) {
	//          size of rows to use = rows_height
	// taille des lignes a utiliser = rows_height
	setRowsCount(qRound(ceil(height / rows_height_)));
}

/**
	@brief BorderTitleBlock::convertPosition
	Convert a Point in cartesian coordinate (x : 12.5, 56.9)
	to a point in grid coordinate (ex : B2)
	@param pos : position to convert
	@return the converted point in grid coordinate.
*/
DiagramPosition BorderTitleBlock::convertPosition(const QPointF &pos)
{
	if(!insideBorderRect().contains(pos))
		return (DiagramPosition("", 0));

	const QPointF relative_pos = pos - cellsTopLeft();
	int row_number    = int(ceil(relative_pos.x() / columnsWidth()));
	int column_number = int(ceil(relative_pos.y() / rowsHeight()));
	if (QetSettings::cellFromDrawnHeaders()) {
			//cellsTopLeft() then lies a hidden header's width (height)
			//inside the border, so a point in that strip comes out at 0
			//or below; the strip belongs to the first column (row)
		row_number    = qMax(1, row_number);
		column_number = qMax(1, column_number);
	}

		//The mirror image of the drawn labels, see columnAt() and rowAt()
	row_number = columnAt(row_number);
	column_number = rowAt(column_number);

	return(DiagramPosition(rowLabel(column_number), row_number));
}

/**
	@brief BorderTitleBlock::setFolio
	@param folio the new value of the "Folio" field
*/
void BorderTitleBlock::setFolio(const QString &folio)
{
	btb_folio_ = folio;
	storeTitleBlock();
	emit (titleBlockFolioChanged(folio));
}

/**
	@brief BorderTitleBlock::setAutoPageNum
	@param title : the title of the folio numbering this folio follows,
	nothing else changes
*/
void BorderTitleBlock::setAutoPageNum(const QString &title)
{
	btb_auto_page_num_ = title;
	storeTitleBlock();
}

/**
	@brief BorderTitleBlock::updateDiagramContextForTitleBlock
	Update the informations given to the titleblock template
	by regenerating a DiagramContext object.
	@param initial_context :
	Base diagram context that will be overridden by diagram-wide values
*/
void BorderTitleBlock::updateDiagramContextForTitleBlock(
		const DiagramContext &initial_context) {
	// Our final DiagramContext is the initial one (which is supposed to bring
	// project-wide properties), overridden by the "additional fields" one...
	// An empty page-level value means the variable was auto-added to the
	// folio's Custom tab (#495) but never actually set by the user, so it
	// must not shadow a real project-level value of the same name (#531).
	//
	// That guard has to stop short of removing the key outright, though
	// (#973). TitleBlockTemplate::interpreteVariables() only replaces a
	// "%name"/"%{name}" placeholder when "name" is a key in this context at
	// all -- an unset variable that never makes it in is left as its own
	// literal placeholder text in the rendered title block, not blank.
	// So an empty page-level value is skipped only when a real project-level
	// one is already there to show through; otherwise it still goes in
	// empty, which is what makes the placeholder resolve to nothing.
	const TitleBlockProperties tb = current();
	DiagramContext context = initial_context;
	foreach (QString key, tb.context.keys()) {
		const QVariant value = tb.context[key];
		if (!value.toString().isEmpty() || !context.contains(key))
			context.addValue(key, value);
	}

	// ... overridden by the historical and/or dynamically generated fields
	QLocale var;
	var.dateFormat(QLocale::ShortFormat);
	context.addValue("author",      tb.author);
	context.addValue(
		"date",
		QLocale::system().toString(tb.date, QLocale::ShortFormat));
	context.addValue("title",       tb.title);
	context.addValue("filename",    tb.filename);
	context.addValue("plant",     tb.plant);
	context.addValue("locmach",     tb.locmach);
		//The group a folio is in: its own, else its plant / location
	context.addValue("folio_group",    tb.resolvedFolioGroup());
	context.addValue("folio_subgroup", tb.resolvedFolioSubgroup());
		//The IEC 81346 levels above the plant (==) and the location (++)
	context.addValue("higher_plant",    tb.higher_plant);
	context.addValue("higher_location", tb.higher_location);
		//The kind of document the folio is (IEC 61355)
	context.addValue("document_kind",  tb.document_kind);
	context.addValue("indexrev",    tb.indexrev);
	context.addValue("version",     tb.version);
	context.addValue("folio",       btb_final_folio_);
	context.addValue("folio-id",    folio_index_);
		//The sheet's full name: =plant+location&kind/number (IEC 81346,
		//61355), every part left out when it is empty
	context.addValue("folio_designation",
					 folioDesignation(tb.plant, tb.locmach, tb.document_kind, folio_index_));
	context.addValue("folio-total", folio_total_);
	context.addValue("auto_page_num", tb.auto_page_num);
	context.addValue("previous-folio-num", m_previous_folio_num);
	context.addValue("next-folio-num", m_next_folio_num);

	m_titleblock_template_renderer -> setContext(context);
}

/**
	@brief BorderTitleBlock::cellRect
	Convert a cell written the way the border labels it (ex : B13, the row
	letter(s) then the column number) to its rect in scene coordinate.
	This is the reverse of convertPosition().
	@param cell : the cell to convert, case and surrounding spaces ignored
	@return the rect of the cell, or a null QRectF if \a cell is not a
	cell reference or lies outside of the border.
*/
QRectF BorderTitleBlock::cellRect(const QString &cell) const
{
	static const QRegularExpression cell_re(
		QStringLiteral("^\\s*([A-Za-z]+)\\s*(\\d{1,4})\\s*$"));
	const QRegularExpressionMatch match = cell_re.match(cell);
	if (!match.hasMatch())
		return QRectF();

		//Row letters count like A..Z, AA, AB..., without I and O for IEC
	int row = BorderCellLabels::rowNumber(match.captured(1),
					      rowLettersSkipIAndO(), rows_count_);

	int column = match.captured(2).toInt();
	QSettings settings;
	if (settings.value("border-columns_0", BorderCellLabels::defaultColumnsFromZero).toBool())
		++column;

	if (row < 1 || column < 1 || column > columns_count_)
		return QRectF();

		//The label is the mirror image of the position, see convertPosition()
	row = rowAt(row);
	column = columnAt(column);

	const QPointF top_left = cellsTopLeft();
	return QRectF(top_left.x() + (column - 1) * columns_width_,
		      top_left.y() + (row - 1) * rows_height_,
		      columns_width_,
		      rows_height_);
}

/**
	@brief BorderTitleBlock::incrementLetters
	increments string with Letters A to Z
	@param string
	@return string ++Letters
	eg:
	- A-> B
	- Z -> AA
*/
QString BorderTitleBlock::incrementLetters(const QString &string) {
	if (string.isEmpty()) {
		return("A");
	} else {
		// separate previous digits from last digit
		// separe les digits precedents du dernier digit
		QString first_digits(string.left(string.length() - 1));
		char last_digit(string.at(string.length() - 1).unicode());
		if (last_digit != 'Z') {
			// increments the last digit
			// incremente le dernier digit
			last_digit = (char)(string[string.length()-1].unicode()) + 1;
			return(first_digits + QString(last_digit));
		} else {
			return(incrementLetters(first_digits) % "A");
		}
	}
}

/**
	@brief BorderTitleBlock::folioDesignation
	@return the full name of a sheet: "=PLANT+LOC&EFS/3" for plant PLANT,
	location LOC, document kind EFS (IEC 61355), its 3rd sheet. A part
	typed with its sign keeps one sign; an empty one is left out, and the
	number is always there. qet_folios.folio_designation says the same.
*/
QString BorderTitleBlock::folioDesignation(const QString &plant, const QString &location,
										   const QString &document_kind, int folio_number)
{
	QString name = autonum::AssignVariables::buildStructureId(plant.trimmed(), location.trimmed(), QString());
	const QString kind = document_kind.trimmed();
	if (!kind.isEmpty())
		name += kind.startsWith(QLatin1Char('&')) ? kind : QLatin1Char('&') + kind;
	return name + QLatin1Char('/') + QString::number(folio_number);
}

/**
	@brief BorderTitleBlock::setFolioData

	\~ @param index : schema number (from 1 to total)
	\~French numero du schema (de 1 a total)

	\~ @param total : total number of diagrams in the project
	\~French nombre total de schemas dans le projet

	\~ @param autonum :

	\~ @param project_properties : Project-wide properties,
	to be merged with diagram-wide ones.
*/
void BorderTitleBlock::setFolioData(
		int index,
		int total,
		const QString& autonum,
		const DiagramContext &project_properties) {
	if (index < 1 || total < 1 || index > total) return;

	// memorize information
	// memorise les informations
	folio_index_ = index;
	folio_total_ = total;

	// regenerate the content of the folio field
	// regenere le contenu du champ folio
	const QString previous_folio = btb_final_folio_;
	btb_final_folio_ = folio();

	if (btb_final_folio_.contains("%autonum")){
		btb_final_folio_.replace("%autonum", autonum);
		btb_folio_ = btb_final_folio_;
		storeTitleBlock();
	}
	btb_final_folio_.replace("%id",    QString::number(folio_index_));
	btb_final_folio_.replace("%total", QString::number(folio_total_));
	storeFolioNumber();

	updateDiagramContextForTitleBlock(project_properties);
	if (btb_final_folio_ != previous_folio) {
		emit finalFolioChanged();
	}
}

/**
	@brief BorderTitleBlock::setPreviousFolioNum
	@param previous the new value of the "previous-folio-num" field
*/
void BorderTitleBlock::setPreviousFolioNum(const QString &previous)
{
	m_previous_folio_num = previous;
	DiagramContext context = m_titleblock_template_renderer->context();
	context.addValue("previous-folio-num", m_previous_folio_num);
	m_titleblock_template_renderer->setContext(context);
}

/**
	@brief BorderTitleBlock::setNextFolioNum
	@param next the new value of the "next-folio-num" field
*/
void BorderTitleBlock::setNextFolioNum(const QString &next)
{
	m_next_folio_num = next;
	DiagramContext context = m_titleblock_template_renderer->context();
	context.addValue("next-folio-num", m_next_folio_num);
	m_titleblock_template_renderer->setContext(context);
}
