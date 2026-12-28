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
#ifndef ELEMENTINFOWIDGET_H
#define ELEMENTINFOWIDGET_H

#include <diagramcontext.h>
#include "abstractelementpropertieseditorwidget.h"

#include <QHash>
#include <QPair>
#include <QPointer>
#include <QSet>
#include <QWidget>

class Element;
class QUndoCommand;
class ElementInfoPartWidget;
class CustomElementInfoPartWidget;
class ChangeElementInformationCommand;
class QCheckBox;
class QLineEdit;
class QComboBox;
class QPushButton;
class QWidget;

namespace Ui {
	class ElementInfoWidget;
}

/**
	@brief The ElementInfoWidget class
	this class is a widget to edit an element informations.
*/
class ElementInfoWidget : public AbstractElementPropertiesEditorWidget
{
	Q_OBJECT

		//METHODS
	public:
		explicit ElementInfoWidget(Element *elmt, QWidget *parent = nullptr);
		explicit ElementInfoWidget(const QList<Element *> &elements, QWidget *parent = nullptr);
		~ElementInfoWidget() override;

		void setElement(Element *element) override;
		void setElements(const QList<Element *> &elements);
		bool isMultiEdit() const { return m_elements.size() > 1; }
		void applyMultiChanges(QHash<Element *, DiagramContext> &contexts,
							   QList<QPair<Element *, bool>> *freeze_changes = nullptr) const;
		void apply() override;
		void reset() override;
		QUndoCommand *associatedUndo () const override;
		QString title() const override {return tr("Information");}
		bool setLiveEdit(bool live_edit) override;
		void updateUi() override;
		DiagramContext currentInfo() const;
		static void populateSuggestions(Element *element,
										const QList<ElementInfoPartWidget *> &widgets);


	protected:
		bool event(QEvent *event) override;
		void enableLiveEdit() override;
		void disableLiveEdit() override;

	private:
		void buildInterface();
		ElementInfoPartWidget *infoPartWidgetForKey(const QString &key) const;
		void updateSuggestions();
		void setupSchemeRow();
		void setupFreezeRow();
		void setupLabelShownRow();
		void watchTerminalLabelling();
		Qt::CheckState labelShownState() const;
		void setupClampingPointsRow();
		void setupNumberRow();
		void refreshNumberRow();
		void updateNumberRow();
		void numberChosen();
		void updateFreezeRow();
		void refreshSchemeRow();
		void schemeChosen();
		void openSchemePage();
		QString chosenScheme() const;
		QString followedScheme() const;

	private slots:
		void firstActivated();
		void elementInfoChange();
		void terminalLabellingChanged();
		void addCustomProperty(const QString &key = QString(), const QString &value = QString());
		void removeCustomProperty(CustomElementInfoPartWidget *widget);

		//ATTRIBUTES
	private:
		Ui::ElementInfoWidget           *ui;
		QList <ElementInfoPartWidget *>  m_eipw_list;
		QList <CustomElementInfoPartWidget *> m_custom_eipw_list;
		QPushButton                     *m_add_custom_property_btn = nullptr;
		QCheckBox                       *m_potential_isolating_cb = nullptr;
		QCheckBox                        *m_exclude_from_bom_cb = nullptr;
		QCheckBox                        *m_outside_box_cb = nullptr;
		QComboBox                        *m_scheme_cb = nullptr;
		QCheckBox                        *m_freeze_cb = nullptr;
		QCheckBox                        *m_label_shown_cb = nullptr;
			/// What the box said when it was filled or last applied:
			/// only a box which says something else is a choice
		bool                              m_label_shown_filled = false;
			/// To the project of the edited elements
		QMetaObject::Connection           m_labelling_connection;
			///The clamping points of its terminal block a terminal's
			///pins are (issue #2136); a terminal only
		QLineEdit                        *m_clamping_points_le = nullptr;
		QWidget                          *m_number_row = nullptr;
		QComboBox                        *m_number_cb = nullptr;
		int                               m_number_current = -1;   ///< the number the element has, -1 if unknown
		int                               m_scheme_index = 0;
		QWidget                          *m_scheme_row = nullptr;
		bool m_first_activation;
		bool m_ui_builded = false;
		QList<QPointer<Element>> m_elements;
		QHash<QString, QString> m_multi_initial_values;
		QSet<QString> m_multi_mixed_keys;
		QSet<QString> m_multi_edited_keys;
		QHash<QCheckBox *, Qt::CheckState> m_multi_initial_checks;
		bool m_multi_updating = false;
};

#endif // ELEMENTINFOWIDGET_H
