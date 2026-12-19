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
#ifndef LENGTHSPINBOX_H
#define LENGTHSPINBOX_H

#include <QDoubleSpinBox>

/**
	@brief The LengthSpinBox class
	A field of the symbol editor that holds a length or a position in
	pixels, as the symbol stores it. With the setting "Show sizes in
	millimetres" on (sizesInMm()), it shows and takes millimetres at the
	scale of the tape measure (QETElementEditor::pxPerMm()); value() and
	setValue() stay in pixels either way, so the editors are unchanged.
*/
class LengthSpinBox : public QDoubleSpinBox
{
	Q_OBJECT

	public:
		explicit LengthSpinBox(QWidget *parent = nullptr);

		static bool sizesInMm();
		static void setSizesInMm(bool in_mm);

		void refreshUnit();
		void setUnit(bool in_mm, qreal px_per_mm);
		bool showsMm() const { return m_in_mm; }

		QString textFromValue(double value) const override;
		double valueFromText(const QString &text) const override;
		QValidator::State validate(QString &input, int &pos) const override;

		static void refreshAll(QWidget *parent);

	protected:
		void showEvent(QShowEvent *event) override;
		void focusInEvent(QFocusEvent *event) override;

	private:
		bool parseMm(const QString &text, double *mm) const;

		bool m_in_mm = false;
		qreal m_px_per_mm = 2.0;
		double m_px_step = 1.0;
};

#endif // LENGTHSPINBOX_H
