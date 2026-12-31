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
#include "livecheck.h"

#include "../qetproject.h"
#include "../ui/foliobuildprogress.h"
#include "../wiringrules.h"
#include "checksettings.h"

#include <QApplication>
#include <QUndoStack>

#include <algorithm>

namespace {
		/// How soon the first pass is tried again, in ms: an edit made
		/// before it counts as made before
	constexpr int first_pass_retry = 50;
}

bool LiveCheck::About::operator==(const About &other) const
{
	return what == other.what && ids == other.ids && parts == other.parts
			&& label == other.label && written == other.written
			&& count == other.count && things == other.things;
}

bool LiveCheck::About::isIn(const About &known) const
{
		//A folio put in front changes the label a formula shows, and
		//typing another formula for the same label changes how it is written
	const bool same_label = label == known.label
			|| (!written.isEmpty() && known.written.contains(written));
	return same_label && count <= known.count
			&& known.what.contains(what) && known.ids.contains(ids)
			&& std::all_of(things.begin(), things.end(), [&known](const QSet<QString> &thing) {
				return known.parts.intersects(thing);
			});
}

bool LiveCheck::About::isAgain(const About &before) const
{
		//Undo brings the label back as it was shown, not only its formula
	return what == before.what && label == before.label
			&& count == before.count && isIn(before);
}

LiveCheck::About LiveCheck::about(const ProjectCheck::Finding &finding)
{
	About about;
	about.what = QSet<QString>(finding.what.begin(), finding.what.end());
	about.label = finding.label;
	about.written = QSet<QString>(finding.written.begin(), finding.written.end());
	if (about.what.isEmpty() && about.label.isEmpty()) about.what << finding.text;
	about.ids = QSet<QString>(finding.ids.begin(), finding.ids.end());
	about.count = finding.count;
	QHash<int, int> index;
	for (const auto &place : finding.places) {
		const QStringList ids = CheckSettings::placeParts(place);
		if (ids.isEmpty()) continue;
		const QSet<QString> parts(ids.begin(), ids.end());
		about.parts |= parts;
		if (!index.contains(place.thing)) {
			index.insert(place.thing, int(about.things.size()));
			about.things << QSet<QString>();
		}
		about.things[index.value(place.thing)] |= parts;
	}
	return about;
}

bool LiveCheck::holds(const Abouts &known, ProjectCheck::Kind kind, const About &about)
{
	const auto of_kind = known.constFind(int(kind));
	return of_kind != known.cend()
			&& std::any_of(of_kind->begin(), of_kind->end(), [&about](const About &k) {
				return about.isIn(k);
			});
}

LiveCheck::LiveCheck(QETProject *project) :
	QObject(project),
	m_project(project)
{
	m_timer.setSingleShot(true);
	connect(&m_timer, &QTimer::timeout, this, &LiveCheck::step);
	connect(project->undoStack(), &QUndoStack::indexChanged,
			this, &LiveCheck::restart);
	connect(project, &QETProject::settingsChanged, this, &LiveCheck::restart);
}

QList<ProjectCheck::Kind> LiveCheck::kinds()
{
	using Kind = ProjectCheck::Kind;
	return {Kind::DuplicateLabels, Kind::PotentialTypes,
			Kind::WiresPerTerminal, Kind::WireInTwoCables,
			Kind::CableCoreColors, Kind::FolioNumbers};
}

QList<ProjectCheck::Kind> LiveCheck::unfinishedKinds()
{
	using Kind = ProjectCheck::Kind;
	return {Kind::UnansweredPrompts, Kind::NoPartNumber,
			Kind::UnwiredSymbols, Kind::OpenWireEnds,
			Kind::TerminalBranches, Kind::SeveralNumbers};
}

void LiveCheck::setListsUnfinished(bool list)
{
	if (list == m_lists_unfinished) return;
	m_lists_unfinished = list;
	m_next_unfinished = -1;
	m_unfinished_pass.clear();
	if (!list) takeUnfinished({});
	else restart();
}

/**
	@brief LiveCheck::stepUnfinished
	One check of what the drawing still lacks, after those of a pass
*/
void LiveCheck::stepUnfinished()
{
	const auto checks = unfinishedKinds();
	if (m_next_unfinished < checks.size()) {
		const auto kind = checks.at(m_next_unfinished++);
		if (CheckSettings::ruleEnabled(m_project, kind)) {
			const auto accepted = CheckSettings::acceptedFindings(m_project);
			for (const auto &finding : ProjectCheck::run(m_project, kind).findings)
				if (!accepted.contains(CheckSettings::findingId(kind, finding, accepted)))
					m_unfinished_pass.append({kind, finding});
		}
		m_timer.start(0);
		return;
	}
	const QVector<News> found = m_unfinished_pass;
	m_next_unfinished = -1;
	m_unfinished_pass.clear();
	takeUnfinished(found);
}

void LiveCheck::takeUnfinished(const QVector<News> &found)
{
	const bool same = std::equal(found.begin(), found.end(),
								 m_unfinished.begin(), m_unfinished.end(),
								 [](const News &a, const News &b) {
		return a.kind == b.kind && a.finding.text == b.finding.text
				&& about(a.finding) == about(b.finding);
	});
	m_unfinished = found;
	if (!same) emit unfinishedChanged();
}

/**
	@brief LiveCheck::setActive
	Switched on, it first notes the findings the project has now.
	Switched off, it forgets them and what it reported.
*/
void LiveCheck::setActive(bool active)
{
	if (active == m_active) return;
	m_active = active;
	m_ready = false;
	m_known.clear();
	m_before.clear();
	m_pass.clear();
	m_next = 0;
	m_next_unfinished = -1;
	m_unfinished_pass.clear();
	if (active) {
		m_timer.start(0);
		return;
	}
	m_timer.stop();
	takeUnfinished({});
	if (m_news.isEmpty()) return;
	m_news.clear();
	m_news_about.clear();
	emit newsChanged();
}

void LiveCheck::dismiss()
{
	if (m_news.isEmpty()) return;
	for (int i = 0 ; i < m_news.size() ; ++i) {
		m_known[int(m_news.at(i).kind)] << m_news_about.at(i);
		m_before[int(m_news.at(i).kind)] << m_news_about.at(i);
	}
	m_news.clear();
	m_news_about.clear();
	emit newsChanged();
}

void LiveCheck::restart()
{
		//The first pass is not put off: it is to come before the edits
	if (!m_active || !m_ready) return;
	m_next = 0;
	m_pass.clear();
	m_next_unfinished = -1;
	m_unfinished_pass.clear();
	m_timer.start(m_quiet_time);
}

/**
	@brief LiveCheck::step
	One piece of a pass: the folios built, once, or one check; all of the
	first pass. Waits while a
	mouse button is down or a dialog is open: something is being drawn or
	edited then.
*/
void LiveCheck::step()
{
	if (!m_active || !m_project) return;
	if (QApplication::mouseButtons() != Qt::NoButton
		|| QApplication::activeModalWidget()
		|| m_project->state() != QETProject::Ok) {
		m_timer.start(m_ready ? m_quiet_time : first_pass_retry);
		return;
	}

		//The checks read the built folios (lazy folios)
	if (m_project->unloadedFolioCount()) {
			//All at once: a table whose chain is built in part says that
			//its rows do not fit
		QET::buildFoliosShowingProgress(m_project, tr("Check while drawing"),
										QApplication::activeWindow());
		if (m_ready) {
			m_timer.start(0);
			return;
		}
	}
	if (!m_ready) {
		for (const auto kind : kinds()) runCheck(kind);
		finish();
		return;
	}

	if (m_next_unfinished >= 0) {
		stepUnfinished();
		return;
	}
	const auto checks = kinds();
	if (m_next < checks.size()) {
		runCheck(checks.at(m_next++));
		m_timer.start(0);
		return;
	}
	finish();
}

void LiveCheck::runCheck(ProjectCheck::Kind kind)
{
	if (!CheckSettings::ruleEnabled(m_project, kind)) return;
	for (const auto &finding : ProjectCheck::run(m_project, kind).findings)
		m_pass.append({{kind, finding}, about(finding)});
}

/**
	@brief LiveCheck::finish
	The first pass notes what it found. So does one after another option
	was set, but for what was reported already: setting it is no edit
*/
void LiveCheck::finish()
{
	const bool first = !m_ready;
	const bool changed_options = optionsChanged();
	const auto accepted = CheckSettings::acceptedFindings(m_project);
	Abouts reported;
	for (int i = 0 ; i < m_news.size() ; ++i)
		reported[int(m_news.at(i).kind)] << m_news_about.at(i);
		//An option may make a reported finding smaller, or larger
	const auto was_reported = [&reported](ProjectCheck::Kind kind, const About &about) {
		const auto of_kind = reported.value(int(kind));
		return std::any_of(of_kind.begin(), of_kind.end(), [&about](const About &r) {
			return about.isIn(r) || r.isIn(about);
		});
	};
		//What was there before and is back, by undo
	const auto is_back = [this](ProjectCheck::Kind kind, const About &about) {
		const auto of_kind = m_before.value(int(kind));
		return std::any_of(of_kind.begin(), of_kind.end(), [&about](const About &b) {
			return about.isAgain(b);
		});
	};
	Abouts known;
	QVector<News> news;
	QList<About> news_about;
	for (const Seen &seen : std::as_const(m_pass)) {
		const auto kind = seen.news.kind;
		const bool there = first
				|| (changed_options && !was_reported(kind, seen.about));
		if (there) m_before[int(kind)] << seen.about;
		if (there || holds(m_known, kind, seen.about) || is_back(kind, seen.about)
			|| accepted.contains(CheckSettings::findingId(
				   kind, seen.news.finding, accepted))) {
			known[int(kind)] << seen.about;
		} else {
			news << seen.news;
			news_about << seen.about;
		}
	}
	const bool changed = news_about != m_news_about;
	m_known = known;
	m_news = news;
	m_news_about = news_about;
	m_pass.clear();
	m_next = 0;
	m_ready = true;
	if (m_lists_unfinished) {
			//Not urgent, and slow in a large project: in a longer pause
		m_next_unfinished = 0;
		m_timer.start(2 * m_quiet_time);
	}
	if (changed) emit newsChanged();
}

/**
	@brief LiveCheck::optionsChanged
	@return whether anything set outside the drawing that changes what
	these checks find is not as it was at the last pass
*/
bool LiveCheck::optionsChanged()
{
	using Option = CheckSettings::Option;
	QStringList list;
	for (const auto option : {Option::DuplicatesCaseSensitive, Option::DuplicatesByDesignation,
							  Option::DuplicatesSignalsByPlant})
		list << QString::number(CheckSettings::value(m_project, option));
	for (const auto kind : kinds())
		list << QString::number(CheckSettings::ruleEnabled(m_project, kind));
	const auto rules = m_project->wiringRules();
	const bool master = WiringRules::masterEnabled();
	list << QString::number(WiringRules::limit(rules, master, false))
		 << QString::number(WiringRules::limit(rules, master, true))
		 << QString::number(m_project->bridgesJoinPotential())
		 << QString::number(m_project->joinedTerminalsOneCircuit());
	const bool changed = list != m_options || m_project->potentialTypes() != m_types;
	m_options = list;
	m_types = m_project->potentialTypes();
	return changed;
}
