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
// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef POTENTIALTYPETOOLBUTTON_H
#define POTENTIALTYPETOOLBUTTON_H

#include <QColor>
#include <QPointer>
#include <QToolButton>

class QETDiagramEditor;
class QETProject;

/**
	@brief The PotentialTypeToolButton class
	The potential type of the next conductors drawn, beside the button of
	their colour.

	It lists the types of the current project and is greyed out unless
	that project draws its conductors from the type chosen on each of
	them. The choice belongs to the open project (@see
	QETProject::nextPotentialType()); conductors already drawn, selected
	or not, are left alone.
*/
class PotentialTypeToolButton : public QToolButton
{
	Q_OBJECT

	public:
		explicit PotentialTypeToolButton(QETDiagramEditor *editor,
			QWidget *parent = nullptr);

		QString shownText() const;

	public slots:
		void updateState();

	protected:
		void paintEvent(QPaintEvent *event) override;

	private:
		QFont shownFont() const;
		static QString nextConductorText(const QETProject *project);
		void rebuildMenu();
		void choose(const QString &name);

		QETDiagramEditor *m_editor = nullptr;
		QPointer<QETProject> m_project;
			/// Of the type chosen, invalid when there is none
		QColor m_color;
};

#endif // POTENTIALTYPETOOLBUTTON_H
