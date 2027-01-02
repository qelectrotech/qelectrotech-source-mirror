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
#include "terminalstripautoimport.h"
#include <TerminalStrip/UndoCommand/jointerminalscommand.h>

#include <diagram.h>
#include <duplicatelabels.h>
#include <elementprovider.h>
#include <qetgraphicsitem/structureboxitem.h>
#include <qetgraphicsitem/terminalelement.h>
#include <qetinformation.h>
#include <qetproject.h>
#include <utils/qetutils.h>
#include <utils/qetsettings.h>
#include "UndoCommand/addterminalstripcommand.h"
#include "UndoCommand/addterminaltostripcommand.h"
#include "UndoCommand/changeterminallevel.h"
#include "UndoCommand/groupterminalscommand.h"
#include "UndoCommand/sortterminalstripcommand.h"
#include "UndoCommand/terminalsfollowlabelcommand.h"
#include "../undocommand/changeelementinformationcommand.h"
#include "physicalterminal.h"
#include "realterminal.h"
#include "terminalstrip.h"

#include <QApplication>
#include <QHash>
#include <QMap>
#include <QSet>
#include <QUndoStack>

#include <algorithm>

namespace
{
	/**
	 * Terminals going to one strip : a label prefix plus the plant and
	 * the location of the terminals (RealTerminal::placeOf() : typed on
	 * them, or their structure box's or folio's when the project says
	 * so). A plant or location set this way must match the strip
	 * exactly, an empty one accepts
	 * every strip of the same name (in most projects the plant and the
	 * location live on the strip, not on the terminals).
	 */
	struct StripGroup
	{
		QVector<QSharedPointer<RealTerminal>> free_terminals;
		QVector<QPair<QSharedPointer<RealTerminal>, TerminalStrip *>> placed_terminals;
		QString name, plant, location;
			//One of them, for stripAround()
		Element *element = nullptr;
	};

		//An empty plant is saved and read back as "=" and an empty
		//location as "+" (the placeholders of the title block) : all
		//three spellings mean "no plant" / "no location"
	QString normalizedPlant(const QString &plant_)
	{
		const auto value_ = plant_.trimmed();
		return (value_.isEmpty() || value_ == QLatin1String("="))
				? QString() : value_;
	}

	QString normalizedLocation(const QString &location_)
	{
		const auto value_ = location_.trimmed();
		return (value_.isEmpty() || value_ == QLatin1String("+"))
				? QString() : value_;
	}

	QString groupKey(const QString &name, const QString &plant, const QString &location) {
		return name + QChar(0x1f) + plant + QChar(0x1f) + location;
	}

	/**
	 * @brief stripOf
	 * The strip of the group : same name, and same plant and location
	 * when the terminals carry some. Empty plant and location on the
	 * terminals mean "no opinion" : any strip of the name is reused,
	 * the one already holding terminals winning over an empty one.
	 * @return the strip to work on, null when none has to exist yet.
	 */
	TerminalStrip *stripOf(QETProject *project, const QString &name,
						   const QString &plant, const QString &location)
	{
		const bool strict_ = !plant.isEmpty() || !location.isEmpty();
		TerminalStrip *best_ = nullptr;
		int best_score_ = -1;
		for (auto strip_ : project->terminalStrip())
		{
			if (!strip_ || strip_->name() != name) {
				continue;
			}
			const bool same_ =
				normalizedPlant(strip_->installation()) == plant &&
				normalizedLocation(strip_->location())  == location;
			if (strict_ && !same_) {
				continue;
			}
				//Same plant and location first, then the strip already
				//holding terminals over an empty one
			const int score_ = (same_ ? 4 : 0)
					+ (strip_->realTerminals().isEmpty() ? 0 : 1);
			if (score_ > best_score_) {
				best_ = strip_;
				best_score_ = score_;
			}
		}
		return best_;
	}

	QString withoutSign(const QString &text, QLatin1Char sign)
	{
		const auto value_ = text.trimmed();
		return value_.startsWith(sign) ? value_.mid(1).trimmed() : value_;
	}

	/**
	 * @brief stripAround
	 * The strip for a terminal being labelled: the name whatever its case
	 * and sign, as the Label and part window counts its numbers. One that
	 * holds terminals of another place only is another strip.
	 * @param taken : for the import, which chooses the strips of all its
	 * groups before it fills them: the ones chosen so far. A strip of
	 * another plant or location is then none for the terminals it holds.
	 * @param own_place_only : an empty strip only when it has the very
	 * plant and location of the terminals
	 * @return null when none has to exist yet.
	 */
	TerminalStrip *stripAround(Element *element, const QString &name,
							   const QString &plant, const QString &location,
							   const QSet<TerminalStrip *> *taken = nullptr,
							   bool own_place_only = false)
	{
		const auto wanted_ = withoutSign(name, QLatin1Char('-'));
		const auto here_ = DuplicateLabels::place(element);
		TerminalStrip *best_ = nullptr;
		int best_score_ = 0;
		for (auto strip_ : element->diagram()->project()->terminalStrip())
		{
			if (!strip_ || withoutSign(strip_->name(), QLatin1Char('-'))
					.compare(wanted_, Qt::CaseInsensitive) != 0) {
				continue;
			}
			const auto strip_plant_ = withoutSign(strip_->installation(), QLatin1Char('='));
			const auto strip_location_ = withoutSign(strip_->location(), QLatin1Char('+'));
			const bool same_ = strip_plant_ == withoutSign(plant, QLatin1Char('='))
					&& strip_location_ == withoutSign(location, QLatin1Char('+'));
			const bool placeless_ = strip_plant_.isEmpty() && strip_location_.isEmpty();
			const auto terminals_ = strip_->realTerminals();
			bool holds_ = false, elsewhere_ = false;
			for (const auto &terminal_ : terminals_) {
				if (!terminal_ || !terminal_->element()) {
					continue;
				}
				(DuplicateLabels::place(terminal_->element()) == here_ ? holds_ : elsewhere_) = true;
			}
			if (taken && holds_ && !same_ && !placeless_
				&& !(plant.isEmpty() && location.isEmpty())) {
				continue;
			}
				//One without terminals is taken by its own place, and once
			if (!holds_ && (elsewhere_ || (taken && taken->contains(strip_))
							|| (own_place_only && !same_)
							|| !(same_ || placeless_ || here_.isEmpty()))) {
				continue;
			}
			const int score_ = 1 + (holds_ ? 4 : 0) + (same_ ? 2 : 0)
					+ (strip_->name() == name ? 1 : 0);
			if (score_ > best_score_) {
				best_ = strip_;
				best_score_ = score_;
			}
		}
		return best_;
	}

	/**
	 * @brief isStripOfName
	 * @return true if a label naming the strip @a name names the one called @a strip:
	 * with the terminals joining their strip when placed, whatever its
	 * case and sign, as stripAround() finds it
	 */
	bool isStripOfName(const QString &strip, const QString &name)
	{
		return strip == name
				|| (QetSettings::terminalsJoinStripOfLabel()
					&& withoutSign(strip, QLatin1Char('-')).compare(
						withoutSign(name, QLatin1Char('-')), Qt::CaseInsensitive) == 0);
	}

	/**
	 * @brief toStripsOfLabels
	 * @return the command, not done yet, putting each of @a elements_ in
	 * the strip its label names, made when there is none; null when each
	 * is in a strip of that name
	 */
	std::unique_ptr<QUndoCommand> toStripsOfLabels(
			QList<TerminalElement *> elements_, QUndoCommand *parent)
	{
			//The order they come in at the end of a strip
		std::sort(elements_.begin(), elements_.end(),
				  [](TerminalElement *a_, TerminalElement *b_) {
				//"-X1:10" comes after "X1:9"
			const auto label_a_ = withoutSign(a_->realTerminal()->label(), QLatin1Char('-'));
			const auto label_b_ = withoutSign(b_->realTerminal()->label(), QLatin1Char('-'));
			if (QETUtils::naturalLessThan(label_a_, label_b_)) return true;
			if (QETUtils::naturalLessThan(label_b_, label_a_)) return false;
			return a_->uuid() < b_->uuid();
		});

		auto project_ = elements_.first()->diagram()->project();
		auto command_ = std::make_unique<TerminalsFollowLabelCommand>(project_, parent);
		const bool as_placed_ = QetSettings::terminalsJoinStripOfLabel();
			//The empty strips chosen so far, each for the place of the first
			//terminal to go in it
		QHash<TerminalStrip *, QString> chosen_;
			//The names of the strips made so far at each place: -X1 is the
			//strip of X1:4 here too, as it is once the strip is there
		QHash<QStringList, QStringList> made_;
		for (auto element_ : std::as_const(elements_))
		{
			const auto real_ = element_->realTerminal();
			const auto name_ = TerminalStripAutoImport::stripNameForLabel(real_->label());
			const auto old_strip_ = real_->parentStrip();
			if (old_strip_ && old_strip_->name() == name_) {
				continue;
			}
				//A terminal without a place of its own keeps that of its strip,
				//as long as no strip of the name is elsewhere only
			auto place_ = RealTerminal::placeOf(element_);
			if (as_placed_) {
				const auto around_ = StructureBoxItem::placeOf(element_);
				place_ = {around_.plant, around_.location};
			}
			auto plant_ = normalizedPlant(place_.first);
			auto location_ = normalizedLocation(place_.second);
			const QString here_ = as_placed_ ? DuplicateLabels::place(element_) : QString();
				//The strip a terminal placed with this label would go in
			const auto find_ = [&]() -> TerminalStrip * {
				if (!as_placed_) {
					return stripOf(project_, name_, plant_, location_);
				}
				auto found_ = stripAround(element_, name_, plant_, location_);
				return found_ && chosen_.value(found_, here_) != here_
						? nullptr : found_;
			};
			auto strip_ = find_();
			if (plant_.isEmpty() && location_.isEmpty() && old_strip_)
			{
				plant_ = normalizedPlant(old_strip_->installation());
				location_ = normalizedLocation(old_strip_->location());
				if (auto near_ = find_()) {
					strip_ = near_;
				}
			}
			if (strip_ && strip_ == old_strip_) {
				continue;
			}
			if (!strip_) {
				QStringList &names_ = made_[{plant_, location_, here_}];
				auto known_ = std::find_if(names_.cbegin(), names_.cend(),
						[&name_](const QString &made_name_) {
					return isStripOfName(made_name_, name_);
				});
				if (known_ == names_.cend()) {
					names_ << name_;
					known_ = std::prev(names_.cend());
				}
				strip_ = command_->madeStrip(plant_, location_, *known_, here_);
			}
			else if (strip_->realTerminals().isEmpty() && !chosen_.contains(strip_)) {
				chosen_.insert(strip_, here_);
			}
			command_->append(real_, strip_);
		}
		if (command_->isEmpty()) {
			return nullptr;
		}
		return command_;
	}
}

/**
 * @brief TerminalStripAutoImport::importFreeTerminals
 * Put the terminals of @a project in the strip named after their label
 * prefix ("X1:2" goes to the strip "X1"), creating the strip when it
 * does not exist yet. The whole run is one undoable step.
 *
 * @a move_placed picks the action : false only places free terminals,
 * placed ones are never touched. True also moves a placed terminal
 * whose label prefix or plant and location no longer match its strip.
 *
 * A terminal added to a strip which exists goes to its place in the
 * order, the terminals already there keep theirs. Only a strip created
 * by the run itself is sorted, and with @a resort_existing the others
 * too -- the way the plan
 * is drawn : folio by folio, then left to right (see
 * SortTerminalStripCommand::planOrderLessThan), or by label when
 * QetSettings::stripSortedByLabel() is on (see
 * SortTerminalStripCommand::labelOrderLessThan).
 */
/**
 * @brief groupByStages
 * The stages of a block are one after the other (2, 1, 0 or 0, 1, 2):
 * the terminals of a strip whose stages continue one another and which
 * are multi-level belong to the same block. This is the recognition the
 * terminal page does when a stage is set, here for every strip of the
 * project -- a terminal which an import action has just put into a
 * strip comes out grouped with the block its stage belongs to.
 * Pushes one command per block it joins, as one undoable step.
 * @return the number of terminals joined to a block
 */
static int groupByStages(QETProject *project)
{
	if (!project) {
		return 0;
	}

		//First work out the joins without touching the project: the
		//stages of a block stay one after the other, so "inside the
		//block" is "between its lowest and its highest stage"
	struct Join
	{
		TerminalStrip *strip{nullptr};
		QSharedPointer<PhysicalTerminal> receiver;
		QVector<QSharedPointer<RealTerminal>> add;
	};
	QVector<Join> joins;

	for (auto strip_ : project->terminalStrip())
	{
		if (!strip_) {
			continue;
		}
		QSharedPointer<PhysicalTerminal> open_;
		int min_ = 0, max_ = 0;
			//The stage of the terminal before, in the strip: a level
			//joins only the one standing next to it -- a foot after a
			//block which ends with its highest level is no level of it
		int last_ = 0;

		for (const auto &real_ : strip_->realTerminals())
		{
			if (!real_ || !real_->element()) {
				open_.clear();
				continue;
			}
			const bool multi_ = real_->element()->elementData().terminalForm()
					== ElementData::TFormMultiLevel;
			if (!multi_) {
				open_.clear();
				continue;
			}
			const int stage_ = real_->stage();

			if (open_ && open_ == real_->physicalTerminal()) {
					//Walking through a block which is one already
				min_ = qMin(min_, stage_);
				max_ = qMax(max_, stage_);
				last_ = stage_;
				continue;
			}
			if (open_) {
				const bool within_ = stage_ >= min_ && stage_ <= max_;
				if (!within_ && qAbs(stage_ - last_) == 1
					&& (stage_ == min_ - 1 || stage_ == max_ + 1)) {
					joins.append({strip_, open_, {real_}});
					min_ = qMin(min_, stage_);
					max_ = qMax(max_, stage_);
					last_ = stage_;
					continue;
				}
			}
				//This terminal starts the block of its own
			open_ = real_->physicalTerminal();
			min_ = max_ = stage_;
			last_ = stage_;
		}
	}

	if (joins.isEmpty()) {
		return 0;
	}

	auto undo_ = project->undoStack();
	undo_->beginMacro(QCoreApplication::translate("TerminalStripAutoImport",
												  "Group the terminals by their stages"));
	for (const auto &join_ : std::as_const(joins)) {
		undo_->push(new GroupTerminalsCommand(join_.strip, join_.receiver, join_.add));
			//The stages of a block lie foot first -- the same order the
			//terminal page gives them when it sets a stage
		for (const auto &real_ : join_.add) {
			undo_->push(new ChangeTerminalLevel(join_.strip, real_, real_->stage()));
		}
	}
	undo_->endMacro();
	return joins.size();
}

namespace {
		//Where a terminal goes in a strip which exists: before the first
		//block which comes after it in the order chosen in the settings.
		//The blocks already there keep their order -- only the terminal
		//which comes in is placed.
	int orderedIndexIn(TerminalStrip *strip, const QSharedPointer<RealTerminal> &real_)
	{
		const auto less_than_ = QetSettings::stripSortedByLabel()
				? &SortTerminalStripCommand::labelOrderLessThan
				: &SortTerminalStripCommand::planOrderLessThan;
		int index_ = 0;
		for (const auto &physical_ : strip->physicalTerminal())
		{
				//The block holding the terminal itself is not a place
				//for it to go to: it is the one it is leaving, and
				//counting it would put the terminal behind itself
			if (physical_->realTerminals().contains(real_)) {
				continue;
			}
			QSharedPointer<RealTerminal> first_;
			for (const auto &level_ : physical_->realTerminals()) {
				if (level_ && level_->element()) {
					first_ = level_;
					break;
				}
			}
			if (!first_ && physical_->realTerminalCount()) {
				first_ = physical_->realTerminals().constFirst();
			}
			if (less_than_(real_, first_)) {
				return index_;
			}
			++index_;
		}
		return index_;
	}
}

namespace {
	bool isMultiLevel(const QSharedPointer<RealTerminal> &real_)
	{
		return real_ && real_->element()
				&& real_->element()->elementData().terminalForm()
						== ElementData::TFormMultiLevel;
	}

		//The multi-level terminals of reals_ grouped into blocks by the
		//rule of groupByStages(), whatever block they stand in now. Any
		//other terminal ends a block and is in none of those returned.
	QVector<QVector<QSharedPointer<RealTerminal>>> blocksByStages(
			const QVector<QSharedPointer<RealTerminal>> &reals_)
	{
		QVector<QVector<QSharedPointer<RealTerminal>>> blocks_;
		QVector<QSharedPointer<RealTerminal>> open_;
		int min_ = 0, max_ = 0, last_ = 0;
		bool have_ = false;
		for (const auto &real_ : reals_)
		{
			if (!isMultiLevel(real_)) {
				if (!open_.isEmpty()) {
					blocks_.append(open_);
					open_.clear();
				}
				have_ = false;
				continue;
			}
			const int stage_ = real_->stage();
			if (have_) {
				const bool within_ = stage_ >= min_ && stage_ <= max_;
				if (!within_ && qAbs(stage_ - last_) == 1
					&& (stage_ == min_ - 1 || stage_ == max_ + 1)) {
					open_.append(real_);
					min_ = qMin(min_, stage_);
					max_ = qMax(max_, stage_);
					last_ = stage_;
					continue;
				}
			}
			if (!open_.isEmpty()) {
				blocks_.append(open_);
			}
			open_ = {real_};
			min_ = max_ = last_ = stage_;
			have_ = true;
		}
		if (!open_.isEmpty()) {
			blocks_.append(open_);
		}
			//The levels of a block stand foot first -- the order a
			//strip this action creates gets them in (see
			//PhysicalTerminal::sortByStage)
		for (auto &block_ : blocks_) {
			std::stable_sort(block_.begin(), block_.end(),
					[](const QSharedPointer<RealTerminal> &a_,
					   const QSharedPointer<RealTerminal> &b_) {
				return a_->stage() < b_->stage();
			});
		}
		return blocks_;
	}
}

TerminalStripAutoImport::ImportResult TerminalStripAutoImport::importFreeTerminals(
	QETProject *project, bool move_placed, bool resort_existing)
{
	if (!project) {
		return ImportResult{};
	}

		//Group every real terminal of the project, the free ones and
		//the ones already in a strip alike
	QMap<QString, StripGroup> groups_;
	const bool around_ = QetSettings::terminalsJoinStripOfLabel();
	const auto collect_ = [&groups_, around_](const QSharedPointer<RealTerminal> &real_,
									 TerminalStrip *current_)
	{
		if (!real_ || !real_->element()) {
			return;		//Spare terminals (no element) are left alone
		}
		const auto name_ = stripNameForLabel(real_->label());
		if (name_.isEmpty()) {
			return;
		}
			//The terminals placed in the strip they are counted in stay there
		if (around_) {
			auto *element_ = real_->element();
			auto &group_ = groups_[groupKey(withoutSign(name_, QLatin1Char('-')).toCaseFolded(),
											DuplicateLabels::place(element_), QString())];
			if (!group_.element) {
				const auto box_place_ = StructureBoxItem::placeOf(element_);
				group_.element = element_;
				group_.name = name_;
				group_.plant = normalizedPlant(box_place_.plant);
				group_.location = normalizedLocation(box_place_.location);
			}
			if (current_) {
				group_.placed_terminals.append({real_, current_});
			} else {
				group_.free_terminals.append(real_);
			}
			return;
		}
			//Where the terminal is, as its label shows it : its own plant
			//and location, or those of its structure box or folio when
			//the project says so
		const auto place_ = RealTerminal::placeOf(real_->element());
		const auto plant_ = normalizedPlant(place_.first);
		const auto location_ = normalizedLocation(place_.second);

		auto &group_ = groups_[groupKey(name_, plant_, location_)];
		group_.name = name_;
		group_.plant = plant_;
		group_.location = location_;
		if (current_) {
			group_.placed_terminals.append({real_, current_});
		} else {
			group_.free_terminals.append(real_);
		}
	};

	const ElementProvider provider(project);
	for (auto terminal_ : provider.freeTerminalBlocks()) {
		if (terminal_) {
			collect_(terminal_->realTerminal(), nullptr);
		}
	}
	for (auto strip_ : project->terminalStrip())
	{
		if (!strip_) {
			continue;
		}
		for (const auto &real_ : strip_->realTerminals()) {
			collect_(real_, strip_);
		}
	}
	if (groups_.isEmpty()) {
		return ImportResult{};
	}

	for (auto it_ = groups_.begin(); it_ != groups_.end(); ++it_)
	{
			//The order chosen in the settings : by default the plan
			//order, folio by folio then left to right, so the strip comes
			//out the way the plan is drawn ("N" and "PE" stay where they
			//are on the sheet), or label by label when the user asked
			//for it. SortTerminalStripCommand, pushed below for a strip
			//this run creates, sorts with the same rule and cannot undo it.
		const bool by_label_ = QetSettings::stripSortedByLabel();
		auto by_plan_ = [by_label_](const QSharedPointer<RealTerminal> &a_,
									const QSharedPointer<RealTerminal> &b_) {
			return by_label_ ? SortTerminalStripCommand::labelOrderLessThan(a_, b_)
							 : SortTerminalStripCommand::planOrderLessThan(a_, b_);
		};
		std::sort(it_.value().free_terminals.begin(),
				  it_.value().free_terminals.end(), by_plan_);
		std::sort(it_.value().placed_terminals.begin(),
				  it_.value().placed_terminals.end(),
				  [&by_plan_](const auto &a_, const auto &b_) {
			return by_plan_(a_.first, b_.first);
		});
	}

	auto names_ = groups_.keys();
	std::sort(names_.begin(), names_.end(), QETUtils::naturalLessThan);

		//First phase : work out what has to change, without touching the
		//project. When there is nothing to do, nothing is pushed : no
		//undo step is recorded and the project stays untouched.
	struct Plan
	{
		const StripGroup *group{nullptr};
		TerminalStrip    *strip{nullptr};	//Target strip, null : to create
	};
	QVector<Plan> plans;
		//The strips terminals are counted in: each empty one goes first to
		//the terminals of its own plant and location
	QSet<TerminalStrip *> taken_;
	QHash<const StripGroup *, TerminalStrip *> around_strips_;
	for (const bool own_place_ : {true, false})
	{
		for (const auto &key_ : std::as_const(names_))
		{
			const auto &group_ = groups_[key_];
			if (!group_.element || around_strips_.contains(&group_)
				|| (group_.free_terminals.isEmpty() && !move_placed)) {
				continue;
			}
			if (auto strip_ = stripAround(group_.element, group_.name, group_.plant,
										  group_.location, &taken_, own_place_)) {
				around_strips_.insert(&group_, strip_);
				taken_.insert(strip_);
			}
		}
	}

	for (const auto &key_ : std::as_const(names_))
	{
		auto &group_ = groups_[key_];
		Plan plan_;
		plan_.group = &group_;
		plan_.strip = group_.element
				? around_strips_.value(&group_)
				: stripOf(project, group_.name, group_.plant, group_.location);

			//Free terminals always, placed ones only when the action
			//is allowed to re-group them
		bool changed_ = !group_.free_terminals.isEmpty();
		if (move_placed) {
			for (const auto &entry_ : std::as_const(group_.placed_terminals)) {
				changed_ = changed_ || entry_.second != plan_.strip;
			}
		}
		if (changed_) {
			plans.append(plan_);
		}
	}
	if (plans.isEmpty() && !resort_existing) {
			//Nothing to assign: the stages may still say that some of
			//the terminals of a strip belong to one block. A reader who
			//asked for the strips to be sorted goes on for that alone.
		groupByStages(project);
		return ImportResult{};
	}

		//Second phase : the changes, as one undoable step
	int added_ = 0, moved_ = 0, created_strips_ = 0;
	int sorted_ = 0;
	QVector<TerminalStrip *> touched_strips_;
	auto undo_ = project->undoStack();
	undo_->beginMacro(move_placed
		? QCoreApplication::translate("TerminalStripAutoImport",
									  "Re-group all terminals")
		: QCoreApplication::translate("TerminalStripAutoImport",
									  "Assign free terminals"));

	for (const auto &plan_ : std::as_const(plans))
	{
		const auto &group_ = *plan_.group;

		bool created_ = false;
		auto strip_ = plan_.strip;
		if (!strip_) {
			strip_ = project->newTerminalStrip(
				group_.plant, group_.location, group_.name);
			undo_->push(new AddTerminalStripCommand(strip_, project));
			++created_strips_;
			created_ = true;
		}

		if (!group_.free_terminals.isEmpty()) {
				//Joined by label below, once sorted
			if (created_) {
				auto add_ = new AddTerminalToStripCommand(
							group_.free_terminals, strip_);
				add_->setJoinByLabel(false);
				undo_->push(add_);
			} else {
					//A strip which exists: each terminal goes to its place
					//in the drawing, computed as it is put in so that the
					//ones put in before it are already there
				for (const auto &real_ : std::as_const(group_.free_terminals)) {
					auto add_ = new AddTerminalToStripCommand(real_, strip_);
					add_->setJoinByLabel(false);
					add_->setPosition(orderedIndexIn(strip_, real_));
					undo_->push(add_);
				}
			}
			added_ += group_.free_terminals.size();
			if (!touched_strips_.contains(strip_)) {
				touched_strips_.append(strip_);
			}
		}
			//A terminal whose label prefix or plant and location no
			//longer match its strip moves to the right one, but only
			//when the action is allowed to re-group placed terminals
		if (move_placed)
		{
			for (const auto &entry_ : std::as_const(group_.placed_terminals))
			{
				if (entry_.second == strip_) {
					continue;
				}
				auto move_ = new MoveTerminalCommand(
					entry_.first->physicalTerminal(), entry_.second, strip_);
				move_->setJoinByLabel(false);
				move_->setPosition(orderedIndexIn(strip_, entry_.first));
				undo_->push(move_);
				++moved_;
				if (!touched_strips_.contains(strip_)) {
					touched_strips_.append(strip_);
				}
			}
		}
			//A strip just created is sorted, a strip already known
			//keeps the order its user gave it
		if (created_) {
			undo_->push(new SortTerminalStripCommand(strip_));
		}
	}

		//The strips which already existed keep the order their user
		//gave them -- unless he asked for them to be sorted too, which
		//is what puts a terminal moved into such a strip where its
		//place in the drawing says. Sorted before the stages are
		//grouped, so that the grouping works on the sorted order.
	if (resort_existing)
	{
		const bool by_label_ = QetSettings::stripSortedByLabel();
		auto by_plan_ = [by_label_](const QSharedPointer<RealTerminal> &a_,
									const QSharedPointer<RealTerminal> &b_) {
			return by_label_ ? SortTerminalStripCommand::labelOrderLessThan(a_, b_)
							 : SortTerminalStripCommand::planOrderLessThan(a_, b_);
		};
		for (auto strip_ : project->terminalStrip())
		{
			if (!strip_ || strip_->realTerminals().isEmpty()) {
				continue;
			}
			auto reals_ = strip_->realTerminals();
			std::sort(reals_.begin(), reals_.end(), by_plan_);

				//The stages are read while the levels still stand in the
				//blocks the user has: they say which levels belong
				//together
			QVector<QPair<QSharedPointer<RealTerminal>, int>> stages_;
			for (const auto &real_ : std::as_const(reals_)) {
				if (isMultiLevel(real_)) {
					stages_.append({real_, real_->stage()});
				}
			}

				//A block without a multi-level terminal stays the block
				//its user made. One with such a terminal is taken apart:
				//its levels are grouped by their stages, the others
				//stand alone
			auto blocks_ = blocksByStages(reals_);
			for (const auto &physical_ : strip_->physicalTerminal())
			{
				const auto levels_ = physical_->realTerminals();
				if (std::none_of(levels_.cbegin(), levels_.cend(),
								 isMultiLevel)) {
					blocks_.append(levels_);
					continue;
				}
				for (const auto &real_ : levels_) {
					if (!isMultiLevel(real_)) {
						blocks_.append({real_});
					}
				}
			}

				//A block stands where its first terminal in the order is
			const auto first_of_ = [&by_plan_](
					const QVector<QSharedPointer<RealTerminal>> &block_) {
				return *std::min_element(block_.cbegin(), block_.cend(),
										 by_plan_);
			};
			blocks_.removeIf([](const auto &block_) {
				return block_.isEmpty();
			});
			std::stable_sort(blocks_.begin(), blocks_.end(),
					[&by_plan_, &first_of_](const auto &a_, const auto &b_) {
				return by_plan_(first_of_(a_), first_of_(b_));
			});
			undo_->push(new ResortStripCommand(strip_, blocks_, stages_));
			++sorted_;
			if (!touched_strips_.contains(strip_)) {
				touched_strips_.append(strip_);
			}
		}
	}

		//Terminals with the same label are one terminal drawn on several
		//folios, when the project says so (issue #2136)
		//The strips that took terminals only: the others stay as their
		//user left them. Before the stages are grouped: a level of a
		//bigger block is no further drawing of another
	if (project->terminalsJoinByLabel()) {
		for (TerminalStrip *strip_ : std::as_const(touched_strips_)) {
			JoinTerminalsCommand::pushSameLabelJoins(strip_, undo_,
					QApplication::activeWindow());
		}
	}

		//The terminals an import has just put together come out
		//grouped when their stages say they are one block
	groupByStages(project);

	undo_->endMacro();
	ImportResult result_;
	result_.terminals = added_ + moved_;
	result_.strips = created_strips_;
	result_.sorted = sorted_;
	return result_;
}

bool TerminalStripAutoImport::namesStrip(TerminalElement *element, const QString &label)
{
	if (!element || !element->diagram()) {
		return false;
	}
	const auto real_ = element->realTerminal();
	if (!real_ || real_->parentStrip()) {
		return false;
	}
	const auto label_ = label.trimmed().isEmpty() ? real_->label() : label;
	return label_.contains(QLatin1Char(':')) && !stripNameForLabel(label_).isEmpty();
}

bool TerminalStripAutoImport::addToStripOfLabel(TerminalElement *element)
{
	if (!namesStrip(element)) {
		return false;
	}
	const auto real_ = element->realTerminal();
	const auto name_ = stripNameForLabel(real_->label());
	auto project_ = element->diagram()->project();
	const auto place_ = StructureBoxItem::placeOf(element);
	const auto plant_ = normalizedPlant(place_.plant);
	const auto location_ = normalizedLocation(place_.location);
	auto undo_ = project_->undoStack();
	auto strip_ = stripAround(element, name_, plant_, location_);
	if (!strip_) {
		strip_ = project_->newTerminalStrip(plant_, location_, name_);
		undo_->push(new AddTerminalStripCommand(strip_, project_));
	}
	auto add_ = new AddTerminalToStripCommand(real_, strip_);
	add_->setJoinByLabel(project_->terminalsJoinByLabel());
		//Joined with one that has another wire number, which one stays
	add_->askForNumbers(QApplication::activeWindow());
	undo_->push(add_);
	return true;
}

std::unique_ptr<QUndoCommand> TerminalStripAutoImport::followLabels(
		const QHash<Element *, QString> &old_labels)
{
	if (!QetSettings::terminalLabelNamesStrip()) {
		return nullptr;
	}
	QList<TerminalElement *> elements_;
	for (auto it = old_labels.cbegin() ; it != old_labels.cend() ; ++it)
	{
		auto element_ = qobject_cast<TerminalElement *>(it.key());
		if (!element_ || !element_->diagram() || !element_->realTerminal()) {
			continue;
		}
		const auto label_ = element_->realTerminal()->label();
		if (!label_.contains(QLatin1Char(':'))
			|| stripNameForLabel(label_).isEmpty()) {
			continue;
		}
			//A terminal put by hand in a strip its label does not name
			//stays there while the label goes on naming the same one
		if (it.value().contains(QLatin1Char(':'))
			&& stripNameForLabel(it.value()) == stripNameForLabel(label_)) {
			continue;
		}
		elements_.append(element_);
	}
	if (elements_.isEmpty()) {
		return nullptr;
	}
	return toStripsOfLabels(elements_, nullptr);
}

void TerminalStripAutoImport::addToStripsOfLabels(
		const QList<Element *> &elements, QUndoCommand *parent)
{
	QList<TerminalElement *> elements_;
	for (auto element_ : elements)
	{
		auto terminal_ = qobject_cast<TerminalElement *>(element_);
		if (!terminal_ || !terminal_->diagram() || !terminal_->realTerminal()
			|| terminal_->realTerminal()->parentStrip()) {
			continue;
		}
		const auto label_ = terminal_->realTerminal()->label();
		if (label_.contains(QLatin1Char(':'))
			&& !stripNameForLabel(label_).isEmpty()) {
			elements_.append(terminal_);
		}
	}
	if (!elements_.isEmpty()) {
			//Its parent has it
		toStripsOfLabels(elements_, parent).release();
	}
}

QHash<RealTerminal *, QString> TerminalStripAutoImport::labelsFollowStrip(
		const QVector<QSharedPointer<RealTerminal>> &terminals,
		TerminalStrip *strip, const QString &old_name, QUndoCommand *parent)
{
	if (!strip || strip->name().isEmpty()
		|| !QetSettings::terminalLabelNamesStrip()) {
		return {};
	}
	QHash<RealTerminal *, QString> changed_;
	const auto label_key_ = QETInformation::ELMT_LABEL;
	for (const auto &terminal_ : terminals)
	{
		const auto label_ = terminal_->label().trimmed();
		const auto name_ = stripNameForLabel(label_);
		if (!label_.contains(QLatin1Char(':')) || name_.isEmpty()
			|| name_ == strip->name()
			|| isStripOfName(old_name.isEmpty() ? strip->name() : old_name,
							 name_) == old_name.isEmpty()) {
			continue;
		}
			//Renamed, its terminals take the name as it is written; those
			//which left the sign out still do
		const bool as_written_ = old_name.isEmpty() || name_ == old_name
				|| name_.startsWith(QLatin1Char('-'));
		const QString new_label_ = (as_written_ ? strip->name()
					: withoutSign(strip->name(), QLatin1Char('-')))
				+ label_.mid(label_.indexOf(QLatin1Char(':')));
		if (new_label_ == label_) {
			continue;
		}
		changed_.insert(terminal_.data(), label_);
		if (terminal_->isSpare())
		{
			auto data_ = terminal_->spareData();
			data_.m_informations.addValue(label_key_, new_label_);
			new ChangeSpareTerminalDataCommand(terminal_, data_, parent);
		}
		else if (auto element_ = terminal_->element())
		{
			const auto old_info_ = element_->elementInformations();
			auto new_info_ = old_info_;
				//A formula would put its own label back
			new_info_.remove(QETInformation::ELMT_FORMULA);
			new_info_.addValue(label_key_, new_label_,
							   old_info_.keyMustShow(label_key_));
			new ChangeElementInformationCommand(element_, old_info_,
												new_info_, parent);
		}
	}
	return changed_;
}
