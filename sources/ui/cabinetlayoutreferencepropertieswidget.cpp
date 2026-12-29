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
#include "cabinetlayoutreferencepropertieswidget.h"

#include "ui_cabinetlayoutreferencepropertieswidget.h"
#include "../QPropertyUndoCommand/qpropertyundocommand.h"
#include "../diagram.h"
#include "../qetgraphicsitem/cabinetlayoutreferenceitem.h"
#include "../qetinformation.h"

#include <QFontDialog>

namespace {
		/// Adds a property change of @p item to @p undo, made if needed
	void addChange(QPropertyUndoCommand *&undo, QObject *item, const char *property,
				   const QVariant &old_value, const QVariant &new_value)
	{
		if (undo)
			new QPropertyUndoCommand(item, property, old_value, new_value, undo);
		else
			undo = new QPropertyUndoCommand(item, property, old_value, new_value);
	}
}

CabinetLayoutReferencePropertiesWidget::CabinetLayoutReferencePropertiesWidget(
		CabinetLayoutReferenceItem *item, QWidget *parent) :
	PropertiesEditorWidget(parent),
	ui(new Ui::CabinetLayoutReferencePropertiesWidget)
{
	ui->setupUi(this);
	for (const auto &[text, style] : {std::pair{tr("None"), Qt::NoPen},
									  std::pair{tr("Solid"), Qt::SolidLine},
									  std::pair{tr("Dashed"), Qt::DashLine},
									  std::pair{tr("Dotted"), Qt::DotLine},
									  std::pair{tr("Dash-dot"), Qt::DashDotLine},
									  std::pair{tr("Dash-dot-dot"), Qt::DashDotDotLine}})
		ui->m_box_pen_style_cb->addItem(text, int(style));
	ui->m_box_brush_color_kpb->setAlphaChannelEnabled(true);
	ui->m_box_pen_color_kpb->setAlphaChannelEnabled(true);
	ui->m_box_width_dsb->setSuffix(tr(" mm"));
	ui->m_box_height_dsb->setSuffix(tr(" mm"));
	ui->m_box_rotation_sb->setSuffix(tr(" °"));
		//The box's rotation is kept in [0, 360[ (CabinetLayoutReferenceItem::itemChange())
	ui->m_box_rotation_sb->setWrapping(true);
	ui->m_text_rotation_sb->setSuffix(tr(" °"));
	ui->m_elmt_info_cb->addItem(QETInformation::translatedInfoKey(QStringLiteral("label")),
								QStringLiteral("label"));
	for (const QString &key : QETInformation::elementInfoKeys())
		if (key != QLatin1String("label"))
			ui->m_elmt_info_cb->addItem(QETInformation::translatedInfoKey(key), key);
		//Not an edit of its own: it opens the font dialog
	connect(ui->m_font_pb, &QPushButton::clicked,
			this, &CabinetLayoutReferencePropertiesWidget::chooseFont);
	setItem(item);
}

CabinetLayoutReferencePropertiesWidget::~CabinetLayoutReferencePropertiesWidget()
{
	delete ui;
}

void CabinetLayoutReferencePropertiesWidget::setItem(CabinetLayoutReferenceItem *item)
{
	if (m_item_connection) disconnect(m_item_connection);
	m_item = item;
	if (m_item)
		m_item_connection = connect(m_item.data(), &CabinetLayoutReferenceItem::changed,
									this, &CabinetLayoutReferencePropertiesWidget::updateUi);
	updateUi();
}

/**
	@brief CabinetLayoutReferencePropertiesWidget::updateUi
	Shows the box. The edits are listened to again only in live edit:
	otherwise the dialog applies them on OK (apply()).
*/
void CabinetLayoutReferencePropertiesWidget::updateUi()
{
	clearEditConnection();
	if (!m_item) return;

	ui->m_box_width_dsb->setValue(m_item->realWidthMm());
	ui->m_box_height_dsb->setValue(m_item->realHeightMm());

	const QPen pen = m_item->pen();
	const int style = ui->m_box_pen_style_cb->findData(int(pen.style()));
	ui->m_box_pen_style_cb->setCurrentIndex(style >= 0 ? style : 1);
	ui->m_box_pen_width_dsb->setValue(pen.widthF());
	ui->m_box_pen_color_kpb->setColor(pen.color());
	const bool has_line = pen.style() != Qt::NoPen;
	for (QWidget *widget : {static_cast<QWidget *>(ui->label_box_pen_width),
							static_cast<QWidget *>(ui->m_box_pen_width_dsb),
							static_cast<QWidget *>(ui->label_box_pen_color),
							static_cast<QWidget *>(ui->m_box_pen_color_kpb)})
		widget->setVisible(has_line);

		//A box that shows its picture is not filled
	ui->m_box_brush_color_kpb->setColor(m_item->brush().style() == Qt::NoBrush
										? QColor(Qt::transparent) : m_item->brush().color());
	ui->m_box_brush_color_kpb->setVisible(!m_item->hasLayoutPicture());
	ui->label_box_fill_color->setVisible(!m_item->hasLayoutPicture());

	ui->m_box_rotation_sb->setValue(qRound(m_item->rotation()));
	const int info = ui->m_elmt_info_cb->findData(m_item->displayedInfoKey());
	ui->m_elmt_info_cb->setCurrentIndex(info >= 0 ? info : 0);
	ui->m_text_rotation_sb->setValue(qRound(m_item->textRotation()));
	m_current_font = m_item->font();
	ui->m_font_pb->setText(QStringLiteral("%1, %2").arg(m_current_font.family())
						   .arg(m_current_font.pointSize()));

	if (m_live_edit) setUpEditConnection();
}

void CabinetLayoutReferencePropertiesWidget::chooseFont()
{
	bool ok = false;
	const QFont font = QFontDialog::getFont(&ok, m_current_font, this);
	if (!ok) return;
	m_current_font = font;
	ui->m_font_pb->setText(QStringLiteral("%1, %2").arg(font.family()).arg(font.pointSize()));
	if (m_live_edit) apply();
}

QUndoCommand *CabinetLayoutReferencePropertiesWidget::associatedUndo() const
{
	if (!m_item) return nullptr;
	QPropertyUndoCommand *undo = nullptr;
	CabinetLayoutReferenceItem *item = m_item.data();

	QPen pen = item->pen();
	pen.setStyle(Qt::PenStyle(ui->m_box_pen_style_cb->currentData().toInt()));
	pen.setWidthF(ui->m_box_pen_width_dsb->value());
	pen.setColor(ui->m_box_pen_color_kpb->color());
	if (pen != item->pen())
		addChange(undo, item, "pen", item->pen(), pen);

	if (!item->hasLayoutPicture()) {
		const QColor fill = ui->m_box_brush_color_kpb->color();
		const QBrush brush = fill.alpha() == 0 ? QBrush(Qt::NoBrush) : QBrush(fill);
		if (brush != item->brush())
			addChange(undo, item, "brush", item->brush(), brush);
	}

	const qreal rotation = ui->m_box_rotation_sb->value();
	if (!qFuzzyCompare(1 + rotation, 1 + item->rotation()))
		addChange(undo, item, "rotation", item->rotation(), rotation);

	const QString key = ui->m_elmt_info_cb->currentData().toString();
	if (key != item->displayedInfoKey())
		addChange(undo, item, "displayedInfoKey", item->displayedInfoKey(), key);

	const qreal text_rotation = ui->m_text_rotation_sb->value();
	if (!qFuzzyCompare(1 + text_rotation, 1 + item->textRotation()))
		addChange(undo, item, "textRotation", item->textRotation(), text_rotation);

	if (m_current_font != item->font())
		addChange(undo, item, "font", item->font(), m_current_font);

	if (undo) undo->setText(tr("Edit a cabinet layout box"));
	return undo;
}

void CabinetLayoutReferencePropertiesWidget::apply()
{
	if (!m_item || !m_item->diagram()) return;
	if (QUndoCommand *undo = associatedUndo())
		m_item->diagram()->undoStack().push(undo);
	updateUi();
}

void CabinetLayoutReferencePropertiesWidget::reset()
{
	updateUi();
}

bool CabinetLayoutReferencePropertiesWidget::setLiveEdit(bool live_edit)
{
	if (live_edit == m_live_edit) return true;
	m_live_edit = live_edit;
	if (m_live_edit)
		setUpEditConnection();
	else
		clearEditConnection();
	return true;
}

void CabinetLayoutReferencePropertiesWidget::setUpEditConnection()
{
	clearEditConnection();
	if (!m_item) return;
	const auto apply_ = [this]() { apply(); };
	m_edit_connection << connect(ui->m_box_pen_style_cb, &QComboBox::activated, this, apply_);
	m_edit_connection << connect(ui->m_box_pen_width_dsb, &QDoubleSpinBox::valueChanged, this, apply_);
	m_edit_connection << connect(ui->m_box_pen_color_kpb, &KColorButton::changed, this, apply_);
	m_edit_connection << connect(ui->m_box_brush_color_kpb, &KColorButton::changed, this, apply_);
	m_edit_connection << connect(ui->m_box_rotation_sb, &QSpinBox::valueChanged, this, apply_);
	m_edit_connection << connect(ui->m_elmt_info_cb, &QComboBox::activated, this, apply_);
	m_edit_connection << connect(ui->m_text_rotation_sb, &QSpinBox::valueChanged, this, apply_);
}

void CabinetLayoutReferencePropertiesWidget::clearEditConnection()
{
	for (const auto &connection : std::as_const(m_edit_connection))
		disconnect(connection);
	m_edit_connection.clear();
}
