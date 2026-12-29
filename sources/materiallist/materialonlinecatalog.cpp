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
#include "materialonlinecatalog.h"
#include "qetinformation.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>
#include <utility>

namespace {

constexpr int NetworkTimeoutMs = 30000;

QString sha256Hex(const QByteArray &data)
{
	return QString::fromLatin1(
		QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

bool matchesExpectedSha256(const QByteArray &data, const QString &expected_hex)
{
	if (expected_hex.isEmpty()) {
		return true;
	}
	if (sha256Hex(data).compare(expected_hex, Qt::CaseInsensitive) == 0) {
		return true;
	}
	QByteArray lf_normalized = data;
	lf_normalized.replace("\r\n", "\n");
	return sha256Hex(lf_normalized).compare(expected_hex, Qt::CaseInsensitive) == 0;
}

QNetworkRequest makeRequest(const QUrl &url)
{
	QNetworkRequest req(url);
	req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("QElectroTech"));
	req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
					 QNetworkRequest::NoLessSafeRedirectPolicy);
	req.setTransferTimeout(NetworkTimeoutMs);
	return req;
}

QString extractGtinValue(const MaterialRecord &record)
{
	static const QStringList gtin_keys = {
		QStringLiteral("GTIN"),
		QStringLiteral("gtin"),
		QStringLiteral("EAN"),
		QStringLiteral("ean")
	};
	for (const QString &key : gtin_keys)
	{
		const QString val = record.value(key).trimmed();
		if (!val.isEmpty()) {
			return val;
		}
	}
	return QString();
}

bool writeAtomicBytes(const QString &path, const QByteArray &bytes, QString *error = nullptr)
{
	const QFileInfo info(path);
	QDir dir(info.absolutePath());
	if (!dir.exists() && !dir.mkpath(QStringLiteral(".")))
	{
		if (error) {
			*error = QObject::tr("Cannot create cache directory: %1").arg(info.absolutePath());
		}
		return false;
	}

	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size())
	{
		if (error) {
			*error = file.errorString();
		}
		file.cancelWriting();
		return false;
	}
	if (!file.commit())
	{
		if (error) {
			*error = file.errorString();
		}
		return false;
	}
	return true;
}

} // namespace

MaterialOnlineCatalog::MaterialOnlineCatalog(QObject *parent) :
	QObject(parent),
	m_nam(new QNetworkAccessManager(this)),
	m_source_url(configuredIndexUrl())
{
	m_state.source_url = m_source_url;
}

MaterialOnlineCatalog::~MaterialOnlineCatalog()
{
	cancel();
}

QString MaterialOnlineCatalog::defaultIndexUrl()
{
	return QStringLiteral("https://raw.githubusercontent.com/itseogo/qet-material-database/main/index.json");
}

QString MaterialOnlineCatalog::settingsKey()
{
	return QStringLiteral("elements-collections/material-online-catalog-url");
}

QString MaterialOnlineCatalog::configuredIndexUrl()
{
	QSettings settings;
	const QString url = settings.value(settingsKey(), defaultIndexUrl()).toString().trimmed();
	return url.isEmpty() ? defaultIndexUrl() : url;
}

void MaterialOnlineCatalog::setConfiguredIndexUrl(const QString &url)
{
	QSettings settings;
	const QString trimmed = url.trimmed();
	settings.setValue(settingsKey(), trimmed.isEmpty() ? defaultIndexUrl() : trimmed);
}

void MaterialOnlineCatalog::resetConfiguredIndexUrl()
{
	setConfiguredIndexUrl(defaultIndexUrl());
}

QUrl MaterialOnlineCatalog::resolveManufacturerUrl(const QUrl &index_url, const QString &file_path)
{
	const QString trimmed = file_path.trimmed();
	if (trimmed.isEmpty()) {
		return QUrl();
	}
	const QUrl candidate(trimmed);
	if (!candidate.isRelative()) {
		return candidate;
	}
	return index_url.resolved(candidate);
}

QString MaterialOnlineCatalog::sourceCacheId(const QString &source_url)
{
	const QString normalized = source_url.trimmed();
	return sha256Hex(normalized.toUtf8()).left(16);
}

QString MaterialOnlineCatalog::recordPrimaryKey(const MaterialRecord &record)
{
	const QString designation = record.value(QStringLiteral("designation")).trimmed().toLower();
	if (designation.isEmpty()) {
		return QString();
	}
	const QString manufacturer = record.value(QStringLiteral("manufacturer")).trimmed().toLower();
	return QStringLiteral("mfr:%1\x1fdes:%2").arg(manufacturer, designation);
}

QString MaterialOnlineCatalog::recordGtinKey(const MaterialRecord &record)
{
	const QString gtin = extractGtinValue(record).toLower();
	if (gtin.isEmpty()) {
		return QString();
	}
	return QStringLiteral("gtin:%1").arg(gtin);
}

QString MaterialOnlineCatalog::recordFingerprint(const MaterialRecord &record)
{
	// Hash "ean" under the legacy column name "GTIN" (mapped before sorting)
	// so fingerprints saved before GTIN and EAN were unified remain valid.
	QList<QPair<QString, QString>> entries;
	entries.reserve(record.values.size());
	for (auto it = record.values.cbegin(); it != record.values.cend(); ++it)
	{
		const QString val = it.value().trimmed();
		if (val.isEmpty()) {
			continue;
		}
		const QString hash_key = (it.key() == QETInformation::ELMT_EAN)
			? QStringLiteral("GTIN")
			: it.key();
		entries.append({hash_key, val});
	}
	std::sort(entries.begin(), entries.end(),
			  [](const QPair<QString, QString> &a, const QPair<QString, QString> &b) {
				  return a.first < b.first;
			  });

	QByteArray payload;
	for (const auto &entry : std::as_const(entries))
	{
		payload.append(entry.first.toUtf8());
		payload.append('\x1e');
		payload.append(entry.second.toUtf8());
		payload.append('\x1f');
	}
	for (const QString &extra_val : record.extra)
	{
		payload.append("\x1d");
		payload.append(extra_val.trimmed().toUtf8());
	}
	return sha256Hex(payload);
}

bool MaterialOnlineCatalog::parseIndexJson(const QByteArray &raw, IndexData *out, QString *error)
{
	if (error) {
		error->clear();
	}
	if (!out) {
		return false;
	}

	QJsonParseError parse_err;
	const QJsonDocument doc = QJsonDocument::fromJson(raw, &parse_err);
	if (parse_err.error != QJsonParseError::NoError || !doc.isObject())
	{
		if (error) {
			*error = parse_err.error != QJsonParseError::NoError
				? parse_err.errorString()
				: tr("Root JSON element is not an object.");
		}
		return false;
	}

	const QJsonObject root = doc.object();
	if (!root.contains(QStringLiteral("manufacturers"))
		|| !root.value(QStringLiteral("manufacturers")).isArray())
	{
		if (error) {
			*error = tr("The index.json file does not contain a 'manufacturers' list.");
		}
		return false;
	}

	IndexData parsed;
	parsed.database_updated = QDateTime::fromString(
		root.value(QStringLiteral("database_updated")).toString(), Qt::ISODate);
	parsed.commit = root.value(QStringLiteral("commit")).toString().trimmed();
	parsed.all_csv = root.value(QStringLiteral("all_csv")).toString().trimmed();
	parsed.all_sha256 = root.value(QStringLiteral("all_sha256")).toString().trimmed().toLower();
	parsed.is_single_csv_fallback = false;

	const QJsonArray arr = root.value(QStringLiteral("manufacturers")).toArray();
	parsed.manufacturers.reserve(arr.size());
	for (const QJsonValue &val : arr)
	{
		if (!val.isObject()) {
			continue;
		}
		const QJsonObject obj = val.toObject();
		ManufacturerEntry entry;
		entry.id = obj.value(QStringLiteral("id")).toString().trimmed();
		entry.name = obj.value(QStringLiteral("name")).toString().trimmed();
		entry.file = obj.value(QStringLiteral("file")).toString().trimmed();
		entry.items = obj.value(QStringLiteral("items")).toInt(0);
		entry.updated = QDateTime::fromString(
			obj.value(QStringLiteral("updated")).toString(), Qt::ISODate);
		entry.sha256 = obj.value(QStringLiteral("sha256")).toString().trimmed().toLower();

		if (entry.id.isEmpty()) {
			entry.id = entry.name.toLower();
		}
		if (entry.name.isEmpty()) {
			entry.name = entry.id;
		}
		if (!entry.id.isEmpty() && !entry.file.isEmpty()) {
			parsed.manufacturers.append(entry);
		}
	}

	*out = std::move(parsed);
	return true;
}

bool MaterialOnlineCatalog::upsertFromCsvBytes(const QString &target_csv_path,
											   const QByteArray &csv_bytes,
											   const QMap<QString, QString> &known_remote_fingerprints,
											   QMap<QString, QString> *new_fingerprints,
											   UpsertResult *result,
											   QString *error)
{
	MaterialListData incoming;
	if (!MaterialList::loadFromBytes(csv_bytes, &incoming, error)) {
		return false;
	}
	return upsertRecords(target_csv_path,
						 incoming,
						 known_remote_fingerprints,
						 new_fingerprints,
						 result,
						 error);
}

bool MaterialOnlineCatalog::upsertRecords(const QString &target_csv_path,
										  const MaterialListData &incoming,
										  const QMap<QString, QString> &known_remote_fingerprints,
										  QMap<QString, QString> *new_fingerprints,
										  UpsertResult *result,
										  QString *error)
{
	if (error) {
		error->clear();
	}
	if (result) {
		*result = UpsertResult{};
	}
	if (new_fingerprints) {
		new_fingerprints->clear();
	}

	MaterialListData target;
	if (!MaterialList::isEmptyFile(target_csv_path))
	{
		if (!MaterialList::load(target_csv_path, &target, error)) {
			return false;
		}
	}
	else
	{
		const QFileInfo info(target_csv_path);
		QDir dir(info.absolutePath());
		if (!dir.exists() && !dir.mkpath(QStringLiteral(".")))
		{
			if (error) {
				*error = tr("Cannot create directory: %1").arg(info.absolutePath());
			}
			return false;
		}
		target.columns = incoming.columns.isEmpty()
			? MaterialList::defaultColumns()
			: incoming.columns;
		target.separator = incoming.separator;
	}

	for (const QString &col : std::as_const(incoming.columns))
	{
		if (!target.columns.contains(col)) {
			target.columns.append(col);
		}
	}

	QHash<QString, int> index_by_primary;
	QHash<QString, int> index_by_gtin;
	index_by_primary.reserve(target.records.size());
	index_by_gtin.reserve(target.records.size());

	for (int i = 0; i < target.records.size(); ++i)
	{
		const QString pkey = recordPrimaryKey(target.records.at(i));
		if (!pkey.isEmpty() && !index_by_primary.contains(pkey)) {
			index_by_primary.insert(pkey, i);
		}
		const QString gkey = recordGtinKey(target.records.at(i));
		if (!gkey.isEmpty() && !index_by_gtin.contains(gkey)) {
			index_by_gtin.insert(gkey, i);
		}
	}

	UpsertResult counts;
	QMap<QString, QString> tracked_fingerprints;

	for (const MaterialRecord &rec : std::as_const(incoming.records))
	{
		const QString pkey = recordPrimaryKey(rec);
		const QString gkey = recordGtinKey(rec);
		const QString incoming_fp = recordFingerprint(rec);

		int match_idx = -1;
		if (!pkey.isEmpty() && index_by_primary.contains(pkey)) {
			match_idx = index_by_primary.value(pkey);
		} else if (!gkey.isEmpty() && index_by_gtin.contains(gkey)) {
			match_idx = index_by_gtin.value(gkey);
		}

		if (match_idx >= 0)
		{
			const MaterialRecord &existing = target.records.at(match_idx);
			const QString local_fp = recordFingerprint(existing);

			if (local_fp == incoming_fp)
			{
				++counts.skipped_unchanged;
				if (!pkey.isEmpty()) tracked_fingerprints.insert(pkey, incoming_fp);
				if (!gkey.isEmpty()) tracked_fingerprints.insert(gkey, incoming_fp);
				continue;
			}

			// Protect manually created or locally modified records:
			// only overwrite when the current local record still matches
			// the fingerprint of a previously imported remote record.
			const QString existing_pkey = recordPrimaryKey(existing);
			const QString existing_gkey = recordGtinKey(existing);
			const bool unmodified_remote =
				(!pkey.isEmpty() && known_remote_fingerprints.value(pkey) == local_fp)
				|| (!gkey.isEmpty() && known_remote_fingerprints.value(gkey) == local_fp)
				|| (!existing_pkey.isEmpty() && known_remote_fingerprints.value(existing_pkey) == local_fp)
				|| (!existing_gkey.isEmpty() && known_remote_fingerprints.value(existing_gkey) == local_fp);

			if (unmodified_remote)
			{
				target.records[match_idx] = rec;
				++counts.updated;
				if (!pkey.isEmpty()) {
					index_by_primary.insert(pkey, match_idx);
					tracked_fingerprints.insert(pkey, incoming_fp);
				}
				if (!gkey.isEmpty()) {
					index_by_gtin.insert(gkey, match_idx);
					tracked_fingerprints.insert(gkey, incoming_fp);
				}
			}
			else
			{
				++counts.skipped_local_modified;
			}
			continue;
		}

		const int new_idx = target.records.size();
		target.records.append(rec);
		++counts.added;
		if (!pkey.isEmpty()) {
			index_by_primary.insert(pkey, new_idx);
			tracked_fingerprints.insert(pkey, incoming_fp);
		}
		if (!gkey.isEmpty()) {
			index_by_gtin.insert(gkey, new_idx);
			tracked_fingerprints.insert(gkey, incoming_fp);
		}
	}

	if (!MaterialList::writeFile(target_csv_path, target, error)) {
		return false;
	}
	if (new_fingerprints) {
		*new_fingerprints = std::move(tracked_fingerprints);
	}
	if (result) {
		*result = counts;
	}
	return true;
}

QString MaterialOnlineCatalog::sourceUrl() const
{
	return m_source_url;
}

void MaterialOnlineCatalog::setSourceUrl(const QString &url)
{
	const QString trimmed = url.trimmed().isEmpty() ? defaultIndexUrl() : url.trimmed();
	if (trimmed == m_source_url) {
		return;
	}
	cancel();
	m_source_url = trimmed;
	m_state = SourceCacheState{};
	m_state.source_url = m_source_url;
	loadCache();
}

void MaterialOnlineCatalog::setCacheRootOverride(const QString &dir_path)
{
	m_cache_root_override = dir_path;
}

QString MaterialOnlineCatalog::cacheDirectory() const
{
	const QString base = m_cache_root_override.isEmpty()
		? (QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
		   + QStringLiteral("/material-online-catalog"))
		: m_cache_root_override;
	return base + QLatin1Char('/') + sourceCacheId(m_source_url);
}

bool MaterialOnlineCatalog::loadCache()
{
	m_state = SourceCacheState{};
	m_state.source_url = m_source_url;
	m_article_catalog = MaterialListData{};
	m_article_catalog_sha256.clear();

	const QString dir = cacheDirectory();

	QFile articles_file(dir + QStringLiteral("/all_articles.csv"));
	if (articles_file.open(QIODevice::ReadOnly))
	{
		const QByteArray raw = articles_file.readAll();
		articles_file.close();
		MaterialListData cached_articles;
		if (MaterialList::loadFromBytes(raw, &cached_articles) && !cached_articles.records.isEmpty())
		{
			m_article_catalog = std::move(cached_articles);
			m_article_catalog_sha256 = sha256Hex(raw);
		}
	}

	QFile index_file(dir + QStringLiteral("/index.json"));
	if (index_file.open(QIODevice::ReadOnly))
	{
		const QByteArray raw = index_file.readAll();
		index_file.close();
		IndexData idx;
		if (parseIndexJson(raw, &idx)) {
			m_state.index = std::move(idx);
		}
	}

	QFile state_file(dir + QStringLiteral("/state.json"));
	if (!state_file.open(QIODevice::ReadOnly)) {
		return !m_state.index.manufacturers.isEmpty();
	}
	const QByteArray state_raw = state_file.readAll();
	state_file.close();

	QJsonParseError err;
	const QJsonDocument doc = QJsonDocument::fromJson(state_raw, &err);
	if (err.error != QJsonParseError::NoError || !doc.isObject()) {
		return !m_state.index.manufacturers.isEmpty();
	}

	const QJsonObject root = doc.object();
	m_state.last_checked = QDateTime::fromString(
		root.value(QStringLiteral("last_checked")).toString(), Qt::ISODate);

	// Restore single-CSV fallback index if present in state.json
	if (m_state.index.manufacturers.isEmpty()
		&& root.value(QStringLiteral("is_single_csv_fallback")).toBool(false))
	{
		const QJsonObject fallback = root.value(QStringLiteral("single_csv_entry")).toObject();
		if (!fallback.isEmpty())
		{
			ManufacturerEntry entry;
			entry.id = fallback.value(QStringLiteral("id")).toString();
			entry.name = fallback.value(QStringLiteral("name")).toString();
			entry.file = fallback.value(QStringLiteral("file")).toString();
			entry.items = fallback.value(QStringLiteral("items")).toInt();
			entry.updated = QDateTime::fromString(
				fallback.value(QStringLiteral("updated")).toString(), Qt::ISODate);
			entry.sha256 = fallback.value(QStringLiteral("sha256")).toString();
			m_state.index.is_single_csv_fallback = true;
			m_state.index.database_updated = entry.updated;
			m_state.index.manufacturers.append(entry);
		}
	}

	const QJsonObject mfrs = root.value(QStringLiteral("local_manufacturers")).toObject();
	for (auto it = mfrs.constBegin(); it != mfrs.constEnd(); ++it)
	{
		if (!it.value().isObject()) {
			continue;
		}
		const QJsonObject obj = it.value().toObject();
		LocalManufacturerState local;
		local.imported_at = QDateTime::fromString(
			obj.value(QStringLiteral("imported_at")).toString(), Qt::ISODate);
		local.remote_updated = QDateTime::fromString(
			obj.value(QStringLiteral("remote_updated")).toString(), Qt::ISODate);
		local.sha256 = obj.value(QStringLiteral("sha256")).toString();
		local.imported_items = obj.value(QStringLiteral("imported_items")).toInt(0);

		const QJsonObject fps = obj.value(QStringLiteral("record_fingerprints")).toObject();
		for (auto fp_it = fps.constBegin(); fp_it != fps.constEnd(); ++fp_it) {
			local.record_fingerprints.insert(fp_it.key(), fp_it.value().toString());
		}

		m_state.local_manufacturers.insert(it.key(), std::move(local));
	}

	return true;
}

bool MaterialOnlineCatalog::saveCache() const
{
	QJsonObject root;
	root.insert(QStringLiteral("source_url"), m_source_url);
	if (m_state.last_checked.isValid()) {
		root.insert(QStringLiteral("last_checked"),
					m_state.last_checked.toUTC().toString(Qt::ISODate));
	}
	root.insert(QStringLiteral("is_single_csv_fallback"), m_state.index.is_single_csv_fallback);
	if (m_state.index.is_single_csv_fallback && !m_state.index.manufacturers.isEmpty())
	{
		const ManufacturerEntry &e = m_state.index.manufacturers.first();
		QJsonObject fallback;
		fallback.insert(QStringLiteral("id"), e.id);
		fallback.insert(QStringLiteral("name"), e.name);
		fallback.insert(QStringLiteral("file"), e.file);
		fallback.insert(QStringLiteral("items"), e.items);
		if (e.updated.isValid()) {
			fallback.insert(QStringLiteral("updated"), e.updated.toUTC().toString(Qt::ISODate));
		}
		fallback.insert(QStringLiteral("sha256"), e.sha256);
		root.insert(QStringLiteral("single_csv_entry"), fallback);
	}

	QJsonObject mfrs;
	for (auto it = m_state.local_manufacturers.constBegin();
		 it != m_state.local_manufacturers.constEnd(); ++it)
	{
		const LocalManufacturerState &local = it.value();
		QJsonObject obj;
		if (local.imported_at.isValid()) {
			obj.insert(QStringLiteral("imported_at"),
					   local.imported_at.toUTC().toString(Qt::ISODate));
		}
		if (local.remote_updated.isValid()) {
			obj.insert(QStringLiteral("remote_updated"),
					   local.remote_updated.toUTC().toString(Qt::ISODate));
		}
		obj.insert(QStringLiteral("sha256"), local.sha256);
		obj.insert(QStringLiteral("imported_items"), local.imported_items);

		QJsonObject fps;
		for (auto fp_it = local.record_fingerprints.constBegin();
			 fp_it != local.record_fingerprints.constEnd(); ++fp_it)
		{
			fps.insert(fp_it.key(), fp_it.value());
		}
		obj.insert(QStringLiteral("record_fingerprints"), fps);
		mfrs.insert(it.key(), obj);
	}
	root.insert(QStringLiteral("local_manufacturers"), mfrs);

	const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
	return writeAtomicBytes(cacheDirectory() + QStringLiteral("/state.json"), bytes);
}

const MaterialOnlineCatalog::SourceCacheState &MaterialOnlineCatalog::state() const
{
	return m_state;
}

MaterialOnlineCatalog::LocalStatus MaterialOnlineCatalog::manufacturerStatus(
	const ManufacturerEntry &entry) const
{
	auto it = m_state.local_manufacturers.constFind(entry.id);
	if (it == m_state.local_manufacturers.constEnd()) {
		return LocalStatus::NotInstalled;
	}
	const LocalManufacturerState &local = it.value();

	if (!entry.sha256.isEmpty() && !local.sha256.isEmpty()) {
		return entry.sha256.compare(local.sha256, Qt::CaseInsensitive) == 0
			? LocalStatus::UpToDate
			: LocalStatus::UpdateAvailable;
	}

	if (entry.updated.isValid() && local.remote_updated.isValid()) {
		return entry.updated <= local.remote_updated
			? LocalStatus::UpToDate
			: LocalStatus::UpdateAvailable;
	}

	return LocalStatus::UpToDate;
}

bool MaterialOnlineCatalog::isBusy() const
{
	return m_fetching_index || m_fetching_articles || m_importing;
}

bool MaterialOnlineCatalog::hasArticleCatalog() const
{
	return !m_article_catalog.records.isEmpty();
}

bool MaterialOnlineCatalog::isArticleCatalogCurrent() const
{
	if (m_article_catalog.records.isEmpty()) {
		return false;
	}
	if (!m_state.index.all_sha256.isEmpty() && !m_article_catalog_sha256.isEmpty()) {
		return m_article_catalog_sha256.compare(m_state.index.all_sha256, Qt::CaseInsensitive) == 0;
	}
	return true;
}

const MaterialListData &MaterialOnlineCatalog::articleCatalog() const
{
	return m_article_catalog;
}

void MaterialOnlineCatalog::fetchArticleCatalog()
{
	if (isBusy()) {
		return;
	}
	if (isArticleCatalogCurrent())
	{
		emit articleCatalogFetched(true, QString());
		return;
	}

	const QString all_file = m_state.index.all_csv.isEmpty() && m_state.index.is_single_csv_fallback
		? m_source_url
		: m_state.index.all_csv;
	if (all_file.isEmpty())
	{
		emit articleCatalogFetched(
			false,
			tr("This catalog source does not publish a combined article list (all_csv) for individual search."));
		return;
	}

	const QUrl url = resolveManufacturerUrl(QUrl(m_source_url), all_file);
	if (!url.isValid())
	{
		emit articleCatalogFetched(false, tr("Invalid article catalog URL: %1").arg(all_file));
		return;
	}

	m_fetching_articles = true;
	m_cancelled = false;

	QNetworkReply *reply = m_nam->get(makeRequest(url));
	m_active_reply = reply;

	connect(reply, &QNetworkReply::finished, this, [this, reply]() {
		m_fetching_articles = false;
		if (m_active_reply == reply) {
			m_active_reply.clear();
		}
		reply->deleteLater();

		if (m_cancelled)
		{
			emit articleCatalogFetched(false, tr("Operation cancelled."));
			return;
		}

		const int http_status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		if (reply->error() != QNetworkReply::NoError)
		{
			const QString err = http_status > 0
				? tr("HTTP %1: %2").arg(http_status).arg(reply->errorString())
				: reply->errorString();
			emit articleCatalogFetched(false, err);
			return;
		}

		const QByteArray raw = reply->readAll();
		const QString actual_sha = sha256Hex(raw);
		if (!matchesExpectedSha256(raw, m_state.index.all_sha256))
		{
			emit articleCatalogFetched(
				false,
				tr("Checksum mismatch for the article catalog. Please refresh the catalog and try again."));
			return;
		}

		MaterialListData parsed;
		QString parse_err;
		if (!MaterialList::loadFromBytes(raw, &parsed, &parse_err))
		{
			emit articleCatalogFetched(false, parse_err);
			return;
		}

		m_article_catalog = std::move(parsed);
		m_article_catalog_sha256 = actual_sha;
		writeAtomicBytes(cacheDirectory() + QStringLiteral("/all_articles.csv"), raw);
		emit articleCatalogFetched(true, QString());
	});
}

bool MaterialOnlineCatalog::importSelectedRecords(const QList<MaterialRecord> &records,
												  const QString &target_csv_path,
												  UpsertResult *result,
												  QString *error)
{
	MaterialListData incoming;
	incoming.columns = m_article_catalog.columns.isEmpty()
		? MaterialList::defaultColumns()
		: m_article_catalog.columns;
	incoming.separator = m_article_catalog.separator;
	incoming.records = records;

	const QMap<QString, QString> known_fps = collectKnownRemoteFingerprints();
	QMap<QString, QString> new_fps;
	if (!upsertRecords(target_csv_path, incoming, known_fps, &new_fps, result, error)) {
		return false;
	}

	const QString individual_key = QStringLiteral("_individual_articles");
	LocalManufacturerState local = m_state.local_manufacturers.value(individual_key);
	local.imported_at = QDateTime::currentDateTimeUtc();
	for (auto it = new_fps.constBegin(); it != new_fps.constEnd(); ++it) {
		local.record_fingerprints.insert(it.key(), it.value());
	}
	local.imported_items = local.record_fingerprints.size();
	m_state.local_manufacturers.insert(individual_key, std::move(local));
	saveCache();
	return true;
}

void MaterialOnlineCatalog::fetchIndex()
{
	if (isBusy()) {
		return;
	}

	const QUrl url(m_source_url);
	if (!url.isValid() || url.scheme().isEmpty())
	{
		emit indexFetched(false, tr("Invalid data source URL: %1").arg(m_source_url));
		return;
	}

	m_fetching_index = true;
	m_cancelled = false;

	QNetworkReply *reply = m_nam->get(makeRequest(url));
	m_active_reply = reply;

	connect(reply, &QNetworkReply::finished, this, [this, reply]() {
		m_fetching_index = false;
		if (m_active_reply == reply) {
			m_active_reply.clear();
		}
		reply->deleteLater();

		if (m_cancelled) {
			emit indexFetched(false, tr("Operation cancelled."));
			return;
		}

		const int http_status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		if (reply->error() != QNetworkReply::NoError)
		{
			const QString err = http_status > 0
				? tr("HTTP %1: %2").arg(http_status).arg(reply->errorString())
				: reply->errorString();
			emit indexFetched(false, err);
			return;
		}

		const QByteArray raw = reply->readAll();
		IndexData parsed;
		QString parse_err;

		const bool looks_like_csv = m_source_url.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive);
		if (!looks_like_csv && parseIndexJson(raw, &parsed, &parse_err))
		{
			m_state.index = std::move(parsed);
			m_state.last_checked = QDateTime::currentDateTimeUtc();
			writeAtomicBytes(cacheDirectory() + QStringLiteral("/index.json"), raw);
			saveCache();
			emit indexFetched(true, QString());
			return;
		}

		// Fallback: treat the configured URL as a single combined QET material CSV file.
		MaterialListData csv_data;
		QString csv_err;
		if (MaterialList::loadFromBytes(raw, &csv_data, &csv_err) && !csv_data.records.isEmpty())
		{
			QDateTime remote_dt = reply->header(QNetworkRequest::LastModifiedHeader).toDateTime();
			if (!remote_dt.isValid()) {
				remote_dt = QDateTime::currentDateTimeUtc();
			}

			ManufacturerEntry single;
			single.id = QStringLiteral("all_csv");
			single.name = tr("All Manufacturers (CSV)");
			single.file = m_source_url;
			single.items = csv_data.records.size();
			single.updated = remote_dt.toUTC();
			single.sha256 = sha256Hex(raw);

			IndexData fallback_idx;
			fallback_idx.database_updated = single.updated;
			fallback_idx.all_csv = m_source_url;
			fallback_idx.all_sha256 = single.sha256;
			fallback_idx.is_single_csv_fallback = true;
			fallback_idx.manufacturers.append(single);

			m_state.index = std::move(fallback_idx);
			m_state.last_checked = QDateTime::currentDateTimeUtc();
			m_article_catalog = std::move(csv_data);
			m_article_catalog_sha256 = single.sha256;
			writeAtomicBytes(cacheDirectory() + QStringLiteral("/all_articles.csv"), raw);
			saveCache();
			emit indexFetched(true, QString());
			return;
		}

		emit indexFetched(false,
						  tr("The catalog index could not be parsed (%1).").arg(
							  parse_err.isEmpty() ? csv_err : parse_err));
	});
}

void MaterialOnlineCatalog::downloadAndImport(const QStringList &manufacturer_ids,
											  const QString &target_csv_path)
{
	if (isBusy()) {
		return;
	}
	if (manufacturer_ids.isEmpty())
	{
		emit importFinished(true, UpsertResult{}, QString());
		return;
	}

	m_importing = true;
	m_cancelled = false;
	m_target_csv_path = target_csv_path;
	m_download_queue = manufacturer_ids;
	m_download_total = manufacturer_ids.size();
	m_download_completed = 0;
	m_total_result = UpsertResult{};

	startNextDownload();
}

void MaterialOnlineCatalog::cancel()
{
	m_cancelled = true;
	if (m_active_reply) {
		m_active_reply->abort();
	}
}

void MaterialOnlineCatalog::startNextDownload()
{
	if (m_cancelled)
	{
		finishImport(false, tr("Download cancelled."));
		return;
	}
	if (m_download_queue.isEmpty())
	{
		finishImport(true, QString());
		return;
	}

	const QString mfr_id = m_download_queue.takeFirst();
	const ManufacturerEntry *entry = findManufacturer(mfr_id);
	if (!entry)
	{
		++m_download_completed;
		startNextDownload();
		return;
	}

	const ManufacturerEntry entry_copy = *entry;
	emit downloadProgressChanged(
		m_download_completed,
		m_download_total,
		tr("Downloading %1 (%2/%3)...")
			.arg(entry_copy.name)
			.arg(m_download_completed + 1)
			.arg(m_download_total));

	const QUrl csv_url = resolveManufacturerUrl(QUrl(m_source_url), entry_copy.file);
	if (!csv_url.isValid())
	{
		finishImport(false, tr("Invalid CSV URL for %1: %2").arg(entry_copy.name, entry_copy.file));
		return;
	}

	QNetworkReply *reply = m_nam->get(makeRequest(csv_url));
	m_active_reply = reply;

	connect(reply, &QNetworkReply::finished, this, [this, reply, entry_copy]() {
		if (m_active_reply == reply) {
			m_active_reply.clear();
		}
		reply->deleteLater();

		if (m_cancelled)
		{
			finishImport(false, tr("Download cancelled."));
			return;
		}

		const int http_status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		if (reply->error() != QNetworkReply::NoError)
		{
			const QString err = http_status > 0
				? tr("Failed to download %1 (HTTP %2): %3")
					  .arg(entry_copy.name)
					  .arg(http_status)
					  .arg(reply->errorString())
				: tr("Failed to download %1: %2")
					  .arg(entry_copy.name, reply->errorString());
			finishImport(false, err);
			return;
		}

		const QByteArray csv_bytes = reply->readAll();
		const QString actual_sha256 = sha256Hex(csv_bytes);
		if (!matchesExpectedSha256(csv_bytes, entry_copy.sha256))
		{
			finishImport(false,
						 tr("Checksum mismatch for %1. Please refresh the catalog and try again.")
							 .arg(entry_copy.name));
			return;
		}

		emit downloadProgressChanged(
			m_download_completed,
			m_download_total,
			tr("Importing %1 (%2/%3)...")
				.arg(entry_copy.name)
				.arg(m_download_completed + 1)
				.arg(m_download_total));

		const QMap<QString, QString> known_fps = collectKnownRemoteFingerprints();
		QMap<QString, QString> new_fps;
		UpsertResult res;
		QString upsert_err;
		if (!upsertFromCsvBytes(m_target_csv_path, csv_bytes, known_fps, &new_fps, &res, &upsert_err))
		{
			finishImport(false,
						 tr("Failed to import %1: %2").arg(entry_copy.name, upsert_err));
			return;
		}

		LocalManufacturerState local;
		local.imported_at = QDateTime::currentDateTimeUtc();
		local.remote_updated = entry_copy.updated.isValid()
			? entry_copy.updated.toUTC()
			: local.imported_at;
		local.sha256 = entry_copy.sha256.isEmpty() ? actual_sha256 : entry_copy.sha256;
		local.imported_items = entry_copy.items > 0
			? entry_copy.items
			: (res.added + res.updated + res.skipped_unchanged);
		local.record_fingerprints = std::move(new_fps);

		m_state.local_manufacturers.insert(entry_copy.id, std::move(local));
		saveCache();

		m_total_result.add(res);
		++m_download_completed;
		emit manufacturerImported(entry_copy.id, res);
		emit downloadProgressChanged(
			m_download_completed,
			m_download_total,
			tr("Imported %1 (%2/%3).")
				.arg(entry_copy.name)
				.arg(m_download_completed)
				.arg(m_download_total));

		startNextDownload();
	});
}

void MaterialOnlineCatalog::finishImport(bool ok, const QString &error)
{
	m_importing = false;
	m_download_queue.clear();
	emit importFinished(ok, m_total_result, error);
}

QMap<QString, QString> MaterialOnlineCatalog::collectKnownRemoteFingerprints() const
{
	QMap<QString, QString> all;
	for (auto it = m_state.local_manufacturers.constBegin();
		 it != m_state.local_manufacturers.constEnd(); ++it)
	{
		const auto &fps = it.value().record_fingerprints;
		for (auto fp_it = fps.constBegin(); fp_it != fps.constEnd(); ++fp_it) {
			all.insert(fp_it.key(), fp_it.value());
		}
	}
	return all;
}

const MaterialOnlineCatalog::ManufacturerEntry *MaterialOnlineCatalog::findManufacturer(
	const QString &id) const
{
	for (const ManufacturerEntry &entry : m_state.index.manufacturers)
	{
		if (entry.id == id) {
			return &entry;
		}
	}
	return nullptr;
}
