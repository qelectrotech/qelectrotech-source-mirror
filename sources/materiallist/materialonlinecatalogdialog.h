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
#ifndef MATERIALONLINECATALOGDIALOG_H
#define MATERIALONLINECATALOGDIALOG_H

#include "materialonlinecatalog.h"

#include <QDialog>
#include <QSet>
#include <QString>

class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QTabWidget;
class QTableWidget;
class QTableWidgetItem;
class QToolButton;
class QWidget;

/**
	@brief Dialog for browsing, checking updates, and selectively downloading
	and importing manufacturer article catalogs — or searching and importing
	individual articles by article number, manufacturer reference, or GTIN —
	from a configurable online index.json source.
*/
class MaterialOnlineCatalogDialog : public QDialog
{
	Q_OBJECT

	public:
		explicit MaterialOnlineCatalogDialog(const QString &target_csv_path,
											 QWidget *parent = nullptr);
		~MaterialOnlineCatalogDialog() override;

		bool importedAny() const;

	private slots:
		void onRefreshClicked();
		void onApplyUrlClicked();
		void onResetUrlClicked();
		void onTabChanged(int index);

		// Manufacturers tab
		void onSearchTextChanged(const QString &text);
		void onSelectAllClicked();
		void onClearSelectionClicked();
		void onSelectUpdatesClicked();
		void onTableItemChanged(QTableWidgetItem *item);

		// Articles tab
		void onArticleFilterChanged();
		void onArticleSelectVisibleClicked();
		void onArticleClearSelectionClicked();
		void onArticleTableItemChanged(QTableWidgetItem *item);

		// Actions
		void onImportClicked();
		void onCancelClicked();

		// Catalog signals
		void onIndexFetched(bool ok, const QString &error);
		void onArticleCatalogFetched(bool ok, const QString &error);
		void onDownloadProgress(int completed, int total, const QString &status_text);
		void onManufacturerImported(const QString &manufacturer_id,
									const MaterialOnlineCatalog::UpsertResult &result);
		void onImportFinished(bool ok,
							  const MaterialOnlineCatalog::UpsertResult &total_result,
							  const QString &error);

	private:
		void buildUi();
		void updateHeaderLabels();
		void rebuildTable();
		void applySearchFilter();
		void updateRowStatus(int row, const MaterialOnlineCatalog::ManufacturerEntry &entry);
		void populateArticleFilters();
		void rebuildArticleTable();
		void updateButtons();
		QStringList checkedManufacturerIds() const;
		static QString formatLocalDateTime(const QDateTime &utc_dt);

		QString m_target_csv_path;
		MaterialOnlineCatalog *m_catalog = nullptr;
		bool m_imported_any = false;
		bool m_updating_table = false;
		bool m_updating_article_table = false;
		QSet<QString> m_checked_ids;
		QSet<int> m_checked_article_indices;

		QLabel *m_remote_status_label = nullptr;
		QLabel *m_last_checked_label = nullptr;
		QPushButton *m_refresh_btn = nullptr;
		QToolButton *m_settings_btn = nullptr;

		QWidget *m_settings_panel = nullptr;
		QLineEdit *m_url_edit = nullptr;
		QPushButton *m_apply_url_btn = nullptr;
		QPushButton *m_reset_url_btn = nullptr;

		QTabWidget *m_tabs = nullptr;

		// Tab 0: Manufacturers
		QLineEdit *m_search_edit = nullptr;
		QPushButton *m_select_all_btn = nullptr;
		QPushButton *m_clear_selection_btn = nullptr;
		QPushButton *m_select_updates_btn = nullptr;
		QTableWidget *m_table = nullptr;

		// Tab 1: Individual Articles
		QLineEdit *m_article_search_edit = nullptr;
		QComboBox *m_article_mfr_combo = nullptr;
		QComboBox *m_article_category_combo = nullptr;
		QPushButton *m_article_select_visible_btn = nullptr;
		QPushButton *m_article_clear_selection_btn = nullptr;
		QLabel *m_article_info_label = nullptr;
		QTableWidget *m_article_table = nullptr;

		QProgressBar *m_progress_bar = nullptr;
		QLabel *m_status_label = nullptr;

		QPushButton *m_import_btn = nullptr;
		QPushButton *m_cancel_btn = nullptr;
		QPushButton *m_close_btn = nullptr;
};

#endif // MATERIALONLINECATALOGDIALOG_H
