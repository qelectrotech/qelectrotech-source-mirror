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
#include "TerminalStrip/UndoCommand/jointerminalscommand.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/physicalterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/ui/ConfigPage/terminalstripprojectconfigpage.h"
#include "TerminalStrip/ui/addterminalstripitemdialog.h"
#include "TerminalStrip/terminalstripautoimport.h"
#include "dataBase/projectdatabase.h"
#include "project/projectpropertieshandler.h"
#include "properties/elementdata.h"
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminalelement.h"
#include "qetproject.h"
#include "qetresult.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDomDocument>
#include <QFile>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QStyleOptionGraphicsItem>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <algorithm>

#include "ui/alignmenttextdialog.h"
#include "ui/configpage/projectconfigpages.h"
#include "ui/projectpropertiesdialog.h"
#include "ui/titleblockpropertieswidget.h"
#include "cable/cable.h"
#include "placerename.h"
#include "titleblock/templatescollection.h"
#include "titleblocktemplate.h"
#include "utils/qetsettings.h"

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

		//A strip with one block of two levels beside two single
		//terminals: the block is what the order of the levels is for
	static TerminalStrip *multiLevelStripOf(QETProject &project, const QString &name)
	{
		TerminalStrip *strip_ = project.newTerminalStrip(QString(), QString(), name);
		QVector<QSharedPointer<RealTerminal>> spares_;
		for (int i = 0 ; i < 4 ; ++i) {
			ElementData spare_data;
			spare_data.m_informations.addValue(QStringLiteral("label"),
											  name + QStringLiteral(":%1").arg(i + 1));
			spares_ << RealTerminal::createSpare(spare_data);
		}
		strip_->addAndGroupTerminals({{spares_.at(0), spares_.at(1)},
									  {spares_.at(2)},
									  {spares_.at(3)}});
		return strip_;
	}

		//A terminal symbol on @p folio, at @p x
	static TerminalElement *terminalSymbol(Diagram *folio, const QString &label, qreal x)
	{
		auto *collection_ = folio->project()->embeddedElementCollection();
		if (!collection_->exist(QStringLiteral("import/terminal.elmt"))) {
			QDomDocument definition_;
			if (!definition_.setContent(QString(
					R"(<definition type="element" link_type="terminal" uuid="%1" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Test terminal</name></names>
<kindInformations><kindInformation name="type">generic</kindInformation><kindInformation name="function">generic</kindInformation></kindInformations>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" uuid="%2"/><terminal x="0" y="20" orientation="s" uuid="%3"/>
</description></definition>)")
					.arg(QUuid::createUuid().toString(), QUuid::createUuid().toString(),
						 QUuid::createUuid().toString()))
				|| !collection_->addElementDefinition(QStringLiteral("import"), QStringLiteral("terminal"),
													  definition_.documentElement())) {
				return nullptr;
			}
		}
		int state_{0};
		Element *element_ = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/terminal.elmt"), folio->project()),
			nullptr, &state_);
		if (state_ || !element_) {
			return nullptr;
		}
		folio->addItem(element_);
		element_->setPos(x, 150);
		auto info_ = element_->elementInformations();
		info_.addValue(QStringLiteral("label"), label);
		element_->setElementInformations(info_);
		return qobject_cast<TerminalElement *>(element_);
	}

		//Whether two drawings of the same strip came out differently
	static bool differs(const QImage &first, const QImage &second)
	{
		if (first.size() != second.size()) {
			return true;
		}
		for (int y = 0 ; y < first.height() ; ++y) {
			for (int x = 0 ; x < first.width() ; ++x) {
				if (first.pixel(x, y) != second.pixel(x, y)) {
					return true;
				}
			}
		}
		return false;
	}

		//The x of the column which reaches highest and lowest in the
		//drawing -- the foot of a multi-level block is the tallest one,
		//so where it stands says which way round the block is drawn
	static int tallestInkColumnX(const QImage &image)
	{
		int best_x{-1};
		int best_span{-1};
		for (int x = 0 ; x < image.width() ; ++x)
		{
			int top{-1};
			int bottom{-1};
			for (int y = 0 ; y < image.height() ; ++y)
			{
				if (image.pixel(x, y) == qRgb(255, 255, 255)) {
					continue;
				}
				if (top < 0) {
					top = y;
				}
				bottom = y;
			}
			if (top >= 0 && bottom - top > best_span) {
				best_span = bottom - top;
				best_x = x;
			}
		}
		return best_x;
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

		//The wires of a terminal are looked for through the drawing, so
		//finding the breaks asks for them once
	void breakingAsksForTheWiresOfATerminalOnce()
	{
		int asked_ = 0;
		struct Real : TerminalStripDrawer::AbstractRealTerminalInterface
		{
			int *asked;
			QString label() const override {return QStringLiteral("X1:1");}
			bool isBridged() const override {return false;}
			TerminalStripDrawer::AbstractBridgeInterface *bridge() const override
			{return nullptr;}
			QString xref() const override {return QString();}
			QVector<Wire> wires() const override
			{
				++*asked;
				return {Wire{QStringLiteral("K1:A1"), {}}};
			}
			bool hasWire() const override {return true;}
		};
		struct Block : TerminalStripDrawer::AbstractPhysicalTerminalInterface
		{
			QSharedPointer<TerminalStripDrawer::AbstractRealTerminalInterface> real;
			QVector<QSharedPointer<TerminalStripDrawer::AbstractRealTerminalInterface>>
			realTerminals() const override {return {real};}
		};
		struct Strip : TerminalStripDrawer::AbstractTerminalStripInterface
		{
			QVector<QSharedPointer<TerminalStripDrawer::AbstractPhysicalTerminalInterface>> blocks;
			QString installation() const override {return QString();}
			QString location() const override {return QString();}
			QString name() const override {return QStringLiteral("X1");}
			QVector<QSharedPointer<TerminalStripDrawer::AbstractPhysicalTerminalInterface>>
			physicalTerminal() const override {return blocks;}
		};
		auto strip_ = QSharedPointer<Strip>::create();
		for (int i = 0 ; i < 40 ; ++i) {
			auto real_ = QSharedPointer<Real>::create();
			real_->asked = &asked_;
			auto block_ = QSharedPointer<Block>::create();
			block_->real = real_;
			strip_->blocks << block_;
		}
		QETProject project;
		const auto pattern_ = project.projectPropertiesHandler()
				.terminalStripLayoutHandler().defaultLayout();
		const auto style_ = TerminalStripLayoutPattern::DrawStyle::Schematic;
		const auto width_ = [&](int first, int count) {
			TerminalStripDrawer::TerminalStripDrawer drawer_{
				QSharedPointer<TerminalStripDrawer::SectionStrip>::create(
							strip_, first, count), pattern_};
			return drawer_.boundingRect().width();
		};
		const qreal max_ = width_(0, 15) + 1;
		asked_ = 0;
		const auto sections_ = TerminalStripDrawer::calculateSections(
					strip_, pattern_, style_, max_);
		QVERIFY(asked_ <= 40);
		QCOMPARE(sections_.size(), 3);
			//Each part is as long as fits, and no longer
		int next_ = 0;
		for (const auto &section_ : sections_) {
			QCOMPARE(section_.first, next_);
			next_ += section_.count;
			QVERIFY(width_(section_.first, section_.count) <= max_);
			QVERIFY(next_ == 40
					|| width_(section_.first, section_.count + 1) > max_);
		}
		QCOMPARE(next_, 40);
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

		//The order of the levels is read back with the choice asked
		//for, off in a file from before it existed, and known of this
		//QET rather than kept as a foreign block
	void theLevelOrderSettingRoundTripsInTheProjectFile()
	{
			//A project which never asked for it writes no such element
		{
			QETProject plain_;
			stripOf(plain_, QStringLiteral("X1"), 4);
			QVERIFY(!plain_.projectPropertiesHandler().terminalStripLayoutHandler().reverseLevels());
			QVERIFY2(!plain_.toXml().toString().contains(QStringLiteral("<reverse_levels")),
					 "what was never asked for is not written");
		}

		const QString path_ = m_dir.filePath(QStringLiteral("order.qet"));
		{
			QETProject project;
			stripOf(project, QStringLiteral("X1"), 4);
			auto &handler_ = project.projectPropertiesHandler().terminalStripLayoutHandler();
			QVERIFY(!handler_.reverseLevels());
			handler_.setReverseLevels(true);

				//What this QET writes is of this QET: an order which
				//was kept as foreign would not last past a save
			const QDomDocument document_ = project.toXml();
			const QStringList foreign_ = projectDataBase::foreignChildren(document_.documentElement(), false);
			QVERIFY2(foreign_.isEmpty(), qPrintable(foreign_.join(QLatin1Char('\n'))));

			project.setFilePath(path_);
			QVERIFY(project.write().isOk());
		}

		QETProject again_(path_);
		QCOMPARE(again_.state(), QETProject::Ok);
		QVERIFY(again_.projectPropertiesHandler().terminalStripLayoutHandler().reverseLevels());

			//A file from before it knew it has no such element, and
			//its levels are drawn the way every older file draws them
		const QString old_ = m_dir.filePath(QStringLiteral("oldorder.qet"));
		{
			QFile file_(path_);
			QVERIFY(file_.open(QIODevice::ReadOnly | QIODevice::Text));
			QString text_{QString::fromUtf8(file_.readAll())};
			const qsizetype at_{text_.indexOf(QStringLiteral("<reverse_levels"))};
			QVERIFY(at_ >= 0);
			text_.remove(at_, text_.indexOf(QLatin1Char('>'), at_) - at_ + 1);
			QFile old_file_(old_);
			QVERIFY(old_file_.open(QIODevice::WriteOnly | QIODevice::Text));
			old_file_.write(text_.toUtf8());
		}
		QETProject old_project_(old_);
		QCOMPARE(old_project_.state(), QETProject::Ok);
		QVERIFY(!old_project_.projectPropertiesHandler().terminalStripLayoutHandler().reverseLevels());
	}

		//The levels of a multi-level terminal are drawn highest first
		//when the project asks for it -- in both drawing styles, which
		//work their geometry out apart from each other -- and the foot
		//of the block keeps its height whichever end it stands at
	void theLevelOrderIsReversedWhenTheProjectAsksForIt()
	{
		QETProject project;
		auto *strip_ = multiLevelStripOf(project, QStringLiteral("X1"));
		QVERIFY(strip_);
		auto &handler_ = project.projectPropertiesHandler().terminalStripLayoutHandler();
		const auto pattern_ = handler_.defaultLayout();

		const auto draw_ = [strip_, pattern_](TerminalStripLayoutPattern::DrawStyle style) {
			QImage image_{600, 300, QImage::Format_ARGB32};
			image_.fill(Qt::white);
			QPainter painter_{&image_};
			TerminalStripDrawer::TerminalStripDrawer drawer_{interfaceOf(strip_), pattern_};
			drawer_.setDrawStyle(style);
			drawer_.paint(&painter_);
			return image_;
		};

		for (const auto style_ : {TerminalStripLayoutPattern::DrawStyle::Schematic,
								  TerminalStripLayoutPattern::DrawStyle::RealisticPushIn})
		{
			QVERIFY(!handler_.reverseLevels());
			const QImage foot_first_ = draw_(style_);
				//Read at every drawing, so a change takes effect
				//without the plan being opened again
			handler_.setReverseLevels(true);
			const QImage highest_first_ = draw_(style_);
			handler_.setReverseLevels(false);

			QVERIFY2(!foot_first_.isNull(), "the strip is drawn at all");
			QVERIFY2(differs(foot_first_, highest_first_),
					 "the levels are drawn in the other order when the project asks for it");
			QVERIFY2(tallestInkColumnX(highest_first_) > tallestInkColumnX(foot_first_),
					 "the foot of the block keeps its height and stands at the other end");
		}
	}

		//What this page writes into the project marks the project as
		//changed: without it the project is closed without being asked
		//about it and the setting is lost without a warning (review of
		//#2319). The break of the strips is covered by the same lines
		//and had the same fault on master.
	void theTerminalPlanPageMarksTheProjectAsChanged()
	{
		QETProject project;
		stripOf(project, QStringLiteral("X1"), 4);
		project.setModified(false);
		auto &handler_ = project.projectPropertiesHandler().terminalStripLayoutHandler();

		TerminalStripProjectConfigPage page_(&project);
		auto *break_ = page_.findChild<QCheckBox *>(QStringLiteral("m_break_check"));
		auto *order_ = page_.findChild<QCheckBox *>(QStringLiteral("m_reverse_check"));
		QVERIFY(break_ && order_);

			//The page starts out holding what the project holds:
			//writing that back changes nothing at all
		QVERIFY(!project.projectOptionsWereModified());
		QVERIFY(!project.projectWasModified());
		page_.applyProjectConf();
		QVERIFY(!project.projectOptionsWereModified());
		QVERIFY(!project.projectWasModified());
		QVERIFY(!handler_.reverseLevels());

			//The level order ticked: without the question about saving
			//on close, that setting would be lost
		order_->setChecked(true);
		page_.applyProjectConf();
		QVERIFY(project.projectOptionsWereModified());
		QVERIFY(project.projectWasModified());
		QVERIFY(handler_.reverseLevels());

			//The break of the strips, which had the same fault
		project.setModified(false);
		QVERIFY(!project.projectOptionsWereModified());
		break_->setChecked(true);
		page_.applyProjectConf();
		QVERIFY(project.projectOptionsWereModified());
		QVERIFY(handler_.stripBreakEnabled());
	}

		//The re-group action sorts the strips it creates; the ones
		//which already exist keep the order their user gave them --
		//unless the reader ticks the box in the dialog, which is what
		//puts a terminal moved into such a strip where its place in the
		//drawing says
	void theRegroupSortsTheExistingStripsOnlyWhenAsked()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
			//Drawn left to right: X1:1 stands left of X1:2
		auto *left_ = terminalSymbol(folio_, QStringLiteral("X1:1"), 100);
		auto *right_ = terminalSymbol(folio_, QStringLiteral("X1:2"), 400);
		QVERIFY(left_ && right_);

			//Added the wrong way round, the way a terminal moved into a
			//strip which already existed lands at its end
		auto *strip_ = project.newTerminalStrip(QString(), QString(), QStringLiteral("X1"));
		QVERIFY(strip_->addTerminal(right_->realTerminal()));
		QVERIFY(strip_->addTerminal(left_->realTerminal()));
		QCOMPARE(strip_->physicalTerminalCount(), 2);

		const auto firstOf = [strip_]() -> Element * {
			const auto physicals_ = strip_->physicalTerminal();
			if (physicals_.isEmpty() || physicals_.constFirst()->realTerminals().isEmpty()) {
				return nullptr;
			}
			return physicals_.constFirst()->realTerminals().constFirst()->element();
		};
		QCOMPARE(firstOf(), static_cast<Element *>(right_));

			//Nothing to assign and nothing asked for: the order the
			//user gave the strip is kept
		auto result_ = TerminalStripAutoImport::importFreeTerminals(&project, false, false);
		QCOMPARE(result_.sorted, 0);
		QCOMPARE(firstOf(), static_cast<Element *>(right_));

			//Asked for: the strip comes out sorted the way it would be
			//if this action had created it
		const auto count_before_ = project.undoStack()->count();
		result_ = TerminalStripAutoImport::importFreeTerminals(&project, false, true);
		QCOMPARE(result_.sorted, 1);
		QCOMPARE(firstOf(), static_cast<Element *>(left_));

			//The whole run is one step on top of what was there
		QCOMPARE(project.undoStack()->count(), count_before_ + 1);
		project.undoStack()->undo();
		QCOMPARE(firstOf(), static_cast<Element *>(right_));
	}

		//A free terminal which joins a strip that exists goes to its place
		//in the drawing, among the blocks already there; those keep the
		//order they have -- the one put in is the only one placed
	void theFreeTerminalGoesToItsPlaceInAStripWhichExists()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		auto *one_ = terminalSymbol(folio_, QStringLiteral("X1:1"), 100);
		auto *two_ = terminalSymbol(folio_, QStringLiteral("X1:2"), 300);
		auto *three_ = terminalSymbol(folio_, QStringLiteral("X1:3"), 500);
		QVERIFY(one_ && two_ && three_);

		auto *strip_ = project.newTerminalStrip(QString(), QString(), QStringLiteral("X1"));
			//The strip holds X1:3 and then X1:1 -- an order the user gave
			//it and which stays; X1:2 is on no strip yet
		QVERIFY(strip_->addTerminal(three_->realTerminal()));
		QVERIFY(strip_->addTerminal(one_->realTerminal()));

		TerminalStripAutoImport::importFreeTerminals(&project, false);

		QStringList labels_;
		for (const auto &physical_ : strip_->physicalTerminal()) {
			for (const auto &real_ : physical_->realTerminals()) {
				labels_ << real_->label();
			}
		}
		QCOMPARE(labels_.join(QLatin1Char(' ')), QStringLiteral("X1:2 X1:3 X1:1"));
	}

		//A foot which stands right after a block ending with its highest
		//level is no level of that block: only levels one apart belong
		//together, so the foot starts a block of its own
	void theFootIsNoLevelOfTheBlockBeforeIt()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		auto *first_ = terminalSymbol(folio_, QStringLiteral("X1:1"), 100);
		auto *second_ = terminalSymbol(folio_, QStringLiteral("X1:2"), 200);
		auto *foot_ = terminalSymbol(folio_, QStringLiteral("X1:3"), 300);
		auto *above_ = terminalSymbol(folio_, QStringLiteral("X1:4"), 400);
		QVERIFY(first_ && second_ && foot_ && above_);

		auto *strip_ = project.newTerminalStrip(QString(), QString(), QStringLiteral("X1"));
		QVERIFY(strip_->addTerminal(first_->realTerminal()));
		QVERIFY(strip_->addTerminal(second_->realTerminal()));
		QVERIFY(strip_->addTerminal(foot_->realTerminal()));
		QVERIFY(strip_->addTerminal(above_->realTerminal()));

			//Stages 1 and 2 make the first block, the foot is level 0 of
			//the next one and the last terminal continues that one
		auto makeMultiLevel = [](Element *element) {
			auto data = element->elementData();
			data.setTerminalForm(ElementData::TFormMultiLevel);
			element->setElementData(data);
		};
		makeMultiLevel(first_); makeMultiLevel(second_);
		makeMultiLevel(foot_); makeMultiLevel(above_);
		QVERIFY(strip_->setLevel(first_->realTerminal(), 1));
		QVERIFY(strip_->setLevel(second_->realTerminal(), 2));
		QVERIFY(strip_->setLevel(foot_->realTerminal(), 0));
		QVERIFY(strip_->setLevel(above_->realTerminal(), 1));

		TerminalStripAutoImport::importFreeTerminals(&project, false);

		const auto block_a = first_->realTerminal()->physicalTerminal();
		QCOMPARE(second_->realTerminal()->physicalTerminal(), block_a);
		const auto block_b = foot_->realTerminal()->physicalTerminal();
		QVERIFY2(foot_->realTerminal()->physicalTerminal() != block_a,
				 "the foot is no level of the block before it");
		QCOMPARE(above_->realTerminal()->physicalTerminal(), block_b);
	}

		//A strip whose blocks stand in the wrong order is put right by
		//the re-group action with the box ticked: every terminal is
		//sorted into its place, the stages are grouped the way a new
		//strip gets them, and the strip itself stays where it was
	void theBoxPutsTheBlocksOfAnExistingStripRight()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
			//Drawn left to right: 9, 10, 11, 12, then the PE foot
		auto *nine_   = terminalSymbol(folio_, QStringLiteral("X3:9"), 730);
		auto *ten_    = terminalSymbol(folio_, QStringLiteral("X3:10"), 750);
		auto *eleven_ = terminalSymbol(folio_, QStringLiteral("X3:11"), 870);
		auto *twelve_ = terminalSymbol(folio_, QStringLiteral("X3:12"), 890);
		auto *foot_   = terminalSymbol(folio_, QStringLiteral("X3:PE"), 910);
		QVERIFY(nine_ && ten_ && eleven_ && twelve_ && foot_);

		for (auto *element_ : {static_cast<Element *>(nine_),
							   static_cast<Element *>(ten_),
							   static_cast<Element *>(eleven_),
							   static_cast<Element *>(twelve_),
							   static_cast<Element *>(foot_)}) {
			auto data_ = element_->elementData();
			data_.setTerminalForm(ElementData::TFormMultiLevel);
			element_->setElementData(data_);
		}

		auto *strip_ = project.newTerminalStrip(QString(), QString(),
												QStringLiteral("X3"));
			//The blocks the way an older import left them: 12 and 11 in
			//one, the PE foot with 10 and 9 in the other. The foot is
			//the first level of its block, so the whole block counts
			//as standing far to the right of the first one
		QVERIFY(strip_->addTerminal(twelve_->realTerminal()));
		QVERIFY(strip_->addTerminal(eleven_->realTerminal()));
		QVERIFY(strip_->addTerminal(foot_->realTerminal()));
		QVERIFY(strip_->addTerminal(ten_->realTerminal()));
		QVERIFY(strip_->addTerminal(nine_->realTerminal()));
		QVERIFY(strip_->setLevel(nine_->realTerminal(), 2));
		QVERIFY(strip_->setLevel(ten_->realTerminal(), 1));
		QVERIFY(strip_->setLevel(eleven_->realTerminal(), 2));
		QVERIFY(strip_->setLevel(twelve_->realTerminal(), 1));
		QVERIFY(strip_->setLevel(foot_->realTerminal(), 0));
		QVERIFY(strip_->groupTerminals(twelve_->realTerminal()->physicalTerminal(),
									   {eleven_->realTerminal()}));
		QVERIFY(strip_->groupTerminals(foot_->realTerminal()->physicalTerminal(),
									   {ten_->realTerminal(), nine_->realTerminal()}));

		const auto blocks_of = [strip_]() {
			QStringList out_;
			for (const auto &physical_ : strip_->physicalTerminal()) {
				QStringList labels_;
				for (const auto &real_ : physical_->realTerminals()) {
					labels_ << real_->label();
				}
				out_ << labels_.join(QLatin1Char('+'));
			}
			return out_;
		};
		const QStringList wrong_ = {QStringLiteral("X3:12+X3:11"),
									QStringLiteral("X3:PE+X3:10+X3:9")};
			//The blocks stand in the order of the drawing, and inside
			//a block the levels stand foot first -- the same order a
			//strip this action creates gets, which is what a terminal
			//page gives a block when a stage is set
		const QStringList right_ = {QStringLiteral("X3:10+X3:9"),
									QStringLiteral("X3:PE+X3:12+X3:11")};

			//The order of the drawing as the user found it
		QCOMPARE(blocks_of(), wrong_);

		const int strips_before_ = project.terminalStrip().size();
		const int count_before_ = project.undoStack()->count();

			//Without the box: nothing changes, the order stays
		TerminalStripAutoImport::importFreeTerminals(&project, true, false);
		QCOMPARE(blocks_of(), wrong_);

			//With the box: every terminal is sorted into its place
		TerminalStripAutoImport::importFreeTerminals(&project, true, true);
		QCOMPARE(blocks_of().join(QLatin1Char('|')), right_.join(QLatin1Char('|')));
			//The strip itself is still the one strip it was
		QCOMPARE(project.terminalStrip().size(), strips_before_);
			//The whole run is one step on top of what was there
		QCOMPARE(project.undoStack()->count(), count_before_ + 1);
			//And one undo puts everything back, order included
		project.undoStack()->undo();
		QCOMPARE(blocks_of(), wrong_);
			//And doing it again gives the same right order
		project.undoStack()->redo();
		QCOMPARE(blocks_of().join(QLatin1Char('|')), right_.join(QLatin1Char('|')));
	}

		//Running the action again with the box ticked gives the same
		//blocks: no terminal is taken in twice, and a bridge the strip
		//has keeps every terminal it holds
	void runningTheBoxAgainKeepsTheBlocksAndTheBridges()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		auto *nine_   = terminalSymbol(folio_, QStringLiteral("X3:9"), 730);
		auto *ten_    = terminalSymbol(folio_, QStringLiteral("X3:10"), 750);
		auto *eleven_ = terminalSymbol(folio_, QStringLiteral("X3:11"), 870);
		auto *twelve_ = terminalSymbol(folio_, QStringLiteral("X3:12"), 890);
		QVERIFY(nine_ && ten_ && eleven_ && twelve_);

		for (auto *element_ : {static_cast<Element *>(nine_),
							   static_cast<Element *>(ten_),
							   static_cast<Element *>(eleven_),
							   static_cast<Element *>(twelve_)}) {
			auto data_ = element_->elementData();
			data_.setTerminalForm(ElementData::TFormMultiLevel);
			element_->setElementData(data_);
		}

		auto *strip_ = project.newTerminalStrip(QString(), QString(),
												QStringLiteral("X3"));
		QVERIFY(strip_->addTerminal(nine_->realTerminal()));
		QVERIFY(strip_->addTerminal(ten_->realTerminal()));
		QVERIFY(strip_->addTerminal(eleven_->realTerminal()));
		QVERIFY(strip_->addTerminal(twelve_->realTerminal()));
		QVERIFY(strip_->setLevel(nine_->realTerminal(), 2));
		QVERIFY(strip_->setLevel(ten_->realTerminal(), 1));
		QVERIFY(strip_->setLevel(eleven_->realTerminal(), 2));
		QVERIFY(strip_->setLevel(twelve_->realTerminal(), 1));
		QVERIFY(strip_->groupTerminals(nine_->realTerminal()->physicalTerminal(),
									   {ten_->realTerminal()}));
		QVERIFY(strip_->groupTerminals(eleven_->realTerminal()->physicalTerminal(),
									   {twelve_->realTerminal()}));

			//A bridge the strip holds, drawn the way the user drew it:
			//two levels of the same stage, in two blocks which stand
			//next to one another
		QVERIFY(strip_->setBridge({nine_->realTerminal(), eleven_->realTerminal()}));
		const int count_before_ = strip_->realTerminals().size();

		TerminalStripAutoImport::importFreeTerminals(&project, true, true);
		QCOMPARE(strip_->realTerminals().size(), count_before_);
			//The bridge keeps the terminals it holds
		QVERIFY2(strip_->isBridged(nine_->realTerminal()),
				 "the bridge holds its first terminal after the run");
		QVERIFY2(strip_->isBridged(eleven_->realTerminal()),
				 "the bridge holds its second terminal after the run");

		TerminalStripAutoImport::importFreeTerminals(&project, true, true);
		QCOMPARE(strip_->realTerminals().size(), count_before_);
		QVERIFY2(strip_->isBridged(nine_->realTerminal()),
				 "the bridge holds its first terminal after the second run");
		QVERIFY2(strip_->isBridged(eleven_->realTerminal()),
				 "the bridge holds its second terminal after the second run");
			//The drawing of the strip is given the bridge as well
		int drawn_ = 0;
		for (const auto &physical_ : interfaceOf(strip_)->physicalTerminal()) {
			for (const auto &real_ : physical_->realTerminals()) {
				const auto bridges_ = real_->bridges();
				drawn_ += bridges_.size();
				qDeleteAll(bridges_);
			}
		}
		QCOMPARE(drawn_, 2);

		QStringList blocks_;
		for (const auto &physical_ : strip_->physicalTerminal()) {
			QStringList labels_;
			for (const auto &real_ : physical_->realTerminals()) {
				labels_ << real_->label() + QLatin1Char('s') + QString::number(real_->stage());
			}
			blocks_ << labels_.join(QLatin1Char('+'));
		}
		QCOMPARE(blocks_.join(QLatin1Char('|')),
				 QStringLiteral("X3:10s1+X3:9s2|X3:12s1+X3:11s2"));
	}

		//A further drawing joined to a terminal stays joined to it when
		//the strip is sorted: it does not become a free terminal, which
		//the next run would put into the strip a second time
	void theBoxKeepsTheJoinedDrawings()
	{
		QETProject project;
		project.setTerminalsJoinByLabel(false);
		Diagram *folio_ = project.addNewDiagram();
		auto *one_ = terminalSymbol(folio_, QStringLiteral("X1:1"), 100);
		auto *again_ = terminalSymbol(folio_, QStringLiteral("X1:1"), 300);
		auto *two_ = terminalSymbol(folio_, QStringLiteral("X1:2"), 200);
		QVERIFY(one_ && again_ && two_);

		auto *strip_ = project.newTerminalStrip(QString(), QString(),
												QStringLiteral("X1"));
		QVERIFY(strip_->addTerminal(two_->realTerminal()));
		QVERIFY(strip_->addTerminal(one_->realTerminal()));
		QVERIFY(strip_->addTerminal(again_->realTerminal()));
		project.undoStack()->push(new JoinTerminalsCommand(
				strip_, one_->realTerminal(), {again_->realTerminal()}));
		QCOMPARE(strip_->physicalTerminalCount(), 2);

		const auto joined_ = [&]() {
			const auto block_ = one_->realTerminal()->physicalTerminal();
			return block_ && block_->isJoinedDrawing(again_->realTerminal())
					&& again_->realTerminal()->parentStrip() == strip_;
		};
		QVERIFY(joined_());
		for (int run_ = 0 ; run_ < 2 ; ++run_) {
			TerminalStripAutoImport::importFreeTerminals(&project, true, true);
			QVERIFY2(joined_(), "the drawing is still joined after the run");
			QCOMPARE(strip_->physicalTerminalCount(), 2);
		}
		project.undoStack()->undo();
		QVERIFY(joined_());
		project.undoStack()->undo();
		QVERIFY(joined_());
		QCOMPARE(strip_->physicalTerminalCount(), 2);
		QCOMPARE(strip_->physicalTerminal().constFirst()->realTerminal(0),
				 two_->realTerminal());
	}

		//A terminal the run moved to another strip goes back to its own
		//with one undo, although the strip was sorted after the move
	void oneUndoTakesBackAMoveAndTheSorting()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		auto *one_ = terminalSymbol(folio_, QStringLiteral("X1:1"), 100);
		auto *two_ = terminalSymbol(folio_, QStringLiteral("X1:2"), 200);
		auto *three_ = terminalSymbol(folio_, QStringLiteral("X1:3"), 300);
		QVERIFY(one_ && two_ && three_);

		auto *right_ = project.newTerminalStrip(QString(), QString(),
												QStringLiteral("X1"));
		auto *wrong_ = project.newTerminalStrip(QString(), QString(),
												QStringLiteral("X9"));
		QVERIFY(right_->addTerminal(three_->realTerminal()));
		QVERIFY(right_->addTerminal(one_->realTerminal()));
		QVERIFY(wrong_->addTerminal(two_->realTerminal()));

		const QVector<QSharedPointer<RealTerminal>> before_ = {
			three_->realTerminal(), one_->realTerminal()};
		const QVector<QSharedPointer<RealTerminal>> after_ = {
			one_->realTerminal(), two_->realTerminal(),
			three_->realTerminal()};

		TerminalStripAutoImport::importFreeTerminals(&project, true, true);
		for (int i = 0 ; i < 2 ; ++i) {
			QCOMPARE(right_->realTerminals(), after_);
			QVERIFY(wrong_->realTerminals().isEmpty());
			QCOMPARE(two_->realTerminal()->parentStrip(), right_);
			project.undoStack()->undo();
			QCOMPARE(right_->realTerminals(), before_);
			QCOMPARE(wrong_->realTerminals().size(), 1);
			QCOMPARE(two_->realTerminal()->parentStrip(), wrong_);
			project.undoStack()->redo();
		}
	}

		//Two levels with another terminal drawn between them are not one
		//block, even when their stages follow one another
	void theBoxJoinsNoLevelsAcrossAnotherTerminal()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		auto *foot_ = terminalSymbol(folio_, QStringLiteral("X1:1"), 100);
		auto *plain_ = terminalSymbol(folio_, QStringLiteral("X1:2"), 200);
		auto *upper_ = terminalSymbol(folio_, QStringLiteral("X1:3"), 300);
		QVERIFY(foot_ && plain_ && upper_);
		for (Element *element_ : {static_cast<Element *>(foot_),
								  static_cast<Element *>(upper_)}) {
			auto data_ = element_->elementData();
			data_.setTerminalForm(ElementData::TFormMultiLevel);
			element_->setElementData(data_);
		}
		auto *strip_ = project.newTerminalStrip(QString(), QString(),
												QStringLiteral("X1"));
		QVERIFY(strip_->addTerminal(upper_->realTerminal()));
		QVERIFY(strip_->addTerminal(plain_->realTerminal()));
		QVERIFY(strip_->addTerminal(foot_->realTerminal()));
		QVERIFY(strip_->setLevel(foot_->realTerminal(), 0));
		QVERIFY(strip_->setLevel(upper_->realTerminal(), 1));

		TerminalStripAutoImport::importFreeTerminals(&project, true, true);
		const QVector<QSharedPointer<RealTerminal>> order_ = {
			foot_->realTerminal(), plain_->realTerminal(),
			upper_->realTerminal()};
		QCOMPARE(strip_->realTerminals(), order_);
		QCOMPARE(strip_->physicalTerminalCount(), 3);
	}

		//An xref leads to the terminal it is written on, whichever end
		//the levels are drawn from: read from the left to the right, the
		//targets come in the other order when the levels are reversed
	void anXrefLeadsToItsOwnLevelWhenTheOrderIsReversed()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		auto *foot_ = terminalSymbol(folio_, QStringLiteral("X1:1"), 100);
		auto *upper_ = terminalSymbol(folio_, QStringLiteral("X1:2"), 400);
		QVERIFY(foot_ && upper_);
		auto *strip_ = project.newTerminalStrip(QString(), QString(), QStringLiteral("X1"));
		strip_->addAndGroupTerminals({{foot_->realTerminal(), upper_->realTerminal()}});
		QCOMPARE(strip_->physicalTerminalCount(), 1);

		auto *item_ = new TerminalStripItem(strip_);
		folio_->addItem(item_);
		auto &handler_ = project.projectPropertiesHandler().terminalStripLayoutHandler();

			//Where the targets stand, sorted by the place of their xref
		const auto targets_ = [item_]() {
			QImage image_{600, 400, QImage::Format_ARGB32};
			image_.fill(Qt::white);
			QPainter painter_{&image_};
			QStyleOptionGraphicsItem option_;
			item_->paint(&painter_, &option_, nullptr);
			auto refs_ = item_->pdfRefs();
			std::sort(refs_.begin(), refs_.end(), [](const auto &a, const auto &b) {
				return a.here.center().x() < b.here.center().x();
			});
			QList<QRectF> there_;
			for (const auto &ref_ : std::as_const(refs_)) {
				there_ << ref_.there;
			}
			return there_;
		};
		const QRectF foot_rect_{foot_->mapRectToScene(foot_->boundingRect())};
		const QRectF upper_rect_{upper_->mapRectToScene(upper_->boundingRect())};

		for (const auto style_ : {TerminalStripLayoutPattern::DrawStyle::Schematic,
								  TerminalStripLayoutPattern::DrawStyle::RealisticPushIn})
		{
			item_->setDrawStyle(style_);
			handler_.setReverseLevels(false);
			const auto foot_first_ = targets_();
			QCOMPARE(foot_first_.size(), 2);
			QVERIFY(foot_first_.contains(foot_rect_));
			QVERIFY(foot_first_.contains(upper_rect_));

			handler_.setReverseLevels(true);
			const auto highest_first_ = targets_();
			QCOMPARE(highest_first_.size(), 2);
			QCOMPARE(highest_first_.at(0), foot_first_.at(1));
			QCOMPARE(highest_first_.at(1), foot_first_.at(0));
		}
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

		//With the setting, the wires above the terminals and the cables
		//under them are inside the sheet too, whatever the point chosen;
		//a plan which has the room stays at that point
	void thePlanIsKeptOnTheSheet()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		const QRectF room_ = folio_->border_and_titleblock.insideBorderRect();
		AddTerminalStripItemDialog dialog(folio_);
		const QRectF body_(0, 0, 300, 150);
		const QRectF drawn_(-40, -120, 400, 420);

		dialog.m_placement = Qt::AlignTop | Qt::AlignLeft;
		QVERIFY(!room_.contains(drawn_.translated(
				dialog.placementPos(folio_, body_, drawn_))));

		QetSettings::setStripPlanKeptOnSheet(true);
		for (const auto vertical_ : {Qt::AlignTop, Qt::AlignVCenter, Qt::AlignBottom}) {
			for (const auto horizontal_ : {Qt::AlignLeft, Qt::AlignHCenter, Qt::AlignRight}) {
				dialog.m_placement = vertical_ | horizontal_;
				const QRectF placed_ = drawn_.translated(
						dialog.placementPos(folio_, body_, drawn_));
				QVERIFY(room_.contains(placed_));
				QVERIFY(!placed_.intersects(
						folio_->border_and_titleblock.titleBlockRect()));
			}
		}
		dialog.m_placement = Qt::AlignCenter;
		const QPointF at_ = dialog.placementPos(folio_, body_, body_);
			//Nearly as big as the sheet: the margin gives way
		const QRectF tight_(-10, -10, room_.width() - 8, room_.height() - 20);
		QVERIFY(room_.contains(tight_.translated(
				dialog.placementPos(folio_, body_, tight_))));
			//Too big: its top left shows
		const QRectF big_(-10, -10, 5000, 5000);
		const QRectF shown_ = big_.translated(
				dialog.placementPos(folio_, body_, big_));
		QetSettings::setStripPlanKeptOnSheet(false);
		QCOMPARE(at_, dialog.placementPos(folio_, body_, body_));
		QCOMPARE(shown_.topLeft(), room_.topLeft() + QPointF(25, 25));
	}

		//With the setting, a strip wider than the sheet is in parts that
		//fit it, all of its terminals once; the width of the project,
		//when it has one, comes first
	void aStripIsSplitToTheSheet()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		auto *strip_ = stripOf(project, QStringLiteral("X1"), 120);
		stripOf(project, QStringLiteral("X2"), 3);
		{
			AddTerminalStripItemDialog dialog(folio_);
			QCOMPARE(tableOf(dialog)->rowCount(), 2);
		}

		QetSettings::setStripPlanSplitToSheet(true);
		QetSettings::setStripPlanKeptOnSheet(true);
		{
			AddTerminalStripItemDialog dialog(folio_);
			QVERIFY(tableOf(dialog)->rowCount() > 3);
				//The new sheets are narrower than this one
			auto border_ = project.defaultBorderProperties();
			border_.columns_count /= 2;
			project.setDefaultBorderProperties(border_);
			const int parts_ = tableOf(dialog)->rowCount();
			dialog.findChild<QCheckBox *>(QStringLiteral("m_place_all_cb"))
					->setChecked(true);
			QVERIFY(tableOf(dialog)->rowCount() > parts_);
			dialog.place();
		}
		QMap<int, int> parts_;
		for (auto *item_ : itemsOf(project)) {
			const QRectF room_ = item_->diagram()->border_and_titleblock
					.insideBorderRect();
			QVERIFY(room_.contains(item_->boundingRect()
								   .translated(item_->pos())));
			if (item_->terminalStrip() == strip_) {
				parts_.insert(item_->sectionFirst(), item_->sectionCount());
			}
		}
		int next_ = 0;
		for (auto it = parts_.cbegin() ; it != parts_.cend() ; ++it) {
			QCOMPARE(it.key(), next_);
			next_ += it.value();
		}
		QCOMPARE(next_, 120);

		project.projectPropertiesHandler().terminalStripLayoutHandler()
				.setStripBreak(true, widthFor(strip_, 60));
		{
			AddTerminalStripItemDialog dialog(folio_);
			QCOMPARE(tableOf(dialog)->rowCount(), 3);
		}
		QetSettings::setStripPlanSplitToSheet(false);
		QetSettings::setStripPlanKeptOnSheet(false);
	}

		//The format and the title block of the terminal plan sheets are
		//kept with the project, before its first strip too ; a project
		//without them is saved as before
	void thePlanSheetIsKept_data()
	{
		QTest::addColumn<QString>("file");
		QTest::newRow("qet") << QStringLiteral("plan_sheet.qet");
		QTest::newRow("qetz") << QStringLiteral("plan_sheet.qetz");
	}

	void thePlanSheetIsKept()
	{
		QFETCH(QString, file);
		const QString path_ = m_dir.filePath(file);
		TerminalPlanSheet sheet_;
		sheet_.border.columns_count = 7;
		sheet_.border.rows_height = 123;
		sheet_.title_block.plant = QStringLiteral("TPLAN");
		sheet_.title_block.title = QStringLiteral("Strip %{strip}");
		sheet_.title_block.context.addValue(QStringLiteral("drawn"),
											QStringLiteral("me"));
		{
			QETProject project;
			project.addNewDiagram();
			QVERIFY(!project.toXml().toString()
					.contains(QLatin1String("terminal_plan_sheet")));
			project.projectPropertiesHandler().terminalStripLayoutHandler()
					.setPlanSheet(sheet_);
			QVERIFY(projectDataBase::foreignChildren(
						project.toXml().documentElement(), false).isEmpty());
			project.setFilePath(path_);
			QVERIFY(project.write().isOk());
		}
		QETProject again_(path_);
		QCOMPARE(again_.state(), QETProject::Ok);
		auto &handler_ = again_.projectPropertiesHandler()
				.terminalStripLayoutHandler();
		auto kept_ = handler_.planSheet();
		QVERIFY(kept_.has_value());
		QCOMPARE(kept_->border.columns_count, 7);
		QCOMPARE(kept_->border.rows_height, 123.);
		QCOMPARE(kept_->title_block.plant, QStringLiteral("TPLAN"));
		QCOMPARE(kept_->title_block.title, QStringLiteral("Strip %{strip}"));
		QCOMPARE(kept_->title_block.context.value(QStringLiteral("drawn"))
				 .toString(), QStringLiteral("me"));
		handler_.setPlanSheet(std::nullopt);
		QVERIFY(!again_.toXml().toString()
				.contains(QLatin1String("terminal_plan_sheet")));
	}

		//"Place all" makes its sheets like that with the setting alone,
		//each named after its plan, and one undo takes them away
	void theSheetsOfThePlansHaveTheirOwnFormat()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		stripOf(project, QStringLiteral("X1"), 3);
		stripOf(project, QStringLiteral("X2"), 3);
		TerminalPlanSheet sheet_;
		sheet_.border = project.defaultBorderProperties();
		sheet_.border.columns_count += 4;
		sheet_.title_block.plant = QStringLiteral("TPLAN");
		sheet_.title_block.title = QStringLiteral("Strip %{strip}");
		sheet_.title_block.context.addValue(QStringLiteral("block"),
											QStringLiteral("%{strip}!"));
		project.projectPropertiesHandler().terminalStripLayoutHandler()
				.setPlanSheet(sheet_);
		const auto place_all_ = [&] {
			AddTerminalStripItemDialog dialog(folio_);
			dialog.findChild<QCheckBox *>(QStringLiteral("m_place_all_cb"))
					->setChecked(true);
			dialog.place();
		};

		place_all_();
		QCOMPARE(project.diagrams().size(), 3);
		QCOMPARE(project.diagrams().last()->border_and_titleblock.columnsCount(),
				 project.defaultBorderProperties().columns_count);
		project.undoStack()->undo();
		QCOMPARE(project.diagrams().size(), 1);

		QetSettings::setStripPlanOwnSheet(true);
		place_all_();
		QetSettings::setStripPlanOwnSheet(false);
		QCOMPARE(project.diagrams().size(), 3);
		for (int i : {1, 2}) {
			auto &made_ = project.diagrams().at(i)->border_and_titleblock;
			const QString strip_ = QStringLiteral("X%1").arg(i);
			QCOMPARE(made_.columnsCount(), sheet_.border.columns_count);
			QCOMPARE(made_.plant(), QStringLiteral("TPLAN"));
			QCOMPARE(made_.title(), QStringLiteral("Strip ") + strip_);
			QCOMPARE(made_.exportTitleBlock().context
					 .value(QStringLiteral("block")).toString(), strip_ + "!");
		}
		QCOMPARE(folio_->border_and_titleblock.columnsCount(),
				 project.defaultBorderProperties().columns_count);
		project.undoStack()->undo();
		QCOMPARE(project.diagrams().size(), 1);
	}

		//Chosen on the page of the project properties, which has it with
		//the setting alone
	void thePlanSheetIsChosenOnThePage()
	{
		QETProject project;
		project.addNewDiagram();
		project.setModified(false);
		const auto &handler_ = project.projectPropertiesHandler()
				.terminalStripLayoutHandler();
		const auto group_ = [](QWidget &page) {
			return page.findChild<QCheckBox *>(QStringLiteral("m_plan_sheet_check"));
		};
		{
			TerminalStripProjectConfigPage page_(&project);
			QVERIFY(!group_(page_));
		}
		QetSettings::setStripPlanOwnSheet(true);
		{
			TerminalStripProjectConfigPage page_(&project);
			QVERIFY(group_(page_) && !group_(page_)->isChecked());
			page_.applyProjectConf();
			QVERIFY(!project.projectOptionsWereModified());
			group_(page_)->setChecked(true);
			page_.applyProjectConf();
			QVERIFY(project.projectOptionsWereModified());
			auto sheet_ = handler_.planSheet();
			QVERIFY(sheet_.has_value());
			QVERIFY(sheet_->border == project.defaultBorderProperties());
		}
		project.setModified(false);
		{
			TerminalStripProjectConfigPage page_(&project);
			QVERIFY(group_(page_)->isChecked());
			page_.applyProjectConf();
			QVERIFY(!project.projectOptionsWereModified());
			group_(page_)->setChecked(false);
			page_.applyProjectConf();
			QVERIFY(!handler_.planSheet().has_value());
		}
		QetSettings::setStripPlanOwnSheet(false);
	}

		//With the setting, a plan higher than the sheet is in parts that
		//fit it, all of its terminals once. Where no part would fit, the
		//strip stays whole
	void aStripTooHighForTheSheetIsSplit()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		auto *strip_ = project.newTerminalStrip(QString(), QString(),
												QStringLiteral("X1"));
			//A cable each, its box so wide that it stands under the last
		for (int i = 0 ; i < 12 ; ++i) {
			ElementData data_;
			auto &info_ = data_.m_informations;
			info_.addValue(QStringLiteral("label"), QString::number(i + 1));
			info_.addValue(RealTerminal::cableInfoKey(),
						   QStringLiteral("W%1").arg(i + 1));
			info_.addValue(RealTerminal::cableTargetInfoKey(),
						   QString(60, QLatin1Char('M')));
			strip_->addTerminal(RealTerminal::createSpare(data_));
		}
		const auto pattern_ = project.projectPropertiesHandler()
				.terminalStripLayoutHandler().defaultLayout();
		const auto height_ = [&](int first, int count) {
			return TerminalStripDrawer::TerminalStripDrawer(
				QSharedPointer<TerminalStripDrawer::SectionStrip>::create(
					interfaceOf(strip_), first, count), pattern_)
					.boundingRect().height();
		};
		QVERIFY(height_(0, 12) > height_(0, 6) + 20);
		const auto split_ = [&](qreal max_height) {
			return TerminalStripDrawer::calculateSections(
				interfaceOf(strip_), pattern_,
				TerminalStripLayoutPattern::DrawStyle::Schematic, 0, max_height);
		};
		QCOMPARE(split_(height_(0, 12)).size(), 1);
		const auto halves_ = split_(height_(0, 12) - 1);
		QCOMPARE(halves_.size(), 2);
		QCOMPARE(halves_.at(0).count, 6);
		QCOMPARE(halves_.at(1).first, 6);
		QCOMPARE(halves_.at(1).count, 6);
		QCOMPARE(split_(height_(0, 1) - 1).size(), 1);

			//A sheet with room for eight of them
		auto border_ = folio_->border_and_titleblock.exportBorder();
		border_.rows_count = 3;
		border_.rows_height = (height_(0, 8) + 3) / 3;
		folio_->border_and_titleblock.importBorder(border_);
		{
			AddTerminalStripItemDialog dialog(folio_);
			QCOMPARE(tableOf(dialog)->rowCount(), 1);
		}
		QetSettings::setStripPlanSplitByHeight(true);
		QetSettings::setStripPlanKeptOnSheet(true);
		{
			AddTerminalStripItemDialog dialog(folio_);
			QCOMPARE(tableOf(dialog)->rowCount(), 2);
			tableOf(dialog)->selectRow(1);
			dialog.place();
		}
		QetSettings::setStripPlanSplitByHeight(false);
		QetSettings::setStripPlanKeptOnSheet(false);
		const auto items_ = itemsOf(folio_);
		QCOMPARE(items_.size(), 1);
		QCOMPARE(items_.first()->sectionFirst(), 6);
		QVERIFY(folio_->border_and_titleblock.insideBorderRect().contains(
				items_.first()->boundingRect().translated(
					items_.first()->pos())));
	}

		//A strip whose terminals have a cable each, the box of it so wide
		//that it stands under the last one
	static TerminalStrip *cabledStripOf(QETProject &project, int terminals)
	{
		auto *strip_ = project.newTerminalStrip(QString(), QString(),
												QStringLiteral("X1"));
		for (int i = 0 ; i < terminals ; ++i) {
			ElementData data_;
			auto &info_ = data_.m_informations;
			info_.addValue(QStringLiteral("label"), QString::number(i + 1));
			info_.addValue(RealTerminal::cableInfoKey(),
						   QStringLiteral("W%1").arg(i + 1));
			info_.addValue(RealTerminal::cableTargetInfoKey(),
						   QString(60, QLatin1Char('M')));
			strip_->addTerminal(RealTerminal::createSpare(data_));
		}
		return strip_;
	}

	static qreal heightOf(TerminalStrip *strip, int first, int count)
	{
		return TerminalStripDrawer::TerminalStripDrawer(
			QSharedPointer<TerminalStripDrawer::SectionStrip>::create(
				interfaceOf(strip), first, count),
			strip->project()->projectPropertiesHandler()
				.terminalStripLayoutHandler().defaultLayout())
				.boundingRect().height();
	}

	static void placeAll(Diagram *folio)
	{
		AddTerminalStripItemDialog dialog(folio);
		dialog.findChild<QCheckBox *>(QStringLiteral("m_place_all_cb"))
				->setChecked(true);
		dialog.place();
	}

		//A title block template in the project
	static void embed(QETProject &project, const QString &name,
					  const QString &align = QString())
	{
		QDomDocument document_;
		QVERIFY(document_.setContent(titleBlockXml(name, align)));
		project.embeddedTitleBlockTemplatesCollection()
				->setTemplateXmlDescription(name, document_.documentElement());
	}

	static QString titleBlockXml(const QString &text, const QString &align)
	{
		return QStringLiteral(
			"<titleblocktemplate name=\"%1\"><information/><logos/>"
			"<grid rows=\"50;\" cols=\"t100%;\" align=\"%2\">"
			"<field row=\"0\" col=\"0\" name=\"a\"><value>"
			"<translation lang=\"en\">%1</translation></value></field></grid>"
			"</titleblocktemplate>").arg(text, align);
	}

		//Sheets larger than the one of the first plan: a terminal which
		//is on no plan is not taken for placed
	void everyTerminalIsPlacedOnSheetsOfAnotherSize()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		stripOf(project, QStringLiteral("X1"), 120);
		const auto times_drawn_ = [&] {
			QVector<int> times_(120, 0);
			for (auto *item_ : itemsOf(project)) {
				const int end_ = item_->sectionCount() < 0
						? 120 : item_->sectionFirst() + item_->sectionCount();
				for (int i = item_->sectionFirst() ; i < end_ ; ++i) {
					++times_[i];
				}
			}
			return times_;
		};
		QetSettings::setStripPlanSplitToSheet(true);
		{
			AddTerminalStripItemDialog dialog(folio_);
			QVERIFY(tableOf(dialog)->rowCount() > 1);
			tableOf(dialog)->selectRow(1);
			dialog.place();
		}
		auto border_ = project.defaultBorderProperties();
		border_.columns_count = border_.columns_count * 3 / 2;
		project.setDefaultBorderProperties(border_);
		placeAll(folio_);
		QetSettings::setStripPlanSplitToSheet(false);
		QCOMPARE(times_drawn_(), QVector<int>(120, 1));

			//No break any more: the rest goes on one plan
		project.undoStack()->undo();
		QCOMPARE(itemsOf(project).size(), 1);
		placeAll(folio_);
		QCOMPARE(times_drawn_(), QVector<int>(120, 1));
	}

		//A long strip which needs parts smaller than a third of it
	void aLongStripIsSplitInManyParts()
	{
		QETProject project;
		auto *strip_ = cabledStripOf(project, 60);
		const auto pattern_ = project.projectPropertiesHandler()
				.terminalStripLayoutHandler().defaultLayout();
		const auto split_ = [&](qreal max_height) {
			return TerminalStripDrawer::calculateSections(
				interfaceOf(strip_), pattern_,
				TerminalStripLayoutPattern::DrawStyle::Schematic, 0, max_height);
		};
		const qreal room_ = heightOf(strip_, 0, 15) + 1;
		const auto parts_ = split_(room_);
		QVERIFY(parts_.size() >= 4);
		int next_ = 0;
		for (const auto &part_ : parts_) {
			QCOMPARE(part_.first, next_);
			next_ += part_.count;
			QVERIFY(heightOf(strip_, part_.first, part_.count) <= room_);
		}
		QCOMPARE(next_, 60);
			//Not into parts of a few terminals only
		QCOMPARE(split_(heightOf(strip_, 0, 3) + 1).size(), 1);
	}

		//A plan which only just fits is on the sheet
	void aPlanThatJustFitsIsOnTheSheet()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		auto *strip_ = cabledStripOf(project, 12);
		QetSettings::setStripPlanSplitByHeight(true);
		QetSettings::setStripPlanKeptOnSheet(true);
		QStringList wrong_;
		for (int more_ = 0 ; more_ < 14 ; ++more_)
		{
			auto border_ = folio_->border_and_titleblock.exportBorder();
			border_.rows_count = 3;
			border_.rows_height = (heightOf(strip_, 0, 12) + more_
				- (border_.display_columns
				   ? 0 : border_.columns_header_height)) / 3;
			folio_->border_and_titleblock.importBorder(border_);
			{
				AddTerminalStripItemDialog dialog(folio_);
				tableOf(dialog)->selectRow(0);
				dialog.place();
			}
			auto *item_ = itemsOf(folio_).first();
			if (!folio_->border_and_titleblock.insideBorderRect().contains(
						item_->boundingRect().translated(item_->pos()))) {
				wrong_ << QString::number(more_);
			}
			project.undoStack()->undo();
		}
		QetSettings::setStripPlanSplitByHeight(false);
		QetSettings::setStripPlanKeptOnSheet(false);
		QCOMPARE(wrong_, QStringList());
	}

		//The list of the cables is no narrower under one terminal than
		//under many, so it breaks no strip
	void theListOfTheCablesBreaksNoStrip()
	{
		struct Real : TerminalStripDrawer::AbstractRealTerminalInterface
		{
			QString number;
			QUuid uuid = QUuid::createUuid();
			QString label() const override {return number;}
			bool isBridged() const override {return false;}
			TerminalStripDrawer::AbstractBridgeInterface *bridge() const override
			{return nullptr;}
			QString xref() const override {return QString();}
			QString cable() const override {return "W" + number;}
			QVector<TerminalStripDrawer::CableConnection>
			cableConnections() const override
			{return {{uuid, "W" + number, "1"}};}
			QStringList cableDetails(const QUuid &) const override
			{return {QStringLiteral("MM ").repeated(60)};}
		};
		struct Block : TerminalStripDrawer::AbstractPhysicalTerminalInterface
		{
			QSharedPointer<TerminalStripDrawer::AbstractRealTerminalInterface> real;
			QVector<QSharedPointer<TerminalStripDrawer::AbstractRealTerminalInterface>>
			realTerminals() const override {return {real};}
		};
		struct Strip : TerminalStripDrawer::AbstractTerminalStripInterface
		{
			QVector<QSharedPointer<TerminalStripDrawer::AbstractPhysicalTerminalInterface>> blocks;
			QString installation() const override {return QString();}
			QString location() const override {return QString();}
			QString name() const override {return QStringLiteral("X1");}
			QVector<QSharedPointer<TerminalStripDrawer::AbstractPhysicalTerminalInterface>>
			physicalTerminal() const override {return blocks;}
		};
		auto strip_ = QSharedPointer<Strip>::create();
		for (int i = 0 ; i < 40 ; ++i) {
			auto real_ = QSharedPointer<Real>::create();
			real_->number = QString::number(i + 1);
			auto block_ = QSharedPointer<Block>::create();
			block_->real = real_;
			strip_->blocks << block_;
		}
		QETProject project;
		const auto pattern_ = project.projectPropertiesHandler()
				.terminalStripLayoutHandler().defaultLayout();
		const auto parts_ = [&] {
			return TerminalStripDrawer::calculateSections(
				strip_, pattern_,
				TerminalStripLayoutPattern::DrawStyle::Schematic, 300).size();
		};
		const auto without_ = parts_();
		QVERIFY(without_ > 1 && without_ < 10);
		QetSettings::setStripCableDetailsShown(true);
		const auto with_ = parts_();
		QetSettings::setStripCableDetailsShown(false);
		QCOMPARE(with_, without_);
	}

		//A plan on an open folio follows its cables, and the settings a
		//workflow changes
	void aPlacedPlanIsDrawnAgain()
	{
		auto *view_ = QetAppTest::view();
		QVERIFY(view_);
		Diagram *folio_ = view_->diagram();
		auto *project_ = folio_->project();
		auto *item_ = new TerminalStripItem(
				stripOf(*project_, QStringLiteral("X1"), 4));
		folio_->addItem(item_);
		const auto redrawn_ = [&](const std::function<void()> &act) {
			QTest::qWait(50);
			QSignalSpy spy_(folio_, &QGraphicsScene::changed);
			act();
			QTest::qWait(100);
			for (const auto &change_ : spy_) {
				for (const QRectF &rect_ : change_.at(0).value<QList<QRectF>>()) {
					if (rect_.intersects(item_->sceneBoundingRect())) {
						return true;
					}
				}
			}
			return false;
		};
		const auto data_changed_ = [&] {
			emit project_->dataBase()->dataBaseUpdated();
		};
		QVERIFY(!redrawn_([] {}));
		QVERIFY(!redrawn_(data_changed_));
		QetSettings::setStripCableDetailsShown(true);
		const bool with_details_ = redrawn_(data_changed_);
		QetSettings::setStripCableDetailsShown(false);
		const bool with_settings_ = redrawn_([] {
			QETApp::instance()->settingsChosen();
		});
		folio_->removeItem(item_);
		delete item_;
		QVERIFY(with_details_);
		QVERIFY(with_settings_);
	}

		//What the page of the project properties shows of the sheets is
		//what they get: a date which is the current one, a template the
		//project holds
	void thePageKeepsTheTitleBlockOfThePlanSheets()
	{
		QetSettings::setStripPlanOwnSheet(true);
		QETProject project;
		project.addNewDiagram();
		auto &handler_ = project.projectPropertiesHandler()
				.terminalStripLayoutHandler();
		auto title_block_ = project.defaultTitleBlockProperties();
		title_block_.useDate = TitleBlockProperties::CurrentDate;
		title_block_.date = QDate::currentDate();
		project.setDefaultTitleBlockProperties(title_block_);
		{
			TerminalStripProjectConfigPage page_(&project);
			page_.findChild<QCheckBox *>(QStringLiteral("m_plan_sheet_check"))
					->setChecked(true);
			page_.applyProjectConf();
		}
		QCOMPARE(int(handler_.planSheet()->title_block.useDate),
				 int(TitleBlockProperties::CurrentDate));

			//Its own collection is not on this computer
		embed(project, QStringLiteral("mine"));
		auto sheet_ = *handler_.planSheet();
		sheet_.title_block.template_name = QStringLiteral("mine");
		sheet_.title_block.collection = QET::Custom;
		handler_.setPlanSheet(sheet_);
		{
			TerminalStripProjectConfigPage page_(&project);
			page_.applyProjectConf();
		}
		QetSettings::setStripPlanOwnSheet(false);
		QCOMPARE(handler_.planSheet()->title_block.template_name,
				 QStringLiteral("mine"));
	}

		//Another template of the same name is in the project: keeping
		//both, the sheets get the one picked; cancelled, the one before
	void thePlanSheetNamesTheTemplatePicked()
	{
		QetSettings::setStripPlanOwnSheet(true);
		QVERIFY(QDir().mkpath(QETApp::customTitleBlockTemplatesDir()));
		QFile file_(QETApp::customTitleBlockTemplatesDir()
					+ QStringLiteral("/A3.titleblock"));
		QVERIFY(file_.open(QIODevice::WriteOnly));
		file_.write(titleBlockXml(QStringLiteral("new"), QString()).toUtf8());
		file_.close();
		auto *custom_ = QETApp::customTitleBlockTemplatesCollection();
		QMetaObject::invokeMethod(custom_, "fileSystemChanged",
								  Q_ARG(QString, QString()));
		QVERIFY(custom_->templates().contains(QStringLiteral("A3")));

		QETProject project;
		project.addNewDiagram();
		embed(project, QStringLiteral("A3"));
		auto &handler_ = project.projectPropertiesHandler()
				.terminalStripLayoutHandler();
		const auto pick_ = [&](bool keep) {
			TerminalStripProjectConfigPage page_(&project);
			page_.findChild<QCheckBox *>(QStringLiteral("m_plan_sheet_check"))
					->setChecked(true);
			TitleBlockProperties title_block_;
			title_block_.template_name = QStringLiteral("A3");
			title_block_.collection = QET::Custom;
			page_.findChild<TitleBlockPropertiesWidget *>()
					->setProperties(title_block_);
			bool asked_ = false;
			QTimer::singleShot(200, &page_, [&] {
				if (auto *window_ = qobject_cast<QDialog *>(
							QApplication::activeModalWidget())) {
					asked_ = true;
					keep ? window_->accept() : window_->reject();
				}
			});
			page_.applyProjectConf();
			return asked_;
		};
		QVERIFY(pick_(false));
		QCOMPARE(handler_.planSheet()->title_block.template_name,
				 project.defaultTitleBlockProperties().template_name);
		QVERIFY(pick_(true));
		QetSettings::setStripPlanOwnSheet(false);
		const auto named_ = handler_.planSheet()->title_block.template_name;
		auto *embedded_ = project.embeddedTitleBlockTemplatesCollection();
		QVERIFY(named_ != QLatin1String("A3"));
		QVERIFY(embedded_->templates().contains(named_));

			//Cleaning the project takes the one nothing uses only
		embedded_->deleteUnusedTitleBlocKTemplates();
		QCOMPARE(embedded_->templates(), QList<QString>{named_});
	}

		//Every text of the title block can name the plan, and the group
		//of the folio before is taken unless there is one of their own
	void theTitleBlockOfThePlanSheetsNamesThePlan()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		auto before_ = folio_->border_and_titleblock.exportTitleBlock();
		before_.folio_group = QStringLiteral("G1");
		before_.higher_plant = QStringLiteral("HP");
		folio_->border_and_titleblock.importTitleBlock(before_);
		project.newTerminalStrip(QStringLiteral("PL"), QStringLiteral("LO"),
								 QStringLiteral("X1"));
		TerminalPlanSheet sheet_;
		sheet_.border = project.defaultBorderProperties();
		sheet_.title_block.plant = QStringLiteral("%{installation}");
		sheet_.title_block.locmach = QStringLiteral("%{location}");
		sheet_.title_block.author = QStringLiteral("%{strip}");
		auto &handler_ = project.projectPropertiesHandler()
				.terminalStripLayoutHandler();
		handler_.setPlanSheet(sheet_);
		QetSettings::setStripPlanOwnSheet(true);
		const auto made_ = [&](bool take_group) {
			QetSettings::setNewFolioTakesPreviousGroup(take_group);
			placeAll(folio_);
			QetSettings::setNewFolioTakesPreviousGroup(false);
			const auto title_block_ = project.diagrams().last()
					->border_and_titleblock.exportTitleBlock();
			project.undoStack()->undo();
			return title_block_;
		};
		const auto plain_ = made_(false);
		const auto grouped_ = made_(true);
		sheet_.title_block.folio_group = QStringLiteral("PLANS");
		handler_.setPlanSheet(sheet_);
		const auto own_ = made_(true);
			//Typed as a variable which this strip leaves empty
		sheet_.title_block.folio_group = QStringLiteral("%{installation}");
		handler_.setPlanSheet(sheet_);
		project.terminalStrip().first()->setInstallation(QString());
		const auto empty_ = made_(true);
		QetSettings::setStripPlanOwnSheet(false);
		QCOMPARE(plain_.plant, QStringLiteral("PL"));
		QCOMPARE(plain_.locmach, QStringLiteral("LO"));
		QCOMPARE(plain_.author, QStringLiteral("X1"));
		QCOMPARE(plain_.folio_group, QString());
		QCOMPARE(grouped_.folio_group, QStringLiteral("G1"));
		QCOMPARE(grouped_.higher_plant, QStringLiteral("HP"));
		QCOMPARE(own_.folio_group, QStringLiteral("PLANS"));
		QCOMPARE(own_.higher_plant, QStringLiteral("HP"));
		QCOMPARE(empty_.folio_group, QString());
	}

		//A plant renamed in the whole project is renamed for the sheets
		//of the plans still to come, and back with undo
	void renamingAPlantRenamesThePlanSheets()
	{
		QETProject project;
		project.addNewDiagram();
		auto &handler_ = project.projectPropertiesHandler()
				.terminalStripLayoutHandler();
		TerminalPlanSheet sheet_;
		sheet_.title_block.plant = QStringLiteral("A1");
		handler_.setPlanSheet(sheet_);
		PlaceRename::Request request_;
		request_.plant = QStringLiteral("A1");
		request_.new_name = QStringLiteral("B1");
		auto *command_ = PlaceRename::command(&project, request_);
		QVERIFY(command_);
		project.undoStack()->push(command_);
		QCOMPARE(handler_.planSheet()->title_block.plant, QStringLiteral("B1"));
		project.undoStack()->undo();
		QCOMPARE(handler_.planSheet()->title_block.plant, QStringLiteral("A1"));

			//A location of that plant
		sheet_.title_block.locmach = QStringLiteral("L1");
		handler_.setPlanSheet(sheet_);
		request_.rename_location = true;
		request_.location = QStringLiteral("L1");
		request_.new_name = QStringLiteral("L2");
		command_ = PlaceRename::command(&project, request_);
		QVERIFY(command_);
		project.undoStack()->push(command_);
		QCOMPARE(handler_.planSheet()->title_block.locmach, QStringLiteral("L2"));
		QCOMPARE(handler_.planSheet()->title_block.plant, QStringLiteral("A1"));
		project.undoStack()->undo();
		QCOMPARE(handler_.planSheet()->title_block.locmach, QStringLiteral("L1"));
	}

		//Where a long strip breaks is found in a few tries, not by trying
		//each number of terminals: that took seconds
	void theHeightOfALongStripIsTriedAFewTimes()
	{
		struct Real : TerminalStripDrawer::AbstractRealTerminalInterface
		{
			int *asked{nullptr};
			QString number;
			QUuid uuid = QUuid::createUuid();
			QString label() const override {++*asked; return number;}
			bool isBridged() const override {++*asked; return false;}
			bool isShield() const override {++*asked; return false;}
			qreal widthMm() const override {++*asked; return 0;}
			int stage() const override {++*asked; return 0;}
			bool hasSeparatorAfter() const override
			{++*asked; return false;}
			bool hasEndStopAfter() const override
			{++*asked; return false;}
			ElementData::TerminalType type() const override
			{++*asked; return ElementData::TTGeneric;}
			TerminalStripDrawer::AbstractBridgeInterface *bridge() const override
			{++*asked; return nullptr;}
			QString xref() const override {return QString();}
			QString cable() const override {return "W" + number;}
			QVector<TerminalStripDrawer::CableConnection>
			cableConnections() const override
			{return {{uuid, "W" + number, "1"}};}
			QVector<QString> cableTarget() const override
			{return {QString(60, 'M')};}
			QVector<QString> cableTarget(const QUuid &) const override
			{return {QString(60, 'M')};}
		};
		struct Block : TerminalStripDrawer::AbstractPhysicalTerminalInterface
		{
			QSharedPointer<TerminalStripDrawer::AbstractRealTerminalInterface> real;
			QVector<QSharedPointer<TerminalStripDrawer::AbstractRealTerminalInterface>>
			realTerminals() const override {return {real};}
		};
		struct Strip : TerminalStripDrawer::AbstractTerminalStripInterface
		{
			QVector<QSharedPointer<TerminalStripDrawer::AbstractPhysicalTerminalInterface>> blocks;
			QString installation() const override {return QString();}
			QString location() const override {return QString();}
			QString name() const override {return QStringLiteral("X1");}
			QVector<QSharedPointer<TerminalStripDrawer::AbstractPhysicalTerminalInterface>>
			physicalTerminal() const override {return blocks;}
		};
		int asked_ = 0;
		auto strip_ = QSharedPointer<Strip>::create();
		for (int i = 0 ; i < 200 ; ++i) {
			auto real_ = QSharedPointer<Real>::create();
			real_->asked = &asked_;
			real_->number = QString::number(i + 1);
			auto block_ = QSharedPointer<Block>::create();
			block_->real = real_;
			strip_->blocks << block_;
		}
		QETProject project;
		const auto pattern_ = project.projectPropertiesHandler()
				.terminalStripLayoutHandler().defaultLayout();
		const auto height_ = [&](int first, int count) {
			return TerminalStripDrawer::TerminalStripDrawer(
				QSharedPointer<TerminalStripDrawer::SectionStrip>::create(
					strip_, first, count), pattern_).boundingRect().height();
		};
		const qreal room_ = height_(0, 15) + 1;
		asked_ = 0;
		QVERIFY(height_(0, 200) > room_);
		const int once_ = asked_;
		QVERIFY(once_ > 0);
		asked_ = 0;
		const auto parts_ = TerminalStripDrawer::calculateSections(
				strip_, pattern_,
				TerminalStripLayoutPattern::DrawStyle::Schematic, 0, room_);
		const int drawn_ = asked_ / once_;
		QVERIFY(parts_.size() >= 200 / 15);
		QVERIFY2(drawn_ <= 20 * parts_.size(),
				 qPrintable(QString::number(drawn_)));
	}

		//The list of the cables has fewer lines under a wider part, which
		//can fit where a small one does not
	void aWidePartWithFewerLinesIsFound()
	{
		struct Real : TerminalStripDrawer::AbstractRealTerminalInterface
		{
			QUuid uuid;
			QString details;
			QString label() const override {return QStringLiteral("1");}
			bool isBridged() const override {return false;}
			TerminalStripDrawer::AbstractBridgeInterface *bridge() const override
			{return nullptr;}
			QString xref() const override {return QString();}
			QString cable() const override {return QStringLiteral("W1");}
			QVector<TerminalStripDrawer::CableConnection>
			cableConnections() const override
			{return {{uuid, "W1", "1"}};}
			QStringList cableDetails(const QUuid &) const override
			{return {details};}
		};
		struct Block : TerminalStripDrawer::AbstractPhysicalTerminalInterface
		{
			QSharedPointer<TerminalStripDrawer::AbstractRealTerminalInterface> real;
			QVector<QSharedPointer<TerminalStripDrawer::AbstractRealTerminalInterface>>
			realTerminals() const override {return {real};}
		};
		struct Strip : TerminalStripDrawer::AbstractTerminalStripInterface
		{
			QVector<QSharedPointer<TerminalStripDrawer::AbstractPhysicalTerminalInterface>> blocks;
			QString installation() const override {return QString();}
			QString location() const override {return QString();}
			QString name() const override {return QStringLiteral("X1");}
			QVector<QSharedPointer<TerminalStripDrawer::AbstractPhysicalTerminalInterface>>
			physicalTerminal() const override {return blocks;}
		};
			//A cable of 26 terminals with a long text, then 18 with a
			//line each
		const QUuid long_cable_{QUuid::createUuid()};
		auto strip_ = QSharedPointer<Strip>::create();
		for (int i = 0 ; i < 44 ; ++i) {
			auto real_ = QSharedPointer<Real>::create();
			real_->uuid = i < 26 ? long_cable_ : QUuid::createUuid();
			real_->details = QStringLiteral("MMM ").repeated(i < 26 ? 400 : 1);
			auto block_ = QSharedPointer<Block>::create();
			block_->real = real_;
			strip_->blocks << block_;
		}
		QETProject project;
		const auto pattern_ = project.projectPropertiesHandler()
				.terminalStripLayoutHandler().defaultLayout();
		const auto height_ = [&](int first, int count) {
			return TerminalStripDrawer::TerminalStripDrawer(
				QSharedPointer<TerminalStripDrawer::SectionStrip>::create(
					strip_, first, count), pattern_).boundingRect().height();
		};
		QetSettings::setStripCableDetailsShown(true);
		const qreal room_ = qMax(height_(0, 26), height_(26, 18)) + 1;
		const qreal few_ = height_(0, 5);
		const qreal whole_ = height_(0, 44);
		const auto parts_ = TerminalStripDrawer::calculateSections(
				strip_, pattern_,
				TerminalStripLayoutPattern::DrawStyle::Schematic, 0, room_);
		qreal highest_ = 0;
		for (const auto &part_ : parts_) {
			highest_ = qMax(highest_, height_(part_.first, part_.count));
		}
		QetSettings::setStripCableDetailsShown(false);
		QVERIFY2(few_ > room_ && whole_ > room_, qPrintable(
				QStringLiteral("%1 %2 %3").arg(few_).arg(whole_).arg(room_)));
		QVERIFY(parts_.size() > 1);
		QVERIFY(highest_ <= room_);
	}

		//Where the two halves of a strip fit, all its parts do, whatever its
		//cables are like
	void twoHalvesWhichFitAreFound()
	{
		struct Real : TerminalStripDrawer::AbstractRealTerminalInterface
		{
			QUuid uuid;
			QString details;
			int target{0};
			QString label() const override {return QStringLiteral("1");}
			bool isBridged() const override {return false;}
			TerminalStripDrawer::AbstractBridgeInterface *bridge() const override
			{return nullptr;}
			QString xref() const override {return QString();}
			QString cable() const override {return QStringLiteral("W1");}
			QVector<TerminalStripDrawer::CableConnection>
			cableConnections() const override
			{return {{uuid, "W1", "1"}};}
			QVector<QString> cableTarget() const override
			{return {QString(target, 'M')};}
			QVector<QString> cableTarget(const QUuid &) const override
			{return {QString(target, 'M')};}
			QStringList cableDetails(const QUuid &) const override
			{return {details};}
		};
		struct Block : TerminalStripDrawer::AbstractPhysicalTerminalInterface
		{
			QSharedPointer<TerminalStripDrawer::AbstractRealTerminalInterface> real;
			QVector<QSharedPointer<TerminalStripDrawer::AbstractRealTerminalInterface>>
			realTerminals() const override {return {real};}
		};
		struct Strip : TerminalStripDrawer::AbstractTerminalStripInterface
		{
			QVector<QSharedPointer<TerminalStripDrawer::AbstractPhysicalTerminalInterface>> blocks;
			QString installation() const override {return QString();}
			QString location() const override {return QString();}
			QString name() const override {return QStringLiteral("X1");}
			QVector<QSharedPointer<TerminalStripDrawer::AbstractPhysicalTerminalInterface>>
			physicalTerminal() const override {return blocks;}
		};
		QETProject project;
		const auto pattern_ = project.projectPropertiesHandler()
				.terminalStripLayoutHandler().defaultLayout();
		QetSettings::setStripCableDetailsShown(true);
		QRandomGenerator random_(7);
		int tried_ = 0;
		QStringList wrong_;
		for (int round_ = 0 ; round_ < 150 ; ++round_)
		{
			const int count_ = 20 + random_.bounded(50);
			const int cores_ = QList<int>{1, 4, 12, 30}.at(random_.bounded(4));
			auto strip_ = QSharedPointer<Strip>::create();
			auto real_ = QSharedPointer<Real>::create();
			for (int i = 0, left_ = 0 ; i < count_ ; ++i, --left_) {
				if (!left_) {
					left_ = 1 + random_.bounded(cores_);
					real_ = QSharedPointer<Real>::create();
					real_->uuid = QUuid::createUuid();
					real_->target = random_.bounded(60);
					real_->details = QStringLiteral("MMM ")
							.repeated(1 + random_.bounded(60));
				}
				auto block_ = QSharedPointer<Block>::create();
				block_->real = real_;
				strip_->blocks << block_;
			}
			const auto height_ = [&](int first, int count) {
				return TerminalStripDrawer::TerminalStripDrawer(
					QSharedPointer<TerminalStripDrawer::SectionStrip>::create(
						strip_, first, count), pattern_).boundingRect().height();
			};
			const int half_ = (count_ + 1) / 2;
			const qreal room_ = qMax(height_(0, half_),
									 height_(half_, count_ - half_));
			if (height_(0, count_) <= room_) {
				continue;
			}
			++tried_;
			for (const auto &part_ : TerminalStripDrawer::calculateSections(
					 strip_, pattern_,
					 TerminalStripLayoutPattern::DrawStyle::Schematic, 0, room_)) {
				if (height_(part_.first, part_.count) > room_) {
					wrong_ << QStringLiteral("%1: %2+%3").arg(round_)
							  .arg(part_.first).arg(part_.count);
				}
			}
		}
		QetSettings::setStripCableDetailsShown(false);
		QVERIFY(tried_ > 20);
		QCOMPARE(wrong_, QStringList());
	}

		//A plan of terminals the strip has no more says nothing about
		//the ones it has
	void aPlanPastTheEndOfTheStripPlacesNothing()
	{
		QETProject project;
		Diagram *folio_ = project.addNewDiagram();
		auto *item_ = new TerminalStripItem(
				stripOf(project, QStringLiteral("X1"), 4));
		item_->setSection(6, 2);
		folio_->addItem(item_);
		AddTerminalStripItemDialog dialog(folio_);
		QCOMPARE(textsOfColumn(tableOf(dialog), 2),
				 QStringList{QStringLiteral("no")});

			//A strip without terminals is placed as it is
		project.newTerminalStrip(QString(), QString(), QStringLiteral("X2"));
		const auto placed_ = [&] {
			AddTerminalStripItemDialog other_(folio_);
			return textsOfColumn(tableOf(other_), 2).last();
		};
		QCOMPARE(placed_(), QStringLiteral("no"));
		folio_->addItem(new TerminalStripItem(project.terminalStrip().last()));
		QCOMPARE(placed_(), QStringLiteral("yes"));
	}

		//A title block which stands at the right inside the drawing area
		//is kept clear, on a new sheet and on the one which is open
	void theTitleBlockAtTheRightIsKeptClear()
	{
		QETProject project;
		embed(project, QStringLiteral("inside"), QStringLiteral("bottom"));
		auto title_block_ = project.defaultTitleBlockProperties();
		title_block_.template_name = QStringLiteral("inside");
		title_block_.collection = QET::Embedded;
		title_block_.display_at = Qt::RightEdge;
		project.setDefaultTitleBlockProperties(title_block_);
		Diagram *folio_ = project.addNewDiagram();
		stripOf(project, QStringLiteral("X1"), 120);
		QetSettings::setStripPlanSplitToSheet(true);
		QetSettings::setStripPlanKeptOnSheet(true);
		{
			AddTerminalStripItemDialog dialog(folio_);
			tableOf(dialog)->selectRow(0);
			dialog.place();
		}
		placeAll(folio_);
		QetSettings::setStripPlanSplitToSheet(false);
		QetSettings::setStripPlanKeptOnSheet(false);
		const auto items_ = itemsOf(project);
		QVERIFY(items_.size() > 2);
		for (auto *item_ : items_) {
			const auto &sheet_ = item_->diagram()->border_and_titleblock;
			const QRectF plan_ = item_->boundingRect().translated(item_->pos());
			QVERIFY(sheet_.insideBorderRect()
					.intersects(sheet_.titleBlockRect()));
			QVERIFY(sheet_.insideBorderRect().contains(plan_));
			QVERIFY(!plan_.intersects(sheet_.titleBlockRect()));
		}
	}

		//The paper sizes of the plan sheets follow the drawing scale
		//picked in the same visit to the project properties
	void thePaperOfThePlanSheetsFollowsTheScale()
	{
		QetSettings::setStripPlanOwnSheet(true);
		QETProject project;
		project.addNewDiagram();
		QWidget parent_;
		ProjectPropertiesDialog dialog_(&project, &parent_);
		QetSettings::setStripPlanOwnSheet(false);
		auto *main_ = parent_.findChild<ProjectMainConfigPage *>();
		auto *page_ = parent_.findChild<TerminalStripProjectConfigPage *>();
		QVERIFY(main_ && page_);
		page_->findChild<QCheckBox *>(QStringLiteral("m_plan_sheet_check"))
				->setChecked(true);
		auto *paper_ = page_->findChild<QComboBox *>(QStringLiteral("m_paper_cb"));
		QVERIFY(paper_);
		const auto size_ = [&] {
			page_->applyProjectConf();
			const auto border_ = project.projectPropertiesHandler()
					.terminalStripLayoutHandler().planSheet()->border;
			return border_.columns_count * border_.columns_width;
		};
		paper_->setCurrentIndex(1);
		emit paper_->activated(1);
		emit main_->paperPxPerMmChanged(4);
		const qreal small_ = size_();
		emit main_->paperPxPerMmChanged(8);
		QVERIFY(size_() > 1.5 * small_);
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
