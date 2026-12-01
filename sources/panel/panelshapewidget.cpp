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
#include "panelshapewidget.h"

#include "panelcommands.h"
#include "panellayout.h"
#include "../QPropertyUndoCommand/qpropertyundocommand.h"
#include "../diagram.h"
#include "../qetgraphicsitem/qetshapeitem.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QUndoStack>
#include <QVBoxLayout>

namespace {
QRectF sceneRectOf(QetShapeItem *shape)
{
	return shape->mapToScene(shape->rect().normalized()).boundingRect();
}
}

PanelShapePropertiesWidget::PanelShapePropertiesWidget(QetShapeItem *shape, QWidget *parent) :
	PropertiesEditorWidget(parent)
{
	const auto mm = [this](double max, int decimals = 1) {
		auto *b = new QDoubleSpinBox(this);
		b->setRange(0, max);
		b->setDecimals(decimals);
		b->setSuffix(QStringLiteral(" mm"));
		b->setKeyboardTracking(false);
		return b;
	};
	auto *form = new QFormLayout;
	m_role = new QLabel(this);
	form->addRow(tr("Kind"), m_role);
	auto *box = new QVBoxLayout(this);
	box->addLayout(form);
	box->addStretch();

	m_designation = new QLineEdit(this);
	m_article = new QLineEdit(this);
	m_article->setToolTip(tr("Free text: what is ordered for this part"));
	m_length = mm(20000);
	m_width = mm(20000);
	m_length_label = new QLabel(this);
	m_width_label = new QLabel(this);
	m_scale = new QLabel(this);
	m_thickness = mm(100);
	m_origin = new QComboBox(this);
	m_origin->addItems({tr("bottom left"), tr("top left"), tr("top right"), tr("bottom right")});
	m_depth = mm(1000);
	m_fixing = new QComboBox(this);
	m_fixing->addItem(tr("Tapped hole"), int(PanelHole::Thread));
	m_fixing->addItem(tr("Through hole"), int(PanelHole::Drill));
	m_fixing_size = mm(100);
	m_fixing_size->setToolTip(tr("Nominal size of the thread (M5: 5) or diameter of the hole"));
	m_spacing = mm(5000);
	m_spacing->setToolTip(tr("0: a hole at each end only"));
	m_end = mm(1000);
	m_rows_box = new QSpinBox(this);
	m_rows_box->setRange(1, 2);
	m_cut_kind = new QComboBox(this);
	m_cut_kind->addItem(tr("Round hole"), int(PanelHole::Drill));
	m_cut_kind->addItem(tr("Tapped hole"), int(PanelHole::Thread));
	m_cut_kind->addItem(tr("Rectangle"), int(PanelHole::Rectangle));
	m_cut_kind->addItem(tr("Slot"), int(PanelHole::Slot));
	m_d1 = mm(5000, 2);
	m_d2 = mm(5000, 2);
	m_radius = mm(1000, 2);

	const auto row = [&](const QString &text, QWidget *field) {
		auto *label = new QLabel(text, this);
		form->addRow(label, field);
		m_rows << qMakePair(label, field);
	};
	row(tr("Designation"), m_designation);
	form->addRow(m_length_label, m_length);
	m_rows << qMakePair(m_length_label, static_cast<QWidget *>(m_length));
	form->addRow(m_width_label, m_width);
	m_rows << qMakePair(m_width_label, static_cast<QWidget *>(m_width));
	row(tr("Scale"), m_scale);
	row(tr("Sheet thickness"), m_thickness);
	row(tr("Zero point"), m_origin);
	row(tr("Height above the surface"), m_depth);
	row(tr("Fixing"), m_fixing);
	row(tr("Fixing size"), m_fixing_size);
	row(tr("Hole spacing"), m_spacing);
	row(tr("End distance"), m_end);
	row(tr("Rows of holes"), m_rows_box);
	row(tr("Cut-out"), m_cut_kind);
	row(tr("Diameter / width"), m_d1);
	row(tr("Height"), m_d2);
	row(tr("Corner radius"), m_radius);
	row(tr("Article"), m_article);

	for (QLineEdit *e : {m_designation, m_article})
		connect(e, &QLineEdit::editingFinished, this, &PanelShapePropertiesWidget::applyData);
	for (QDoubleSpinBox *b : {m_thickness, m_depth, m_fixing_size, m_spacing, m_end, m_d1, m_d2, m_radius})
		connect(b, &QDoubleSpinBox::valueChanged, this, &PanelShapePropertiesWidget::applyData);
	for (QComboBox *c : {m_origin, m_fixing, m_cut_kind})
		connect(c, &QComboBox::currentIndexChanged, this, &PanelShapePropertiesWidget::applyData);
	connect(m_rows_box, &QSpinBox::valueChanged, this, &PanelShapePropertiesWidget::applyData);
	connect(m_length, &QDoubleSpinBox::valueChanged, this, &PanelShapePropertiesWidget::applySize);
	connect(m_width, &QDoubleSpinBox::valueChanged, this, &PanelShapePropertiesWidget::applySize);
	setItem(shape);
}

void PanelShapePropertiesWidget::setItem(QetShapeItem *shape)
{
	if (m_diagram) disconnect(&m_diagram->undoStack(), nullptr, this, nullptr);
	m_shape = shape;
	m_diagram = shape ? qobject_cast<Diagram *>(shape->scene()) : nullptr;
		// undo, redo and the script API change the part too
	if (m_diagram)
		connect(&m_diagram->undoStack(), &QUndoStack::indexChanged, this, &PanelShapePropertiesWidget::updateUi);
	updateUi();
}

QString PanelShapePropertiesWidget::title() const
{
	return tr("Cabinet layout");
}

/**
	The drawing scale of the shape: its own for a surface, else the one of
	the surface it lies on.
*/
double PanelShapePropertiesWidget::mmPerUnit() const
{
	if (!m_shape) return 1;
	const PanelData data = m_shape->panelData();
	if (data.role == PanelData::Surface) return qMax(1e-6, data.mm_per_unit);
	if (auto *d = qobject_cast<Diagram *>(m_shape->scene())) {
		const QPointF c = sceneRectOf(m_shape).center();
		for (QetShapeItem *s : PanelLayout::surfaces(d))
			if (sceneRectOf(s).contains(c)) return qMax(1e-6, s->panelData().mm_per_unit);
	}
	return 1;
}

void PanelShapePropertiesWidget::updateUi()
{
	if (!m_shape) return;
	m_updating = true;
	const PanelData data = m_shape->panelData();
	QString kind;
	switch (data.role) {
		case PanelData::Surface: kind = tr("Mounting surface"); break;
		case PanelData::DinRail: kind = tr("DIN rail"); break;
		case PanelData::Duct:    kind = tr("Cable duct"); break;
		case PanelData::Cutout:  kind = tr("Cut-out"); break;
		case PanelData::Keepout: kind = tr("Keep-out area"); break;
		default: break;
	}
	m_role->setText(QStringLiteral("<b>%1</b>").arg(kind));
	m_designation->setText(data.designation);
	m_article->setText(data.article);

	const QRectF r = m_shape->rect().normalized();
	const double k = mmPerUnit();
	const bool horizontal = r.width() >= r.height();
	if (data.isLengthPart()) {
		m_length_label->setText(tr("Length"));
		m_width_label->setText(tr("Width"));
		m_length->setValue((horizontal ? r.width() : r.height()) * k);
		m_width->setValue((horizontal ? r.height() : r.width()) * k);
	} else {
		m_length_label->setText(tr("Width"));
		m_width_label->setText(tr("Height"));
		m_length->setValue(r.width() * k);
		m_width->setValue(r.height() * k);
	}
	m_scale->setText(tr("%1 mm per drawing unit").arg(QString::number(data.mm_per_unit, 'g', 6)));
	m_thickness->setValue(data.thickness);
	m_origin->setCurrentIndex(data.origin);
	m_depth->setValue(data.depth);
	m_fixing->setCurrentIndex(qMax(0, m_fixing->findData(int(data.fixing.type))));
	m_fixing_size->setValue(data.fixing.d1);
	m_spacing->setValue(data.spacing);
	m_end->setValue(data.end_distance);
	m_rows_box->setValue(data.rows);
	m_cut_kind->setCurrentIndex(qMax(0, m_cut_kind->findData(int(data.cutout.type))));
	m_d1->setValue(data.cutout.d1);
	m_d2->setValue(data.cutout.d2);
	m_radius->setValue(data.cutout.r);

	const bool surface = data.role == PanelData::Surface;
	const bool profile = data.isLengthPart();
	const bool cutout = data.role == PanelData::Cutout;
	const bool long_cut = cutout && (data.cutout.type == PanelHole::Rectangle || data.cutout.type == PanelHole::Slot);
	const QList<QWidget *> visible = {
		m_designation, m_article,
		cutout ? nullptr : m_length, cutout ? nullptr : m_width,
		surface ? m_scale : nullptr, surface ? m_thickness : nullptr, surface ? m_origin : nullptr,
		profile ? m_depth : nullptr, profile ? m_fixing : nullptr, profile ? m_fixing_size : nullptr,
		profile ? m_spacing : nullptr, profile ? m_end : nullptr, profile ? m_rows_box : nullptr,
		cutout ? m_cut_kind : nullptr, cutout ? m_d1 : nullptr, long_cut ? m_d2 : nullptr,
		cutout && data.cutout.type == PanelHole::Rectangle ? m_radius : nullptr};
	for (const auto &row : std::as_const(m_rows)) {
		const bool on = visible.contains(row.second);
		row.first->setVisible(on);
		row.second->setVisible(on);
	}
	m_updating = false;
}

PanelData PanelShapePropertiesWidget::dataFromUi() const
{
	PanelData data = m_shape->panelData();
	data.designation = m_designation->text().trimmed();
	data.article = m_article->text().trimmed();
	switch (data.role) {
		case PanelData::Surface:
			data.thickness = m_thickness->value();
			data.origin = m_origin->currentIndex();
			break;
		case PanelData::DinRail:
		case PanelData::Duct:
			data.depth = m_depth->value();
			data.fixing.type = PanelHole::Type(m_fixing->currentData().toInt());
			data.fixing.d1 = m_fixing_size->value();
			data.spacing = m_spacing->value();
			data.end_distance = m_end->value();
			data.rows = m_rows_box->value();
			break;
		case PanelData::Cutout:
			data.cutout.type = PanelHole::Type(m_cut_kind->currentData().toInt());
			data.cutout.d1 = m_d1->value();
			data.cutout.d2 = m_d2->value();
			data.cutout.r = m_radius->value();
			break;
		default:
			break;
	}
	return data;
}

/**
	@brief PanelShapePropertiesWidget::applyData
	The data of the fields as one undo step; a cut-out is drawn anew at
	its size, around its centre.
*/
void PanelShapePropertiesWidget::applyData()
{
	if (m_updating || !m_shape) return;
	auto *d = qobject_cast<Diagram *>(m_shape->scene());
	if (!d) return;
	const PanelData old = m_shape->panelData();
	const PanelData data = dataFromUi();
	if (data == old) return;
	auto *cmd = new ChangePanelDataCommand(m_shape, data);
	if (data.role == PanelData::Cutout && data.cutout.d1 > 0) {
		const double k = mmPerUnit();
		const bool long_cut = data.cutout.type == PanelHole::Rectangle || data.cutout.type == PanelHole::Slot;
		const double w = data.cutout.d1 / k;
		const double h = (long_cut && data.cutout.d2 > 0 ? data.cutout.d2 : data.cutout.d1) / k;
		const QRectF r = m_shape->rect().normalized();
		const QRectF n(r.center() - QPointF(w / 2, h / 2), QSizeF(w, h));
		if (n != r) new QPropertyUndoCommand(m_shape.data(), "rect", QVariant(r), QVariant(n), cmd);
	}
	d->undoStack().push(cmd);
	updateUi();
}

/**
	@brief PanelShapePropertiesWidget::applySize
	Length and width of a rail or a duct around its centre line, width
	and height of a surface or a keep-out area from its top left corner.
*/
void PanelShapePropertiesWidget::applySize()
{
	if (m_updating || !m_shape) return;
	auto *d = qobject_cast<Diagram *>(m_shape->scene());
	if (!d) return;
	const PanelData data = m_shape->panelData();
	const QRectF r = m_shape->rect().normalized();
	const double k = mmPerUnit();
	const double a = m_length->value() / k, b = m_width->value() / k;
	if (a <= 0 || b <= 0) return;
	QRectF n;
	if (data.isLengthPart() && r.width() < r.height())
		n = QRectF(r.center().x() - b / 2, r.top(), b, a);
	else if (data.isLengthPart())
		n = QRectF(r.left(), r.center().y() - b / 2, a, b);
	else
		n = QRectF(r.topLeft(), QSizeF(a, b));
	if (qAbs(n.width() - r.width()) < 1e-9 && qAbs(n.height() - r.height()) < 1e-9 && n.topLeft() == r.topLeft())
		return;
	auto *undo = new QPropertyUndoCommand(m_shape.data(), "rect", QVariant(r), QVariant(n));
	undo->setText(tr("change the size of %1").arg(data.designation.isEmpty() ? tr("a cabinet layout part")
																			   : data.designation));
	d->undoStack().push(undo);
}
