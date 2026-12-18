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
#include "lengthspinbox.h"

#include "editor/ui/qetelementeditor.h"

#include <QApplication>
#include <QLineEdit>
#include <QSettings>

LengthSpinBox::LengthSpinBox(QWidget *parent) :
	QDoubleSpinBox(parent)
{
	setSuffix(QStringLiteral("px"));
}

/**
	@brief LengthSpinBox::sizesInMm
	@return the setting "Show sizes in millimetres" of the symbol editor,
	off by default
*/
bool LengthSpinBox::sizesInMm()
{
	return QSettings().value(QStringLiteral("elementeditor/sizes_in_mm"), false).toBool();
}

/**
	@brief LengthSpinBox::setSizesInMm
	Stores the setting, and the fields of the symbol editors already open
	follow it at once
*/
void LengthSpinBox::setSizesInMm(bool in_mm)
{
	if (in_mm == sizesInMm()) return;
	QSettings().setValue(QStringLiteral("elementeditor/sizes_in_mm"), in_mm);
	for (QWidget *window : QApplication::topLevelWidgets()) {
		for (LengthSpinBox *box : window->findChildren<LengthSpinBox *>()) {
			box->refreshUnit();
		}
	}
}

/**
	@brief LengthSpinBox::refreshUnit
	Reads the setting again, and the scale of the symbol editor the field
	is in (2 px/mm outside one)
*/
void LengthSpinBox::refreshUnit()
{
	qreal px_per_mm = 2.0;
	for (QWidget *w = parentWidget(); w; w = w->parentWidget()) {
		if (auto editor = qobject_cast<QETElementEditor *>(w)) {
			px_per_mm = editor->pxPerMm();
			break;
		}
	}
	setUnit(sizesInMm(), px_per_mm);
}

/**
	@brief LengthSpinBox::setUnit
	@param in_mm : show millimetres, else pixels
	@param px_per_mm : how many pixels make a millimetre; a value not
	above 0 is ignored
	The arrows step 1 mm in millimetres and as before in pixels.
*/
void LengthSpinBox::setUnit(bool in_mm, qreal px_per_mm)
{
	if (px_per_mm <= 0) px_per_mm = m_px_per_mm;
	if (!m_in_mm) m_px_step = singleStep();

	m_in_mm = in_mm;
	m_px_per_mm = px_per_mm;
	setSingleStep(m_in_mm ? m_px_per_mm : m_px_step);
	setSuffix(m_in_mm ? QStringLiteral("mm") : QStringLiteral("px"));
		//The same value, written in the new unit
	lineEdit()->setText(prefix() + textFromValue(value()) + suffix());
}

QString LengthSpinBox::textFromValue(double value) const
{
	return QDoubleSpinBox::textFromValue(m_in_mm ? value / m_px_per_mm : value);
}

double LengthSpinBox::valueFromText(const QString &text) const
{
	const double typed = QDoubleSpinBox::valueFromText(text);
	return m_in_mm ? typed * m_px_per_mm : typed;
}

void LengthSpinBox::showEvent(QShowEvent *event)
{
	refreshUnit();
	QDoubleSpinBox::showEvent(event);
}
