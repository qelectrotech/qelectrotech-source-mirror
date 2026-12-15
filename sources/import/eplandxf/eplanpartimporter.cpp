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
#include "../edz/edzpackage.h"
#include "../edz/edzpart.h"
#include "../macropackage/macropackage.h"
#include "dwgreader.h"
#include "eplandxfreader.h"
#include "eplanelementbuilder.h"
#include "eplanmacroreader.h"

#include <editor/graphicspart/elementimage.h>

#include <QBuffer>
#include <QCollator>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>

namespace {
	/**
		A panel layout of many parts (an Easy320 front view: 6000 lines,
		polylines and arcs) as one picture: the element editor and the
		diagram handle a picture far better than thousands of lines.
		Drawn at up to 10 px per mm, at most 2048 px a side, transparent.
	*/
	EplanSymbolData asPicture(const EplanSymbolData &data)
	{
		QRectF box;
		auto grow = [&box](const QRectF &r) { box = box.isNull() ? r : box.united(r); };
		for (const QLineF &l : data.lines) grow(QRectF(l.p1(), l.p2()).normalized());
		for (const auto &c : data.circles)
			grow(QRectF(c.first.x() - c.second, c.first.y() - c.second, 2 * c.second, 2 * c.second));
		for (const QRectF &r : data.filled) grow(r.normalized());
		for (const EplanDxfText &t : data.texts) grow(QRectF(t.anchor, QSizeF(0.01, 0.01)));
		if (box.width() <= 0 || box.height() <= 0) return data;
		box.adjust(-0.5, -0.5, 0.5, 0.5);

		const double ppm = qMin(10.0, 2048.0 / qMax(box.width(), box.height()));
		QImage image(qMax(1, int(std::ceil(box.width() * ppm))),
			     qMax(1, int(std::ceil(box.height() * ppm))), QImage::Format_ARGB32);
		image.fill(Qt::transparent);
		QPainter painter(&image);
		painter.setRenderHint(QPainter::Antialiasing);
		// EPLAN: mm, y up; the picture: px, y down
		auto at = [&](const QPointF &p) {
			return QPointF((p.x() - box.left()) * ppm, (box.bottom() - p.y()) * ppm);
		};
		QPen pen(Qt::black, qMax(1.0, 0.18 * ppm));
		pen.setCapStyle(Qt::RoundCap);
		painter.setPen(pen);
		QVector<QLineF> lines;
		lines.reserve(data.lines.size());
		for (const QLineF &l : data.lines) lines << QLineF(at(l.p1()), at(l.p2()));
		painter.drawLines(lines);
		for (const auto &c : data.circles)
			painter.drawEllipse(at(c.first), c.second * ppm, c.second * ppm);
		painter.setPen(Qt::NoPen);
		painter.setBrush(Qt::black);
		for (const QRectF &r : data.filled)
			painter.drawRect(QRectF(at(r.topLeft()), at(r.bottomRight())).normalized());
		painter.setPen(Qt::black);
		for (const EplanDxfText &t : data.texts) {
			// the font of the element texts (EplanElementBuilder), else a
			// metric match of it: the picture differs least between systems
			QFont font;
			font.setFamilies({QStringLiteral("Liberation Sans"), QStringLiteral("Arial"),
					  QStringLiteral("Helvetica")});
			font.setStyleHint(QFont::SansSerif);
			// EPLAN's height is that of the capitals
			font.setPixelSize(qMax(1, int(std::lround(t.height / 0.72 * ppm))));
			painter.setFont(font);
			const QFontMetricsF fm(font);
			const double w = fm.horizontalAdvance(t.text);
			const double hf = t.halign == 1 || t.halign == 4 ? 0.5 : t.halign == 2 ? 1 : 0;
			const double vf = t.valign == 2 ? 0.5 : t.valign == 3 ? 1 : 0;
			painter.save();
			painter.translate(at(t.anchor));
			painter.rotate(-t.rotation);
			painter.drawText(QPointF(-w * hf, fm.capHeight() * vf - (t.valign == 1 ? fm.descent() : 0)), t.text);
			painter.restore();
		}
		painter.end();

		QByteArray png;
		QBuffer buffer(&png);
		buffer.open(QIODevice::WriteOnly);
		image.save(&buffer, "PNG");

		EplanSymbolData out;
		out.pictures << EplanPicture{QRectF(box.left(), box.top(), box.width(), box.height()), png};
		out.pin_fields = false;
		out.scale = data.scale;
		out.source = data.source;
		return out;
	}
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

namespace {
	/// what a representation type of a macro is called in the name of an element
	QString representation(int func_type)
	{
		switch (func_type) {
			case 1: return QStringLiteral("Schematic");
			case 2: return QStringLiteral("Single-line");
			case 4: return QStringLiteral("Overview");
			case 6: return QStringLiteral("Panel layout");
		}
		return QStringLiteral("Representation %1").arg(func_type);
	}

	/// one variant of a macro as it was read
	struct ReadVariant
	{
		EplanSymbolData data;
		QString letters;
		QString description;
		QString name;
		QStringList skipped;
	};

	/// the area @p data draws on, mm
	QRectF bounds(const EplanSymbolData &data)
	{
		QRectF r;
		auto add = [&r](const QRectF &b) { r = r.isNull() ? b : r.united(b); };
		for (const QLineF &l : data.lines) add(QRectF(l.p1(), l.p2()).normalized());
		for (const auto &c : data.circles)
			add(QRectF(c.first - QPointF(c.second, c.second), c.first + QPointF(c.second, c.second)));
		for (const EplanDxfPin &p : data.pins) add(QRectF(p.pos, QSizeF(0.01, 0.01)));
		for (const QRectF &f : data.filled) add(f);
		for (const EplanPicture &p : data.pictures) add(p.rect);
		return r;
	}

	/// @p data moved by @p d, mm
	void translate(EplanSymbolData &data, const QPointF &d)
	{
		for (QLineF &l : data.lines) l.translate(d);
		for (QLineF &l : data.dashed) l.translate(d);
		for (auto &c : data.circles) c.first += d;
		for (EplanDxfText &t : data.texts) { t.anchor += d; t.insert += d; }
		for (EplanDxfPin &p : data.pins) p.pos += d;
		for (EplanDxfField &f : data.fields) f.anchor += d;
		for (QRectF &f : data.filled) f.translate(d);
		for (EplanPicture &p : data.pictures) p.rect.translate(d);
	}

	/**
		The parts of a device split over several variants of a macro, as
		EPLAN shows a terminal block A1..A9 and another one B1..B9 of the
		same module: more than one variant, none sharing a terminal.
	*/
	bool splitDevice(const QVector<ReadVariant> &variants)
	{
		if (variants.size() < 2) return false;
		QSet<QString> seen;
		for (const ReadVariant &v : variants) {
			if (v.data.pins.isEmpty()) return false;
			for (const EplanDxfPin &p : v.data.pins) {
				if (seen.contains(p.name)) return false;
				seen.insert(p.name);
			}
		}
		return true;
	}

	/// "A1-A9", the range of the terminals of @p pins
	QString pinRange(const QVector<EplanDxfPin> &pins)
	{
		if (pins.isEmpty()) return QString();
		QStringList names;
		for (const EplanDxfPin &p : pins)
			if (!p.name.trimmed().isEmpty()) names << p.name;
		if (names.isEmpty()) return QString();
		QCollator collator;
		collator.setNumericMode(true);
		std::sort(names.begin(), names.end(), collator);
		return names.size() == 1 ? names.first()
					 : names.first() + QChar(0x2013) + names.last();
	}

	/**
		What the connection points of a part take, written once for all
		terminals that take the same: "A1-B9: 0.13-0.33 mm2, 1 Nm, PH3".
	*/
	QString connectionSummary(const QList<EdzConnectionPoint> &points)
	{
		QMap<QString, QStringList> by_spec;
		QStringList order;
		for (const EdzConnectionPoint &p : points) {
			QStringList spec;
			if (p.max_section > 0)
				spec << (p.min_section > 0
					 ? QStringLiteral("%1-%2 mm2").arg(p.min_section).arg(p.max_section)
					 : QStringLiteral("max. %1 mm2").arg(p.max_section));
			if (p.torque > 0) spec << QStringLiteral("%1 Nm").arg(p.torque);
			if (!p.screwdriver.isEmpty()) spec << p.screwdriver;
			if (spec.isEmpty()) continue;
			const QString key = spec.join(QStringLiteral(", "));
			if (!by_spec.contains(key)) order << key;
			by_spec[key] << p.name;
		}
		QStringList out;
		for (const QString &key : std::as_const(order)) {
			const QStringList &names = by_spec.value(key);
			out << QStringLiteral("%1: %2")
				       .arg(names.size() == 1 ? names.first()
						    : names.first() + QChar(0x2013) + names.last(), key);
			if (out.size() == 4) break;
		}
		return out.join(QStringLiteral("; "));
	}

	/// sets the element information @p name of @p doc unless it has one
	void addInformation(QDomDocument &doc, const QString &name, const QString &value)
	{
		if (value.trimmed().isEmpty()) return;
		QDomElement definition = doc.documentElement();
		QDomElement infos = definition.firstChildElement(QStringLiteral("elementInformations"));
		if (infos.isNull()) {
			infos = doc.createElement(QStringLiteral("elementInformations"));
			definition.insertBefore(infos, definition.firstChildElement(QStringLiteral("informations")));
		}
		for (QDomElement e = infos.firstChildElement(); !e.isNull(); e = e.nextSiblingElement())
			if (e.attribute(QStringLiteral("name")) == name) return;
		QDomElement e = doc.createElement(QStringLiteral("elementInformation"));
		e.setAttribute(QStringLiteral("name"), name);
		e.setAttribute(QStringLiteral("show"), QStringLiteral("1"));
		e.appendChild(doc.createTextNode(value.trimmed()));
		infos.appendChild(e);
	}

	/// a number of the part data with its unit, empty when it is 0
	QString measure(const EdzPart &part, const char *name, const QString &unit)
	{
		const double v = part.attribute(QLatin1String(name)).toDouble();
		return v > 0 ? QStringLiteral("%1 %2").arg(v).arg(unit) : QString();
	}
}

namespace {
	/// "PLC-1_3D.ema" -> "PLC-1": the name of a macro without its 2D or 3D mark
	QString macroName(const QString &ema)
	{
		static const QRegularExpression mark(QStringLiteral("_[23]D_?$"),
						     QRegularExpression::CaseInsensitiveOption);
		return QFileInfo(ema).completeBaseName().remove(mark);
	}

	/**
		Is the macro @p ema one of the part named by @p ids (type, order
		and type number), rather than of an accessory? Its name starts
		with one of them, letters and digits only; a lower-case x in it
		stands for any character ("3RM10xx-1xx04").
	*/
	bool macroOfPart(const QString &ema, const QStringList &ids)
	{
		auto key = [](const QString &s) {
			return s.toUpper().remove(QRegularExpression(QStringLiteral("[^A-Z0-9]")));
		};
		const QString base = macroName(ema);
		QString wild;
		for (const QChar c : base)
			if (c == QLatin1Char('x')) wild += QLatin1Char('.');
			else if (c.isLetterOrNumber()) wild += QRegularExpression::escape(QString(c.toUpper()));
		const QRegularExpression match(QStringLiteral("^") + wild);
		for (const QString &id : ids)
			if (!key(id).isEmpty()
			    && (match.match(key(id)).hasMatch() || key(base).startsWith(key(id))))
				return true;
		return false;
	}
}

bool EplanPartImporter::importEdz(const QString &edz_path, const QString &manufacturer,
				  const QString &category, const QString &type,
				  const QString &collection_dir)
{
	return importEdz(edz_path, manufacturer, category, type, collection_dir, EdzImportOptions());
}

/**
	Imports the parts of an EPLAN part (.edz): for each part an element
	of its part data (generic symbol) and, out of its EPLAN macros, one
	element per variant of the representation types @p options asks for.
	Only the files these need are unpacked: 3D macros for the panel
	layout and the schematics (an accessory's may be in one), the picture
	only for the product picture, documents never.
*/
bool EplanPartImporter::importEdz(const QString &edz_path, const QString &manufacturer,
				  const QString &category, const QString &type,
				  const QString &collection_dir, const EdzImportOptions &options)
{
	clear();
	EdzPackage package;
	if (!package.readArchive(edz_path)) {
		m_error = package.errorString();
		return false;
	}
	const QVector<EdzPackagePart> all_parts = package.parts();
	QVector<EdzPackagePart> parts;
	for (const EdzPackagePart &p : all_parts)
		if (options.parts.isEmpty() || options.parts.contains(p.key)) parts << p;
	if (parts.isEmpty()) {
		m_error = tr("None of the chosen parts is in the .edz");
		return false;
	}

	const bool layout = options.panel_layout && m_graphics;
	// a 3D macro may hold, besides the 3D model, the panel layout and the
	// schematic of an accessory (the base unit of an ET 200SP module)
	const bool any_schematic = options.schematic || options.single_line || options.overview;
	// the product picture is a choice of its own, apart from the drawings
	const bool picture = options.product_picture;
	QSet<QString> wanted;
	for (const EdzPackagePart &p : std::as_const(parts)) {
		wanted << p.part_xml << p.connection_points << p.manufacturer_xml;
		for (const QString &m : p.macros) wanted << m;
		if (layout || any_schematic)
			for (const QString &m : p.macros_3d) wanted << m;
		if (picture) wanted << p.picture;
	}
	wanted.remove(QString());
	EdzArchive archive;
	if (!archive.extract(edz_path, [&wanted](const QString &name) { return wanted.contains(name); },
			     options.max_bytes)) {
		m_error = archive.errorString();
		return false;
	}
	auto read = [&archive](const QString &name) {
		QFile f(archive.filePath(name));
		return !name.isEmpty() && f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
	};

	auto goOn = [this, &parts](int index, const QString &what) {
		if (!m_progress || m_progress(index, int(parts.size()), what)) return true;
		m_error = tr("Cancelled");
		return false;
	};
	for (int part_index = 0; part_index < parts.size(); ++part_index) {
		const EdzPackagePart &pp = parts.at(part_index);
		if (!goOn(part_index, pp.key)) return false;
		EdzPart part;
		if (!part.parse(archive.filePath(pp.part_xml))) {
			m_messages << QStringLiteral("%1: %2").arg(pp.key, part.errorString());
			continue;
		}
		// the type the user gave goes to the first part asked for, the
		// others (expansion cards of a PLC ...) to folders of their own
		// type; with no type given, the first one too
		const bool main = pp.key == parts.first().key;
		QString part_type = main ? type.trimmed() : QString();
		if (part_type.isEmpty()) part_type = part.typeNumber();
		if (part_type.isEmpty()) part_type = pp.key.section(QLatin1Char('.'), 1);
		if (part_type.isEmpty()) part_type = pp.key;
		QString folder = collection_dir;
		if (options.subfolders
		    && !ensureDirs(collection_dir, {manufacturer, category, part_type}, &folder, &m_error))
			return false;
		if (!options.subfolders && !QDir().mkpath(folder)) {
			m_error = tr("Cannot create the folder %1").arg(folder);
			return false;
		}
		// EPLAN marks the inputs of a drive (DI1, AI1 ...) as PLC
		// connection points too; only a PLC part (product group 26) or
		// one that names none becomes a PLC module with a channel table
		const QString group = part.attribute(QStringLiteral("P_ARTICLE_PRODUCTGROUP")).trimmed();
		const bool plc = group.isEmpty() || group == QLatin1String("26");
		if (!plc) m_not_plc << QFileInfo(folder).absoluteFilePath();

		const QList<EdzConnectionPoint> points = EdzPart::connectionPoints(read(pp.connection_points));
		QString notes = connectionSummary(points);
		const QString url = part.attribute(QStringLiteral("P_ARTICLE_EXTERNAL_DOCUMENT_1"))
					    .section(QLatin1Char('\n'), 0, 0).trimmed();
		if (url.startsWith(QLatin1String("http"))) notes += (notes.isEmpty() ? QString() : QStringLiteral("; ")) + url;
		const QVector<QPair<QString, QString>> part_info {
			{QStringLiteral("width"), measure(part, "P_ARTICLE_WIDTH", QStringLiteral("mm"))},
			{QStringLiteral("height"), measure(part, "P_ARTICLE_HEIGHT", QStringLiteral("mm"))},
			{QStringLiteral("depth"), measure(part, "P_ARTICLE_DEPTH", QStringLiteral("mm"))},
			{QStringLiteral("category"), part.freeTexts().join(QStringLiteral(" / "))},
			{QStringLiteral("notes"), notes}};
		auto withPartInfo = [&part_info](QDomDocument &doc) {
			for (const auto &kv : part_info) addInformation(doc, kv.first, kv.second);
		};

		// the element of the part data
		{
			QDomDocument generic = EdzElementBuilder::build(part);
			withPartInfo(generic);
			QString base = part.orderNumber();
			if (base.isEmpty()) base = part.partNumber();
			if (base.isEmpty()) base = QFileInfo(edz_path).completeBaseName();
			base.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]")), QStringLiteral("_"));
			if (store(generic, QDir(folder).filePath(base + QStringLiteral(".elmt")), 0) == Stored::Failed)
				return false;
		}

		QSet<QString> drawn_pins;  // of the multi-line variants, to compare with the connection points
		// 3D macros first: a schematic of the same name out of the 2D
		// macro, written after it, replaces it and stays
		QStringList emas;
		if (layout || any_schematic) emas += pp.macros_3d;
		emas += pp.macros;
		// A part may carry the macros of its accessories as well (the base
		// unit of an ET 200SP module, in a 3D macro): only the macros of the
		// part itself are "<type> Schematic", the others are named after
		// their file, so that they do not overwrite each other
		int with_schematic = 0;
		for (const QString &ema_name : std::as_const(emas))
			if (QFileInfo::exists(archive.filePath(ema_name))
			    && EplanMacroReader::variantCount(archive.filePath(ema_name)) > 0)
				++with_schematic;
		const QStringList part_ids {part_type, part.orderNumber(), part.typeNumber()};
		for (const QString &ema_name : std::as_const(emas)) {
			const QString ema = archive.filePath(ema_name);
			if (!QFileInfo::exists(ema)) continue;
			if (!goOn(part_index, QFileInfo(ema).fileName())) return false;
			const QString owner = with_schematic <= 1 || macroOfPart(ema, part_ids)
				? part_type : macroName(ema);

			// the 2D panel layout (front view) may sit in the 3D macro
			// or next to the schematic in the same one
			EplanMacroReader layout_reader;
			const bool has_layout = layout_reader.readLayout(ema);
			if (has_layout && !options.panel_layout) {
				// not asked for
			} else if (has_layout && !m_graphics) {
				m_messages << tr("%1: panel layout skipped (manufacturer graphics off)")
						      .arg(QFileInfo(ema).fileName());
			} else if (has_layout) {
				EplanSymbolData data = layout_reader.symbol();
				const qsizetype drawn = data.lines.size() + data.circles.size() + data.texts.size();
				const bool as_picture = drawn > 500;
				if (as_picture) {
					data = asPicture(data);
					// EPLAN draws a small part enlarged (page scale 4:1): its
					// true width and height, when the shape agrees, bring it
					// to the size of the cabinet's other parts
					const double w = QString(part.attribute(QStringLiteral("P_ARTICLE_WIDTH"))).replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
					const double h = QString(part.attribute(QStringLiteral("P_ARTICLE_HEIGHT"))).replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
					if (!data.pictures.isEmpty() && w > 0 && h > 0) {
						QRectF &r = data.pictures.first().rect;
						if (qAbs(r.width() / r.height() - w / h) < 0.05 * (w / h))
							r = QRectF(r.left(), r.top(), w, h);
					}
				}
				const QString element_name = QStringLiteral("%1 Panel layout").arg(owner);
				const QVector<QPair<QString, QString>> info {
					{QStringLiteral("manufacturer"), manufacturer},
					{QStringLiteral("manufacturer_reference"), part.orderNumber()},
					{QStringLiteral("designation"), part.typeNumber().isEmpty() ? part_type : part.typeNumber()},
					{QStringLiteral("description"), layout_reader.description()}};
				QDomDocument doc = EplanElementBuilder::build(
					data, {{QStringLiteral("de"), element_name}, {QStringLiteral("en"), element_name}}, info);
				withPartInfo(doc);
				const Stored stored = store(doc, QDir(folder).filePath(safe(element_name) + QStringLiteral(".elmt")));
				if (stored == Stored::Failed) return false;
				if (stored == Stored::Written)
					m_messages << (as_picture
						? tr("%1: panel layout from the EPLAN macro, %2 parts drawn as one picture")
							.arg(element_name).arg(drawn)
						: tr("%1: panel layout from the EPLAN macro (%2 lines)")
							.arg(element_name).arg(data.lines.size()));
			}

			QVector<int> types;
			if (options.schematic) types << 1;
			if (options.single_line) types << 2;
			if (options.overview) types << 4;
			for (const int func_type : std::as_const(types)) {
				QVector<ReadVariant> variants;
				const int count = EplanMacroReader::variantCount(ema, func_type);
				for (int index = 0; index < count; ++index) {
					EplanMacroReader reader;
					if (!reader.read(ema, index, func_type)) {
						m_messages << QStringLiteral("%1: %2").arg(QFileInfo(ema).fileName(), reader.errorString());
						continue;
					}
					ReadVariant v;
					v.data = reader.symbol();
					sortPins(v.data.pins);
					if (func_type != 4) {
						// EPLAN's small circle at a connection point: in QET
						// the terminal itself shows where the wire goes
						QSet<QPair<double, double>> at;
						for (const EplanDxfPin &p : std::as_const(v.data.pins))
							at.insert({p.pos.x(), p.pos.y()});
						v.data.circles.erase(std::remove_if(v.data.circles.begin(), v.data.circles.end(),
							[&at](const QPair<QPointF, double> &c) {
								return qFuzzyCompare(c.second, 1.0)
									&& at.contains({c.first.x(), c.first.y()});
							}), v.data.circles.end());
					}
					if (func_type == 4) {
						// an overview shows the connection points but is not
						// wired: their names are drawn, they are no terminals
						for (const EplanDxfPin &p : std::as_const(v.data.pins)) {
							EplanDxfText t;
							t.text = p.name;
							t.anchor = t.insert = p.pos + QPointF(1.2, 0.6);
							t.height = 2;
							v.data.texts << t;
						}
						v.data.pins.clear();
					}
					v.letters = reader.deviceLetters();
					v.description = reader.description();
					v.name = reader.variantName().simplified();
					v.skipped = reader.skipped();
					variants << v;
				}
				if (variants.isEmpty()) continue;
				if (func_type == 1)
					for (const ReadVariant &v : std::as_const(variants))
						for (const EplanDxfPin &p : v.data.pins)
							// "TX;RX;GD": one terminal of several connection points
							for (const QString &n : p.name.split(QLatin1Char(';')))
								drawn_pins << n.trimmed();
				const bool split = func_type == 1 && splitDevice(variants);

				auto storeVariant = [&](const EplanSymbolData &raw, const QString &element_name,
							const QString &display_name, const ReadVariant &v,
							const QString &comment) -> bool {
					// a variant without terminals is a drawing only
					if (!m_graphics && raw.pins.isEmpty()) return true;
					const EplanSymbolData data = shape(raw);
					const QVector<QPair<QString, QString>> info {
						{QStringLiteral("manufacturer"), manufacturer},
						{QStringLiteral("manufacturer_reference"), part.orderNumber()},
						{QStringLiteral("designation"), part.typeNumber().isEmpty() ? part_type : part.typeNumber()},
						{QStringLiteral("description"), v.description},
						{QStringLiteral("label"), QLatin1Char('-') + (v.letters.isEmpty() ? QStringLiteral("K") : v.letters)},
						{QStringLiteral("comment"), comment}};
					QDomDocument doc = EplanElementBuilder::build(
						data, {{QStringLiteral("de"), display_name}, {QStringLiteral("en"), display_name}}, info);
					withPartInfo(doc);
					const QVector<PlcChannels::Channel> channels =
						PlcChannels::fromMacro(data.pins, EplanElementBuilder::terminalNames(data.pins));
					if (plc && channels.size() >= 2) PlcChannels::setChannels(doc, channels);
					const QString out = QDir(folder).filePath(safe(element_name) + QStringLiteral(".elmt"));
					const Stored stored = store(doc, out);
					if (stored == Stored::Failed) return false;
					if (stored == Stored::Kept) return true;
					m_from_macro.removeAll(out);
					m_messages << (func_type == 4 ? tr("%1: drawing from the EPLAN macro, not wired")
							      .arg(display_name)
						       : m_graphics ? tr("%1: %2 terminals, drawing from the EPLAN macro")
								  .arg(display_name).arg(data.pins.size())
						       : tr("%1: %2 terminals from the EPLAN macro, generic symbol")
							      .arg(display_name).arg(data.pins.size()));
					if (plc && channels.size() >= 2) {
						m_from_macro << out;
						m_messages << tr("%1: PLC module with %2 channels (%3..%4) from the EPLAN macro")
								      .arg(QFileInfo(out).fileName()).arg(channels.size())
								      .arg(channels.first().name, channels.last().name);
					}
					if (!v.skipped.isEmpty())
						m_messages << tr("not taken over: %1").arg(v.skipped.join(QStringLiteral(", ")));
					return true;
				};

				for (int index = 0; index < variants.size(); ++index) {
					const ReadVariant &v = variants.at(index);
					// A keeps the plain name, B, C ... show parts of the device
					// (power supply, rack layout, a terminal block)
					QString element_name = QStringLiteral("%1 %2").arg(owner, representation(func_type));
					if (index > 0) {
						element_name += QLatin1Char(' ') + (index < 26 ? QString(QChar('A' + index)) : QString::number(index + 1));
						QString what = v.name;
						if (what.size() > 40) what = what.left(39) + QChar(0x2026);
						if (!what.isEmpty() && what != v.description) element_name += QStringLiteral(" (%1)").arg(what);
					}
					QString display_name = element_name;
					QString comment;
					if (split) {
						const QString range = pinRange(v.data.pins);
						if (!range.isEmpty()) display_name += QStringLiteral(" (%1)").arg(range);
						comment = QStringLiteral("Part %1 of %2 of the device: terminals %3")
								  .arg(index + 1).arg(variants.size()).arg(range);
					}
					if (!storeVariant(v.data, element_name, display_name, v, comment)) return false;
				}

				// the parts of a split device side by side, as one element
				if (split && options.merge_split) {
					ReadVariant merged = variants.first();
					double right = bounds(merged.data).right();
					const double top = bounds(merged.data).bottom();  // y up
					for (int index = 1; index < variants.size(); ++index) {
						EplanSymbolData d = variants.at(index).data;
						const QRectF b = bounds(d);
						translate(d, QPointF(right + 16 - b.left(), top - b.bottom()));
						right = bounds(d).right();
						merged.data.lines += d.lines;
						merged.data.circles += d.circles;
						merged.data.texts += d.texts;
						merged.data.pins += d.pins;
						merged.data.fields += d.fields;
						merged.data.filled += d.filled;
						merged.data.dashed += d.dashed;
						merged.data.pictures += d.pictures;
						merged.skipped += variants.at(index).skipped;
					}
					const QString element_name = QStringLiteral("%1 %2 (all parts)").arg(owner, representation(func_type));
					if (!storeVariant(merged.data, element_name, element_name, merged,
							  QStringLiteral("All %1 parts of the device in one").arg(variants.size())))
						return false;
				}
			}
		}

		// connection points of the part that no schematic variant shows
		if (options.schematic && !drawn_pins.isEmpty()) {
			QStringList missing;
			for (const EdzConnectionPoint &p : points)
				if (!drawn_pins.contains(p.name)) missing << p.name;
			if (!missing.isEmpty())
				m_messages << tr("%1: connection points not in any schematic: %2")
						      .arg(part_type, missing.join(QStringLiteral(", ")));
		}

		// the product picture, as an element of its own
		if (picture && !pp.picture.isEmpty()) {
			const QByteArray data = ElementImage::shrunk(read(pp.picture), 1024);
			const QSizeF size = ElementImage::fromData(data).naturalSize();
			if (size.isEmpty()) {
				m_messages << tr("%1: the product picture cannot be read").arg(part_type);
			} else {
				EplanSymbolData symbol;
				symbol.pin_fields = false;
				symbol.source = QStringLiteral("Product picture of the manufacturer's EPLAN part");
				const QSizeF mm = size.scaled(40, 40, Qt::KeepAspectRatio);
				symbol.pictures.append({QRectF(QPointF(0, 0), mm), data});
				const QString element_name = QStringLiteral("%1 Product picture").arg(part_type);
				const QVector<QPair<QString, QString>> info {
					{QStringLiteral("manufacturer"), manufacturer},
					{QStringLiteral("manufacturer_reference"), part.orderNumber()},
					{QStringLiteral("designation"), part.typeNumber().isEmpty() ? part_type : part.typeNumber()},
					{QStringLiteral("description"), part.description()}};
				QDomDocument doc = EplanElementBuilder::build(
					symbol, {{QStringLiteral("de"), element_name}, {QStringLiteral("en"), element_name}}, info);
				withPartInfo(doc);
				const Stored stored = store(doc, QDir(folder).filePath(safe(element_name) + QStringLiteral(".elmt")));
				if (stored == Stored::Failed) return false;
				if (stored == Stored::Written)
					m_messages << tr("%1: %2 x %3 px, %4 kB")
							      .arg(element_name).arg(qRound(size.width())).arg(qRound(size.height()))
							      .arg((data.size() + 1023) / 1024);
			}
		}

		if (!pp.documents.isEmpty()) {
			QStringList names;
			for (const QString &d : pp.documents) names << QFileInfo(d).fileName();
			m_messages << tr("%1: documents in the .edz, not copied: %2")
					      .arg(part_type, names.join(QStringLiteral(", ")));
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
	m_not_plc.clear();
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
	QStringList written;
	for (const QString &p : std::as_const(m_written))
		if (!m_not_plc.contains(QFileInfo(p).absolutePath())) written << p;
	m_messages << PlcChannels::applyToFolders(written, m_from_macro);
	return true;
}
