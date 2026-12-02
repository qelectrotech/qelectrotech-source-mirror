/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech. If not, see <http://www.gnu.org/licenses/>.
*/
#include "eplanpartimporter.h"

#include "../elementfingerprint.h"
#include "../plcchannels.h"

#include "../../container/miniz/miniz.h"
#include "../../container/qetzip.h"
#include "../aasx/aasxpackage.h"
#include "../edz/edzarchive.h"
#include "../edz/edzelementbuilder.h"
#include "../edz/edzimporter.h"
#include "../edz/edzpart.h"
#include "../macropackage/macropackage.h"
#include "dwgreader.h"
#include "eplandxfreader.h"
#include "eplanelementbuilder.h"
#include "eplanmacroreader.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>

namespace {
	using Files = QMap<QString, QByteArray>;  // path in the package -> content

	using Article = QMap<QString, QString>;   // commercialdata.csv column -> value

	/// representation from the file suffix (_A1, _B4 ...): 1 multi-line,
	/// 2 single-line, 4 overview, 6 panel layout (front view)
	const QMap<QString, QString> REPRESENTATION {
		{QStringLiteral("1"), QString()}, {QStringLiteral("2"), QStringLiteral("Single-line")},
		{QStringLiteral("4"), QStringLiteral("Overview")}, {QStringLiteral("6"), QStringLiteral("Panel layout")}};

	/// macro of a package file: the folder below "dxf" (dxf/<macro>/<representation>/...)
	QString macroOf(const QString &path)
	{
		const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
		for (int i = 0; i + 1 < parts.size(); ++i) {
			if (parts.at(i).compare(QLatin1String("dxf"), Qt::CaseInsensitive) == 0) return parts.at(i + 1);
		}
		return QString();
	}

	/// the article of a macro: the row whose order or type number is the macro name
	Article articleFor(const QList<Article> &articles, const QString &macro)
	{
		auto norm = [](QString s) { return s.remove(QLatin1Char(' ')).toUpper(); };
		const QString m = norm(macro);
		for (const Article &a : articles) {
			if (norm(a.value(QStringLiteral("Order number"))) == m
			    || norm(a.value(QStringLiteral("Type number"))) == m)
				return a;
		}
		for (const Article &a : articles) {
			const QString order = norm(a.value(QStringLiteral("Order number")));
			if (!order.isEmpty() && m.contains(order)) return a;
		}
		return articles.value(0);
	}

	/// file name without umlauts and special characters
	QString safe(QString name)
	{
		static const QList<QPair<QString, QString>> umlauts {
			{QStringLiteral("ä"), QStringLiteral("ae")}, {QStringLiteral("ö"), QStringLiteral("oe")},
			{QStringLiteral("ü"), QStringLiteral("ue")}, {QStringLiteral("Ä"), QStringLiteral("Ae")},
			{QStringLiteral("Ö"), QStringLiteral("Oe")}, {QStringLiteral("Ü"), QStringLiteral("Ue")},
			{QStringLiteral("ß"), QStringLiteral("ss")}};
		for (const auto &u : umlauts) name.replace(u.first, u.second);
		name.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._+-]+")), QStringLiteral("_"));
		while (name.startsWith(QLatin1Char('_'))) name.remove(0, 1);
		while (name.endsWith(QLatin1Char('_'))) name.chop(1);
		return name;
	}

	/**
		One folder or file name taken from imported data, made safe for
		exactly one path level: separators and reserved characters become
		"-"; empty, "." and ".." (a name of dots only) give an empty string,
		which the caller refuses.
	*/
	QString dataLevel(const QString &name)
	{
		static const QRegularExpression reserved(QStringLiteral("[<>:\"/\\\\|?*\\x00-\\x1f]"));
		static const QRegularExpression dots_only(QStringLiteral("^[.\\s]*$"));
		QString level = name;
		level.replace(reserved, QStringLiteral("-"));
		return dots_only.match(level).hasMatch() ? QString() : level;
	}

	/// @return whether @p path is @p root or lies below it (both clean, absolute)
	bool isInside(const QString &path, const QString &root)
	{
#ifdef Q_OS_WIN
		const Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
		const Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
		if (path.compare(root, cs) == 0) return true;
		const QString r = root.endsWith(QLatin1Char('/')) ? root : root + QLatin1Char('/');
		return path.startsWith(r, cs);
	}

	/**
		Folder chain with qet_directory files (display name per level).
		The names come from the imported data (commercialdata.csv, the part
		data of an .edz) or from the command line: a level that is empty or
		only dots ("." or "..") is refused, and so is a chain that would end
		outside @p base, before anything is written.
	*/
	bool ensureDirs(const QString &base, const QStringList &levels, QString *out, QString *error)
	{
		static const QRegularExpression reserved(QStringLiteral("[<>:\"/\\\\|?*\\x00-\\x1f]"));
		static const QRegularExpression dots_only(QStringLiteral("^[.\\s]*$"));
		QStringList folders;
		for (const QString &name : levels) {
			QString folder = name;
			folder.replace(reserved, QStringLiteral("-"));
			if (dots_only.match(folder).hasMatch()) {
				*error = QStringLiteral("Invalid folder name \"%1\": empty, \".\" or \"..\"").arg(name);
				return false;
			}
			folders << folder;
		}
		const QString root = QDir::cleanPath(QDir(base).absolutePath());
		const QString target = QDir::cleanPath(root + QLatin1Char('/') + folders.join(QLatin1Char('/')));
		if (target == root || !isInside(target, root)) {
			*error = QStringLiteral("The folder %1 lies outside the collection %2")
					 .arg(QDir::toNativeSeparators(target), QDir::toNativeSeparators(root));
			return false;
		}
		if (!QDir().mkpath(root)) {
			*error = QStringLiteral("Cannot create folder %1").arg(QDir::toNativeSeparators(root));
			return false;
		}
		// the collection itself may be reached through a link, a folder
		// below it must not lead elsewhere
		const QString canonical_root = QFileInfo(root).canonicalFilePath();
		QDir dir(root);
		for (int i = 0; i < folders.size(); ++i) {
			const QString &name = levels.at(i);
			const QString &folder = folders.at(i);
			if (!dir.mkpath(folder) || !dir.cd(folder)) {
				*error = QStringLiteral("Cannot create folder %1").arg(dir.filePath(folder));
				return false;
			}
			if (!isInside(QFileInfo(dir.absolutePath()).canonicalFilePath(), canonical_root)) {
				*error = QStringLiteral("The folder %1 lies outside the collection %2")
						 .arg(QDir::toNativeSeparators(dir.absolutePath()),
						      QDir::toNativeSeparators(root));
				return false;
			}
			QFile f(dir.filePath(QStringLiteral("qet_directory")));
			if (f.exists()) continue;
			QDomDocument doc;
			QDomElement root = doc.createElement(QStringLiteral("qet-directory"));
			QDomElement names = doc.createElement(QStringLiteral("names"));
			for (const QString &lang : {QStringLiteral("de"), QStringLiteral("en")}) {
				QDomElement n = doc.createElement(QStringLiteral("name"));
				n.setAttribute(QStringLiteral("lang"), lang);
				n.appendChild(doc.createTextNode(name));
				names.appendChild(n);
			}
			root.appendChild(names);
			doc.appendChild(root);
			if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
				*error = QStringLiteral("Cannot write %1").arg(f.fileName());
				return false;
			}
			f.write(doc.toString(4).toUtf8());
		}
		*out = dir.absolutePath();
		return true;
	}

	bool writeElement(const QDomDocument &doc, const QString &path, QString *error, int indent)
	{
		QFile file(path);
		if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
			*error = QStringLiteral("Cannot write %1").arg(path);
			return false;
		}
		file.write(doc.toString(indent).toUtf8());
		return true;
	}

	/// The packages are read into memory only, never unpacked to disk, so their
	/// entry names (EPLAN writes them with backslashes) need no checking
	/// beyond turning them into '/'-separated paths.
	bool readZip(const QString &path, Files *files, QString *error)
	{
		QFile f(path);
		if (!f.open(QIODevice::ReadOnly)) {
			*error = QStringLiteral("Cannot read %1").arg(path);
			return false;
		}
		const QByteArray bytes = f.readAll();
		mz_zip_archive zip;
		mz_zip_zero_struct(&zip);
		if (!mz_zip_reader_init_mem(&zip, bytes.constData(), size_t(bytes.size()), 0)) {
			*error = QStringLiteral("Not a zip archive: %1").arg(path);
			return false;
		}
		// unsigned 64 bit: a zip64 entry may claim any size, which must
		// neither wrap around nor turn negative before the budget is checked
		const quint64 budget = quint64(QetZip::MaxUncompressedSize);
		quint64 total = 0;
		const mz_uint count = mz_zip_reader_get_num_files(&zip);
		for (mz_uint i = 0; i < count && i < mz_uint(QetZip::MaxEntries); ++i) {
			mz_zip_archive_file_stat stat;
			if (!mz_zip_reader_file_stat(&zip, i, &stat) || stat.m_is_directory
			    || stat.m_is_encrypted || !stat.m_is_supported)
				continue;
			const quint64 claimed = quint64(stat.m_uncomp_size);
			if (claimed > budget - total) {
				*error = QStringLiteral("The archive is too large once unpacked");
				mz_zip_reader_end(&zip);
				return false;
			}
			total += claimed;
			size_t size = 0;
			void *data = mz_zip_reader_extract_to_heap(&zip, i, &size, 0);
			if (!data) continue;
			QString name = QString::fromUtf8(stat.m_filename);
			name.replace(QLatin1Char('\\'), QLatin1Char('/'));
			files->insert(name, QByteArray(static_cast<const char *>(data), qsizetype(size)));
			mz_free(data);
		}
		mz_zip_reader_end(&zip);
		return true;
	}

	bool readFiles(const QString &path, Files *files, QString *error)
	{
		if (QFileInfo(path).isDir()) {
			QDirIterator it(path, QDir::Files, QDirIterator::Subdirectories);
			const QDir root(path);
			while (it.hasNext()) {
				QFile f(it.next());
				if (f.open(QIODevice::ReadOnly))
					files->insert(root.relativeFilePath(f.fileName()), f.readAll());
			}
			return true;
		}
		return readZip(path, files, error);
	}

	/// The readme of the Data Portal says UCS-2; in practice UTF-8 or ANSI too.
	QString decodeCsv(const QByteArray &raw)
	{
		if (raw.startsWith("\xff\xfe") || raw.startsWith("\xfe\xff")) {
			QStringDecoder dec(raw.startsWith("\xff\xfe") ? QStringConverter::Utf16LE
								       : QStringConverter::Utf16BE);
			return dec(raw.mid(2));
		}
		QStringDecoder utf8(QStringConverter::Utf8);
		const QString text = utf8(raw);
		if (!utf8.hasError()) return text.startsWith(QChar(0xfeff)) ? text.mid(1) : text;
		QStringDecoder ansi("windows-1252");
		return ansi.isValid() ? QString(ansi(raw)) : QString::fromLatin1(raw);
	}

	/// rows of a comma-separated file with double-quoted fields
	QList<QStringList> parseCsv(const QString &text)
	{
		QList<QStringList> rows;
		QStringList row;
		QString field;
		bool quoted = false;
		for (int i = 0; i < text.size(); ++i) {
			const QChar c = text.at(i);
			if (quoted) {
				if (c == QLatin1Char('"')) {
					if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('"')) { field += c; ++i; }
					else quoted = false;
				} else {
					field += c;
				}
			} else if (c == QLatin1Char('"')) {
				quoted = true;
			} else if (c == QLatin1Char(',')) {
				row << field;
				field.clear();
			} else if (c == QLatin1Char('\n') || c == QLatin1Char('\r')) {
				if (c == QLatin1Char('\r') && i + 1 < text.size() && text.at(i + 1) == QLatin1Char('\n')) ++i;
				row << field;
				field.clear();
				if (!(row.size() == 1 && row.first().isEmpty())) rows << row;
				row.clear();
			} else {
				field += c;
			}
		}
		if (!field.isEmpty() || !row.isEmpty()) { row << field; rows << row; }
		return rows;
	}

	/// every article of the package (one per data row of commercialdata.csv)
	bool readPartData(const Files &files, QList<Article> *articles, QString *error)
	{
		const auto csv = std::find_if(files.keyBegin(), files.keyEnd(), [](const QString &n) {
			return n.endsWith(QLatin1String("commercialdata.csv"), Qt::CaseInsensitive);
		});
		if (csv == files.keyEnd()) {
			*error = QStringLiteral("No commercialdata.csv: not an EPLAN Data Portal DXF package");
			return false;
		}
		QList<QStringList> rows;
		for (const QStringList &r : parseCsv(decodeCsv(files.value(*csv)))) {
			if (!r.isEmpty() && !r.first().startsWith(QLatin1Char('#'))) rows << r;
		}
		if (rows.size() < 2) {
			*error = QStringLiteral("commercialdata.csv holds no part");
			return false;
		}
		for (int r = 1; r < rows.size(); ++r) {
			Article a;
			for (int i = 0; i < rows.at(0).size() && i < rows.at(r).size(); ++i)
				a.insert(rows.at(0).at(i), rows.at(r).at(i));
			articles->append(a);
		}
		return true;
	}

	/// first letters of the EPLAN device tag ("-KF1" -> "KF")
	QString codeLetters(const QString &device)
	{
		static const QRegularExpression re(QStringLiteral("^-?([A-Z]+)"));
		const auto m = re.match(device);
		return m.hasMatch() ? m.captured(1) : QStringLiteral("A");
	}

	double round1(double v) { return std::nearbyint(v * 10) / 10; }

	/// top left to bottom right
	void sortPins(QVector<EplanDxfPin> &pins)
	{
		std::stable_sort(pins.begin(), pins.end(), [](const EplanDxfPin &a, const EplanDxfPin &b) {
			const double ya = round1(a.pos.y()), yb = round1(b.pos.y());
			return ya != yb ? ya > yb : round1(a.pos.x()) < round1(b.pos.x());
		});
	}

	/// the largest Data/part.json read from a .wspak (a real one has a few KB)
	constexpr qint64 MaxPartJsonSize = 4 * 1024 * 1024;

	/// part data of a WSCAD Universe package (.wspak: a zip with "ws" in front, Data/part.json);
	/// its offsets count from the start of the file, prefix included, so it is read as it is
	QMap<QString, QString> wspakInfo(const QString &path)
	{
		QMap<QString, QString> out;
		QFile f(path);
		if (!f.open(QIODevice::ReadOnly)) return out;
		const QByteArray bytes = f.readAll();
		mz_zip_archive zip;
		mz_zip_zero_struct(&zip);
		if (!mz_zip_reader_init_mem(&zip, bytes.constData(), size_t(bytes.size()), 0)) return out;
		// WSCAD writes the entry names with backslashes ("Data\part.json")
		size_t size = 0;
		void *data = nullptr;
		for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&zip) && !data; ++i) {
			mz_zip_archive_file_stat stat;
			if (!mz_zip_reader_file_stat(&zip, i, &stat) || stat.m_is_directory) continue;
			const QString name = QString::fromUtf8(stat.m_filename).replace(QLatin1Char('\\'), QLatin1Char('/'));
			if (name.compare(QLatin1String("Data/part.json"), Qt::CaseInsensitive) != 0) continue;
				// the size the archive declares, before anything is unpacked: a
				// real part.json has a few KB, a crafted one could ask for GBs
			if (stat.m_uncomp_size > quint64(MaxPartJsonSize)) break;
			data = mz_zip_reader_extract_to_heap(&zip, i, &size, 0);
		}
		if (data && size <= size_t(MaxPartJsonSize)) {
			const QJsonObject o = QJsonDocument::fromJson(
				QByteArray(static_cast<const char *>(data), qsizetype(size))).object();
			out.insert(QStringLiteral("manufacturer"), o.value(QStringLiteral("manufacturerName")).toString());
			out.insert(QStringLiteral("order"), o.value(QStringLiteral("number")).toString());
			out.insert(QStringLiteral("type"), o.value(QStringLiteral("typeName")).toString());
			// the translated name in English, else German, else the first description
			const QJsonObject names = o.value(QStringLiteral("translateName")).toObject();
			QString name = names.value(QStringLiteral("En")).toString();
			if (name.isEmpty()) name = names.value(QStringLiteral("De")).toString();
			if (name.isEmpty()) name = o.value(QStringLiteral("descriptionOne")).toString();
			out.insert(QStringLiteral("description"), name);
		}
		if (data) mz_free(data);
		mz_zip_reader_end(&zip);
		return out;
	}

	/// EPLAN cross references ("/7.1") and page marks ("1/2") do not belong in a symbol
	QVector<EplanDxfText> withoutXrefs(const QVector<EplanDxfText> &texts)
	{
		static const QRegularExpression xref(
			QStringLiteral("^(?:/\\d+(?:\\.\\d+)?|\\d+/\\d+)$"));
		QVector<EplanDxfText> out;
		for (const EplanDxfText &t : texts) {
			if (!xref.match(t.text.trimmed()).hasMatch()) out << t;
		}
		return out;
	}

	QString symbolName(const QMap<QString, QString> &art, const QString &var, const QString &repr,
			   const QVector<EplanDxfPin> &pins, int variant_count)
	{
		QString type = art.value(QStringLiteral("Type number"));
		if (type.isEmpty()) type = art.value(QStringLiteral("Order number"));
		QStringList parts {type};
		if (!REPRESENTATION.value(repr).isEmpty()) parts << REPRESENTATION.value(repr);
		QStringList funcs;
		for (const EplanDxfPin &p : pins) {
			if (!p.function.isEmpty()) funcs << p.function;
		}
		if (variant_count > 1 && !funcs.isEmpty())
			parts << (funcs.size() > 1 ? funcs.first() + QLatin1Char('-') + funcs.last() : funcs.first());
		if (variant_count > 1) parts << QStringLiteral("(%1%2)").arg(var, repr);
		return parts.join(QLatin1Char(' '));
	}

	/// name after the function of a device part, e.g. "CPU 1212FC Inputs + Supply"
	QString partName(const QString &base, const QVector<EplanDxfPin> &pins)
	{
		auto anyFunc = [&](const QStringList &prefixes) {
			return std::any_of(pins.cbegin(), pins.cend(), [&](const EplanDxfPin &p) {
				return std::any_of(prefixes.cbegin(), prefixes.cend(),
						   [&](const QString &x) { return p.function.startsWith(x); });
			});
		};
		QStringList labels;
		if (anyFunc({QStringLiteral("DI")})) labels << QStringLiteral("Inputs");
		if (anyFunc({QStringLiteral("DQ"), QStringLiteral("DO")})) labels << QStringLiteral("Outputs");
		if (anyFunc({QStringLiteral("AI")})) labels << QStringLiteral("Analog inputs");
		if (anyFunc({QStringLiteral("AQ")})) labels << QStringLiteral("Analog outputs");
		if (std::any_of(pins.cbegin(), pins.cend(),
				[](const EplanDxfPin &p) { return p.name.startsWith(QLatin1String("X1P")); }))
			labels << QStringLiteral("PROFINET");
		static const QRegularExpression digits(QStringLiteral("^[0-9]+"));
		if (std::any_of(pins.cbegin(), pins.cend(), [](const EplanDxfPin &p) {
			    const QString f = QString(p.function).remove(digits);
			    return f == QLatin1String("L+") || f == QLatin1String("M");
		    }))
			labels << QStringLiteral("Supply");
		return labels.isEmpty() ? base : base + QLatin1Char(' ') + labels.join(QStringLiteral(" + "));
	}
}

QString EplanPartImporter::manufacturerName(const QString &name)
{
	static const QMap<QString, QString> map {
		{QStringLiteral("Weidmueller"), QStringLiteral("Weidmüller")},
		{QStringLiteral("WEI"), QStringLiteral("Weidmüller")},
		{QStringLiteral("SIE"), QStringLiteral("Siemens")},
		{QStringLiteral("BEC"), QStringLiteral("Beckhoff")},
		{QStringLiteral("WAGO"), QStringLiteral("WAGO")},
		{QStringLiteral("ETN"), QStringLiteral("Eaton")}};
	return map.value(name, name);
}

/**
	@param macro the article of this macro; empty: the first article
	@return its commercialdata.csv columns, plus "Articles": the order
	numbers of all articles of the package, comma-separated
*/
QMap<QString, QString> EplanPartImporter::packageInfo(const QString &path, QString *error,
						      const QString &macro)
{
	Files files;
	QList<Article> articles;
	QString err;
	if (!readFiles(path, &files, &err) || !readPartData(files, &articles, &err)) {
		if (error) *error = err;
		return {};
	}
	Article a = articleFor(articles, macro);
	QStringList orders;
	for (const Article &x : std::as_const(articles)) orders << x.value(QStringLiteral("Order number"));
	a.insert(QStringLiteral("Articles"), orders.join(QStringLiteral(", ")));
	return a;
}

/**
	Import every variant of an EPLAN Data Portal DXF package.
	@param category folder below the manufacturer; empty: the product group
*/
bool EplanPartImporter::importPackage(const QString &path, const QString &category,
				      const QString &collection_dir)
{
	clear();

	Files files;
	QList<Article> articles;
	if (!readFiles(path, &files, &m_error) || !readPartData(files, &articles, &m_error)) return false;

	// a package may hold several articles, one dxf/<macro>/ folder each
	struct Variant { QString macro, var, repr; QByteArray data; };
	QVector<Variant> variants;
	QMap<QString, int> per_macro;  // variants of one representation of one article
	static const QRegularExpression dxf_name(QStringLiteral("_([A-Z])(\\d+)\\.dxf$"),
						 QRegularExpression::CaseInsensitiveOption);
	for (auto it = files.cbegin(); it != files.cend(); ++it) {
		const auto m = dxf_name.match(it.key());
		if (!m.hasMatch() || !REPRESENTATION.contains(m.captured(2))) continue;
		const QString macro = macroOf(it.key());
		variants.append({macro, m.captured(1).toUpper(), m.captured(2), it.value()});
		++per_macro[macro + QLatin1Char('/') + m.captured(2)];
	}
	if (variants.isEmpty()) {
		m_error = QStringLiteral("The package holds no schematic DXF");
		return false;
	}

	for (const Variant &v : std::as_const(variants)) {
		const Article art = articleFor(articles, v.macro);
		const QString full = art.value(QStringLiteral("Manufacturer (full name)"));
		const QString manufacturer = EplanPartImporter::manufacturerName(
			full.isEmpty() ? QStringLiteral("Unknown") : full);
		QString type = art.value(QStringLiteral("Type number"));
		if (type.isEmpty()) type = art.value(QStringLiteral("Order number"));
		if (type.isEmpty()) type = v.macro;
		QString descr = art.value(QStringLiteral("Description 2"));
		if (descr.isEmpty()) descr = art.value(QStringLiteral("Description 1"));
		if (descr.isEmpty()) descr = type;
		descr = descr.replace(QRegularExpression(QStringLiteral("\\s*,\\s+")), QStringLiteral(" ")).trimmed();
		QString folder_category = category;
		if (folder_category.isEmpty()) folder_category = art.value(QStringLiteral("Product group"));
		if (folder_category.isEmpty()) folder_category = QStringLiteral("General");

		QString folder;
		if (!ensureDirs(collection_dir, {manufacturer, folder_category, type}, &folder, &m_error))
			return false;

		// overview, single-line and panel layout drawings are graphics only
		if (!m_graphics && v.repr != QLatin1String("1")) {
			m_messages << QStringLiteral("%1 %2%3: drawing only, skipped (manufacturer graphics off)")
					      .arg(type, v.var, v.repr);
			continue;
		}
		EplanDxfReader reader;
		if (!reader.read(v.data)) {
			m_messages << QStringLiteral("%1 %2%3: %4").arg(type, v.var, v.repr, reader.errorString());
			continue;
		}
		EplanSymbolData data;
		data.lines = reader.lines();
		// EPLAN black-box frames (SPECIAL symbol 14) are kept apart by the reader;
		// in a package every DXF is one element, so its frames are drawn as they are
		for (const QRectF &bx : reader.boxes()) {
			data.lines << QLineF(bx.topLeft(), bx.topRight()) << QLineF(bx.topRight(), bx.bottomRight())
				   << QLineF(bx.bottomRight(), bx.bottomLeft()) << QLineF(bx.bottomLeft(), bx.topLeft());
		}
		data.circles = reader.circles();
		data.texts = withoutXrefs(reader.texts());
		data.pins = reader.pins();
		data.fields = reader.fields();
		// a schematic symbol needs its terminals; overview, single-line and
		// panel layout drawings are of use as graphics alone
		if (data.pins.isEmpty() && (v.repr == QLatin1String("1") || data.lines.isEmpty())) {
			m_messages << QStringLiteral("%1 %2%3: no terminals, skipped").arg(type, v.var, v.repr);
			continue;
		}
		sortPins(data.pins);
		const QString name = symbolName(art.isEmpty() ? Article {{QStringLiteral("Type number"), type}} : art,
						 v.var, v.repr, data.pins, per_macro.value(v.macro + QLatin1Char('/') + v.repr));
		const QVector<QPair<QString, QString>> info {
			{QStringLiteral("manufacturer"), manufacturer},
			{QStringLiteral("manufacturer_reference"), art.value(QStringLiteral("Order number"))},
			{QStringLiteral("designation"), type},
			{QStringLiteral("description"), descr},
			{QStringLiteral("label"), QLatin1Char('-') + codeLetters(reader.deviceTag())}};
		QDomDocument doc = EplanElementBuilder::build(
			shape(data), {{QStringLiteral("de"), name}, {QStringLiteral("en"), name}}, info);
		const QString out = QDir(folder).filePath(safe(name) + QStringLiteral(".elmt"));
		const Stored stored = store(doc, out);
		if (stored == Stored::Failed) return false;
		if (stored == Stored::Written)
			m_messages << QStringLiteral("%1: %2 terminals").arg(name).arg(data.pins.size());
	}
	if (m_written.isEmpty() && m_kept.isEmpty()) {
		m_error = QStringLiteral("No element could be built from the package");
		return false;
	}
	return finish();
}

/**
	Import a single EPLAN DXF. Each black-box frame becomes an element of its
	own; a drawing without frames becomes one element.
	@param edz_path optional EPLAN part (.edz) with the part data
*/
bool EplanPartImporter::importDxf(const QString &dxf_path, const QString &edz_path,
				  const QString &manufacturer, const QString &category,
				  const QString &type, const QString &collection_dir)
{
	clear();

	QFile f(dxf_path);
	if (!f.open(QIODevice::ReadOnly)) {
		m_error = QStringLiteral("Cannot read %1").arg(dxf_path);
		return false;
	}
	EplanDxfReader reader;
	if (!reader.read(f.readAll())) {
		m_error = reader.errorString();
		return false;
	}

	QString name = type, type_nr = type, order_nr;
	EdzPart part;
	bool has_part = false;
	if (!edz_path.isEmpty()) {
		EdzArchive archive;
		if (!archive.extract(edz_path) || !(has_part = part.parse(archive.partXmlPath()))) {
			m_messages << QStringLiteral("No part data from %1").arg(QFileInfo(edz_path).fileName());
		} else {
			// EPLAN multilingual text: "??_??@{{text}};de_DE@text;..."
			static const QRegularExpression braces(QStringLiteral("\\{\\{(.*?)\\}\\}"));
			static const QRegularExpression lang(QStringLiteral("@([^;]*);"));
			const QString descr = part.description();
			auto m = braces.match(descr);
			if (!m.hasMatch()) m = lang.match(descr);
			name = m.hasMatch() ? m.captured(1) : descr;
			name.replace(QRegularExpression(QStringLiteral("\\s*,\\s*")), QStringLiteral(" "));
			name = name.remove(QStringLiteral("SIMATIC ")).trimmed();
			if (name.isEmpty()) name = type;
			if (!part.typeNumber().isEmpty()) type_nr = part.typeNumber();
			order_nr = part.orderNumber();
		}
	}
	const QString device = reader.deviceTag();
	const QVector<QPair<QString, QString>> info {
		{QStringLiteral("manufacturer"), manufacturer},
		{QStringLiteral("manufacturer_reference"), order_nr.isEmpty() ? type : order_nr},
		{QStringLiteral("designation"), type_nr},
		{QStringLiteral("description"), name},
		{QStringLiteral("label"), QLatin1Char('-') + (device.isEmpty() ? QStringLiteral("KF")
									       : codeLetters(device))}};

	QString folder;
	if (!ensureDirs(collection_dir, {manufacturer, category, type}, &folder, &m_error)) return false;

	auto write = [&](const EplanSymbolData &data, const QString &element_name) {
		QDomDocument doc = EplanElementBuilder::build(
			shape(data), {{QStringLiteral("de"), element_name}, {QStringLiteral("en"), element_name}}, info);
		const QString out = QDir(folder).filePath(safe(element_name) + QStringLiteral(".elmt"));
		const Stored stored = store(doc, out);
		if (stored == Stored::Failed) return false;
		if (stored == Stored::Written)
			m_messages << QStringLiteral("%1: %2 terminals").arg(element_name).arg(data.pins.size());
		return true;
	};

	QVector<QRectF> boxes = reader.boxes();
	if (boxes.isEmpty()) {
		EplanSymbolData data;
		data.lines = reader.lines();
		data.circles = reader.circles();
		data.texts = withoutXrefs(reader.texts());
		data.pins = reader.pins();
		data.fields = reader.fields();
		// without connection points the drawing is still of use as a graphic
		// (overview, panel layout)
		if (data.pins.isEmpty() && data.lines.isEmpty()) {
			m_error = QStringLiteral("The DXF holds neither EPLAN connection points nor a drawing");
			return false;
		}
		if (data.pins.isEmpty() && !m_graphics) {
			m_error = QStringLiteral("The DXF holds no EPLAN connection points: its drawing "
						 "alone is imported only with the manufacturer graphics");
			return false;
		}
		sortPins(data.pins);
		// a drawing without connection points is a view of the device (a
		// manufacturer's front view), named like the panel layout of an
		// EPLAN macro
		return write(data, data.pins.isEmpty() ? QStringLiteral("%1 Panel layout").arg(type)
							 : partName(type, data.pins));
	}

	std::sort(boxes.begin(), boxes.end(), [](const QRectF &a, const QRectF &b) {
		if (a.left() != b.left()) return a.left() < b.left();
		if (a.top() != b.top()) return a.top() < b.top();
		if (a.right() != b.right()) return a.right() < b.right();
		return a.bottom() < b.bottom();
	});
	for (const QRectF &bx : std::as_const(boxes)) {
		// QRectF top() is the smaller y, here the lower edge (y up)
		const double x0 = bx.left(), y0 = bx.top(), x1 = bx.right(), y1 = bx.bottom();
		auto inside = [&](const QPointF &p) {
			return x0 - 0.5 <= p.x() && p.x() <= x1 + 0.5 && y0 - 0.5 <= p.y() && p.y() <= y1 + 0.5;
		};
		EplanSymbolData data;
		for (const EplanDxfPin &p : reader.pins()) {
			if (inside(p.pos)) data.pins << p;
		}
		if (data.pins.isEmpty()) continue;
		std::stable_sort(data.pins.begin(), data.pins.end(),
				 [](const EplanDxfPin &a, const EplanDxfPin &b) { return a.pos.y() > b.pos.y(); });
		// shorten the frame below the last terminal
		double lowest = data.pins.first().pos.y();
		for (const EplanDxfPin &p : std::as_const(data.pins)) lowest = qMin(lowest, p.pos.y());
		const double bottom = qMax(lowest - 8, y0);
		for (const QLineF &l : reader.modelLines()) {
			if (!inside(l.p1()) || !inside(l.p2())) continue;
			const double lx0 = qMin(l.x1(), l.x2()), lx1 = qMax(l.x1(), l.x2());
			const double ly0 = qMin(l.y1(), l.y2());
			// the old frame goes: it is drawn anew below
			if (ly0 >= bottom - 0.5 && !(lx0 > x1 - 0.5 || lx1 < x0 + 0.5 || ly0 > y1 - 0.5))
				data.lines << l;
		}
		data.lines << QLineF(x0, y1, x1, y1) << QLineF(x1, y1, x1, bottom)
			   << QLineF(x1, bottom, x0, bottom) << QLineF(x0, bottom, x0, y1);
		for (const auto &c : reader.modelCircles()) {
			if (inside(c.first) && c.first.y() >= bottom) data.circles << c;
		}
		for (const EplanDxfText &t : reader.texts()) {
			if (!t.tag.isEmpty() || !inside(t.insert) || t.insert.y() < bottom) continue;
			EplanDxfText plain;  // left on its insertion point, as the frame is redrawn
			plain.text = t.text;
			plain.anchor = t.insert;
			data.texts << plain;
		}
		if (!write(data, partName(type, data.pins))) return false;
	}
	if (m_written.isEmpty() && m_kept.isEmpty()) {
		m_error = QStringLiteral("No black-box part of the DXF has connection points");
		return false;
	}
	return finish();
}

/**
	Import an AutoCAD DWG drawing as an element, e.g. the "Download DWG" of
	WSCAD Universe: the block inserted in model space with its connection
	stubs as terminals. By default the element gets the generic symbol of
	these terminals; the drawing itself, and a drawing without terminals
	(a panel layout view), only with the manufacturer graphics.
	@param wspak_path optional WSCAD Universe package (.wspak) with the part
	data; manufacturer and type are taken from it where not given
*/
bool EplanPartImporter::importDwg(const QString &dwg_path, const QString &wspak_path,
				  const QString &manufacturer, const QString &category,
				  const QString &type, const QString &collection_dir)
{
	clear();

	QFile f(dwg_path);
	if (!f.open(QIODevice::ReadOnly)) {
		m_error = QStringLiteral("Cannot read %1").arg(dwg_path);
		return false;
	}
	DwgReader reader;
	if (!reader.read(f.readAll())) {
		m_error = reader.errorString();
		return false;
	}
	const QMap<QString, QString> part = wspak_path.isEmpty() ? QMap<QString, QString>() : wspakInfo(wspak_path);
	if (!wspak_path.isEmpty() && part.isEmpty())
		m_messages << QStringLiteral("No part data from %1").arg(QFileInfo(wspak_path).fileName());
	const QString maker = manufacturer.isEmpty() ? part.value(QStringLiteral("manufacturer")) : manufacturer;
	const QString type_nr = type.isEmpty() ? part.value(QStringLiteral("type")) : type;
	if (maker.isEmpty() || type_nr.isEmpty()) {
		m_error = QStringLiteral("A DWG needs the manufacturer and the type (or a .wspak with the part data)");
		return false;
	}

	EplanSymbolData data;
	data.pins = reader.pins();
	// a schematic: WSCAD draws on a 5 mm grid, 5 mm -> 10 px keeps the terminals on the QET grid;
	// a layout view (no terminals): the scale of the EPLAN layout macros, so devices side by side
	// in a panel layout are true to each other in size
	data.scale = data.pins.isEmpty() ? 2.5 : 2.0;
	data.pin_fields = false;                          // the drawing names each terminal's function itself
	data.lines = reader.lines();
	data.circles = reader.circles();
	// the device tag ("-K") is the element label, placeholders ("...") stay empty
	QString letters = QStringLiteral("A");
	static const QRegularExpression tag(QStringLiteral("^-([A-Z]{1,3})$"));
	for (const EplanDxfText &t : reader.texts()) {
		const QString s = t.text.trimmed();
		const auto m = tag.match(s);
		if (m.hasMatch()) { letters = m.captured(1); continue; }
		if (s == QLatin1String("...") || s == QStringLiteral("…")) continue;
		data.texts << t;
	}
	// a view without terminals is nothing but the manufacturer's drawing
	if (data.pins.isEmpty() && !m_graphics) {
		m_error = QStringLiteral("The DWG holds no terminals: its drawing alone is imported "
					 "only with the manufacturer graphics");
		return false;
	}
	const QString kind = data.pins.isEmpty() ? QStringLiteral("Panel layout") : QStringLiteral("Schematic");
	const QString element_name = type_nr + QLatin1Char(' ') + kind;
	const QString description = part.value(QStringLiteral("description"), reader.blockName());
	const QVector<QPair<QString, QString>> info {
		{QStringLiteral("manufacturer"), maker},
		{QStringLiteral("manufacturer_reference"), part.value(QStringLiteral("order"))},
		{QStringLiteral("designation"), type_nr},
		{QStringLiteral("description"), description},
		{QStringLiteral("label"), QLatin1Char('-') + letters}};
	data.source = QStringLiteral("DWG %1 (%2)").arg(QFileInfo(dwg_path).fileName(), reader.version());

	QString folder;
	if (!ensureDirs(collection_dir, {maker, category, type_nr}, &folder, &m_error)) return false;
	QDomDocument doc = EplanElementBuilder::build(
		shape(data), {{QStringLiteral("de"), element_name}, {QStringLiteral("en"), element_name}}, info);
	const QString out = QDir(folder).filePath(safe(element_name) + QStringLiteral(".elmt"));
	const Stored stored = store(doc, out);
	if (stored == Stored::Failed) return false;
	if (stored == Stored::Written)
		m_messages << QStringLiteral("%1: %2 terminals").arg(element_name).arg(data.pins.size());
	return finish();
}

/// part data of a WSCAD Universe package, for the dialog
QMap<QString, QString> EplanPartImporter::wspakPartInfo(const QString &path)
{
	return wspakInfo(path);
}

bool EplanPartImporter::importEdz(const QString &edz_path, const QString &manufacturer,
				  const QString &category, const QString &type,
				  const QString &collection_dir)
{
	clear();
	QString folder;
	if (!ensureDirs(collection_dir, {manufacturer, category, type}, &folder, &m_error)) return false;
	EdzImporter importer;
	QDomDocument generic;
	QString generic_name;
	if (!importer.build(edz_path, &generic, &generic_name)) {
		m_error = importer.errorString();
		return false;
	}
	if (store(generic, QDir(folder).filePath(generic_name), 0) == Stored::Failed) return false;

	// The EDZ may carry the manufacturer's EPLAN macro: its connection
	// points and PLC channels give an element of their own next to the one
	// built from the part data above -- a generic symbol, or the drawing
	// of the macro where manufacturer graphics are on
	EdzArchive archive;
	if (!archive.extract(edz_path)) return finish();
	EdzPart part;
	const bool has_part = part.parse(archive.partXmlPath());
	QStringList emas;
	for (QDirIterator it(archive.extractedDir(), {QStringLiteral("*.ema")}, QDir::Files,
			     QDirIterator::Subdirectories);
	     it.hasNext();)
		emas << it.next();
	// 3D macros first: where a macro of the same name without "_3D" exists,
	// its schematic is written last and stays
	std::sort(emas.begin(), emas.end(), [](const QString &a, const QString &b) {
		const bool a3 = a.contains(QStringLiteral("_3D"), Qt::CaseInsensitive);
		const bool b3 = b.contains(QStringLiteral("_3D"), Qt::CaseInsensitive);
		return a3 != b3 ? a3 : a < b;
	});
	// An EDZ may hold the macros of accessories as well (the base unit of an
	// ET 200SP module, 3D macros with a schematic of their own): only the
	// macro of the part itself is "<type> Schematic", the others are named
	// after their file, so that they do not overwrite each other.
	auto key = [](const QString &s) {
		return s.toUpper().remove(QRegularExpression(QStringLiteral("[^A-Z0-9]")));
	};
	auto own = [&](const QString &ema) {
		const QString base = QFileInfo(ema).completeBaseName()
					     .remove(QRegularExpression(QStringLiteral("_[23]D_?$"),
									QRegularExpression::CaseInsensitiveOption));
		// "3RM10xx-1xx04": a lower-case x stands for any character
		QString wild;
		for (const QChar c : base)
			if (c == QLatin1Char('x')) wild += QLatin1Char('.');
			else if (c.isLetterOrNumber()) wild += QRegularExpression::escape(QString(c.toUpper()));
		const QRegularExpression match(QStringLiteral("^") + wild);
		for (const QString &id : {type, has_part ? part.orderNumber() : QString(),
					  has_part ? part.typeNumber() : QString()})
			if (!key(id).isEmpty() && (match.match(key(id)).hasMatch() || key(base).startsWith(key(id))))
				return true;
		return false;
	};
	int schematics = 0;
	for (const QString &ema : std::as_const(emas))
		if (EplanMacroReader::variantCount(ema) > 0) ++schematics;
	for (const QString &ema : std::as_const(emas)) {
		const QString owner = schematics <= 1 || own(ema)
			? type
			: QFileInfo(ema).completeBaseName().remove(
				  QRegularExpression(QStringLiteral("_[23]D_?$"), QRegularExpression::CaseInsensitiveOption));
		// the 2D panel layout (front view) may sit in its own macro
		// ("<type>_2D.ema") or next to the schematic in the same one
		EplanMacroReader layout;
		const bool has_layout = layout.readLayout(ema);
		if (has_layout && !m_graphics) {
			m_messages << QStringLiteral("%1: panel layout skipped (manufacturer graphics off)")
					      .arg(QFileInfo(ema).fileName());
		}
		{
			if (has_layout && m_graphics) {
				const EplanSymbolData data = layout.symbol();
				const QString element_name = QStringLiteral("%1 Panel layout").arg(owner);
				const QVector<QPair<QString, QString>> info {
					{QStringLiteral("manufacturer"), manufacturer},
					{QStringLiteral("manufacturer_reference"), has_part ? part.orderNumber() : type},
					{QStringLiteral("designation"), has_part && !part.typeNumber().isEmpty() ? part.typeNumber() : type},
					{QStringLiteral("description"), layout.description()}};
				QDomDocument doc = EplanElementBuilder::build(
					data, {{QStringLiteral("de"), element_name}, {QStringLiteral("en"), element_name}}, info);
				const QString out = QDir(folder).filePath(safe(element_name) + QStringLiteral(".elmt"));
				const Stored stored = store(doc, out);
				if (stored == Stored::Failed) return false;
				if (stored == Stored::Written) {
					m_messages << QStringLiteral("%1: panel layout from the EPLAN macro (%2 lines)")
							      .arg(element_name).arg(data.lines.size());
					if (!layout.skipped().isEmpty())
						m_messages << QStringLiteral("not taken over: %1").arg(layout.skipped().join(QStringLiteral(", ")));
				}
			}
		}
		// every multi-line variant: A is the device as a whole and keeps the
		// plain name, B, C ... show parts of it (power supply, rack layout)
		const int variants = qMax(1, EplanMacroReader::variantCount(ema));
		for (int index = 0; index < variants; ++index) {
			EplanMacroReader reader;
			if (!reader.read(ema, index)) {
				if (!has_layout && index == 0)
					m_messages << QStringLiteral("%1: %2").arg(QFileInfo(ema).fileName(), reader.errorString());
				continue;
			}
			EplanSymbolData data = reader.symbol();
			sortPins(data.pins);
			// a variant without terminals is a drawing only
			if (!m_graphics && data.pins.isEmpty()) continue;
			data = shape(data);
			const QString letters = reader.deviceLetters();
			const QVector<QPair<QString, QString>> info {
				{QStringLiteral("manufacturer"), manufacturer},
				{QStringLiteral("manufacturer_reference"), has_part ? part.orderNumber() : QString()},
				{QStringLiteral("designation"), has_part && !part.typeNumber().isEmpty() ? part.typeNumber() : type},
				{QStringLiteral("description"), reader.description()},
				{QStringLiteral("label"), QLatin1Char('-') + (letters.isEmpty() ? QStringLiteral("K") : letters)}};
			QString element_name = QStringLiteral("%1 Schematic").arg(owner);
			if (index > 0) {
				element_name += QLatin1Char(' ') + (index < 26 ? QString(QChar('A' + index)) : QString::number(index + 1));
				QString what = reader.variantName().simplified();
				if (what.size() > 40) what = what.left(39) + QChar(0x2026);
				if (!what.isEmpty() && what != reader.description()) element_name += QStringLiteral(" (%1)").arg(what);
			}
			QDomDocument doc = EplanElementBuilder::build(
				data, {{QStringLiteral("de"), element_name}, {QStringLiteral("en"), element_name}}, info);
			// the channels the macro defines (a single one is a channel macro
			// or a signalling contact, not an I/O module)
			const QVector<PlcChannels::Channel> channels =
				PlcChannels::fromMacro(data.pins, EplanElementBuilder::terminalNames(data.pins));
			if (channels.size() >= 2) PlcChannels::setChannels(doc, channels);
			const QString out = QDir(folder).filePath(safe(element_name) + QStringLiteral(".elmt"));
			const Stored stored = store(doc, out);
			if (stored == Stored::Failed) return false;
			if (stored == Stored::Kept) continue;
			m_from_macro.removeAll(out);
			m_messages << (m_graphics ? QStringLiteral("%1: %2 terminals, drawing from the EPLAN macro")
						  : QStringLiteral("%1: %2 terminals from the EPLAN macro, generic symbol"))
					      .arg(element_name).arg(data.pins.size());
			if (channels.size() >= 2) {
				m_from_macro << out;
				m_messages << QStringLiteral("%1: PLC module with %2 channels (%3..%4) from the EPLAN macro")
						      .arg(QFileInfo(out).fileName()).arg(channels.size())
						      .arg(channels.first().name, channels.last().name);
			}
			if (!reader.skipped().isEmpty())
				m_messages << QStringLiteral("not taken over: %1").arg(reader.skipped().join(QStringLiteral(", ")));
		}
	}
	return finish();
}

/// "Phoenix Contact GmbH & Co. KG" -> "Phoenix Contact": the folder name of a manufacturer
QString EplanPartImporter::shortManufacturer(const QString &name)
{
	QString s = manufacturerName(name.simplified());
	static const QRegularExpression legal(QStringLiteral(
		"(,|\\s+(GmbH|AG|SE|KG|KGaA|mbH|Inc\\.?|Ltd\\.?|LLC|Corp\\.?|S\\.A\\.|S\\.p\\.A\\.|B\\.V\\.|e\\.K\\.|&\\s*Co\\.?)(\\s|$)).*$"),
		QRegularExpression::CaseInsensitiveOption);
	const QString cut = s.remove(legal).trimmed();
	return cut.isEmpty() ? name.simplified() : cut;
}

/**
	Import the part of an Asset Administration Shell package (.aasx, IEC
	63278 / IDTA). Always: manufacturer, order and type number and the
	designation from the Digital Nameplate, written with the values of all
	submodels and the license information of the package as a JSON summary
	<raw folder>/<maker>/<order>/aasx.json. Only on request (@p options):
	the element from an EPLAN part (.edz) the package carries, else from a
	DXF or DWG of it; the STEP model into <3D folder>/<maker>/<order>.stp
	and the documents and other files into <raw folder>/<maker>/<order>/.
	The raw and 3D folders are "manufacturer_data" and "3D" next to the
	collection folder imported into.
*/
bool EplanPartImporter::importAasx(const QString &aasx_path, const QString &category,
				   const QString &collection_dir, const AasxImportOptions &options)
{
	clear();
	AasxPackage package;
	if (!package.open(aasx_path)) {
		m_error = package.errorString();
		return false;
	}
	const QString maker = shortManufacturer(package.manufacturer());
	const QString order = package.orderNumber();
	const QString type_nr = package.typeNumber().isEmpty() ? order : package.typeNumber();
	if (maker.isEmpty() || type_nr.isEmpty()) {
		m_error = QStringLiteral("%1: the Digital Nameplate names no manufacturer or no order/type number")
				  .arg(QFileInfo(aasx_path).fileName());
		return false;
	}
	const QString key = safe(order.isEmpty() ? type_nr : order);
		// the manufacturer and the key name folders of the raw and 3D data:
		// from the package, so "." / ".." and separators are refused
	const QString maker_folder = dataLevel(maker);
	if (maker_folder.isEmpty() || dataLevel(key).isEmpty()) {
		m_error = QStringLiteral("%1: the Digital Nameplate gives no usable folder name (%2 / %3)")
				  .arg(QFileInfo(aasx_path).fileName(), maker, key);
		return false;
	}

		// the files of the package, unpacked: EDZ, DXF, DWG for the element,
		// STEP for the 3D folder, all of them for the raw folder
	QTemporaryDir tmp;
	if (!tmp.isValid()) {
		m_error = QStringLiteral("Cannot create a temporary folder");
		return false;
	}
		// next to the collection imported into (which need not exist yet)
	const QDir beside(QFileInfo(QDir::cleanPath(QDir(collection_dir).absolutePath())).absolutePath());
	const QString raw_base = beside.filePath(QStringLiteral("manufacturer_data"));
	const QString model_base = beside.filePath(QStringLiteral("3D"));
	const QString raw = QDir::cleanPath(QDir(raw_base).filePath(maker_folder + QLatin1Char('/') + key));
	const QString model = QDir::cleanPath(QDir(model_base).filePath(maker_folder + QLatin1Char('/') + key
									+ QStringLiteral(".stp")));
	if (!isInside(raw, QDir::cleanPath(raw_base)) || !isInside(model, QDir::cleanPath(model_base))) {
		m_error = QStringLiteral("%1: the data folder would lie outside %2")
				  .arg(QFileInfo(aasx_path).fileName(), QDir::toNativeSeparators(beside.path()));
		return false;
	}
	QDir().mkpath(raw);
	if (!isInside(QFileInfo(raw).canonicalFilePath(), QFileInfo(raw_base).canonicalFilePath())) {
		m_error = QStringLiteral("%1: the data folder %2 leads outside %3")
				  .arg(QFileInfo(aasx_path).fileName(), QDir::toNativeSeparators(raw),
				       QDir::toNativeSeparators(raw_base));
		return false;
	}
	QStringList edz, dxf, dwg, step;
	QStringList written, messages;
	int documents = 0, drawings = 0, models = 0;
	for (const QString &name : package.files()) {
			// the package's own file name, as one folder level: never a path
		const QString base = dataLevel(QFileInfo(name).fileName());
		if (base.isEmpty()) continue;
		const QString ext = QFileInfo(base).suffix().toLower();
		const bool drawing = ext == QLatin1String("edz") || ext == QLatin1String("dxf")
				     || ext == QLatin1String("dwg");
		const bool model3d = ext == QLatin1String("stp") || ext == QLatin1String("step");
		if (drawing) ++drawings;
		else if (model3d) ++models;
		else ++documents;
			// what is neither built nor copied stays in the package
		if (!options.copy_files && !(drawing && options.build_element)) continue;
		const QByteArray data = package.file(name);
		const QString unpacked = QDir(tmp.path()).filePath(safe(QFileInfo(base).completeBaseName())
								     + QLatin1Char('.') + ext);
		QFile out(unpacked);
		if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size()) continue;
		out.close();
		if (ext == QLatin1String("edz")) edz << unpacked;
		else if (ext == QLatin1String("dxf")) dxf << unpacked;
		else if (ext == QLatin1String("dwg")) dwg << unpacked;
		else if (model3d) step << unpacked;
		if (!options.copy_files) continue;
		const QString kept = QDir(raw).filePath(base);
		if (m_force || !QFileInfo::exists(kept)) {
			QFile::remove(kept);
			if (QFile::copy(unpacked, kept)) written << kept;
		}
	}

		// the element: the manufacturer's EPLAN part first, it carries the macro
	bool built = false;
	const auto take = [&](bool ok, const QString &source) {
		written << m_written;
		messages << m_messages;
		if (ok) built = true;
		else messages << QStringLiteral("%1: %2").arg(QFileInfo(source).fileName(), m_error);
	};
	if (options.build_element) {
		for (const QString &f : edz) take(importEdz(f, maker, category, type_nr, collection_dir), f);
		if (!built)
			for (const QString &f : dxf) take(importDxf(f, QString(), maker, category, type_nr, collection_dir), f);
		if (!built)
			for (const QString &f : dwg) take(importDwg(f, QString(), maker, category, type_nr, collection_dir), f);
		if (!built && !drawings)
			messages << QStringLiteral("The package holds no EPLAN part, DXF or DWG: no element was built");
	} else if (drawings) {
		messages << QStringLiteral("No element built: %1 EPLAN part/DXF/DWG file(s) in the package "
					   "(option \"build element\" is off)").arg(drawings);
	}
	if (!options.copy_files && (documents || models))
		messages << QStringLiteral("Not copied: %1 document(s), %2 3D model(s) "
					   "(option \"copy documents\" is off)").arg(documents).arg(models);

	if (options.copy_files && !step.isEmpty()) {
		QDir().mkpath(QFileInfo(model).path());
		if (m_force || !QFileInfo::exists(model)) {
			QFile::remove(model);
			if (QFile::copy(step.first(), model)) written << model;
		} else {
			messages << QStringLiteral("3D model kept: %1").arg(model);
		}
	}

		// all submodels as JSON, the part data where nothing else holds it
	QJsonObject summary {
		{QStringLiteral("source"), QFileInfo(aasx_path).fileName()},
		{QStringLiteral("manufacturer"), package.manufacturer()},
		{QStringLiteral("order"), order},
		{QStringLiteral("type"), type_nr},
		{QStringLiteral("designation"), package.designation()}};
		// the license or usage terms the package states, if any
	QJsonArray license;
	for (const AasxElement &e : package.licenseInfo()) {
		license.append(QJsonObject {{QStringLiteral("path"), e.path},
					    {QStringLiteral("value"), e.value},
					    {QStringLiteral("semanticId"), e.semantic_id}});
		messages << QStringLiteral("License information: %1 = %2").arg(e.path, e.value);
	}
	if (license.isEmpty())
		messages << QStringLiteral("The package states no license or terms of use: the manufacturer's "
					   "terms apply, check them before using or passing on its files");
	summary.insert(QStringLiteral("license"), license);
	summary.insert(QStringLiteral("element_built"), built);
	summary.insert(QStringLiteral("files_copied"), options.copy_files);
	QJsonObject submodels;
	for (const AasxSubmodel &s : package.submodels()) {
		QJsonObject values;
		for (const AasxElement &e : s.elements)
			if (!e.value.isEmpty()) values.insert(e.path, e.value);
		submodels.insert(s.id_short.isEmpty() ? s.id : s.id_short, values);
	}
	summary.insert(QStringLiteral("submodels"), submodels);
	QFile json(QDir(raw).filePath(QStringLiteral("aasx.json")));
	if (json.open(QIODevice::WriteOnly)) {
		json.write(QJsonDocument(summary).toJson(QJsonDocument::Indented));
		written << json.fileName();
	}
	messages.prepend(QStringLiteral("%1 %2 (%3): %4 submodels, %5 files")
				 .arg(maker, type_nr, order).arg(package.submodels().size()).arg(package.files().size()));

	m_written = written;
	m_messages = messages;
	m_error.clear();
	return true;
}

EplanSymbolData EplanPartImporter::shape(const EplanSymbolData &drawn) const
{
	return m_graphics ? drawn : EplanElementBuilder::genericSymbol(drawn.pins);
}

void EplanPartImporter::clear()
{
	m_written.clear();
	m_kept.clear();
	m_from_macro.clear();
	m_messages.clear();
	m_error.clear();
}

/**
	Writes @p doc to @p path with its fingerprint. An existing file is
	overwritten only while it is as the import wrote it, or when forced;
	its uuids, names and element information are kept (ElementFingerprint).
*/
EplanPartImporter::Stored EplanPartImporter::store(QDomDocument &doc, const QString &path, int indent)
{
	// a drawing the builder could not turn into an element: no empty file
	if (doc.documentElement().isNull()) {
		m_messages << QStringLiteral("nothing to draw, not written: %1").arg(QDir::toNativeSeparators(path));
		return Stored::Kept;
	}
	QFile existing(path);
	if (existing.exists()) {
		QDomDocument old;
		const bool parsed = existing.open(QIODevice::ReadOnly) && old.setContent(&existing);
		existing.close();
		const ElementFingerprint::State state = parsed ? ElementFingerprint::state(old) : ElementFingerprint::Missing;
		if (state != ElementFingerprint::Unedited && !m_force) {
			if (!m_kept.contains(path)) {
				m_kept << path;
				m_messages << (state == ElementFingerprint::Edited
					? QStringLiteral("edited, not overwritten: %1")
					: QStringLiteral("not from this import (no fingerprint), not overwritten: %1"))
						      .arg(QDir::toNativeSeparators(path));
			}
			return Stored::Kept;
		}
		if (parsed) ElementFingerprint::keepIdentity(doc, old);
	}
	ElementFingerprint::stamp(doc);
	if (!writeElement(doc, path, &m_error, indent)) return Stored::Failed;
	m_written << path;
	return Stored::Written;
}

namespace {
	/// name of a representation type of a macro (MacroFuncType)
	const QMap<int, QString> MACRO_REPRESENTATION {
		{1, QStringLiteral("Schematic")}, {2, QStringLiteral("Single-line")},
		{4, QStringLiteral("Overview")}, {6, QStringLiteral("Panel layout")}};

	/**
		The channel table of a PLC card from its part data: every function
		template that is a PLC connection for a digital or analogue input
		or output (EPLAN function definition 300.1.x and 300.99.x: 2 DI,
		3 DQ, 4 AI, 5 AQ) is a channel, named by its connection description
		("I1"); the other connection points of the same channel (idx1,
		"Channel 1": its supply or reference) follow the signal terminal.
		Empty when the designations are not unique, as they are the
		terminal names of the elements.
	*/
	QVector<PlcChannels::Channel> channelsOf(const EdzPart &part)
	{
		auto io = [](const EdzPin &p) {
			return p.def_category == 300 && (p.def_group == 1 || p.def_group == 99)
			       && p.def_id >= 2 && p.def_id <= 5;
		};
		const QList<EdzPin> pins = part.pins();
		QSet<QString> names;
		for (const EdzPin &p : pins) {
			if (names.contains(p.designation)) return {};
			names.insert(p.designation);
		}
		static const QStringList types {
			QStringLiteral("entree_digitale"), QStringLiteral("sortie_digitale"),
			QStringLiteral("entree_analogique"), QStringLiteral("sortie_analogique")};
		static const QRegularExpression digits(QStringLiteral("\\d+"));
		struct Found { int kind; int number; PlcChannels::Channel channel; };
		QVector<Found> found;
		for (const EdzPin &p : pins) {
			if (!io(p)) continue;
			PlcChannels::Channel c;
			c.type = types.at(p.def_id - 2);
			c.name = p.description.isEmpty() ? p.designation : p.description;
			c.terminals << p.designation;
			if (!p.channel.isEmpty()) {
				for (const EdzPin &other : pins)
					if (!io(other) && other.channel == p.channel) c.terminals << other.designation;
			}
			const auto m = digits.match(c.name);
			found.append({p.def_id, m.hasMatch() ? m.captured().toInt() : 0, c});
		}
		std::stable_sort(found.begin(), found.end(), [](const Found &a, const Found &b) {
			return a.kind != b.kind ? a.kind < b.kind : a.number < b.number;
		});
		QVector<PlcChannels::Channel> out;
		for (const Found &f : std::as_const(found)) out << f.channel;
		return out;
	}
}

QString EplanPartImporter::macroPackageFolder(const MacroPackage &package, const MacroPackageArticle &article,
					      const QString &category, const QString &collection_dir)
{
	// the folder names as ensureDirs() makes them; empty when a level is
	// not usable (".", "..", nothing) or the folder would leave the collection
	QString folder_category = category.isEmpty() ? article.category : category;
	if (folder_category.isEmpty()) folder_category = QStringLiteral("General");
	QStringList levels;
	for (const QString &name : {package.manufacturerName(article), folder_category, article.type()}) {
		const QString level = dataLevel(name);
		if (level.isEmpty()) return QString();
		levels << level;
	}
	const QString base = QDir::cleanPath(QDir(collection_dir).absolutePath());
	const QString folder = QDir::cleanPath(base + QLatin1Char('/') + levels.join(QLatin1Char('/')));
	return isInside(folder, base) && folder != base ? folder : QString();
}

/**
	Import articles out of a manufacturer's macro package (see MacroPackage):
	of each article
	- a generic element from its part data, as importEdz() builds it, and
	- every variant of its macro as an element of its own -- multi-line and
	  single-line schematics, overview, panel layout -- named after the
	  representation, the connection points and the variant ("EL3064
	  Schematic I1-GND (A1)"), as importPackage() names the variants of a
	  Data Portal package.
	A PLC card gets its channel table from the part data.
	@param types type or order numbers of the articles
	@param category folder below the manufacturer; empty: the folder of the
	macro in the package
*/
bool EplanPartImporter::importMacroPackage(MacroPackage &package, const QStringList &types,
					   const QString &category, const QString &collection_dir,
					   const std::function<bool(int, int, const QString &)> &progress)
{
	m_written.clear();
	m_messages.clear();
	m_error.clear();
	m_imported = 0;
	m_skipped = 0;
	m_failed.clear();

	int done = 0;
	for (const QString &wanted : types) {
		if (progress && !progress(done++, int(types.size()), wanted)) {
			m_messages << QStringLiteral("Stopped after %1 of %2 articles").arg(done - 1).arg(types.size());
			break;
		}
		const MacroPackageArticle *found = package.article(wanted);
		if (!found) {
			m_failed << QStringLiteral("%1: not in the package").arg(wanted);
			continue;
		}
		const MacroPackageArticle article = *found;
		const QString type = article.type();
		const QString manufacturer = package.manufacturerName(article);

		QString folder_category = category.isEmpty() ? article.category : category;
		if (folder_category.isEmpty()) folder_category = QStringLiteral("General");
		const QString planned = macroPackageFolder(package, article, category, collection_dir);
		if (planned.isEmpty()) {
			m_failed << QStringLiteral("%1: the package names no usable folder (%2 / %3)")
					      .arg(type, manufacturer, folder_category);
			continue;
		}
		// what is there stays: elements may have been improved by hand
		if (QDir(planned).exists()) {
			++m_skipped;
			continue;
		}
		// the folders this article creates, top first: only those may go
		// again when nothing comes out of it
		QStringList created;
		{
			QString level = QDir::cleanPath(QDir(collection_dir).absolutePath());
			for (const QString &part : QDir(level).relativeFilePath(planned).split(QLatin1Char('/'))) {
				level += QLatin1Char('/') + part;
				if (!QFileInfo::exists(level)) created << level;
			}
		}

		EdzPart part;
		const bool has_part = !article.source.isEmpty() && part.parse(package.partXml(article));
		if (!article.source.isEmpty() && !has_part)
			m_messages << QStringLiteral("%1: no part data (%2)").arg(type, part.errorString());
		if (has_part) part.setManufacturer(manufacturer);

		QString folder;
		if (!ensureDirs(collection_dir, {manufacturer, folder_category, type}, &folder, &m_error)) return false;
		if (QDir::cleanPath(QDir(folder).absolutePath()) != planned) {
			m_error = QStringLiteral("%1: the folder %2 is not the one planned (%3)")
					  .arg(type, QDir::toNativeSeparators(folder), QDir::toNativeSeparators(planned));
			return false;
		}

		QStringList written;
		auto write = [&](QDomDocument doc, const QString &name) {
			const QString out = QDir(folder).filePath(safe(name) + QStringLiteral(".elmt"));
			// with the fingerprint: an element edited since its import stays
			const Stored stored = store(doc, out);
			if (stored == Stored::Failed) return false;
			if (stored == Stored::Written) written << out;
			return true;
		};

		if (has_part && !part.pins().isEmpty()) {
			if (!write(EdzElementBuilder::build(part), type)) return false;
			m_messages << QStringLiteral("%1: %2 terminals from the part data").arg(type).arg(part.pins().size());
		}

		EplanMacroReader reader;
		const QByteArray macro = package.macro(article);
		if (macro.isEmpty()) {
			m_messages << QStringLiteral("%1: the package holds no macro for it").arg(type);
		} else if (!reader.load(macro)) {
			m_messages << QStringLiteral("%1: %2").arg(article.macro, reader.errorString());
		} else {
			const QVector<EplanMacroVariant> variants = reader.variants();
			QMap<int, int> per_type;
			for (const EplanMacroVariant &v : variants) ++per_type[v.func_type];
			QString description = has_part ? part.names().value(QStringLiteral("de"), part.description())
						       : QString();
			for (const EplanMacroVariant &v : variants) {
				// "A1", "B4": variant and representation, as EPLAN counts them
				const QString mark = (v.id < 26 ? QString(QChar(char16_t('A' + v.id)))
							       : QStringLiteral("V%1_").arg(v.id + 1))
						     + QString::number(v.func_type);
				if (!MACRO_REPRESENTATION.contains(v.func_type)) {
					m_messages << QStringLiteral("%1 %2: representation %3 is not imported")
							      .arg(type, mark).arg(v.func_type);
					continue;
				}
				if (!reader.readVariant(v.func_type, v.id)) {
					m_messages << QStringLiteral("%1 %2: %3").arg(type, mark, reader.errorString());
					continue;
				}
				EplanSymbolData data = reader.symbol();
				sortPins(data.pins);
				// as the other sources: a variant without terminals is a
				// drawing only, the manufacturer's drawing only on request
				if (!m_graphics && data.pins.isEmpty()) continue;
				data = shape(data);
				QStringList name_parts {type, MACRO_REPRESENTATION.value(v.func_type)};
				if (per_type.value(v.func_type) > 1) {
					QStringList funcs;
					for (const EplanDxfPin &p : std::as_const(data.pins))
						funcs << (p.function.isEmpty() ? p.name : p.function);
					if (!funcs.isEmpty())
						name_parts << (funcs.size() > 1 ? funcs.first() + QLatin1Char('-') + funcs.last()
										: funcs.first());
					name_parts << QStringLiteral("(%1)").arg(mark);
				}
				const QString name = name_parts.join(QLatin1Char(' '));
				const QString letters = reader.deviceLetters();
				QVector<QPair<QString, QString>> info {
					{QStringLiteral("manufacturer"), manufacturer},
					{QStringLiteral("manufacturer_reference"), has_part ? part.orderNumber() : type},
					{QStringLiteral("designation"), type},
					{QStringLiteral("description"), description.isEmpty() ? reader.description() : description}};
				if (v.func_type != 6)
					info << qMakePair(QStringLiteral("label"),
							  QLatin1Char('-') + (letters.isEmpty() ? QStringLiteral("K") : letters));
				if (!write(EplanElementBuilder::build(
						   data, {{QStringLiteral("de"), name}, {QStringLiteral("en"), name}}, info), name))
					return false;
				m_messages << QStringLiteral("%1: %2 terminals, %3 lines").arg(name)
						      .arg(data.pins.size()).arg(data.lines.size());
				if (!reader.skipped().isEmpty())
					m_messages << QStringLiteral("  not taken over: %1").arg(reader.skipped().join(QStringLiteral(", ")));
			}
		}
		if (written.isEmpty()) {
			// only the folders made for this article just now, deepest
			// first, and only when nothing but their qet_directory is in them
			for (auto it = created.crbegin(); it != created.crend(); ++it) {
				const QDir made(*it);
				const QStringList rest = made.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
				if (!rest.isEmpty() && rest != QStringList{QStringLiteral("qet_directory")}) break;
				QFile::remove(made.filePath(QStringLiteral("qet_directory")));
				if (!QDir().rmdir(*it)) break;
			}
			m_failed << QStringLiteral("%1: %2").arg(
				type, m_messages.isEmpty() ? QStringLiteral("neither terminals nor a drawing") : m_messages.last());
			continue;
		}
		++m_imported;
		// store() has put them into m_written already
		m_messages << PlcChannels::applyToFolders(written, {}, has_part ? channelsOf(part) : QVector<PlcChannels::Channel>());
	}
	if (m_written.isEmpty() && m_skipped == 0) {
		m_error = m_failed.isEmpty() ? QStringLiteral("No article given")
					     : QStringLiteral("No element could be built:\n%1").arg(m_failed.join(QLatin1Char('\n')));
		return false;
	}
	return true;
}

/**
	The last step of every import: a PLC module among the written elements
	gets its channel table, and so do the other drawings of the module in
	its folder (see PlcChannels).
*/
bool EplanPartImporter::finish()
{
	m_messages << PlcChannels::applyToFolders(m_written, m_from_macro);
	return true;
}
