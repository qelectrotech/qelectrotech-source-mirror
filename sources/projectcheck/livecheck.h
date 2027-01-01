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
#ifndef LIVECHECK_H
#define LIVECHECK_H

#include "../projectcheck.h"
#include "../properties/potentialtypes.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>

/**
	@brief The LiveCheck class
	Runs the quick checks of ProjectCheck on one project while it is
	drawn, and tells what the last edits brought in: a second -K1, a wire
	put in two cables. Off by default
	(QetSettings::checkWhileDrawing()).

	A drawn project may have hundreds of findings nobody wants to hear
	about at each edit. The first pass only notes them; later passes, a
	short while after the last edit, report what was not there before. A
	reported finding goes when it is put right. The Check panel still
	lists them all.

	A finding is not new when a known one is about the same things: the
	same kind, nothing wrong that was not wrong before, and no potential or
	device in it that was in none. So one more wire on a potential that
	joins two types is nothing new, a third type on it is.

	The first pass builds the folios not built yet (lazy folios), with
	its progress shown, and runs the checks in one go: no edit comes
	between them, to be taken for what was there before. Later one check
	runs at a time, between two events, so that drawing goes on. An edit
	starts the pass again, and so does a setting. It changes nothing in
	the project.
*/
class LiveCheck : public QObject
{
	Q_OBJECT

	public:
		struct News {
			ProjectCheck::Kind kind;
			ProjectCheck::Finding finding;
		};

		explicit LiveCheck(QETProject *project);

			/// The checks it runs. What a drawing not finished yet always
			/// has (open wire ends, symbols with no wire) is left to the
			/// Check panel, or to unfinished()
		static QList<ProjectCheck::Kind> kinds();
			/// The checks of unfinished()
		static QList<ProjectCheck::Kind> unfinishedKinds();

		void setActive(bool active);
		bool isActive() const {return m_active;}
			/// Whether the first pass is done: from then on it reports
		bool isReady() const {return m_ready;}
			/// What the edits brought in and is still there
		const QVector<News> &news() const {return m_news;}
			/// Take the findings reported so far as known
		void dismiss();
			/// List as well what the drawing still lacks (open wire ends,
			/// symbols with no part number): all of it, not only what
			/// the last edits brought in. Off by default
		void setListsUnfinished(bool list);
			/// What is still to do, by check
		const QVector<News> &unfinished() const {return m_unfinished;}
			/// How many things @p finding stands for: the symbols of a
			/// device and the terminals of a strip are one finding
		static int countOf(const ProjectCheck::Finding &finding)
		{
			return finding.each_place ? qMax(1, int(finding.places.size())) : 1;
		}
			/// How long after the last edit a pass starts, in ms
		void setQuietTime(int ms) {m_quiet_time = ms;}

	signals:
		void newsChanged();
		void unfinishedChanged();

	private:
			/// What a finding is about, @sa isIn()
		struct About {
			QSet<QString> what, ids, parts, written;
			QString label;
			int count = 0;
				/// The parts of each thing in it (Place::thing)
			QList<QSet<QString>> things;
			bool operator==(const About &other) const;
				/// Whether nothing of it is new to @p known
			bool isIn(const About &known) const;
				/// Whether it is @p before once more: put right and then
				/// made anew, a smaller fault is news
			bool isAgain(const About &before) const;
		};
		using Abouts = QHash<int, QList<About>>;  ///< by check
		struct Seen {
			News news;
			About about;
		};
		static About about(const ProjectCheck::Finding &finding);
		static bool holds(const Abouts &known, ProjectCheck::Kind kind, const About &about);

		void restart();
		void step();
		void runCheck(ProjectCheck::Kind kind);
		void finish();
		void stepUnfinished();
		void takeUnfinished(const QVector<News> &found);
		bool optionsChanged();

		QPointer<QETProject> m_project;
		QTimer m_timer;
		int m_quiet_time = 1500;
		bool m_active = false;
		bool m_ready = false;
			/// The next check of the pass, an index in kinds()
		int m_next = 0;
		QVector<Seen> m_pass;
			/// What the findings not reported are about, as the last pass
			/// found them
		Abouts m_known;
			/// The same of all that was there at first or dismissed since:
			/// undo may bring one back
		Abouts m_before;
			/// The options the known findings were found with
		QStringList m_options;
		PotentialTypes m_types;
		QVector<News> m_news;
		QList<About> m_news_about;
		bool m_lists_unfinished = false;
			/// The next check of unfinishedKinds(), -1 when none is due
		int m_next_unfinished = -1;
		QVector<News> m_unfinished_pass, m_unfinished;
};

#endif // LIVECHECK_H
