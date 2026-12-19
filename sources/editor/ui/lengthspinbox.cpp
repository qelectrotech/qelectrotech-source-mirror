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
#include <QLocale>
#include <QSignalBlocker>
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
		refreshAll(window);
	}
}

/**
	@brief LengthSpinBox::refreshAll
	refreshUnit() of every field in @p parent, e.g. a symbol editor whose
	symbol moved to another project
*/
void LengthSpinBox::refreshAll(QWidget *parent)
{
	if (!parent) return;
	for (LengthSpinBox *box : parent->findChildren<LengthSpinBox *>()) {
		box->refreshUnit();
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
		//Same unit and scale: the text, the cursor and what is being
		//typed are left alone
	if (in_mm == m_in_mm && (!in_mm || qFuzzyCompare(px_per_mm, m_px_per_mm))) {
		return;
	}
	if (!m_in_mm) m_px_step = singleStep();

	m_in_mm = in_mm;
	m_px_per_mm = px_per_mm;
	setSingleStep(m_in_mm ? m_px_per_mm : m_px_step);
	setSuffix(m_in_mm ? QStringLiteral("mm") : QStringLiteral("px"));
		//The same value, written in the new unit; valueFromText() gives
		//back value() for this text, so nothing is edited
	const QSignalBlocker blocker(lineEdit());
	lineEdit()->setText(prefix() + textFromValue(value()) + suffix());
}

QString LengthSpinBox::textFromValue(double value) const
{
	return QDoubleSpinBox::textFromValue(m_in_mm ? value / m_px_per_mm : value);
}

/**
	@brief LengthSpinBox::valueFromText
	In millimetres, the text the field shows for value() gives value()
	back exactly: a rounded mm value read again would move the part by a
	fraction of a pixel when the field is only shown or left.
*/
double LengthSpinBox::valueFromText(const QString &text) const
{
	if (!m_in_mm) return QDoubleSpinBox::valueFromText(text);

	if (text == prefix() + textFromValue(value()) + suffix()
			|| text == textFromValue(value())) {
		return value();
	}
	double mm = 0;
	if (!parseMm(text, &mm)) return value();
	return qBound(minimum(), mm * m_px_per_mm, maximum());
}

/**
	@brief LengthSpinBox::validate
	In millimetres the typed number is checked against the range once
	converted to pixels, the unit of minimum() and maximum()
*/
QValidator::State LengthSpinBox::validate(QString &input, int &pos) const
{
	if (!m_in_mm) return QDoubleSpinBox::validate(input, pos);

	QString number = input;
	if (number.startsWith(prefix())) number.remove(0, prefix().size());
	if (number.endsWith(suffix())) number.chop(suffix().size());
	number = number.trimmed();

	if (number.isEmpty() || number == locale().negativeSign()
			|| number == locale().positiveSign()
			|| number == locale().decimalPoint()) {
		return QValidator::Intermediate;
	}
	double mm = 0;
	if (!parseMm(number, &mm)) return QValidator::Invalid;
	const double px = mm * m_px_per_mm;
	return (px >= minimum() && px <= maximum()) ? QValidator::Acceptable
						    : QValidator::Intermediate;
}

/**
	@brief LengthSpinBox::parseMm
	@return true when @p text, without the prefix and the suffix, is a
	number in the field's locale, or with a point for the decimals; the
	number in @p mm
*/
bool LengthSpinBox::parseMm(const QString &text, double *mm) const
{
	QString number = text;
	if (number.startsWith(prefix())) number.remove(0, prefix().size());
	if (number.endsWith(suffix())) number.chop(suffix().size());
	number = number.trimmed();
		//A thousands separator is not taken: in German "1.5" is 1,5 mm
		//typed with a point, not 15 mm
	QLocale strict = locale();
	strict.setNumberOptions(strict.numberOptions() | QLocale::RejectGroupSeparator);
	bool ok = false;
	*mm = strict.toDouble(number, &ok);
	if (!ok) {
		*mm = QLocale::c().toDouble(number, &ok);
	}
	return ok;
}

void LengthSpinBox::showEvent(QShowEvent *event)
{
	refreshUnit();
	QDoubleSpinBox::showEvent(event);
}

/**
	@brief LengthSpinBox::focusInEvent
	The scale is read again before the user types: the project's may have
	changed since the field was shown
*/
void LengthSpinBox::focusInEvent(QFocusEvent *event)
{
	refreshUnit();
	QDoubleSpinBox::focusInEvent(event);
}
