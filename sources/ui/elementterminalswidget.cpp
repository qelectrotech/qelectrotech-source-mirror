// SPDX-License-Identifier: GPL-2.0-or-later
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
#include "elementterminalswidget.h"

#include "terminallabeldialog.h"

#include <TerminalStrip/realterminal.h>
#include <diagram.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/terminal.h>
#include <qetproject.h>
#include <undocommand/changeelementinformationcommand.h>
#include <undocommand/setterminallabelcommand.h>

#include <QCheckBox>
#include <QComboBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>
#include <utility>

static const QString kTerminalMultiPlaceholder = QStringLiteral("...");

/**
	@brief ElementTerminalsWidget::ElementTerminalsWidget
	One row per terminal of @p element, showing what the symbol gives it
	(@see ElementTerminalsWidget::updateUi())
*/
ElementTerminalsWidget::ElementTerminalsWidget(Element *element, QWidget *parent) :
	AbstractElementPropertiesEditorWidget(parent)
{
	buildUi();
	setElement(element);
}

ElementTerminalsWidget::ElementTerminalsWidget(const QList<Element *> &elements, QWidget *parent) :
	AbstractElementPropertiesEditorWidget(parent)
{
	buildUi();
	setElements(elements);
}

void ElementTerminalsWidget::buildUi()
{
	QLabel *help = new QLabel(tr("What a row changes belongs to this copy of the symbol: "
								 "the definition keeps its own values, and so do the other "
								 "copies of the symbol."), this);
	help->setWordWrap(true);

	m_empty_lb = new QLabel(tr("This symbol has no terminal."), this);
	m_empty_lb->setWordWrap(true);
	m_empty_lb->hide();

	m_table = new QTableWidget(0, 4, this);
	m_table->setHorizontalHeaderLabels({tr("Show"), tr("Name"),
										tr("Text properties"), tr("Reset")});
	m_table->verticalHeader()->hide();
	m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
	m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
	m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
	m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
	m_table->setSelectionMode(QAbstractItemView::NoSelection);
	m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);

	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->addWidget(help);
	layout->addWidget(m_empty_lb);
	layout->addWidget(m_table);
	setLayout(layout);
}

void ElementTerminalsWidget::setElement(Element *element)
{
	if (m_element == element && m_elements.isEmpty())
		return;
	m_elements.clear();
	if (m_element) {
		disconnect(m_element.data(), &Element::terminalLabelsChanged,
				   this, &ElementTerminalsWidget::terminalLabelsChanged);
		disconnect(m_element.data(), &Element::elementInfoChange,
				   this, &ElementTerminalsWidget::elementInfoChange);
	}
	m_element = element;
	if (m_element) {
		connect(m_element.data(), &Element::terminalLabelsChanged,
				this, &ElementTerminalsWidget::terminalLabelsChanged);
		connect(m_element.data(), &Element::elementInfoChange,
				this, &ElementTerminalsWidget::elementInfoChange);
	}
	updateUi();
}

void ElementTerminalsWidget::setElements(const QList<Element *> &elements)
{
	if (m_element) {
		disconnect(m_element.data(), &Element::terminalLabelsChanged,
				   this, &ElementTerminalsWidget::terminalLabelsChanged);
		disconnect(m_element.data(), &Element::elementInfoChange,
				   this, &ElementTerminalsWidget::elementInfoChange);
	}
	m_elements.clear();
	for (Element *el : elements) {
		if (el) {
			m_elements << QPointer<Element>(el);
		}
	}
	if (m_elements.size() == 1) {
		Element *single = m_elements.first().data();
		m_elements.clear();
		m_element = nullptr;
		setElement(single);
		return;
	}
	m_element = m_elements.isEmpty() ? nullptr : m_elements.first().data();
	updateUi();
}

/**
	@brief ElementTerminalsWidget::terminalLabelsChanged
	The symbol's terminals were given their names from outside this
	editor: an undo or a redo on the drawing, or the properties dialog
	applying its own step. What the rows show is not what the symbol has
	any more, so they are filled again -- a row that still showed a name
	the symbol no longer has would put it back with the next edit.
*/
void ElementTerminalsWidget::terminalLabelsChanged()
{
	if (m_pushing)
		return;
	updateUi();
}

/**
	@brief ElementTerminalsWidget::elementInfoChange
	The informations of the symbol changed: only a change of its sides, an
	undo on the drawing for one, is any of the rows' business
*/
void ElementTerminalsWidget::elementInfoChange()
{
	if (m_pushing || !m_element
		|| m_element->elementInformations()
				.value(RealTerminal::sidesInfoKey()).toString() == m_shown_sides)
		return;
	updateUi();
}

bool ElementTerminalsWidget::showsSides() const
{
	return m_element && (m_element->linkType() & Element::Terminale)
			&& m_element->diagram() && m_element->diagram()->project()
			&& m_element->diagram()->project()->terminalSides();
}

/**
	@brief ElementTerminalsWidget::showSideColumn
	Give the table its Side column, or take it away: it is there only in a
	project which uses the sides
*/
void ElementTerminalsWidget::showSideColumn(bool shown)
{
	if (shown == (m_table->columnCount() == 5))
		return;
	m_table->setColumnCount(shown ? 5 : 4);
	if (!shown)
		return;
	m_table->setHorizontalHeaderItem(4, new QTableWidgetItem(tr("Side")));
	QHeaderView *header = m_table->horizontalHeader();
	header->setSectionResizeMode(4, QHeaderView::ResizeToContents);
		//Beside the name it belongs to, though the last one made: the
		//others keep their numbers
	header->moveSection(header->visualIndex(4), 2);
}

/**
	@brief ElementTerminalsWidget::followProject
	The Side column comes and goes when the project of the symbol shown
	switches its sides on or off
*/
void ElementTerminalsWidget::followProject()
{
	QETProject *project = m_element && m_element->diagram()
			? m_element->diagram()->project() : nullptr;
	if (m_project == project)
		return;
	if (m_project)
		disconnect(m_project.data(), &QETProject::terminalSidesChanged,
				   this, &ElementTerminalsWidget::updateUi);
	m_project = project;
	if (m_project)
		connect(m_project.data(), &QETProject::terminalSidesChanged,
				this, &ElementTerminalsWidget::updateUi);
}

QString ElementTerminalsWidget::title() const
{
	return tr("Terminals");
}

/**
	@brief ElementTerminalsWidget::updateUi
	Fill the table with the terminals of the symbol, each row showing the
	values that terminal has -- what the definition gave it, or what this
	copy of the symbol was given afterwards
*/
void ElementTerminalsWidget::updateUi()
{
	followProject();
	m_table->setRowCount(0);
	m_rows.clear();
	m_table->setEnabled(true);
	showSideColumn(showsSides());
	m_shown_sides = m_element ? m_element->elementInformations()
			.value(RealTerminal::sidesInfoKey()).toString() : QString();

	if (isMultiEdit()) {
		QList<Element *> alive;
		for (const auto &ptr : std::as_const(m_elements)) {
			if (ptr) alive << ptr.data();
		}
		if (alive.isEmpty()) {
			m_empty_lb->hide();
			m_table->show();
			return;
		}
		const int count = alive.first()->terminals().size();
		const QString first_loc = alive.first()->location().toString();
		bool same_symbol = !first_loc.isEmpty();
		bool same_count = true;
		for (int i = 1; i < alive.size(); ++i) {
			if (alive.at(i)->terminals().size() != count) {
				same_count = false;
			}
			if (same_symbol && alive.at(i)->location().toString() != first_loc) {
				same_symbol = false;
			}
		}
		if (!same_symbol || !same_count) {
			m_empty_lb->setText(!same_symbol
				? tr("Selected elements use different symbols.")
				: tr("Selected elements have different terminal counts."));
			m_empty_lb->show();
			m_table->hide();
			m_table->setEnabled(false);
			return;
		}
		if (count == 0) {
			m_empty_lb->setText(tr("This symbol has no terminal."));
			m_empty_lb->show();
			m_table->hide();
			return;
		}
		m_empty_lb->hide();
		m_table->show();
		m_table->setRowCount(count);
		for (int row = 0; row < count; ++row) {
			QList<Terminal *> row_terms;
			for (Element *el : std::as_const(alive)) {
				row_terms << el->terminals().at(row);
			}
			buildMultiRow(row, row_terms);
		}
		return;
	}

	if (!m_element) {
		m_empty_lb->hide();
		m_table->show();
		return;
	}

	const QList<Terminal *> terminals = m_element->terminals();
	m_empty_lb->setText(tr("This symbol has no terminal."));
	m_empty_lb->setVisible(terminals.isEmpty());
	m_table->setVisible(!terminals.isEmpty());
	m_table->setRowCount(static_cast<int>(terminals.size()));
	for (int row = 0 ; row < terminals.size() ; ++row)
		buildRow(row, terminals.at(row));
}

void ElementTerminalsWidget::buildMultiRow(int row, const QList<Terminal *> &terminals)
{
	Row entry;
	entry.terminal = terminals.first();
	entry.label = terminals.first()->label();
	entry.original_label = entry.label;

	const bool first_show = entry.label.m_show_name;
	const QString first_name = terminals.first()->useMasterLabel()
		? terminals.first()->name() : entry.label.m_name;
	const QString first_font = entry.label.m_label_font.family();

	for (Terminal *t : terminals) {
		const TerminalLabel tl = t->label();
		if (t->useMasterLabel()) {
			entry.any_from_master = true;
		}
		if (tl.m_show_name != first_show) {
			entry.mixed_show = true;
		}
		const QString cur_name = t->useMasterLabel() ? t->name() : tl.m_name;
		if (cur_name != first_name) {
			entry.mixed_name = true;
		}
		if (tl.m_label_font.family() != first_font) {
			entry.mixed_font = true;
		}
	}

	entry.show = new QCheckBox(m_table);
	entry.name = new QLineEdit(m_table);
	entry.font = new QPushButton(m_table);
	entry.font->setToolTip(tr("Set where the name sits, how big and how turned it is, "
							  "how aligned, whether it is framed and in which colour"));
	entry.reset = new QPushButton(m_table);
	entry.reset->setText(tr("Reset"));
	entry.reset->setToolTip(tr("Take back the values the definition of the symbol gives"));

	m_table->setCellWidget(row, 0, entry.show);
	m_table->setCellWidget(row, 1, entry.name);
	m_table->setCellWidget(row, 2, entry.font);
	m_table->setCellWidget(row, 3, entry.reset);
	m_rows << entry;
	buildSide(row, terminals);
	showRowValues(row);

	connect(entry.show, &QCheckBox::clicked, this, [this, row]() {showChanged(row);});
	connect(entry.name, &QLineEdit::textEdited, this, [this, row]() {nameChanged(row);});
	connect(entry.font, &QPushButton::clicked, this, [this, row]() {fontClicked(row);});
	connect(entry.reset, &QPushButton::clicked, this, [this, row]() {resetClicked(row);});
}

/**
	@brief ElementTerminalsWidget::buildRow
	Make the row @p row of @p terminal: the checkbox which shows the name,
	the line where it is written, the button to how it is drawn and the
	button which takes back what the definition says
*/
void ElementTerminalsWidget::buildRow(int row, Terminal *terminal)
{
	Row entry;
	entry.terminal = terminal;
	entry.label = terminal->label();
	entry.show = new QCheckBox(m_table);
	entry.name = new QLineEdit(m_table);
	entry.font = new QPushButton(m_table);
	entry.font->setToolTip(tr("Set where the name sits, how big and how turned it is, "
							  "how aligned, whether it is framed and in which colour"));
	entry.reset = new QPushButton(m_table);
	entry.reset->setText(tr("Reset"));
	entry.reset->setToolTip(tr("Take back the values the definition of the symbol gives"));

	m_table->setCellWidget(row, 0, entry.show);
	m_table->setCellWidget(row, 1, entry.name);
	m_table->setCellWidget(row, 2, entry.font);
	m_table->setCellWidget(row, 3, entry.reset);
	m_rows << entry;
	buildSide(row, {terminal});
	showRowValues(row);

	connect(entry.show, &QCheckBox::toggled, this, [this, row]() {showChanged(row);});
	connect(entry.name, &QLineEdit::textChanged, this, [this, row]() {nameChanged(row);});
	connect(entry.font, &QPushButton::clicked, this, [this, row]() {fontClicked(row);});
	connect(entry.reset, &QPushButton::clicked, this, [this, row]() {resetClicked(row);});
}

/**
	@brief ElementTerminalsWidget::buildSide
	Make the list of sides of the row @p row, of the terminals
	@p terminals: one, or one per symbol edited together. Several with
	different sides show the placeholder until one is chosen.
*/
void ElementTerminalsWidget::buildSide(int row, const QList<Terminal *> &terminals)
{
	if (!showsSides())
		return;
	auto *side = new QComboBox(m_table);
	side->addItem(tr("Automatic", "side of a terminal"),
				  int(RealTerminal::Side::Automatic));
	side->addItem(tr("Internal", "side of a terminal"),
				  int(RealTerminal::Side::Internal));
	side->addItem(tr("External", "side of a terminal"),
				  int(RealTerminal::Side::External));
	side->addItem(tr("Jumper", "side of a terminal"),
				  int(RealTerminal::Side::Jumper));
	side->setToolTip(tr("The side of the terminal strip this connection point is on. "
						"Automatic: the side the symbol gives it, else a wire is "
						"internal and a cable external. Jumper: a wire to another "
						"terminal; one to a device alone is internal."));

	const auto first = RealTerminal::givenSide(terminals.first());
	Row &entry = m_rows[row];
	entry.side = side;
	entry.mixed_side = std::any_of(terminals.cbegin(), terminals.cend(),
								   [first](const Terminal *terminal) {
		return RealTerminal::givenSide(terminal) != first;
	});
	if (entry.mixed_side) {
		side->insertItem(0, kTerminalMultiPlaceholder);
		side->setCurrentIndex(0);
	} else {
		side->setCurrentIndex(side->findData(int(first)));
	}
	m_table->setCellWidget(row, 4, side);
	connect(side, QOverload<int>::of(&QComboBox::currentIndexChanged),
			this, [this, row]() {sideChanged(row);});
}

/**
	@brief ElementTerminalsWidget::sideChanged
	The side chosen in the row @p row; in the properties panel it is
	applied at once
*/
void ElementTerminalsWidget::sideChanged(int row)
{
	if (row < 0 || row >= m_rows.size())
		return;
	m_rows[row].side_touched = true;
	if (m_live_edit)
		apply();
}

/**
	@brief ElementTerminalsWidget::withSides
	@return @p infos with the side of every row the user changed; the
	others keep the side @p element has
*/
DiagramContext ElementTerminalsWidget::withSides(
		Element *element, const DiagramContext &infos) const
{
	DiagramContext result = infos;
	const auto pins = element->terminals();
	if (pins.size() != m_rows.size())
		return result;
	const QString key = RealTerminal::sidesInfoKey();
	auto sides = RealTerminal::parseSides(infos.value(key).toString(), element);
	bool changed = false;
	for (int row = 0 ; row < m_rows.size() ; ++row) {
		const Row &entry = m_rows.at(row);
			//The placeholder of several sides carries no side
		if (!entry.side || !entry.side_touched
			|| !entry.side->currentData().isValid())
			continue;
		const auto side = static_cast<RealTerminal::Side>(
				entry.side->currentData().toInt());
		const QUuid point = pins.at(row)->stableUuid();
		changed |= side != sides.value(point, RealTerminal::Side::Automatic);
		sides.insert(point, side);
	}
	if (!changed)
		return result;
	const QString text = RealTerminal::sidesText(sides);
	result.remove(key);
	if (!text.isEmpty())
		result.addValue(key, text);
	return result;
}

void ElementTerminalsWidget::applyMultiChanges(
		QHash<Element *, DiagramContext> &contexts) const
{
	for (const auto &element : std::as_const(m_elements)) {
		const auto infos = contexts.find(element.data());
		if (element && infos != contexts.end())
			infos.value() = withSides(element.data(), infos.value());
	}
}

/**
	@brief ElementTerminalsWidget::showRowValues
	Show what the row @p row holds in its widgets.
	The widgets say nothing back while it does: a terminal which takes its
	name from the master shows the name the link gives it, and that is not
	the name this row writes back
*/
void ElementTerminalsWidget::showRowValues(int row)
{
	const Row &entry = m_rows.at(row);
	const bool from_master = isMultiEdit()
		? entry.any_from_master
		: (entry.terminal && entry.terminal->useMasterLabel());

	const QSignalBlocker show_blocker(entry.show);
	if (isMultiEdit() && entry.mixed_show && !entry.show_touched && !entry.reset_touched) {
		entry.show->setTristate(true);
		entry.show->setCheckState(Qt::PartiallyChecked);
	} else {
		entry.show->setTristate(false);
		entry.show->setChecked(entry.label.m_show_name);
	}

	const QSignalBlocker name_blocker(entry.name);
	if (isMultiEdit() && entry.mixed_name && !entry.name_touched && !entry.reset_touched) {
		entry.name->setText(kTerminalMultiPlaceholder);
	} else {
		entry.name->setText(from_master && entry.terminal ? entry.terminal->name() : entry.label.m_name);
	}
	entry.name->setEnabled(!from_master);
	entry.name->setToolTip(from_master
						   ? tr("The name comes from the master this terminal is linked to")
						   : QString());

	const QSignalBlocker font_blocker(entry.font);
	if (isMultiEdit() && entry.mixed_font && !entry.font_touched && !entry.reset_touched) {
		entry.font->setText(kTerminalMultiPlaceholder);
	} else {
		entry.font->setText(entry.label.m_label_font.family());
	}
}

/**
	@brief ElementTerminalsWidget::nameChanged
	The name written in the row @p row is the one this copy of the symbol
	gives its terminal; in the properties panel it is applied at once
*/
void ElementTerminalsWidget::nameChanged(int row)
{
	if (row < 0 || row >= m_rows.size() || !m_rows.at(row).name->isEnabled())
		return;
	m_rows[row].label.m_name = m_rows.at(row).name->text();
	m_rows[row].touched = true;
	m_rows[row].name_touched = true;
	m_rows[row].reset_touched = false;
	if (m_live_edit)
		apply();
}

/**
	@brief ElementTerminalsWidget::showChanged
	Whether the row @p row shows the name of its terminal at all
*/
void ElementTerminalsWidget::showChanged(int row)
{
	if (row < 0 || row >= m_rows.size())
		return;
	if (isMultiEdit()) {
		if (m_rows[row].show->isTristate()) {
			m_rows[row].show->setTristate(false);
			m_rows[row].show->setChecked(true);
		}
	}
	m_rows[row].label.m_show_name = m_rows.at(row).show->isChecked();
	m_rows[row].touched = true;
	m_rows[row].show_touched = true;
	m_rows[row].reset_touched = false;
	if (m_live_edit)
		apply();
}

/**
	@brief ElementTerminalsWidget::fontClicked
	Ask how the name of the row @p row is drawn; what the dialog hands
	back becomes what the row shows, applied at once in the properties
	panel
*/
void ElementTerminalsWidget::fontClicked(int row)
{
	if (row < 0 || row >= m_rows.size())
		return;
	TerminalLabelDialog dialog(m_rows.at(row).label, this);
	if (dialog.exec() != QDialog::Accepted)
		return;

	m_rows[row].label = dialog.label();
	m_rows[row].touched = true;
	m_rows[row].font_touched = true;
	m_rows[row].reset_touched = false;
	showRowValues(row);
	if (m_live_edit)
		apply();
}

/**
	@brief ElementTerminalsWidget::resetClicked
	Take back what the definition says about the terminal of the row
	@p row: the row shows the values of the definition again, and the
	next apply() takes them off this copy of the symbol
*/
void ElementTerminalsWidget::resetClicked(int row)
{
	if (row < 0 || row >= m_rows.size() || !m_rows.at(row).terminal)
		return;
	m_rows[row].label = m_rows.at(row).terminal->definitionLabel();
	m_rows[row].touched = true;
	m_rows[row].reset_touched = true;
	m_rows[row].show_touched = false;
	m_rows[row].name_touched = false;
	m_rows[row].font_touched = false;
	if (QComboBox *side = m_rows.at(row).side) {
		const QSignalBlocker side_blocker(side);
		side->setCurrentIndex(side->findData(
				int(RealTerminal::Side::Automatic)));
		m_rows[row].side_touched = true;
	}
	showRowValues(row);
	if (m_live_edit)
		apply();
}

/**
	@brief ElementTerminalsWidget::apply
	Apply what the rows show by pushing one undo command with it, on the
	stack of the folio the symbol is on
*/
void ElementTerminalsWidget::apply()
{
	if (!m_element || !m_element->diagram())
		return;
	QUndoCommand *undo = associatedUndo();
	if (!undo)
		return;
		//The rows show what the symbol shows once the step is taken: the
		//signal it makes must not rebuild them under the typing
	m_pushing = true;
	m_element->diagram()->undoStack().push(undo);
	m_pushing = false;
	for (Row &row : m_rows) {
		row.touched = false;
		row.side_touched = false;
	}
	m_shown_sides = m_element->elementInformations()
			.value(RealTerminal::sidesInfoKey()).toString();
}

/**
	@brief ElementTerminalsWidget::associatedUndo
	@return a command with every row which shows something other than what
	the symbol has -- the terminal's own values kept as they are, a row
	showing the definition again taking its override off -- or nullptr
	when no row changed
*/
QUndoCommand *ElementTerminalsWidget::associatedUndo() const
{
	if (!m_element)
		return nullptr;
	Element *element = m_element.data();
	const QHash<QUuid, TerminalLabel> labels = element->terminalLabels();

	QList<SetTerminalLabelCommand::Change> changes;
	for (const Row &entry : std::as_const(m_rows)) {
		if (!entry.terminal)
			continue;
			//A row the user has not changed cannot change the symbol,
			//even when it shows something the symbol no longer has after
			//an undo from the drawing
		if (!entry.touched)
			continue;
		const QUuid uuid = entry.terminal->stableUuid();
		const auto found = labels.constFind(uuid);
		const std::optional<TerminalLabel> was = found == labels.constEnd()
				? std::nullopt
				: std::optional<TerminalLabel>(found.value());
			//A row showing the definition again takes the values of the
			//definition off the symbol, rather than writing them over them
		const std::optional<TerminalLabel> want =
				entry.label == entry.terminal->definitionLabel()
				? std::nullopt
				: std::optional<TerminalLabel>(entry.label);
		if (was != want)
			changes.append({uuid, was, want});
	}
		//The sides are informations of the symbol: a step of their own,
		//or the two in one when a row changed both
	const DiagramContext infos = element->elementInformations();
	const DiagramContext sides = withSides(element, infos);
	if (changes.isEmpty())
		return sides == infos ? nullptr
			: new ChangeElementInformationCommand(element, infos, sides);
	if (sides == infos)
		return new SetTerminalLabelCommand(element, changes);
	auto *both = new QUndoCommand(tr("Edit the terminals of a symbol"));
	new SetTerminalLabelCommand(element, changes, both);
	new ChangeElementInformationCommand(element, infos, sides, both);
	return both;
}

QList<QUndoCommand *> ElementTerminalsWidget::associatedUndos() const
{
	QList<QUndoCommand *> result;
	if (!isMultiEdit()) {
		if (QUndoCommand *u = associatedUndo()) {
			result << u;
		}
		return result;
	}
	for (const auto &ptr : std::as_const(m_elements)) {
		Element *el = ptr.data();
		if (!el || !el->diagram() || el->diagram()->isReadOnly()) {
			continue;
		}
		const QList<Terminal *> terms = el->terminals();
		if (terms.size() != m_rows.size()) {
			continue;
		}
		const QHash<QUuid, TerminalLabel> labels = el->terminalLabels();
		QList<SetTerminalLabelCommand::Change> changes;
		for (int row = 0; row < m_rows.size(); ++row) {
			const Row &entry = m_rows.at(row);
			if (!entry.touched) {
				continue;
			}
			Terminal *t = terms.at(row);
			if (!t) {
				continue;
			}
			const QUuid uuid = t->stableUuid();
			const auto found = labels.constFind(uuid);
			const std::optional<TerminalLabel> was = found == labels.constEnd()
				? std::nullopt
				: std::optional<TerminalLabel>(found.value());

			TerminalLabel next = t->label();
			if (entry.reset_touched) {
				next = t->definitionLabel();
			} else {
				if (entry.font_touched) {
					if (entry.label.m_label_pos != entry.original_label.m_label_pos)
						next.m_label_pos = entry.label.m_label_pos;
					if (entry.label.m_label_font != entry.original_label.m_label_font)
						next.m_label_font = entry.label.m_label_font;
					if (entry.label.m_label_rotation != entry.original_label.m_label_rotation)
						next.m_label_rotation = entry.label.m_label_rotation;
					if (entry.label.m_label_halignment != entry.original_label.m_label_halignment)
						next.m_label_halignment = entry.label.m_label_halignment;
					if (entry.label.m_label_valignment != entry.original_label.m_label_valignment)
						next.m_label_valignment = entry.label.m_label_valignment;
					if (entry.label.m_label_frame != entry.original_label.m_label_frame)
						next.m_label_frame = entry.label.m_label_frame;
					if (entry.label.m_label_color != entry.original_label.m_label_color)
						next.m_label_color = entry.label.m_label_color;
				}
				if (entry.show_touched) {
					next.m_show_name = entry.label.m_show_name;
				}
				if (entry.name_touched && !t->useMasterLabel()) {
					if (!(entry.mixed_name && entry.label.m_name == kTerminalMultiPlaceholder)) {
						next.m_name = entry.label.m_name;
					}
				}
			}
			const std::optional<TerminalLabel> want =
				next == t->definitionLabel()
				? std::nullopt
				: std::optional<TerminalLabel>(next);
			if (was != want) {
				changes.append({uuid, was, want});
			}
		}
		if (!changes.isEmpty()) {
			result << new SetTerminalLabelCommand(el, changes);
		}
	}
	return result;
}

/**
	@brief ElementTerminalsWidget::setLiveEdit
	@param live_edit true to apply every change at once, as the properties
	panel does, false to wait for the dialog's Apply
	@return always true: this editor can be live
*/
bool ElementTerminalsWidget::setLiveEdit(bool live_edit)
{
	m_live_edit = live_edit;
	return true;
}
