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
/*
	One terminal block drawn on several folios (issue #2136, stage 4): a
	terminal symbol joined to another one becomes a further drawing of the
	same terminal. It leaves its own place in the strip, the block carries
	the wires of both, each at the clamping point the symbol's *Clamping
	points* property gives, and the join is saved as a drawing_of
	attribute that a version without joins reads as one more level.

	The fixture is the one of tst_terminalclamping: the strip X1 with the
	elements 891b70f2 (no wire of its own: its wires are cores of the cable
	W1) and 4861e268 (one wire of its own, to de9ccb25).
*/
#include "qetapptest.h"

#include "TerminalStrip/UndoCommand/jointerminalscommand.h"
#include "TerminalStrip/UndoCommand/addterminalstripcommand.h"
#include "TerminalStrip/UndoCommand/addterminaltostripcommand.h"
#include "TerminalStrip/UndoCommand/groupterminalscommand.h"
#include "TerminalStrip/UndoCommand/bridgeterminalscommand.h"
#include "elementprovider.h"
#include "bridge/bridge.h"
#include "cable/cable.h"
#include "qetgraphicsitem/conductor.h"
#include "bridge/bridgemanager.h"
#include "terminallist/terminallistrows.h"
#include "TerminalStrip/ui/terminalstripeditor.h"
#include "TerminalStrip/physicalterminal.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/GraphicsItem/terminalstripdrawer.h"
#include "TerminalStrip/GraphicsItem/terminalstripitem.h"
#include "TerminalStrip/terminalstripautoimport.h"
#include "TerminalStrip/UndoCommand/changeterminallevel.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/terminalstripbridge.h"
#include "diagram.h"
#include "duplicatelabels.h"
#include "factory/elementfactory.h"
#include "labellistexport.h"
#include "ui/terminalnumberingdialog.h"
#include "ui/terminalpropertieswidget.h"
#include "diagramcontent.h"
#include "diagramcontext.h"
#include "qetgraphicsitem/terminalelement.h"
#include "projectcheck.h"
#include "projectcheck/checksettings.h"
#include "undocommand/deleteqgraphicsitemcommand.h"
#include "undocommand/removediagramcommand.h"
#include "ui/configpage/generalconfigurationpage.h"
#include "ui/elementinfowidget.h"
#include "utils/qetsettings.h"
#include "qetinformation.h"
#include "dataBase/projectdatabase.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/terminal.h"
#include "qetapp.h"
#include "qetgraphicsitem/terminalelement.h"
#include "qetproject.h"
#include "qetresult.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGraphicsScene>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QDomDocument>
#include <QFile>
#include <QItemSelectionModel>
#include <QPushButton>
#include <QTableView>
#include <QSqlError>
#include <QSqlQuery>
#include <QLineEdit>
#include <QUndoStack>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

class tst_terminaljoin : public QObject
{
	Q_OBJECT

	QETProject *m_project = nullptr;
	QTemporaryDir m_dir;

	static QSharedPointer<RealTerminal> terminalOf(QETProject *project, const QString &uuid)
	{
		for (TerminalStrip *strip : project->terminalStrip())
		{
			for (const auto &block : strip->physicalTerminal())
			{
				QVector<QSharedPointer<RealTerminal>> all_ = block->realTerminals();
				for (const auto &joined : block->joinedDrawings()) {
					all_.append(joined.drawing);
				}
				for (const auto &real : std::as_const(all_)) {
					if (real && real->element()
						&& real->element()->uuid().toString().contains(uuid)) {
						return real;
					}
				}
			}
		}
		return {};
	}

	QSharedPointer<RealTerminal> head() const { return terminalOf(m_project, QStringLiteral("891b70f2")); }
	QSharedPointer<RealTerminal> other() const { return terminalOf(m_project, QStringLiteral("4861e268")); }

	static void setClampingPoints(const QSharedPointer<RealTerminal> &real, const QString &points)
	{
		DiagramContext info_ = real->element()->elementInformations();
		info_.addValue(RealTerminal::clampingPointsInfoKey(), points);
		real->element()->setElementInformations(info_);
	}

		//Gives the second symbol the label of the first one
	void sameLabel() const
	{
		DiagramContext info_ = other()->element()->elementInformations();
		info_.addValue(QStringLiteral("label"), head()->label());
		info_.addValue(QStringLiteral("formula"), head()->label());
		const auto of_head_ = head()->element()->elementInformations();
		for (const QString &key : {QStringLiteral("plant"),
								   QStringLiteral("location")}) {
			info_.addValue(key, of_head_.value(key));
		}
		other()->element()->setElementInformations(info_);
	}

		//The components the duplicate check reports with one of the two
	int duplicatesOfThePair() const
	{
		int count_ = 0;
		for (const auto &group : DuplicateLabels::find(m_project)) {
			if (group.kind != DuplicateLabels::Kind::Component) continue;
			for (const auto &occurrence : group.occurrences) {
				if (occurrence.item.data() == other()->element()) ++count_;
			}
		}
		return count_;
	}

		//The project check of the clamping points (stage 5)
	QStringList clampingFindings() const
	{
		QStringList texts_;
		QSet<QString> ids_;
		const auto kind_ = ProjectCheck::Kind::ClampingPoints;
		const auto result_ = ProjectCheck::run(m_project, kind_);
		for (const auto &finding : result_.findings) {
			texts_ << finding.text;
			ids_ << CheckSettings::findingId(kind_, finding);
			for (const auto &place : finding.places) {
				if (!place.canShow()) texts_ << QStringLiteral("no place");
			}
		}
			//Each finding can be accepted by itself
		if (ids_.size() != result_.findings.size()) {
			texts_ << QStringLiteral("same id twice");
		}
		return texts_;
	}

	static void setForm(const QSharedPointer<RealTerminal> &real,
						ElementData::TerminalForm form,
						ElementData::TerminalType type = ElementData::TTGeneric)
	{
		auto data_ = real->element()->elementData();
		data_.setTerminalForm(form);
		data_.setTerminalType(type);
		real->element()->setElementData(data_);
	}

  private slots:
	void init()
	{
		QVERIFY(m_dir.isValid());
		const QString fixture = QFINDTESTDATA("fixtures/every_feature.qet");
		QVERIFY(!fixture.isEmpty());
		m_project = new QETProject(fixture);
		QCOMPARE(m_project->state(), QETProject::Ok);
		m_project->loadFolios();
	}

	void cleanup()
	{
		delete m_project;
		m_project = nullptr;
	}

		//The property names a clamping point per pin, in pin order
	void theClampingPointsPropertyIsRead()
	{
		QCOMPARE(RealTerminal::parseClampingPoints(QString()), QVector<int>());
		QCOMPARE(RealTerminal::parseClampingPoints(QStringLiteral("3")), QVector<int>({3}));
		QCOMPARE(RealTerminal::parseClampingPoints(QStringLiteral(" 1, 3 ")), QVector<int>({1, 3}));
		QCOMPARE(RealTerminal::parseClampingPoints(QStringLiteral("3-4")), QVector<int>({3, 4}));
			//Not understood: the pins keep their place
		QCOMPARE(RealTerminal::parseClampingPoints(QStringLiteral("a")), QVector<int>());
		QCOMPARE(RealTerminal::parseClampingPoints(QStringLiteral("0")), QVector<int>());
		QCOMPARE(RealTerminal::parseClampingPoints(QStringLiteral("4-3")), QVector<int>());
		QCOMPARE(RealTerminal::parseClampingPoints(QStringLiteral("1,,2")), QVector<int>());
		QCOMPARE(RealTerminal::parseClampingPoints(QStringLiteral("2147483647")), QVector<int>());
		QCOMPARE(RealTerminal::parseClampingPoints(QStringLiteral("999")), QVector<int>({999}));
		QCOMPARE(RealTerminal::parseClampingPoints(QStringLiteral("1000")), QVector<int>());
		QCOMPARE(RealTerminal::parseClampingPoints(QStringLiteral("1-64")).size(), 64);
		QCOMPARE(RealTerminal::parseClampingPoints(QStringLiteral("1-64,65")), QVector<int>());
		QCOMPARE(RealTerminal::parseClampingPoints(QStringLiteral("1-40,1-40")), QVector<int>());

		const auto real = other();
		QVERIFY(real);
		const auto pins = real->element()->terminals();
		QVERIFY(pins.size() >= 2);
		QCOMPARE(RealTerminal::clampingPointOf(pins.at(0)), 1);
		setClampingPoints(real, QStringLiteral("3,4"));
		QCOMPARE(RealTerminal::clampingPointOf(pins.at(0)), 3);
		QCOMPARE(RealTerminal::clampingPointOf(pins.at(1)), 4);
			//A list shorter than the pins goes on from its last point
		setClampingPoints(real, QStringLiteral("3"));
		QCOMPARE(RealTerminal::clampingPointOf(pins.at(0)), 3);
		QCOMPARE(RealTerminal::clampingPointOf(pins.at(1)), 4);
		setClampingPoints(real, QStringLiteral("3,4"));
			//"3,4" on more pins goes on: 3, 4, 5...
		QCOMPARE(real->clampingPointCount(), int(pins.size()) + 2);
	}

		//A terminal's properties panel has a field for the property; it
		//is no custom property, and an empty field leaves no information
	void thePanelEditsTheClampingPoints()
	{
		const auto real = other();
		Element *element_ = real->element();
		QVERIFY(!QETInformation::elementCustomInfoKeys({RealTerminal::clampingPointsInfoKey()})
					.contains(RealTerminal::clampingPointsInfoKey()));
		{
			ElementInfoWidget panel_(element_);
			auto *field_ = panel_.findChild<QLineEdit *>(QStringLiteral("m_clamping_points_le"));
			QVERIFY(field_);
			QVERIFY(field_->text().isEmpty());
			field_->setText(QStringLiteral("3,4"));
			panel_.apply();
		}
		QCOMPARE(element_->elementInformations().value(RealTerminal::clampingPointsInfoKey()).toString(),
				 QStringLiteral("3,4"));
		QCOMPARE(RealTerminal::clampingPointOf(element_->terminals().first()), 3);
		{
			ElementInfoWidget panel_(element_);
			auto *field_ = panel_.findChild<QLineEdit *>(QStringLiteral("m_clamping_points_le"));
			QVERIFY(field_);
			QCOMPARE(field_->text(), QStringLiteral("3,4"));
				//Text naming no clamping point is not kept: the field
				//shows what the symbol has again
			field_->setText(QStringLiteral("4-3"));
			emit field_->editingFinished();
			QCOMPARE(field_->text(), QStringLiteral("3,4"));
			field_->clear();
			panel_.apply();
		}
		QVERIFY(!element_->elementInformations().contains(RealTerminal::clampingPointsInfoKey()));
			//Several symbols at once: no field, the clamping points are
			//each symbol's own
		{
			ElementInfoWidget panel_(QList<Element *>{element_, head()->element()});
			auto *field_ = panel_.findChild<QLineEdit *>(QStringLiteral("m_clamping_points_le"));
			QVERIFY(!field_ || field_->isHidden() || field_->parentWidget()->isHidden());
		}
	}

		//A joined symbol leaves its place: the block carries its wires
	void aJoinedSymbolIsOneMoreDrawingOfTheBlock()
	{
		const auto head_ = head();
		const auto other_ = other();
		QVERIFY(head_ && other_);
		TerminalStrip *strip = head_->parentStrip();
		QCOMPARE(other_->parentStrip(), strip);
		const int blocks_ = strip->physicalTerminalCount();
		const int levels_ = strip->realTerminals().size();
		QVERIFY(head_->clampedWires().isEmpty());
		const auto wires_ = other_->clampedWires();
		QCOMPARE(wires_.size(), 1);

		QVERIFY(!strip->canJoinTerminals(head_, {head_}));
			//The fixture bridges the two: a bridge belongs to the block,
			//so a bridged drawing does not join
		QVERIFY(other_->isBridged());
		QVERIFY(!strip->canJoinTerminals(head_, {other_}));
		strip->unBridge({head_, other_});
		QVERIFY(!other_->isBridged());
		QVERIFY(strip->canJoinTerminals(head_, {other_}));
		QVERIFY(strip->joinTerminals(head_, {other_}));

		QCOMPARE(strip->physicalTerminalCount(), blocks_ - 1);
		QCOMPARE(strip->realTerminals().size(), levels_ - 1);
		QVERIFY(!strip->realTerminals().contains(other_));
		QVERIFY(other_->isJoinedDrawing());
		QVERIFY(!head_->isJoinedDrawing());
		QCOMPARE(other_->blockHead(), head_);
		QCOMPARE(other_->physicalTerminal(), head_->physicalTerminal());
		QCOMPARE(other_->parentStrip(), strip);
		QCOMPARE(other_->level(), head_->level());
		QCOMPARE(head_->joinedDrawings(), QVector<QSharedPointer<RealTerminal>>({other_}));
		QCOMPARE(head_->physicalTerminal()->levelCount(), 1);

			//The block has the wire of its other drawing, at its point
		QCOMPARE(head_->clampedWires().size(), 1);
		QCOMPARE(head_->clampedWires().first().target, wires_.first().target);
		setClampingPoints(other_, QStringLiteral("3,4"));
		QVERIFY(head_->clampedWires().first().clamping_point >= 3);
		QVERIFY(head_->clampingPointCount() >= 4);

			//A spare terminal, drawn nowhere, has no further drawings
		const auto spare_ = RealTerminal::createSpare(ElementData());
		QVERIFY(strip->addTerminal(spare_));
		QVERIFY(!strip->canJoinTerminals(spare_, {other_}));
		QVERIFY(strip->removeTerminal(spare_));

			//A drawing joined already cannot be joined again
		QVERIFY(!strip->canJoinTerminals(head_, {other_}));
		QVERIFY(!strip->canJoinTerminals(other_, {head_}));

		QVERIFY(strip->unjoinTerminals({other_}));
		QVERIFY(!other_->isJoinedDrawing());
		QCOMPARE(strip->physicalTerminalCount(), blocks_);
		QCOMPARE(strip->pos(other_->physicalTerminal()), strip->pos(head_->physicalTerminal()) + 1);
		QVERIFY(head_->clampedWires().isEmpty());
	}

		//Stage 5: points used twice, points the block does not have, and
		//joined symbols which contradict each other
	void theProjectCheckFindsWrongClampingPoints()
	{
			//A project with no join and no Clamping points: nothing
		QCOMPARE(clampingFindings(), QStringList());
		QVERIFY(!CheckSettings::ruleEnabled(m_project, ProjectCheck::Kind::ClampingPoints));

		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		const QString shown_ = head_->label();
		strip->unBridge({head_, other_});
		QVERIFY(strip->joinTerminals(head_, {other_}));

			//Joined, and both symbols show the points from 1 on
		const auto twice_ = clampingFindings();
		QVERIFY2(!twice_.isEmpty(), "both symbols are wired at one point");
		QVERIFY2(twice_.first().contains(QStringLiteral("is wired in 2 places")),
				 qPrintable(twice_.join(QStringLiteral(" | "))));
		QVERIFY(twice_.first().startsWith(shown_));

			//Shared out: all is well
		setForm(head_, ElementData::TFormFeedThrough4);
		setForm(other_, ElementData::TFormNone);
		setClampingPoints(head_, QStringLiteral("1,2"));
		setClampingPoints(other_, QStringLiteral("3,4"));
		QCOMPARE(clampingFindings(), QStringList());

			//Only two clamping points on the block
		setForm(head_, ElementData::TFormFeedThrough2);
		const QString two_ = ElementData::translatedTerminalForm(ElementData::TFormFeedThrough2);
		QCOMPARE(clampingFindings(), QStringList({
			QStringLiteral("%1: clamping point 3 is used, the block has 2 (%2)").arg(shown_, two_),
			QStringLiteral("%1: clamping point 4 is used, the block has 2 (%2)").arg(shown_, two_)}));

			//The joined symbol gives another form, and a type the first
			//one leaves open: only the form contradicts
		setForm(other_, ElementData::TFormFeedThrough4, ElementData::TTFuse);
		QCOMPARE(clampingFindings(), QStringList({
			QStringLiteral("%1: its joined symbols differ (form: %2 / %3)").arg(
				shown_, two_,
				ElementData::translatedTerminalForm(ElementData::TFormFeedThrough4))}));

			//Taken apart again, each symbol is a block of its own
		QVERIFY(strip->unjoinTerminals({other_}));
		setClampingPoints(head_, QString());
		setClampingPoints(other_, QString());
		QCOMPARE(clampingFindings(), QStringList());
	}

		//A named point the block does not have, on a symbol joined to none
	void theProjectCheckReadsASingleSymbol()
	{
		setForm(other(), ElementData::TFormFeedThrough4);
		setClampingPoints(other(), QStringLiteral("4,5"));
		const auto found_ = clampingFindings();
		QCOMPARE(found_.size(), 1);
		QVERIFY(found_.first().contains(
			QStringLiteral("clamping point 5 is used, the block has 4")));
		setClampingPoints(other(), QStringLiteral("3,4"));
		QCOMPARE(clampingFindings(), QStringList());
	}

		//An accepted finding is what was accepted, not what came after it
	void anotherContradictionIsAnotherFinding()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(strip->joinTerminals(head_, {other_}));
		setClampingPoints(head_, QStringLiteral("1,2"));
		setClampingPoints(other_, QStringLiteral("3,4"));

		QSet<QString> ids_;
		const auto kind_ = ProjectCheck::Kind::ClampingPoints;
		const auto look = [&]() {
			const auto found_ = ProjectCheck::run(m_project, kind_).findings;
			if (found_.size() != 1) return QStringLiteral("%1 findings").arg(found_.size());
			ids_ << CheckSettings::findingId(kind_, found_.first());
			return found_.first().text;
		};
		setForm(head_, ElementData::TFormFeedThrough2);
		setForm(other_, ElementData::TFormFeedThrough4);
		QVERIFY(look().contains(QStringLiteral("(form: ")));
		QCOMPARE(ids_.size(), 1);
		look();
		QCOMPARE(ids_.size(), 1);

		setForm(head_, ElementData::TFormFeedThrough2, ElementData::TTFuse);
		setForm(other_, ElementData::TFormFeedThrough4, ElementData::TTGround);
		QVERIFY(look().contains(QStringLiteral("(type: %1 / %2, form: ").arg(
			ElementData::translatedTerminalType(ElementData::TTFuse),
			ElementData::translatedTerminalType(ElementData::TTGround))));
		QCOMPARE(ids_.size(), 2);

		setForm(head_, ElementData::TFormNone);
		setForm(other_, ElementData::TFormNone);
		for (const auto &[real, function] : {
				 std::make_pair(head_, ElementData::TFPhase),
				 std::make_pair(other_, ElementData::TFNeutral)}) {
			auto data_ = real->element()->elementData();
			data_.setTerminalFunction(function);
			real->element()->setElementData(data_);
		}
		QVERIFY(look().contains(QStringLiteral("(function: %1 / %2)").arg(
			ElementData::translatedTerminalFunction(ElementData::TFPhase),
			ElementData::translatedTerminalFunction(ElementData::TFNeutral))));
		QCOMPARE(ids_.size(), 3);
	}

		//A point named on one of the symbols is shown there
	void aPointIsShownAtTheSymbolNamingIt()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(strip->joinTerminals(head_, {other_}));
		setForm(head_, ElementData::TFormFeedThrough4);
		setForm(other_, ElementData::TFormNone);
		setClampingPoints(head_, QStringLiteral("1,2"));
		setClampingPoints(other_, QStringLiteral("3,4,7"));
		const auto found_ = ProjectCheck::run(
			m_project, ProjectCheck::Kind::ClampingPoints).findings;
		QCOMPARE(found_.size(), 1);
		QVERIFY(found_.first().text.contains(QStringLiteral("clamping point 7 is used")));
		QCOMPARE(found_.first().places.size(), 1);
		QCOMPARE(found_.first().places.first().item.data(), other_->element());
	}

		//Nor is a terminal in no terminal strip left out
	void theProjectCheckReadsALooseTerminal()
	{
		const auto other_ = other();
		TerminalStrip *strip = other_->parentStrip();
		strip->unBridge({head(), other_});
		QVERIFY(strip->removeTerminal(other_));
		QVERIFY(!other_->parentStrip());
		QCOMPARE(clampingFindings(), QStringList());
		setForm(other_, ElementData::TFormFeedThrough2);
		setClampingPoints(other_, QStringLiteral("1,3"));
		const auto found_ = clampingFindings();
		QCOMPARE(found_.size(), 1);
		QVERIFY(found_.first().contains(
			QStringLiteral("clamping point 3 is used, the block has 2")));
	}

		//The layout taken before a join puts everything back
	void theLayoutUndoesAJoin()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		const auto before_ = strip->layout();
		const auto other_block_ = other_->physicalTerminal();
		const int other_pos_ = strip->pos(other_block_);

		QVERIFY(strip->joinTerminals(head_, {other_}));
		strip->restoreLayout(before_);

		QVERIFY(!other_->isJoinedDrawing());
		QCOMPARE(other_->physicalTerminal(), other_block_);
		QCOMPARE(strip->pos(other_block_), other_pos_);
		QVERIFY(strip->realTerminals().contains(other_));
		QVERIFY(head_->joinedDrawings().isEmpty());
	}

		//The manager's buttons go through one undo step each
	void joinAndUnjoinAreUndone()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		const auto other_block_ = other_->physicalTerminal();
		QUndoStack stack_;

		stack_.push(new JoinTerminalsCommand(strip, head_, {other_}));
		QVERIFY(other_->isJoinedDrawing());
		stack_.undo();
		QVERIFY(!other_->isJoinedDrawing());
		QCOMPARE(other_->physicalTerminal(), other_block_);
		stack_.redo();
		QVERIFY(other_->isJoinedDrawing());

		stack_.push(new JoinTerminalsCommand(strip, {other_}));
		QVERIFY(!other_->isJoinedDrawing());
		QVERIFY(head_->joinedDrawings().isEmpty());
		stack_.undo();
		QVERIFY(other_->isJoinedDrawing());
		QCOMPARE(other_->blockHead(), head_);
	}

		//Two terminals of a strip with the same label are proposed as one
		//block; nothing joins until asked
	void sameLabelsAreProposedNotJoined()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(strip->sameLabelJoins().isEmpty());

		DiagramContext info_ = other_->element()->elementInformations();
		info_.addValue(QStringLiteral("label"), head_->label());
		info_.addValue(QStringLiteral("formula"), head_->label());
		other_->element()->setElementInformations(info_);
		QCOMPARE(other_->label(), head_->label());
		QVERIFY(!head_->label().isEmpty());

			//Two stages of one multi-level terminal share their label:
			//they are levels, never joined
		other_->setStage(1);
		QVERIFY(strip->sameLabelJoins().isEmpty());
		other_->setStage(-1);

		const auto joins_ = strip->sameLabelJoins();
		QCOMPARE(joins_.size(), 1);
		QCOMPARE(joins_.first().first, head_);
		QCOMPARE(joins_.first().second, QVector<QSharedPointer<RealTerminal>>({other_}));
		QVERIFY(!other_->isJoinedDrawing());

		QUndoStack stack_;
		QCOMPARE(JoinTerminalsCommand::pushSameLabelJoins(strip, &stack_), 1);
		QVERIFY(other_->isJoinedDrawing());
		QVERIFY(strip->sameLabelJoins().isEmpty());
		stack_.undo();
		QVERIFY(!other_->isJoinedDrawing());
	}

		//Assigning free terminals joins the ones with the same label only
		//when the project says so
	void theImportJoinsOnlyWithTheSetting_data()
	{
		QTest::addColumn<bool>("setting");
		QTest::newRow("off") << false;
		QTest::newRow("on") << true;
	}
	void theImportJoinsOnlyWithTheSetting()
	{
		QFETCH(bool, setting);
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		DiagramContext info_ = other_->element()->elementInformations();
		info_.addValue(QStringLiteral("label"), head_->label());
		info_.addValue(QStringLiteral("formula"), head_->label());
		other_->element()->setElementInformations(info_);
		QVERIFY(strip->removeTerminal(head_));
		QVERIFY(strip->removeTerminal(other_));
		QVERIFY(!other_->parentStrip());

		m_project->setTerminalsJoinByLabel(setting);
		const auto result_ = TerminalStripAutoImport::importFreeTerminals(m_project);
		QVERIFY(result_.terminals >= 2);
		QVERIFY(head_->parentStrip());
		QCOMPARE(other_->parentStrip(), head_->parentStrip());
		QCOMPARE(other_->isJoinedDrawing() || head_->isJoinedDrawing(), setting);

			//One undo step takes the import back, joins included
		m_project->undoStack()->undo();
		QVERIFY(!other_->parentStrip());
		QVERIFY(!other_->isJoinedDrawing());
	}

		//With the setting, every way of putting a terminal in a strip
		//joins it (they all go through AddTerminalToStripCommand or
		//MoveTerminalCommand), and the undo takes the join back with it
	void addingATerminalJoinsWithTheSetting_data() { theImportJoinsOnlyWithTheSetting_data(); }
	void addingATerminalJoinsWithTheSetting()
	{
		QFETCH(bool, setting);
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		DiagramContext info_ = other_->element()->elementInformations();
		info_.addValue(QStringLiteral("label"), head_->label());
		info_.addValue(QStringLiteral("formula"), head_->label());
		other_->element()->setElementInformations(info_);
		QVERIFY(strip->removeTerminal(other_));
		m_project->setTerminalsJoinByLabel(setting);

		QUndoStack stack_;
		stack_.push(new AddTerminalToStripCommand(other_, strip));
		QCOMPARE(other_->parentStrip(), strip);
		QCOMPARE(other_->isJoinedDrawing(), setting);
		if (setting) {
			QCOMPARE(other_->blockHead(), head_);
		}
		stack_.undo();
		QVERIFY(!other_->parentStrip());
		QVERIFY(head_->joinedDrawings().isEmpty());
		stack_.redo();
		QCOMPARE(other_->isJoinedDrawing(), setting);

			//Moved in from another strip
		stack_.undo();
		auto *second_ = new TerminalStrip(QString(), QString(), QStringLiteral("X2"), m_project);
		m_project->addTerminalStrip(second_);
		QVERIFY(second_->addTerminal(other_));
		const auto block_ = other_->physicalTerminal();
		stack_.push(new MoveTerminalCommand(block_, second_, strip));
		QCOMPARE(other_->parentStrip(), strip);
		QCOMPARE(other_->isJoinedDrawing(), setting);
		stack_.undo();
		QCOMPARE(other_->parentStrip(), second_);
		QVERIFY(!other_->isJoinedDrawing());
		QVERIFY(head_->joinedDrawings().isEmpty());
	}

		//The project setting is off by default, saved only when on
	void theProjectSettingRoundTrips()
	{
		QVERIFY(!m_project->terminalsJoinByLabel());
		const QString path_ = m_dir.filePath(QStringLiteral("setting.qet"));
		m_project->setFilePath(path_);
		QVERIFY(m_project->write().isOk());
		{
			QFile file_(path_);
			QVERIFY(file_.open(QIODevice::ReadOnly));
			QVERIFY(!file_.readAll().contains("terminal_join"));
		}
		m_project->setTerminalsJoinByLabel(true);
		QVERIFY(m_project->write().isOk());
		QETProject again_(path_);
		QCOMPARE(again_.state(), QETProject::Ok);
		QVERIFY(again_.terminalsJoinByLabel());
	}

		//The manager: select two terminals, Join as one terminal block;
		//select the block, Unjoin the terminal block
	void theManagerJoinsAndUnjoins()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		const auto first_ = strip->physicalTerminal(0)->realTerminal(0);
		const auto second_ = strip->physicalTerminal(1)->realTerminal(0);

		TerminalStripEditor editor_(m_project);
		editor_.setCurrentStrip(strip);
		auto *table_ = editor_.findChild<QTableView *>(QStringLiteral("m_table_widget"));
		QVERIFY(table_);
		QPushButton *join_ = nullptr, *unjoin_ = nullptr, *labels_ = nullptr;
		for (auto *button_ : editor_.findChildren<QPushButton *>()) {
			if (button_->text() == QStringLiteral("Join as one terminal block")) join_ = button_;
			if (button_->text() == QStringLiteral("Unjoin the terminal block")) unjoin_ = button_;
			if (button_->text() == QStringLiteral("Join terminals with the same label...")) labels_ = button_;
		}
		QVERIFY(join_ && unjoin_ && labels_);
		QVERIFY(!join_->isEnabled());
			//The whole-strip button needs no selection
		QVERIFY(labels_->isEnabled());

		auto *selection_ = table_->selectionModel();
		selection_->select(table_->model()->index(0, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
		selection_->select(table_->model()->index(1, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
		QVERIFY(join_->isEnabled());
		QVERIFY(!unjoin_->isEnabled());
		join_->click();
		QVERIFY(second_->isJoinedDrawing());
		QCOMPARE(second_->blockHead(), first_);
		QCOMPARE(table_->model()->rowCount(), 1);

		selection_->select(table_->model()->index(0, 0), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
		QVERIFY(unjoin_->isEnabled());
		unjoin_->click();
		QVERIFY(!second_->isJoinedDrawing());
		QCOMPARE(table_->model()->rowCount(), 2);

		m_project->undoStack()->undo();
		QVERIFY(second_->isJoinedDrawing());

		selection_->clearSelection();
		QVERIFY(!unjoin_->isEnabled());
		QVERIFY(labels_->isEnabled());
	}

		//A deleted symbol: a level with a further drawing is drawn by it
		//from then on
	void aLevelOutlivesItsFirstDrawing()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(strip->joinTerminals(head_, {other_}));
		const auto block_ = head_->physicalTerminal();

			//What deleting the symbol of the level's own terminal does
		QVERIFY(strip->removeDeletedTerminal(head_));
		QVERIFY(!head_->physicalTerminal());
		QCOMPARE(other_->physicalTerminal(), block_);
		QVERIFY(!other_->isJoinedDrawing());
		QCOMPARE(block_->realTerminals(), QVector<QSharedPointer<RealTerminal>>({other_}));
		QVERIFY(strip->physicalTerminal().contains(block_));
	}

		//Deleting a joined symbol from its folio takes it out of the
		//level only, and the undo joins it again
	void deletingAJoinedSymbolIsUndone()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(strip->joinTerminals(head_, {other_}));
		const int blocks_ = strip->physicalTerminalCount();

		Element *element_ = other_->element();
		auto *terminal_ = qobject_cast<TerminalElement *>(element_);
		QVERIFY(terminal_);
		DiagramContent content_;
		content_.m_elements << element_;
		content_.m_terminal_elements << terminal_;
		QVERIFY(!DeleteQGraphicsItemCommand::hasNonDeletableTerminal(content_));
		QUndoStack stack_;
		stack_.push(new DeleteQGraphicsItemCommand(element_->diagram(), content_));

		QVERIFY(!other_->physicalTerminal());
		QVERIFY(head_->joinedDrawings().isEmpty());
		QCOMPARE(strip->physicalTerminalCount(), blocks_);
		QVERIFY(strip->realTerminals().contains(head_));

		stack_.undo();
		QVERIFY(other_->isJoinedDrawing());
		QCOMPARE(other_->blockHead(), head_);
		QCOMPARE(strip->physicalTerminalCount(), blocks_);
	}

		//Deleting the first symbol of a bridged level: the level stays,
		//drawn by its next drawing, and so does its place in the bridge
	void aBridgedLevelKeepsItsBridge()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(strip->joinTerminals(head_, {other_}));
		const auto spare_ = RealTerminal::createSpare(ElementData());
		QVERIFY(strip->addTerminal(spare_));
		QVERIFY(strip->setBridge({head_, spare_}));
		const auto bridge_ = head_->bridge();
		QVERIFY(bridge_);

		Element *element_ = head_->element();
		auto *terminal_ = qobject_cast<TerminalElement *>(element_);
		QVERIFY(terminal_);
		DiagramContent content_;
		content_.m_elements << element_;
		content_.m_terminal_elements << terminal_;
		QVERIFY(!DeleteQGraphicsItemCommand::hasNonDeletableTerminal(content_));
		QUndoStack stack_;
		stack_.push(new DeleteQGraphicsItemCommand(element_->diagram(), content_));

		QVERIFY(!other_->isJoinedDrawing());
		QCOMPARE(other_->bridge(), bridge_);
		QCOMPARE(bridge_->realTerminals(), QVector<QSharedPointer<RealTerminal>>({other_, spare_}));
		QVERIFY(strip->hasBridges());

		stack_.undo();
		QVERIFY(other_->isJoinedDrawing());
		QCOMPARE(other_->blockHead(), head_);
		QCOMPARE(bridge_->realTerminals(), QVector<QSharedPointer<RealTerminal>>({head_, spare_}));
	}

		//Deleting the first symbol of a level in two bridges: the next
		//drawing takes its place in both
	void aDeletedHeadIsReplacedInEveryBridge()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(strip->joinTerminals(head_, {other_}));
		const auto first_spare_ = RealTerminal::createSpare(ElementData());
		const auto second_spare_ = RealTerminal::createSpare(ElementData());
		QVERIFY(strip->addTerminal(first_spare_));
		QVERIFY(strip->addTerminal(second_spare_));
		QVERIFY(strip->setBridge({head_, first_spare_}));
		const int track_ = strip->availableBridgeTracks({head_, second_spare_}).value(0);
		QVERIFY(track_ > 0);
		QUndoStack bridge_stack_;
		bridge_stack_.push(new CreateStripBridgeCommand(strip, {head_, second_spare_}, track_, Qt::green));
		const auto bridges_ = strip->bridgesOf(head_);
		QCOMPARE(bridges_.size(), 2);

		DiagramContent content_;
		content_.m_elements << head_->element();
		content_.m_terminal_elements << qobject_cast<TerminalElement *>(head_->element());
		QUndoStack stack_;
		stack_.push(new DeleteQGraphicsItemCommand(head_->element()->diagram(), content_));
		for (const auto &bridge_ : bridges_) {
			QVERIFY(bridge_->realTerminals().contains(other_));
			QVERIFY(!bridge_->realTerminals().contains(head_));
		}
		stack_.undo();
		for (const auto &bridge_ : bridges_) {
			QVERIFY(bridge_->realTerminals().contains(head_));
			QVERIFY(!bridge_->realTerminals().contains(other_));
		}
	}

		//Deleting a bridged level together with all its drawings: the
		//bridge loses the level, and a bridge left with one terminal goes
	void deletingALevelWithAllItsDrawingsLeavesTheBridge()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(strip->joinTerminals(head_, {other_}));
		const auto spare_ = RealTerminal::createSpare(ElementData());
		QVERIFY(strip->addTerminal(spare_));
		QVERIFY(strip->setBridge({head_, spare_}));

		DiagramContent content_;
		for (const auto &real_ : {head_, other_}) {
			content_.m_elements << real_->element();
			content_.m_terminal_elements << qobject_cast<TerminalElement *>(real_->element());
		}
			//Nothing draws the level any more: it is held back as before
		QVERIFY(DeleteQGraphicsItemCommand::hasNonDeletableTerminal(content_));
		QUndoStack stack_;
		stack_.push(new DeleteQGraphicsItemCommand(head_->element()->diagram(), content_));
		QVERIFY(strip->bridgesOf(spare_).isEmpty());
		QVERIFY(!strip->realTerminals().contains(head_));
		QVERIFY(!strip->realTerminals().contains(other_));
		for (const auto &block_ : strip->physicalTerminal()) {
			QVERIFY(!block_->isJoinedDrawing(other_));
		}
		stack_.undo();
		QCOMPARE(head_->bridge(), spare_->bridge());
		QVERIFY(head_->bridge());
		QCOMPARE(other_->blockHead(), head_);
	}

		//A block moved to another strip: its joined symbols show the new
		//strip in their texts, and follow its renaming
	void aMovedBlockTakesItsDrawingsAlong()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(strip->joinTerminals(head_, {other_}));
		auto *text_ = new DynamicElementTextItem(other_->element());
		text_->setInfoName(QETInformation::ELMT_TERMINAL_STRIP);
		text_->setTextFrom(DynamicElementTextItem::ElementInfo);
		other_->element()->addDynamicTextItem(text_);

		auto *second_ = new TerminalStrip(QString(), QString(), QStringLiteral("X2"), m_project);
		m_project->addTerminalStrip(second_);
		QUndoStack stack_;
		stack_.push(new MoveTerminalCommand(head_->physicalTerminal(), strip, second_));
		QCOMPARE(other_->parentStrip(), second_);
		QCOMPARE(text_->toPlainText(), QStringLiteral("X2"));
		second_->setName(QStringLiteral("X3"));
		QCOMPARE(text_->toPlainText(), QStringLiteral("X3"));
	}

		//A text of a joined symbol can show where the other symbols of
		//its terminal block are, and follows them when they move, when
		//folios are added or reordered, and when one leaves the block
	void aTextShowsTheOtherDrawings()
	{
		const QString key_ = QETInformation::ELMT_TERMINAL_STRIP_DRAWINGS;
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		const auto add_ = [&key_](const QSharedPointer<RealTerminal> &real, bool composite) {
			auto *text_ = new DynamicElementTextItem(real->element());
			if (composite) {
				text_->setTextFrom(DynamicElementTextItem::CompositeText);
				text_->setCompositeText(QStringLiteral("> %{") + key_ + QLatin1Char('}'));
			} else {
				text_->setInfoName(key_);
				text_->setTextFrom(DynamicElementTextItem::ElementInfo);
			}
			real->element()->addDynamicTextItem(text_);
			return text_;
		};
		auto *of_head_ = add_(head_, false);
		auto *of_other_ = add_(other_, true);
			//Drawn once: nothing to show
		QCOMPARE(of_head_->toPlainText(), QString());
		QCOMPARE(of_other_->toPlainText(), QStringLiteral("> "));

		QUndoStack stack_;
		stack_.push(new JoinTerminalsCommand(strip, head_, {other_}));
		QVERIFY(!other_->Xref().isEmpty());
		QCOMPARE(of_head_->toPlainText(), other_->Xref());
		QCOMPARE(of_other_->toPlainText(), QStringLiteral("> ") + head_->Xref());

			//One of them moves
		const QString before_ = other_->Xref();
		const QPointF pos_ = other_->element()->pos();
		other_->element()->setPos(pos_ + QPointF(200, 200));
		QVERIFY(other_->Xref() != before_);
		QCOMPARE(of_head_->toPlainText(), other_->Xref());
		other_->element()->setPos(pos_);
		QCOMPARE(of_head_->toPlainText(), before_);

			//A folio goes before theirs, and is moved to the end
		m_project->addNewDiagram(0);
		QVERIFY(other_->Xref() != before_);
		QCOMPARE(of_head_->toPlainText(), other_->Xref());
		QCOMPARE(of_other_->toPlainText(), QStringLiteral("> ") + head_->Xref());
		const QString moved_ = other_->Xref();
		m_project->diagramOrderChanged(0, int(m_project->diagrams().size()) - 1);
		QVERIFY(other_->Xref() != moved_);
		QCOMPARE(of_head_->toPlainText(), other_->Xref());

			//Their folio has no number: its place in the project
		Diagram *folio_ = other_->element()->diagram();
		const TitleBlockProperties properties_ =
				folio_->border_and_titleblock.exportTitleBlock();
		TitleBlockProperties no_number_ = properties_;
		no_number_.folio.clear();
		folio_->border_and_titleblock.importTitleBlock(no_number_);
		QVERIFY(other_->Xref().startsWith(QLatin1Char('-')));
		QCOMPARE(of_head_->toPlainText(),
				 QString::number(folio_->folioIndex() + 1) + other_->Xref());
		folio_->border_and_titleblock.importTitleBlock(properties_);
		QCOMPARE(of_head_->toPlainText(), other_->Xref());

			//No longer joined, and back
		stack_.undo();
		QCOMPARE(of_head_->toPlainText(), QString());
		QCOMPARE(of_other_->toPlainText(), QStringLiteral("> "));
		stack_.redo();
		QCOMPARE(of_head_->toPlainText(), other_->Xref());

			//A deleted symbol is no longer named
		DiagramContent content_;
		content_.m_elements << other_->element();
		content_.m_terminal_elements << qobject_cast<TerminalElement *>(other_->element());
		stack_.push(new DeleteQGraphicsItemCommand(other_->element()->diagram(), content_));
		QCOMPARE(of_head_->toPlainText(), QString());
		stack_.undo();
		QCOMPARE(of_head_->toPlainText(), other_->Xref());
		QCOMPARE(of_other_->toPlainText(), QStringLiteral("> ") + head_->Xref());

			//Nothing of it is stored in the symbols
		QVERIFY(!head_->element()->elementInformations().contains(key_));
		QVERIFY(!other_->element()->elementInformations().contains(key_));
	}

		//The wires of a joined block know where the symbol each is drawn on
		//is; those of a terminal drawn once say nothing
	void theWiresOfAJoinedBlockHaveAPlace()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(!other_->clampedWires().isEmpty());
		for (const auto &wire_ : other_->clampedWires()) {
			QCOMPARE(wire_.place, QString());
		}
		QVERIFY(strip->joinTerminals(head_, {other_}));
		const auto wires_ = head_->clampedWires();
		QVERIFY(!wires_.isEmpty());
		for (const auto &wire_ : wires_) {
			QCOMPARE(wire_.place, other_->Xref());
		}
		QVERIFY(strip->unjoinTerminals({other_}));
		for (const auto &wire_ : other_->clampedWires()) {
			QCOMPARE(wire_.place, QString());
		}
	}

		//The place follows the number the folio ends up with, and how the
		//settings write it; a number may start with a dash
	void aTextFollowsNumbersAndSettings()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(strip->joinTerminals(head_, {other_}));
		auto *text_ = new DynamicElementTextItem(head_->element());
		text_->setInfoName(QETInformation::ELMT_TERMINAL_STRIP_DRAWINGS);
		text_->setTextFrom(DynamicElementTextItem::ElementInfo);
		head_->element()->addDynamicTextItem(text_);
		Diagram *folio_ = other_->element()->diagram();
		BorderTitleBlock &border_ = folio_->border_and_titleblock;

			//As the folio numbering of the project does it
		border_.setFolio(QStringLiteral("%autonum"));
		border_.setFolioData(folio_->folioIndex() + 1,
							 int(m_project->diagrams().size()),
							 QStringLiteral("A10"));
		QVERIFY(other_->Xref().startsWith(QStringLiteral("A10-")));
		QCOMPARE(text_->toPlainText(), other_->Xref());

		TitleBlockProperties dashed_ = border_.exportTitleBlock();
		dashed_.folio = QStringLiteral("-A1");
		border_.importTitleBlock(dashed_);
		QVERIFY(other_->Xref().startsWith(QStringLiteral("-A1-")));
		QCOMPARE(text_->toPlainText(), other_->Xref());

		QETApp::registerProject(m_project);
		const auto put_back_ = qScopeGuard([this]() {
			QETApp::unregisterProject(m_project);
			QSettings().remove(QStringLiteral("genericpanel/folio"));
		});
		GeneralConfigurationPage page_;
		auto *box_ = page_.findChild<QCheckBox *>(QStringLiteral("m_use_folio_label"));
		QVERIFY(box_ && box_->isChecked());
		box_->setChecked(false);
		page_.applyConf();
		QVERIFY(!other_->Xref().startsWith(QStringLiteral("-A1-")));
		QCOMPARE(text_->toPlainText(), other_->Xref());
	}

		//The plan of the strip is drawn again when a joined symbol moves,
		//with the wires and their places shown only
	void thePlanFollowsAMovedSymbol()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(strip->joinTerminals(head_, {other_}));
		const auto put_back_ = qScopeGuard([]() {
			QetSettings::setStripWiresShown(false);
			QetSettings::setStripWirePlacesShown(false);
		});
		QGraphicsScene scene_;
		scene_.addItem(new TerminalStripItem(strip));
		QCoreApplication::processEvents();
		QSignalSpy redrawn_(&scene_, &QGraphicsScene::changed);
		Element *element_ = other_->element();
		element_->setPos(element_->pos() + QPointF(200, 200));
		QCoreApplication::processEvents();
		QCOMPARE(int(redrawn_.size()), 0);

		QetSettings::setStripWiresShown(true);
		QetSettings::setStripWirePlacesShown(true);
		element_->setPos(element_->pos() - QPointF(200, 200));
		QTRY_VERIFY(!redrawn_.isEmpty());
	}

		//The folio of a joined symbol is taken out of the project and put
		//back, as the undo of its deletion does
	void aTextForgetsARemovedFolio()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		Diagram *folio_ = m_project->addNewDiagram();
		Element *element_ = other_->element();
		QList<Conductor *> wires_ = element_->conductors();
		for (Conductor *wire_ : std::as_const(wires_)) {
			element_->diagram()->removeItem(wire_);
			delete wire_;
		}
		element_->diagram()->removeItem(element_);
		folio_->addItem(element_);
		QVERIFY(strip->joinTerminals(head_, {other_}));
		auto *text_ = new DynamicElementTextItem(head_->element());
		text_->setInfoName(QETInformation::ELMT_TERMINAL_STRIP_DRAWINGS);
		text_->setTextFrom(DynamicElementTextItem::ElementInfo);
		head_->element()->addDynamicTextItem(text_);
			//A new folio has no number yet: named by its place
		const QString place_ = QString::number(folio_->folioIndex() + 1)
				+ other_->Xref();
		QCOMPARE(text_->toPlainText(), place_);

		QUndoStack stack_;
		stack_.push(new RemoveDiagramCommand(m_project, folio_));
		QCOMPARE(text_->toPlainText(), QString());
			//Nor do the wires of the plan name it
		QCOMPARE(other_->drawingPlace(), QString());
			//It is drawn once in the project now, so a wire of the symbol
			//left there has no place either: nothing to follow when it moves
		Terminal *from_ = head_->element()->terminals().first();
		Terminal *to_ = nullptr;
		for (Element *e : head_->element()->diagram()->elements()) {
			if (!qobject_cast<TerminalElement *>(e) && !e->terminals().isEmpty()) {
				to_ = e->terminals().first();
			}
		}
		QVERIFY(to_);
		head_->element()->diagram()->addItem(new Conductor(from_, to_));
		QVERIFY(!head_->clampedWires().isEmpty());
		for (const auto &wire_ : head_->clampedWires()) {
			QCOMPARE(wire_.place, QString());
		}
		stack_.undo();
		QCOMPARE(text_->toPlainText(), place_);
		QCOMPARE(head_->clampedWires().first().place, head_->drawingPlace());
		QVERIFY(!head_->drawingPlace().isEmpty());
	}

		//A symbol whose deletion takes no level away is not held back as
		//a level of a multi-level terminal: a joined drawing, or a level
		//that a joined drawing goes on drawing
	void aSymbolDrawnElsewhereCanBeDeleted()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(strip->joinTerminals(head_, {other_}));
		QVERIFY(strip->addTerminal(RealTerminal::createSpare(ElementData())));
		const auto receiver_ = strip->physicalTerminal(strip->physicalTerminalCount() - 1);
		QUndoStack stack_;
		stack_.push(new GroupTerminalsCommand(strip, receiver_, {head_}));
		QCOMPARE(receiver_->levelCount(), 2);

		for (const auto &real_ : {other_, head_})
		{
			DiagramContent content_;
			content_.m_elements << real_->element();
			content_.m_terminal_elements << qobject_cast<TerminalElement *>(real_->element());
			QVERIFY(!DeleteQGraphicsItemCommand::hasNonDeletableTerminal(content_));
			QVERIFY(!DeleteQGraphicsItemCommand::hasMultiLevelTerminal(content_));
		}

			//Without the drawing, the level is held back as before
		stack_.push(new JoinTerminalsCommand(strip, {other_}));
		DiagramContent content_;
		content_.m_elements << head_->element();
		content_.m_terminal_elements << qobject_cast<TerminalElement *>(head_->element());
		QVERIFY(DeleteQGraphicsItemCommand::hasMultiLevelTerminal(content_));
	}

		//The terminal list has a row per symbol: a joined symbol's wire
		//is on its own row, not on the first symbol's too
	void theTerminalListShowsEachWireOnce()
	{
		const auto wires_ = [this]() {
			int count_ = 0;
			for (const auto &row_ : TerminalList::rows(m_project)) {
				count_ += row_.value(QStringLiteral("wire_target")).isEmpty() ? 0 : 1;
			}
			return count_;
		};
		const int before_ = wires_();
		QVERIFY(before_ > 0);

		const auto head_ = head();
		const auto other_ = other();
		head_->parentStrip()->unBridge({head_, other_});
		QVERIFY(head_->parentStrip()->joinTerminals(head_, {other_}));
		QCOMPARE(head_->clampedWires().size(), 1);
		QCOMPARE(wires_(), before_);
	}

		//A bridge drawn over a joined symbol is on the level's own
		//terminal in the strip, and takes its track there
	void aBridgeOnAJoinedSymbolIsOnItsLevel()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(strip->joinTerminals(head_, {other_}));
		const auto tracks_ = strip->availableBridgeTracks({head_});
		QVERIFY(tracks_.contains(1));

		BridgeTerminal landing_;
		landing_.element = other_->element()->uuid();
		landing_.terminal = other_->element()->terminals().first()->stableUuid().toString();
		Bridge *drawn_ = m_project->newBridge();
		drawn_->setColumn(1);
		drawn_->addTerminal(landing_);

		const auto bridges_ = BridgeManager::bridgesForStrip(m_project, strip);
		QCOMPARE(bridges_.size(), 1);
		QCOMPARE(bridges_.first().real_terminals, QVector<QSharedPointer<RealTerminal>>({head_}));
		QVERIFY(!strip->availableBridgeTracks({head_}).contains(1));

		m_project->removeBridge(drawn_);
		delete drawn_;
	}

		//Cable cores wired to a joined symbol are the level's: the strip
		//and its plan show them, the terminal list once, on that symbol
	void cableCoresOfAJoinedSymbolAreTheLevels()
	{
		const auto cabled_ = head();
		const auto plain_ = other();
		TerminalStrip *strip = cabled_->parentStrip();
		strip->unBridge({cabled_, plain_});

			//One wire of the first symbol made the core of a project cable
		Conductor *wire_ = nullptr;
		for (auto *pin_ : cabled_->element()->terminals()) {
			if (!pin_->conductors().isEmpty()) {
				wire_ = pin_->conductors().first();
				break;
			}
		}
		QVERIFY(wire_);
		auto *cable_ = m_project->newCable();
		cable_->setDesignation(QStringLiteral("W100"));
		cable_->setCoreCount(1);
		CableCore core_;
		core_.core = 0;
		core_.conductor = wire_->uuid();
		cable_->setCore(core_);
		auto properties_ = wire_->properties();
		properties_.m_cable_uuid = cable_->uuid();
		properties_.m_cable_slot = 0;
		wire_->setProperties(properties_);
		QVERIFY(!cabled_->cableConnections().isEmpty());
		QVERIFY(plain_->ownCableConnections().isEmpty());
		const auto cable_rows_ = [this]() {
			int count_ = 0;
			for (const auto &row_ : TerminalList::rows(m_project)) {
				count_ += row_.value(QStringLiteral("cable")).isEmpty() ? 0 : 1;
			}
			return count_;
		};
		const int rows_before_ = cable_rows_();

		QVERIFY(strip->joinTerminals(plain_, {cabled_}));
		QCOMPARE(plain_->cable(), cabled_->cable());
		QCOMPARE(plain_->cableWire(), cabled_->cableWire());
		QCOMPARE(plain_->cableConnections().size(), cabled_->cableConnections().size());
		QVERIFY(plain_->cableIsAutomatic());
		QVERIFY(plain_->ownCableConnections().isEmpty());
		QCOMPARE(cable_rows_(), rows_before_);
	}

		//One terminal drawn twice is no duplicate label, though one of
		//its symbols has no wire (two wired ones: tst_bridgepotential)
	void aJoinedSymbolIsNoDuplicateLabel()
	{
		TerminalStrip *strip = head()->parentStrip();
		strip->unBridge({head(), other()});
		sameLabel();
		for (Conductor *wire : other()->element()->conductors()) {
			wire->diagram()->removeItem(wire);
			delete wire;
		}
		QCOMPARE(duplicatesOfThePair(), 1);
		QVERIFY(strip->joinTerminals(head(), {other()}));
		QCOMPARE(duplicatesOfThePair(), 0);
	}

		//...and gets one marker in the label list
	void aJoinedTerminalIsOneMarker()
	{
		TerminalStrip *strip = head()->parentStrip();
		strip->unBridge({head(), other()});
		sameLabel();
		const auto count_ = [this]() {
			m_project->dataBase()->updateDB();
			return LabelListExport::labels(m_project, LabelListExport::Terminals, false)
					.count(head()->label());
		};
		const auto before_ = count_();
		QVERIFY(before_ >= 2);
		QVERIFY(strip->joinTerminals(head(), {other()}));
		QCOMPARE(count_(), before_ - 1);
	}

		//Stage 7: the block is one line of the parts list, that of its own
		//symbol, however many symbols draw it
	void aJoinedBlockIsOnePart()
	{
		TerminalStrip *strip = head()->parentStrip();
		strip->unBridge({head(), other()});
		sameLabel();
		const auto set_ = [](const QSharedPointer<RealTerminal> &real,
							 const QString &key, const QString &value) {
			DiagramContext info_ = real->element()->elementInformations();
			info_.addValue(key, value);
			real->element()->setElementInformations(info_);
		};
			//The part numbers of the lines with the label of the block
		const auto lines_ = [this]() {
			m_project->dataBase()->updateDB();
			QSqlQuery query_ = m_project->dataBase()->newQuery();
			query_.prepare(QStringLiteral(
				"SELECT COALESCE(manufacturer_reference, '') "
				"FROM element_nomenclature_view "
				"WHERE label = :label AND element_type = 'terminal' "
				"ORDER BY 1"));
			query_.bindValue(QStringLiteral(":label"), head()->label());
			QStringList parts_;
			if (!query_.exec()) return QStringList{QStringLiteral("query error")};
			while (query_.next()) parts_ << query_.value(0).toString();
			return parts_;
		};
		const QString part_ = QStringLiteral("manufacturer_reference");
		const QString exclude_ = QStringLiteral("exclude_from_bom");
		set_(head(), QStringLiteral("designation"), QString());
		set_(head(), part_, QString());
		set_(other(), part_, QStringLiteral("TB-2"));
		QCOMPARE(lines_(), QStringList({QString(), QStringLiteral("TB-2")}));

			//Only the joined symbol has the part: it is not lost
		QVERIFY(strip->joinTerminals(head(), {other()}));
		QCOMPARE(lines_(), QStringList({QStringLiteral("TB-2")}));
			//Both have one: the block's own symbol gives it
		set_(head(), part_, QStringLiteral("TB-1"));
		QCOMPARE(lines_(), QStringList({QStringLiteral("TB-1")}));
			//Left out by hand, it does not take the block with it
		set_(head(), exclude_, QStringLiteral("true"));
		QCOMPARE(lines_(), QStringList({QStringLiteral("TB-2")}));
		set_(other(), exclude_, QStringLiteral("true"));
		QCOMPARE(lines_(), QStringList());
		set_(head(), exclude_, QString());
		set_(other(), exclude_, QString());

		QVERIFY(strip->unjoinTerminals({other()}));
		QCOMPARE(lines_(), QStringList({QStringLiteral("TB-1"), QStringLiteral("TB-2")}));
	}

		//...and automatic numbering gives its symbols one number
	void aJoinedBlockIsNumberedOnce()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		const auto labelOf_ = [](const QSharedPointer<RealTerminal> &real) {
			return real->element()->elementInformations()
					.value(QStringLiteral("label")).toString();
		};
		const auto setLabel_ = [](const QSharedPointer<RealTerminal> &real,
								  const QString &label) {
			DiagramContext info_ = real->element()->elementInformations();
			info_.remove(QStringLiteral("formula"));
			info_.addValue(QStringLiteral("label"), label);
			real->element()->setElementInformations(info_);
		};
		setLabel_(head_, QStringLiteral("XJ:7"));
		setLabel_(other_, QStringLiteral("XJ:7"));

			//Two terminals: two numbers
		{
			TerminalNumberingDialog dialog_(nullptr, m_project);
			QScopedPointer<QUndoCommand> command_(dialog_.getUndoCommand(m_project));
			QVERIFY(command_);
			command_->redo();
			QCOMPARE(QSet<QString>({labelOf_(head_), labelOf_(other_)}),
					 QSet<QString>({QStringLiteral("XJ:1"), QStringLiteral("XJ:2")}));
			command_->undo();
			QCOMPARE(labelOf_(other_), QStringLiteral("XJ:7"));
		}

			//One terminal drawn twice: one number, in one undo step
		QVERIFY(strip->joinTerminals(head_, {other_}));
		TerminalNumberingDialog dialog_(nullptr, m_project);
		QScopedPointer<QUndoCommand> command_(dialog_.getUndoCommand(m_project));
		QVERIFY(command_);
		command_->redo();
		QCOMPARE(labelOf_(head_), QStringLiteral("XJ:1"));
		QCOMPARE(labelOf_(other_), QStringLiteral("XJ:1"));
		command_->undo();
		QCOMPARE(labelOf_(head_), QStringLiteral("XJ:7"));
		QCOMPARE(labelOf_(other_), QStringLiteral("XJ:7"));
	}

		//A parts table on a folio reads the database when it is told to:
		//by then the block is joined, or its symbols are apart again
	void theLastSignalSeesTheJoinedBlock()
	{
		TerminalStrip *strip = head()->parentStrip();
		strip->unBridge({head(), other()});
		sameLabel();
		int lines_ = -1;
		const auto count_ = [this, &lines_]() {
			QSqlQuery query_ = m_project->dataBase()->newQuery();
			query_.prepare(QStringLiteral(
				"SELECT COUNT(*) FROM element_nomenclature_view "
				"WHERE label = :label AND element_type = 'terminal'"));
			query_.bindValue(QStringLiteral(":label"), head()->label());
			lines_ = query_.exec() && query_.next() ? query_.value(0).toInt() : -1;
		};
		m_project->dataBase()->updateDB();
		count_();
		QCOMPARE(lines_, 2);
		connect(m_project->dataBase(), &projectDataBase::dataBaseUpdated, this, count_);

		QVERIFY(strip->joinTerminals(head(), {other()}));
		QCOMPARE(lines_, 1);
		QVERIFY(strip->unjoinTerminals({other()}));
		QCOMPARE(lines_, 2);
		disconnect(m_project->dataBase(), nullptr, this, nullptr);
	}

		//That line is the block's: its own label and place, and the parts
		//any of its symbols names
	void theLineOfAJoinedBlock()
	{
		TerminalStrip *strip = head()->parentStrip();
		strip->unBridge({head(), other()});
		const auto set_ = [](const QSharedPointer<RealTerminal> &real,
							 const QHash<QString, QString> &values) {
			DiagramContext info_ = real->element()->elementInformations();
			info_.remove(QStringLiteral("formula"));
			for (auto it = values.cbegin() ; it != values.cend() ; ++it)
				info_.addValue(it.key(), it.value());
			real->element()->setElementInformations(info_);
		};
		set_(head(), {{"label", "XJ:7"}, {"designation", ""},
					  {"manufacturer_reference", "TB-1"}, {"comment", ""},
					  {"quantity_auxiliary1", ""}, {"supplier", " "}});
		set_(other(), {{"label", "XJ:9"}, {"designation", "4711"},
					   {"manufacturer_reference", ""}, {"supplier", "S"},
					   {"manufacturer_reference_auxiliary1", "END-1"},
					   {"quantity_auxiliary1", "2"}});
		const auto lines_ = [this]() {
			m_project->dataBase()->updateDB();
			QSqlQuery query_ = m_project->dataBase()->newQuery();
			QStringList lines;
			if (!query_.exec(QStringLiteral(
					"SELECT label, designation, manufacturer_reference, supplier, "
					"manufacturer_reference_auxiliary1, quantity_auxiliary1, position "
					"FROM element_nomenclature_view "
					"WHERE label LIKE 'XJ:%' ORDER BY label")))
				return QStringList{query_.lastError().text()};
			while (query_.next()) {
				QStringList line;
				for (int i = 0 ; i < 6 ; ++i) line << query_.value(i).toString().trimmed();
				lines << line.join(QLatin1Char('|'));
			}
			return lines;
		};
		const QStringList apart_{QStringLiteral("XJ:7||TB-1|||"),
								 QStringLiteral("XJ:9|4711||S|END-1|2")};
		QCOMPARE(lines_(), apart_);
		QVERIFY(strip->joinTerminals(head(), {other()}));
		QCOMPARE(lines_(), QStringList({QStringLiteral("XJ:7|4711|TB-1|S|END-1|2")}));

			//Another part on the other symbol: the block's own one, and
			//nothing of the other mixed into it. The same, typed another
			//way, is no other part
		set_(other(), {{"manufacturer_reference", "TB-2"}});
		QCOMPARE(lines_(), QStringList({QStringLiteral("XJ:7||TB-1||END-1|2")}));
		set_(other(), {{"manufacturer_reference", " tb-1"}});
		QCOMPARE(lines_(), QStringList({QStringLiteral("XJ:7|4711|TB-1|S|END-1|2")}));
		set_(head(), {{"manufacturer_reference_auxiliary1", "END-3"}});
		QCOMPARE(lines_(), QStringList({QStringLiteral("XJ:7|4711|TB-1|S|END-3|")}));
		set_(head(), {{"manufacturer_reference_auxiliary1", ""}});
		set_(other(), {{"manufacturer_reference", ""}});

			//Nothing of a symbol left out of the parts list by hand
		set_(other(), {{"exclude_from_bom", "true"}});
		QCOMPARE(lines_(), QStringList({QStringLiteral("XJ:7||TB-1|||")}));
		set_(other(), {{"exclude_from_bom", ""}});
		QVERIFY(strip->unjoinTerminals({other()}));
		QCOMPARE(lines_(), apart_);
	}

		//...whatever its symbols are: a formula, a lock, no label, or a
		//strip the dialog leaves out
	void theNumberOfAJoinedBlock_data()
	{
		QTest::addColumn<QStringList>("of_head");    //label, formula, lock
		QTest::addColumn<QStringList>("of_drawing");
		QTest::addColumn<QString>("unticked");
		QTest::addColumn<QStringList>("numbered");
		const auto row_ = [](const char *name, const QStringList &of_head,
							 const QStringList &of_drawing, const QString &unticked,
							 const QStringList &numbered) {
			QTest::newRow(name) << of_head << of_drawing << unticked << numbered;
		};
		row_("formula of the block", {"XJ:7", "XJ:7", ""}, {"XJ:5", "", ""}, "", {"XJ:7", "XJ:7"});
		row_("formula of the drawing", {"XJ:7", "", ""}, {"XJ:7", "XJ:7", ""}, "", {"XJ:1", "XJ:1"});
		row_("locked drawing", {"XJ:7", "", ""}, {"XJ:7", "", "true"}, "", {"XJ:7", "XJ:7"});
		row_("locked block", {"XJ:7", "", "true"}, {"XJ:7", "", ""}, "", {"XJ:7", "XJ:7"});
		row_("other label", {"XJ:7", "", ""}, {"XK:4", "", ""}, "", {"XJ:1", "XJ:1"});
		row_("strip left out", {"XJ:7", "", ""}, {"XK:4", "", ""}, "XK", {"XJ:1", "XK:4"});
		row_("block without a label", {"", "", ""}, {"XJ:4", "", ""}, "", {"XJ:1", "XJ:1"});
	}
	void theNumberOfAJoinedBlock()
	{
		QFETCH(QStringList, of_head);
		QFETCH(QStringList, of_drawing);
		QFETCH(QString, unticked);
		QFETCH(QStringList, numbered);
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		const auto set_ = [](const QSharedPointer<RealTerminal> &real, const QStringList &values) {
			DiagramContext info_ = real->element()->elementInformations();
			info_.remove(QStringLiteral("formula"));
			info_.addValue(QStringLiteral("label"), values.at(0));
			if (!values.at(1).isEmpty())
				info_.addValue(QStringLiteral("formula"), values.at(1));
			info_.addValue(QStringLiteral("auto_num_locked"), values.at(2));
			real->element()->setElementInformations(info_);
		};
		const auto labels_ = [&]() {
			return QStringList{head_->element()->actualLabel(), other_->element()->actualLabel()};
		};
		set_(head_, of_head);
		set_(other_, of_drawing);
		QVERIFY(strip->joinTerminals(head_, {other_}));
		const QStringList before_ = labels_();

		TerminalNumberingDialog dialog_(nullptr, m_project);
		for (QCheckBox *box : dialog_.findChildren<QCheckBox *>())
			if (!unticked.isEmpty() && box->text() == unticked) box->setChecked(false);
		QScopedPointer<QUndoCommand> command_(dialog_.getUndoCommand(m_project));
		if (command_) command_->redo();
		QCOMPARE(labels_(), numbered);
		if (command_) command_->undo();
		QCOMPARE(labels_(), before_);
	}

		//The part fields are text for a query, as the others: one written
		//by hand may leave the quotes out
	void thePartFieldsAreText()
	{
		DiagramContext info_ = head()->element()->elementInformations();
		info_.addValue(QStringLiteral("designation"), QStringLiteral("4711"));
		info_.addValue(QStringLiteral("quantity"), QStringLiteral("3"));
		head()->element()->setElementInformations(info_);
		m_project->dataBase()->updateDB();
		const auto rows_ = [this](const QString &where) {
			QSqlQuery query_ = m_project->dataBase()->newQuery();
			return query_.exec(QStringLiteral("SELECT COUNT(*) FROM element_nomenclature_view "
											  "WHERE ") + where) && query_.next()
					? query_.value(0).toInt() : -1;
		};
		QCOMPARE(rows_(QStringLiteral("designation = 4711")), 1);
		QCOMPARE(rows_(QStringLiteral("designation = 4711 AND quantity > 5")), 0);
	}

		//Three symbols, or a device type: whatever the order, the line
		//tells of one part, and all that is known of it
	void theOnePartOfAJoinedBlock()
	{
		TerminalStrip *strip = head()->parentStrip();
			//The strip has two terminals: one more of the same symbol
		int state_ = 0;
		auto *element_ = qobject_cast<TerminalElement *>(ElementFactory::Instance()->createElement(
				head()->element()->location(), nullptr, &state_));
		QVERIFY(element_);
		head()->element()->diagram()->addItem(element_);
		const auto third_ = element_->realTerminal();
		QVERIFY(strip->addTerminal(third_));
		strip->unBridge({head(), other()});
		const QStringList keys_{"designation", "manufacturer_reference", "device_type",
								"supplier"};
		const auto set_ = [&keys_](const QSharedPointer<RealTerminal> &real,
								   const QString &label, const QString &values) {
			DiagramContext info_ = real->element()->elementInformations();
			info_.remove(QStringLiteral("formula"));
			info_.addValue(QStringLiteral("label"), label);
			for (int i = 0 ; i < keys_.size() ; ++i)
				info_.addValue(keys_.at(i), values.split(QLatin1Char('|')).at(i));
			real->element()->setElementInformations(info_);
		};
		const auto line_ = [this, &keys_]() {
			m_project->dataBase()->updateDB();
			QSqlQuery query_ = m_project->dataBase()->newQuery();
			QStringList line;
			if (!query_.exec(QStringLiteral("SELECT %1 FROM element_nomenclature_view "
											"WHERE label LIKE 'XJ:%'")
							 .arg(keys_.join(QLatin1Char(',')))) || !query_.next())
				return query_.lastError().text();
			for (int i = 0 ; i < keys_.size() ; ++i) line << query_.value(i).toString();
			return query_.next() ? QStringLiteral("two lines") : line.join(QLatin1Char('|'));
		};
		set_(head(), QStringLiteral("XJ:1"), QStringLiteral("|TB-1||"));
		set_(other(), QStringLiteral("XJ:2"), QStringLiteral("99|TB-2||S2"));
		set_(third_, QStringLiteral("XJ:3"), QStringLiteral("4711|TB-1||S1"));
		QVERIFY(strip->joinTerminals(head(), {other(), third_}));
		QCOMPARE(line_(), QStringLiteral("4711|TB-1||S1"));
		set_(other(), QStringLiteral("XJ:2"), QStringLiteral("4711|TB-1||S1"));
		set_(third_, QStringLiteral("XJ:3"), QStringLiteral("99|TB-2||S2"));
		QCOMPARE(line_(), QStringLiteral("4711|TB-1||S1"));
			//Two which agree with the first and not with each other
		set_(other(), QStringLiteral("XJ:2"), QStringLiteral("4711|||"));
		set_(third_, QStringLiteral("XJ:3"), QStringLiteral("99|||S2"));
		QCOMPARE(line_(), QStringLiteral("4711|TB-1||"));
			//The device type names the part too
		set_(head(), QStringLiteral("XJ:1"), QStringLiteral("||TA|"));
		set_(other(), QStringLiteral("XJ:2"), QStringLiteral("|TB-2|TB|S2"));
		set_(third_, QStringLiteral("XJ:3"), QStringLiteral("|||S3"));
		QCOMPARE(line_(), QStringLiteral("||TA|S3"));
	}

		//A joined symbol is at the stage of its level, whatever its own
	void aJoinedSymbolIsAtTheStageOfItsLevel()
	{
		const auto other_ = other();
		TerminalStrip *strip = head()->parentStrip();
		strip->unBridge({head(), other_});
		head()->setStage(1);
		other_->setStage(0);
		QVERIFY(strip->joinTerminals(head(), {other_}));
		QCOMPARE(other_->stage(), 1);
		BridgeCrossing a_, b_;
		a_.element = head()->element();
		b_.element = other_->element();
		QVERIFY(BridgeManager::stageProblem({a_, b_}).isEmpty());
	}

		//A stage given to a free symbol is known before the symbols with
		//the same label are joined
	void aStageGivenToAFreeSymbolIsNotJoinedToAnotherStage()
	{
		const auto other_ = other();
		TerminalStrip *strip = head()->parentStrip();
		strip->unBridge({head(), other_});
		sameLabel();
		QVERIFY(strip->removeTerminal(other_));
		const int free_stage_ = other_->stage();
		ElementData data_ = other_->element()->elementData();
		data_.setTerminalForm(ElementData::TFormMultiLevel);
		other_->element()->setElementData(data_);
		strip->setName(TerminalStripAutoImport::stripNameForLabel(other_->label()));
		m_project->setTerminalsJoinByLabel(true);

		TerminalPropertiesWidget panel_(other_->element());
		auto *stage_ = panel_.findChild<QComboBox *>(QStringLiteral("m_stage_cb"));
		QVERIFY(stage_);
		stage_->setCurrentIndex(stage_->findData(1));
		QUndoCommand *command_ = panel_.associatedUndo();
		QVERIFY(command_);
		QUndoStack stack_;
		stack_.push(command_);
		QCOMPARE(other_->parentStrip(), strip);
		QVERIFY(!other_->isJoinedDrawing());
		QCOMPARE(other_->stage(), 1);
		stack_.undo();
		QVERIFY(!other_->parentStrip());
		QCOMPARE(other_->stage(), free_stage_);
	}

		//Two symbols for each of two stages, all with one label: the import
		//makes one terminal of two levels, each level drawn twice
	void theImportJoinsTheLevelsOfAMultiLevelTerminal()
	{
		QETProject project(QFINDTESTDATA("fixtures/bridge_tracks.qet"));
		TerminalStrip *strip = project.terminalStrip().value(0);
		QVERIFY(strip);
		auto reals_ = strip->realTerminals();
		QVERIFY(reals_.size() >= 4);
		strip->unBridge(reals_);
		for (const auto &real_ : std::as_const(reals_)) {
			QVERIFY(strip->removeTerminal(real_));
		}
		std::sort(reals_.begin(), reals_.end(), [](const auto &a, const auto &b) {
			return a->element()->scenePos().x() < b->element()->scenePos().x();
		});
		reals_.resize(4);
		for (int i = 0 ; i < 4 ; ++i) {
			Element *symbol_ = reals_.at(i)->element();
			ElementData data_ = symbol_->elementData();
			data_.setTerminalForm(ElementData::TFormMultiLevel);
			for (const QString &key : {QStringLiteral("label"),
									   QStringLiteral("formula")}) {
				data_.m_informations.addValue(key, QStringLiteral("Q9:1"));
			}
			symbol_->setElementData(data_);
			ChangeTerminalLevel(nullptr, reals_.at(i), i % 2).redo();
			QCOMPARE(reals_.at(i)->stage(), i % 2);
		}

		project.setTerminalsJoinByLabel(true);
		TerminalStripAutoImport::importFreeTerminals(&project);
		const auto block_ = reals_.at(0)->physicalTerminal();
		QVERIFY(block_);
		QCOMPARE(block_->levelCount(), 2);
		QCOMPARE(block_->joinedDrawings().size(), 2);
		for (int i = 0 ; i < 4 ; ++i) {
			QCOMPARE(reals_.at(i)->physicalTerminal(), block_);
			QCOMPARE(reals_.at(i)->stage(), i % 2);
		}
		project.undoStack()->undo();
		for (const auto &real_ : std::as_const(reals_)) {
			QVERIFY(!real_->parentStrip());
			QVERIFY(!real_->isJoinedDrawing());
		}

			//The redo puts them in new blocks: the levels are grouped there
		project.undoStack()->redo();
		const auto again_ = reals_.at(0)->physicalTerminal();
		QVERIFY(again_);
		TerminalStrip *into_ = reals_.at(0)->parentStrip();
		QVERIFY(into_);
		QVERIFY(into_->physicalTerminal().contains(again_));
		QCOMPARE(again_->levelCount(), 2);
		for (const auto &real_ : std::as_const(reals_)) {
			QCOMPARE(real_->physicalTerminal(), again_);
		}

			//A symbol of one of the levels that comes later joins it, and
			//no level is taken for a drawing of another
		QVERIFY(into_->unjoinTerminals({reals_.at(3)}));
		QCOMPARE(reals_.at(3)->stage(), 1);
		const auto joins_ = into_->sameLabelJoins();
		QCOMPARE(joins_.size(), 1);
		QCOMPARE(joins_.first().first, reals_.at(1));
		QCOMPARE(joins_.first().second,
				 QVector<QSharedPointer<RealTerminal>>({reals_.at(3)}));
	}

		//The level keeps its stage when its next symbol takes it over;
		//the undo gives that symbol its own stage back
	void aDeletedHeadLeavesItsStage()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		head_->setStage(2);
		other_->setStage(1);
		QVERIFY(strip->joinTerminals(head_, {other_}));

		DiagramContent content_;
		content_.m_elements << head_->element();
		content_.m_terminal_elements
				<< qobject_cast<TerminalElement *>(head_->element());
		QUndoStack stack_;
		stack_.push(new DeleteQGraphicsItemCommand(
						head_->element()->diagram(), content_));
		QVERIFY(!other_->isJoinedDrawing());
		QCOMPARE(other_->stage(), 2);
		stack_.undo();
		QVERIFY(other_->isJoinedDrawing());
		QCOMPARE(other_->stage(), 2);
		QVERIFY(strip->unjoinTerminals({other_}));
		QCOMPARE(other_->stage(), 1);
	}

		//The file says one stage for a joined symbol: its own
	void aJoinedSymbolIsSavedWithItsOwnStage()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		head_->setStage(2);
		other_->setStage(1);
		QVERIFY(strip->joinTerminals(head_, {other_}));
		QDomDocument doc_;
		QHash<Terminal *, int> ids_;
		const QDomElement xml_ = other_->element()->toXml(doc_, ids_);
		QString saved_;
		QTextStream stream_(&saved_);
		xml_.save(stream_, 0);
		stream_.flush();
		QVERIFY(saved_.contains(QStringLiteral(" stage=\"1\"")));
		QVERIFY(!saved_.contains(QStringLiteral(" stage=\"2\"")));
	}

		//The stage belongs to the terminal: its joined symbols show it and
		//cannot change it
	void theStageOfAJoinedSymbolIsNotEdited()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		ElementData data_ = head_->element()->elementData();
		data_.setTerminalForm(ElementData::TFormMultiLevel);
		head_->element()->setElementData(data_);
		ChangeTerminalLevel(strip, head_, 1).redo();
		QVERIFY(strip->joinTerminals(head_, {other_}));
		QCOMPARE(other_->stage(), 1);
			//The joined symbol is not multi-level: nothing to leave
		{
			TerminalPropertiesWidget panel_(other_->element());
			const QScopedPointer<QUndoCommand> command_(panel_.associatedUndo());
			QVERIFY(!command_);
		}
		ElementData multi_ = other_->element()->elementData();
		multi_.setTerminalForm(ElementData::TFormMultiLevel);
		other_->element()->setElementData(multi_);
		TerminalPropertiesWidget panel_(other_->element());
		auto *stage_ = panel_.findChild<QComboBox *>(
				QStringLiteral("m_stage_cb"));
		QVERIFY(stage_);
		QVERIFY(!stage_->isEnabled());
		QCOMPARE(stage_->currentData().toInt(), 1);
		stage_->setCurrentIndex(stage_->findData(2));
		const QScopedPointer<QUndoCommand> command_(panel_.associatedUndo());
		QVERIFY(!command_);
		TerminalPropertiesWidget of_head_(head_->element());
		QVERIFY(of_head_.findChild<QComboBox *>(
				QStringLiteral("m_stage_cb"))->isEnabled());
	}

		//The terminals view of the project database: a joined drawing is
		//a row on its level that names the terminal it draws, and the
		//levels after it are counted as before
	void theTerminalsViewNamesTheDrawing()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(strip->joinTerminals(head_, {other_}));
		m_project->dataBase()->updateDB();

		QString error_;
		QSqlQuery query_ = m_project->dataBase()->newQuery(
			QStringLiteral("SELECT element_uuid, level, drawing_of, position FROM qet_terminals "
						   "WHERE strip_uuid = '%1' ORDER BY position, level, drawing_of IS NOT NULL")
				.arg(strip->uuid().toString()), &error_);
		QVERIFY2(error_.isEmpty(), qPrintable(error_));
		const QString head_uuid_ = head_->elementUuid().toString();
		const QString other_uuid_ = other_->elementUuid().toString();
		bool head_seen_ = false, other_seen_ = false;
		int head_level_ = -1, head_pos_ = -1;
		while (query_.next())
		{
			const QString uuid_ = query_.value(0).toString();
			if (uuid_ == head_uuid_) {
				head_seen_ = true;
				head_level_ = query_.value(1).toInt();
				head_pos_ = query_.value(3).toInt();
				QVERIFY(query_.value(2).isNull());
			} else if (uuid_ == other_uuid_) {
				other_seen_ = true;
				QCOMPARE(query_.value(2).toString(), head_uuid_);
				QCOMPARE(query_.value(1).toInt(), head_level_);
				QCOMPARE(query_.value(3).toInt(), head_pos_);
			}
		}
		QVERIFY(head_seen_ && other_seen_);
		QCOMPARE(head_level_, 0);
	}

		//Taking a terminal out of its strip takes its drawings out with
		//it: they are free symbols again; the undo joins them again
	void removingATerminalFreesItsDrawings()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(strip->joinTerminals(head_, {other_}));
		const auto block_ = head_->physicalTerminal();
		const int pos_ = strip->pos(block_);
		const int blocks_ = strip->physicalTerminalCount();

		QUndoStack stack_;
		stack_.push(new RemoveTerminalFromStripCommand(block_, strip));
		QVERIFY(!head_->physicalTerminal());
		QVERIFY(!other_->physicalTerminal());
		QVERIFY(!strip->physicalTerminal().contains(block_));
		QCOMPARE(strip->physicalTerminalCount(), blocks_ - 1);
		const auto free_ = ElementProvider(m_project).freeTerminal();
		QVERIFY(free_.contains(qobject_cast<TerminalElement *>(other_->element())));

		stack_.undo();
		QVERIFY(other_->isJoinedDrawing());
		QCOMPARE(other_->blockHead(), head_);
		QCOMPARE(strip->pos(head_->physicalTerminal()), pos_);
		QCOMPARE(strip->physicalTerminalCount(), blocks_);
	}

		//Deleting the strip frees the drawings too; the undo joins them
	void deletingTheStripFreesTheDrawings()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(strip->joinTerminals(head_, {other_}));

		QUndoStack stack_;
		stack_.push(new RemoveTerminalStripCommand(strip, m_project));
		QVERIFY(!m_project->terminalStrip().contains(strip));
		QVERIFY(!other_->parentStrip());
		QVERIFY(!head_->parentStrip());

		stack_.undo();
		QVERIFY(m_project->terminalStrip().contains(strip));
		QVERIFY(other_->isJoinedDrawing());
		QCOMPARE(other_->blockHead(), head_);
		QCOMPARE(other_->parentStrip(), strip);
	}

		//Grouping a terminal as a level of another block takes its
		//drawings along, and so does ungrouping it; both undo exactly
	void groupingCarriesTheDrawings()
	{
		const auto head_ = head();
		const auto other_ = other();
		TerminalStrip *strip = head_->parentStrip();
		strip->unBridge({head_, other_});
		QVERIFY(strip->joinTerminals(head_, {other_}));
		QVERIFY(strip->addTerminal(RealTerminal::createSpare(ElementData())));
		const auto receiver_ = strip->physicalTerminal(strip->physicalTerminalCount() - 1);
		QVERIFY(receiver_ != head_->physicalTerminal());

		QUndoStack stack_;
		stack_.push(new GroupTerminalsCommand(strip, receiver_, {head_}));
		QCOMPARE(head_->physicalTerminal(), receiver_);
		QCOMPARE(receiver_->levelCount(), 2);
		QVERIFY(other_->isJoinedDrawing());
		QCOMPARE(other_->blockHead(), head_);
		QCOMPARE(other_->physicalTerminal(), receiver_);

		stack_.push(new UnGroupTerminalsCommand(strip, {head_}));
		QCOMPARE(receiver_->levelCount(), 1);
		QVERIFY(head_->physicalTerminal() != receiver_);
		QCOMPARE(other_->blockHead(), head_);
		QCOMPARE(other_->physicalTerminal(), head_->physicalTerminal());

		stack_.undo();
		QCOMPARE(receiver_->levelCount(), 2);
		QCOMPARE(other_->blockHead(), head_);
		QCOMPARE(other_->physicalTerminal(), receiver_);

		stack_.undo();
		QCOMPARE(receiver_->levelCount(), 1);
		QCOMPARE(other_->blockHead(), head_);
		QVERIFY(other_->isJoinedDrawing());
		QVERIFY(head_->physicalTerminal() != receiver_);
	}

		//Saved with a drawing_of attribute and read back joined; a version
		//without joins reads the drawing as one more level of the block
	void theJoinRoundTripsInTheProjectFile()
	{
		{
			const auto head_ = head();
			head_->parentStrip()->unBridge({head_, other()});
			QVERIFY(head_->parentStrip()->joinTerminals(head_, {other()}));
		}
		const QString path_ = m_dir.filePath(QStringLiteral("joined.qet"));
		m_project->setFilePath(path_);
		QVERIFY(m_project->write().isOk());

		QFile file_(path_);
		QVERIFY(file_.open(QIODevice::ReadOnly));
		const QString saved_ = QString::fromUtf8(file_.readAll());
		file_.close();
		QVERIFY(saved_.contains(QStringLiteral("drawing_of=")));

		{
			QETProject again_(path_);
			QCOMPARE(again_.state(), QETProject::Ok);
			again_.loadFolios();
			const auto head_ = terminalOf(&again_, QStringLiteral("891b70f2"));
			const auto other_ = terminalOf(&again_, QStringLiteral("4861e268"));
			QVERIFY(head_ && other_);
			QVERIFY(other_->isJoinedDrawing());
			QCOMPARE(other_->blockHead(), head_);
			QCOMPARE(head_->clampedWires().size(), 1);
		}

			//The zipped project and the database file keep it too
		for (const auto &suffix_ : {QStringLiteral(".qetz"), QStringLiteral(".qetdb")})
		{
			const QString other_path_ = m_dir.filePath(QStringLiteral("joined") + suffix_);
			m_project->setFilePath(other_path_);
			QVERIFY2(m_project->write().isOk(), qPrintable(suffix_));
			QETProject again_(other_path_);
			QCOMPARE(again_.state(), QETProject::Ok);
			again_.loadFolios();
			const auto head_ = terminalOf(&again_, QStringLiteral("891b70f2"));
			const auto other_ = terminalOf(&again_, QStringLiteral("4861e268"));
			QVERIFY2(head_ && other_, qPrintable(suffix_));
			QVERIFY2(other_->isJoinedDrawing(), qPrintable(suffix_));
			QCOMPARE(other_->blockHead(), head_);
		}

			//The same file without the attribute: what an older version sees
		QString old_ = saved_;
		old_.remove(QRegularExpression(QStringLiteral(" drawing_of=\"[^\"]*\"")));
		QVERIFY(!old_.contains(QStringLiteral("drawing_of")));
		const QString old_path_ = m_dir.filePath(QStringLiteral("older.qet"));
		QFile old_file_(old_path_);
		QVERIFY(old_file_.open(QIODevice::WriteOnly));
		old_file_.write(old_.toUtf8());
		old_file_.close();

		QETProject older_(old_path_);
		QCOMPARE(older_.state(), QETProject::Ok);
		older_.loadFolios();
		const auto head_ = terminalOf(&older_, QStringLiteral("891b70f2"));
		const auto other_ = terminalOf(&older_, QStringLiteral("4861e268"));
		QVERIFY(head_ && other_);
		QVERIFY(!other_->isJoinedDrawing());
		QCOMPARE(other_->physicalTerminal(), head_->physicalTerminal());
		QCOMPARE(head_->physicalTerminal()->levelCount(), 2);
	}

		//A level whose own symbol is gone from the file (its folio was
		//deleted) is kept by its first remaining drawing, and its other
		//drawings stay joined to that one instead of becoming levels
	void aLostLevelIsKeptByItsFirstDrawing()
	{
		{
			const auto head_ = head();
			TerminalStrip *strip = head_->parentStrip();
			strip->unBridge({head_, other()});
			QVERIFY(strip->joinTerminals(head_, {other()}));
				//and bridged to a spare terminal
			const auto spare_ = RealTerminal::createSpare(ElementData());
			QVERIFY(strip->addTerminal(spare_));
			QVERIFY(strip->setBridge({head_, spare_}));
		}
		const QString path_ = m_dir.filePath(QStringLiteral("lost.qet"));
		m_project->setFilePath(path_);
		QVERIFY(m_project->write().isOk());

		QFile file_(path_);
		QVERIFY(file_.open(QIODevice::ReadOnly));
		QDomDocument doc_;
		QVERIFY(bool(doc_.setContent(&file_)));
		file_.close();

			//Make the file say: a level drawn by a symbol that no longer
			//exists, with the two symbols of the fixture as its drawings
		const QString lost_ = QUuid::createUuid().toString();
		const auto reals_ = doc_.elementsByTagName(RealTerminal::xmlTagName());
		QDomElement head_xml_, other_xml_;
		for (int i = 0 ; i < reals_.size() ; ++i) {
			auto real_ = reals_.at(i).toElement();
			if (real_.attribute(QStringLiteral("element_uuid")).contains(QStringLiteral("891b70f2"))) {
				head_xml_ = real_;
			} else if (real_.attribute(QStringLiteral("element_uuid")).contains(QStringLiteral("4861e268"))) {
				other_xml_ = real_;
			}
		}
		QVERIFY(!head_xml_.isNull() && !other_xml_.isNull());
		head_xml_.setAttribute(QStringLiteral("stage"), QStringLiteral("2"));
		QDomElement drawing_xml_ = head_xml_.cloneNode().toElement();
		drawing_xml_.setAttribute(PhysicalTerminal::drawingOfXmlAttribute(), lost_);
		drawing_xml_.setAttribute(QStringLiteral("stage"), QStringLiteral("1"));
		head_xml_.parentNode().insertAfter(drawing_xml_, head_xml_);
		head_xml_.setAttribute(QStringLiteral("element_uuid"), lost_);
		other_xml_.setAttribute(PhysicalTerminal::drawingOfXmlAttribute(), lost_);
			//The bridge names the lost symbol too
		bool bridged_ = false;
		for (int i = 0 ; i < reals_.size() ; ++i) {
			auto member_ = reals_.at(i).toElement();
			if (member_.attribute(QStringLiteral("uuid")).contains(QStringLiteral("891b70f2"))) {
				member_.setAttribute(QStringLiteral("uuid"), lost_);
				bridged_ = true;
			}
		}
		QVERIFY(bridged_);

		const QString lost_path_ = m_dir.filePath(QStringLiteral("lost-level.qet"));
		QFile lost_file_(lost_path_);
		QVERIFY(lost_file_.open(QIODevice::WriteOnly));
		lost_file_.write(doc_.toByteArray());
		lost_file_.close();

		QETProject again_(lost_path_);
		QCOMPARE(again_.state(), QETProject::Ok);
		again_.loadFolios();
		const auto first_ = terminalOf(&again_, QStringLiteral("891b70f2"));
		const auto second_ = terminalOf(&again_, QStringLiteral("4861e268"));
		QVERIFY(first_ && second_);
		QVERIFY(!first_->isJoinedDrawing());
		QVERIFY(second_->isJoinedDrawing());
		QCOMPARE(second_->blockHead(), first_);
		QCOMPARE(first_->physicalTerminal()->levelCount(), 1);
			//The stage is the level's
		QCOMPARE(first_->stage(), 2);
			//and the level is still in its bridge
		QVERIFY(first_->bridge());
		QCOMPARE(first_->bridge()->realTerminals().size(), 2);
	}
};

QET_APP_TEST_MAIN(tst_terminaljoin)
#include "tst_terminaljoin.moc"
