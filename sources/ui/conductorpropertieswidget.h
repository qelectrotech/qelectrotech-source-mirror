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
#ifndef CONDUCTORPROPERTIESWIDGET_H
#define CONDUCTORPROPERTIESWIDGET_H

#include <conductormultiedit.h>
#include <conductorproperties.h>
#include <properties/potentialtypes.h>

#include <QWidget>
class QTextOrientationSpinBoxWidget;
class QComboBox;
class QPushButton;
class QAction;
class QETProject;

namespace Ui {
	class ConductorPropertiesWidget;
}

class ConductorPropertiesWidget : public QWidget
{
		Q_OBJECT

	public:
		explicit ConductorPropertiesWidget(QWidget *parent = nullptr);
		explicit ConductorPropertiesWidget(
			const ConductorProperties &properties,
			QWidget *parent = nullptr);
		~ConductorPropertiesWidget() override;

	//METHODS
		void setProperties(const ConductorProperties &properties);
		ConductorProperties properties() const;
		void followDrawingStandard(bool iec);
		void setReadOnly(const bool &ro);

		void addAutonumWidget (QWidget *widget);
		void setHiddenOneTextPerFolio   (const bool &hide);
		void setPotentialTypes(const PotentialTypes &types);
		void setProject(QETProject *project);
		void setDisabledShowText        (const bool &disable = true);
		void setHiddenAvailableAutonum (const bool &hide);
		void setMixedTextFields(const QList<ConductorMultiEdit::TextField> &mixed);
		void setTextLocked(bool locked);
		QComboBox *autonumComboBox() const;
		QPushButton *editAutonumPushButton() const;
		void pickColorCode(const QString &text);

	signals:
			/// A colour code was picked from the list: the drawn colour
			/// changed with it, in one go
		void colorCodePicked();

	private:
		void initWidget();
		void updateDashPatternPreview();
		void selectPotentialType(const QString &name);
		void setConductorType(ConductorProperties::ConductorType type);

	protected:
		bool event(QEvent *event) override;

	//SLOTS
	public slots:
		void updatePreview(bool b = true);

	private slots:
		void on_m_earth_cb_toggled(bool checked);
		void on_m_neutral_cb_toggled(bool checked);
		void on_m_update_preview_pb_clicked();
		void on_m_definition_mark_customize_pb_clicked();
		void potentialTypeChosen(int index);

	private:
		void showTextSize();

		Ui::ConductorPropertiesWidget *ui;
		ConductorProperties m_properties;
			/// The project's potential types, whose core definition a
			/// conductor is given when one of them is chosen for it
		PotentialTypes m_potential_types;
		QTextOrientationSpinBoxWidget *m_verti_select, *m_horiz_select;
		bool m_text_locked = false;
			///The swatch of the core colour in the locked colour field
		QAction *m_core_swatch = nullptr;
			/// The project whose definition mark style the
			/// "Customize..." button edits; null where there is
			/// none to edit
		QETProject *m_project = nullptr;
			/// The conductor width is shown and typed in mm (the project
			/// is drawn to scale); the properties keep it in px
		bool m_size_in_mm = false;
			/// Pixels per millimetre of the project when the width is in mm
		qreal m_px_per_mm = 0;
		QComboBox *m_cond_size_presets = nullptr;
		void setSizeInMm(qreal px_per_mm);
		void showCondSize(qreal px);
		qreal condSizePx() const;
		void showDashSize(int px);
		int dashSizePx() const;
		static int dashSizeMinimumPx();
		static int dashSizeMaximumPx();
			/// Whether the text size box takes the capital height in mm
		qreal m_text_size_px_per_mm = 0;
};

#endif // CONDUCTORPROPERTIESWIDGET_H
