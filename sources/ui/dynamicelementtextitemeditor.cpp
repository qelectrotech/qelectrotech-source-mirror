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
#include "dynamicelementtextitemeditor.h"

#include <QPropertyUndoCommand/qpropertyundocommand.h>
#include <diagram.h>
#include <elementtextpattern.h>
#include <qetproject.h>
#include <qetgraphicsitem/dynamicelementtextitem.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/elementtextitemgroup.h>
#include <ui_dynamicelementtextitemeditor.h>
#include <undocommand/addelementtextcommand.h>
#include <undocommand/deleteqgraphicsitemcommand.h>
#include "dynamicelementtextmodel.h"

#include <QTreeView>
#include <QUndoCommand>

DynamicElementTextItemEditor::DynamicElementTextItemEditor(Element *element, QWidget *parent) :
	AbstractElementPropertiesEditorWidget(parent),
	ui(new Ui::DynamicElementTextItemEditor)
{
	ui->setupUi(this);
	
	ui->m_tree_view->setItemDelegate(new DynamicTextItemDelegate(ui->m_tree_view));
	ui->m_remove_selection->setDisabled(true);
	
	setElement(element);
}

DynamicElementTextItemEditor::DynamicElementTextItemEditor(const QList<Element *> &elements, QWidget *parent) :
	AbstractElementPropertiesEditorWidget(parent),
	ui(new Ui::DynamicElementTextItemEditor)
{
	ui->setupUi(this);

	ui->m_tree_view->setItemDelegate(new DynamicTextItemDelegate(ui->m_tree_view));
	ui->m_remove_selection->setDisabled(true);

	setElements(elements);
}

DynamicElementTextItemEditor::~DynamicElementTextItemEditor()
{
	delete ui;
}

void DynamicElementTextItemEditor::setElement(Element *element)
{
	if (m_element == element && m_elements.isEmpty())
		return;

	m_elements.clear();
	m_element = element;

	ui->m_add_text->setEnabled(true);
	ui->m_add_group->setEnabled(true);
	ui->m_export_pb->setEnabled(true);
	ui->m_import_pb->setEnabled(true);
	ui->m_tree_view->setEnabled(true);

	DynamicElementTextModel *old_model = m_model;
	m_model = new DynamicElementTextModel(element, ui->m_tree_view);
	connect(m_model, &DynamicElementTextModel::dataChanged, this, &DynamicElementTextItemEditor::dataEdited);
	ui->m_tree_view->setModel(m_model);

	if(old_model)
		delete old_model;
}

void DynamicElementTextItemEditor::setElements(const QList<Element *> &elements)
{
	m_elements.clear();
	for (Element *el : elements) {
		if (el) {
			m_elements << QPointer<Element>(el);
		}
	}
	if (m_elements.size() == 1) {
		Element *single = m_elements.first().data();
		m_elements.clear();
		m_element = nullptr;
		setElement(single);
		return;
	}

	m_element = m_elements.isEmpty() ? nullptr : m_elements.first().data();

	// Structural per-element actions are disabled in multi-edit mode
	ui->m_add_text->setEnabled(false);
	ui->m_remove_selection->setEnabled(false);
	ui->m_add_group->setEnabled(false);
	ui->m_export_pb->setEnabled(false);
	ui->m_import_pb->setEnabled(false);

	DynamicElementTextModel *old_model = m_model;
	m_model = nullptr;
	if (m_element) {
		m_model = new DynamicElementTextModel(m_element.data(), ui->m_tree_view);
		connect(m_model, &DynamicElementTextModel::dataChanged, this, &DynamicElementTextItemEditor::dataEdited);
		ui->m_tree_view->setModel(m_model);
	}
	if (old_model)
		delete old_model;

	// Enable the tree if every selected element has at least one dynamic text item or text group
	bool all_have_texts = !m_elements.isEmpty();
	for (const auto &ptr : std::as_const(m_elements)) {
		if (!ptr || (ptr->dynamicTextItems().isEmpty() && ptr->textGroups().isEmpty())) {
			all_have_texts = false;
			break;
		}
	}
	ui->m_tree_view->setEnabled(all_have_texts);
	ui->m_tree_view->setToolTip(all_have_texts
		? tr("Changed text properties are applied to matching texts and text groups of all selected elements.")
		: tr("Some selected elements have no dynamic texts."));
}

bool DynamicElementTextItemEditor::setLiveEdit(bool live_edit)
{
	m_live_edit = live_edit;
	return true;
}

void DynamicElementTextItemEditor::apply()
{
	QList <QUndoCommand *> undo_list;
	
		//Get all dynamic text item of the element
	QList <DynamicElementTextItem *> deti_list;
	deti_list << m_element.data()->dynamicTextItems();
		for(ElementTextItemGroup *group : m_element.data()->textGroups())
			deti_list << group->texts();
		
	for (DynamicElementTextItem *deti : deti_list)
	{
		QUndoCommand *undo = m_model->undoForEditedText(deti);

		if (undo->childCount() == 1)
		{
			QPropertyUndoCommand *quc = new QPropertyUndoCommand(static_cast<const QPropertyUndoCommand *>(undo->child(0)));
			if (quc->text().isEmpty())
				quc->setText(undo->text());
			undo_list << quc;
			delete undo;
		}
		else if(undo->childCount() > 1)
			undo_list << undo;
		else
			delete undo;
	}
	
		//Get all texts groups of the edited element
	for (ElementTextItemGroup *group : m_element.data()->textGroups())
	{
		QUndoCommand *undo = m_model->undoForEditedGroup(group);
		
		if (undo->childCount() == 1)
		{
			QPropertyUndoCommand *quc = new QPropertyUndoCommand(static_cast<const QPropertyUndoCommand *>(undo->child(0)));
			if (quc->text().isEmpty())
				quc->setText(undo->text());
			undo_list << quc;
			delete undo;
		}
		else if(undo->childCount() > 1)
			undo_list << undo;
		else
			delete undo;
	}
	
	if(!undo_list.isEmpty() && m_element->diagram())
	{
		if (undo_list.size() == 1)
		{
			m_element->diagram()->undoStack().push(undo_list.first());
		}
		else
		{
			QUndoStack &us = m_element->diagram()->undoStack();
			us.beginMacro(tr("Edit an element texts"));
			for (QUndoCommand *quc : undo_list)
				us.push(quc);
			us.endMacro();
		}
	}
}

/**
	@brief DynamicElementTextItemEditor::setCurrentText
	Expand and select the item for text text
	@param text
*/
void DynamicElementTextItemEditor::setCurrentText(DynamicElementTextItem *text)
{
	QModelIndex index = m_model->indexFromText(text);
	if(!index.isValid())
		return;

	ui->m_tree_view->expand(index);
	ui->m_tree_view->setCurrentIndex(index);
	ui->m_remove_selection->setEnabled(true);
}

/**
	@brief DynamicElementTextItemEditor::setCurrentGroup
	Expand and select the item for group group
	@param group
*/
void DynamicElementTextItemEditor::setCurrentGroup(ElementTextItemGroup *group)
{
	QModelIndex index = m_model->indexFromGroup(group);
	if(!index.isValid())
		return;
	
	ui->m_tree_view->expand(index);
	ui->m_tree_view->setCurrentIndex(index);
	ui->m_remove_selection->setEnabled(true);
}

QUndoCommand *DynamicElementTextItemEditor::associatedUndo() const
{
	QUndoCommand *parent_undo = new QUndoCommand(tr("Edit element text"));
	for (DynamicElementTextItem *deti : m_element.data()->dynamicTextItems())
		m_model->undoForEditedText(deti, parent_undo);
	
	for (ElementTextItemGroup *grp : m_element.data()->textGroups())
		m_model->undoForEditedGroup(grp, parent_undo);
	
	if(parent_undo->childCount() >= 1)
	{
		if(parent_undo->childCount() >= 2)
			parent_undo->setText(tr("Edit %1 telement text").arg(QString::number(parent_undo->childCount())));
		return parent_undo;
	}
	else
		return nullptr;
}

QList<QUndoCommand *> DynamicElementTextItemEditor::associatedUndos() const
{
	QList<QUndoCommand *> result;
	if (!isMultiEdit()) {
		if (QUndoCommand *u = associatedUndo()) {
			result << u;
		}
		return result;
	}
	if (!m_element || !m_model || !ui->m_tree_view->isEnabled()) {
		return result;
	}

	const QString first_loc = m_element.data()->location().toString();
	bool same_symbol = !first_loc.isEmpty();
	if (same_symbol) {
		for (const auto &ptr : std::as_const(m_elements)) {
			if (!ptr || ptr->location().toString() != first_loc) {
				same_symbol = false;
				break;
			}
		}
	}

	struct PropEdit {
		const char *prop;
		QVariant value;
		QString text;
	};

	auto extractPropEdits = [](QUndoCommand *diff) -> QList<PropEdit> {
		QList<PropEdit> edits;
		if (!diff) {
			return edits;
		}
		for (int c = 0; c < diff->childCount(); ++c) {
			const auto *quc = dynamic_cast<const QPropertyUndoCommand *>(diff->child(c));
			if (quc && quc->propertyName()) {
				edits.append({quc->propertyName(), quc->newValue(), quc->text()});
			}
		}
		delete diff;
		return edits;
	};

	auto findMatchingTextInList = [same_symbol](const QList<DynamicElementTextItem *> &texts,
												const DynamicElementTextItem *tmpl,
												int tmpl_index) -> DynamicElementTextItem * {
		if (tmpl->textFrom() == DynamicElementTextItem::ElementInfo && !tmpl->infoName().isEmpty()) {
			for (DynamicElementTextItem *cand : texts) {
				if (cand->textFrom() == DynamicElementTextItem::ElementInfo
					&& cand->infoName() == tmpl->infoName()) {
					return cand;
				}
			}
			return nullptr;
		}
		if (same_symbol && tmpl_index >= 0 && tmpl_index < texts.size()) {
			DynamicElementTextItem *cand = texts.at(tmpl_index);
			if (cand && cand->textFrom() == tmpl->textFrom()) {
				return cand;
			}
		}
		return nullptr;
	};

	auto applyEditsToText = [&result](DynamicElementTextItem *target, const QList<PropEdit> &edits) {
		for (const PropEdit &ed : edits) {
			const QVariant old_val = target->property(ed.prop);
			if (old_val == ed.value) {
				continue;
			}
			if (qstrcmp(ed.prop, "layer") == 0) {
				const QString new_layer = ed.value.toString();
				if (!new_layer.isEmpty() && target->diagram() && target->diagram()->project()) {
					target->diagram()->project()->ensureDrawingLayer(new_layer);
				}
			}
			auto *cmd = new QPropertyUndoCommand(target, ed.prop, old_val, ed.value);
			if (!ed.text.isEmpty()) {
				cmd->setText(ed.text);
			}
			result << cmd;
		}
	};

	// 1. Standalone dynamic text items
	const QList<DynamicElementTextItem *> tmpl_texts = m_element.data()->dynamicTextItems();
	for (int idx = 0; idx < tmpl_texts.size(); ++idx) {
		DynamicElementTextItem *tmpl = tmpl_texts.at(idx);
		const QList<PropEdit> edits = extractPropEdits(m_model->undoForEditedText(tmpl));
		if (edits.isEmpty()) {
			continue;
		}
		for (const auto &ptr : std::as_const(m_elements)) {
			Element *el = ptr.data();
			if (!el || !el->diagram() || el->diagram()->isReadOnly()) {
				continue;
			}
			if (DynamicElementTextItem *target = findMatchingTextInList(el->dynamicTextItems(), tmpl, idx)) {
				applyEditsToText(target, edits);
			}
		}
	}

	// 2. Text groups and dynamic text items inside matching groups
	const QList<ElementTextItemGroup *> tmpl_groups = m_element.data()->textGroups();
	for (ElementTextItemGroup *tmpl_grp : tmpl_groups) {
		if (!tmpl_grp) {
			continue;
		}
		const QString grp_name = tmpl_grp->name();
		const QList<PropEdit> grp_edits = extractPropEdits(m_model->undoForEditedGroup(tmpl_grp));

		auto findMatchingGroup = [&grp_name](Element *el) -> ElementTextItemGroup * {
			for (ElementTextItemGroup *cand : el->textGroups()) {
				if (cand && cand->name() == grp_name) {
					return cand;
				}
			}
			return nullptr;
		};

		if (!grp_edits.isEmpty()) {
			for (const auto &ptr : std::as_const(m_elements)) {
				Element *el = ptr.data();
				if (!el || !el->diagram() || el->diagram()->isReadOnly()) {
					continue;
				}
				ElementTextItemGroup *target_grp = findMatchingGroup(el);
				if (!target_grp) {
					continue;
				}
				for (const PropEdit &ed : grp_edits) {
					const QVariant old_val = target_grp->property(ed.prop);
					if (old_val == ed.value) {
						continue;
					}
					auto *cmd = new QPropertyUndoCommand(target_grp, ed.prop, old_val, ed.value);
					if (!ed.text.isEmpty()) {
						cmd->setText(ed.text);
					}
					result << cmd;
				}
			}
		}

		// Texts inside the group
		const QList<DynamicElementTextItem *> grp_texts = tmpl_grp->texts();
		for (int idx = 0; idx < grp_texts.size(); ++idx) {
			DynamicElementTextItem *tmpl_txt = grp_texts.at(idx);
			const QList<PropEdit> txt_edits = extractPropEdits(m_model->undoForEditedText(tmpl_txt));
			if (txt_edits.isEmpty()) {
				continue;
			}
			for (const auto &ptr : std::as_const(m_elements)) {
				Element *el = ptr.data();
				if (!el || !el->diagram() || el->diagram()->isReadOnly()) {
					continue;
				}
				ElementTextItemGroup *target_grp = findMatchingGroup(el);
				if (!target_grp) {
					continue;
				}
				if (DynamicElementTextItem *target_txt = findMatchingTextInList(target_grp->texts(), tmpl_txt, idx)) {
					applyEditsToText(target_txt, txt_edits);
				}
			}
		}
	}
	return result;
}

void DynamicElementTextItemEditor::dataEdited()
{
	if (m_live_edit)
		apply();
}

/**
	@brief DynamicElementTextItemEditor::on_m_add_text_clicked
	Add a new dynamic text
*/
void DynamicElementTextItemEditor::on_m_add_text_clicked()
{
	if (!m_element)
		return;
	
	DynamicElementTextItem *deti = new DynamicElementTextItem(m_element);
	if (m_element->diagram())
	{
		m_element->diagram()->undoStack().push(new AddElementTextCommand(m_element, deti));
		setCurrentText(deti);
	}
	else
	{
		delete deti;
	}
}

/**
	@brief DynamicElementTextItemEditor::on_m_remove_selection_clicked
	Remove the selected item
*/
void DynamicElementTextItemEditor::on_m_remove_selection_clicked()
{
	DynamicElementTextItem *deti = m_model->textFromIndex(ui->m_tree_view->currentIndex());
	if(deti)
	{
		if(m_element->diagram())
		{
			DiagramContent dc;
			dc.m_element_texts << deti;
			m_element->diagram()->undoStack().push(new DeleteQGraphicsItemCommand(m_element->diagram(), dc));
		}
		return;
	}
	ElementTextItemGroup *group = m_model->groupFromIndex(ui->m_tree_view->currentIndex());
	if(group && m_element.data()->diagram())
		m_element.data()->diagram()->undoStack().push(new RemoveTextsGroupCommand(m_element.data(), group));
}

/**
	@brief DynamicElementTextItemEditor::on_m_add_group_clicked
	Add a new group
*/
void DynamicElementTextItemEditor::on_m_add_group_clicked()
{
	QString name = QInputDialog::getText(this, tr("Name of the group"), tr("Enter the name of the new group"));
	
	if(name.isEmpty())
		return;
	else if (m_element.data()->diagram())
		m_element.data()->diagram()->undoStack().push(new AddTextsGroupCommand(m_element, name));
}

void DynamicElementTextItemEditor::on_m_tree_view_clicked(const QModelIndex &index)
{
	if(m_model->indexIsText(index) || m_model->indexIsGroup(index))
		ui->m_remove_selection->setEnabled(true);
	else
		ui->m_remove_selection->setDisabled(true);
}

void DynamicElementTextItemEditor::on_m_export_pb_clicked()
{
	ExportElementTextPattern eetp(m_element);
}

void DynamicElementTextItemEditor::on_m_import_pb_clicked()
{
	ImportElementTextPattern ietp(m_element);
}
