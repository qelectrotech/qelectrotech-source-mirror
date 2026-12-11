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
#include "dynamictextfieldeditor.h"

#include <QPropertyUndoCommand/qpropertyundocommand.h>
#include <editor/graphicspart/customelementpart.h>
#include <editor/graphicspart/partdynamictextfield.h>
#include <editor/graphicspart/partterminal.h>
#include <qetapp.h>
#include <qetinformation.h>
#include <ui/alignmenttextdialog.h>
#include <ui/compositetexteditdialog.h>
#include <utils/dialogplacement.h>
#include "qetelementeditor.h"
#include <editor/elementscene.h>
#include <utils/qetutils.h>
#include "ui_dynamictextfieldeditor.h"

#include <QColorDialog>
#include <QGraphicsItem>
#include <QPointer>
#include <QSignalBlocker>

DynamicTextFieldEditor::DynamicTextFieldEditor(QETElementEditor *editor,
											   PartDynamicTextField *text_field,
											   QWidget *parent) :
	ElementItemEditor(editor, parent),
	ui(new Ui::DynamicTextFieldEditor)
{
	ui -> setupUi(this);
	ui -> m_composite_text_pb -> setDisabled(true);
	ui -> m_elmt_info_cb -> setDisabled(true);
	QETUtils::fitLongComboList(ui -> m_elmt_info_cb); //#2061
	setupWidget();
	if(text_field) {
		setPart(text_field);
	}
}

DynamicTextFieldEditor::~DynamicTextFieldEditor()
{
	delete ui;
	if(!m_connection_list.isEmpty()) {
		for(const QMetaObject::Connection& con : m_connection_list) {
			disconnect(con);
		}
	}
}

/**
	@brief DynamicTextFieldEditor::setPart
	Set part as current edited part of this widget.
	@param part
	@return true if part can be edited by this widget
*/
bool DynamicTextFieldEditor::setPart(CustomElementPart *part)
{
	disconnectConnections();

	QGraphicsItem *qgi = part -> toItem();
	if(!qgi) {
		return false;
	}
	else if (qgi -> type() != PartDynamicTextField::Type) {
		return false;
	}

	m_text_field = static_cast<PartDynamicTextField *>(qgi);
	updateForm();
	setUpConnections();
	fillInfoComboBox();
	return true;
}

bool DynamicTextFieldEditor::setParts(QList <CustomElementPart *> parts)
{
	if (parts.isEmpty())
	{
		m_parts.clear();
		disconnectConnections();
		m_text_field = nullptr;

		return true;
	}

	if (PartDynamicTextField *part = static_cast<PartDynamicTextField *>(parts.first()))
	{
		disconnectConnections();
		m_text_field = part;
		m_parts.clear();
		m_parts.append(part);

		for (int i=1; i < parts.length(); i++)
			m_parts.append(static_cast<PartDynamicTextField*>(parts[i]));

		setUpConnections();
		fillInfoComboBox();
		updateForm();
		return true;
	}
	return(false);
}

/**
	@brief DynamicTextFieldEditor::currentPart
	@return The current edited part, note they can return nullptr if
	there is not a currently edited part.
*/
CustomElementPart *DynamicTextFieldEditor::currentPart() const
{
	return m_text_field.data();
}

QList<CustomElementPart*> DynamicTextFieldEditor::currentParts() const
{
	QList<CustomElementPart*> parts;
	for (auto part: m_parts) {
		parts.append(static_cast<CustomElementPart*>(part));
	}
	return parts;
}

void DynamicTextFieldEditor::updateForm()
{
	if(m_text_field) {
		ui -> m_x_sb -> setValue(m_text_field.data() -> anchorPos().x());
		ui -> m_y_sb -> setValue(m_text_field.data() -> anchorPos().y());
		ui -> m_rotation_sb -> setValue(QET::correctAngle(m_text_field.data() -> rotation()));
		ui -> m_frame_cb -> setChecked(m_text_field.data() -> frame());
		ui -> m_user_text_le -> setText(m_text_field.data() -> text());
		ui -> m_size_sb -> setValue(m_text_field.data() -> font().pointSize());
		ui->m_keep_visual_rotation_cb->setChecked(m_text_field.data()->keepVisualRotation());
		ui->m_rotation_point_center_cb->setChecked(m_text_field.data()->rotationPointCenter());
			//Block signals while loading the colour into the button.
			//KColorButton::changed fires on a programmatic setColor() as well
			//as on user interaction, and m_color_kpb_changed() applies the new
			//colour to *every* selected part -- so merely showing the first
			//part's colour would overwrite the colour of all the others.
			//The other widgets above are immune because they are wired to
			//user-only signals (editingFinished, clicked), which setValue()
			//and setChecked() do not emit.
		{
			const QSignalBlocker blocker(m_color_kpb);
			m_color_kpb -> setColor(m_text_field.data() -> color());
		}
			//Rounded as on_m_width_sb_editingFinished() compares it;
			//setValue(int) would truncate 61.7 to 61
		ui -> m_width_sb -> setValue(qRound(m_text_field.data() -> textWidth()));
		ui -> m_font_pb -> setText(m_text_field -> font().family());

		switch (m_text_field.data() -> textFrom()) {
			case DynamicElementTextItem::UserText: {
				ui -> m_text_from_cb -> setCurrentIndex(0);
				break;
			}
			case DynamicElementTextItem::ElementInfo: {
				ui -> m_text_from_cb -> setCurrentIndex(1);
				ui -> m_elmt_info_cb -> setCurrentIndex(
					ui -> m_elmt_info_cb -> findData(m_text_field.data() -> infoName()));
				break;
			}
			case DynamicElementTextItem::CompositeText: {
				ui -> m_text_from_cb -> setCurrentIndex(2);
			}
		}

		updateTextFromWidgetsEnabled(ui -> m_text_from_cb -> currentIndex()); //For enable the good widget
	}
}

void DynamicTextFieldEditor::setupWidget()
{
	m_color_kpb = new KColorButton(this);
	m_color_kpb->setObjectName(QString::fromUtf8("m_color_kpb"));

	connect(m_color_kpb, &KColorButton::changed,
			this, &DynamicTextFieldEditor::m_color_kpb_changed);

	ui->m_main_grid_layout->addWidget(m_color_kpb, 6, 1, 1, 2);
}

void DynamicTextFieldEditor::setUpConnections()
{
	disconnectConnections();

	//Setup the connection
	m_connection_list << connect(m_text_field.data(), &PartDynamicTextField::colorChanged, this, [this](){this -> updateForm();});
	m_connection_list << connect(m_text_field.data(), &PartDynamicTextField::fontChanged, this, [this](){this -> updateForm();});
	m_connection_list << connect(m_text_field.data(), &PartDynamicTextField::taggChanged, this, [this](){this -> updateForm();});
	m_connection_list << connect(m_text_field.data(), &PartDynamicTextField::textFromChanged, this, [this](){this -> updateForm();});
	m_connection_list << connect(m_text_field.data(), &PartDynamicTextField::textChanged, this, [this](){this -> updateForm();});
	m_connection_list << connect(m_text_field.data(), &PartDynamicTextField::infoNameChanged, this, [this](){this -> updateForm();});
	m_connection_list << connect(m_text_field.data(), &PartDynamicTextField::rotationChanged, this, [this](){this -> updateForm();});
	m_connection_list << connect(m_text_field.data(), &PartDynamicTextField::frameChanged, this, [this](){this -> updateForm();});
	m_connection_list << connect(m_text_field.data(), &PartDynamicTextField::textWidthChanged, this, [this](){this -> updateForm();});
	m_connection_list << connect(m_text_field.data(), &PartDynamicTextField::compositeTextChanged,this, [this](){this -> updateForm();});
	m_connection_list << connect(m_text_field.data(), &PartDynamicTextField::keepVisualRotationChanged, this, [this](){this -> updateForm();});
	m_connection_list << connect(m_text_field.data(), &PartDynamicTextField::rotationPointCenterChanged, this, [this](){this -> updateForm();});
	m_connection_list << connect(m_text_field.data(), &PartDynamicTextField::alignmentChanged, this, [this](){this -> updateForm();});
	m_connection_list << connect(m_text_field.data(), &PartDynamicTextField::xChanged, this, [this](){this -> updateForm();});
	m_connection_list << connect(m_text_field.data(), &PartDynamicTextField::yChanged, this, [this](){this -> updateForm();});

	// Refresh info combo when element data changes (e.g. type switched to PLC-Slave)
	m_connection_list << connect(elementEditor()->elementScene(), &ElementScene::elementInfoChanged,
								 this, &DynamicTextFieldEditor::fillInfoComboBox);
}

void DynamicTextFieldEditor::disconnectConnections()
{
		//Remove previous connection
	if(!m_connection_list.isEmpty())
		for(const auto &connection : m_connection_list) {
			disconnect(connection);
		}
	m_connection_list.clear();
}

/**
	@brief DynamicTextFieldEditor::terminalCount
	@return the number of connection points of the edited symbol
*/
int DynamicTextFieldEditor::terminalCount() const
{
	int count = 0;
	for (QGraphicsItem *qgi : elementEditor()->elementScene()->items()) {
		if (qgraphicsitem_cast<PartTerminal *>(qgi)) {
			++count;
		}
	}
	return count;
}

/**
	@brief DynamicTextFieldEditor::fillInfoComboBox
	Fill the combo box "element information"
*/
void DynamicTextFieldEditor::fillInfoComboBox()
{
	ui -> m_elmt_info_cb -> clear();

	QStringList strl;
	auto ed = elementEditor()->elementScene()->elementData();
	auto type = ed.m_type;

	if((type & ElementData::AllReport) || (type == ElementData::ConductorDefinition)) {
		strl = QETInformation::folioReportInfoKeys();
	}
	else {
		strl = QETInformation::elementInfoKeys();

		bool is_slave = (type == ElementData::Slave);
		bool is_plc_slave = (is_slave
							 && ed.m_slave_type == ElementData::PLCSlave);

		if (is_plc_slave) {
			QStringList plc_keys = {
				QETInformation::ELMT_PLC_TYPE,
				QETInformation::ELMT_PLC_ADDRESS,
				QETInformation::ELMT_PLC_FUNCTION,
				QETInformation::ELMT_PLC_COMMENT,
				QETInformation::ELMT_PLC_CROSSREF,
				QETInformation::ELMT_PLC_TC,
				QETInformation::ELMT_PLC_T1,
				QETInformation::ELMT_PLC_T2,
				QETInformation::ELMT_PLC_T3,
				QETInformation::ELMT_PLC_T4
			};
			strl = plc_keys + strl;
		} else {
			strl.removeAll(QETInformation::ELMT_PLC_TYPE);
			strl.removeAll(QETInformation::ELMT_PLC_ADDRESS);
			strl.removeAll(QETInformation::ELMT_PLC_FUNCTION);
			strl.removeAll(QETInformation::ELMT_PLC_COMMENT);
			strl.removeAll(QETInformation::ELMT_PLC_CROSSREF);
			strl.removeAll(QETInformation::ELMT_PLC_TC);
			strl.removeAll(QETInformation::ELMT_PLC_T1);
			strl.removeAll(QETInformation::ELMT_PLC_T2);
			strl.removeAll(QETInformation::ELMT_PLC_T3);
			strl.removeAll(QETInformation::ELMT_PLC_T4);
		}

		if (is_slave) {
			strl.prepend(QETInformation::ELMT_XREF);
		}

			//Read from the wires, never stored (#1585)
		if (type == ElementData::Terminal) {
			strl << QETInformation::terminalConductorInfoKeys(terminalCount())
				 << QETInformation::terminalStripInfoKeys(); //#2046
		}

			//The custom properties this symbol defines (discussion #561)
		strl << ed.m_custom_info_keys;
		strl.removeDuplicates();
	}

	for (int i=0; i<strl.size();++i) {
		const QString name = QETInformation::translatedInfoKey(strl[i]);
		ui -> m_elmt_info_cb -> addItem(name.isEmpty() ? strl[i] : name, strl[i]);
	}
}

void DynamicTextFieldEditor::on_m_x_sb_editingFinished()
{
	double value = ui -> m_x_sb -> value();
	for (int i = 0; i < m_parts.length(); i++) {
		const QPointF anchor = m_parts[i] -> anchorPos();
		QPropertyUndoCommand *undo = new QPropertyUndoCommand(m_parts[i], "anchorPos", anchor, QPointF(value, anchor.y()));
		undo -> setText(tr("Move a text field"));
		undo -> enableAnimation(true);
		undoStack().push(undo);
	}
}

void DynamicTextFieldEditor::on_m_y_sb_editingFinished()
{
	double value = ui -> m_y_sb -> value();
	for (int i = 0; i < m_parts.length(); i++) {
		const QPointF anchor = m_parts[i] -> anchorPos();
		QPropertyUndoCommand *undo = new QPropertyUndoCommand(m_parts[i], "anchorPos", anchor, QPointF(anchor.x(), value));
		undo -> setText(tr("Move a text field"));
		undo -> enableAnimation(true);
		undoStack().push(undo);
	}
}

void DynamicTextFieldEditor::on_m_rotation_sb_editingFinished()
{
	int value = ui -> m_rotation_sb -> value();
	for (int i = 0; i < m_parts.length(); i++) {
		QPropertyUndoCommand *undo = new QPropertyUndoCommand(m_parts[i], "rotation", m_parts[i] -> rotation(), value);
		undo -> setText(tr("Rotate a text field"));
		undo -> enableAnimation(true);
		undoStack().push(undo);
	}
}

void DynamicTextFieldEditor::on_m_user_text_le_editingFinished()
{
	QString text = ui -> m_user_text_le -> text();
	for (int i = 0; i < m_parts.length(); i++) {
		QPropertyUndoCommand *undo = new QPropertyUndoCommand(m_parts[i], "text", m_parts[i] -> text(), text);
		undo -> setText(tr("Edit the text of a text field"));
		undoStack().push(undo);
	}
}

void DynamicTextFieldEditor::on_m_size_sb_editingFinished()
{
	QFont font_ = m_text_field -> font();
	font_.setPointSize(ui -> m_size_sb -> value());
	for (int i = 0; i < m_parts.length(); i++) {
		QPropertyUndoCommand *undo = new QPropertyUndoCommand(m_parts[i], "font", m_parts[i] -> font(), font_);
		undo -> setText(tr("Change the font of a text field"));
		undoStack().push(undo);
	}
}

void DynamicTextFieldEditor::on_m_frame_cb_clicked()
{
	bool frame = ui -> m_frame_cb -> isChecked();

	for (int i = 0; i < m_parts.length(); i++) {
		if(frame != m_parts[i] -> frame()) {
			QPropertyUndoCommand *undo = new QPropertyUndoCommand(m_parts[i], "frame", m_parts[i] -> frame(), frame);
			undo -> setText(tr("Modify the frame of a text field"));
			undoStack().push(undo);
		}
	}
}

void DynamicTextFieldEditor::on_m_width_sb_editingFinished()
{
	qreal width = (qreal)ui -> m_width_sb -> value();

	for (int i = 0; i < m_parts.length(); i++) {
			//The box shows whole pixels: a width fitted to the text is not
			//rounded just by leaving the box.
		if(ui -> m_width_sb -> value() != qRound(m_parts[i] -> textWidth())) {
			QPropertyUndoCommand *undo = new QPropertyUndoCommand(m_parts[i], "textWidth", m_parts[i] -> textWidth(), width);
			undo -> setText(tr("Change the width of a text"));
			undoStack().push(undo);
		}
	}
}

void DynamicTextFieldEditor::on_m_elmt_info_cb_activated(int index) {
	Q_UNUSED(index)

	QString info = ui -> m_elmt_info_cb -> currentData().toString();
	for (int i = 0; i < m_parts.length(); i++) {
		if(info != m_parts[i] -> infoName()) {
			QPropertyUndoCommand *undo = new QPropertyUndoCommand(m_parts[i], "infoName", m_parts[i] -> infoName(), info);
			undo->setText(tr("Edit text information"));
			undoStack().push(undo);
			m_parts[i]->setPlainText(
						elementEditor()->elementScene()->elementData().m_informations.value(m_parts[i] -> infoName()).toString());
		}
	}
}

/**
	@brief DynamicTextFieldEditor::updateTextFromWidgetsEnabled
	Enable the widget matching @p index (the "text from" combo box's current
	index) and disable the other two. Purely cosmetic: called both from the
	real user-activated slot below and from updateForm() when the form is
	(re)filled for a part/selection, so it must never touch m_parts's data —
	see on_m_text_from_cb_activated() for the part-mutating counterpart.
*/
void DynamicTextFieldEditor::updateTextFromWidgetsEnabled(int index)
{
	ui -> m_user_text_le -> setDisabled(true);
	ui -> m_elmt_info_cb -> setDisabled(true);
	ui -> m_composite_text_pb -> setDisabled(true);

	if(index == 0) {
		ui->m_user_text_le->setEnabled(true);
	}
	else if (index == 1) {
		ui->m_elmt_info_cb->setEnabled(true);
	}
	else {
		ui->m_composite_text_pb->setEnabled(true);
	}
}

void DynamicTextFieldEditor::on_m_text_from_cb_activated(int index) {
	updateTextFromWidgetsEnabled(index);

	DynamicElementTextItem::TextFrom tf;
	if(index == 0) {
		tf = DynamicElementTextItem::UserText;
	}
	else if(index == 1) {
		tf = DynamicElementTextItem::ElementInfo;
	}
	else {
		tf = DynamicElementTextItem::CompositeText;
	}

	for (int i = 0; i < m_parts.length(); i++) {
		if(tf != m_parts[i] -> textFrom()) {
			QPropertyUndoCommand *undo = new QPropertyUndoCommand(m_parts[i], "textFrom", m_parts[i] -> textFrom(), tf);
			undo -> setText(tr("Change text source, text"));
			undoStack().push(undo);
		}
	}
}

void DynamicTextFieldEditor::on_m_composite_text_pb_clicked()
{
	bool isReport = false;
	auto type = elementEditor()->elementScene()->elementData().m_type;
	if ((type & ElementData::AllReport) || (type == ElementData::ConductorDefinition)) {
		isReport = true;
	}

	CompositeTextEditDialog ctd(m_text_field.data() -> compositeText(), isReport, this);
	if (type == ElementData::Terminal) {
		ctd.addTerminalConductorInfo(terminalCount());
	}
	if (!isReport) {
		const auto ed = elementEditor()->elementScene()->elementData();
		ctd.addCustomInfo(ed.withCustomInfo(ed.m_informations));
	}
	DialogPlacement::placeBelow(&ctd, ui->m_composite_text_pb);
	if(ctd.exec()) {
		QString ct = ctd.plainText();
		for (int i = 0; i < m_parts.length(); i++) {
			if(ct != m_parts[i] -> compositeText()) {
				QPropertyUndoCommand *undo =\
					new QPropertyUndoCommand(m_parts[i], "compositeText", m_parts[i] -> compositeText(), ctd.plainText());
				undoStack().push(undo);
			}
		}
	}
}

void DynamicTextFieldEditor::on_m_alignment_pb_clicked()
{
	QList<Qt::Alignment> old_alignments;
	for (PartDynamicTextField *part : std::as_const(m_parts))
		old_alignments << part -> alignment();

	AlignmentTextDialog atd(m_text_field.data() -> alignment(), this);
	DialogPlacement::placeBelow(&atd, ui->m_alignment_pb);
		//Each point picked shows at once. Closing the dialog makes one
		//Undo step for each text field, from where it was to the end.
	bool picked = false;
	connect(&atd, &AlignmentTextDialog::alignmentChanged, this,
			[this, &picked](Qt::Alignment alignment) {
		picked = true;
		for (PartDynamicTextField *part : std::as_const(m_parts))
			part -> setAlignmentAtAnchor(alignment);
	});
	atd.exec();
	if (!picked)
		return;

	for (int i = 0; i < m_parts.length(); i++) {
		if(atd.alignment() != old_alignments[i]) {
			QPropertyUndoCommand *undo =\
				new QPropertyUndoCommand(
					m_parts[i], "alignmentAtAnchor",
					QVariant(old_alignments[i]), QVariant(atd.alignment()));
			undo -> setText(tr("Modify the alignment of a text field"));
			undoStack().push(undo);
		}
	}
}

void DynamicTextFieldEditor::on_m_font_pb_clicked()
{
	bool ok;
	QFont font_ = QFontDialog::getFont(&ok, m_text_field -> font(), this, QString(),
									   QFontDialog::DontUseNativeDialog);
	if (ok && font_ != this -> font()) {
		ui -> m_font_pb -> setText(font_.family());
		ui -> m_size_sb -> setValue(font_.pointSize());

		for (int i = 0; i < m_parts.length(); i++) {
			QPropertyUndoCommand *undo = new QPropertyUndoCommand(m_parts[i], "font", m_parts[i] -> font(), font_);
			undo -> setText(tr("Change the font of a text field"));
			undoStack().push(undo);
		}
	}
}

void DynamicTextFieldEditor::m_color_kpb_changed(QColor newColor) {
	if (!newColor.isValid()) {
		return;
	}

	for (int i = 0; i < m_parts.length(); i++) {
		if(newColor != m_parts[i] -> color()) {
			QPropertyUndoCommand *undo = new QPropertyUndoCommand(m_parts[i], "color", m_parts[i] -> color(), newColor);
			undo -> setText(tr("Change the color of a text field"));
			undoStack().push(undo);
		}
	}
}

void DynamicTextFieldEditor::on_m_keep_visual_rotation_cb_clicked()
{
	bool keep = ui -> m_keep_visual_rotation_cb -> isChecked();

	for (int i = 0; i < m_parts.length(); i++) {
		if(keep != m_parts[i] -> keepVisualRotation()) {
			QPropertyUndoCommand *undo = new QPropertyUndoCommand(m_parts[i], "keepVisualRotation", m_parts[i] -> frame(), keep);
			undo -> setText(tr("Modify the conservation of the angle"));
			undoStack().push(undo);
		}
	}
}

void DynamicTextFieldEditor::on_m_rotation_point_center_cb_clicked()
{
	bool center = ui->m_rotation_point_center_cb->isChecked();

	for (int i = 0; i < m_parts.length(); i++) {
		if (center != m_parts[i]->rotationPointCenter()) {
			QPropertyUndoCommand *undo = new QPropertyUndoCommand(m_parts[i], "rotationPointCenter", m_parts[i]->rotationPointCenter(), center);
			undo->setText(tr("Change the rotation point of a text field"));
			undoStack().push(undo);
		}
	}
}