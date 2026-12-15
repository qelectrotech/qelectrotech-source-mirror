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
#ifndef XREFPROPERTIESWIDGET_H
#define XREFPROPERTIESWIDGET_H

#include <properties/xrefproperties.h>

#include <QHash>
#include <QWidget>

namespace Ui {
	class XRefPropertiesWidget;
}

/**
	@brief The XRefPropertiesWidget class
	This class provide a widget to edit the XRefProperties
*/
class XRefPropertiesWidget : public QWidget
{
	Q_OBJECT

	public:
	XRefPropertiesWidget(QHash <QString, XRefProperties> properties = QHash <QString, XRefProperties>(), QWidget *parent = nullptr);
	~XRefPropertiesWidget() override;

	void setProperties (const QHash <QString, XRefProperties> &properties);
	QHash <QString, XRefProperties> properties();

	void setReadOnly (bool = true);
	void followDrawingStandard (bool iec);

	private:
	void buildUi();
	void fillMissingTypes();
	void saveProperties(int index);
	void chooseXRefFont();

	private slots:
	void updateDisplay();
	void typeChanged();
	void enableOffsetSB(int i);


	private:
	Ui::XRefPropertiesWidget *ui;
	QHash <QString, XRefProperties> m_properties;
	int m_previous_type_index;
		///The font picked for the type shown, as the settings describe it
	QString m_current_font;
		///Wording of the master label, as the .ui gives it
	QString m_master_label_text;
};

#endif // XREFPROPERTIESWIDGET_H
