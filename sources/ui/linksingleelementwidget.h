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
#ifndef LINKSINGLEELEMENTWIDGET_H
#define LINKSINGLEELEMENTWIDGET_H

#include "../devicebyid.h"

#include <properties/elementdata.h>
#include "abstractelementpropertieseditorwidget.h"

#include <QHash>
#include <QUuid>
#include <QDialog>
#include <QComboBox>

class QTreeWidgetItem;
class QCheckBox;
class Element;
class QMenu;

namespace Ui {
	class LinkSingleElementWidget;
}

/**
	@brief The LinkSingleElementWidget class
	this class provide a widget to select an element to be linked
	to the element given in the constructor.
	The element given in constructor must be linked with only
	one other element (like report or slave element).
	This widget detect automatically the kind of element given in
	the constructor and search all element that can be linked with it.
	If the element is already linked, the widget ask user to unlink.
	This widget embedded the diagram command for undo/redo the action
*/
class LinkSingleElementWidget : public AbstractElementPropertiesEditorWidget
{
	Q_OBJECT

		///Methods
	public:
		explicit LinkSingleElementWidget(Element *elmt,
						 QWidget *parent = nullptr);
		~LinkSingleElementWidget() override;

		void setElement (Element *element) override;
		void apply() override;
		QUndoCommand *associatedUndo() const override;
		QString title() const override;

	public slots:
		void updateUi() override;
		void buildTree();

	public:
		bool setLiveEdit(bool live_edit) override;

	private :
		QVector <QPointer<Element>> availableElements();
		void setUpCompleter();
		void clearTreeWidget();
		void setUpHeaderLabels();
		void updateItemsVisibility();
		bool prepareLink();
		void setPendingRow(QTreeWidgetItem *row);
		bool eventFilter(QObject *watched, QEvent *event) override;

			//The device ID field of a contact
		void setUpIdField();
		void updateIdField();
		void idEdited();
		void idEntered();
		void waitFor(const QString &id);
		void waitingIdChanged();
		bool acceptsFullMaster(Element *master);

	private slots:
		void diagramWasRemovedFromProject();
		void showedElementWasDeleted();
		void linkTriggered();
		void hideButtons();
		void showButtons();
		void headerCustomContextMenuRequested(const QPoint &pos);

		void on_m_unlink_pb_clicked();
		void on_m_tree_widget_itemDoubleClicked(QTreeWidgetItem *item, int column);
		void on_m_tree_widget_customContextMenuRequested(const QPoint &pos);
		void on_m_show_linked_pb_clicked();
		void on_m_show_this_pb_clicked();

		void on_m_search_field_textEdited(const QString &arg1);
		void hideFullMastersToggled(bool checked);

	private:
		Element *elementOf(QTreeWidgetItem *qtwi);
		void addUnbuiltRows();

	Ui::LinkSingleElementWidget *ui;

	QCheckBox *m_star_cb = nullptr;
	class QPushButton *m_pair_pb = nullptr;
	bool m_unlink = false;
	ElementData::Type m_filter;

	QHash <QTreeWidgetItem*, Element*> m_qtwi_elmt_hash;
		/// The rows of symbols on folios not built yet (lazy folios):
		/// their symbol in m_qtwi_elmt_hash is nullptr until elementOf()
		/// builds its folio
	QHash <QTreeWidgetItem*, QUuid> m_qtwi_uuid_hash;
	QHash <QTreeWidgetItem*, QStringList> m_qtwi_strl_hash;

	QTreeWidgetItem *m_qtwi_at_context_menu = nullptr,
					*m_pending_qtwi = nullptr;

	Element *m_showed_element = nullptr,
			*m_element_to_link = nullptr;

	QSet<QTreeWidgetItem*> m_full_masters;

	int m_pending_group_index = -1;

		/// The ID typed was changed and not looked up yet
	bool m_id_edited = false;
		/// The contact is to wait for the device of the ID m_waiting_id, or
		/// for none when it is empty
	bool m_wait = false;
	QString m_waiting_id;
		/// The devices the contact may be linked to, read when the ID is
		/// first changed: a large project has many
	QList<DeviceById::Device> m_devices;
		/// A question about the ID typed is open: the field losing the
		/// focus to it is not a second answer
	bool m_id_entering = false;

	QMenu *m_context_menu{nullptr};
	QAction *m_link_action{nullptr},
			*m_show_qtwi{nullptr},
			*m_show_element{nullptr},
			*m_save_header_state{nullptr};
};

#endif // LINKSINGLEELEMENTWIDGET_H
