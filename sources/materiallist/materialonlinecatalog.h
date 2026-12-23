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
#ifndef MATERIALONLINECATALOG_H
#define MATERIALONLINECATALOG_H

#include "materiallist.h"

#include <QDateTime>
#include <QList>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

/**
	@brief Network, caching, and protected-upsert client for downloading
	manufacturer article lists from a configurable online catalog (default:
	https://raw.githubusercontent.com/itseogo/qet-material-database/main/index.json).
*/
class MaterialOnlineCatalog : public QObject
{
	Q_OBJECT

	public:
		struct ManufacturerEntry
		{
			QString id;
			QString name;
			QString file;
			int items = 0;
			QDateTime updated;
			QString sha256;
		};

		struct IndexData
		{
			QDateTime database_updated;
			QString commit;
			QString all_csv;
			QString all_sha256;
			QList<ManufacturerEntry> manufacturers;
			bool is_single_csv_fallback = false;
		};

		struct LocalManufacturerState
		{
			QDateTime imported_at;
			QDateTime remote_updated;
			QString sha256;
			int imported_items = 0;
			QMap<QString, QString> record_fingerprints;
		};

		struct SourceCacheState
		{
			QString source_url;
			QDateTime last_checked;
			IndexData index;
			QMap<QString, LocalManufacturerState> local_manufacturers;
		};

		enum class LocalStatus
		{
			NotInstalled,
			UpToDate,
			UpdateAvailable
		};

		struct UpsertResult
		{
			int added = 0;
			int updated = 0;
			int skipped_unchanged = 0;
			int skipped_local_modified = 0;

			void add(const UpsertResult &other)
			{
				added += other.added;
				updated += other.updated;
				skipped_unchanged += other.skipped_unchanged;
				skipped_local_modified += other.skipped_local_modified;
			}
		};

		explicit MaterialOnlineCatalog(QObject *parent = nullptr);
		~MaterialOnlineCatalog() override;

		//Settings
		static QString defaultIndexUrl();
		static QString settingsKey();
		static QString configuredIndexUrl();
		static void setConfiguredIndexUrl(const QString &url);
		static void resetConfiguredIndexUrl();

		//Helpers (public for unit tests)
		static QUrl resolveManufacturerUrl(const QUrl &index_url, const QString &file_path);
		static QString sourceCacheId(const QString &source_url);
		static QString recordPrimaryKey(const MaterialRecord &record);
		static QString recordGtinKey(const MaterialRecord &record);
		static QString recordFingerprint(const MaterialRecord &record);
		static bool parseIndexJson(const QByteArray &raw, IndexData *out, QString *error = nullptr);
		static bool upsertFromCsvBytes(const QString &target_csv_path,
									   const QByteArray &csv_bytes,
									   const QMap<QString, QString> &known_remote_fingerprints,
									   QMap<QString, QString> *new_fingerprints,
									   UpsertResult *result = nullptr,
									   QString *error = nullptr);
		static bool upsertRecords(const QString &target_csv_path,
								  const MaterialListData &incoming,
								  const QMap<QString, QString> &known_remote_fingerprints,
								  QMap<QString, QString> *new_fingerprints,
								  UpsertResult *result = nullptr,
								  QString *error = nullptr);

		//Source & cache management
		QString sourceUrl() const;
		void setSourceUrl(const QString &url);
		void setCacheRootOverride(const QString &dir_path);
		QString cacheDirectory() const;

		bool loadCache();
		bool saveCache() const;

		const SourceCacheState &state() const;
		LocalStatus manufacturerStatus(const ManufacturerEntry &entry) const;
		bool isBusy() const;

		//Full article catalog (for searching & importing individual articles by article no. / GTIN)
		bool hasArticleCatalog() const;
		bool isArticleCatalogCurrent() const;
		const MaterialListData &articleCatalog() const;
		void fetchArticleCatalog();
		bool importSelectedRecords(const QList<MaterialRecord> &records,
								   const QString &target_csv_path,
								   UpsertResult *result = nullptr,
								   QString *error = nullptr);

		//Async network actions
		void fetchIndex();
		void downloadAndImport(const QStringList &manufacturer_ids, const QString &target_csv_path);
		void cancel();

	signals:
		void indexFetched(bool ok, const QString &error);
		void articleCatalogFetched(bool ok, const QString &error);
		void downloadProgressChanged(int completed, int total, const QString &status_text);
		void manufacturerImported(const QString &manufacturer_id, const MaterialOnlineCatalog::UpsertResult &result);
		void importFinished(bool ok, const MaterialOnlineCatalog::UpsertResult &total_result, const QString &error);

	private:
		void startNextDownload();
		void finishImport(bool ok, const QString &error);
		QMap<QString, QString> collectKnownRemoteFingerprints() const;
		const ManufacturerEntry *findManufacturer(const QString &id) const;

		QNetworkAccessManager *m_nam = nullptr;
		QPointer<QNetworkReply> m_active_reply;

		QString m_source_url;
		QString m_cache_root_override;
		SourceCacheState m_state;
		MaterialListData m_article_catalog;
		QString m_article_catalog_sha256;

		bool m_fetching_index = false;
		bool m_fetching_articles = false;
		bool m_importing = false;
		bool m_cancelled = false;

		QString m_target_csv_path;
		QStringList m_download_queue;
		int m_download_total = 0;
		int m_download_completed = 0;
		UpsertResult m_total_result;
};

#endif // MATERIALONLINECATALOG_H
