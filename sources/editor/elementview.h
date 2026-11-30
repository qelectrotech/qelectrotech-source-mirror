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
#ifndef ELEMENT_VIEW_H
#define ELEMENT_VIEW_H
#include <QGraphicsView>
#include "../palettegraphicsview.h"
#include "elementscene.h"

/**
	This class provides a widget to render an ElementScene instance, i.e. the
	edition class for electrical elements.
*/
class ElementView : public PaletteGraphicsView {
	Q_OBJECT
	friend class PastePartsCommand;
	
	// constructors, destructor
	public:
	ElementView(ElementScene *, QWidget * = nullptr);
	~ElementView() override;
	
	private:
	ElementView(const ElementView &);
	
	// methods
	public:
	ElementScene *scene() const;
	void setScene(ElementScene *);
	QRectF viewedSceneRect() const;
	void zoom(qreal zoom_factor);
	
	protected:
	void mousePressEvent(QMouseEvent *) override;
	void mouseMoveEvent(QMouseEvent *) override;
	void mouseReleaseEvent(QMouseEvent *) override;
	bool gestureEvent(QGestureEvent *event);
	bool event(QEvent *event) override;
	void wheelEvent(QWheelEvent *) override;
	void dragEnterEvent(QDragEnterEvent *) override;
	void dragMoveEvent(QDragMoveEvent *) override;
	void dropEvent(QDropEvent *) override;
	void drawBackground(QPainter *, const QRectF &) override;
	void paintEvent(QPaintEvent *) override;
	QET::Palette::SheetInk sheetInk() const override;
	InkKind inkKind(const QGraphicsItem *item) const override;
	
	private:
	QRectF applyMovement(const QRectF &, const QPointF &);
	void scaleClamped(qreal factor);

	/// Lowest and highest allowed value of the view transform scale (m11).
	/// Prevents the wheel-zoom from driving the transform to overflow, which
	/// crashes the editor (bugtracker / GitHub issue #798).
	static constexpr qreal m_min_zoom = 0.1;
	static constexpr qreal m_max_zoom = 200.0;
	
	public:
		/// The grid step: 0 follows the zoom (finer when zoomed in),
		/// else this step at every zoom
	static int gridStep();
	static void setGridStep(int step);
		/// The step parts snap to at the current zoom
	int currentGridStep() const;

	signals:
		/// The zoom or the grid step on screen changed
	void viewStateChanged();

	private:
	int m_current_step = 0;
	qreal m_current_zoom = 0;
	QPoint m_band_origin;

	public slots:
	void setVisualisationMode();
	void setSelectionMode();
	void zoomBy(int steps);
	void zoomIn();
	void zoomOut();
	void zoomInSlowly();
	void zoomOutSlowly();
	void zoomFit();
	void zoomReset();
	void adjustSceneRect();
	void resetSceneRect ();
	void cut();
	void copy();
	void paste();
	void pasteInArea();
	void pasteInArea(const QDomDocument &xml_document);
	ElementContent pasteCentered(const QDomDocument &xml_document, const QPointF &center);
	
	signals:
	/// Signal emitted after the mode changed
	void modeChanged();
	
	private slots:
	void getPasteArea(const QRectF &);
	ElementContent pasteAreaDefined(const QRectF &);
	ElementContent paste(const QPointF &);
	ElementContent paste(const QDomDocument &, const QPointF &);
	ElementContent pasteWithOffset(const QDomDocument &);
	
	// attributes
	private:
	ElementScene *m_scene;
	QString to_paste_in_area_;
	int offset_paste_count_;
	QPointF start_top_left_corner_;
	QPointF reference_view_;
		/// True while the middle button pans the view
	bool m_panning = false;
		/// Fraction of a wheel notch left over from the previous turn,
		/// for the zoom step setting
	int m_wheel_rest = 0;
	bool gestures() const;
};
#endif
