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
#include "reportproperties.h"
#include <QSettings>

ReportProperties::ReportProperties()
{}

/**
	@brief ReportProperties::defaultProperties
	@return the default properties stored in the setting file
*/
QString ReportProperties::defaultProperties()
{
	QSettings settings;
	return(settings.value("diagrameditor/defaultreportlabel", asBeforeLabel()).toString());
}

/**
	@brief ReportProperties::asBeforeLabel
	@return the label QElectroTech has always given a folio report:
	"3-B2"
*/
QString ReportProperties::asBeforeLabel()
{
	return QStringLiteral("%f-%l%c");
}

/**
	@brief ReportProperties::iecLabel
	@return the label of a folio report written as IEC 61082-1 (5.8)
	asks: "/3.B2"
*/
QString ReportProperties::iecLabel()
{
	return QStringLiteral("/%sf.%l%c");
}

/**
	@brief ReportProperties::followDrawingStandard
	@param label a report label
	@param iec true for IEC, false for any other standard
	@return the label of the drawing standard chosen, when @p label is
	still the one the other standard gives; else @p label, the user's own
*/
QString ReportProperties::followDrawingStandard(const QString &label, bool iec)
{
	if (iec && label == asBeforeLabel()) return iecLabel();
	if (!iec && label == iecLabel()) return asBeforeLabel();
	return label;
}
