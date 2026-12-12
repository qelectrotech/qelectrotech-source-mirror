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
#ifndef IMAGEEDITOR_H
#define IMAGEEDITOR_H

#include <editor/elementitemeditor.h>

#include <QByteArray>
#include <QList>
#include <QMetaObject>
#include <QRectF>

class PartImage;
class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSpinBox;

/**
	@brief The ImageEditor class
	The properties of a picture (PartImage) in the element editor: where it
	is, its size, turn, mirror, opacity, and the picture itself. Every
	change is one step of the undo stack.
*/
class ImageEditor : public ElementItemEditor
{
		Q_OBJECT

	public:
		explicit ImageEditor(QETElementEditor *editor,
							 QWidget *parent = nullptr);
		~ImageEditor() override;

		bool setPart(CustomElementPart *part) override;
		CustomElementPart *currentPart() const override;
		QList<CustomElementPart *> currentParts() const override;

		static QByteArray chooseImageData(QWidget *parent);
		static QByteArray checkImageData(QWidget *parent, QByteArray data);

	public slots:
		void updateForm() override;

	private:
		void connectPart();
		void disconnectPart();
		void pushRect(const QRectF &rect, const QString &text);
		void pushProperty(const char *name, const QVariant &value,
						  const QString &text);
		void positionEdited();
		void sizeEdited(bool width_edited);
		void restoreRatio();
		void replaceImage();

		PartImage *m_part = nullptr;
		QList<QMetaObject::Connection> m_part_connections;

		QLabel *m_info_label;
		QDoubleSpinBox *m_x_sb;
		QDoubleSpinBox *m_y_sb;
		QDoubleSpinBox *m_width_sb;
		QDoubleSpinBox *m_height_sb;
		QDoubleSpinBox *m_angle_sb;
		QSpinBox *m_opacity_sb;
		QCheckBox *m_keep_ratio_cb;
		QCheckBox *m_mirror_cb;
		QPushButton *m_restore_ratio_pb;
		QPushButton *m_replace_pb;
};

#endif // IMAGEEDITOR_H
