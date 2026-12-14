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
#include "edzsevenzip.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <vector>

// Bundled public-domain LZMA SDK 7-Zip reader (decode only). The headers
// self-guard with EXTERN_C_BEGIN, so they are included directly from C++.
#include "lzma/7z.h"
#include "lzma/7zAlloc.h"
#include "lzma/7zCrc.h"
#include "lzma/7zFile.h"
#include "lzma/7zTypes.h"
#include "../../container/miniz/miniz.h"

namespace {
const size_t kInputBufSize = (size_t)1 << 18;

/**
	Where entry @p rel of the archive goes inside @p dest, or an empty
	string when the name leaves @p dest. Refused: an absolute name
	("/home/x", "//host/share/x"), any ':' (a drive "C:/x", or a hidden
	stream "file:x" on Windows), a part of the name ending in a dot or a
	space (Windows drops those, so ".. /x" would become "../x" after this
	check), and a name that climbs out with "..". Without this check, a
	crafted archive could write any file the user can write. Archives
	made on Windows never hold such names.
*/
QString pathInside(const QDir &dest, const QString &rel)
{
	if (rel.startsWith(QLatin1Char('/')) || QDir::isAbsolutePath(rel)
		|| rel.contains(QLatin1Char(':')))
		return QString();
	for (const QString &part : rel.split(QLatin1Char('/'))) {
		if (part != QLatin1String(".") && part != QLatin1String("..")
			&& (part.endsWith(QLatin1Char('.')) || part.endsWith(QLatin1Char(' '))))
			return QString();
	}
	const QString root = QDir::cleanPath(dest.absolutePath());
	const QString path = QDir::cleanPath(root + QLatin1Char('/') + rel);
	const QString inside = root.endsWith(QLatin1Char('/')) ? root : root + QLatin1Char('/');
	if (path != root && !path.startsWith(inside)) return QString();
	return path;
}
} // namespace

namespace {
/**
	The same for a ZIP archive: EPLAN reads data packages zipped as well,
	and some manufacturers (Lenze) ship them so.
*/
bool runZip(const QString &archivePath, const QString &destDir, QString &error,
	    const std::function<bool(const QString &)> &accept, quint64 maxBytes,
	    QVector<SevenZipEntry> *entries)
{
	// mapped, not read: an archive of several hundred MB is not copied
	// into memory. Not mz_zip_reader_init_file(): miniz opens the file with
	// fopen(), which on Windows takes no path with letters outside the
	// code page (a folder named in Turkish, say)
	QFile file(archivePath);
	if (!file.open(QIODevice::ReadOnly)) {
		error = QStringLiteral("Cannot open archive: %1").arg(archivePath);
		return false;
	}
	const uchar *bytes = file.size() > 0 ? file.map(0, file.size()) : nullptr;
	if (!bytes) {
		error = QStringLiteral("Cannot read archive: %1").arg(archivePath);
		return false;
	}

	mz_zip_archive zip;
	mz_zip_zero_struct(&zip);
	if (!mz_zip_reader_init_mem(&zip, bytes, size_t(file.size()), 0)) {
		error = QStringLiteral("zip decode failed: %1")
				.arg(QString::fromLatin1(mz_zip_get_error_string(mz_zip_get_last_error(&zip))));
		return false;
	}
	const QDir dest(destDir);
	quint64 unpacked = 0;
	bool ok = true;
	const mz_uint count = mz_zip_reader_get_num_files(&zip);
	for (mz_uint i = 0; i < count && ok; ++i) {
		mz_zip_archive_file_stat stat;
		if (!mz_zip_reader_file_stat(&zip, i, &stat)) continue;
		QString rel = QString::fromUtf8(stat.m_filename);
		rel.replace(QLatin1Char('\\'), QLatin1Char('/'));
		const bool is_dir = stat.m_is_directory || rel.endsWith(QLatin1Char('/'));
		while (rel.endsWith(QLatin1Char('/'))) rel.chop(1);
		if (rel.isEmpty()) continue;

		if (entries) {
			entries->append({rel, is_dir ? 0 : quint64(stat.m_uncomp_size), is_dir});
			continue;
		}
		if (accept && !accept(rel)) continue;
		if (!is_dir && maxBytes) {
			unpacked += stat.m_uncomp_size;
			if (unpacked > maxBytes) {
				error = QStringLiteral("The archive unpacks to more than %1 MB")
						.arg(maxBytes / (1024 * 1024));
				ok = false;
				break;
			}
		}
		const QString out_path = pathInside(dest, rel);
		if (out_path.isEmpty()) {
			error = QStringLiteral("Archive entry %1 lies outside the folder it is extracted to")
					.arg(rel);
			ok = false;
			break;
		}
		if (is_dir) {
			dest.mkpath(out_path);
			continue;
		}
		dest.mkpath(QFileInfo(out_path).path());
		// written as it is unpacked, not held in memory whole
		QFile f(out_path);
		if (!f.open(QIODevice::WriteOnly)) {
			error = QStringLiteral("Cannot write %1").arg(out_path);
			ok = false;
			break;
		}
		const auto write = [](void *opaque, mz_uint64, const void *buf, size_t n) -> size_t {
			QFile *out = static_cast<QFile *>(opaque);
			return out->write(static_cast<const char *>(buf), qint64(n)) == qint64(n) ? n : 0;
		};
		if (!mz_zip_reader_extract_to_callback(&zip, i, write, &f, 0)) {
			error = QStringLiteral("zip decode failed: %1").arg(rel);
			ok = false;
		}
	}
	mz_zip_reader_end(&zip);
	return ok;
}

/// does the file start as a ZIP archive ("PK")?
bool isZip(const QString &path)
{
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly)) return false;
	const QByteArray head = f.read(4);
	return head == QByteArray("PK\x03\x04", 4) || head == QByteArray("PK\x05\x06", 4);
}

/**
	Opens the archive, then lists its entries (@p entries not null) or
	extracts those @p accept takes into @p destDir.
*/
bool run(const QString &archivePath, const QString &destDir, QString &error,
	 const std::function<bool(const QString &)> &accept, quint64 maxBytes,
	 QVector<SevenZipEntry> *entries)
{
	error.clear();
	if (isZip(archivePath))
		return runZip(archivePath, destDir, error, accept, maxBytes, entries);

	ISzAlloc allocImp     = { SzAlloc, SzFree };
	ISzAlloc allocTempImp = { SzAllocTemp, SzFreeTemp };

	CFileInStream archiveStream;
#ifdef _WIN32
	if (InFile_OpenW(&archiveStream.file,
			 reinterpret_cast<const wchar_t *>(archivePath.utf16())) != 0)
#else
	const QByteArray apath = QFile::encodeName(archivePath);
	if (InFile_Open(&archiveStream.file, apath.constData()) != 0)
#endif
	{
		error = QStringLiteral("Cannot open archive: %1").arg(archivePath);
		return false;
	}

	FileInStream_CreateVTable(&archiveStream);
	archiveStream.wres = 0;

	CLookToRead2 lookStream;
	LookToRead2_CreateVTable(&lookStream, False);
	lookStream.buf = nullptr;

	SRes res = SZ_OK;
	lookStream.buf = static_cast<Byte *>(ISzAlloc_Alloc(&allocImp, kInputBufSize));
	if (!lookStream.buf) {
		res = SZ_ERROR_MEM;
	} else {
		lookStream.bufSize = kInputBufSize;
		lookStream.realStream = &archiveStream.vt;
		LookToRead2_INIT(&lookStream)
	}

	CrcGenerateTable();

	CSzArEx db;
	SzArEx_Init(&db);

	if (res == SZ_OK) {
		res = SzArEx_Open(&db, &lookStream.vt, &allocImp, &allocTempImp);
	}

	bool ok = (res == SZ_OK);
	if (ok) {
		const QDir dest(destDir);
		// Cache shared across entries of the same solid block (see SzArEx_Extract).
		UInt32 blockIndex = 0xFFFFFFFF;
		Byte *outBuffer = nullptr;
		size_t outBufferSize = 0;
		std::vector<UInt16> name;
		quint64 unpacked = 0;

		for (UInt32 i = 0; i < db.NumFiles && res == SZ_OK; ++i) {
			const BoolInt is_dir = SzArEx_IsDir(&db, i);

			const size_t len = SzArEx_GetFileNameUtf16(&db, i, nullptr);
			name.resize(len ? len : 1);
			SzArEx_GetFileNameUtf16(&db, i, name.data());
			QString rel = QString::fromUtf16(
				reinterpret_cast<const char16_t *>(name.data()));
			rel.replace(QLatin1Char('\\'), QLatin1Char('/'));
			if (rel.isEmpty()) {
				continue;
			}

			if (entries) {
				entries->append({rel, is_dir ? 0
						: static_cast<quint64>(SzArEx_GetFileSize(&db, i)),
						 bool(is_dir)});
				continue;
			}
			if (accept && !accept(rel)) {
				continue;
			}
			if (!is_dir && maxBytes) {
				unpacked += SzArEx_GetFileSize(&db, i);
				if (unpacked > maxBytes) {
					error = QStringLiteral("The archive unpacks to more than %1 MB")
							.arg(maxBytes / (1024 * 1024));
					res = SZ_ERROR_FAIL;
					break;
				}
			}

			const QString out_path = pathInside(dest, rel);
			if (out_path.isEmpty()) {
				error = QStringLiteral("Archive entry %1 lies outside the folder it is extracted to")
						.arg(rel);
				res = SZ_ERROR_FAIL;
				break;
			}

			if (is_dir) {
				dest.mkpath(out_path);
				continue;
			}

			dest.mkpath(QFileInfo(out_path).path());

			size_t offset = 0, outSizeProcessed = 0;
			res = SzArEx_Extract(&db, &lookStream.vt, i, &blockIndex,
					     &outBuffer, &outBufferSize,
					     &offset, &outSizeProcessed,
					     &allocImp, &allocTempImp);
			if (res != SZ_OK) {
				break;
			}

			QFile f(out_path);
			if (!f.open(QIODevice::WriteOnly)) {
				error = QStringLiteral("Cannot write %1").arg(out_path);
				res = SZ_ERROR_FAIL;
				break;
			}
			const qint64 want = static_cast<qint64>(outSizeProcessed);
			if (f.write(reinterpret_cast<const char *>(outBuffer + offset),
				    want) != want) {
				error = QStringLiteral("Short write to %1").arg(out_path);
				res = SZ_ERROR_FAIL;
				f.close();
				break;
			}
			f.close();
		}
		ISzAlloc_Free(&allocImp, outBuffer);
	}

	SzArEx_Free(&db, &allocImp);
	ISzAlloc_Free(&allocImp, lookStream.buf);
	File_Close(&archiveStream.file);

	if (res != SZ_OK) {
		if (error.isEmpty()) {
			error = QStringLiteral("7z decode failed (code %1)")
					.arg(static_cast<int>(res));
		}
		return false;
	}
	return true;
}
} // namespace

bool sevenZipExtract(const QString &archivePath, const QString &destDir,
		     QString &error)
{
	return run(archivePath, destDir, error, {}, 0, nullptr);
}

bool sevenZipExtract(const QString &archivePath, const QString &destDir,
		     QString &error,
		     const std::function<bool(const QString &)> &accept,
		     quint64 maxBytes)
{
	return run(archivePath, destDir, error, accept, maxBytes, nullptr);
}

bool sevenZipList(const QString &archivePath, QVector<SevenZipEntry> &entries,
		  QString &error)
{
	entries.clear();
	return run(archivePath, QString(), error, {}, 0, &entries);
}
