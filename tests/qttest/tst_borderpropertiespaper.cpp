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
#include "ui/borderpropertieswidget.h"
#include "qetapp.h"
#include "titleblocktemplate.h"
#include "qetunits.h"

#include <QtTest>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QSettings>
#include <QSpinBox>

TitleBlockTemplate *QETApp::defaultTitleBlockTemplate() { return nullptr; }
int TitleBlockTemplate::height() const { return 50; }

/**
	Issue 1662: choosing A4, A3 and A4 again in the folio properties gave
	different columns and rows the second time, because each paper size
	was fitted from the cells the previous one left.
*/
class tst_borderpropertiespaper : public QObject
{
	Q_OBJECT

	/// The setting "Keep the number of columns and rows"
	static constexpr const char *keep_key = "diagrameditor/paper_keeps_cell_count";

	private slots:
	void initTestCase()
	{
			//Settings of the tests, not of the user
		QCoreApplication::setOrganizationName(QStringLiteral("QElectroTech-tests"));
		QCoreApplication::setApplicationName(QStringLiteral("tst_borderpropertiespaper"));
		QSettings().remove(QLatin1String(keep_key));
	}

	void cleanupTestCase()
	{
		QSettings().remove(QLatin1String(keep_key));
	}

	void a4_a3_a4_gives_a4_back()
	{
		BorderProperties bp;
		BorderPropertiesWidget w(bp);
		w.setTitleBlockSize(50, Qt::BottomEdge, Qt::AlignTop);
		auto *paper = w.findChild<QComboBox *>("m_paper_cb");
		auto *orient = w.findChild<QComboBox *>("m_orientation_cb");
		auto *cw = w.findChild<QSpinBox *>("m_columns_width_sp");
		auto *rh = w.findChild<QSpinBox *>("m_rows_height_sp");
		auto *cc = w.findChild<QSpinBox *>("m_colums_count_sp");
		auto *rc = w.findChild<QSpinBox *>("m_rows_count_sp");
		QVERIFY(paper && orient && cw && rh && cc && rc);

		auto pick = [&](const char *name, int o) {
			paper->setCurrentIndex(paper->findText(name));
			orient->setCurrentIndex(o);
			emit paper->activated(paper->currentIndex());
		};
		int bad = 0;
		for (int width = 20 ; width <= 80 ; width += 3)
			for (int height = 20 ; height <= 90 ; height += 3)
			{
				cw->setValue(width);
				rh->setValue(height);
				pick("A4", 1);
				const QList<int> first{cc->value(), cw->value(), rc->value(), rh->value()};
				pick("A3", 1);
				pick("A4", 1);
				const QList<int> again{cc->value(), cw->value(), rc->value(), rh->value()};
				if (again != first) ++bad;
			}
		QCOMPARE(bad, 0);
	}

	/// Issue 1662: a folio with no paper size says which paper holds it
	/// and how much is left, so the last row can end at the title block
	void custom_folio_reports_free_space()
	{
		BorderProperties bp;
		BorderPropertiesWidget w(bp);
		w.setTitleBlockSize(50, Qt::BottomEdge, Qt::AlignTop);
		auto *label = w.findChildren<QLabel *>().last();
		auto *cw = w.findChild<QSpinBox *>("m_columns_width_sp");
		auto *rh = w.findChild<QSpinBox *>("m_rows_height_sp");
		cw->setValue(41);
		rh->setValue(47);
		QVERIFY2(label->text().contains("Smallest paper"), qPrintable(label->text()));
		QVERIFY2(label->text().contains("Folio size:"), qPrintable(label->text()));
	}

	/// Step 2 of docs/mm-scale.md: in a project drawn to scale the paper
	/// is 4 px/mm less 10 mm on each edge (A3 landscape 400 x 277 mm =
	/// 1600 x 1108 px), otherwise the whole sheet at 96 dpi as before,
	/// and the folio is recognised as that paper in either
	void paper_follows_pixels_per_mm()
	{
			//What the folio may leave: 3 px at 96 dpi, under 3 mm to scale
			//(whole-pixel cells; centred, under 1.5 mm more on each edge)
		struct Case { qreal px_per_mm; int width; int height; const char *size; int slack; };
		for (const Case &c : {Case{0, 1587, 1123, "Folio size: 4", 3},
				      Case{QetUnits::defaultPxPerMm, 1600, 1108,
					   "mm, 10 mm in from each edge", 11}})
		{
			BorderProperties bp;
			BorderPropertiesWidget w(bp);
			w.setPxPerMm(c.px_per_mm);
			w.setTitleBlockSize(50, Qt::BottomEdge, Qt::AlignTop);
			auto *paper = w.findChild<QComboBox *>("m_paper_cb");
			auto *orient = w.findChild<QComboBox *>("m_orientation_cb");
			auto *cw = w.findChild<QSpinBox *>("m_columns_width_sp");
			auto *rh = w.findChild<QSpinBox *>("m_rows_height_sp");
			auto *cc = w.findChild<QSpinBox *>("m_colums_count_sp");
			auto *rc = w.findChild<QSpinBox *>("m_rows_count_sp");
			paper->setCurrentIndex(paper->findText("A3"));
			orient->setCurrentIndex(0);
			emit paper->activated(paper->currentIndex());

				//Header 20 x 20 px, the line, the title block below
			const BorderProperties &p = w.properties();
			const int left_w = c.width - (qRound(p.rows_header_width) + 1 + cc->value() * cw->value());
			const int left_h = c.height - 50 - (qRound(p.columns_header_height) + 1 + rc->value() * rh->value());
			QVERIFY2(left_w >= 0 && left_w <= c.slack && left_h >= 0 && left_h <= c.slack,
				 qPrintable(QStringLiteral("%1, %2 px left").arg(left_w).arg(left_h)));

				//Changing nothing, the paper is found again
			w.setProperties(w.properties());
			QCOMPARE(paper->currentText(), QString("A3"));
			QCOMPARE(orient->currentIndex(), 0);
			auto *label = w.findChildren<QLabel *>().last();
			QVERIFY2(label->text().contains(QString::fromUtf8(c.size)), qPrintable(label->text()));
		}
	}

	/// The paper follows the module M of the project: A3 landscape less
	/// its margins is (420 - 40) * 10 / M px wide
	void paper_follows_the_module_data()
	{
		QTest::addColumn<qreal>("module");
		QTest::newRow("M 1.8") << 1.8;
		QTest::newRow("M 2.5") << 2.5;
		QTest::newRow("M 5.0") << 5.0;
	}

	void paper_follows_the_module()
	{
		QFETCH(qreal, module);
		BorderProperties bp;
		BorderPropertiesWidget w(bp);
		w.setPxPerMm(QetUnits::pxPerMmFor(module));
		w.setTitleBlockSize(50, Qt::BottomEdge, Qt::AlignTop);
		auto *paper = w.findChild<QComboBox *>("m_paper_cb");
		auto *orient = w.findChild<QComboBox *>("m_orientation_cb");
		auto *cw = w.findChild<QSpinBox *>("m_columns_width_sp");
		auto *cc = w.findChild<QSpinBox *>("m_colums_count_sp");
		paper->setCurrentIndex(paper->findText("A3"));
		orient->setCurrentIndex(0);
		emit paper->activated(paper->currentIndex());
		const int width = qRound((420 - 2 * QetUnits::sheetMarginMm) * 10 / module);
		const BorderProperties &p = w.properties();
		const int used = qRound(p.rows_header_width) + 1 + cc->value() * cw->value();
		QVERIFY2(width - used >= 0 && (width - used) / QetUnits::pxPerMmFor(module) < 5,
			 qPrintable(QStringLiteral("%1 of %2").arg(used).arg(width)));
	}

	/// What a folio leaves of its paper, less the margins, stays under
	/// 5 mm however many pixels that is (cells are whole pixels, at M = 5
	/// one px is 0.5 mm), so centred the frame is within 2.5 mm of the
	/// margin from the edge
	void leftover_stays_small_data()
	{
		QTest::addColumn<qreal>("module");
		QTest::newRow("M 1.8") << 1.8;
		QTest::newRow("M 2.5") << 2.5;
		QTest::newRow("M 5.0") << 5.0;
	}

	void leftover_stays_small()
	{
		QFETCH(qreal, module);
		const qreal px_per_mm = QetUnits::pxPerMmFor(module);
		BorderProperties bp;
		BorderPropertiesWidget w(bp);
		w.setPxPerMm(px_per_mm);
		w.setTitleBlockSize(50, Qt::BottomEdge, Qt::AlignTop);
		auto *paper = w.findChild<QComboBox *>("m_paper_cb");
		auto *orient = w.findChild<QComboBox *>("m_orientation_cb");
		auto *cw = w.findChild<QSpinBox *>("m_columns_width_sp");
		auto *rh = w.findChild<QSpinBox *>("m_rows_height_sp");
		auto *cc = w.findChild<QSpinBox *>("m_colums_count_sp");
		auto *rc = w.findChild<QSpinBox *>("m_rows_count_sp");
		int bad = 0;
		QStringList seen;
		for (const char *name : {"A3"})
			for (const QSize &start : {QSize(24, 24), QSize(60, 80), QSize(50, 50), QSize(30, 40)})
				{
					const int width = start.width();
					const int height = start.height();
					cw->setValue(width);
					rh->setValue(height);
					paper->setCurrentIndex(paper->findText(name));
					orient->setCurrentIndex(0);
					emit paper->activated(paper->currentIndex());
					const BorderProperties &p = w.properties();
					const bool a3 = QLatin1String(name) == QLatin1String("A3");
					const int margins = 2 * QetUnits::sheetMarginMm;
					const int page_w = qRound(((a3 ? 420 : 297) - margins) * px_per_mm);
					const int page_h = qRound(((a3 ? 297 : 210) - margins) * px_per_mm);
					const int left_w = page_w - (qRound(p.rows_header_width) + 1 + cc->value() * cw->value());
					const int left_h = page_h - 50 - (qRound(p.columns_header_height) + 1 + rc->value() * rh->value());
					seen << QStringLiteral("%1x%2: %3, %4 px")
						.arg(width).arg(height).arg(left_w).arg(left_h);
					if (left_w < 0 || left_h < 0
						|| left_w / px_per_mm >= 5 || left_h / px_per_mm >= 5)
						++bad;
				}
		QVERIFY2(bad == 0, qPrintable(seen.join(QStringLiteral("; "))));
	}

	/// A folio laid out for the other scale is a custom size
	void paper_of_other_scale_is_custom()
	{
		BorderProperties bp;
		BorderPropertiesWidget w(bp);
		w.setTitleBlockSize(50, Qt::BottomEdge, Qt::AlignTop);
		auto *paper = w.findChild<QComboBox *>("m_paper_cb");
		paper->setCurrentIndex(paper->findText("A3"));
		emit paper->activated(paper->currentIndex());
		w.setProperties(w.properties());
		QCOMPARE(paper->currentText(), QString("A3"));
		w.setPxPerMm(QetUnits::defaultPxPerMm);
		QCOMPARE(paper->currentText(), QString("Custom"));
		w.setPxPerMm(0);
		QCOMPARE(paper->currentText(), QString("A3"));
	}
	/// Issue 2152: the folio size under the paper size follows a paper
	/// size picked, not only a folio opened again
	void folio_size_follows_the_paper()
	{
		BorderProperties bp;
		BorderPropertiesWidget w(bp);
		w.setTitleBlockSize(50, Qt::BottomEdge, Qt::AlignTop);
		auto *paper = w.findChild<QComboBox *>("m_paper_cb");
		auto *label = w.findChildren<QLabel *>().last();
		const QString before = label->text();
		paper->setCurrentIndex(paper->findText("A3"));
		emit paper->activated(paper->currentIndex());
		const QString picked = label->text();
		QVERIFY2(picked != before, qPrintable(picked));
		w.setProperties(w.properties());
		QCOMPARE(label->text(), picked);
	}

	/// Issue 2152: with "Keep the number of columns and rows" a paper
	/// size changes the size of the cells, not their number
	void paper_keeps_the_cell_count()
	{
		BorderProperties bp;
		BorderPropertiesWidget w(bp);
		w.setTitleBlockSize(50, Qt::BottomEdge, Qt::AlignTop);
		auto *paper = w.findChild<QComboBox *>("m_paper_cb");
		auto *orient = w.findChild<QComboBox *>("m_orientation_cb");
		auto *keep = w.findChild<QCheckBox *>("m_keep_cells_cb");
		auto *cw = w.findChild<QSpinBox *>("m_columns_width_sp");
		auto *rh = w.findChild<QSpinBox *>("m_rows_height_sp");
		auto *cc = w.findChild<QSpinBox *>("m_colums_count_sp");
		auto *rc = w.findChild<QSpinBox *>("m_rows_count_sp");
		QVERIFY(paper && orient && keep && cw && rh && cc && rc);
		QVERIFY(!keep->isChecked());	// off by default
		keep->setChecked(true);
		cc->setValue(10);
		rc->setValue(4);
		auto pick = [&](const char *name) {
			paper->setCurrentIndex(paper->findText(name));
			orient->setCurrentIndex(0);
			emit paper->activated(paper->currentIndex());
		};
		for (const char *name : {"A3", "A4", "A2", "A4"})
		{
			pick(name);
			QCOMPARE(cc->value(), 10);
			QCOMPARE(rc->value(), 4);
				//The folio fills the paper to a pixel per cell
			const BorderProperties &p = w.properties();
			const int page_w = qRound((QString(name) == "A3" ? 420 : QString(name) == "A2" ? 594 : 297)
						  * 96.0 / 25.4);
			const int left_w = page_w - (qRound(p.rows_header_width) + 1 + cc->value() * cw->value());
			QVERIFY2(left_w >= 0 && left_w < 10, qPrintable(QString::number(left_w)));
				//and the paper is found again
			w.setProperties(w.properties());
			QCOMPARE(paper->currentText(), QString(name));
		}

			//Off, the cells keep their size again
		keep->setChecked(false);
		pick("A3");
		QVERIFY(cc->value() != 10 || rc->value() != 4);

			//The choice is remembered for the next folio
		keep->setChecked(true);
		BorderPropertiesWidget next(bp);
		QVERIFY(next.findChild<QCheckBox *>("m_keep_cells_cb")->isChecked());
		keep->setChecked(false);
	}
};

QTEST_MAIN(tst_borderpropertiespaper)
#include "tst_borderpropertiespaper.moc"
