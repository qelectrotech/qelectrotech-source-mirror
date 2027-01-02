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
#ifndef TERMINALSTRIPEDITOR_H
#define TERMINALSTRIPEDITOR_H

#include <QWidget>

#include "terminalstripmodel.h"
#include "../terminalstripdata.h"

#include <functional>

struct MaterialRecord;
class PhysicalTerminal;
class QPushButton;

namespace Ui {
	class TerminalStripEditor;
}

class QETProject;
class Cable;
class TerminalStrip;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QRegularExpression;

/**
 * @brief The TerminalStripEditor class
 * Main dialog used to edit terminal strip
 * of a project
 */
class TerminalStripEditor : public QWidget
{
		Q_OBJECT

	public:
		explicit TerminalStripEditor(QETProject *project, QWidget *parent = nullptr);
		~TerminalStripEditor() override;
        void setProject(QETProject *project);
		void setCurrentStrip(TerminalStrip *strip_);
		void reload();
		void apply();

	protected:
		bool eventFilter(QObject *watched, QEvent *event) override;

	private:
		void copySelectionToClipboard();
		void pasteFromClipboard();
		void clearSelectedTexts();
		void manageBridge(bool create);
        void clear();
		void setManufacturerFilter(const QString &manufacturer);
		void setKindCombo(TerminalStripData::Kind kind);
		void updateDeviceTypeRow();
		void spanMultiLevelTerminals();
		void selectionChanged();
		QSize setUpBridgeCellWidth();
		void watchCableChanges();
		void watchCable(Cable *cable);
		void reloadOnCableChange();
		void setUpFilterBar();
		void fillFilterColumns();
		QRegularExpression filterExpression() const;
		bool rowMatchesFilter(int row, const QRegularExpression &expression) const;
		void applyRowFilter();
		void selectFilteredRows();
		void dropHiddenRowsFromSelection();
		QList<QUuid> selectedTerminals() const;
		void selectTerminals(const QList<QUuid> &uuids);
		void showData(bool keep_typed);
		TerminalStripData editedData() const;
		bool hasPendingEdits() const;
		void followSettings();
		void followUndoStack();
		void updateHandButtons();
		bool isShown(const QSharedPointer<PhysicalTerminal> &terminal) const;
		void orderTerminals(
				const std::function<void (QVector<QSharedPointer<PhysicalTerminal>> &)> &order,
				const QList<QUuid> &moved);
		void moveSelected(bool up);
		void moveSelectedAfter();
		void choosePart();
		void givePart(const QVector<QSharedPointer<RealTerminal>> &terminals,
					  const MaterialRecord &part);
		TerminalStripModel::Column isSingleColumnSelected() const;
		QPair<TerminalStripModel::Column, QVector<modelRealTerminalData>> singleColumnData() const;

	private slots:
		void on_m_auto_ordering_pb_clicked();
		void on_m_set_bridges_pb_clicked();
		void on_m_group_terminals_pb_clicked();
		void on_m_ungroup_pb_clicked();
		void joinTerminals();
		void unjoinTerminals();
		void joinSameLabels();
		void on_m_level_sb_valueChanged(int arg1);
		void on_m_type_cb_activated(int index);
		void on_m_function_cb_activated(int index);
		void on_m_form_cb_activated(int index);
		void on_m_led_cb_activated(int index);
		void on_m_cable_apply_pb_clicked();
		void on_m_cable_sides_pb_clicked();
		void on_m_bridge_terminals_pb_clicked();
		void on_m_unbridge_terminals_pb_clicked();
		void on_m_edit_bridge_pb_clicked();
		void on_m_create_bridge_pb_clicked();
		void on_m_bridge_color_cb_activated(const QColor &col);
		void on_m_move_to_pb_clicked();
		void on_m_add_spare_pb_clicked();

	private:
		Ui::TerminalStripEditor *ui;
			///Join the selected terminals as one terminal block, and
			///undo it (issue #2136)
		QPushButton *m_join_pb = nullptr;
		QPushButton *m_unjoin_pb = nullptr;
		QPushButton *m_join_labels_pb = nullptr;
			///Move the selected terminals within the strip
			///(QetSettings::stripTerminalsMovedByHand())
		QPushButton *m_up_pb = nullptr;
		QPushButton *m_down_pb = nullptr;
		QPushButton *m_after_pb = nullptr;
		QMetaObject::Connection m_undo_connection;
		QMetaObject::Connection m_data_connection;
			///What the fields above the table were last filled with
		TerminalStripData m_shown_data;
			///Give the selected terminals one part number
			///(QetSettings::stripTerminalsGivenPart())
		QPushButton *m_part_pb = nullptr;
        QPointer<QETProject> m_project;
			//The project whose cables this editor follows, which is not
			//always m_project yet when watchCableChanges() runs again
		QPointer<QETProject> m_watched_project;
        QPointer<TerminalStrip> m_current_strip;
        TerminalStripModel *m_model {nullptr};

			//Filter bar above the table: find the terminals whose text
			//matches, show only them and select them in one go
		QLineEdit *m_filter_le {nullptr};
		QComboBox *m_filter_column_cb {nullptr};
		QComboBox *m_filter_target_cb {nullptr};
		QCheckBox *m_filter_hide_cb {nullptr};
		QLabel *m_filter_count_label {nullptr};
		bool m_dropping_hidden_rows {false};
};

#endif // TERMINALSTRIPEDITOR_H
