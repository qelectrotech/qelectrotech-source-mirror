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
	Joining a terminal symbol to a terminal block from the folio (issue
	#2136): which blocks are offered, which clamping points of a block are
	free, and the join itself, one undo step.

	The fixture is the one of tst_terminaljoin: the strip X1 with the
	elements 891b70f2 (no wire of its own: its wires are cores of the cable
	W1) and 4861e268 (one wire of its own, to de9ccb25).
*/
#include "qetapptest.h"

#include "TerminalStrip/UndoCommand/groupterminalscommand.h"
#include "TerminalStrip/ui/jointerminaldialog.h"
#include "TerminalStrip/physicalterminal.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "diagram.h"
#include "diagramcontext.h"
#include "diagramview.h"
#include "factory/elementfactory.h"
#include "projectview.h"
#include "qetdiagrameditor.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/terminal.h"
#include "qetgraphicsitem/terminalelement.h"
#include "qetinformation.h"
#include "qetproject.h"

#include <QAction>
#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <QUndoStack>
#include <QtTest>

class tst_jointerminaldialog : public QObject
{
	Q_OBJECT

	QETProject *m_project = nullptr;

	QSharedPointer<RealTerminal> terminalOf(const QString &uuid) const
	{
		for (TerminalStrip *strip : m_project->terminalStrip()) {
			for (const auto &real : strip->realTerminals()) {
				if (real && real->element()
					&& real->element()->uuid().toString().contains(uuid)) {
					return real;
				}
			}
		}
		return {};
	}

	static TerminalElement *symbolOf(const QSharedPointer<RealTerminal> &real)
	{
		return qobject_cast<TerminalElement *>(real->element());
	}

	static void setPoints(const QSharedPointer<RealTerminal> &real, const QString &points)
	{
		DiagramContext info_ = real->element()->elementInformations();
		info_.addValue(RealTerminal::clampingPointsInfoKey(), points);
		real->element()->setElementInformations(info_);
	}

	static void setLabel(const QSharedPointer<RealTerminal> &real, const QString &label)
	{
		DiagramContext info_ = real->element()->elementInformations();
		info_.addValue(QStringLiteral("label"), label);
		info_.addValue(QStringLiteral("formula"), label);
		real->element()->setElementInformations(info_);
	}

	static void setForm(const QSharedPointer<RealTerminal> &real, ElementData::TerminalForm form)
	{
		ElementData data_ = real->element()->elementData();
		data_.setTerminalForm(form);
		real->element()->setElementData(data_);
	}

		///Leave a wire on the connection points @p pins of @p real only,
		///each going to a symbol that is no terminal
	void wireOnly(const QSharedPointer<RealTerminal> &real, const QList<int> &pins)
	{
		Element *element_ = real->element();
		Diagram *folio_ = element_->diagram();
		const auto all_ = element_->terminals();
		for (Terminal *pin_ : all_) {
			const auto wires_ = pin_->conductors();
			for (Conductor *wire_ : wires_) {
				folio_->removeItem(wire_);
				delete wire_;
			}
		}
		Element *to_ = nullptr;
		for (Element *e : folio_->elements()) {
			if (e->elementData().m_type != ElementData::Terminal && !e->terminals().isEmpty()) {
				to_ = e;
				break;
			}
		}
		QVERIFY(to_);
		for (int pin_ : pins) {
			folio_->addItem(new Conductor(all_.at(pin_), to_->terminals().first()));
		}
	}

	QSharedPointer<RealTerminal> m_head, m_other;

  private slots:
	void init()
	{
		const QString fixture = QFINDTESTDATA("fixtures/every_feature.qet");
		QVERIFY(!fixture.isEmpty());
		m_project = new QETProject(fixture);
		QCOMPARE(m_project->state(), QETProject::Ok);
		m_project->loadFolios();
		m_head = terminalOf(QStringLiteral("891b70f2"));
		m_other = terminalOf(QStringLiteral("4861e268"));
		QVERIFY(m_head && m_other);
		m_head->parentStrip()->unBridge({m_head, m_other});
	}

	void cleanup()
	{
		m_head.clear();
		m_other.clear();
		delete m_project;
		m_project = nullptr;
	}

		//A terminal of a strip is offered the others of that strip, never
		//itself; one in no strip those of every strip
	void theBlocksItMayJoinAreOffered()
	{
		TerminalElement *symbol_ = symbolOf(m_other);
		auto list_ = JoinTerminalDialog::candidates(symbol_);
		QVERIFY(list_.contains(m_head));
		QVERIFY(!list_.contains(m_other));
		QVERIFY(JoinTerminalDialog::canJoin(symbol_));

		auto *second_ = new TerminalStrip(QString(), QString(), QStringLiteral("X9"), m_project);
		QVERIFY(m_project->addTerminalStrip(second_));
		TerminalStrip *strip_ = m_other->parentStrip();
		QVERIFY(strip_->removeTerminal(symbol_));
		QVERIFY(second_->addTerminal(symbol_));
			//Alone in its strip: nothing to join
		QVERIFY(JoinTerminalDialog::candidates(symbol_).isEmpty());
		QVERIFY(!JoinTerminalDialog::canJoin(symbol_));
		QVERIFY(second_->removeTerminal(symbol_));
		QVERIFY(JoinTerminalDialog::candidates(symbol_).contains(m_head));

			//Read by the menu for any selected symbol
		QVERIFY(!JoinTerminalDialog::canJoin(nullptr));
	}

	void theSameLabelComesFirst()
	{
		setLabel(m_other, m_head->label());
		QCOMPARE(JoinTerminalDialog::candidates(symbolOf(m_other)).first(), m_head);
		QCOMPARE(JoinTerminalDialog::candidates(symbolOf(m_head)).first(), m_other);
	}

		//Taken: a point with a wire on it, or named by a symbol that has
		//no wire yet. The form says how many there are; one that does not
		//goes on counting
	void theFreePointsAreFound()
	{
		setForm(m_other, ElementData::TFormNone);
		wireOnly(m_other, {});
			//Nothing said: its connection points are 1, 2 and 3
		QCOMPARE(JoinTerminalDialog::takenPoints(m_other), QVector<int>({1, 2, 3}));
		QCOMPARE(JoinTerminalDialog::freePoints(m_other, 3), QVector<int>({4, 5, 6}));
			//The third connection point counts on from the last named
		setPoints(m_other, QStringLiteral("1,3"));
		QCOMPARE(JoinTerminalDialog::takenPoints(m_other), QVector<int>({1, 3, 4}));
		QCOMPARE(JoinTerminalDialog::freePoints(m_other, 3), QVector<int>({2, 5, 6}));
			//Wired: only the points with a wire
		wireOnly(m_other, {0, 1});
		QCOMPARE(JoinTerminalDialog::takenPoints(m_other), QVector<int>({1, 3}));
		wireOnly(m_other, {1});
		QCOMPARE(JoinTerminalDialog::takenPoints(m_other), QVector<int>({3}));

		wireOnly(m_other, {0, 1});
		setForm(m_other, ElementData::TFormFeedThrough4);
		QCOMPARE(JoinTerminalDialog::freePoints(m_other, 3), QVector<int>({2, 4}));
		setForm(m_other, ElementData::TFormFeedThrough3);
		QCOMPARE(JoinTerminalDialog::freePoints(m_other, 3), QVector<int>({2}));
	}

		//A symbol of three connection points, two of them wired, fits on
		//the two points a block has left
	void theWiredPointsComeFirst()
	{
		TerminalElement *symbol_ = symbolOf(m_head);
		QCOMPARE(symbol_->terminals().size(), 3);
		setForm(m_other, ElementData::TFormFeedThrough4);
		setPoints(m_other, QStringLiteral("1,2"));
		wireOnly(m_other, {0, 1});
		bool enough_ = false;
		const auto proposed_ = [&]() {
			return JoinTerminalDialog::proposedPoints(symbol_, m_other, &enough_);
		};
		wireOnly(m_head, {0, 2});
		QCOMPARE(proposed_(), QVector<int>({3, 3, 4}));
		QVERIFY(enough_);
			//The last one without a wire: named too, as it would count on
			//to a point 5 the block does not have
		wireOnly(m_head, {0, 1});
		QCOMPARE(proposed_(), QVector<int>({3, 4, 4}));
		QVERIFY(enough_);
		wireOnly(m_head, {2});
		QCOMPARE(proposed_(), QVector<int>({4, 4, 3}));
		QVERIFY(enough_);
			//No wire yet: what is free, and it is said that it is less
			//than the symbol has
		wireOnly(m_head, {});
		QCOMPARE(proposed_(), QVector<int>({3, 4, 4}));
		QVERIFY(!enough_);
			//A block with room for all
		setForm(m_other, ElementData::TFormNone);
		QCOMPARE(proposed_(), QVector<int>({3, 4, 5}));
		QVERIFY(enough_);
	}

		//A symbol of the block that has no wire yet names three points and
		//will use two: its third is proposed when it is needed, and said
	void aPointAnUnwiredSymbolCanMissIsLent()
	{
		TerminalElement *symbol_ = symbolOf(m_head);
		setForm(m_other, ElementData::TFormFeedThrough4);
		wireOnly(m_other, {});
		wireOnly(m_head, {0, 1});
		QCOMPARE(JoinTerminalDialog::takenPoints(m_other), QVector<int>({1, 2, 3}));
		bool enough_ = false;
		const auto proposed_ = [&]() {
			return JoinTerminalDialog::proposedPoints(symbol_, m_other, &enough_);
		};
		QCOMPARE(proposed_(), QVector<int>({3, 4, 4}));
		QVERIFY(enough_);
		{
			JoinTerminalDialog dialog_(symbol_);
			dialog_.findChild<QLineEdit *>(QStringLiteral("m_filter"))->setText(m_other->label());
			auto *points_ = dialog_.findChild<QLineEdit *>(QStringLiteral("m_points"));
			auto *note_ = dialog_.findChild<QLabel *>(QStringLiteral("m_note"));
			QCOMPARE(points_->text(), QStringLiteral("3,4,4"));
			QVERIFY(note_->text().startsWith(QStringLiteral("Also named")));
			QVERIFY(note_->text().endsWith(QStringLiteral(" 3.")));
			points_->setText(QStringLiteral("4,4,4"));
			QVERIFY(note_->text().isEmpty());
		}
			//One wire needs one point: the free one
		wireOnly(m_head, {0});
		QCOMPARE(proposed_().first(), 4);
		QVERIFY(enough_);
			//Three wires: 1 and 2 are not lent
		wireOnly(m_head, {0, 1, 2});
		QVERIFY(!proposed_().contains(2));
		QVERIFY(!enough_);
			//Neither has a wire
		wireOnly(m_head, {});
		QCOMPARE(proposed_(), QVector<int>({3, 4, 4}));
		QVERIFY(!enough_);
			//A block of two points has none to lend
		setForm(m_other, ElementData::TFormFeedThrough2);
		wireOnly(m_head, {0, 1});
		QVERIFY(proposed_().isEmpty());
		QVERIFY(!enough_);
	}

		//A symbol with no wire yet whose list is shorter than it has
		//connection points: the list goes on counting
	void aShortListGoesOnCounting()
	{
		setForm(m_head, ElementData::TFormNone);
		wireOnly(m_head, {});
		setPoints(m_head, QStringLiteral("3"));
		QCOMPARE(symbolOf(m_head)->terminals().size(), 3);
		QCOMPARE(JoinTerminalDialog::takenPoints(m_head), QVector<int>({3, 4, 5}));
		QCOMPARE(JoinTerminalDialog::freePoints(m_head, 3), QVector<int>({1, 2, 6}));
	}

		//The symbol names points of its own that the block has taken, or
		//they are typed: it is said, and goes when they are free
	void takenPointsAreSaid()
	{
		setForm(m_other, ElementData::TFormFeedThrough4);
		setPoints(m_other, QStringLiteral("1,2"));
		wireOnly(m_other, {0, 1});
		wireOnly(m_head, {0, 1});
		setPoints(m_head, QStringLiteral("2,3"));
		JoinTerminalDialog dialog_(symbolOf(m_head));
		dialog_.findChild<QLineEdit *>(QStringLiteral("m_filter"))->setText(m_other->label());
		QCOMPARE(dialog_.chosen(), m_other);
		auto *points_ = dialog_.findChild<QLineEdit *>(QStringLiteral("m_points"));
		auto *note_ = dialog_.findChild<QLabel *>(QStringLiteral("m_note"));
		QCOMPARE(points_->text(), QStringLiteral("2,3"));
		QVERIFY(note_->text().endsWith(QStringLiteral(" 2.")));
		points_->setText(QStringLiteral("3,4"));
		QVERIFY(note_->text().isEmpty());
			//Not to be read, or not yet: nothing is said about 1 and 2
		points_->setText(QStringLiteral("3,"));
		QVERIFY(note_->text().isEmpty());
		points_->setText(QStringLiteral("4-3"));
		QVERIFY(note_->text().isEmpty());
		points_->setText(QStringLiteral("1-2"));
		QVERIFY(note_->text().endsWith(QStringLiteral(" 1,2.")));
			//Nothing named: they are 1 and 2
		points_->clear();
		QVERIFY(note_->text().endsWith(QStringLiteral(" 1,2.")));
	}

		//The levels of a terminal block share its label: the list says
		//which is which, and the one on the stage of the symbol is first
	void theLevelsAreToldApart()
	{
		TerminalStrip *strip_ = m_head->parentStrip();
			//A third symbol, of no strip: it may join those of every strip
		int state_ = 0;
		Element *added_ = ElementFactory::Instance()->createElement(
				m_head->element()->location(), nullptr, &state_);
		QVERIFY(added_ && state_ == 0);
		m_head->element()->diagram()->addItem(added_);
		auto *symbol_ = qobject_cast<TerminalElement *>(added_);
		QVERIFY(symbol_ && !symbol_->parentTerminalStrip());
		const auto third_ = symbol_->realTerminal();
		QVERIFY(third_);
		for (const auto &real_ : {m_head, m_other, third_}) {
			setLabel(real_, QStringLiteral("X1:5"));
		}
		{
			JoinTerminalDialog dialog_(symbolOf(third_));
			auto *list_ = dialog_.findChild<QTreeWidget *>(QStringLiteral("m_list"));
			QVERIFY(list_->isColumnHidden(4));
		}
		QUndoStack stack_;
		stack_.push(new GroupTerminalsCommand(strip_, m_head->physicalTerminal(), {m_other}));
		QCOMPARE(m_head->physicalTerminal()->levelCount(), 2);
		third_->setStage(1);
		JoinTerminalDialog dialog_(symbolOf(third_));
		auto *list_ = dialog_.findChild<QTreeWidget *>(QStringLiteral("m_list"));
		QVERIFY(!list_->isColumnHidden(4));
		QCOMPARE(dialog_.chosen()->stage(), 1);
		QCOMPARE(list_->topLevelItem(0)->text(1), QStringLiteral("X1:5"));
		QCOMPARE(list_->topLevelItem(0)->text(4), QStringLiteral("1"));
		QCOMPARE(list_->topLevelItem(1)->text(1), QStringLiteral("X1:5"));
		QCOMPARE(list_->topLevelItem(1)->text(4), QStringLiteral("0"));
	}

		//Choosing a line is not joining, however the desktop opens items
	void aClickOnlyChooses()
	{
		JoinTerminalDialog dialog_(symbolOf(m_head));
		dialog_.show();
		auto *list_ = dialog_.findChild<QTreeWidget *>(QStringLiteral("m_list"));
		QVERIFY(list_->topLevelItemCount() >= 1);
		emit list_->itemActivated(list_->topLevelItem(0), 0);
		QVERIFY(dialog_.isVisible());
		emit list_->itemDoubleClicked(list_->topLevelItem(0), 0);
		QVERIFY(!dialog_.isVisible());
		QCOMPARE(dialog_.result(), int(QDialog::Accepted));
			//The Return key in the list presses Join
		JoinTerminalDialog keys_(symbolOf(m_head));
		keys_.show();
		QTest::keyClick(keys_.findChild<QTreeWidget *>(QStringLiteral("m_list")), Qt::Key_Return);
		QVERIFY(!keys_.isVisible());
		QCOMPARE(keys_.result(), int(QDialog::Accepted));
	}

		//The menu entry follows a join and its undo with the symbol left
		//selected
	void theMenuFollowsAnUndo()
	{
		QTemporaryDir dir_;
		const QString copy_ = dir_.filePath(QStringLiteral("copy.qet"));
		QVERIFY(QFile::copy(QFINDTESTDATA("fixtures/every_feature.qet"), copy_));
		QETDiagramEditor *editor_ = QetAppTest::editor();
		QVERIFY(editor_ && editor_->openAndAddProject(copy_, false));
		ProjectView *view_ = editor_->currentProjectView();
		QVERIFY(view_);
		QETProject *project_ = view_->project();
		project_->loadFolios();
		QETProject *own_ = m_project;
		m_project = project_;
		const auto head_ = terminalOf(QStringLiteral("891b70f2"));
		const auto other_ = terminalOf(QStringLiteral("4861e268"));
		m_project = own_;
		QVERIFY(head_ && other_);
		head_->parentStrip()->unBridge({head_, other_});
		QAction *action_ = nullptr;
		for (QAction *a : editor_->findChildren<QAction *>()) {
			if (a->text() == QStringLiteral("Join to a terminal block...")) action_ = a;
		}
		QVERIFY(action_);
		Element *symbol_ = head_->element();
		view_->showDiagram(symbol_->diagram());
		symbol_->diagram()->clearSelection();
		symbol_->setSelected(true);
		QTRY_VERIFY(action_->isEnabled());

		project_->undoStack()->push(JoinTerminalDialog::join(
				symbolOf(head_), other_, QStringLiteral("3,4,4"), false));
		QTRY_VERIFY(!action_->isEnabled());
		project_->undoStack()->undo();
		QVERIFY(symbol_->isSelected());
		QTRY_VERIFY(action_->isEnabled());
		project_->undoStack()->setClean();
		editor_->closeProject(project_);
	}

		//The dialog proposes them, and makes the join one undo step
	void theDialogJoins()
	{
		setForm(m_other, ElementData::TFormFeedThrough4);
		setPoints(m_other, QStringLiteral("1,2"));
		wireOnly(m_other, {0, 1});
		wireOnly(m_head, {0, 1});
		setLabel(m_other, QStringLiteral("X1:77"));
		TerminalElement *symbol_ = symbolOf(m_head);
		const DiagramContext before_ = symbol_->elementInformations();
		const QString label_ = m_head->label();
		QVERIFY(label_ != m_other->label());

		JoinTerminalDialog dialog_(symbol_);
		auto *list_ = dialog_.findChild<QTreeWidget *>(QStringLiteral("m_list"));
		auto *points_ = dialog_.findChild<QLineEdit *>(QStringLiteral("m_points"));
		auto *filter_ = dialog_.findChild<QLineEdit *>(QStringLiteral("m_filter"));
		QVERIFY(list_ && points_ && filter_);
		QVERIFY(list_->topLevelItemCount() >= 1);
		filter_->setText(QStringLiteral("no such terminal"));
		QCOMPARE(list_->topLevelItemCount(), 0);
		QVERIFY(!dialog_.chosen());
		QVERIFY(!dialog_.command());
		filter_->setText(m_other->label());
		QCOMPARE(dialog_.chosen(), m_other);
		QCOMPARE(list_->currentItem()->text(2), m_other->Xref());
		QCOMPARE(list_->currentItem()->text(3), QStringLiteral("1,2"));
		QCOMPARE(points_->text(), QStringLiteral("3,4,4"));

		QUndoStack stack_;
		QUndoCommand *undo_ = dialog_.command();
		QVERIFY(undo_);
		stack_.push(undo_);
		QCOMPARE(m_head->blockHead(), m_other);
		QCOMPARE(m_head->label(), m_other->label());
		QCOMPARE(RealTerminal::clampingPointOf(symbol_->terminals().first()), 3);

		stack_.undo();
		QCOMPARE(m_head->blockHead(), m_head);
		QCOMPARE(m_head->label(), label_);
		QCOMPARE(symbol_->elementInformations(), before_);
		stack_.redo();
		QCOMPARE(m_head->blockHead(), m_other);
	}

		//Joined terminals being one circuit, wires of different numbers
		//ask which one to keep: given in the same step, or no join at all
	void oneCircuitAsksForTheNumber()
	{
		wireOnly(m_other, {});
		wireOnly(m_head, {});
			//Each to a pin of its own: no potential but the join's
		QList<Terminal *> pins_;
		Diagram *folio_ = m_head->element()->diagram();
		for (Element *e : folio_->elements()) {
			if (e->elementData().m_type == ElementData::Terminal
				|| (e->linkType() & (Element::Junction | Element::AllReport))) {
				continue;
			}
			for (Terminal *pin_ : e->terminals()) {
				if (pin_->conductors().isEmpty()) {
					pins_ << pin_;
				}
			}
		}
		QVERIFY(pins_.size() >= 2);
		auto *here_ = new Conductor(m_head->element()->terminals().first(), pins_.at(0));
		auto *there_ = new Conductor(m_other->element()->terminals().first(), pins_.at(1));
		folio_->addItem(here_);
		folio_->addItem(there_);
		QVERIFY(!here_->relatedPotentialConductors(true).contains(there_));
		const auto number_ = [](Conductor *wire, const QString &text) {
			ConductorProperties properties_ = wire->properties();
			properties_.text = text;
			wire->setProperties(properties_);
		};
		number_(here_, QStringLiteral("101"));
		number_(there_, QStringLiteral("102"));

		JoinTerminalDialog dialog_(symbolOf(m_head));
		QVERIFY(dialog_.chosen());
		auto *filter_ = dialog_.findChild<QLineEdit *>(QStringLiteral("m_filter"));
		filter_->setText(m_other->label());
		QCOMPARE(dialog_.chosen(), m_other);

		int asked_ = 0;
		bool accept_ = false;
		QTimer answers_;
		connect(&answers_, &QTimer::timeout, &answers_, [&asked_, &accept_]() {
			if (auto *question_ = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
				++asked_;
				accept_ ? question_->accept() : question_->reject();
			}
		});
		answers_.start(20);
		QUndoCommand *off_ = dialog_.command();
		QVERIFY(off_);
		delete off_;
		QCOMPARE(asked_, 0);

		m_project->setJoinedTerminalsOneCircuit(true);
		QVERIFY(!dialog_.command());
		QCOMPARE(asked_, 1);

		accept_ = true;
		QUndoCommand *undo_ = dialog_.command();
		QCOMPARE(asked_, 2);
		QVERIFY(undo_);
		QUndoStack stack_;
		stack_.push(undo_);
		QCOMPARE(m_head->blockHead(), m_other);
		QCOMPARE(here_->properties().text, there_->properties().text);
		QVERIFY(here_->relatedPotentialConductors(true).contains(there_));
		stack_.undo();
		QCOMPARE(here_->properties().text, QStringLiteral("101"));
		QCOMPARE(there_->properties().text, QStringLiteral("102"));
	}

		//The label is left alone when asked, and points that say nothing
		//cannot be accepted
	void theLabelAndTheFieldAreTheUsers()
	{
		TerminalElement *symbol_ = symbolOf(m_head);
		const QString label_ = m_head->label();
		JoinTerminalDialog dialog_(symbol_);
		auto *points_ = dialog_.findChild<QLineEdit *>(QStringLiteral("m_points"));
		auto *take_ = dialog_.findChild<QCheckBox *>(QStringLiteral("m_take_label"));
		QPushButton *ok_ = nullptr;
		for (auto *button_ : dialog_.findChildren<QPushButton *>()) {
			if (button_->text() == QStringLiteral("Join")) ok_ = button_;
		}
		QVERIFY(points_ && take_ && ok_);
		QVERIFY(ok_->isEnabled());
		points_->setText(QStringLiteral("4-3"));
		QVERIFY(!ok_->isEnabled());
		points_->clear();
		QVERIFY(ok_->isEnabled());
		take_->setChecked(false);
		QUndoStack stack_;
		stack_.push(dialog_.command());
		QVERIFY(m_head->isJoinedDrawing());
		QCOMPARE(m_head->label(), label_);
		QVERIFY(!symbol_->elementInformations().contains(RealTerminal::clampingPointsInfoKey()));
	}

		//A block with no room left: nothing is proposed, and it is said
	void aFullBlockSaysSo()
	{
		setForm(m_other, ElementData::TFormFeedThrough2);
		setPoints(m_other, QStringLiteral("1,2"));
		wireOnly(m_other, {0, 1});
		JoinTerminalDialog dialog_(symbolOf(m_head));
		auto *filter_ = dialog_.findChild<QLineEdit *>(QStringLiteral("m_filter"));
		filter_->setText(m_other->label());
		QCOMPARE(dialog_.chosen(), m_other);
		QVERIFY(dialog_.findChild<QLineEdit *>(QStringLiteral("m_points"))->text().isEmpty());
		QVERIFY(dialog_.findChild<QLabel *>(QStringLiteral("m_note"))->text()
				.contains(QStringLiteral("1,2")));
	}
};

QET_APP_TEST_MAIN(tst_jointerminaldialog)
#include "tst_jointerminaldialog.moc"
