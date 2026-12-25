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
	QString textKey(const LiveCheck::News &news)
	{
		return ProjectCheck::id(news.kind) + QLatin1Char(':') + news.finding.text;
	}

		/// Whether one of @p known holds all of @p parts
	bool holds(const QList<QSet<QString>> &known, const QSet<QString> &parts)
	{
		return std::any_of(known.begin(), known.end(), [&parts](const auto &k) {
			return k.contains(parts);
		});
	}
}

LiveCheck::LiveCheck(QETProject *project) :
	QObject(project),
	m_project(project)
{
	m_timer.setSingleShot(true);
	connect(&m_timer, &QTimer::timeout, this, &LiveCheck::step);
	connect(project->undoStack(), &QUndoStack::indexChanged,
			this, &LiveCheck::restart);
}

QList<ProjectCheck::Kind> LiveCheck::kinds()
{
	using Kind = ProjectCheck::Kind;
	return {Kind::DuplicateLabels, Kind::PotentialTypes,
			Kind::WiresPerTerminal, Kind::WireInTwoCables,
			Kind::CableCoreColors};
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
	if (active) {
		m_timer.start(0);
		return;
	}
	m_timer.stop();
	if (m_news.isEmpty()) return;
	m_news.clear();
	m_news_parts.clear();
	emit newsChanged();
}

void LiveCheck::dismiss()
{
	if (m_news.isEmpty()) return;
	for (int i = 0 ; i < m_news.size() ; ++i) {
		m_known[int(m_news.at(i).kind)] << m_news_parts.at(i);
		m_before[textKey(m_news.at(i))] << m_news_parts.at(i);
	}
	m_news.clear();
	m_news_parts.clear();
	emit newsChanged();
}

void LiveCheck::restart()
{
	if (!m_active) return;
	m_next = 0;
	m_pass.clear();
	m_timer.start(m_quiet_time);
}

/**
	@brief LiveCheck::step
	One piece of a pass: the folios built, once, or one check. Waits while a
	mouse button is down or a dialog is open: something is being drawn or
	edited then.
*/
void LiveCheck::step()
{
	if (!m_active || !m_project) return;
	if (QApplication::mouseButtons() != Qt::NoButton
		|| QApplication::activeModalWidget()
		|| m_project->state() != QETProject::Ok) {
		m_timer.start(m_quiet_time);
		return;
	}

		//The checks read the built folios (lazy folios)
	if (m_project->unloadedFolioCount()) {
			//All at once: a table whose chain is built in part says that
			//its rows do not fit
		QET::buildFoliosShowingProgress(m_project, tr("Check while drawing"),
										QApplication::activeWindow());
		m_timer.start(0);
		return;
	}

	const auto checks = kinds();
	if (m_next < checks.size()) {
		const auto kind = checks.at(m_next++);
		if (CheckSettings::ruleEnabled(m_project, kind))
			for (const auto &finding : ProjectCheck::run(m_project, kind).findings) {
				const QStringList parts = CheckSettings::findingParts(finding);
				m_pass.append({{kind, finding}, Parts(parts.begin(), parts.end())});
			}
		m_timer.start(0);
		return;
	}
	finish();
}

/**
	@brief LiveCheck::isKnown
	Whether a known finding is about all that @p seen is about. It
	need not be the same: of three symbols labelled -K1 one gets another
	label, and the two left are nothing new.
*/
bool LiveCheck::isKnown(const Seen &seen) const
{
	return holds(m_known.value(int(seen.news.kind)), seen.parts)
			|| holds(m_before.value(textKey(seen.news)), seen.parts);
}

void LiveCheck::finish()
{
	const QStringList now = options();
		//The first pass, or other options than the known findings were
		//found with: nothing to compare with
	const bool compare = m_ready && now == m_options;
	if (!compare) m_before.clear();
	const auto accepted = CheckSettings::acceptedFindings(m_project);
	QHash<int, QList<Parts>> known;
	QVector<News> news;
	QList<Parts> news_parts;
	for (const Seen &seen : std::as_const(m_pass)) {
		if (!compare) m_before[textKey(seen.news)] << seen.parts;
		if (!compare || isKnown(seen)
			|| accepted.contains(CheckSettings::findingId(
				   seen.news.kind, seen.news.finding, accepted))) {
			known[int(seen.news.kind)] << seen.parts;
		} else {
			news << seen.news;
			news_parts << seen.parts;
		}
	}
	const bool changed = news_parts != m_news_parts;
	m_known = known;
	m_options = now;
	m_news = news;
	m_news_parts = news_parts;
	m_pass.clear();
	m_next = 0;
	m_ready = true;
	if (changed) emit newsChanged();
}

/**
	@brief LiveCheck::options
	@return everything set outside the drawing that changes what the
	checks find: changing it is no edit to report
*/
QStringList LiveCheck::options() const
{
	QStringList list;
	for (const auto option : CheckSettings::options())
		list << QString::number(CheckSettings::value(m_project, option));
	for (const auto kind : kinds())
		list << QString::number(CheckSettings::ruleEnabled(m_project, kind));
	const auto rules = m_project->wiringRules();
	const bool master = WiringRules::masterEnabled();
	list << QString::number(WiringRules::limit(rules, master, false))
		 << QString::number(WiringRules::limit(rules, master, true));
	return list;
}
