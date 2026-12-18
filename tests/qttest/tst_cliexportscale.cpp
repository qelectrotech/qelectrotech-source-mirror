// SPDX-License-Identifier: GPL-2.0-or-later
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
#include "qettesttimeout.h"

#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSvgRenderer>
#include <QTemporaryDir>
#include <QtTest>
#ifdef QET_HAS_QTPDF
#include <QPdfDocument>
#endif

/**
	--export-svg and --export-pdf draw a folio as --export-png does,
	whatever the screen's resolution: 96 dpi on most screens, 72 on macOS.
	Drawn straight onto a device of another resolution, each symbol
	changed size around its origin and left its wires (#2164). ctest runs
	this test twice, with QT_FONT_DPI=96 and QT_FONT_DPI=72.
*/
class TestCliExportScale : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;
	QImage m_png;

		/// Export the example folio to @p format; the files written.
	QStringList exportTo(const QString &format)
	{
		const QString out = m_dir.filePath(format);
		QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
		env.insert(QStringLiteral("QT_QPA_PLATFORM"),
			   QStringLiteral("offscreen"));
		env.insert(QStringLiteral("HOME"),
			   m_dir.filePath(QStringLiteral("home")));
		env.insert(QStringLiteral("XDG_CONFIG_HOME"),
			   m_dir.filePath(QStringLiteral("home/config")));
		env.insert(QStringLiteral("XDG_DATA_HOME"),
			   m_dir.filePath(QStringLiteral("home/data")));
		QProcess proc;
		proc.setProcessEnvironment(env);
		proc.start(QStringLiteral(QET_TEST_BINARY_PATH),
			   {QStringLiteral("--common-elements-dir=" QET_ELEMENTS_DIR "/"),
			    QStringLiteral("--export-") + format,
			    QStringLiteral(QET_EXAMPLES_DIR "/schema_indus.qet"),
			    format == QLatin1String("pdf")
				? out + QStringLiteral(".pdf") : out});
		if (!proc.waitForFinished(QetTest::timeout(300000))
		    || proc.exitCode() != 0)
			return {};
		if (format == QLatin1String("pdf"))
			return {out + QStringLiteral(".pdf")};
		QStringList files;
		for (const QString &name : QDir(out).entryList(QDir::Files))
			files << QDir(out).filePath(name);
		return files;
	}

		/// The share of the dark pixels of @p a that have a dark pixel
		/// of @p b within 2 pixels.
	static qreal overlap(const QImage &a, const QImage &b)
	{
		auto dark = [](const QImage &image, int x, int y) {
			return qGray(image.pixel(x, y)) < 128;
		};
		int total = 0;
		int matched = 0;
		for (int y = 2 ; y < a.height() - 2 ; ++y) {
			for (int x = 2 ; x < a.width() - 2 ; ++x) {
				if (!dark(a, x, y))
					continue;
				++total;
				bool found = false;
				for (int dy = -2 ; dy <= 2 && !found ; ++dy)
					for (int dx = -2 ; dx <= 2 && !found ; ++dx)
						found = dark(b, x + dx, y + dy);
				if (found)
					++matched;
			}
		}
		return total ? qreal(matched) / total : 0;
	}

		/// How much @p image and the PNG export draw the same. Before
		/// #2164 the SVG at 96 dpi and the PDF at 72 dpi scored 0.87,
		/// since then 0.96 and up: texts differ a little, symbols no more.
	static constexpr qreal same = 0.93;

	qreal likePng(const QImage &image) const
	{
		return qMin(overlap(m_png, image), overlap(image, m_png));
	}

	static QImage onWhite(const QSize &size)
	{
		QImage image(size, QImage::Format_RGB32);
		image.fill(Qt::white);
		return image;
	}

private slots:
	void initTestCase()
	{
		QVERIFY(m_dir.isValid());
		const QStringList png = exportTo(QStringLiteral("png"));
		QCOMPARE(png.size(), 1);
		const QImage image(png.first());
		QVERIFY(!image.isNull());
		m_png = onWhite(image.size());
		QPainter(&m_png).drawImage(0, 0, image);
	}

	void svgDrawsLikePng()
	{
		const QStringList svg = exportTo(QStringLiteral("svg"));
		QCOMPARE(svg.size(), 1);
		QSvgRenderer renderer(svg.first());
		QVERIFY(renderer.isValid());
		QImage image = onWhite(m_png.size());
		{
			QPainter painter(&image);
			renderer.render(&painter);
		}
		const qreal like = likePng(image);
		QVERIFY2(like > same, qPrintable(QString::number(like)));
	}

	void pdfDrawsLikePng()
	{
#ifdef QET_HAS_QTPDF
		const QStringList pdf = exportTo(QStringLiteral("pdf"));
		QCOMPARE(pdf.size(), 1);
		QPdfDocument document;
		QCOMPARE(document.load(pdf.first()), QPdfDocument::Error::None);
		QImage image = onWhite(m_png.size());
		QPainter(&image).drawImage(0, 0, document.render(0, m_png.size()));
		const qreal like = likePng(image);
		QVERIFY2(like > same, qPrintable(QString::number(like)));
#else
		QSKIP("QtPdf is not available");
#endif
	}
};

	//Not QTEST_MAIN: it sets Qt::AA_Use96Dpi, which hides the screen's
	//resolution this test is about.
int main(int argc, char **argv)
{
	QGuiApplication app(argc, argv);
	TestCliExportScale test;
	return QTest::qExec(&test, argc, argv);
}
#include "tst_cliexportscale.moc"
