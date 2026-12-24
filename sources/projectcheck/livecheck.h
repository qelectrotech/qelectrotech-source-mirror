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

	The first pass builds the folios not built yet (lazy folios), with
	its progress shown. One check runs at a time, between two events, so
	that drawing goes on. An edit starts the pass again. It changes
	nothing in the project.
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
			/// Check panel
		static QList<ProjectCheck::Kind> kinds();

		void setActive(bool active);
		bool isActive() const {return m_active;}
			/// Whether the first pass is done: from then on it reports
		bool isReady() const {return m_ready;}
			/// What the edits brought in and is still there
		const QVector<News> &news() const {return m_news;}
			/// Take the findings reported so far as known
		void dismiss();
			/// How long after the last edit a pass starts, in ms
		void setQuietTime(int ms) {m_quiet_time = ms;}

	signals:
		void newsChanged();

	private:
		using Parts = QSet<QString>;
		struct Seen {
			News news;
			Parts parts;
		};

		void restart();
		void step();
		void finish();
		QStringList options() const;
		bool isKnown(const Seen &seen) const;

		QPointer<QETProject> m_project;
		QTimer m_timer;
		int m_quiet_time = 1500;
		bool m_active = false;
		bool m_ready = false;
			/// The next check of the pass, an index in kinds()
		int m_next = 0;
		QVector<Seen> m_pass;
			/// What the findings not reported are about, by check, as the
			/// last pass found them
		QHash<int, QList<Parts>> m_known;
			/// The same, by check and text, of all that was there at first
			/// or dismissed since: undo may bring one back
		QHash<QString, QList<Parts>> m_before;
			/// The options the known findings were found with
		QStringList m_options;
		QVector<News> m_news;
		QList<Parts> m_news_parts;
};

#endif // LIVECHECK_H
