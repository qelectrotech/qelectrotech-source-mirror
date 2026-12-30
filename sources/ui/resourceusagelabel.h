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
#include "dockfold.h"
#ifndef RESOURCEUSAGELABEL_H
#define RESOURCEUSAGELABEL_H

#include <QElapsedTimer>
#include <QLabel>

class QAction;
class QTimer;

/**
	The processor time and the memory QElectroTech uses, in the status bar
	and refreshed every two seconds. Off by default: action() shows or hides
	it, and the choice is remembered. Nothing is measured while it is hidden.

	100 % is every core kept busy. In the browser the processor
	time is unknown: the memory alone is shown, which is what the page has
	reserved. It never goes down there, WebAssembly gives none back.

	A figure turns red from 80 % of its limit: every core for the processor,
	memoryLimit() for the memory.
*/
class ResourceUsageLabel : public QLabel
{
	Q_OBJECT

	public:
		explicit ResourceUsageLabel(QWidget *parent = nullptr);

		QAction *action() const { return m_action; }

			/// Memory of this process in bytes, -1 when unknown
		static qint64 memoryBytes();
			/// The most this process could have in bytes, -1 when unknown:
			/// what it uses and what the system has left. On macOS the
			/// memory of the machine, in the browser the most a page can
			/// reserve, which a tablet may refuse well before
		static qint64 memoryLimit();
			/// Processor time of this process in ms, -1 when unknown
		static qint64 cpuMilliseconds();

	protected:
		void showEvent(QShowEvent *event) override;
		void hideEvent(QHideEvent *event) override;

	private:
		void refresh();

		QAction *m_action;
		QTimer *m_timer;
		QElapsedTimer m_since;
		qint64 m_last_cpu = -1;
};

#endif // RESOURCEUSAGELABEL_H
