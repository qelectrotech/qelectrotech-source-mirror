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
#include "materialonlinecatalogdialog.h"

#include "../qeticons.h"
#include "../qetmessagebox.h"

#include <QColor>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr int TabManufacturers = 0;
constexpr int TabArticles = 1;

constexpr int ColSelect = 0;
constexpr int ColName = 1;
constexpr int ColItems = 2;
constexpr int ColRemoteUpdated = 3;
constexpr int ColLocalStatus = 4;
constexpr int ColumnCount = 5;

constexpr int ArtColSelect = 0;
constexpr int ArtColCategory = 1;
constexpr int ArtColManufacturer = 2;
constexpr int ArtColArticleNumber = 3;
constexpr int ArtColOrderNumber = 4;
constexpr int ArtColGtin = 5;
constexpr int ArtColDescription = 6;
constexpr int ArtColumnCount = 7;

constexpr int ManufacturerIdRole = Qt::UserRole;
constexpr int ArticleIndexRole = Qt::UserRole;
constexpr int SortValueRole = Qt::UserRole + 1;

constexpr int MaxUnfilteredArticleRows = 500;

QString recordGtin(const MaterialRecord &rec)
{
	QString g = rec.value(QStringLiteral("GTIN")).trimmed();
	if (g.isEmpty()) g = rec.value(QStringLiteral("gtin")).trimmed();
	if (g.isEmpty()) g = rec.value(QStringLiteral("EAN")).trimmed();
	if (g.isEmpty()) g = rec.value(QStringLiteral("ean")).trimmed();
	return g;
}

class SortableTableItem : public QTableWidgetItem
{
	public:
		using QTableWidgetItem::QTableWidgetItem;

		bool operator<(const QTableWidgetItem &other) const override
		{
			const QVariant lhs = data(SortValueRole);
			const QVariant rhs = other.data(SortValueRole);
			if (lhs.isValid() && rhs.isValid())
			{
				if (lhs.typeId() == QMetaType::Int && rhs.typeId() == QMetaType::Int) {
					return lhs.toInt() < rhs.toInt();
				}
				if (lhs.typeId() == QMetaType::LongLong && rhs.typeId() == QMetaType::LongLong) {
					return lhs.toLongLong() < rhs.toLongLong();
				}
			}
			return QTableWidgetItem::operator<(other);
		}
};

} // namespace

MaterialOnlineCatalogDialog::MaterialOnlineCatalogDialog(const QString &target_csv_path,
														 QWidget *parent) :
	QDialog(parent),
	m_target_csv_path(target_csv_path),
	m_catalog(new MaterialOnlineCatalog(this))
{
	setWindowTitle(tr("Online Material Catalog"));
	setWindowIcon(QET::Icons::OnlineCatalog);
	resize(940, 620);

	buildUi();

	connect(m_catalog, &MaterialOnlineCatalog::indexFetched,
			this, &MaterialOnlineCatalogDialog::onIndexFetched);
	connect(m_catalog, &MaterialOnlineCatalog::articleCatalogFetched,
			this, &MaterialOnlineCatalogDialog::onArticleCatalogFetched);
	connect(m_catalog, &MaterialOnlineCatalog::downloadProgressChanged,
			this, &MaterialOnlineCatalogDialog::onDownloadProgress);
	connect(m_catalog, &MaterialOnlineCatalog::manufacturerImported,
			this, &MaterialOnlineCatalogDialog::onManufacturerImported);
	connect(m_catalog, &MaterialOnlineCatalog::importFinished,
			this, &MaterialOnlineCatalogDialog::onImportFinished);

	m_catalog->loadCache();
	updateHeaderLabels();
	rebuildTable();
	populateArticleFilters();
	rebuildArticleTable();
	updateButtons();

	// Refresh catalog index on open; cached data remains usable if offline.
	onRefreshClicked();
}

MaterialOnlineCatalogDialog::~MaterialOnlineCatalogDialog()
{
	m_catalog->cancel();
}

bool MaterialOnlineCatalogDialog::importedAny() const
{
	return m_imported_any;
}

void MaterialOnlineCatalogDialog::buildUi()
{
	auto *root = new QVBoxLayout(this);

	// Header row: remote DB status + last checked + refresh + settings gear
	auto *header_layout = new QHBoxLayout();
	auto *header_info_layout = new QVBoxLayout();
	header_info_layout->setSpacing(2);

	m_remote_status_label = new QLabel(this);
	QFont bold_font = m_remote_status_label->font();
	bold_font.setBold(true);
	m_remote_status_label->setFont(bold_font);

	m_last_checked_label = new QLabel(this);

	header_info_layout->addWidget(m_remote_status_label);
	header_info_layout->addWidget(m_last_checked_label);

	m_refresh_btn = new QPushButton(QET::Icons::ViewRefresh, tr("Check / Refresh"), this);
	connect(m_refresh_btn, &QPushButton::clicked,
			this, &MaterialOnlineCatalogDialog::onRefreshClicked);

	m_settings_btn = new QToolButton(this);
	m_settings_btn->setObjectName(QStringLiteral("m_settings_btn"));
	m_settings_btn->setIcon(QET::Icons::Configure);
	m_settings_btn->setCheckable(true);
	m_settings_btn->setToolTip(tr("Configure data source URL (index.json)"));

	header_layout->addLayout(header_info_layout, 1);
	header_layout->addWidget(m_refresh_btn);
	header_layout->addWidget(m_settings_btn);
	root->addLayout(header_layout);

	// Collapsible data-source settings panel
	m_settings_panel = new QFrame(this);
	m_settings_panel->setObjectName(QStringLiteral("m_settings_panel"));
	auto *settings_frame = qobject_cast<QFrame *>(m_settings_panel);
	settings_frame->setFrameShape(QFrame::StyledPanel);
	auto *settings_layout = new QHBoxLayout(m_settings_panel);
	settings_layout->setContentsMargins(8, 6, 8, 6);

	auto *url_label = new QLabel(tr("Data source URL (index.json):"), m_settings_panel);
	m_url_edit = new QLineEdit(m_catalog->sourceUrl(), m_settings_panel);
	m_url_edit->setObjectName(QStringLiteral("m_url_edit"));
	m_url_edit->setClearButtonEnabled(true);
	m_apply_url_btn = new QPushButton(tr("Apply"), m_settings_panel);
	m_apply_url_btn->setObjectName(QStringLiteral("m_apply_url_btn"));
	m_reset_url_btn = new QPushButton(tr("Reset to default"), m_settings_panel);
	m_reset_url_btn->setObjectName(QStringLiteral("m_reset_url_btn"));

	settings_layout->addWidget(url_label);
	settings_layout->addWidget(m_url_edit, 1);
	settings_layout->addWidget(m_apply_url_btn);
	settings_layout->addWidget(m_reset_url_btn);

	m_settings_panel->setVisible(false);
	root->addWidget(m_settings_panel);

	connect(m_settings_btn, &QToolButton::toggled,
			m_settings_panel, &QWidget::setVisible);
	connect(m_apply_url_btn, &QPushButton::clicked,
			this, &MaterialOnlineCatalogDialog::onApplyUrlClicked);
	connect(m_url_edit, &QLineEdit::returnPressed,
			this, &MaterialOnlineCatalogDialog::onApplyUrlClicked);
	connect(m_reset_url_btn, &QPushButton::clicked,
			this, &MaterialOnlineCatalogDialog::onResetUrlClicked);

	// Tabs: Manufacturers (bulk) & Articles (individual search by article no. / GTIN)
	m_tabs = new QTabWidget(this);

	// --- Tab 0: Manufacturers ---
	auto *mfr_tab = new QWidget(m_tabs);
	auto *mfr_layout = new QVBoxLayout(mfr_tab);

	auto *filter_layout = new QHBoxLayout();
	m_search_edit = new QLineEdit(mfr_tab);
	m_search_edit->setPlaceholderText(tr("Filter manufacturers..."));
	m_search_edit->setClearButtonEnabled(true);
	connect(m_search_edit, &QLineEdit::textChanged,
			this, &MaterialOnlineCatalogDialog::onSearchTextChanged);

	m_select_all_btn = new QPushButton(tr("Select all"), mfr_tab);
	m_clear_selection_btn = new QPushButton(tr("Clear selection"), mfr_tab);
	m_select_updates_btn = new QPushButton(tr("Select updates"), mfr_tab);

	connect(m_select_all_btn, &QPushButton::clicked,
			this, &MaterialOnlineCatalogDialog::onSelectAllClicked);
	connect(m_clear_selection_btn, &QPushButton::clicked,
			this, &MaterialOnlineCatalogDialog::onClearSelectionClicked);
	connect(m_select_updates_btn, &QPushButton::clicked,
			this, &MaterialOnlineCatalogDialog::onSelectUpdatesClicked);

	filter_layout->addWidget(m_search_edit, 1);
	filter_layout->addWidget(m_select_all_btn);
	filter_layout->addWidget(m_clear_selection_btn);
	filter_layout->addWidget(m_select_updates_btn);
	mfr_layout->addLayout(filter_layout);

	m_table = new QTableWidget(0, ColumnCount, mfr_tab);
	m_table->setHorizontalHeaderLabels({
		QString(),
		tr("Manufacturer"),
		tr("Articles"),
		tr("Remote status"),
		tr("Local status")
	});
	m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_table->setSelectionMode(QAbstractItemView::SingleSelection);
	m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	m_table->setAlternatingRowColors(true);
	m_table->setSortingEnabled(true);
	m_table->verticalHeader()->setVisible(false);

	QHeaderView *hdr = m_table->horizontalHeader();
	hdr->setSectionResizeMode(ColSelect, QHeaderView::ResizeToContents);
	hdr->setSectionResizeMode(ColName, QHeaderView::Stretch);
	hdr->setSectionResizeMode(ColItems, QHeaderView::ResizeToContents);
	hdr->setSectionResizeMode(ColRemoteUpdated, QHeaderView::ResizeToContents);
	hdr->setSectionResizeMode(ColLocalStatus, QHeaderView::ResizeToContents);

	connect(m_table, &QTableWidget::itemChanged,
			this, &MaterialOnlineCatalogDialog::onTableItemChanged);
	mfr_layout->addWidget(m_table, 1);

	m_tabs->addTab(mfr_tab, tr("Manufacturers"));

	// --- Tab 1: Articles (Search by Article No. / Order No. / GTIN) ---
	auto *art_tab = new QWidget(m_tabs);
	auto *art_layout = new QVBoxLayout(art_tab);

	auto *art_filter_layout = new QHBoxLayout();
	m_article_search_edit = new QLineEdit(art_tab);
	m_article_search_edit->setObjectName(QStringLiteral("m_article_search_edit"));
	m_article_search_edit->setPlaceholderText(
		tr("Search by article no., order no., GTIN, manufacturer, category, or description..."));
	m_article_search_edit->setClearButtonEnabled(true);
	connect(m_article_search_edit, &QLineEdit::textChanged,
			this, &MaterialOnlineCatalogDialog::onArticleFilterChanged);

	m_article_mfr_combo = new QComboBox(art_tab);
	m_article_mfr_combo->setMinimumWidth(145);
	m_article_mfr_combo->addItem(tr("All manufacturers"), QString());
	connect(m_article_mfr_combo, qOverload<int>(&QComboBox::currentIndexChanged),
			this, &MaterialOnlineCatalogDialog::onArticleFilterChanged);

	m_article_category_combo = new QComboBox(art_tab);
	m_article_category_combo->setMinimumWidth(160);
	m_article_category_combo->addItem(tr("All categories"), QString());
	connect(m_article_category_combo, qOverload<int>(&QComboBox::currentIndexChanged),
			this, &MaterialOnlineCatalogDialog::onArticleFilterChanged);

	m_article_select_visible_btn = new QPushButton(tr("Select visible"), art_tab);
	m_article_clear_selection_btn = new QPushButton(tr("Clear selection"), art_tab);
	connect(m_article_select_visible_btn, &QPushButton::clicked,
			this, &MaterialOnlineCatalogDialog::onArticleSelectVisibleClicked);
	connect(m_article_clear_selection_btn, &QPushButton::clicked,
			this, &MaterialOnlineCatalogDialog::onArticleClearSelectionClicked);

	art_filter_layout->addWidget(m_article_search_edit, 1);
	art_filter_layout->addWidget(m_article_mfr_combo);
	art_filter_layout->addWidget(m_article_category_combo);
	art_filter_layout->addWidget(m_article_select_visible_btn);
	art_filter_layout->addWidget(m_article_clear_selection_btn);
	art_layout->addLayout(art_filter_layout);

	m_article_info_label = new QLabel(art_tab);
	art_layout->addWidget(m_article_info_label);

	m_article_table = new QTableWidget(0, ArtColumnCount, art_tab);
	m_article_table->setObjectName(QStringLiteral("m_article_table"));
	m_article_table->setHorizontalHeaderLabels({
		QString(),
		tr("Category"),
		tr("Manufacturer"),
		tr("Article number"),
		tr("Order number"),
		tr("GTIN / EAN"),
		tr("Description")
	});
	m_article_table->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_article_table->setSelectionMode(QAbstractItemView::SingleSelection);
	m_article_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	m_article_table->setAlternatingRowColors(true);
	m_article_table->setSortingEnabled(true);
	m_article_table->verticalHeader()->setVisible(false);

	QHeaderView *art_hdr = m_article_table->horizontalHeader();
	art_hdr->setSectionResizeMode(ArtColSelect, QHeaderView::ResizeToContents);
	art_hdr->setSectionResizeMode(ArtColCategory, QHeaderView::ResizeToContents);
	art_hdr->setSectionResizeMode(ArtColManufacturer, QHeaderView::ResizeToContents);
	art_hdr->setSectionResizeMode(ArtColArticleNumber, QHeaderView::ResizeToContents);
	art_hdr->setSectionResizeMode(ArtColOrderNumber, QHeaderView::ResizeToContents);
	art_hdr->setSectionResizeMode(ArtColGtin, QHeaderView::ResizeToContents);
	art_hdr->setSectionResizeMode(ArtColDescription, QHeaderView::Stretch);

	connect(m_article_table, &QTableWidget::itemChanged,
			this, &MaterialOnlineCatalogDialog::onArticleTableItemChanged);
	art_layout->addWidget(m_article_table, 1);

	m_tabs->addTab(art_tab, tr("Articles (Article no. / GTIN)"));
	connect(m_tabs, &QTabWidget::currentChanged,
			this, &MaterialOnlineCatalogDialog::onTabChanged);
	root->addWidget(m_tabs, 1);

	// Progress & status area
	m_progress_bar = new QProgressBar(this);
	m_progress_bar->setRange(0, 100);
	m_progress_bar->setValue(0);
	m_progress_bar->setVisible(false);
	root->addWidget(m_progress_bar);

	m_status_label = new QLabel(this);
	m_status_label->setObjectName(QStringLiteral("m_status_label"));
	m_status_label->setWordWrap(true);
	root->addWidget(m_status_label);

	auto *disclaimer_label = new QLabel(
		tr("Notice: Community-maintained database — not affiliated with, endorsed by, or officially provided by "
		   "the listed manufacturers. All trademarks and product names belong to their respective owners. "
		   "Verify technical data against official manufacturer datasheets before use."),
		this);
	disclaimer_label->setWordWrap(true);
	QFont disclaimer_font = disclaimer_label->font();
	disclaimer_font.setPointSizeF(qMax(7.5, disclaimer_font.pointSizeF() - 1.0));
	disclaimer_label->setFont(disclaimer_font);
	QPalette disclaimer_pal = disclaimer_label->palette();
	disclaimer_pal.setColor(QPalette::WindowText,
							disclaimer_pal.color(QPalette::PlaceholderText));
	disclaimer_label->setPalette(disclaimer_pal);
	root->addWidget(disclaimer_label);

	// Bottom action bar
	auto *bottom_layout = new QHBoxLayout();
	m_import_btn = new QPushButton(
		QET::Icons::QETDownload,
		tr("Download && import selected manufacturers"),
		this);
	m_import_btn->setObjectName(QStringLiteral("m_import_btn"));
	m_import_btn->setDefault(true);
	connect(m_import_btn, &QPushButton::clicked,
			this, &MaterialOnlineCatalogDialog::onImportClicked);

	m_cancel_btn = new QPushButton(tr("Cancel"), this);
	m_cancel_btn->setObjectName(QStringLiteral("m_cancel_btn"));
	m_cancel_btn->setVisible(false);
	connect(m_cancel_btn, &QPushButton::clicked,
			this, &MaterialOnlineCatalogDialog::onCancelClicked);

	m_close_btn = new QPushButton(tr("Close"), this);
	m_close_btn->setObjectName(QStringLiteral("m_close_btn"));
	connect(m_close_btn, &QPushButton::clicked,
			this, &QDialog::accept);

	bottom_layout->addWidget(m_import_btn);
	bottom_layout->addWidget(m_cancel_btn);
	bottom_layout->addStretch(1);
	bottom_layout->addWidget(m_close_btn);
	root->addLayout(bottom_layout);
}

QString MaterialOnlineCatalogDialog::formatLocalDateTime(const QDateTime &utc_dt)
{
	if (!utc_dt.isValid()) {
		return QStringLiteral("—");
	}
	return utc_dt.toLocalTime().toString(QStringLiteral("dd.MM.yyyy, HH:mm"));
}

void MaterialOnlineCatalogDialog::updateHeaderLabels()
{
	const auto &state = m_catalog->state();
	if (state.index.database_updated.isValid())
	{
		const QString ts = formatLocalDateTime(state.index.database_updated);
		if (!state.index.commit.isEmpty()) {
			m_remote_status_label->setText(
				tr("GitHub status: %1 (Commit: %2)").arg(ts, state.index.commit));
		} else {
			m_remote_status_label->setText(
				tr("Catalog status: %1").arg(ts));
		}
	}
	else
	{
		m_remote_status_label->setText(tr("Catalog status: not loaded yet"));
	}

	if (state.last_checked.isValid()) {
		m_last_checked_label->setText(
			tr("Last checked: %1").arg(formatLocalDateTime(state.last_checked)));
	} else {
		m_last_checked_label->setText(tr("Last checked: never"));
	}
}

void MaterialOnlineCatalogDialog::rebuildTable()
{
	m_updating_table = true;
	const QSignalBlocker blocker(m_table);
	m_table->setSortingEnabled(false);
	m_table->setRowCount(0);

	const auto &entries = m_catalog->state().index.manufacturers;
	m_table->setRowCount(entries.size());

	for (int row = 0; row < entries.size(); ++row)
	{
		const auto &entry = entries.at(row);

		auto *check_item = new QTableWidgetItem();
		check_item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
		check_item->setCheckState(m_checked_ids.contains(entry.id) ? Qt::Checked : Qt::Unchecked);
		check_item->setData(ManufacturerIdRole, entry.id);
		m_table->setItem(row, ColSelect, check_item);

		auto *name_item = new QTableWidgetItem(entry.name);
		name_item->setData(ManufacturerIdRole, entry.id);
		m_table->setItem(row, ColName, name_item);

		auto *items_item = new SortableTableItem(QString::number(entry.items));
		items_item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
		items_item->setData(SortValueRole, entry.items);
		m_table->setItem(row, ColItems, items_item);

		auto *updated_item = new SortableTableItem(formatLocalDateTime(entry.updated));
		updated_item->setData(SortValueRole,
							  entry.updated.isValid() ? entry.updated.toSecsSinceEpoch() : 0LL);
		m_table->setItem(row, ColRemoteUpdated, updated_item);

		auto *status_item = new SortableTableItem();
		m_table->setItem(row, ColLocalStatus, status_item);
		updateRowStatus(row, entry);
	}

	m_table->setSortingEnabled(true);
	m_table->sortByColumn(ColName, Qt::AscendingOrder);
	m_updating_table = false;

	applySearchFilter();
	updateButtons();
}

void MaterialOnlineCatalogDialog::updateRowStatus(
	int row,
	const MaterialOnlineCatalog::ManufacturerEntry &entry)
{
	QTableWidgetItem *status_item = m_table->item(row, ColLocalStatus);
	if (!status_item) {
		return;
	}

	const auto status = m_catalog->manufacturerStatus(entry);
	switch (status)
	{
		case MaterialOnlineCatalog::LocalStatus::NotInstalled:
			status_item->setText(tr("Not installed"));
			status_item->setData(SortValueRole, 0);
			status_item->setForeground(QBrush());
			break;
		case MaterialOnlineCatalog::LocalStatus::UpToDate:
			status_item->setText(tr("Up to date"));
			status_item->setData(SortValueRole, 1);
			status_item->setForeground(QColor(0x1b, 0x7a, 0x36));
			break;
		case MaterialOnlineCatalog::LocalStatus::UpdateAvailable:
			status_item->setText(tr("Update available"));
			status_item->setData(SortValueRole, 2);
			status_item->setForeground(QColor(0xb8, 0x5c, 0x00));
			break;
	}
}

void MaterialOnlineCatalogDialog::applySearchFilter()
{
	const QString needle = m_search_edit->text().trimmed();
	for (int row = 0; row < m_table->rowCount(); ++row)
	{
		const QTableWidgetItem *name_item = m_table->item(row, ColName);
		const bool match = needle.isEmpty()
			|| (name_item && name_item->text().contains(needle, Qt::CaseInsensitive));
		m_table->setRowHidden(row, !match);
	}
}

void MaterialOnlineCatalogDialog::populateArticleFilters()
{
	const QString prev_mfr = m_article_mfr_combo->currentData().toString();
	const QString prev_cat = m_article_category_combo->currentData().toString();
	const QSignalBlocker mfr_blocker(m_article_mfr_combo);
	const QSignalBlocker cat_blocker(m_article_category_combo);

	m_article_mfr_combo->clear();
	m_article_mfr_combo->addItem(tr("All manufacturers"), QString());
	m_article_category_combo->clear();
	m_article_category_combo->addItem(tr("All categories"), QString());

	QStringList mfrs;
	QStringList cats;
	const auto &records = m_catalog->articleCatalog().records;
	for (const MaterialRecord &rec : records)
	{
		const QString m = rec.value(QStringLiteral("manufacturer")).trimmed();
		if (!m.isEmpty() && !mfrs.contains(m, Qt::CaseInsensitive)) {
			mfrs.append(m);
		}
		const QString c = rec.value(QStringLiteral("category")).trimmed();
		if (!c.isEmpty() && !cats.contains(c, Qt::CaseInsensitive)) {
			cats.append(c);
		}
	}
	auto ci_less = [](const QString &a, const QString &b) {
		return QString::compare(a, b, Qt::CaseInsensitive) < 0;
	};
	std::sort(mfrs.begin(), mfrs.end(), ci_less);
	std::sort(cats.begin(), cats.end(), ci_less);

	for (const QString &m : std::as_const(mfrs)) {
		m_article_mfr_combo->addItem(m, m);
	}
	for (const QString &c : std::as_const(cats)) {
		m_article_category_combo->addItem(c, c);
	}

	const int mfr_idx = prev_mfr.isEmpty() ? 0 : m_article_mfr_combo->findData(prev_mfr);
	m_article_mfr_combo->setCurrentIndex(mfr_idx >= 0 ? mfr_idx : 0);
	const int cat_idx = prev_cat.isEmpty() ? 0 : m_article_category_combo->findData(prev_cat);
	m_article_category_combo->setCurrentIndex(cat_idx >= 0 ? cat_idx : 0);
}

void MaterialOnlineCatalogDialog::rebuildArticleTable()
{
	m_updating_article_table = true;
	const QSignalBlocker blocker(m_article_table);
	m_article_table->setSortingEnabled(false);
	m_article_table->setRowCount(0);

	const auto &records = m_catalog->articleCatalog().records;
	if (records.isEmpty())
	{
		m_article_info_label->setText(
			tr("No article catalog loaded yet. Click Check / Refresh or switch to this tab while online."));
		m_article_table->setSortingEnabled(true);
		m_updating_article_table = false;
		updateButtons();
		return;
	}

	const QString query = m_article_search_edit->text().trimmed();
	const QStringList tokens = query.split(QLatin1Char(' '), Qt::SkipEmptyParts);
	const QString mfr_filter = m_article_mfr_combo->currentData().toString();
	const QString cat_filter = m_article_category_combo->currentData().toString();

	QList<int> matched_indices;
	matched_indices.reserve(records.size());
	for (int i = 0; i < records.size(); ++i)
	{
		const MaterialRecord &rec = records.at(i);
		if (!mfr_filter.isEmpty()
			&& rec.value(QStringLiteral("manufacturer")).trimmed()
				   .compare(mfr_filter, Qt::CaseInsensitive) != 0)
		{
			continue;
		}
		if (!cat_filter.isEmpty()
			&& rec.value(QStringLiteral("category")).trimmed()
				   .compare(cat_filter, Qt::CaseInsensitive) != 0)
		{
			continue;
		}

		bool ok = true;
		if (!tokens.isEmpty())
		{
			const QString mfr = rec.value(QStringLiteral("manufacturer"));
			const QString cat = rec.value(QStringLiteral("category"));
			const QString des = rec.value(QStringLiteral("designation"));
			const QString ref = rec.value(QStringLiteral("manufacturer_reference"));
			const QString gtin = recordGtin(rec);
			const QString desc = rec.value(QStringLiteral("description"));
			const QString model = rec.value(QStringLiteral("model"));

			for (const QString &tok : tokens)
			{
				if (!des.contains(tok, Qt::CaseInsensitive)
					&& !ref.contains(tok, Qt::CaseInsensitive)
					&& !gtin.contains(tok, Qt::CaseInsensitive)
					&& !mfr.contains(tok, Qt::CaseInsensitive)
					&& !cat.contains(tok, Qt::CaseInsensitive)
					&& !desc.contains(tok, Qt::CaseInsensitive)
					&& !model.contains(tok, Qt::CaseInsensitive))
				{
					ok = false;
					break;
				}
			}
		}
		if (ok) {
			matched_indices.append(i);
		}
	}

	const bool truncated = tokens.isEmpty() && mfr_filter.isEmpty() && cat_filter.isEmpty()
		&& matched_indices.size() > MaxUnfilteredArticleRows;
	const int display_count = truncated ? MaxUnfilteredArticleRows : matched_indices.size();

	m_article_table->setRowCount(display_count);
	for (int row = 0; row < display_count; ++row)
	{
		const int src_idx = matched_indices.at(row);
		const MaterialRecord &rec = records.at(src_idx);

		auto *check_item = new QTableWidgetItem();
		check_item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
		check_item->setCheckState(
			m_checked_article_indices.contains(src_idx) ? Qt::Checked : Qt::Unchecked);
		check_item->setData(ArticleIndexRole, src_idx);
		m_article_table->setItem(row, ArtColSelect, check_item);

		auto set_text_cell = [&](int col, const QString &text, const QString &tooltip = QString()) {
			auto *cell = new QTableWidgetItem(text);
			const QString tip = tooltip.isEmpty() ? text : tooltip;
			if (!tip.isEmpty()) {
				cell->setToolTip(tip);
			}
			m_article_table->setItem(row, col, cell);
		};

		const QString desc_text = rec.value(QStringLiteral("description"));
		QString desc_tip = desc_text;
		const QString comment = rec.value(QStringLiteral("comment")).trimmed();
		const QString notes = rec.value(QStringLiteral("notes")).trimmed();
		if (!comment.isEmpty()) {
			desc_tip += QStringLiteral("\n%1").arg(comment);
		}
		if (!notes.isEmpty()) {
			desc_tip += QStringLiteral("\n%1").arg(notes);
		}

		set_text_cell(ArtColCategory, rec.value(QStringLiteral("category")));
		set_text_cell(ArtColManufacturer, rec.value(QStringLiteral("manufacturer")));
		set_text_cell(ArtColArticleNumber, rec.value(QStringLiteral("designation")));
		set_text_cell(ArtColOrderNumber, rec.value(QStringLiteral("manufacturer_reference")));
		set_text_cell(ArtColGtin, recordGtin(rec));
		set_text_cell(ArtColDescription, desc_text, desc_tip);
	}

	if (truncated)
	{
		m_article_info_label->setText(
			tr("Showing first %1 of %2 articles — filter by manufacturer, category, article number, or GTIN. Selected: %3")
				.arg(display_count)
				.arg(records.size())
				.arg(m_checked_article_indices.size()));
	}
	else
	{
		m_article_info_label->setText(
			tr("Matches: %1 / %2 articles. Selected: %3")
				.arg(matched_indices.size())
				.arg(records.size())
				.arg(m_checked_article_indices.size()));
	}

	m_article_table->setSortingEnabled(true);
	m_updating_article_table = false;
	updateButtons();
}

QStringList MaterialOnlineCatalogDialog::checkedManufacturerIds() const
{
	QStringList ids;
	for (int row = 0; row < m_table->rowCount(); ++row)
	{
		const QTableWidgetItem *check_item = m_table->item(row, ColSelect);
		if (check_item && check_item->checkState() == Qt::Checked)
		{
			const QString id = check_item->data(ManufacturerIdRole).toString();
			if (!id.isEmpty()) {
				ids.append(id);
			}
		}
	}
	return ids;
}

void MaterialOnlineCatalogDialog::updateButtons()
{
	const bool busy = m_catalog->isBusy();
	const int row_count = m_table->rowCount();
	const QStringList selected_mfrs = checkedManufacturerIds();
	const int selected_articles = m_checked_article_indices.size();
	const bool on_articles_tab = (m_tabs && m_tabs->currentIndex() == TabArticles);

	bool has_updates = false;
	for (const auto &entry : m_catalog->state().index.manufacturers)
	{
		if (m_catalog->manufacturerStatus(entry) == MaterialOnlineCatalog::LocalStatus::UpdateAvailable)
		{
			has_updates = true;
			break;
		}
	}

	m_refresh_btn->setEnabled(!busy);
	m_settings_btn->setEnabled(!busy);
	m_url_edit->setEnabled(!busy);
	m_apply_url_btn->setEnabled(!busy);
	m_reset_url_btn->setEnabled(!busy);
	m_tabs->setEnabled(!busy);

	m_table->setEnabled(!busy);
	m_select_all_btn->setEnabled(!busy && row_count > 0);
	m_clear_selection_btn->setEnabled(!busy && !selected_mfrs.isEmpty());
	m_select_updates_btn->setEnabled(!busy && has_updates);

	m_article_table->setEnabled(!busy);
	m_article_select_visible_btn->setEnabled(!busy && m_article_table->rowCount() > 0);
	m_article_clear_selection_btn->setEnabled(!busy && selected_articles > 0);

	if (on_articles_tab)
	{
		m_import_btn->setText(
			selected_articles > 0
				? tr("Import selected articles (%1)").arg(selected_articles)
				: tr("Import selected articles"));
		m_import_btn->setEnabled(!busy && selected_articles > 0);
	}
	else
	{
		m_import_btn->setText(
			selected_mfrs.isEmpty()
				? tr("Download && import selected manufacturers")
				: tr("Download && import selected manufacturers (%1)").arg(selected_mfrs.size()));
		m_import_btn->setEnabled(!busy && !selected_mfrs.isEmpty());
	}

	m_cancel_btn->setVisible(busy);
	m_close_btn->setEnabled(!busy);
}

void MaterialOnlineCatalogDialog::onRefreshClicked()
{
	if (m_catalog->isBusy()) {
		return;
	}
	m_progress_bar->setRange(0, 0);
	m_progress_bar->setVisible(true);
	m_status_label->setText(tr("Checking catalog index..."));
	m_catalog->fetchIndex();
	updateButtons();
}

void MaterialOnlineCatalogDialog::onApplyUrlClicked()
{
	const QString new_url = m_url_edit->text().trimmed();
	if (new_url.isEmpty())
	{
		onResetUrlClicked();
		return;
	}
	MaterialOnlineCatalog::setConfiguredIndexUrl(new_url);
	m_checked_ids.clear();
	m_checked_article_indices.clear();
	m_catalog->setSourceUrl(new_url);
	updateHeaderLabels();
	rebuildTable();
	populateArticleFilters();
	rebuildArticleTable();
	onRefreshClicked();
}

void MaterialOnlineCatalogDialog::onResetUrlClicked()
{
	MaterialOnlineCatalog::resetConfiguredIndexUrl();
	const QString def = MaterialOnlineCatalog::defaultIndexUrl();
	m_url_edit->setText(def);
	m_checked_ids.clear();
	m_checked_article_indices.clear();
	m_catalog->setSourceUrl(def);
	updateHeaderLabels();
	rebuildTable();
	populateArticleFilters();
	rebuildArticleTable();
	onRefreshClicked();
}

void MaterialOnlineCatalogDialog::onTabChanged(int index)
{
	updateButtons();
	if (index == TabArticles && !m_catalog->isBusy() && !m_catalog->isArticleCatalogCurrent())
	{
		m_progress_bar->setRange(0, 0);
		m_progress_bar->setVisible(true);
		m_status_label->setText(tr("Loading article catalog for search..."));
		m_catalog->fetchArticleCatalog();
		updateButtons();
	}
}

void MaterialOnlineCatalogDialog::onSearchTextChanged(const QString &)
{
	applySearchFilter();
}

void MaterialOnlineCatalogDialog::onSelectAllClicked()
{
	m_updating_table = true;
	const QSignalBlocker blocker(m_table);
	for (int row = 0; row < m_table->rowCount(); ++row)
	{
		if (m_table->isRowHidden(row)) {
			continue;
		}
		if (QTableWidgetItem *item = m_table->item(row, ColSelect))
		{
			item->setCheckState(Qt::Checked);
			m_checked_ids.insert(item->data(ManufacturerIdRole).toString());
		}
	}
	m_updating_table = false;
	updateButtons();
}

void MaterialOnlineCatalogDialog::onClearSelectionClicked()
{
	m_updating_table = true;
	const QSignalBlocker blocker(m_table);
	for (int row = 0; row < m_table->rowCount(); ++row)
	{
		if (m_table->isRowHidden(row)) {
			continue;
		}
		if (QTableWidgetItem *item = m_table->item(row, ColSelect))
		{
			item->setCheckState(Qt::Unchecked);
			m_checked_ids.remove(item->data(ManufacturerIdRole).toString());
		}
	}
	m_updating_table = false;
	updateButtons();
}

void MaterialOnlineCatalogDialog::onSelectUpdatesClicked()
{
	m_updating_table = true;
	const QSignalBlocker blocker(m_table);
	const auto &entries = m_catalog->state().index.manufacturers;
	QSet<QString> update_ids;
	for (const auto &entry : entries)
	{
		if (m_catalog->manufacturerStatus(entry) == MaterialOnlineCatalog::LocalStatus::UpdateAvailable) {
			update_ids.insert(entry.id);
		}
	}

	for (int row = 0; row < m_table->rowCount(); ++row)
	{
		if (m_table->isRowHidden(row)) {
			continue;
		}
		if (QTableWidgetItem *item = m_table->item(row, ColSelect))
		{
			const QString id = item->data(ManufacturerIdRole).toString();
			const bool is_update = update_ids.contains(id);
			item->setCheckState(is_update ? Qt::Checked : Qt::Unchecked);
			if (is_update) {
				m_checked_ids.insert(id);
			} else {
				m_checked_ids.remove(id);
			}
		}
	}
	m_updating_table = false;
	updateButtons();
}

void MaterialOnlineCatalogDialog::onTableItemChanged(QTableWidgetItem *item)
{
	if (m_updating_table || !item || item->column() != ColSelect) {
		return;
	}
	const QString id = item->data(ManufacturerIdRole).toString();
	if (item->checkState() == Qt::Checked) {
		m_checked_ids.insert(id);
	} else {
		m_checked_ids.remove(id);
	}
	updateButtons();
}

void MaterialOnlineCatalogDialog::onArticleFilterChanged()
{
	rebuildArticleTable();
}

void MaterialOnlineCatalogDialog::onArticleSelectVisibleClicked()
{
	m_updating_article_table = true;
	const QSignalBlocker blocker(m_article_table);
	for (int row = 0; row < m_article_table->rowCount(); ++row)
	{
		if (QTableWidgetItem *item = m_article_table->item(row, ArtColSelect))
		{
			item->setCheckState(Qt::Checked);
			m_checked_article_indices.insert(item->data(ArticleIndexRole).toInt());
		}
	}
	m_updating_article_table = false;
	rebuildArticleTable();
}

void MaterialOnlineCatalogDialog::onArticleClearSelectionClicked()
{
	m_checked_article_indices.clear();
	rebuildArticleTable();
}

void MaterialOnlineCatalogDialog::onArticleTableItemChanged(QTableWidgetItem *item)
{
	if (m_updating_article_table || !item || item->column() != ArtColSelect) {
		return;
	}
	const int src_idx = item->data(ArticleIndexRole).toInt();
	if (item->checkState() == Qt::Checked) {
		m_checked_article_indices.insert(src_idx);
	} else {
		m_checked_article_indices.remove(src_idx);
	}
	const int total = m_catalog->articleCatalog().records.size();
	m_article_info_label->setText(
		tr("Matches: %1 / %2 articles. Selected: %3")
			.arg(m_article_table->rowCount())
			.arg(total)
			.arg(m_checked_article_indices.size()));
	updateButtons();
}

void MaterialOnlineCatalogDialog::onImportClicked()
{
	if (m_catalog->isBusy()) {
		return;
	}

	if (m_tabs->currentIndex() == TabArticles)
	{
		if (m_checked_article_indices.isEmpty()) {
			return;
		}
		const auto &all_records = m_catalog->articleCatalog().records;
		QList<int> sorted_indices = m_checked_article_indices.values();
		std::sort(sorted_indices.begin(), sorted_indices.end());

		QList<MaterialRecord> selected_records;
		selected_records.reserve(sorted_indices.size());
		for (int idx : std::as_const(sorted_indices))
		{
			if (idx >= 0 && idx < all_records.size()) {
				selected_records.append(all_records.at(idx));
			}
		}

		MaterialOnlineCatalog::UpsertResult res;
		QString err;
		if (!m_catalog->importSelectedRecords(selected_records, m_target_csv_path, &res, &err))
		{
			m_status_label->setText(tr("Import failed: %1").arg(err));
			QET::QetMessageBox::warning(this, tr("Online Material Catalog"), err);
			return;
		}

		m_imported_any = true;
		m_checked_article_indices.clear();
		rebuildArticleTable();

		QString summary = tr("Imported %1 selected article(s). Added: %2, Updated: %3, Unchanged: %4")
							  .arg(selected_records.size())
							  .arg(res.added)
							  .arg(res.updated)
							  .arg(res.skipped_unchanged);
		if (res.skipped_local_modified > 0) {
			summary += tr(", Preserved local edits: %1").arg(res.skipped_local_modified);
		}
		m_status_label->setText(summary);
		return;
	}

	const QStringList ids = checkedManufacturerIds();
	if (ids.isEmpty()) {
		return;
	}

	m_progress_bar->setRange(0, ids.size());
	m_progress_bar->setValue(0);
	m_progress_bar->setVisible(true);
	m_status_label->setText(tr("Starting download of %n manufacturer(s)...", "", ids.size()));

	m_catalog->downloadAndImport(ids, m_target_csv_path);
	updateButtons();
}

void MaterialOnlineCatalogDialog::onCancelClicked()
{
	m_catalog->cancel();
	m_status_label->setText(tr("Cancelling..."));
}

void MaterialOnlineCatalogDialog::onIndexFetched(bool ok, const QString &error)
{
	m_progress_bar->setVisible(false);
	updateHeaderLabels();
	rebuildTable();

	if (ok)
	{
		const int count = m_catalog->state().index.manufacturers.size();
		m_status_label->setText(
			tr("Catalog loaded: %n manufacturer(s) available.", "", count));

		// If user is currently on Articles tab and article catalog is outdated, refresh it too.
		if (m_tabs->currentIndex() == TabArticles && !m_catalog->isArticleCatalogCurrent())
		{
			m_progress_bar->setRange(0, 0);
			m_progress_bar->setVisible(true);
			m_status_label->setText(tr("Updating article catalog..."));
			m_catalog->fetchArticleCatalog();
		}
	}
	else
	{
		const bool has_cache = !m_catalog->state().index.manufacturers.isEmpty();
		m_status_label->setText(
			has_cache
				? tr("Offline / network error (%1). Showing cached catalog.").arg(error)
				: tr("Unable to load catalog: %1").arg(error));
	}
	updateButtons();
}

void MaterialOnlineCatalogDialog::onArticleCatalogFetched(bool ok, const QString &error)
{
	m_progress_bar->setVisible(false);
	if (ok)
	{
		m_checked_article_indices.clear();
		populateArticleFilters();
		rebuildArticleTable();
		m_status_label->setText(
			tr("Article catalog ready: %n article(s) searchable.",
			   "",
			   m_catalog->articleCatalog().records.size()));
	}
	else
	{
		const bool has_cache = m_catalog->hasArticleCatalog();
		m_status_label->setText(
			has_cache
				? tr("Offline / network error (%1). Showing cached articles.").arg(error)
				: tr("Unable to load article catalog: %1").arg(error));
	}
	updateButtons();
}

void MaterialOnlineCatalogDialog::onDownloadProgress(int completed,
													 int total,
													 const QString &status_text)
{
	m_progress_bar->setRange(0, total);
	m_progress_bar->setValue(completed);
	m_status_label->setText(status_text);
}

void MaterialOnlineCatalogDialog::onManufacturerImported(
	const QString &manufacturer_id,
	const MaterialOnlineCatalog::UpsertResult &)
{
	m_imported_any = true;
	m_checked_ids.remove(manufacturer_id);

	const auto &entries = m_catalog->state().index.manufacturers;
	const MaterialOnlineCatalog::ManufacturerEntry *entry = nullptr;
	for (const auto &e : entries)
	{
		if (e.id == manufacturer_id)
		{
			entry = &e;
			break;
		}
	}

	m_updating_table = true;
	const QSignalBlocker blocker(m_table);
	for (int row = 0; row < m_table->rowCount(); ++row)
	{
		QTableWidgetItem *check_item = m_table->item(row, ColSelect);
		if (check_item && check_item->data(ManufacturerIdRole).toString() == manufacturer_id)
		{
			check_item->setCheckState(Qt::Unchecked);
			if (entry) {
				updateRowStatus(row, *entry);
			}
			break;
		}
	}
	m_updating_table = false;
}

void MaterialOnlineCatalogDialog::onImportFinished(
	bool ok,
	const MaterialOnlineCatalog::UpsertResult &total_result,
	const QString &error)
{
	m_progress_bar->setVisible(false);
	updateButtons();

	if (ok)
	{
		QString summary = tr("Import complete. Added: %1, Updated: %2, Unchanged: %3")
							  .arg(total_result.added)
							  .arg(total_result.updated)
							  .arg(total_result.skipped_unchanged);
		if (total_result.skipped_local_modified > 0) {
			summary += tr(", Preserved local edits: %1")
						   .arg(total_result.skipped_local_modified);
		}
		m_status_label->setText(summary);
	}
	else
	{
		m_status_label->setText(tr("Import stopped: %1").arg(error));
		QET::QetMessageBox::warning(
			this,
			tr("Online Material Catalog"),
			error);
	}
}
