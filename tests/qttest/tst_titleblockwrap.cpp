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
#include "createdxf.h"
#include "qetapptest.h"
#include "titleblock/templatecellwidget.h"
#include "titleblock/templatecommands.h"
#include "titleblockcell.h"
#include "titleblocktemplate.h"

#include <QCheckBox>
#include <QDomDocument>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <QUndoStack>
#include <QtTest>

/**
	A title block cell can wrap a long text onto several lines instead of
	shrinking it (issue #2347). A cell without the option is drawn and saved
	as before, and a line break written by hand in the template starts a
	line in both.
*/
class tst_titleblockwrap : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;
	static constexpr int Width = 200;

	static bool load(TitleBlockTemplate &tpl, const QString &text,
			 const QString &attributes, int height)
	{
		QDomDocument doc;
		const QString xml = QStringLiteral(
			"<titleblocktemplate name=\"t\"><information/><logos/>"
			"<grid cols=\"%4;\" rows=\"%3;\">"
			"<field row=\"0\" col=\"0\" name=\"x\" fontsize=\"9\""
			" displaylabel=\"false\" align=\"left\" valign=\"center\" %2>"
			"<value><translation lang=\"en\">%1</translation></value>"
			"<label><translation lang=\"en\">Title</translation></label>"
			"</field></grid></titleblocktemplate>")
			.arg(text, attributes).arg(height).arg(Width);
		return doc.setContent(xml)
			&& tpl.loadFromXmlElement(doc.documentElement());
	}

	static QImage draw(const TitleBlockTemplate &tpl, int height,
			   const DiagramContext &context = DiagramContext())
	{
		QImage image(Width + 1, height + 1, QImage::Format_ARGB32);
		image.fill(Qt::white);
		QPainter painter(&image);
		tpl.render(painter, context, Width);
		return image;
	}

		/// The rows of pixels drawn on inside the border, one entry for
		/// each line of text: its first row and its last
	static QList<QPair<int, int>> bands(const QImage &image)
	{
		QList<QPair<int, int>> found;
		bool inside = false;
		for (int y = 2 ; y < image.height() - 3 ; ++y) {
			bool ink = false;
			for (int x = 2 ; x < image.width() - 3 && !ink ; ++x)
				ink = image.pixelColor(x, y) != QColor(Qt::white);
			if (ink && !inside) found << qMakePair(y, y);
			if (ink) found.last().second = y;
			inside = ink;
		}
		return found;
	}

		/// The texts of the DXF export, in the order they are written,
		/// and their height
	QStringList dxf(const TitleBlockTemplate &tpl, int height,
			QList<double> *heights = nullptr)
	{
		QString path = m_dir.filePath(QStringLiteral("t.dxf"));
		QFile::remove(path);
		QRectF rect(0, 0, Width, height);
		tpl.renderDxf(rect, DiagramContext(), Width, path, 0, QTransform());
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly)) return {};
		const QStringList all = QString::fromUtf8(file.readAll())
			.split(QStringLiteral("\r\n"));
		QStringList texts;
		bool text = false;
		for (int i = 0 ; i + 1 < all.size() ; i += 2) {
			const int code = all.at(i).trimmed().toInt();
			if (code == 0) text = all.at(i + 1) == QLatin1String("TEXT");
			if (text && code == 1) texts << all.at(i + 1).trimmed();
			if (text && code == 40 && heights)
				*heights << all.at(i + 1).toDouble();
		}
		return texts;
	}

		/// Capitals only: no letter goes under the line, so that the
		/// lines of a text stay apart
	const QString m_long = QStringLiteral(
		"MOTOR STARTER OF THE MAIN CONVEYOR AND ITS SAFETY CIRCUIT");
	const QString m_wrap = QStringLiteral("wrap=\"true\"");

private slots:
		/// The option is off unless the template says so, and only then
		/// is it written
	void savedOnlyWhenSet()
	{
		for (const bool wrap : {false, true}) {
			TitleBlockTemplate tpl;
			QVERIFY(load(tpl, m_long, wrap ? m_wrap : QString(), 60));
			QCOMPARE(tpl.cell(0, 0)->wrap, wrap);
			QDomDocument out;
			QDomElement root = out.createElement(QStringLiteral("t"));
			out.appendChild(root);
			QVERIFY(tpl.saveToXmlElement(root));
			QCOMPARE(out.toString().contains(m_wrap), wrap);
			TitleBlockCell copy;
			copy.loadContentFromCell(*tpl.cell(0, 0));
			QCOMPARE(copy.wrap, wrap);
		}
	}

	void aLongTextGoesOnToTheNextLine()
	{
		TitleBlockTemplate one, wrapped, small;
		QVERIFY(load(one, m_long, QString(), 60));
		QVERIFY(load(wrapped, m_long, m_wrap, 60));
		QVERIFY(load(small, QStringLiteral("MOTOR"), QString(), 60));
		QCOMPARE(bands(draw(one, 60)).size(), 1);
		const auto lines = bands(draw(wrapped, 60));
		QVERIFY(lines.size() >= 2);
			//At the size set for the cell
		const auto full = bands(draw(small, 60)).first();
		QVERIFY(qAbs((lines.first().second - lines.first().first)
			     - (full.second - full.first)) <= 1);
			//And in the middle of it
		QVERIFY(qAbs(lines.first().first + lines.last().second - 60) <= 6);
	}

		/// A text that fits is drawn as without the option
	void aShortTextIsTheSame()
	{
		TitleBlockTemplate plain, wrapped;
		QVERIFY(load(plain, QStringLiteral("MOTOR"), QString(), 30));
		QVERIFY(load(wrapped, QStringLiteral("MOTOR"), m_wrap, 30));
		QCOMPARE(draw(wrapped, 30), draw(plain, 30));
	}

		/// A line break written in the template by hand, as the forum
		/// advises, with the option and without
	void lineBreaksByHandAreKept_data()
	{
		QTest::addColumn<QString>("text");
		QTest::newRow("reference") << "MOTOR&#10;STARTER&#10;MAIN";
		QTest::newRow("typed") << "MOTOR\nSTARTER\nMAIN";
		QTest::newRow("carriage return") << "MOTOR&#13;&#10;STARTER&#13;&#10;MAIN";
	}

	void lineBreaksByHandAreKept()
	{
		QFETCH(QString, text);
		const QStringList expected{QStringLiteral("MOTOR"),
			QStringLiteral("STARTER"), QStringLiteral("MAIN")};
		for (const QString &attributes : {QString(), m_wrap}) {
			TitleBlockTemplate tpl;
			QVERIFY(load(tpl, text, attributes, 80));
			QCOMPARE(bands(draw(tpl, 80)).size(), 3);
			QCOMPARE(dxf(tpl, 80), expected);
		}
	}

		/// A long line of such a text is wrapped, the others stay
	void aLongLineAmongLineBreaks()
	{
		TitleBlockTemplate tpl;
		QVERIFY(load(tpl, QStringLiteral("FIRST&#10;") + m_long
				  + QStringLiteral("&#10;LAST"), m_wrap, 120));
		const QStringList lines = dxf(tpl, 120);
		QVERIFY(lines.size() >= 4);
		QCOMPARE(lines.first(), QStringLiteral("FIRST"));
		QCOMPARE(lines.last(), QStringLiteral("LAST"));
		QCOMPARE(lines.mid(1, lines.size() - 2).join(QLatin1Char(' ')), m_long);
		QCOMPARE(bands(draw(tpl, 120)).size(), lines.size());
	}

		/// No word is lost or cut, and the DXF has the lines of the screen,
		/// for a cell with its own colours and a label too
	void theSameLinesInDxf_data()
	{
		QTest::addColumn<QString>("attributes");
		QTest::newRow("plain") << QString();
		QTest::newRow("coloured")
			<< QStringLiteral("value-color=\"#ff0000ff\" value-font=\"%1\"")
				.arg(QFont(QStringLiteral("Sans Serif"), 12).toString());
	}

	void theSameLinesInDxf()
	{
		QFETCH(QString, attributes);
		TitleBlockTemplate tpl;
		QVERIFY(load(tpl, m_long, m_wrap + QLatin1Char(' ') + attributes, 120));
		tpl.cell(0, 0)->display_label = true;
		const QStringList lines = dxf(tpl, 120);
		QVERIFY(lines.size() >= 2);
		QCOMPARE(lines.join(QLatin1Char(' ')), QStringLiteral("Title: ") + m_long);
		for (const int side : {Qt::AlignLeft, Qt::AlignHCenter, Qt::AlignRight}) {
			tpl.cell(0, 0)->alignment = side | Qt::AlignVCenter;
			QCOMPARE(bands(draw(tpl, 120)).size(), lines.size());
			QCOMPARE(dxf(tpl, 120), lines);
		}
	}

		/// Lines too high for the cell, or a word too wide, are reduced
		/// when the cell adjusts its font size, and only then
	void reducedWhenItDoesNotFit()
	{
		TitleBlockTemplate high, low, word, fixed;
		QList<double> normal, reduced, unbroken, kept;
		QVERIFY(load(high, m_long, m_wrap, 120));
		QVERIFY(load(low, m_long, m_wrap, 22));
		QVERIFY(load(word, QString(60, QLatin1Char('M')), m_wrap, 120));
		QVERIFY(load(fixed, m_long, m_wrap
			     + QStringLiteral(" hadjust=\"false\""), 22));
		dxf(high, 120, &normal);
		dxf(low, 22, &reduced);
		QCOMPARE(dxf(word, 120, &unbroken).size(), 1);
		dxf(fixed, 22, &kept);
		QVERIFY(reduced.first() < normal.first());
		QVERIFY(unbroken.first() < normal.first());
		QCOMPARE(kept.first(), normal.first());

			//Two lines or more, larger than the one line it was
		TitleBlockTemplate one;
		QVERIFY(load(one, m_long, QString(), 30));
		TitleBlockTemplate two;
		QVERIFY(load(two, m_long, m_wrap, 30));
		const auto before = bands(draw(one, 30));
		const auto after = bands(draw(two, 30));
		QCOMPARE(before.size(), 1);
		QVERIFY(after.size() >= 2);
		QVERIFY(after.first().second - after.first().first
			> before.first().second - before.first().first);
	}

		/// The folio title, a variable, is wrapped once replaced
	void aVariableIsWrapped()
	{
		TitleBlockTemplate tpl;
		QVERIFY(load(tpl, QStringLiteral("%{title}"), m_wrap, 60));
		DiagramContext context;
		context.addValue(QStringLiteral("title"), m_long);
		QVERIFY(bands(draw(tpl, 60, context)).size() >= 2);
	}

		/// The box in the title block editor, and Ctrl+Z
	void theBoxIsOneUndoStep()
	{
		TitleBlockTemplate tpl;
		QVERIFY(load(tpl, m_long, QString(), 60));
		TitleBlockTemplateCellWidget widget(&tpl);
		widget.edit(tpl.cell(0, 0));
		QCheckBox *box = nullptr;
		for (QCheckBox *one : widget.findChildren<QCheckBox *>())
			if (one->text().startsWith(QStringLiteral("Wrap"))) box = one;
		QVERIFY(box);
		QVERIFY(!box->isChecked());
		QUndoStack stack;
		connect(&widget, &TitleBlockTemplateCellWidget::cellModified, this,
			[&stack](ModifyTitleBlockCellCommand *command) {
				stack.push(command);
			});
		box->click();
		QCOMPARE(stack.count(), 1);
		QVERIFY(tpl.cell(0, 0)->wrap);
		stack.undo();
		QVERIFY(!tpl.cell(0, 0)->wrap);
	}
};

QET_APP_TEST_MAIN(tst_titleblockwrap)
#include "tst_titleblockwrap.moc"
