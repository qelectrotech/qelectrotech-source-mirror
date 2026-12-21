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
#include "qetapptest.h"

#include "TerminalStrip/GraphicsItem/properties/terminalstriplayoutpattern.h"
#include "TerminalStrip/GraphicsItem/terminalstripdrawer.h"
#include "TerminalStrip/GraphicsItem/trueterminalstrip.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/ui/terminalstripeditor.h"
#include "TerminalStrip/ui/terminalstripmodel.h"
#include "project/projectpropertieshandler.h"
#include "properties/elementdata.h"
#include "qetproject.h"
#include "qetresult.h"

#include <QTableView>
#include <QTemporaryDir>
#include <QtTest>

/**
	An end stop after a terminal (issue #2136): the terminal block manager
	has an "End stop after" column beside "Separator plate after", the
	choice is saved in the information of the terminal, and both styles
	of the terminal plan draw it. The realistic styles give it the room
	the end stops at the ends of the strip take.
*/
class tst_terminalendstop : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

		//A strip of spare terminals; the terminal at @p end_stop_after
		//(none when -1) has an end stop after it
	static TerminalStrip *stripOf(QETProject &project, int terminals, int end_stop_after = -1)
	{
		TerminalStrip *strip_ = project.newTerminalStrip(QString(), QString(), QStringLiteral("X1"));
		for (int i = 0 ; i < terminals ; ++i) {
			ElementData spare_data;
			spare_data.m_informations.addValue(QStringLiteral("label"),
											  QStringLiteral("X1:%1").arg(i + 1));
			if (i == end_stop_after) {
				spare_data.m_informations.addValue(RealTerminal::endStopInfoKey(),
												  QStringLiteral("true"));
			}
			strip_->addTerminal(RealTerminal::createSpare(spare_data));
		}
		return strip_;
	}

		//The width of the drawing of @p strip, in pixels
	static qreal widthOf(TerminalStrip *strip,
						 TerminalStripLayoutPattern::DrawStyle style,
						 bool strip_end_stops = true)
	{
		const auto default_ = strip->project()->projectPropertiesHandler()
								  .terminalStripLayoutHandler().defaultLayout();
		auto pattern_ = QSharedPointer<TerminalStripLayoutPattern>::create(*default_);
		pattern_->m_realistic_end_stops = strip_end_stops;
		TerminalStripDrawer::TerminalStripDrawer drawer_{
			QSharedPointer<TerminalStripDrawer::TrueTerminalStrip>::create(strip), pattern_};
		drawer_.setDrawStyle(style);
		return drawer_.boundingRect().width();
	}

		//What one end stop adds to a realistic drawing, in pixels
	static qreal endStopWidth(TerminalStrip *strip)
	{
		return 8.0 * strip->project()->projectPropertiesHandler()
						 .terminalStripLayoutHandler().defaultLayout()->m_realistic_px_per_mm;
	}

  private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
		QVERIFY(m_dir.isValid());
	}

		//The choice is read from the information of the terminal, and the
		//drawer sees the same through its interface
	void theChoiceIsReadFromTheTerminal()
	{
		QETProject project;
		auto *strip_ = stripOf(project, 3, 1);
		const auto reals_ = strip_->realTerminals();
		QVERIFY(!reals_.at(0)->hasEndStopAfter());
		QVERIFY(reals_.at(1)->hasEndStopAfter());
		QVERIFY(!reals_.at(1)->hasSeparatorAfter());

		const TerminalStripDrawer::TrueRealTerminal real_(reals_.at(1));
		QVERIFY(real_.hasEndStopAfter());
	}

		//The realistic styles give an end stop between two terminals the
		//room of the end stops of the ends of the strip
	void theRealisticPlanMakesRoomForIt()
	{
		QETProject project;
		auto *plain_ = stripOf(project, 3);
		auto *stopped_ = stripOf(project, 3, 1);
		for (const auto style_ : {TerminalStripLayoutPattern::DrawStyle::RealisticPushIn,
								  TerminalStripLayoutPattern::DrawStyle::RealisticScrew}) {
			QCOMPARE(widthOf(stopped_, style_), widthOf(plain_, style_) + endStopWidth(plain_));
		}
	}

		//After the last terminal of the drawing, its own end stop is the
		//one asked for: no second one is drawn. Without end stops at the
		//ends of the strip, it is drawn.
	void theLastOneIsTheEndStopOfTheStrip()
	{
		QETProject project;
		auto *plain_ = stripOf(project, 3);
		auto *last_ = stripOf(project, 3, 2);
		const auto style_ = TerminalStripLayoutPattern::DrawStyle::RealisticPushIn;
		QCOMPARE(widthOf(last_, style_, true), widthOf(plain_, style_, true));
		QCOMPARE(widthOf(last_, style_, false), widthOf(plain_, style_, false) + endStopWidth(plain_));
	}

		//The schematic style draws it over the joint of two terminals, as
		//the separator plate: the plan keeps its width
	void theSchematicPlanKeepsItsWidth()
	{
		QETProject project;
		auto *plain_ = stripOf(project, 3);
		auto *stopped_ = stripOf(project, 3, 1);
		const auto style_ = TerminalStripLayoutPattern::DrawStyle::Schematic;
		QCOMPARE(widthOf(stopped_, style_), widthOf(plain_, style_));
	}

		//Ticking "End stop after" in the terminal block manager and applying
		//writes the choice in the terminal; one undo takes it back
	void theManagerColumnSetsIt()
	{
		QETProject project;
		auto *strip_ = stripOf(project, 3);
		TerminalStripEditor editor(&project);
		editor.setCurrentStrip(strip_);
		auto *table = editor.findChild<QTableView *>(QStringLiteral("m_table_widget"));
		QVERIFY(table);
		auto *model = table->model();

		QCOMPARE(model->headerData(TerminalStripModel::EndStop, Qt::Horizontal).toString(),
				 QStringLiteral("End stop after"));
		const auto cell_ = model->index(1, TerminalStripModel::EndStop);
		QVERIFY(model->flags(cell_) & Qt::ItemIsUserCheckable);
		QCOMPARE(TerminalStripModel::columnTypeForIndex(cell_), TerminalStripModel::EndStop);
		QCOMPARE(cell_.data(Qt::CheckStateRole).toInt(), int(Qt::Unchecked));

		QVERIFY(model->setData(cell_, Qt::Checked, Qt::CheckStateRole));
		editor.apply();

		const auto reals_ = strip_->realTerminals();
		QVERIFY(!reals_.at(0)->hasEndStopAfter());
		QVERIFY(reals_.at(1)->hasEndStopAfter());
		QVERIFY(!reals_.at(1)->hasSeparatorAfter());

		project.undoStack()->undo();
		QVERIFY(!strip_->realTerminals().at(1)->hasEndStopAfter());
	}

		//The column types follow the columns, the end stop the last one
	void theColumnTypesFollowTheColumns()
	{
		QETProject project;
		auto *strip_ = stripOf(project, 1);
		TerminalStripModel model(strip_);
		QCOMPARE(model.columnCount(), int(TerminalStripModel::EndStop) + 1);
		for (const auto column_ : {TerminalStripModel::Form, TerminalStripModel::Led,
								   TerminalStripModel::Shield, TerminalStripModel::Width,
								   TerminalStripModel::Separator, TerminalStripModel::EndStop}) {
			QCOMPARE(TerminalStripModel::columnTypeForIndex(model.index(0, column_)), column_);
		}
	}

		//Saved with the strip and read back
	void theChoiceRoundTripsInTheProjectFile()
	{
		const QString path_ = m_dir.filePath(QStringLiteral("end_stop.qet"));
		{
			QETProject project;
			stripOf(project, 3, 1);
			project.addNewDiagram();
			project.setFilePath(path_);
			QVERIFY(project.write().isOk());
		}

		QETProject again_(path_);
		QCOMPARE(again_.state(), QETProject::Ok);
		again_.loadFolios();
		QCOMPARE(again_.terminalStrip().size(), 1);
		const auto reals_ = again_.terminalStrip().first()->realTerminals();
		QCOMPARE(reals_.size(), 3);
		QVERIFY(!reals_.at(0)->hasEndStopAfter());
		QVERIFY(reals_.at(1)->hasEndStopAfter());
		QVERIFY(!reals_.at(2)->hasEndStopAfter());
	}
};

QET_APP_TEST_MAIN(tst_terminalendstop)
#include "tst_terminalendstop.moc"
