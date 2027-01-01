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
#include "reportpropertiewidget.h"
#include "ui_reportpropertiewidget.h"
#include "../properties/reportproperties.h"

#include <QStringBuilder>

ReportPropertieWidget::ReportPropertieWidget(const QString& value, QWidget *parent) :
	QWidget(parent),
	ui(new Ui::ReportPropertieWidget)
{
	ui->setupUi(this);
		//Added to the list of the .ui rather than written in it, so the
		//list keeps the translations it has
	ui->label_->setText(ui->label_->text() % QLatin1Char('\n')
			% tr("%sf, %sF: as %f, %F, left out on the same sheet",
				 "cross reference variables"));
	ui->line_edit->setText(value);
}

ReportPropertieWidget::~ReportPropertieWidget()
{
	delete ui;
}

void ReportPropertieWidget::toSettings(QSettings &settings, const QString &prefix) {
	settings.setValue(prefix + "label", ui->line_edit->text());
}

void ReportPropertieWidget::setReportProperties(const QString& label) {
	ui->line_edit->setText(label);
}

/**
	@brief ReportPropertieWidget::setTitle
	@param title : what the label is for, when it is not the sheet references
*/
void ReportPropertieWidget::setTitle(const QString &title)
{
	ui->report_label_gb->setTitle(title);
}

QString ReportPropertieWidget::ReportProperties() const
{
	return ui->line_edit->text();
}

/**
	@brief ReportPropertieWidget::followDrawingStandard
	Show the label of the drawing standard chosen, where the label is
	still the one of the other (@sa ReportProperties::followDrawingStandard)
	@param iec : true for IEC, false for any other standard
*/
void ReportPropertieWidget::followDrawingStandard(bool iec)
{
	ui->line_edit->setText(ReportProperties::followDrawingStandard(
				ui->line_edit->text(), iec));
}
