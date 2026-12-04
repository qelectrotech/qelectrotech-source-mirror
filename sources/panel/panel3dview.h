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
#include <QImage>
#include <QMatrix4x4>
#include <QPointer>
#include <QWidget>

class Diagram;
class QLabel;

/**
	@brief A 3D view of the bodies of a cabinet layout, drawn with
	QPainter (no OpenGL needed): every face lit by a light fixed to the
	camera, from the back to the front. Drag to turn, right drag to move,
	wheel to zoom, click to pick a body.
*/
class Panel3DWidget : public QWidget
{
	Q_OBJECT

	public:
		explicit Panel3DWidget(QWidget *parent = nullptr);

		void setBodies(const QList<Panel3DBody> &bodies);
		QList<Panel3DBody> bodies() const {return m_bodies;}
		void viewFit();
		void viewFront();
		void viewTop();
		void viewIso();
			/// the scene drawn into a picture of @p size, seen from the
			/// isometric view point
		static QImage render(const QList<Panel3DBody> &bodies, const QSize &size);

	signals:
		void picked(QObject *item);

	protected:
		void paintEvent(QPaintEvent *event) override;
		void mousePressEvent(QMouseEvent *event) override;
		void mouseMoveEvent(QMouseEvent *event) override;
		void mouseReleaseEvent(QMouseEvent *event) override;
		void wheelEvent(QWheelEvent *event) override;

	private:
		void fit();
		void draw(QPainter &painter, const QSize &size) const;
		QMatrix4x4 viewMatrix() const;
		QMatrix4x4 projectionMatrix(const QSize &size) const;
		int pick(const QPoint &pos) const;

		QList<Panel3DBody> m_bodies;
		QVector3D m_centre, m_pan;
		float m_distance = 2000;
		float m_yaw = -25, m_pitch = 20;
		QPoint m_last, m_press;
		int m_selected = -1;
};

/**
	@brief The window around the 3D view of a folio: the standard view
	points, refresh, glTF export and a line saying what was shown.
*/
class Panel3DDialog : public QDialog
{
	Q_OBJECT

	public:
		explicit Panel3DDialog(Diagram *diagram, QWidget *parent = nullptr);
		Panel3DWidget *view() const {return m_view;}

	public slots:
		void reload();

	private:
		void exportGlb();

		QPointer<Diagram> m_diagram;
		Panel3DWidget *m_view = nullptr;
		QLabel *m_status = nullptr;
};

#endif // PANEL3DVIEW_H
