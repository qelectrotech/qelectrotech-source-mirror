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
#ifndef PLCCHANNELDIALOG_H
#define PLCCHANNELDIALOG_H

#include "../ElementsCollection/elementslocation.h"

#include <QDialog>
#include <QHash>
#include <QPointer>

class Element;
class QCheckBox;
class QLabel;
class QPushButton;
class QETProject;
class QTreeWidget;
class QTreeWidgetItem;

/**
	@brief The PlcChannelDialog class
	Project > Place a PLC channel...: pick a free entry of a PLC card
	of the project and the symbol to draw it with; the channel is then
	placed on the folio shown, where the user clicks
	(PlcChannelSequence).
*/
class PlcChannelDialog : public QDialog
{
	Q_OBJECT
	public:
		explicit PlcChannelDialog(QETProject *project,
								  QWidget *parent = nullptr);

			/// The card and the entry picked, once accepted
		Element *card() const;
		int entry() const;
			/// The symbol chosen for each type of entry
			/// (ElementData::PlcIOType)
		QHash<int, ElementsLocation> symbols() const;
			/// Whether the next free entry of the card follows
		bool goOn() const;

	private:
		void fill();
		void currentChanged();
		void chooseSymbol();
		void place();
		int currentType() const;

		QPointer<QETProject> m_project;
		QTreeWidget *m_tree = nullptr;
		QLabel *m_symbol = nullptr;
		QLabel *m_message = nullptr;
		QPushButton *m_choose = nullptr;
		QPushButton *m_place = nullptr;
		QCheckBox *m_go_on = nullptr;
		QHash<QTreeWidgetItem *, QPair<QPointer<Element>, int>> m_entries;
		QHash<int, ElementsLocation> m_symbols;
		QPointer<Element> m_card;
		int m_entry = -1;
};

#endif // PLCCHANNELDIALOG_H
