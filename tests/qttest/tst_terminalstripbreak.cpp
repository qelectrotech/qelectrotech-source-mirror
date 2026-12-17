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

#include "TerminalStrip/GraphicsItem/terminalstripdrawer.h"
#include "TerminalStrip/GraphicsItem/terminalstripitem.h"
#include "TerminalStrip/GraphicsItem/trueterminalstrip.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/ui/addterminalstripitemdialog.h"
#include "dataBase/projectdatabase.h"
#include "project/projectpropertieshandler.h"
#include "properties/elementdata.h"
#include "qetproject.h"
#include "qetresult.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDomDocument>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include "ui/alignmenttextdialog.h"

/**
	The break of a terminal strip: a strip wider than the width the
	project asks for is placed as several drawings of a part of its
	terminals. The dialog placing one lists the parts, says which of them
	are already placed and can place them all at once, every part on a
	folio of its own.
*/
class tst_terminalstripbreak : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

		//A strip of spare terminals, so it has terminals whose widths
		//the parts are worked out from
	static TerminalStrip *stripOf(QETProject &project, const QString &name, int terminals)
	{
		TerminalStrip *strip_ = project.newTerminalStrip(QString(), QString(), name);
		for (int i = 0 ; i < terminals ; ++i) {
			ElementData spare_data;
			spare_data.m_informations.addValue(QStringLiteral("label"),
											  name + QStringLiteral(":%1").arg(i + 1));
			strip_->addTerminal(RealTerminal::createSpare(spare_data));
		}
		return strip_;
	}

		//The same strip the drawer is given
	static QSharedPointer<TerminalStripDrawer::AbstractTerminalStripInterface> interfaceOf(TerminalStrip *strip)
	{
		return QSharedPointer<TerminalStripDrawer::TrueTerminalStrip>::create(strip);
	}

		//The width the drawing of the first @p count terminals of
		//@p strip takes, the layout of the project included
	static qreal widthOf(TerminalStrip *strip, int count)
	{
		const auto pattern_ = strip->project()->projectPropertiesHandler()
								  .terminalStripLayoutHandler().defaultLayout();
		const auto part_ = QSharedPointer<TerminalStripDrawer::SectionStrip>::create(
			interfaceOf(strip), 0, count);
		TerminalStripDrawer::TerminalStripDrawer drawer_{part_, pattern_};
		return drawer_.boundingRect().width();
	}

		//A width, in whole pixels, in which exactly @p count terminals
		//of @p strip fit
	static int widthFor(TerminalStrip *strip, int count)
	{
		return int(widthOf(strip, count)) + 1;
	}

	static QVector<TerminalStripDrawer::StripSection> sectionsOf(TerminalStrip *strip, qreal max_width)
	{
		const auto pattern_ = strip->project()->projectPropertiesHandler()
								  .terminalStripLayoutHandler().defaultLayout();
		return TerminalStripDrawer::calculateSections(interfaceOf(strip), pattern_,
													 TerminalStripLayoutPattern::DrawStyle::Schematic,
													 max_width);
	}

	static QList<TerminalStripItem *> itemsOf(Diagram *folio)
	{
		QList<TerminalStripItem *> items_;
		for (QGraphicsItem *qgi_ : folio->items()) {
			if (qgi_->type() == TerminalStripItem::Type) {
				items_ << static_cast<TerminalStripItem *>(qgi_);
			}
		}
		return items_;
	}

	static QList<TerminalStripItem *> itemsOf(QETProject &project)
	{
		QList<TerminalStripItem *> items_;
		for (Diagram *folio_ : project.diagrams()) {
			items_ << itemsOf(folio_);
		}
		return items_;
	}

	static QTableWidget *tableOf(AddTerminalStripItemDialog &dialog)
	{
		return dialog.findChild<QTableWidget *>(QStringLiteral("m_strips_table"));
	}

		//The texts of the section column and of the placed column
	static QStringList textsOfColumn(QTableWidget *table, int column)
	{
		QStringList texts_;
		for (int i = 0 ; i < table->rowCount() ; ++i) {
			texts_ << table->item(i, column)->text();
		}
		return texts_;
	}

  private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
		QVERIFY(m_dir.isValid());
	}

		//Without a break a strip is one part of all its terminals
	void aStripIsOnePartWithoutABreak()
	{
		QETProject project;
		auto *strip_ = stripOf(project, QStringLiteral("X1"), 4);
		const auto sections_ = sectionsOf(strip_, 0);
		QCOMPARE(sections_.size(), 1);
		QCOMPARE(sections_.first().first, 0);
		QCOMPARE(sections_.first().count, 4);
	}

		//The break falls after the last whole terminal which fits, and a
		//terminal wider than the width asked for is a part of its own
	void theBreakFallsAfterTheLastWholeTerminalWhichFits()
	{
		QETProject project;
		auto *strip_ = stripOf(project, QStringLiteral("X1"), 4);

		const auto halves_ = sectionsOf(strip_, widthFor(strip_, 2));
		QCOMPARE(halves_.size(), 2);
		QCOMPARE(halves_.at(0).first, 0);
		QCOMPARE(halves_.at(0).count, 2);
		QCOMPARE(halves_.at(1).first, 2);
		QCOMPARE(halves_.at(1).count, 2);

		const auto singles_ = sectionsOf(strip_, widthFor(strip_, 1) - 2);
		QCOMPARE(singles_.size(), 4);
		for (const auto &section_ : singles_) {
			QCOMPARE(section_.count, 1);
		}

		const auto whole_ = sectionsOf(strip_, widthFor(strip_, 4));
		QCOMPARE(whole_.size(), 1);
		QCOMPARE(whole_.first().count, 4);
	}

		//A part of a strip is saved with the folio and read back as the
		//same part
	void thePartsRoundTripInTheProjectFile()
	{
		const QString path_ = m_dir.filePath(QStringLiteral("parts.qet"));
		{
			QETProject project;
			auto *strip_ = stripOf(project, QStringLiteral("X1"), 4);
			Diagram *folio_ = project.addNewDiagram();
			auto *item_ = new TerminalStripItem(strip_);
			item_->setSection(1, 2);
			folio_->addItem(item_);
			item_->setPos(50, 50);
			project.setFilePath(path_);
			QVERIFY(project.write().isOk());
		}

		QETProject again_(path_);
		QCOMPARE(again_.state(), QETProject::Ok);
		again_.loadFolios();
		const auto items_ = itemsOf(again_);
		QCOMPARE(items_.size(), 1);
		QCOMPARE(items_.first()->sectionFirst(), 1);
		QCOMPARE(items_.first()->sectionCount(), 2);
	}

		//A whole strip is saved as it always was: no part written, and a
		//file from before the break reads as the whole strip
	void theWholeStripKeepsTheOldXml()
	{
		const QString path_ = m_dir.filePath(QStringLiteral("whole.qet"));
		{
			QETProject project;
			auto *strip_ = stripOf(project, QStringLiteral("X1"), 4);
			Diagram *folio_ = project.addNewDiagram();
			auto *item_ = new TerminalStripItem(strip_);
			item_->setSection(0, -1);
			folio_->addItem(item_);
			item_->setPos(50, 50);
			project.setFilePath(path_);
			QVERIFY(project.write().isOk());
		}

		QFile file_(path_);
		QVERIFY(file_.open(QIODevice::ReadOnly | QIODevice::Text));
		QDomDocument document;
		QVERIFY(document.setContent(&file_));
		const QDomElement strip_ = document.documentElement()
			.firstChildElement(QStringLiteral("diagram"))
			.firstChildElement(QStringLiteral("terminal_strip_items"))
			.firstChildElement(QStringLiteral("terminal_strip_item"))
			.firstChildElement(QStringLiteral("terminal_strip"));
		QVERIFY(!strip_.isNull());
		QVERIFY(!strip_.hasAttribute(QStringLiteral("first")));
		QVERIFY(!strip_.hasAttribute(QStringLiteral("count")));

		QETProject again_(path_);
		QCOMPARE(again_.state(), QETProject::Ok);
		again_.loadFolios();
		const auto items_ = itemsOf(again_);
		QCOMPARE(items_.size(), 1);
		QCOMPARE(items_.first()->sectionFirst(), 0);
		QCOMPARE(items_.first()->sectionCount(), -1);
	}

		//The break of the strips is a setting of the project: saved and
		//read back with the width asked for, and off in a file from
		//before it existed
	void theBreakSettingRoundTripsInTheProjectFile()
	{
		const QString path_ = m_dir.filePath(QStringLiteral("setting.qet"));
		{
			QETProject project;
			stripOf(project, QStringLiteral("X1"), 4);
			auto &handler_ = project.projectPropertiesHandler().terminalStripLayoutHandler();
			handler_.setStripBreak(true, 250);
			project.setFilePath(path_);
			QVERIFY(project.write().isOk());
		}

		QETProject again_(path_);
		QCOMPARE(again_.state(), QETProject::Ok);
		const auto &handler_ = again_.projectPropertiesHandler().terminalStripLayoutHandler();
		QVERIFY(handler_.stripBreakEnabled());
		QCOMPARE(handler_.stripBreakWidth(), 250);

			//A file from before the break knew it has no such setting
		const QString old_ = m_dir.filePath(QStringLiteral("old.qet"));
		{
			QFile file_(path_);
			QVERIFY(file_.open(QIODevice::ReadOnly | QIODevice::Text));
			QString text_{QString::fromUtf8(file_.readAll())};
			const qsizetype at_{text_.indexOf(QStringLiteral("<strip_break"))};
			QVERIFY(at_ >= 0);
			text_.remove(at_, text_.indexOf(QLatin1Char('>'), at_) - at_ + 1);
			QFile old_file_(old_);
			QVERIFY(old_file_.open(QIODevice::WriteOnly | QIODevice::Text));
			old_file_.write(text_.toUtf8());
		}
		QETProject old_project_(old_);
		QCOMPARE(old_project_.state(), QETProject::Ok);
		QVERIFY(!old_project_.projectPropertiesHandler().terminalStripLayoutHandler().stripBreakEnabled());
	}

		//What QET writes is not an unknown block kept for a newer QET:
		//kept as one, the break would come back on save after it was
		//turned off
	void theBreakIsNotAnUnknownBlock()
	{
		QETProject project;
		stripOf(project, QStringLiteral("X1"), 4);
		project.projectPropertiesHandler().terminalStripLayoutHandler().setStripBreak(true, 250);
		const QDomDocument document_ = project.toXml();
		const QStringList foreign_ = projectDataBase::foreignChildren(document_.documentElement(), false);
		QVERIFY2(foreign_.isEmpty(), qPrintable(foreign_.join(QLatin1Char('\n'))));
	}

		//Without a break the list holds one line per strip, 1 of 1
	void theDialogShowsOneOfOneWithoutABreak()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		stripOf(project, QStringLiteral("X1"), 4);
		auto &handler_ = project.projectPropertiesHandler().terminalStripLayoutHandler();
		handler_.setStripBreak(false, 300);

		AddTerminalStripItemDialog dialog(folio_);
		auto *table_ = tableOf(dialog);
		QVERIFY(table_);
		QCOMPARE(table_->rowCount(), 1);
		QCOMPARE(textsOfColumn(table_, 1), QStringList{QStringLiteral("1/1")});
	}

		//A broken strip is one line per part
	void theDialogListsThePartsOfABrokenStrip()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		auto *strip_ = stripOf(project, QStringLiteral("X1"), 4);
		auto &handler_ = project.projectPropertiesHandler().terminalStripLayoutHandler();
		handler_.setStripBreak(true, widthFor(strip_, 2));

		AddTerminalStripItemDialog dialog(folio_);
		auto *table_ = tableOf(dialog);
		QCOMPARE(table_->rowCount(), 2);
		QVERIFY(table_->item(0, 0)->text().contains(QStringLiteral("X1")));
		QCOMPARE(table_->item(0, 0)->text(), table_->item(1, 0)->text());
		QCOMPARE(textsOfColumn(table_, 1),
				 QStringList({QStringLiteral("1/2"), QStringLiteral("2/2")}));
	}

		//The list says which lines are already placed, a placed line is
		//not placed twice, and the hide placed checkbox takes it away
	void theDialogKnowsWhatIsPlaced()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		auto *x1_ = stripOf(project, QStringLiteral("X1"), 4);
		stripOf(project, QStringLiteral("X2"), 2);
		auto *placed_ = new TerminalStripItem(x1_);
		folio_->addItem(placed_);
		placed_->setPos(50, 50);

		AddTerminalStripItemDialog dialog(folio_);
		auto *table_ = tableOf(dialog);
		auto *place_pb_ = dialog.findChild<QPushButton *>(QStringLiteral("m_place_pb"));
		QVERIFY(place_pb_);
		QCOMPARE(table_->rowCount(), 2);
		QCOMPARE(textsOfColumn(table_, 2),
				 QStringList({QStringLiteral("yes"), QStringLiteral("no")}));

			//Nothing selected, a placed line: the button stays off
		QVERIFY(!place_pb_->isEnabled());
		table_->selectRow(0);
		QVERIFY(!place_pb_->isEnabled());
		table_->selectRow(1);
		QVERIFY(place_pb_->isEnabled());

		dialog.findChild<QCheckBox *>(QStringLiteral("m_hide_placed_cb"))->setChecked(true);
		QVERIFY(table_->isRowHidden(0));
		QVERIFY(!table_->isRowHidden(1));
	}

		//Only the part of a broken strip which is placed is marked
	void onlyThePartPlacedIsMarked()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		auto *strip_ = stripOf(project, QStringLiteral("X1"), 4);
		auto &handler_ = project.projectPropertiesHandler().terminalStripLayoutHandler();
		handler_.setStripBreak(true, widthFor(strip_, 2));

		auto *part_ = new TerminalStripItem(strip_);
		part_->setSection(0, 2);
		folio_->addItem(part_);
		part_->setPos(50, 50);

		AddTerminalStripItemDialog dialog(folio_);
		QCOMPARE(textsOfColumn(tableOf(dialog), 2),
				 QStringList({QStringLiteral("yes"), QStringLiteral("no")}));
	}

		//A new width is worked out for the new placements: what is
		//placed keeps the part it was placed with
	void theWidthOnlyChangesTheNewPlacements()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		auto *strip_ = stripOf(project, QStringLiteral("X1"), 4);
		auto &handler_ = project.projectPropertiesHandler().terminalStripLayoutHandler();
		handler_.setStripBreak(true, widthFor(strip_, 2));

		auto *part_ = new TerminalStripItem(strip_);
		part_->setSection(0, 2);
		folio_->addItem(part_);
		part_->setPos(50, 50);

		handler_.setStripBreak(true, widthFor(strip_, 1));

		AddTerminalStripItemDialog dialog(folio_);
		auto *table_ = tableOf(dialog);
		QCOMPARE(table_->rowCount(), 4);
		QCOMPARE(textsOfColumn(table_, 1),
				 QStringList({QStringLiteral("1/4"), QStringLiteral("2/4"),
							  QStringLiteral("3/4"), QStringLiteral("4/4")}));
		QCOMPARE(textsOfColumn(table_, 2),
				 QStringList({QStringLiteral("yes"), QStringLiteral("yes"),
							  QStringLiteral("no"), QStringLiteral("no")}));
		QCOMPARE(part_->sectionFirst(), 0);
		QCOMPARE(part_->sectionCount(), 2);
	}

		//The point chosen in the dialog places the plan on the folio:
		//top left of the drawing area, its centre, or bottom right clear
		//of the title block
	void theChosenPointPlacesThePlan()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		auto *strip_ = stripOf(project, QStringLiteral("X1"), 4);
		auto &handler_ = project.projectPropertiesHandler().terminalStripLayoutHandler();
		handler_.setStripBreak(true, widthFor(strip_, 1));

		const QRectF room_ = folio_->border_and_titleblock.insideBorderRect();

		const auto place_one_ = [folio_](int row, Qt::Alignment placement) {
			AddTerminalStripItemDialog dialog(folio_);
			dialog.m_placement = placement;
			tableOf(dialog)->selectRow(row);
			dialog.place();
		};
		const auto item_of_ = [folio_](int first) {
			for (auto *item_ : itemsOf(folio_)) {
				if (item_->sectionFirst() == first) {
					return item_;
				}
			}
			return static_cast<TerminalStripItem *>(nullptr);
		};

		place_one_(0, Qt::AlignTop | Qt::AlignLeft);
		QVERIFY(item_of_(0));
		const QRectF top_left_{item_of_(0)->planRect().translated(item_of_(0)->pos())};
		QCOMPARE(top_left_.left(), room_.left() + 25);
		QCOMPARE(top_left_.top(), room_.top() + 25);

		place_one_(1, Qt::AlignVCenter | Qt::AlignHCenter);
		QVERIFY(item_of_(1));
		const QRectF centre_{item_of_(1)->planRect().translated(item_of_(1)->pos())};
		QCOMPARE(centre_.center().x(), room_.center().x());
		QCOMPARE(centre_.center().y(), room_.center().y());

		place_one_(2, Qt::AlignBottom | Qt::AlignRight);
		QVERIFY(item_of_(2));
		const QRectF bottom_right_{item_of_(2)->planRect().translated(item_of_(2)->pos())};
		QCOMPARE(bottom_right_.right(), room_.right() - 25);

			//A title block at the bottom of the folio is kept clear of
			//by the whole drawing, the wires and the cables included
		qreal floor_{room_.bottom() - 25};
		qreal below_{qMax<qreal>(0, item_of_(2)->boundingRect().bottom()
									- item_of_(2)->planRect().bottom())};
		if (folio_->border_and_titleblock.titleBlockEdge() == Qt::BottomEdge) {
			const QRectF title_{folio_->border_and_titleblock.titleBlockRect()};
			if (title_.isValid() && title_.top() < room_.bottom()) {
				floor_ = qMin(room_.bottom(), title_.top()) - 25;
			} else {
				below_ = 0;
			}
		} else {
			below_ = 0;
		}
		QCOMPARE(bottom_right_.bottom(), floor_ - below_);
	}

		//Pressing OK in the project settings with the break off is no
		//change: the width shown there is not the width stored (found
		//in the review of the break)
	void settingsWithTheBreakOffAreNoChange()
	{
		TerminalStripLayoutsHandler handler_;
		QSignalSpy spy_(&handler_, &TerminalStripLayoutsHandler::changed);

		handler_.setStripBreak(false, 300);
		QCOMPARE(spy_.count(), 0);
		handler_.setStripBreak(true, 250);
		QCOMPARE(spy_.count(), 1);
		handler_.setStripBreak(true, 250);
		QCOMPARE(spy_.count(), 1);
		handler_.setStripBreak(true, 300);
		QCOMPARE(spy_.count(), 2);
		handler_.setStripBreak(false, 300);
		QCOMPARE(spy_.count(), 3);
		handler_.setStripBreak(false, 300);
		QCOMPARE(spy_.count(), 3);
	}

		//The point picked is kept although the dialog closes with
		//Close, so the next placement uses what was picked
	void thePointPickedIsKept()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		AddTerminalStripItemDialog dialog(folio_);

		QTimer::singleShot(0, &dialog, [&dialog]() {
			auto *points_ = dialog.findChild<AlignmentTextDialog *>();
			QVERIFY(points_);
			auto *centre_ = points_->findChild<QRadioButton *>(QStringLiteral("center"));
			QVERIFY(centre_);
			centre_->click();
				//What closes it for a reader: the Close button
			points_->close();
		});
		dialog.choosePlacement();
		QVERIFY(dialog.m_placement == (Qt::AlignVCenter | Qt::AlignHCenter));
	}

		//Place all puts every line not placed yet on a new folio of its
		//own: every part of a broken strip on a folio of its own. The
		//new folios and the placements of one run are one undo step.
	void everyPartIsPlacedOnItsOwnNewFolio()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		auto *strip_ = stripOf(project, QStringLiteral("X1"), 4);
		auto &handler_ = project.projectPropertiesHandler().terminalStripLayoutHandler();
		handler_.setStripBreak(true, widthFor(strip_, 2));

		AddTerminalStripItemDialog dialog(folio_);
		auto *table_ = tableOf(dialog);
		dialog.findChild<QCheckBox *>(QStringLiteral("m_place_all_cb"))->setChecked(true);
		QVERIFY(!table_->isEnabled());
		QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("m_place_pb"))->isEnabled());

		const int before_ = project.undoStack()->count();
		dialog.place();

		QCOMPARE(project.folios().size(), 3);
		QCOMPARE(project.undoStack()->count(), before_ + 1);
		QVERIFY(itemsOf(project.folios().at(0)).isEmpty());

		const auto first_ = itemsOf(project.folios().at(1));
		QCOMPARE(first_.size(), 1);
		QCOMPARE(first_.first()->sectionFirst(), 0);
		QCOMPARE(first_.first()->sectionCount(), 2);

		const auto second_ = itemsOf(project.folios().at(2));
		QCOMPARE(second_.size(), 1);
		QCOMPARE(second_.first()->sectionFirst(), 2);
		QCOMPARE(second_.first()->sectionCount(), 2);

		project.undoStack()->undo();
		QVERIFY(itemsOf(project).isEmpty());
		QCOMPARE(project.folios().size(), 1);
	}

		//The sheet title typed in the dialog: its text on every sheet
		//a plan is placed on, with the variables named in the dialog
		//read from the plan placed on that sheet, and one step back
		//takes the plans and those titles together
	void theSheetTitleIsPutOnEverySheetAPlanGoesOn()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		TitleBlockProperties title_ = folio_->border_and_titleblock.exportTitleBlock();
		title_.title = QStringLiteral("Kept");
		folio_->border_and_titleblock.importTitleBlock(title_);
		project.newTerminalStrip(QStringLiteral("PLANT"), QStringLiteral("AREA"),
								 QStringLiteral("X1"));
		project.newTerminalStrip(QStringLiteral("PLANT"), QStringLiteral("AREA"),
								 QStringLiteral("X2"));

		AddTerminalStripItemDialog dialog(folio_);
		auto *field_ = dialog.findChild<QLineEdit *>(QStringLiteral("m_folio_title_le"));
		QVERIFY(field_);
			//The dialog offers its variables in a dropdown beside the
			//field, and every one of them reads the plan of its own
			//sheet
		auto *combo_ = dialog.findChild<QComboBox *>(
					QStringLiteral("m_folio_title_variables"));
		QVERIFY(combo_);
		bool named_ = false;
		for (int row_ = 0 ; row_ < combo_->count() ; ++row_) {
			named_ = named_
					|| combo_->itemText(row_).contains(QStringLiteral("%{strip}"));
		}
		QVERIFY2(named_, "the dropdown does not offer the strip");
		field_->setText(QStringLiteral("Plan %{installation} %{location} %{strip}"));
		dialog.findChild<QCheckBox *>(QStringLiteral("m_place_all_cb"))->setChecked(true);
		dialog.place();

		QCOMPARE(project.folios().size(), 3);
			//The sheet nothing was placed on keeps the title it had
		QCOMPARE(project.folios().at(0)->border_and_titleblock.title(),
				 QStringLiteral("Kept"));
		QCOMPARE(project.folios().at(1)->border_and_titleblock.title(),
				 QStringLiteral("Plan PLANT AREA X1"));
		QCOMPARE(project.folios().at(2)->border_and_titleblock.title(),
				 QStringLiteral("Plan PLANT AREA X2"));

		project.undoStack()->undo();

		QCOMPARE(project.folios().size(), 1);
		QCOMPARE(project.folios().at(0)->border_and_titleblock.title(),
				 QStringLiteral("Kept"));
		QVERIFY(itemsOf(project).isEmpty());
	}
};

QET_APP_TEST_MAIN(tst_terminalstripbreak)
#include "tst_terminalstripbreak.moc"
