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
#include "jointerminaldialog.h"

#include "../UndoCommand/jointerminalscommand.h"
#include "../physicalterminal.h"
#include "../realterminal.h"
#include "../terminalstrip.h"
#include "../../bridge/bridgemanager.h"
#include "../../diagram.h"
#include "../../qetgraphicsitem/terminal.h"
#include "../../qetgraphicsitem/terminalelement.h"
#include "../../qetinformation.h"
#include "../../qetproject.h"
#include "../../undocommand/changeelementinformationcommand.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QTreeWidget>
#include <QUndoCommand>
#include <QVBoxLayout>

#include <algorithm>

namespace
{
		///The strips @p symbol may be joined in: a terminal of a strip only
		///joins a block of that strip
	QVector<TerminalStrip *> stripsFor(const TerminalElement *symbol)
	{
		if (!symbol || !symbol->diagram() || !symbol->diagram()->project()) {
			return {};
		}
		if (TerminalStrip *own_ = symbol->parentTerminalStrip()) {
			return {own_};
		}
		return symbol->diagram()->project()->terminalStrip();
	}

		///How many clamping points the form of @p head says its block has,
		///0 when it does not say
	int pointCount(const QSharedPointer<RealTerminal> &head)
	{
		switch (head->form()) {
			case ElementData::TFormFeedThrough2: return 2;
			case ElementData::TFormFeedThrough3: return 3;
			case ElementData::TFormFeedThrough4: return 4;
			default: return 0;
		}
	}

		///@p head and the further drawings of its level
	QVector<QSharedPointer<RealTerminal>> drawingsOf(
			const QSharedPointer<RealTerminal> &head)
	{
		auto drawings_ = head->joinedDrawings();
		drawings_.prepend(head);
		return drawings_;
	}

		///The clamping points a block has in use
	struct UsedPoints
	{
			///A wire lands on it
		QVector<int> wired;
			///Of a symbol with no wire yet, all its connection points
		QVector<int> waiting;
			///Those of waiting such a symbol can miss: the common terminal
			///symbol has three connection points and uses two
		QVector<int> spare;
	};

	UsedPoints usedPoints(const QSharedPointer<RealTerminal> &head)
	{
		UsedPoints used_;
		QVector<int> needed_;
		for (const auto &drawing_ : drawingsOf(head))
		{
			if (!drawing_ || !drawing_->element()) {
				continue;
			}
			QVector<int> wired_, all_;
			for (Terminal *pin_ : drawing_->element()->terminals())
			{
				const int point_ = RealTerminal::clampingPointOf(pin_);
				if (!all_.contains(point_)) {
					all_ << point_;
				}
				if (!pin_->conductors().isEmpty()) {
					wired_ << point_;
				}
			}
			if (wired_.isEmpty()) {
				used_.waiting << all_;
				needed_ << all_.mid(0, 2);
				used_.spare << all_.mid(2);
			} else {
				used_.wired << wired_;
			}
		}
		const auto drop_ = [](QVector<int> &from, const QVector<int> &points) {
			from.removeIf([&points](int point) {return points.contains(point);});
		};
		drop_(used_.waiting, used_.wired);
		drop_(used_.spare, used_.wired + needed_);
		return used_;
	}

	QString pointsText(const QVector<int> &points)
	{
		QStringList list_;
		for (int point_ : points) {
			list_ << QString::number(point_);
		}
		return list_.join(QLatin1Char(','));
	}
}

/**
 * @brief JoinTerminalDialog::JoinTerminalDialog
 * @param symbol : the terminal symbol to join
 * @param parent : parent widget
 */
JoinTerminalDialog::JoinTerminalDialog(TerminalElement *symbol,
		QWidget *parent) :
	QDialog(parent),
	m_symbol(symbol),
	m_candidates(candidates(symbol))
{
	setWindowTitle(tr("Join to a terminal block"));
	auto *layout_ = new QVBoxLayout(this);

	auto *help_ = new QLabel(tr(
			"This symbol becomes one more drawing of the terminal block you "
			"choose: the block has the wires of all its symbols, and is one "
			"terminal in the lists."), this);
	help_->setWordWrap(true);
	layout_->addWidget(help_);

	m_filter = new QLineEdit(this);
	m_filter->setObjectName(QStringLiteral("m_filter"));
	m_filter->setPlaceholderText(tr("Filter"));
	m_filter->setClearButtonEnabled(true);
	layout_->addWidget(m_filter);

	m_list = new QTreeWidget(this);
	m_list->setObjectName(QStringLiteral("m_list"));
	m_list->setRootIsDecorated(false);
	m_list->setHeaderLabels({tr("Terminal strip"), tr("Terminal"),
							 tr("Drawn at"), tr("Clamping points taken"),
							 tr("Stage")});
	layout_->addWidget(m_list, 1);

	auto *form_ = new QFormLayout;
	m_points = new QLineEdit(this);
	m_points->setObjectName(QStringLiteral("m_points"));
	m_points->setPlaceholderText(tr("1, 2, ... in pin order"));
	m_points->setToolTip(tr(
			"Which clamping points of the terminal block the connection points "
			"of this symbol are, in their order (top to bottom, then left to "
			"right): \"3,4\" or \"3-4\"."));
	m_points->setValidator(new QRegularExpressionValidator(
			QRegularExpression(QStringLiteral("^[\\d\\s,-]*$")), m_points));
	form_->addRow(tr("Clamping points:"), m_points);
	layout_->addLayout(form_);
	m_note = new QLabel(this);
	m_note->setObjectName(QStringLiteral("m_note"));
	m_note->setWordWrap(true);
	layout_->addWidget(m_note);

	m_take_label = new QCheckBox(
			tr("Give this symbol the label of the terminal block"), this);
	m_take_label->setObjectName(QStringLiteral("m_take_label"));
	m_take_label->setChecked(true);
	layout_->addWidget(m_take_label);

	auto *buttons_ = new QDialogButtonBox(
			QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	m_ok = buttons_->button(QDialogButtonBox::Ok);
	m_ok->setText(tr("Join"));
	layout_->addWidget(buttons_);

	connect(buttons_, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
	connect(m_filter, &QLineEdit::textChanged, this,
			&JoinTerminalDialog::fill);
	connect(m_list, &QTreeWidget::currentItemChanged, this,
			&JoinTerminalDialog::chosenChanged);
		//Not itemActivated: some desktops send it on a single click. The
		//Return key presses the Join button
	connect(m_list, &QTreeWidget::itemDoubleClicked, this, [this]() {
		if (m_ok->isEnabled()) {
			accept();
		}
	});
	connect(m_points, &QLineEdit::textChanged, this,
			&JoinTerminalDialog::updateOk);

	fill();
	resize(520, 440);
}

/**
 * @brief JoinTerminalDialog::candidates
 * @return the terminals @p symbol may be joined to
 * (TerminalStrip::canJoinTerminals()), in the order of the strips; the
 * ones having the label of @p symbol first, and of those the ones on its
 * stage: the levels of a multi-level terminal share their label
 */
QVector<QSharedPointer<RealTerminal>> JoinTerminalDialog::candidates(
		const TerminalElement *symbol)
{
	QVector<QSharedPointer<RealTerminal>> same_stage_, same_, others_;
	const QString label_ = symbol && symbol->realTerminal()
			? symbol->realTerminal()->label().trimmed() : QString();
	for (TerminalStrip *strip_ : stripsFor(symbol))
	{
		for (const auto &block_ : strip_->physicalTerminal())
		{
			for (const auto &head_ : block_->realTerminals())
			{
				if (!strip_->canJoinTerminals(head_, {symbol->realTerminal()})) {
					continue;
				}
				if (label_.isEmpty() || head_->label().trimmed() != label_) {
					others_ << head_;
				} else if (head_->stage() == symbol->realTerminal()->stage()) {
					same_stage_ << head_;
				} else {
					same_ << head_;
				}
			}
		}
	}
	return same_stage_ + same_ + others_;
}

/**
 * @brief JoinTerminalDialog::canJoin
 * @return true when @p symbol may be joined to at least one terminal
 */
bool JoinTerminalDialog::canJoin(const TerminalElement *symbol)
{
	for (TerminalStrip *strip_ : stripsFor(symbol)) {
		for (const auto &block_ : strip_->physicalTerminal()) {
			for (const auto &head_ : block_->realTerminals()) {
				if (strip_->canJoinTerminals(head_, {symbol->realTerminal()})) {
					return true;
				}
			}
		}
	}
	return false;
}

/**
 * @brief JoinTerminalDialog::takenPoints
 * @return the clamping points of the block of @p head that a wire lands
 * on, from the lowest; and of a symbol with no wire yet, the ones all its
 * connection points are, as it is not known which will get a wire. A
 * connection point left without a wire on a wired symbol takes nothing:
 * the common terminal symbol has three and uses two.
 */
QVector<int> JoinTerminalDialog::takenPoints(
		const QSharedPointer<RealTerminal> &head)
{
	QVector<int> taken_;
	if (!head) {
		return taken_;
	}
	const UsedPoints used_ = usedPoints(head);
	for (int point_ : used_.wired + used_.waiting) {
		if (!taken_.contains(point_)) {
			taken_ << point_;
		}
	}
	std::sort(taken_.begin(), taken_.end());
	return taken_;
}

QVector<int> JoinTerminalDialog::freePoints(
		const QSharedPointer<RealTerminal> &head, int wanted)
{
	QVector<int> free_;
	if (!head) {
		return free_;
	}
	const QVector<int> taken_ = takenPoints(head);
	const int count_ = pointCount(head);
		//A form that does not say how many points it has: the ones after
		//the last taken are as good as any
	const int last_ = count_ > 0 ? count_
								 : static_cast<int>(taken_.size()) + wanted;
	for (int point_ = 1 ; point_ <= last_ && free_.size() < wanted ; ++point_) {
		if (!taken_.contains(point_)) {
			free_ << point_;
		}
	}
	return free_;
}

/**
 * @brief JoinTerminalDialog::proposedPoints
 * The *Clamping points* field names a point for each connection point in
 * turn. The wired ones get the free points; one without a wire gets what
 * is left, else the point of the one before it: left out, it would count
 * on to a point the block does not have. A symbol with no wire yet needs
 * a point for each. When too few are free, a point that a symbol of the
 * block with no wire yet can miss is proposed too, the highest first.
 */
QVector<int> JoinTerminalDialog::proposedPoints(const TerminalElement *symbol,
		const QSharedPointer<RealTerminal> &head, bool *enough)
{
	QVector<int> points_;
	if (enough) {
		*enough = false;
	}
	if (!symbol || !head) {
		return points_;
	}
		//The connection points as clampingPointOf() counts them: top to
		//bottom, then left to right
	const QList<Terminal *> pins_ = symbol->terminals();
	const int count_ = static_cast<int>(pins_.size());
	QVector<bool> wired_;
	for (Terminal *pin_ : pins_) {
		wired_ << !pin_->conductors().isEmpty();
	}
	const int needed_ = static_cast<int>(wired_.contains(true)
			? wired_.count(true) : count_);
	QVector<int> free_ = freePoints(head, count_);
	if (enough) {
		*enough = free_.size() >= needed_;
	}
	QVector<int> lent_ = usedPoints(head).spare;
	std::sort(lent_.begin(), lent_.end());
	const int last_ = pointCount(head);
		//One without a wire can do with two as well
	const int wanted_ = wired_.contains(true) ? needed_ : std::min(count_, 2);
	while (free_.size() < wanted_ && !lent_.isEmpty())
	{
		const int point_ = lent_.takeLast();
		if (!free_.contains(point_) && (last_ == 0 || point_ <= last_)) {
			free_ << point_;
		}
	}
	std::sort(free_.begin(), free_.end());
	if (enough && wired_.contains(true)) {
		*enough = free_.size() >= needed_;
	}
	if (free_.size() < needed_ || free_.size() >= count_
		|| !wired_.contains(true)) {
		while (!free_.isEmpty() && free_.size() < count_) {
			free_ << free_.last();
		}
		return free_;
	}

	QVector<int> spare_ = free_.mid(needed_);
	int next_ = 0;
	for (int i_ = 0 ; i_ < count_ ; ++i_)
	{
		if (wired_.at(i_)) {
			points_ << free_.at(next_++);
		} else if (!spare_.isEmpty()) {
			points_ << spare_.takeFirst();
		} else {
			points_ << (points_.isEmpty() ? free_.first() : points_.last());
		}
	}
	return points_;
}

/**
 * @brief JoinTerminalDialog::takenTwice
 * @return the clamping points @p symbol would share with the block of
 * @p head, were @p points its *Clamping points* field; of a symbol with
 * wires, the points of those only
 */
QVector<int> JoinTerminalDialog::takenTwice(const TerminalElement *symbol,
		const QSharedPointer<RealTerminal> &head, const QString &points)
{
	QVector<int> twice_;
	if (!symbol || !head) {
		return twice_;
	}
	const QVector<int> taken_ = takenPoints(head);
	const QVector<int> points_ = RealTerminal::parseClampingPoints(points);
		//Half typed, such as "3,": it names nothing yet
	if (points_.isEmpty() && !points.trimmed().isEmpty()) {
		return twice_;
	}
	const QList<Terminal *> pins_ = symbol->terminals();
	const bool wired_ = std::any_of(pins_.cbegin(), pins_.cend(),
			[](const Terminal *pin) {return !pin->conductors().isEmpty();});
	for (int i_ = 0 ; i_ < pins_.size() ; ++i_)
	{
		if (wired_ && pins_.at(i_)->conductors().isEmpty()) {
			continue;
		}
		const int point_ = RealTerminal::clampingPointAt(i_ + 1, points_);
		if (taken_.contains(point_) && !twice_.contains(point_)) {
			twice_ << point_;
		}
	}
	std::sort(twice_.begin(), twice_.end());
	return twice_;
}

QUndoCommand *JoinTerminalDialog::join(TerminalElement *symbol,
		const QSharedPointer<RealTerminal> &head, const QString &points,
		bool take_label)
{
	TerminalStrip *strip_ = head ? head->parentStrip() : nullptr;
	if (!symbol || !strip_
		|| !strip_->canJoinTerminals(head, {symbol->realTerminal()})) {
		return nullptr;
	}
	auto *undo_ = new QUndoCommand(QObject::tr("Join as one terminal block"));

	const DiagramContext old_info_ = symbol->elementInformations();
	DiagramContext new_info_ = old_info_;
	if (points.trimmed().isEmpty()) {
		new_info_.remove(RealTerminal::clampingPointsInfoKey());
	} else {
		new_info_.addValue(RealTerminal::clampingPointsInfoKey(),
						   points.trimmed());
	}
	const QString label_ = head->label();
	if (take_label && !label_.isEmpty() && label_ != symbol->actualLabel())
	{
			//The label as it reads now: the formula of the block's symbol
			//could give another one on another folio
		new_info_.addValue(QETInformation::ELMT_LABEL, label_);
		new_info_.addValue(QETInformation::ELMT_FORMULA, label_);
		new_info_.remove(QETInformation::ELMT_FORMULA_ID);
	}
	if (new_info_ != old_info_) {
			//It goes where the block is, whatever strip the label names
		(new ChangeElementInformationCommand(symbol, old_info_, new_info_, undo_))
				->setStaysInStrip();
	}
	new JoinTerminalsCommand(strip_, head, {symbol->realTerminal()}, undo_);
	return undo_;
}

/**
 * @brief JoinTerminalDialog::chosen
 * @return the terminal chosen in the list, null when there is none
 */
QSharedPointer<RealTerminal> JoinTerminalDialog::chosen() const
{
	const auto *item_ = m_list->currentItem();
	return item_ ? m_candidates.value(item_->data(0, Qt::UserRole).toInt())
				 : QSharedPointer<RealTerminal>();
}

/**
 * @brief JoinTerminalDialog::command
 * Joined terminals being one circuit, the wires of the symbol and of the
 * block may carry different numbers: the user is asked which one to keep,
 * and it is given in the same step.
 * @return the undo command of what is chosen in the dialog, or nullptr;
 * also when the user cancelled that question
 */
QUndoCommand *JoinTerminalDialog::command() const
{
	const auto head_ = chosen();
	QETProject *project_ = m_symbol && m_symbol->diagram()
			? m_symbol->diagram()->project() : nullptr;
	BridgeManager::JoinedNumber number_;
	if (head_ && !BridgeManager::chooseJoinedNumber(project_,
			{head_->element(), m_symbol.data()}, &number_, parentWidget(),
			BridgeManager::Joint::OneTerminal)) {
		return nullptr;
	}
	QUndoCommand *undo_ = join(m_symbol.data(), head_, m_points->text(),
							   m_take_label->isChecked());
	BridgeManager::giveJoinedNumber(number_, undo_);
	return undo_;
}

void JoinTerminalDialog::fill()
{
	m_list->clear();
	const QString filter_ = m_filter->text().trimmed();
	bool several_levels_ = false;
	for (int i = 0 ; i < m_candidates.size() ; ++i)
	{
		const auto &head_ = m_candidates.at(i);
		const TerminalStrip *strip_ = head_ ? head_->parentStrip() : nullptr;
		if (!strip_) {
			continue;
		}
		QStringList places_;
		for (const auto &drawing_ : drawingsOf(head_)) {
			places_ << drawing_->Xref();
		}
			//The levels of one terminal block usually share its label
		const auto block_ = head_->physicalTerminal();
		const bool levels_ = block_ && block_->levelCount() > 1;
		several_levels_ = several_levels_ || levels_;
		const QStringList cells_{strip_->name(), head_->label(),
				places_.join(QStringLiteral(", ")),
				pointsText(takenPoints(head_)),
				levels_ ? QString::number(head_->stage()) : QString()};
		if (!filter_.isEmpty()
			&& !cells_.at(0).contains(filter_, Qt::CaseInsensitive)
			&& !cells_.at(1).contains(filter_, Qt::CaseInsensitive)) {
			continue;
		}
		auto *item_ = new QTreeWidgetItem(m_list, cells_);
		item_->setData(0, Qt::UserRole, i);
	}
	m_list->setColumnHidden(4, !several_levels_);
	for (int column_ = 0 ; column_ < m_list->columnCount() ; ++column_) {
		m_list->resizeColumnToContents(column_);
	}
	m_list->setCurrentItem(m_list->topLevelItem(0));
	chosenChanged();
}

/**
 * @brief JoinTerminalDialog::chosenChanged
 * Propose the clamping points still free of the chosen block; the ones
 * the symbol names already are kept
 */
void JoinTerminalDialog::chosenChanged()
{
	const auto head_ = chosen();
	m_too_few_for.clear();
	if (head_ && m_symbol)
	{
		const QString own_ = m_symbol->elementInformations().value(
				RealTerminal::clampingPointsInfoKey()).toString();
		if (!own_.isEmpty()) {
			m_points->setText(own_);
		}
		else
		{
			bool enough_ = false;
			m_points->setText(pointsText(
					proposedPoints(m_symbol, head_, &enough_)));
			if (!enough_) {
				//: %1 is a list of numbers such as "1,2"
				m_too_few_for = tr(
						"This block has fewer free clamping points than this "
						"symbol has connection points. Taken: %1.").arg(
						pointsText(takenPoints(head_)));
				m_too_few_points = m_points->text();
			}
		}
	}
	updateOk();
}

/**
 * @brief JoinTerminalDialog::updateNote
 * Say what is wrong with the clamping points in the field: the block has
 * too few left, or some are taken already
 */
void JoinTerminalDialog::updateNote()
{
	m_note->clear();
	const auto head_ = chosen();
	if (!head_ || !m_symbol) {
		return;
	}
		//One a wire lands on is taken; one of a symbol with no wire yet
		//may stay free of wires
	const QVector<int> wired_ = usedPoints(head_).wired;
	QVector<int> taken_, waiting_;
	for (int point_ : takenTwice(m_symbol, head_, m_points->text())) {
		(wired_.contains(point_) ? taken_ : waiting_) << point_;
	}
	QStringList notes_;
	if (!m_too_few_for.isEmpty() && m_points->text() == m_too_few_points) {
		notes_ << m_too_few_for;
	} else if (!taken_.isEmpty()) {
		//: %1 is a list of numbers such as "1,2"
		notes_ << tr("Already taken in this block: clamping points %1.")
				  .arg(pointsText(taken_));
	}
	if (!waiting_.isEmpty()) {
		//: %1 is a list of numbers such as "1,2"
		notes_ << tr("Also named by a symbol of this block that has no wire "
					 "yet: clamping points %1.").arg(pointsText(waiting_));
	}
	m_note->setText(notes_.join(QLatin1Char(' ')));
}

void JoinTerminalDialog::updateOk()
{
	updateNote();
	const QString points_ = m_points->text().trimmed();
	m_ok->setEnabled(chosen()
			&& (points_.isEmpty()
				|| !RealTerminal::parseClampingPoints(points_).isEmpty()));
}
