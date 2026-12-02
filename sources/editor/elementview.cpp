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
#include "elementview.h"

#include "elementviewgrid.h"

#include <qetapp.h>
#include <diagram.h>
#include <editor/graphicspart/partterminal.h>
#include <editor/elementprimitivedecorator.h>
#include <diagramview.h>
#include "UndoCommand/pastepartscommand.h"
#include "ui/qetelementeditor.h"
#include "../ElementsCollection/elementslocation.h"

#include <QMimeData>
#include <QSettings>
#include <QtMath>
/**
	Constructeur
	@param scene ElementScene visualisee par cette ElementView
	@param parent QWidget parent de cette ElementView
*/
ElementView::ElementView(ElementScene *scene, QWidget *parent) :
	PaletteGraphicsView(scene, parent),
	m_scene(scene),
	offset_paste_count_(0)
{
	grabGesture(Qt::PinchGesture);
	setViewportUpdateMode(QGraphicsView::BoundingRectViewportUpdate);
	setInteractive(true);
	setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
	setResizeAnchor(QGraphicsView::AnchorUnderMouse);
	setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
	zoomReset();
	connect(m_scene, &ElementScene::pasteAreaDefined, this, &ElementView::pasteAreaDefined);
	connect(m_scene, &ElementScene::needZoomFit, this, &ElementView::zoomFit);	
}

/// Destructeur
ElementView::~ElementView()
{
}

/// @return l'ElementScene visualisee par cette ElementView
ElementScene *ElementView::scene() const
{
	return(m_scene);
}

/**
	@return le rectangle de l'element visualise par cet ElementView
*/
QRectF ElementView::viewedSceneRect() const
{
	// recupere la taille du widget viewport
	QSize viewport_size = viewport() -> size();

	// recupere la transformation viewport -> scene
	QTransform view_to_scene   = viewportTransform().inverted();

	// mappe le coin superieur gauche et le coin inferieur droit de la viewport sur la scene
	QPointF scene_left_top     = view_to_scene.map(QPointF(0.0, 0.0));
	QPointF scene_right_bottom = view_to_scene.map(QPointF(viewport_size.width(), viewport_size.height()));

	// en deduit le rectangle visualise par la scene
	return(QRectF(scene_left_top, scene_right_bottom));
}

/**
	Definit l'ElementScene visualisee par cette ElementView
	@param s l'ElementScene visualisee par cette ElementView
*/
void ElementView::setScene(ElementScene *s) {
	QGraphicsView::setScene(s);
	m_scene = s;
}

/**
	Set the Diagram in visualisation mode
*/
void ElementView::setVisualisationMode()
{
	setDragMode(ScrollHandDrag);
	setInteractive(false);
	emit(modeChanged());
}

/**
	Set the Diagram in Selection mode
*/
void ElementView::setSelectionMode()
{
	setDragMode(RubberBandDrag);
	setInteractive(true);
	emit(modeChanged());
}

/**
	Applique un facteur d'echelle a la vue en bornant l'echelle resultante
	entre m_min_zoom et m_max_zoom. Sans cette borne, un zoom repete (molette)
	finit par faire deborder la transformation de la vue et fait planter
	l'editeur (issue #798).
	@param factor facteur d'echelle a appliquer
*/
void ElementView::scaleClamped(qreal factor)
{
	const qreal current = transform().m11();
	const qreal target = current * factor;
	if (target < m_min_zoom || target > m_max_zoom) {
		return;
	}
	scale(factor, factor);
}

/**
	@brief ElementView::zoom
	Zoom by an arbitrary factor, for a continuous input such as a 3D mouse.
	Same clamping as the wheel zoom.
	@param zoom_factor : > 1 zooms in, < 1 zooms out
*/
void ElementView::zoom(qreal zoom_factor)
{
	adjustSceneRect();
	scaleClamped(zoom_factor);
}

/**
	@brief ElementView::zoomBy
	Zoom in (@p steps > 0) or out (< 0) by @p steps steps of the zoom step
	setting (Settings > Mouse and input, DiagramView::zoomStep()): each one
	zooms by that many percent of the zoom shown, so a step feels the same
	at 50 % and at 400 %. The result is rounded to whole fives (whole
	percents below 20 %), the zoom shown stays a round number. With the
	setting off, by a factor of 1.15 in and 0.85 out, as on the folio.
	@param steps
*/
void ElementView::zoomBy(int steps)
{
	if (!steps)
		return;
	const int step = DiagramView::zoomStep();
	if (!step) {
		for (int i = 0; i < qAbs(steps); ++i)
			zoom(steps > 0 ? 1.15 : 0.85);
		return;
	}
	const qreal percent = transform().m11() * 100;
	qreal target = percent * qPow(1 + step / 100.0, steps);
	const qreal grid = target < 20 ? 1 : 5;
	target = qRound(target / grid) * grid;
		//Always a move, however small the step: a little leeway, as 100 %
		//may be 99.9999 % after a few scalings
	if (steps > 0 && target <= percent + 1e-6)
		target = (qFloor(percent / grid + 1e-6) + 1) * grid;
	else if (steps < 0 && target >= percent - 1e-6)
		target = (qCeil(percent / grid - 1e-6) - 1) * grid;
	if (target <= 0)
		return;
	zoom(target / percent);
}

/**
	Agrandit le schema d'un cran de l'option "Zoom step"
	Zoom in by one step of the zoom step setting
*/
void ElementView::zoomIn()
{
	zoomBy(1);
}

/**
	Retrecit le schema d'un cran de l'option "Zoom step"
	Zoom out by one step of the zoom step setting
*/
void ElementView::zoomOut()
{
	zoomBy(-1);
}

/**
	Agrandit le schema avec le trackpad
*/
void ElementView::zoomInSlowly()
{
	scaleClamped(1.02);
}

/**
	Retrecit le schema avec le trackpad
*/
void ElementView::zoomOutSlowly()
{
	scaleClamped(0.98);
}

/**
	Agrandit ou rectrecit le schema de facon a ce que tous les elements du
	schema soient visibles a l'ecran. S'il n'y a aucun element sur le schema,
	le zoom est reinitialise
*/
void ElementView::zoomFit()
{
	resetSceneRect();
	fitInView(sceneRect(), Qt::KeepAspectRatio);
}

/**
	Reinitialise le zoom
*/
void ElementView::zoomReset()
{
	resetSceneRect();
	resetTransform();
	scale(4.0, 4.0);
}

/**
	@brief ElementView::adjustSceneRect
	Adjust the scenRect, so that he include all primitives of element
	plus the viewport of the scene with a margin of 1/3 of herself
*/
void ElementView::adjustSceneRect()
{
	QRectF esgr = m_scene -> elementSceneGeometricRect();
	QRectF vpbr = mapToScene(this -> viewport()->rect()).boundingRect();
	QRectF new_scene_rect = vpbr.adjusted(-vpbr.width()/3, -vpbr.height()/3, vpbr.width()/3, vpbr.height()/3);
	setSceneRect(new_scene_rect.united(esgr));
}

/**
	@brief ElementView::resetSceneRect
	reset le sceneRect (zone du schéma visualisée par l'ElementView) afin que
	celui-ci inclut uniquement les primitives de l'élément dessiné.
*/
void ElementView::resetSceneRect()
{
	setSceneRect(m_scene -> elementSceneGeometricRect());
}

/**
	Gere le fait de couper la selection = l'exporter en XML dans le
	presse-papier puis la supprimer.
*/
void ElementView::cut()
{
	// delegue cette action a la scene
	m_scene -> cut();
	offset_paste_count_ = -1;
}

/**
	Gere le fait de copier la selection = l'exporter en XML dans le
	presse-papier.
*/
void ElementView::copy()
{
	// delegue cette action a la scene
	m_scene -> copy();
	offset_paste_count_ = 0;
}

/**
	@brief ElementView::pasteInArea
	Paste @p xml_document, leaving the clipboard alone: the user chooses
	where, as for the clipboard.
	@param xml_document : the parts to paste, such as an element definition
*/
void ElementView::pasteInArea(const QDomDocument &xml_document)
{
	QRectF pasted_content_bounding_rect = m_scene -> boundingRectFromXml(xml_document);
	if (pasted_content_bounding_rect.isEmpty()) return;

	to_paste_in_area_ = xml_document.toString(4);
	getPasteArea(pasted_content_bounding_rect);
}

/**
	@brief ElementView::pasteCentered
	Paste @p xml_document with the middle of its parts as near @p center
	as whole steps of 10 allow, the grid of a folio: terminals that were
	on it in their element stay on it, whatever grid the zoom shows here.
	@param xml_document : the parts to paste
	@param center : where the middle goes, in scene coordinates
	@return the parts pasted
*/
ElementContent ElementView::pasteCentered(const QDomDocument &xml_document, const QPointF &center)
{
		//Pasted where they are drawn in their element, around its hotspot...
	ElementContent content = paste(xml_document, QPointF());
	if (content.isEmpty()) return(content);

		//...then moved by whole steps of 10
	QRectF rect;
	for (QGraphicsItem *part : content) rect |= part -> sceneBoundingRect();
	const QPointF wanted = center - rect.center();
	const QPointF offset(qRound(wanted.x() / 10) * 10, qRound(wanted.y() / 10) * 10);
	for (QGraphicsItem *part : content) part -> setPos(part -> pos() + offset);
	return(content);
}

/**
	Gere le fait de coller le contenu du presse-papier = l'importer dans
	l'element. Cette methode examine le contenu du presse-papier. Si celui-ci
	semble avoir ete copie depuis cet element, il est colle a cote de sa zone
	d'origine ; s'il est recolle, il sera colle un cran a cote de la zone deja
	recollee, etc.
	Sinon, cette methode demande a l'utilisateur de definir la zone ou le
	collage devra s'effectuer.
	@see pasteAreaDefined(const QRectF &)
*/
void ElementView::paste()
{
	QString clipboard_text = QApplication::clipboard() -> text();
	if (clipboard_text.isEmpty()) return;

	QDomDocument document_xml;
	if (!document_xml.setContent(clipboard_text)) return;

	if (m_scene -> wasCopiedFromThisElement(clipboard_text)) {
		// copier/coller avec decalage
		pasteWithOffset(document_xml);
	} else {
		// copier/coller par choix de la zone de collage
		QRectF pasted_content_bounding_rect = m_scene -> boundingRectFromXml(document_xml);
		if (pasted_content_bounding_rect.isEmpty()) return;

		to_paste_in_area_ = clipboard_text;
		getPasteArea(pasted_content_bounding_rect);
	}
}

/**
	Colle le contenu du presse-papier en demandant systematiquement a
	l'utilisateur de choisir une zone de collage
*/
void ElementView::pasteInArea()
{
	QString clipboard_text = QApplication::clipboard() -> text();
	if (clipboard_text.isEmpty()) return;

	QDomDocument document_xml;
	if (!document_xml.setContent(clipboard_text)) return;

	QRectF pasted_content_bounding_rect = m_scene -> boundingRectFromXml(document_xml);
	if (pasted_content_bounding_rect.isEmpty()) return;

	// copier/coller par choix de la zone de collage
	to_paste_in_area_ = clipboard_text;
	getPasteArea(pasted_content_bounding_rect);
}

/**
	Gere le fait de coller le contenu du presse-papier = l'importer dans
	l'element. Cette methode examine le contenu du presse-papier. Si celui-ci
	est exploitable, elle le colle a la position passee en parametre.
	@see pasteAreaDefined(const QRectF &)
	@param position Point de collage
*/
ElementContent ElementView::paste(const QPointF &position) {
	QString clipboard_text = QApplication::clipboard() -> text();
	if (clipboard_text.isEmpty()) return(ElementContent());

	QDomDocument document_xml;
	if (!document_xml.setContent(clipboard_text)) return(ElementContent());

	// objet pour recuperer le contenu ajoute au schema par le coller
	return(paste(document_xml, position));
}

/**
	@brief ElementView::dragEnterEvent
	An element dragged from a collection is accepted: dropped, its parts
	are pasted (see dropEvent()).
*/
void ElementView::dragEnterEvent(QDragEnterEvent *event)
{
	if (isInteractive() && event -> mimeData() -> hasFormat(QStringLiteral("application/x-qet-element-uri"))) {
		event -> acceptProposedAction();
	} else {
		QGraphicsView::dragEnterEvent(event);
	}
}

void ElementView::dragMoveEvent(QDragMoveEvent *event)
{
	if (isInteractive() && event -> mimeData() -> hasFormat(QStringLiteral("application/x-qet-element-uri"))) {
		event -> acceptProposedAction();
	} else {
		QGraphicsView::dragMoveEvent(event);
	}
}

/**
	@brief ElementView::dropEvent
	Paste the parts of the element dropped from a collection, their middle
	where it is dropped: a new element can start from an existing one.
*/
void ElementView::dropEvent(QDropEvent *event)
{
	const QMimeData *mime = event -> mimeData();
	if (!isInteractive() || !mime -> hasFormat(QStringLiteral("application/x-qet-element-uri"))) {
		QGraphicsView::dropEvent(event);
		return;
	}

	ElementsLocation location(QString::fromLatin1(mime -> data(QStringLiteral("application/x-qet-element-uri"))));
		//isElement() also holds for a macro, which has no parts to paste
	if (!location.collectionPath().endsWith(QLatin1String(".elmt")) || !location.exist()) {
		event -> ignore();
		return;
	}

	QDomDocument xml_document;
	xml_document.appendChild(xml_document.importNode(location.xml(), true));
	pasteCentered(xml_document, mapToScene(event -> position().toPoint()));
	event -> acceptProposedAction();
}

/**
	@param to_paste Rectangle englobant les parties a coller
*/
void ElementView::getPasteArea(const QRectF &to_paste) {
	// on copie le rectangle fourni - on s'interesse a ses dimensions, pas a sa position
	QRectF used_rect(to_paste);

	// on lui attribue pour centre l'origine du repere
	if (underMouse()) {
		used_rect.moveCenter(mapToScene(mapFromGlobal(QCursor::pos())));
	} else {
		used_rect.moveCenter(QPointF(0.0, 0.0));
	}
	m_scene -> getPasteArea(used_rect);
}

/**
	Slot appele lorsque la scene annonce avoir defini une zone de collage
	@param target_rect Rectangle cible pour le collage
*/
ElementContent ElementView::pasteAreaDefined(const QRectF &target_rect) {
	if (to_paste_in_area_.isEmpty()) return(ElementContent());

	QDomDocument xml_document;
	if (!xml_document.setContent(to_paste_in_area_)) {
		to_paste_in_area_.clear();
		return(ElementContent());
	} else {
		return(paste(xml_document, target_rect.topLeft()));
	}
}

/**
	Colle le document XML xml_document a la position pos
	@param xml_document Document XML a coller
	@param pos Coin superieur gauche du rectangle cible
*/
ElementContent ElementView::paste(const QDomDocument &xml_document, const QPointF &pos) {
	// object to retrieve content added to the scheme by pasting
	// objet pour recuperer le contenu ajoute au schema par le coller
	ElementContent content_pasted;
	m_scene -> fromXml(xml_document, pos, false, &content_pasted);

	// if something has actually been added to the scheme, an undo object is created
	// si quelque chose a effectivement ete ajoute au schema, on cree un objet d'annulation
	if (content_pasted.count()) {
		m_scene -> clearSelection();
		PastePartsCommand *undo_object = new PastePartsCommand(this, content_pasted);
		m_scene -> undoStack().push(undo_object);
	}
	return(content_pasted);
}

/**
	Paste the XML document "xml_document" at position pos
	Colle le document XML xml_document a la position pos
	@param xml_document Document XML a coller
*/
ElementContent ElementView::pasteWithOffset(const QDomDocument &xml_document) {
	// object to retrieve content added to the scheme by pasting
	// objet pour recuperer le contenu ajoute au schema par le coller
	ElementContent content_pasted;

	// rectangle source
	QRectF pasted_content_bounding_rect = m_scene -> boundingRectFromXml(xml_document);
	if (pasted_content_bounding_rect.isEmpty()) return(content_pasted);

	// ok ... there is something to do for us!
	int initialOffsetX = 10 + (qRound((pasted_content_bounding_rect.width())/10) * 10);

	// paste copied parts with offset
	// copier/coller avec decalage
	QRectF  final_pasted_content_bounding_rect;
	QPointF offset(initialOffsetX, 0);
	++ offset_paste_count_;  // == 0 when selection was cut to clipboard
	// place pasted parts right from copied selection or already pasted parts
	offset.setX(initialOffsetX * offset_paste_count_);
	offset.setY(0);
	final_pasted_content_bounding_rect = pasted_content_bounding_rect.translated(offset);

	start_top_left_corner_ = pasted_content_bounding_rect.topLeft();
	QPointF old_start_top_left_corner = start_top_left_corner_;
	start_top_left_corner_ = final_pasted_content_bounding_rect.topLeft();
	m_scene -> fromXml(xml_document, start_top_left_corner_, false, &content_pasted);

	// if something has actually been added to the scheme, a cancel object is created
	// si quelque chose a effectivement ete ajoute au schema, on cree un objet d'annulation
	if (content_pasted.count()) {
		m_scene -> clearSelection();
		PastePartsCommand *undo_object = new PastePartsCommand(this, content_pasted);
		undo_object -> setOffset(offset_paste_count_ - 1, old_start_top_left_corner, offset_paste_count_, start_top_left_corner_);
		m_scene -> undoStack().push(undo_object);
	}
	return(content_pasted);
}

/**
	Gere les clics sur la vue - permet de coller lorsaue l'on enfonce le bouton
	du milieu de la souris.
	@param e QMouseEvent decrivant l'evenement souris
*/
void ElementView::mousePressEvent(QMouseEvent* e)
{
	if (e->button() == Qt::MiddleButton)
	{
		setCursor( (Qt::ClosedHandCursor));
		reference_view_ = e->pos();
		m_panning = true;
	}
	else {
		if (e->button() == Qt::LeftButton)
			m_band_origin = e->pos();
		QGraphicsView::mousePressEvent(e);
	}
}

/**
	@brief ElementView::mouseMoveEvent
	Manage the event move mouse
*/
void ElementView::mouseMoveEvent(QMouseEvent* e)
{
	if (e->buttons() == Qt::MiddleButton)
	{
		QScrollBar *h = horizontalScrollBar();
		QScrollBar *v = verticalScrollBar();
		QPointF pos = reference_view_ - e -> pos();
		reference_view_ = e -> pos();
		h -> setValue(h -> value() + pos.x());
		v -> setValue(v -> value() + pos.y());
		adjustSceneRect();
	}
	else {
			//The selection rectangle as on the folio (Settings > General):
			//touched, enclosed, or by the direction it is drawn in
		if ((e->buttons() & Qt::LeftButton) && dragMode() == QGraphicsView::RubberBandDrag) {
			switch (DiagramView::selectionRectangle()) {
				case DiagramView::SelectionRectangle::Touched:
					setRubberBandSelectionMode(Qt::IntersectsItemShape); break;
				case DiagramView::SelectionRectangle::Enclosed:
					setRubberBandSelectionMode(Qt::ContainsItemShape); break;
				case DiagramView::SelectionRectangle::ByDirection:
					setRubberBandSelectionMode(e->pos().x() >= m_band_origin.x()
								   ? Qt::ContainsItemShape : Qt::IntersectsItemShape);
					break;
			}
		}
		QGraphicsView::mouseMoveEvent(e);
	}
}

/**
	@brief ElementView::mouseReleaseEvent
	Manage event release click mouse
*/
void ElementView::mouseReleaseEvent(QMouseEvent* e)
{
	if (e->button() == Qt::MiddleButton)
	{
		setCursor(Qt::ArrowCursor);
		m_panning = false;
		adjustSceneRect();
		return;
	}
	QGraphicsView::mouseReleaseEvent(e);
}

/**
	@brief ElementView::gestures
	@return
*/
bool ElementView::gestures() const
{
	QSettings settings;
	return(settings.value("diagramview/gestures", false).toBool());
}


/**
	@brief ElementView::wheelEvent
	Zoom in proportion to the wheel delta, as on the folio: one notch
	(120) is a factor of 1 + 120/1000, and the small turns of a smooth
	wheel add up to nearly that, instead of each being a whole step of
	a third. With a zoom step set (Settings > Mouse and input), one notch
	zooms by that step and the small turns add up to it; with Alt, four
	steps at a time. A wheel event without a vertical delta is scrolled,
	not zoomed out.
	@param e
*/
void ElementView::wheelEvent(QWheelEvent *e) {
		//Some drivers turn the middle-button pan into wheel events:
		//they must not zoom the view being panned
	if (m_panning) {
		e -> accept();
		return;
	}

	//Zoom and scrolling
	const QPoint angle = e -> angleDelta();
	const int step = DiagramView::zoomStep();
	if ( gestures() ) {
		if (e -> modifiers() & Qt::ControlModifier)
			zoom(1 + angle.y() / 1000.0);
		else
			QGraphicsView::wheelEvent(e);
		return;
	}
	if (step) {
			//One step per notch (120); a smooth wheel's small turns add
			//up to one. With Alt, four steps per notch: some platforms
			//turn the wheel sideways then
		const bool coarse = e -> modifiers() == Qt::AltModifier;
		m_wheel_rest += coarse && !angle.y() ? angle.x() : angle.y();
		const int notches = m_wheel_rest / 120;
		m_wheel_rest -= notches * 120;
		zoomBy(coarse ? notches * 4 : notches);
		return;
	}
	if (angle.y())
		zoom(1 + angle.y() / 1000.0);
	else
		QGraphicsView::wheelEvent(e);
}

/**
	Gere les evenements de la ElementView
	@param e Evenement
*/
bool ElementView::event(QEvent *e) {
	// By default touch events are converted to mouse events. So
	// after this event we will get a mouse event also but we want
	// to handle touch events as gestures only. So we need this safeguard
	// to block mouse events that are actually generated from touch.
	if (e->type() == QEvent::Gesture)
		return gestureEvent(static_cast<QGestureEvent *>(e));

	return(QGraphicsView::event(e));
}

/**
	Utilise le pincement du trackpad pour zoomer
	Use trackpad pinch to zoom
	@brief ElementView::gestureEvent
	@param event
	@return
*/
bool ElementView::gestureEvent(QGestureEvent *event){
	if (QGesture *gesture = event->gesture(Qt::PinchGesture)) {
		QPinchGesture *pinch = static_cast<QPinchGesture *>(gesture);
		if (pinch->changeFlags() & QPinchGesture::ScaleFactorChanged){
			qreal value = gesture->property("scaleFactor").toReal();
			if (value > 1){
				zoomInSlowly();
			}else{
				zoomOutSlowly();
			}
		}
	}
	return true;
}


/**
	Dessine l'arriere-plan de l'editeur, cad la grille.
	Draws the editor background, i.e. the grid.
	@param p Le QPainter a utiliser pour dessiner
	@param r Le rectangle de la zone a dessiner
*/
/**
	@brief ElementView::paintEvent
	Like the folio (ElementScene::likeFolio()), through PaletteGraphicsView:
	inverted on a dark palette, tinted on a dark sheet. Otherwise black on
	white, as the symbol editor always drew.
*/
void ElementView::paintEvent(QPaintEvent *event)
{
	if (ElementScene::likeFolio())
		PaletteGraphicsView::paintEvent(event);
	else
		QGraphicsView::paintEvent(event);
}

/**
	@brief ElementView::sheetInk
	The folio's ink on a custom sheet colour, when drawing like the folio
*/
QET::Palette::SheetInk ElementView::sheetInk() const
{
	if (!ElementScene::likeFolio() || !customBackgroundColor())
		return {};
	return QET::Palette::sheetInk(Diagram::background_color, coloredInk());
}

/**
	@brief ElementView::inkKind
	The parts take the symbols' ink, as the placed symbol does; terminals
	and the selection handles keep their own colours.
*/
PaletteGraphicsView::InkKind ElementView::inkKind(const QGraphicsItem *item) const
{
	const QGraphicsItem *top = item->topLevelItem();
	if (top->type() == PartTerminal::Type || top->type() == ElementPrimitiveDecorator::Type)
		return InkKind::Untouched;
	return InkKind::Symbols;
}

void ElementView::drawBackground(QPainter *painter, const QRectF &r) {
		//Into the off-screen image while painting like the folio
	QPainter *p = scenePainter(painter);
	const bool like_folio = ElementScene::likeFolio();
	p -> save();

	// desactive tout antialiasing, sauf pour le texte
	p -> setRenderHint(QPainter::Antialiasing, false);
	p -> setRenderHint(QPainter::TextAntialiasing, true);
	p -> setRenderHint(QPainter::SmoothPixmapTransform, false);

	// dessine un fond blanc
	// draw a white background
	p -> setPen(Qt::NoPen);
	p -> setBrush(like_folio ? Diagram::background_color : QColor(Qt::white));
	p -> drawRect(r);

	// determine le zoom en cours
	// determine the zoom-level
	qreal zoom_factor = transform().m11();

	// choisit la granularite de la grille en fonction du zoom en cours
	// selects the grid granularity according to the current zoom level
	ElementViewGrid grid = ElementViewGrid::forZoom(zoom_factor);
		//A step of its own at every zoom: dots while they are 4 pixels
		//apart at least, the 10 grid marked by crosses when finer
	if (const int fixed = gridStep()) {
		grid.step = fixed;
		grid.draw_grid = fixed * zoom_factor >= 4.0;
		grid.draw_cross = fixed < 10;
	}
	const int grid_step = grid.step;
	const bool draw_grid = grid.draw_grid;
	const bool draw_cross = grid.draw_cross;
	if (grid_step != m_current_step || !qFuzzyCompare(zoom_factor, m_current_zoom)) {
		m_current_step = grid_step;
		m_current_zoom = zoom_factor;
		QMetaObject::invokeMethod(this, &ElementView::viewStateChanged, Qt::QueuedConnection);
	}

	m_scene->setGrid(grid_step, grid_step);

	if (draw_grid) {
		// draw the dots of the grid
		QPen pen(like_folio ? QET::Palette::gridDotColor(Diagram::background_color, invertsLightness())
				    : QColor(Qt::black));
		pen.setCosmetic(true);
		QSettings settings;
		int minWidthPen = settings.value(QStringLiteral("elementeditor/grid_pointsize_min"), 1).toInt();
		int maxWidthPen = settings.value(QStringLiteral("elementeditor/grid_pointsize_max"), 1).toInt();
		pen.setWidth(minWidthPen);
		if (minWidthPen != maxWidthPen) {
			qreal stepPen  = (maxWidthPen - minWidthPen) / (qreal)maxWidthPen;
			qreal stepZoom = (25.0 - 1.0) / maxWidthPen;
			for (int n=0; n<maxWidthPen; n++) {
				if ((zoom_factor > (1.0 + n * stepZoom)) && (zoom_factor <= (1.0 + (n+1) * stepZoom))) {
					int widthPen = minWidthPen + qRound(n * stepPen);
					pen.setWidth(widthPen);
				}
			}
			if		(zoom_factor <= 1.0)
						pen.setWidth(minWidthPen);
			else if (zoom_factor > (1.0 + stepZoom * maxWidthPen))
						pen.setWidth(maxWidthPen);
		}
		p -> setPen(pen);
		p -> setBrush(Qt::NoBrush);
		qreal limit_x = r.x() + r.width();
		qreal limit_y = r.y() + r.height();

		int g_x = (int)ceil(r.x());
		while (g_x % grid_step) ++ g_x;
		int g_y = (int)ceil(r.y());
		while (g_y % grid_step) ++ g_y;

		for (int gx = g_x ; gx < limit_x ; gx += grid_step) {
			for (int gy = g_y ; gy < limit_y ; gy += grid_step) {
				if (draw_cross) {
					if (!(gx % 10) && !(gy % 10)) {
						p -> drawLine(QLineF(gx - (pen.width()/4.0), gy, gx + (pen.width()/4.0), gy));
						p -> drawLine(QLineF(gx, gy - (pen.width()/4.0), gx, gy + (pen.width()/4.0)));
					} else {
						p -> drawPoint(gx, gy);
					}
				} else {
					p -> drawPoint(gx, gy);
				}
			}
		}
	}

	if (m_scene->backgroundFrameVisible()) {
		const QSizeF frame_size = m_scene->backgroundFrameSize();
		const QRectF frame_rect(-frame_size.width() / 2.0, -frame_size.height() / 2.0,
					 frame_size.width(), frame_size.height());
		QPen frame_pen(Qt::blue);
		frame_pen.setCosmetic(true);
		frame_pen.setStyle(Qt::DashLine);
		p -> setPen(frame_pen);
		p -> setBrush(Qt::NoBrush);
		p -> drawRect(frame_rect);
	}

	p -> restore();
}

/**
	@brief ElementView::applyMovement
	Applique le decalage offset dans le sens movement au rectangle start
	@param start :
	rectangle a decaler
	@param offset :
	Decalage a appliquer
	@return
*/
QRectF ElementView::applyMovement(const QRectF &start, const QPointF &offset) {
	// calculates the offset to be applied from the offset
	// calcule le decalage a appliquer a partir de l'offset
	QPointF final_offset;
	final_offset.rx() =  start.width() + offset.x();

	// applies the calculated offset
	// applique le decalage ainsi calcule
	return(start.translated(final_offset));
}

int ElementView::gridStep()
{
	const int step = QSettings().value(QStringLiteral("elementeditor/grid_step"), 0).toInt();
	return (step == 1 || step == 2 || step == 5 || step == 10) ? step : 0;
}

void ElementView::setGridStep(int step)
{
	QSettings().setValue(QStringLiteral("elementeditor/grid_step"), step);
}

int ElementView::currentGridStep() const
{
	if (const int fixed = gridStep())
		return fixed;
	return ElementViewGrid::forZoom(transform().m11()).step;
}
