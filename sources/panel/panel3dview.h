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
#ifndef PANEL3DVIEW_H
#define PANEL3DVIEW_H

#include "panel3d.h"

#include <QDialog>
#include <QHash>
#include <QImage>
#include <QMatrix4x4>
#include <QPointer>
#include <QWidget>

class Diagram;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QToolButton;

/**
	@brief A 3D view of the bodies of a cabinet layout, drawn with
	QPainter (no OpenGL needed): every face lit by a light fixed to the
	camera, from the back to the front. Drag to turn, right drag to move,
	wheel to zoom, click to pick a body.

	With alignment on, a device with a STEP model shows, once picked, three
	rings to turn its model by 90 degrees and the outline of its footprint;
	Ctrl + drag and the arrow keys shift the model, a click in "front face"
	mode turns the face clicked to the front. The changes are only shown:
	placementChanged() tells the window, which writes them to the project.
*/
class Panel3DWidget : public QWidget
{
	Q_OBJECT

	public:
		explicit Panel3DWidget(QWidget *parent = nullptr);

			/// @p keep_view: the camera and the body picked (by its item)
			/// stay as they are
		void setBodies(const QList<Panel3DBody> &bodies, bool keep_view = false);
		const QList<Panel3DBody> &bodies() const {return m_bodies;}
		void viewFit();
		void viewFront();
		void viewTop();
		void viewIso();

			/// the rings and keys to turn and shift STEP models
		void setAlignmentEnabled(bool on);
			/// what a click on the model picked does next
		enum class FacePick {None, Front, Plate};
			/// the next click on the model picked turns that face to the
			/// front, or onto the mounting plate
		void setFacePick(FacePick pick);
		FacePick facePick() const {return m_face_pick;}
		void setPickingFront(bool on) {setFacePick(on ? FacePick::Front : FacePick::None);}
		bool pickingFront() const {return m_face_pick == FacePick::Front;}
			/// the index of the body picked, -1 for none
		int selectedIndex() const {return m_selected;}
		void setSelectedIndex(int index);
			/// the body @p index with its model placed as @p p says
		void setPlacement(int index, const Panel3DPlacement &p);
			/// as setPlacement, as a step that undo() takes back
		void changePlacement(int index, const Panel3DPlacement &p);
			/// the model of the body picked turned or shifted, if it has one
		void turnSelected(int about, int quarters);
		void rotateSelected(int about, double degrees);
		void shiftSelected(const QVector3D &by);
			/// the steps of turning and shifting made in the view
		bool canUndo() const {return !m_undo.isEmpty();}
		bool canRedo() const {return !m_redo.isEmpty();}
		void undo();
		void redo();
		void clearHistory();
			/// the angle a ring dragged turns by: @p turned degrees, snapped
			/// as Bambu Studio's rotate tool does by where the mouse is
			/// (@p distance from the centre over the radius): to 45 degrees
			/// between a third and two thirds, to 5 degrees from 1 to 1.1,
			/// else to 0.1 degrees. @p step gets 45, 5 or 0.
		static double snapTurn(double turned, double distance, double *step = nullptr);
			/// the scene drawn into a picture of @p size, seen from the
			/// isometric view point
		static QImage render(const QList<Panel3DBody> &bodies, const QSize &size);

	signals:
		void picked(QObject *item);
			/// the placement of the model of body @p index changed in the view
		void placementChanged(int index);
			/// the face picking ended (a face was clicked or it was left)
		void facePickChanged(Panel3DWidget::FacePick pick);

	protected:
		void paintEvent(QPaintEvent *event) override;
		void mousePressEvent(QMouseEvent *event) override;
		void mouseMoveEvent(QMouseEvent *event) override;
		void mouseReleaseEvent(QMouseEvent *event) override;
		void wheelEvent(QWheelEvent *event) override;
		void keyPressEvent(QKeyEvent *event) override;
		void leaveEvent(QEvent *event) override;

	private:
		void fit();
		void draw(QPainter &painter, const QSize &size) const;
		QMatrix4x4 viewMatrix() const;
		QMatrix4x4 projectionMatrix(const QSize &size) const;
		int pick(const QPoint &pos) const;
		void ray(const QPoint &pos, QVector3D *origin, QVector3D *dir) const;
			/// the body picked, when its model can be aligned
		const Panel3DBody *alignable() const;
			/// the rings of the body picked, in the picture: x, y, z
		QList<QPolygonF> rings(const QSize &size) const;
		int ringAt(const QPoint &pos) const;
		void drawAlignment(QPainter &painter, const QSize &size) const;
			/// centre and radius of the rings of the body picked
		bool ringFrame(QVector3D *centre, float *radius) const;
			/// where @p pos falls in the plane of the ring @p axis: its angle
			/// (radians) and its distance from the centre over the radius
		bool ringPosition(int axis, const QPoint &pos, double *angle, double *distance) const;
			/// the outward normal (in the layout) of the face of the model
			/// picked under @p pos; false if the ray misses it
		bool faceAt(const QPoint &pos, QVector3D *normal) const;
		bool planeHit(const QPoint &pos, float z, QVector3D *hit) const;

		QList<Panel3DBody> m_bodies;
		QVector3D m_centre, m_pan;
		float m_distance = 2000;
		float m_yaw = -25, m_pitch = 20;
		QPoint m_last, m_press;
		int m_selected = -1;
		bool m_align = false;
		FacePick m_face_pick = FacePick::None;
		int m_hover_ring = -1;
		int m_press_ring = -1;
		bool m_dragging_model = false;
		QVector3D m_drag_from, m_drag_offset;
			// dragging a ring: where it started, the angle turned so far
			// (unwound), the angle snapped to, and the snap in use
		bool m_dragging_ring = false;
		Panel3DPlacement m_ring_start;
		double m_ring_from = 0, m_ring_last = 0, m_ring_turned = 0, m_ring_snapped = 0;
		double m_ring_step = 0;   ///< degrees, 0: free
		QPoint m_ring_mouse;
		struct Step {QPointer<QObject> item; Panel3DPlacement before, after;};
		QList<Step> m_undo, m_redo;
};

/**
	@brief The window around the 3D view of a folio: the standard view
	points, refresh, glTF export, a line saying what was shown, and a
	panel to turn and shift the STEP model of the device picked. The
	alignment is shown at once and written to the project, as one undo
	step, with Apply.
*/
class Panel3DDialog : public QDialog
{
	Q_OBJECT

	public:
		explicit Panel3DDialog(Diagram *diagram, QWidget *parent = nullptr);
		Panel3DWidget *view() const {return m_view;}

			/// the models turned or shifted and not yet applied
		int pendingCount() const;

	public slots:
			/// read the folio again; @p keep_view keeps the camera and the
			/// part picked
		void reload(bool keep_view = false);
			/// write the alignment of every changed model to the project
		void applyAlignment();
			/// show every model as the project has it again
		void discardAlignment();

	protected:
		void done(int result) override;

	private:
		void exportGlb();
		QWidget *buildAlignPanel();
		void updateAlignPanel();
			/// ask what to do with alignments not applied; false: cancel
		bool settlePending();

		QPointer<Diagram> m_diagram;
		Panel3DWidget *m_view = nullptr;
		QLabel *m_status = nullptr;
			/// the placement of each model as the project has it
		QHash<QObject *, Panel3DPlacement> m_stored;

		QLabel *m_align_title = nullptr;
		QLabel *m_align_hint = nullptr;
		QLabel *m_align_sizes = nullptr;
		QWidget *m_align_tools = nullptr;
		QPushButton *m_front = nullptr;
		QPushButton *m_plate = nullptr;
		QPushButton *m_automatic = nullptr;
		QToolButton *m_undo = nullptr;
		QToolButton *m_redo = nullptr;
		QDoubleSpinBox *m_angle[3] = {nullptr, nullptr, nullptr};
		QDoubleSpinBox *m_shift[3] = {nullptr, nullptr, nullptr};
		bool m_applying = false;
		QPushButton *m_apply = nullptr;
		QPushButton *m_discard = nullptr;
		bool m_updating = false;
};

#endif // PANEL3DVIEW_H
