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
#include "imageeditor.h"

#include <QPropertyUndoCommand/qpropertyundocommand.h>
#include <editor/elementscene.h>
#include <editor/graphicspart/partimage.h>
#include <editor/ui/lengthspinbox.h>

#include <QBuffer>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QUndoCommand>
#include <QVBoxLayout>

namespace {
		/// Above this many pixels on its longest side, a picture is
		/// offered to be made smaller
	const int max_pixels = 2048;
		/// Above this many bytes, a picture is warned about
	const int max_bytes = 1024 * 1024;

	QDoubleSpinBox *newSpinBox(QWidget *parent, double min, double max,
				   bool length = true)
	{
		auto sb = length ? new LengthSpinBox(parent) : new QDoubleSpinBox(parent);
		sb->setRange(min, max);
		sb->setDecimals(2);
		return sb;
	}
}

/**
	@brief ImageEditor::ImageEditor
	@param editor : the element editor
	@param parent : parent widget
*/
ImageEditor::ImageEditor(QETElementEditor *editor, QWidget *parent) :
	ElementItemEditor(editor, parent)
{
	m_info_label = new QLabel(this);
	m_info_label->setWordWrap(true);

	m_x_sb      = newSpinBox(this, -5000, 5000);
	m_y_sb      = newSpinBox(this, -5000, 5000);
	m_width_sb  = newSpinBox(this, 1, 10000);
	m_height_sb = newSpinBox(this, 1, 10000);
	m_angle_sb  = newSpinBox(this, -360, 360, false);
	m_angle_sb->setSuffix(QString(QChar(0x00b0)));
	m_angle_sb->setWrapping(true);
	m_opacity_sb = new QSpinBox(this);
	m_opacity_sb->setRange(0, 100);
	m_opacity_sb->setSuffix(QStringLiteral(" %"));

	m_keep_ratio_cb = new QCheckBox(tr("Keep proportions"), this);
	m_keep_ratio_cb->setToolTip(
				tr("The handles and the size boxes keep the proportions"
				   " of the picture"));
	m_mirror_cb = new QCheckBox(tr("Mirrored"), this);
	m_restore_ratio_pb = new QPushButton(tr("Restore proportions"), this);
	m_restore_ratio_pb->setToolTip(
				tr("Give the picture the proportions of its file again"));
	m_replace_pb = new QPushButton(tr("Replace the picture..."), this);

	auto form = new QFormLayout();
	form->addRow(tr("X :"), m_x_sb);
	form->addRow(tr("Y :"), m_y_sb);
	form->addRow(tr("Width :"), m_width_sb);
	form->addRow(tr("Height :"), m_height_sb);
	form->addRow(tr("Angle :"), m_angle_sb);
	form->addRow(tr("Opacity :"), m_opacity_sb);

	auto buttons = new QHBoxLayout();
	buttons->addWidget(m_restore_ratio_pb);
	buttons->addWidget(m_replace_pb);

	auto layout = new QVBoxLayout(this);
	layout->addWidget(m_info_label);
	layout->addLayout(form);
	layout->addWidget(m_keep_ratio_cb);
	layout->addWidget(m_mirror_cb);
	layout->addLayout(buttons);
	layout->addStretch();

	connect(m_x_sb, &QDoubleSpinBox::editingFinished,
			this, &ImageEditor::positionEdited);
	connect(m_y_sb, &QDoubleSpinBox::editingFinished,
			this, &ImageEditor::positionEdited);
	connect(m_width_sb, &QDoubleSpinBox::editingFinished,
			this, [this]() { sizeEdited(true); });
	connect(m_height_sb, &QDoubleSpinBox::editingFinished,
			this, [this]() { sizeEdited(false); });
	connect(m_angle_sb, &QDoubleSpinBox::editingFinished, this, [this]() {
		pushProperty("angle", m_angle_sb->value(), tr("Turn an image"));
	});
	connect(m_opacity_sb, &QSpinBox::editingFinished, this, [this]() {
		pushProperty("imageOpacity", m_opacity_sb->value() / 100.0,
					 tr("Change the opacity of an image"));
	});
	connect(m_keep_ratio_cb, &QCheckBox::clicked, this, [this](bool keep) {
		pushProperty("keepRatio", keep, tr("Keep the proportions of an image"));
	});
	connect(m_mirror_cb, &QCheckBox::clicked, this, [this](bool mirrored) {
		pushProperty("mirrored", mirrored, tr("Mirror an image"));
	});
	connect(m_restore_ratio_pb, &QPushButton::clicked,
			this, &ImageEditor::restoreRatio);
	connect(m_replace_pb, &QPushButton::clicked,
			this, &ImageEditor::replaceImage);
}

ImageEditor::~ImageEditor()
{
	disconnectPart();
}

/**
	@brief ImageEditor::setPart
	@param part : a PartImage, or nullptr to edit nothing
	@return false if @a part is not a picture
*/
bool ImageEditor::setPart(CustomElementPart *part)
{
	if (!part) {
		disconnectPart();
		m_part = nullptr;
		return true;
	}
	auto image = dynamic_cast<PartImage *>(part);
	if (!image)
		return false;
	if (image == m_part)
		return true;

	disconnectPart();
	m_part = image;
	connectPart();
	updateForm();
	return true;
}

CustomElementPart *ImageEditor::currentPart() const
{
	return m_part;
}

QList<CustomElementPart *> ImageEditor::currentParts() const
{
	if (m_part)
		return {m_part};
	return {};
}

/**
	@brief ImageEditor::chooseImageData
	Asks for a PNG, JPEG or SVG file and reads it, see checkImageData.
	@param parent : parent of the dialogs
	@return the file, or nothing if none was chosen or it cannot be used
*/
QByteArray ImageEditor::chooseImageData(QWidget *parent)
{
	QSettings settings;
	const QString dir = settings.value(
				QStringLiteral("elementeditor/image_dir")).toString();
	const QString file_name = QFileDialog::getOpenFileName(
				parent, tr("Choose a picture"), dir,
				tr("Pictures (*.png *.jpg *.jpeg *.svg)"));
	if (file_name.isEmpty())
		return {};
	settings.setValue(QStringLiteral("elementeditor/image_dir"),
					  QFileInfo(file_name).absolutePath());

	QFile file(file_name);
	if (!file.open(QIODevice::ReadOnly)) {
		QMessageBox::warning(parent, tr("Add a picture"),
							 tr("The file %1 cannot be read.")
							 .arg(QFileInfo(file_name).fileName()));
		return {};
	}
	return checkImageData(parent, file.readAll());
}

/**
	@brief ImageEditor::checkImageData
	Checks that @a data is a picture that can be put in an element. A
	PNG or JPEG larger than 2048 pixels is offered to be made smaller; a
	file larger than 1 MB is warned about, as it is saved in the element.
	@param parent : parent of the dialogs
	@param data : the file
	@return the file to use, or nothing if it cannot or should not be used
*/
QByteArray ImageEditor::checkImageData(QWidget *parent, QByteArray data)
{
	const ElementImage image = ElementImage::fromData(data);
	if (image.isNull()) {
		QMessageBox::warning(parent, tr("Add a picture"),
							 tr("This file is not a PNG, JPEG or SVG"
								" picture that can be read."));
		return {};
	}

	const QSizeF size = image.naturalSize();
	if (image.format() != QLatin1String("svg")
			&& qMax(size.width(), size.height()) > max_pixels) {
		const auto answer = QMessageBox::question(
					parent, tr("Large picture"),
					tr("This picture is %1 x %2 pixels. Make it at most %3"
					   " pixels on its longest side? A smaller picture keeps"
					   " the element file small.")
					.arg(size.width()).arg(size.height()).arg(max_pixels),
					QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel,
					QMessageBox::Yes);
		if (answer == QMessageBox::Cancel)
			return {};
		if (answer == QMessageBox::Yes) {
			QImage raster;
			raster.loadFromData(data);
			raster = raster.scaled(max_pixels, max_pixels,
								   Qt::KeepAspectRatio,
								   Qt::SmoothTransformation);
			const bool jpeg = image.format() == QLatin1String("jpg");
			QBuffer buffer;
			buffer.open(QIODevice::WriteOnly);
			if (raster.save(&buffer, jpeg ? "JPG" : "PNG", jpeg ? 90 : -1))
				data = buffer.data();
		}
	}

	if (data.size() > max_bytes) {
		const auto answer = QMessageBox::warning(
					parent, tr("Large picture"),
					tr("This picture takes %1 MB. It is saved inside the"
					   " element, so every project using the element grows"
					   " by as much. Add it anyway?")
					.arg(data.size() / (1024.0 * 1024.0), 0, 'f', 1),
					QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
		if (answer != QMessageBox::Yes)
			return {};
	}
	return data;
}

/**
	@brief ImageEditor::updateForm
	Shows the properties of the edited picture
*/
void ImageEditor::updateForm()
{
	if (!m_part)
		return;

	const QList<QWidget *> widgets {m_x_sb, m_y_sb, m_width_sb, m_height_sb,
				m_angle_sb, m_opacity_sb, m_keep_ratio_cb, m_mirror_cb};
	for (auto w : widgets)
		w->blockSignals(true);

	const QRectF rect = m_part->rect();
	const QPointF top_left = m_part->mapToScene(rect.topLeft());
	m_x_sb->setValue(top_left.x());
	m_y_sb->setValue(top_left.y());
	m_width_sb->setValue(rect.width());
	m_height_sb->setValue(rect.height());
	m_angle_sb->setValue(m_part->angle());
	m_opacity_sb->setValue(qRound(m_part->imageOpacity() * 100));
	m_keep_ratio_cb->setChecked(m_part->keepRatio());
	m_mirror_cb->setChecked(m_part->isMirrored());

	for (auto w : widgets)
		w->blockSignals(false);

	const ElementImage &image = m_part->image();
	if (image.isNull()) {
		m_info_label->setText(tr("No picture"));
	} else {
		const QSizeF size = image.naturalSize();
		m_info_label->setText(tr("%1 picture, %2 x %3, %4 kB")
							  .arg(image.format().toUpper())
							  .arg(qRound(size.width()))
							  .arg(qRound(size.height()))
							  .arg((image.data().size() + 1023) / 1024));
	}
}

void ImageEditor::connectPart()
{
	if (!m_part)
		return;
	const auto update = [this]() { updateForm(); };
	m_part_connections
			<< connect(m_part, &PartImage::rectChanged, this, update)
			<< connect(m_part, &PartImage::angleChanged, this, update)
			<< connect(m_part, &PartImage::mirroredChanged, this, update)
			<< connect(m_part, &PartImage::keepRatioChanged, this, update)
			<< connect(m_part, &PartImage::imageOpacityChanged, this, update)
			<< connect(m_part, &PartImage::imageChanged, this, update)
			<< connect(m_part, &PartImage::xChanged, this, update)
			<< connect(m_part, &PartImage::yChanged, this, update);
}

void ImageEditor::disconnectPart()
{
	for (const auto &c : std::as_const(m_part_connections))
		disconnect(c);
	m_part_connections.clear();
}

void ImageEditor::pushRect(const QRectF &rect, const QString &text)
{
	if (!m_part || rect == m_part->rect())
		return;
	auto undo = new QPropertyUndoCommand(m_part, "rect",
										 QVariant(m_part->rect()),
										 QVariant(rect));
	undo->setText(text);
	undoStack().push(undo);
}

void ImageEditor::pushProperty(const char *name, const QVariant &value,
							   const QString &text)
{
	if (!m_part)
		return;
	const QVariant old_value = m_part->property(name);
	if (old_value == value)
		return;
	auto undo = new QPropertyUndoCommand(m_part, name, old_value, value);
	undo->setText(text);
	undoStack().push(undo);
}

/**
	@brief ImageEditor::positionEdited
	Moves the box so that its top left corner, before it is turned, is
	at the edited X and Y.
*/
void ImageEditor::positionEdited()
{
	if (!m_part)
		return;
	QRectF rect = m_part->rect();
	rect.moveTopLeft(m_part->mapFromScene(m_x_sb->value(), m_y_sb->value()));
	pushRect(rect, tr("Move an image"));
}

/**
	@brief ImageEditor::sizeEdited
	Resizes the box about its centre. If the proportions are kept, the
	other side follows the edited one.
	@param width_edited : true if the width was edited, false the height
*/
void ImageEditor::sizeEdited(bool width_edited)
{
	if (!m_part)
		return;
	const QRectF old_rect = m_part->rect();
	qreal width = m_width_sb->value();
	qreal height = m_height_sb->value();
	if (m_part->keepRatio() && old_rect.width() > 0
			&& old_rect.height() > 0) {
		const qreal ratio = old_rect.width() / old_rect.height();
		if (width_edited)
			height = width / ratio;
		else
			width = height * ratio;
	}
	QRectF rect(0, 0, width, height);
	rect.moveCenter(old_rect.center());
	pushRect(rect, tr("Resize an image"));
}

/**
	@brief ImageEditor::restoreRatio
	Gives the box the proportions of the picture file again.
*/
void ImageEditor::restoreRatio()
{
	if (!m_part)
		return;
	const QRectF old_rect = m_part->rect();
	m_part->restoreRatio();
	const QRectF rect = m_part->rect();
	m_part->setRect(old_rect);
	pushRect(rect, tr("Restore the proportions of an image"));
}

/**
	@brief ImageEditor::replaceImage
	Asks for another picture file and puts it in the box. If the
	proportions are kept, the box takes those of the new picture, with
	the same width and centre.
*/
void ImageEditor::replaceImage()
{
	if (!m_part)
		return;
	const QByteArray data = chooseImageData(this);
	if (data.isEmpty())
		return;

	auto undo = new QUndoCommand(tr("Replace an image"));
	new QPropertyUndoCommand(m_part, "imageData",
							 QVariant(m_part->imageData()), QVariant(data),
							 undo);

	const QSizeF size = ElementImage::fromData(data).naturalSize();
	const QRectF old_rect = m_part->rect();
	if (m_part->keepRatio() && size.width() > 0 && size.height() > 0) {
		QRectF rect(0, 0, old_rect.width(),
					old_rect.width() * size.height() / size.width());
		rect.moveCenter(old_rect.center());
		if (rect != old_rect)
			new QPropertyUndoCommand(m_part, "rect", QVariant(old_rect),
									 QVariant(rect), undo);
	}
	undoStack().push(undo);
}
