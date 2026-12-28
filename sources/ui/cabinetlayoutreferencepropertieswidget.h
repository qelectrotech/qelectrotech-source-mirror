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
#ifndef CABINETLAYOUTREFERENCEPROPERTIESWIDGET_H
#define CABINETLAYOUTREFERENCEPROPERTIESWIDGET_H

#include "../PropertiesEditor/propertieseditorwidget.h"

#include <QFont>
#include <QPointer>

class CabinetLayoutReferenceItem;

namespace Ui {
	class CabinetLayoutReferencePropertiesWidget;
}

/**
	@brief The CabinetLayoutReferencePropertiesWidget class
	The properties of one box of a cabinet layout: the size of its device
	(read only, it comes from the device), its line, fill and rotation,
	and what its label shows. Based on the work of IBSYSLevi in pull
	request #1400.
*/
class CabinetLayoutReferencePropertiesWidget : public PropertiesEditorWidget
{
	Q_OBJECT

	public:
		explicit CabinetLayoutReferencePropertiesWidget(CabinetLayoutReferenceItem *item,
														QWidget *parent = nullptr);
		~CabinetLayoutReferencePropertiesWidget() override;

		void setItem(CabinetLayoutReferenceItem *item);
		CabinetLayoutReferenceItem *item() const { return m_item.data(); }

		void apply() override;
		void reset() override;
		QUndoCommand *associatedUndo() const override;
		QString title() const override { return tr("Edit a cabinet layout box"); }
		void updateUi() override;
		bool setLiveEdit(bool live_edit) override;

	private:
		void setUpEditConnection();
		void clearEditConnection();
		void chooseFont();

		Ui::CabinetLayoutReferencePropertiesWidget *ui;
		QPointer<CabinetLayoutReferenceItem> m_item;
		QFont m_current_font;
		QList<QMetaObject::Connection> m_edit_connection;
		QMetaObject::Connection m_item_connection;
};

#endif // CABINETLAYOUTREFERENCEPROPERTIESWIDGET_H
