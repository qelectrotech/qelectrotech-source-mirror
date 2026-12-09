// SPDX-License-Identifier: GPL-2.0-or-later
/*
	--export-pdf --embed-project puts the project into the PDF as an
	attachment (discussion #2124): an embedded file a PDF viewer lists, the
	.qet "Save a copy for older versions" writes, added as an incremental
	update. Checked here through the real binary: the file is a valid PDF
	(every xref section points at its objects), the attachment unpacks to the
	size and checksum it states, and it is the very file --resave writes of
	the project. Without the switch nothing is attached.
*/
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>
#include "qettesttimeout.h"

class tst_pdfembedproject : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;
	int m_run = 0;

	QString project() const
	{
		return QStringLiteral(QET_EXAMPLES_DIR) + QStringLiteral("/741.qet");
	}

	/// Runs QElectroTech with @p args then the output file, with
	/// SOURCE_DATE_EPOCH set, in a process of its own; the output file
	QByteArray run(QStringList args, const QString &suffix)
	{
		const int run = m_run++;
		const QString home = m_dir.filePath(QStringLiteral("home%1").arg(run));
		const QString tmp = m_dir.filePath(QStringLiteral("tmp%1").arg(run));
		const QString out = m_dir.filePath(QStringLiteral("out%1").arg(run) + suffix);
		QDir().mkpath(home);
		QDir().mkpath(tmp);
		QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
		env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
		env.insert(QStringLiteral("HOME"), home);
		env.insert(QStringLiteral("XDG_CONFIG_HOME"), home + QStringLiteral("/.config"));
		env.insert(QStringLiteral("XDG_DATA_HOME"), home + QStringLiteral("/.local/share"));
		env.insert(QStringLiteral("TMPDIR"), tmp);
		env.insert(QStringLiteral("SOURCE_DATE_EPOCH"), QStringLiteral("1700000000"));

		args.insert(2, out);
		QProcess proc;
		proc.setProcessEnvironment(env);
		proc.start(QStringLiteral(QET_TEST_BINARY_PATH), args);
		if (!proc.waitForFinished(QetTest::timeout(120000)) || proc.exitCode() != 0)
			return {};
		QFile file(out);
		if (!file.open(QIODevice::ReadOnly))
			return {};
		return file.readAll();
	}

	QByteArray exportPdf(const QString &source, bool embed)
	{
		QStringList args{QStringLiteral("--export-pdf"), source};
		if (embed)
			args << QStringLiteral("--embed-project");
		return run(args, QStringLiteral(".pdf"));
	}

	/// Every xref section, from the last back along /Prev, lists each of
	/// its objects where the object is.
	static bool xrefsMatch(const QByteArray &pdf, int *sections)
	{
		*sections = 0;
		static const QRegularExpression startxref(QStringLiteral(R"(startxref\s+(\d+))"));
		const auto last = startxref.match(QString::fromLatin1(pdf.right(64)));
		if (!last.hasMatch())
			return false;
		int xref = last.captured(1).toInt();
		while (xref >= 0) {
			if (!pdf.mid(xref).startsWith("xref\n"))
				return false;
			++*sections;
			const int trailer = pdf.indexOf("trailer", xref);
			const QList<QByteArray> lines =
				pdf.mid(xref, trailer - xref).split('\n');
			int i = 1;
			while (i < lines.size() && !lines.at(i).isEmpty()) {
				const QList<QByteArray> header = lines.at(i).split(' ');
				const int first = header.value(0).toInt();
				const int count = header.value(1).toInt();
				for (int k = 0; k < count; ++k) {
					const QList<QByteArray> entry = lines.value(i + 1 + k).split(' ');
					if (entry.value(2) != "n")
						continue;
					const QByteArray obj = QByteArray::number(first + k) + " 0 obj";
					if (pdf.mid(entry.value(0).toInt(), obj.size()) != obj)
						return false;
				}
				i += 1 + count;
			}
			static const QRegularExpression prev(QStringLiteral(R"(/Prev (\d+))"));
			const int end = pdf.indexOf("startxref", trailer);
			const auto p = prev.match(QString::fromLatin1(pdf.mid(trailer, end - trailer)));
			xref = p.hasMatch() ? p.captured(1).toInt() : -1;
		}
		return true;
	}

	/// The one embedded file of @p pdf, unpacked; empty if it does not
	/// have the size and checksum its /Params state.
	static QByteArray attachment(const QByteArray &pdf)
	{
		const int type = pdf.indexOf("/Type /EmbeddedFile\n");
		if (type == -1 || pdf.indexOf("/Type /EmbeddedFile\n", type + 1) != -1)
			return {};
		const int streamAt = pdf.indexOf("stream\n", type);
		const QString dict = QString::fromLatin1(pdf.mid(type, streamAt - type));
		static const QRegularExpression length(QStringLiteral(R"(/Length (\d+))"));
		static const QRegularExpression params(
			QStringLiteral(R"(/Params << /Size (\d+) /CheckSum <([0-9A-F]+)> >>)"));
		const auto l = length.match(dict);
		const auto p = params.match(dict);
		if (!l.hasMatch() || !p.hasMatch() || !dict.contains(QLatin1String("/Filter /FlateDecode")))
			return {};
		const QByteArray packed = pdf.mid(streamAt + 7, l.captured(1).toInt());
		const int size = p.captured(1).toInt();
		// qUncompress() wants the size first, as qCompress() writes it
		QByteArray framed(4, '\0');
		framed[0] = char(size >> 24);
		framed[1] = char(size >> 16);
		framed[2] = char(size >> 8);
		framed[3] = char(size);
		const QByteArray data = qUncompress(framed + packed);
		if (data.size() != size
			|| QCryptographicHash::hash(data, QCryptographicHash::Md5).toHex().toUpper()
				   != p.captured(2).toLatin1())
			return {};
		return data;
	}

private slots:
	void initTestCase()
	{
		QVERIFY(m_dir.isValid());
		QVERIFY(QFile::exists(QStringLiteral(QET_TEST_BINARY_PATH)));
		QVERIFY2(QFile::exists(project()), "examples/741.qet not found");
	}

	void nothingAttachedWithoutTheSwitch()
	{
		const QByteArray pdf = exportPdf(project(), false);
		QVERIFY(!pdf.isEmpty());
		QVERIFY(!pdf.contains("/EmbeddedFiles"));
		QVERIFY(!pdf.contains("/Prev "));
	}

	void projectAttached()
	{
		const QByteArray plain = exportPdf(project(), false);
		const QByteArray pdf = exportPdf(project(), true);
		QVERIFY(!pdf.isEmpty());

		// What Qt wrote is kept as it was; the attachment comes after it.
		QVERIFY(pdf.size() > plain.size());
		int sections = 0;
		QVERIFY2(xrefsMatch(pdf, &sections), "an xref section does not match the file");
		QCOMPARE(sections, 2);
		QVERIFY(pdf.contains("/EmbeddedFiles << /Names [<FEFF"));
		QVERIFY(pdf.contains("/AF ["));
		QVERIFY(pdf.contains("/AFRelationship /Source"));
		QVERIFY(pdf.contains("/Subtype /application#2Fxml"));
		// the name, UTF-16: "741.qet"
		QVERIFY(pdf.contains("/UF <FEFF003700340031002E007100650074>"));

		const QByteArray qet = attachment(pdf);
		QVERIFY2(!qet.isEmpty(), "no embedded file, or not the size and checksum it states");
		QVERIFY(qet.contains("<project"));

		// The file "Save a copy for older versions" and --resave write
		const QByteArray resaved =
			run({QStringLiteral("--resave"), project()}, QStringLiteral(".qet"));
		QVERIFY(!resaved.isEmpty());
		QVERIFY2(qet == resaved, "the attached project is not the file --resave writes");
	}

	void sameBytesEveryRun()
	{
		const QByteArray first = exportPdf(project(), true);
		QVERIFY(!first.isEmpty());
		QVERIFY2(!first.contains("6f1c2d4e-9a3b-4c5d-8e7f-0a1b2c3d4e5f"),
				 "the placeholder document id was left in the file");
		QVERIFY2(exportPdf(project(), true) == first,
				 "two exports with the project attached differ");
	}
};

QTEST_GUILESS_MAIN(tst_pdfembedproject)
#include "tst_pdfembedproject.moc"
