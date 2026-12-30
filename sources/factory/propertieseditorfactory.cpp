/*
		Copyright 2006-2026 QElectroTech Team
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
#include "propertieseditorfactory.h"

#include <PropertiesEditor/propertieseditorwidget.h>
#include <cable/cablepart.h>
#include <cable/cablepropertieseditorwidget.h>
#include <cablelist/cablelistmodel.h>
#include <cablelist/cablelistmodelpropertieswidget.h>
#include <terminallist/terminallistmodel.h>
#include <terminallist/terminallistmodelpropertieswidget.h>
#include <qetgraphicsitem/ViewItem/projectdbmodel.h>
#include <qetgraphicsitem/ViewItem/qetgraphicstableitem.h>
#include <qetgraphicsitem/ViewItem/ui/graphicstablepropertieseditor.h>
#include <qetgraphicsitem/ViewItem/ui/projectdbmodelpropertieswidget.h>
#include <qetgraphicsitem/conductor.h>
#include <qetgraphicsitem/conductortextitem.h>
#include <qetgraphicsitem/diagramimageitem.h>
#include <qetgraphicsitem/dynamicelementtextitem.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/elementtextitemgroup.h>
#include <qetgraphicsitem/independenttextitem.h>
#include <qetgraphicsitem/qetshapeitem.h>
#include <qetgraphicsitem/dimensionitem.h>
#include <qetgraphicsitem/cabinetlayoutreferenceitem.h>
#include <ui/dimensionpropertieswidget.h>
#include <ui/cabinetlayoutreferencepropertieswidget.h>
#include <itemgroups.h>
#include <shield/shieldshapeitem.h>
#include <ui/shieldpropertieswidget.h>
#include <qetgraphicsitem/structureboxitem.h>
#include <ui/dynamicelementtextitemeditor.h>
#include <ui/elementpropertieswidget.h>
#include <ui/conductorpropertieseditorwidget.h>
#include <ui/imagepropertieswidget.h>
#include <ui/inditextpropertieswidget.h>
#include <ui/multielementinfowidget.h>
#include <ui/shapegraphicsitempropertieswidget.h>
#include <panel/panelshapewidget.h>
#include <ui/structureboxpropertieswidget.h>

#include <QGraphicsItem>
#include <QSet>
#include <QSettings>

/**
	@brief PropertiesEditorFactory::propertiesEditor
	@param model : the model to be edited
	@param editor :
	if the properties editor to be created is the same class as editor,
	the this function set item as edited item of editor and return editor
	@param parent : parent widget of the returned editor
	@return an editor or nullptr
*/
PropertiesEditorWidget *PropertiesEditorFactory::propertiesEditor(
		QAbstractItemModel *model,
		PropertiesEditorWidget *editor,
		QWidget *parent)
{
	if (auto m = dynamic_cast<ProjectDBModel *>(model))
	{
		if (editor &&
			editor->metaObject()->className()
				== ProjectDBModelPropertiesWidget::staticMetaObject.className())
		{
			static_cast<ProjectDBModelPropertiesWidget *>(editor)->setModel(m);
			return editor;
		}
		return new ProjectDBModelPropertiesWidget(m, parent);
	}
	if (auto m = dynamic_cast<CableListModel *>(model))
	{
		if (editor &&
			editor->metaObject()->className()
				== CableListModelPropertiesWidget::staticMetaObject.className())
		{
			static_cast<CableListModelPropertiesWidget *>(editor)->setModel(m);
			return editor;
		}
		return new CableListModelPropertiesWidget(m, parent);
	}
	if (auto m = dynamic_cast<TerminalListModel *>(model))
	{
		if (editor &&
			editor->metaObject()->className()
				== TerminalListModelPropertiesWidget::staticMetaObject.className())
		{
			static_cast<TerminalListModelPropertiesWidget *>(editor)->setModel(m);
			return editor;
		}
		return new TerminalListModelPropertiesWidget(m, parent);
	}
	return nullptr;
}

/**
	@brief propertiesEditor
	@param items : The items to be edited
	@param editor :
	If the properties editor to be created is the same class as editor,
	then this function set item as edited item of editor and return editor
	@param parent : parent widget of the returned editor
	@return : an editor or nullptr;
*/
PropertiesEditorWidget *PropertiesEditorFactory::propertiesEditor(
		QList<QGraphicsItem *> items,
		PropertiesEditorWidget *editor,
		QWidget *parent)
{
		//Selecting a conductor's text label edits its parent conductor (#500),
		//mirroring how double-clicking the label opens the conductor dialog.
		//A rubber band over wires selects their labels too: each label
		//counts as its conductor, once.
	QList<QGraphicsItem *> mapped;
	QSet<QGraphicsItem *> seen;
	for (QGraphicsItem *qgi : std::as_const(items)) {
		if (auto *cti = qgraphicsitem_cast<ConductorTextItem *>(qgi)) {
			if (Conductor *parent_cond = cti->parentConductor()) {
				qgi = parent_cond;
			}
		}
		if (!seen.contains(qgi)) {
			seen.insert(qgi);
			mapped << qgi;
		}
	}
	items = MultiElementInfoWidget::withoutOwnTexts(mapped);

	const int count_ = items.size();
	if (count_ == 0) {
		return nullptr;
	}
	QGraphicsItem *item = items.first();
	const int type_ = item->type();

	QString class_name;
	if (editor) {
		class_name = editor->metaObject()->className();
	}

		//A shield and the connection point it is grouped with are one
		//thing to the user: one click on the ring selects both, and the
		//shield's own window is what says about them what there is to
		//say. Without this the pair falls into the window for several
		//kinds of item below, which only lists the symbol wired from
		//the shield. dynamic_cast, not qgraphicsitem_cast: a shield
		//keeps the item type of every shape, so that cast would also
		//take a plain ellipse for a shield.
	{
		QList<ShieldShapeItem *> shields;
		for (QGraphicsItem *qgi : items) {
			if (auto *shield = dynamic_cast<ShieldShapeItem *>(qgi))
				shields << shield;
		}
		if (shields.size() == 1) {
			const QUuid group = ItemGroups::groupOf(shields.first());
			bool only_its_group = !group.isNull();
			for (QGraphicsItem *qgi : items) {
				if (qgi == shields.first())
					continue;
				if (ItemGroups::groupOf(qgi) != group) {
					only_its_group = false;
					break;
				}
			}
			if (count_ == 1 || only_its_group) {
				if (class_name == ShieldPropertiesWidget::staticMetaObject.className()) {
					static_cast<ShieldPropertiesWidget *>(editor)->setItem(shields.first());
					return editor;
				}
				return new ShieldPropertiesWidget(shields.first(), parent);
			}
		}
	}

		//The editor widget can only edit one item
		//or several items of the same type,
		//or the information of several elements (#1439)
	bool same_type = true;
	for (auto qgi : items) {
		if (qgi->type() != type_) {
			same_type = false;
			break;
		}
	}
	if (!same_type || (type_ == Element::Type && count_ > 1))
	{
		const QList<Element *> elements =
				MultiElementInfoWidget::informationElements(items);
		if (elements.isEmpty()) {
			return nullptr;
		}
		const int other_items = count_ - elements.size();
		if (class_name == MultiElementInfoWidget::staticMetaObject.className())
		{
			static_cast<MultiElementInfoWidget *>(editor)->setElements(elements, other_items);
			return editor;
		}
		return new MultiElementInfoWidget(elements, other_items, parent);
	}

	switch (type_)
	{
		case Conductor::Type: //1001
		{
			//Off unless enabled in the preferences (General page): selecting
			//a conductor then brings up nothing in the dock, as before.
			if (!QSettings().value(
					QStringLiteral("diagrameditor/conductor_properties_panel"),
					false).toBool()) {
				return nullptr;
			}
			QList<Conductor *> conductors;
			for (QGraphicsItem *qgi : std::as_const(items)) {
				conductors << static_cast<Conductor *>(qgi);
			}

			if (class_name == ConductorPropertiesEditorWidget::staticMetaObject.className())
			{
				static_cast<ConductorPropertiesEditorWidget*>(editor)->setConductors(conductors);
				return editor;
			}
			return new ConductorPropertiesEditorWidget(conductors, parent);
		}
		case Element::Type: //1000
		{
			auto elmt = static_cast<Element*>(item);
			//auto created_editor = new ElementPropertiesWidget(elmt, parent);

				//We already edit an element, just update the editor with a new element
			if (class_name == ElementPropertiesWidget::staticMetaObject.className())
			{
				static_cast<ElementPropertiesWidget*>(editor)->setElement(elmt);
				return  editor;
			}
			return  new ElementPropertiesWidget(elmt, parent);
		}
		case IndependentTextItem::Type: //1005
		{
			QList<IndependentTextItem *> text_list;
			for (QGraphicsItem *qgi : items) {
				text_list.append(static_cast<IndependentTextItem*>(qgi));
			}

			if (class_name == IndiTextPropertiesWidget::staticMetaObject.className())
			{
				static_cast<IndiTextPropertiesWidget*>(editor)->setText(text_list);
				return  editor;
			}

			return new IndiTextPropertiesWidget(text_list, parent);
		}
		case DiagramImageItem::Type: //1007
		{
			if (count_ > 1) {
				return nullptr;
			}
			return new ImagePropertiesWidget(static_cast<DiagramImageItem*>(item), parent);
		}
		case QetShapeItem::Type: //1008
		{
			QList<QetShapeItem *> shapes_list;
			for (QGraphicsItem *qgi : items) {
				shapes_list.append(static_cast<QetShapeItem*>(qgi));
			}

				//A single part of a cabinet layout: its own properties
			if (shapes_list.size() == 1 && shapes_list.first()->isPanelPart())
			{
				if (class_name == PanelShapePropertiesWidget::staticMetaObject.className())
				{
					static_cast<PanelShapePropertiesWidget*>(editor)->setItem(shapes_list.first());
					return editor;
				}
				return new PanelShapePropertiesWidget(shapes_list.first(), parent);
			}

			if (class_name == ShapeGraphicsItemPropertiesWidget::staticMetaObject.className())
			{
				static_cast<ShapeGraphicsItemPropertiesWidget*>(editor)->setItems(shapes_list);
				return editor;
			}

			return new ShapeGraphicsItemPropertiesWidget(shapes_list, parent);
		}
		case DimensionItem::Type: //1014
		{
			QList<DimensionItem *> dim_list;
			for (QGraphicsItem *qgi : items) {
				dim_list.append(static_cast<DimensionItem*>(qgi));
			}

			if (class_name == DimensionPropertiesWidget::staticMetaObject.className())
			{
				static_cast<DimensionPropertiesWidget*>(editor)->setItems(dim_list);
				return editor;
			}

			return new DimensionPropertiesWidget(dim_list, parent);
		}
		case CabinetLayoutReferenceItem::Type: //1026
		{
				//A box stands for one device: one at a time
			if (count_ > 1) return nullptr;
			auto *box = static_cast<CabinetLayoutReferenceItem *>(item);
			if (class_name == CabinetLayoutReferencePropertiesWidget::staticMetaObject.className())
			{
				static_cast<CabinetLayoutReferencePropertiesWidget *>(editor)->setItem(box);
				return editor;
			}
			return new CabinetLayoutReferencePropertiesWidget(box, parent);
		}
		case StructureBoxItem::Type: //1015
		{
				//A structure box is a QetShapeItem subclass, but the useful
				//thing to edit is its plant/location/prefix identity rather
				//than its pen and brush -- so it gets its own editor instead
				//of falling into the shape case above.
			if (count_ > 1) {
				return nullptr;
			}
			return new StructureBoxPropertiesWidget(static_cast<StructureBoxItem *>(item), parent);
		}
		case DynamicElementTextItem::Type: //1010
		{
			if (count_ > 1) {
				return nullptr;
			}

			DynamicElementTextItem *deti = static_cast<DynamicElementTextItem *>(item); 
				//For dynamic element text, we open the element editor to edit it
				//If we already edit an element, just update the editor with a new element
			if (class_name == ElementPropertiesWidget::staticMetaObject.className())
			{
				static_cast<ElementPropertiesWidget*>(editor)->setDynamicText(deti);
				return editor;
			}
			return new ElementPropertiesWidget(deti, parent);
		}
		case QGraphicsItemGroup::Type:
		{
			if (count_ > 1) {
				return nullptr;
			}

			if(ElementTextItemGroup *group = dynamic_cast<ElementTextItemGroup *>(item))
			{
					//For element text item group, we open the element editor to edit it
					//If we already edit an element, just update the editor with a new element
				if(class_name == ElementPropertiesWidget::staticMetaObject.className())
				{
					static_cast<ElementPropertiesWidget *>(editor)->setTextsGroup(group);
					return editor;
				}
				return new ElementPropertiesWidget(group, parent);
			}
			break;
		}
		case QetGraphicsTableItem::Type:
		{
			if (count_ > 1) {
				return nullptr;
			}

			auto table = static_cast<QetGraphicsTableItem*>(item);
			if (class_name == GraphicsTablePropertiesEditor::staticMetaObject.className())
			{
				static_cast<GraphicsTablePropertiesEditor*>(editor)->setTable(table);
				return editor;
			}
			return new GraphicsTablePropertiesEditor(table, parent);
		}
		case CablePart::Type: //1012
		{
			if (count_ > 1) {
				return nullptr;
			}
			auto part = static_cast<CablePart *>(item);
				//The fields belong to the cable, never to one of its
				//lines: whichever line is picked, it is the cable which
				//is edited.
			Cable *cable = part->cable();
			if (!cable) {
				return nullptr;
			}

			if (class_name == CablePropertiesEditorWidget::staticMetaObject.className())
			{
				static_cast<CablePropertiesEditorWidget *>(editor)->setCable(cable, part);
				return editor;
			}
			return new CablePropertiesEditorWidget(cable, part, parent);
		}
		default:
			return nullptr;
	}

	return nullptr;
}
