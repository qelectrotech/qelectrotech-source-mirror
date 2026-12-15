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
#ifndef PANELSHAPEWIDGET_H
#define PANELSHAPEWIDGET_H

#include "../PropertiesEditor/propertieseditorwidget.h"
#include "paneldata.h"

#include <QPointer>

class Diagram;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QSpinBox;
class QetShapeItem;

/**
	@brief The properties of a part of a cabinet layout (mounting surface,
	DIN rail, duct, cut-out, keep-out area) in the properties panel, and
	in the dialog a double click opens. Every change is one undo step.
*/
class PanelShapePropertiesWidget : public PropertiesEditorWidget
{
	Q_OBJECT

	public:
		explicit PanelShapePropertiesWidget(QetShapeItem *shape, QWidget *parent = nullptr);
		void setItem(QetShapeItem *shape);
		QetShapeItem *item() const {return m_shape;}
		QString title() const override;
		void updateUi() override;

	private:
		double mmPerUnit() const;
		PanelData dataFromUi() const;
		void applyData();
		void applySize();

		QPointer<QetShapeItem> m_shape;
		QPointer<Diagram> m_diagram;
		bool m_updating = false;
		QList<QPair<QLabel *, QWidget *>> m_rows;

		QLabel *m_role = nullptr;
		QLineEdit *m_designation = nullptr;
		QLineEdit *m_article = nullptr;
		QDoubleSpinBox *m_length = nullptr;
		QDoubleSpinBox *m_width = nullptr;
		QLabel *m_length_label = nullptr;
		QLabel *m_width_label = nullptr;
			//surface
		QLabel *m_scale = nullptr;
		QDoubleSpinBox *m_thickness = nullptr;
		QComboBox *m_origin = nullptr;
			//rail, duct
		QDoubleSpinBox *m_depth = nullptr;
		QComboBox *m_fixing = nullptr;
		QDoubleSpinBox *m_fixing_size = nullptr;
		QDoubleSpinBox *m_spacing = nullptr;
		QDoubleSpinBox *m_end = nullptr;
		QSpinBox *m_rows_box = nullptr;
			//cut-out
		QComboBox *m_cut_kind = nullptr;
		QDoubleSpinBox *m_d1 = nullptr;
		QDoubleSpinBox *m_d2 = nullptr;
		QDoubleSpinBox *m_radius = nullptr;
};

#endif // PANELSHAPEWIDGET_H
