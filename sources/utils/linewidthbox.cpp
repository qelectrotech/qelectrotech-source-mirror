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
// SPDX-License-Identifier: GPL-2.0-or-later
#include "linewidthbox.h"

#include "../qetunits.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QtMath>

namespace {
		//The text and context of the conductor width box, which was the
		//first to have them, so that its translations match
	QString translated(const char *text, const char *disambiguation = nullptr)
	{
		return QCoreApplication::translate("ConductorPropertiesWidget", text, disambiguation);
	}
}

QComboBox *LineWidthBox::addPresets(QDoubleSpinBox *sb, QWidget *parent)
{
	auto grid = qobject_cast<QGridLayout *>(sb->parentWidget()->layout());
	if (!grid)
		return nullptr;
	int row, column, row_span, column_span;
	grid->getItemPosition(grid->indexOf(sb), &row, &column, &row_span, &column_span);
	auto presets = new QComboBox(parent);
	presets->setToolTip(translated("Line widths of ISO 128-20", "tooltip of the conductor width presets"));
	presets->addItem(translated("Preset", "conductor width presets, nothing chosen"));
	for (qreal mm : QetUnits::isoLineWidthsMm())
		presets->addItem(translated("%1 mm").arg(mm, 0, 'f', 2), mm);
	grid->removeWidget(sb);
	auto box = new QHBoxLayout;
	box->setContentsMargins(0, 0, 0, 0);
	box->addWidget(sb, 1);
	box->addWidget(presets);
	grid->addLayout(box, row, column, row_span, column_span);
	presets->setVisible(false);
	QObject::connect(presets, QOverload<int>::of(&QComboBox::activated), sb, [sb, presets](int index) {
		if (index <= 0)
			return;
		sb->setValue(presets->itemData(index).toDouble());
		presets->setCurrentIndex(0);
	});
	return presets;
}

void LineWidthBox::configure(QDoubleSpinBox *sb, QComboBox *presets,
							 qreal px_per_mm, qreal px_min, qreal px_max,
							 int px_decimals)
{
	const QSignalBlocker blocker(sb);
	if (px_per_mm > 0) {
		sb->setSpecialValueText(QString());
		sb->setRange(minimumMm, QetUnits::pxToMm(px_max, px_per_mm));
		sb->setDecimals(2);
		sb->setSingleStep(0.05);
		sb->setSuffix(translated(" mm", "suffix of a width in millimetres"));
	} else {
		sb->setSpecialValueText(QString());
		sb->setRange(px_min, px_max);
		sb->setDecimals(px_decimals);
		sb->setSingleStep(0.2);
		sb->setSuffix(QString());
	}
	if (presets)
		presets->setVisible(px_per_mm > 0);
}

void LineWidthBox::setPx(QDoubleSpinBox *sb, qreal px_per_mm, qreal px)
{
		//Out of the mixed state
	if (px_per_mm > 0 && sb->minimum() < minimumMm) {
		sb->setSpecialValueText(QString());
		sb->setMinimum(minimumMm);
	}
	sb->setValue(px_per_mm > 0 ? QetUnits::pxToMm(px, px_per_mm) : px);
}

void LineWidthBox::setMixed(QDoubleSpinBox *sb, qreal px_per_mm)
{
	if (px_per_mm > 0) {
		sb->setMinimum(0);
		sb->setSpecialValueText(translated("Various", "widths of the selected shapes differ"));
	}
	sb->setValue(0);
}

qreal LineWidthBox::shown(qreal px_per_mm, qreal px)
{
	return px_per_mm > 0 ? qRound(QetUnits::pxToMm(px, px_per_mm) * 100) / 100.0 : px;
}

qreal LineWidthBox::px(const QDoubleSpinBox *sb, qreal px_per_mm, qreal stored_px)
{
	const qreal value = sb->value();
	if (px_per_mm <= 0)
		return value;
	if (value <= 0)
		return 0;
	if (qFuzzyCompare(value + 1, shown(px_per_mm, stored_px) + 1))
		return stored_px;
		//The least width, whatever the box was left holding
	return QetUnits::mmToPx(qMax(value, minimumMm), px_per_mm);
}
