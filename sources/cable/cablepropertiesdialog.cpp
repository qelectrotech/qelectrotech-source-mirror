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
#include "cablepropertiesdialog.h"

#include "cablecoreroles.h"
#include "cablecreatedialog.h"
#include "cablemanager.h"
#include "cablepart.h"
#include "cablepropertieswidget.h"
#include "editcablecommand.h"
#include <diagram.h>
#include <duplicatelabels.h>
#include <qeticons.h>
#include <qetgraphicsitem/conductor.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/terminal.h>
#include <qetproject.h>

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QStyle>
#include <QTableWidget>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QScreen>
#include <QScrollArea>
#include <QUndoStack>
#include <QVBoxLayout>

/**
	@brief CablePropertiesDialog::CablePropertiesDialog
	@param cable the cable being edited
	@param diagram the folio the line was double-clicked on, whose undo
	stack takes the edit back
	@param part the very line which was double-clicked: a core put down
	from this dialog lands on that line, never on the first line of a
	cable which stands on two folios
	@param parent
*/
CablePropertiesDialog::CablePropertiesDialog(Cable *cable,
											 Diagram *diagram,
											 CablePart *part,
											 QWidget *parent) :
	QDialog(parent),
	m_cable(cable),
	m_diagram(diagram),
	m_part(part)
{
	setWindowTitle(tr("Cable"));

	auto *layout = new QVBoxLayout(this);
	m_fields = new CablePropertiesWidget(this);
		//On a small screen the fields scroll, so OK stays in reach
	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	scroll->setWidget(m_fields);
	scroll->setMinimumWidth(m_fields->minimumSizeHint().width()
							+ style()->pixelMetric(QStyle::PM_ScrollBarExtent));
	layout->addWidget(scroll);

		//The button beside the type field: it opens the window which
		//opens when a cable line has just been drawn, in the mode where
		//it changes the type of this very cable.
	connect(m_fields, &CablePropertiesWidget::typeChangeRequested,
			this, &CablePropertiesDialog::changeTypeRequested);
	connect(m_fields, &CablePropertiesWidget::propertiesTyped,
			this, &CablePropertiesDialog::fillCoreSections);

	m_cores = new QLabel(this);
	m_cores->setWordWrap(true);
	layout->addWidget(m_cores);

		//The cores the type offers which are not on the sheet yet.
		//Double-clicking one brings it in: the line it was asked from
		//takes the mouse and the next click puts the core down there.
	m_free_label = new QLabel(tr("Unplaced cores:"), this);
	m_free_cores = new QListWidget(this);
	m_free_cores->setSelectionMode(QAbstractItemView::SingleSelection);
	m_free_cores->setAlternatingRowColors(true);
	m_free_cores->setToolTip(tr("Double-click a core to place it on the "
								"line: the line follows the mouse and a "
								"click leaves it where you aimed."));
	m_free_cores->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(m_free_cores, &QWidget::customContextMenuRequested,
			this, &CablePropertiesDialog::freeCoreMenu);
	connect(m_free_cores, &QListWidget::itemDoubleClicked,
			this, &CablePropertiesDialog::placeRequested);
	connect(m_free_cores, &QListWidget::itemActivated,
			this, &CablePropertiesDialog::placeRequested);
	layout->addWidget(m_free_label);
	layout->addWidget(m_free_cores);

		//Every core in a table (#2043): which wire it is on, to give it
		//another wire of this cable in one go, and which free cores are
		//spares. Written on OK, as the fields are.
	m_core_table = new QTableWidget(this);
	m_core_table->setColumnCount(5);
	m_core_table->setHorizontalHeaderLabels(
		{tr("Core"), tr("Color"), tr("Cross-section"), tr("Wire"),
		 tr("Spare")});
	m_core_table->verticalHeader()->hide();
	m_core_table->setSelectionMode(QAbstractItemView::NoSelection);
	m_core_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	m_core_table->horizontalHeader()->setSectionResizeMode(
				3, QHeaderView::Stretch);
	m_core_table->setToolTip(tr("Choose the wire of a core: the core that was "
								"on it takes this core's place. A free core "
								"can be marked as a spare: drawing a cable "
								"gives it to a wire only when no other core "
								"is left."));
	layout->addWidget(new QLabel(tr("Cores:"), this));
	layout->addWidget(m_core_table);
	if (m_cable)
	{
		m_table_cores = m_cable->usedCores();
		m_table_spares = m_cable->spareMarks();
		for (const CableCore &core : std::as_const(m_table_cores))
			if (!core.conductor.isNull()) {
				m_table_wires << core.conductor;
				m_wire_places.insert(core.conductor, core);
			}
	}
	fillCoreTable();

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &CablePropertiesDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &CablePropertiesDialog::reject);
	layout->addWidget(buttons);

	if (m_cable) {
		m_fields->setProperties(m_cable->properties());
	}
	fillCoreSections();
	updateCoreCount();

	fillFreeCores();

	setMinimumWidth(400);
		//Every field in sight where the screen has the room
	const QSize hint = sizeHint();
	resize(hint.width(),
		   qMin(hint.height() - scroll->sizeHint().height()
					+ m_fields->sizeHint().height(),
				screen()->availableGeometry().height() - 60));
}

/**
	@brief CablePropertiesDialog::updateCoreCount
	Say how many cores this cable has now and how many of them are wired
	to a conductor. It is said again after the type was changed, since
	the new type may hold more cores -- or fewer.
*/
void CablePropertiesDialog::updateCoreCount()
{
	if (!m_cores) return;

	if (!m_cable)
	{
		m_cores->setText(tr("No cable."));
		return;
	}

	m_cores->setText(tr("%1 of %2 cores wired to a conductor",
						"how many cores of this cable are wired",
						m_cable->usedCoreCount())
						.arg(m_cable->usedCoreCount())
						.arg(m_cable->coreCount()));
}

/**
	@brief CablePropertiesDialog::changeTypeRequested
	Open the window which opens when a cable line has just been drawn,
	in the mode where it changes the type of this very cable: he picks
	the new type there out of the cable type file, and the cable takes
	it -- cores reworked, marks redrawn -- as one single undo step.

	Whatever he typed into the form is written first, so the change and
	the typing cannot overwrite each other; and the form is filled in
	again afterwards, since pressing OK right after would otherwise
	write the old type back.
*/
void CablePropertiesDialog::changeTypeRequested()
{
	if (!m_cable) return;

	apply();

	CableCreateDialog dialog(m_diagram, m_cable, this);
	if (dialog.exec() != QDialog::Accepted) return;

	m_fields->setProperties(m_cable->properties());
	updateCoreCount();
	fillFreeCores();
		//Another type may have taken cores away: the table starts over
		//from what the cable holds now
	m_table_cores = m_cable->usedCores();
	m_table_spares = m_cable->spareMarks();
	fillCoreTable();
}

/**
	@brief CablePropertiesDialog::fillFreeCores
	List every core the type of this cable offers and which stands
	nowhere on the sheet: those are the ones he can still put down. The
	list is of no use when there is none, so it takes no room then.
*/
void CablePropertiesDialog::fillFreeCores()
{
	if (!m_free_cores) return;

	m_free_cores->clear();
	for (int i = 0; m_cable && i < m_cable->coreCount(); ++i)
	{
		if (m_cable->hasCore(i)) continue;

		const QString color = m_cable->colorOfCore(i);
		QString text = color.isEmpty() ? tr("Core %1").arg(i + 1)
									   : tr("Core %1 — %2").arg(i + 1).arg(color);
		if (m_cable->isSpare(i))
			//: a free core marked as a spare, %1 is "Core 4 — GY"
			text = tr("%1 (spare)").arg(text);
		auto *item = new QListWidgetItem(text, m_free_cores);
		item->setData(Qt::UserRole, i);
	}

	const bool any = m_part && m_free_cores->count() > 0;
	m_free_label->setVisible(any);
	m_free_cores->setVisible(any);
	if (!any) return;

		//As high as the entries it really shows, six of them at most:
		//a handful of free cores must not turn the dialog into a wall.
	const int row = qMax(m_free_cores->sizeHintForRow(0), 18);
	m_free_cores->setFixedHeight(row * qMin(6, m_free_cores->count())
								 + 2 * m_free_cores->frameWidth() + 4);
}

/**
	@brief CablePropertiesDialog::placeRequested
	He picked one of the cores which stand nowhere: whatever is typed in
	the form is written first, the dialog closes, and the line he asked
	it from takes the mouse -- so the core goes onto that very line, and
	the next click leaves it standing there.
	@param item the entry he double-clicked
*/
void CablePropertiesDialog::placeRequested(QListWidgetItem *item)
{
		//A double click reports itself twice on some platforms (once as
		//activated, once as double-clicked): the first one takes the
		//mouse away, the second must not ask for it again.
	if (!item || !m_part || m_placing) return;

	m_placing = true;
	const int core = item->data(Qt::UserRole).toInt();
	QPointer<CablePart> part = m_part;

	apply();
	QDialog::accept();

	part->startPlacingCore(core);
}

/**
	@brief CablePropertiesDialog::freeCoreMenu
	The small menu a right click on a core which stands nowhere opens:
	one entry, doing what a double click does -- this dialog writes
	whatever he typed, closes itself, the line he asked it from takes
	the mouse, the mark shows on that line at once and the mouse is put
	down there, so that the very next click leaves the core standing on
	that line.

	@param pos where he right-clicked, in list coordinates
*/
void CablePropertiesDialog::freeCoreMenu(const QPoint &pos)
{
	QListWidgetItem *item = m_free_cores ? m_free_cores->itemAt(pos) : nullptr;
	if (!item || !m_part || m_placing) return;

	m_free_cores->setCurrentItem(item);

	QMenu menu(m_free_cores);
	QAction *place = menu.addAction(tr("Place this core on the line"));
	place->setIcon(QET::Icons::Cable);

	if (menu.exec(m_free_cores->viewport()->mapToGlobal(pos)) == place) {
			//Gone before he is sent off: this dialog is closing, the
			//mouse goes to the line and nothing may be left standing
			//over the place it is sent to.
		menu.hide();
		placeRequested(item);
	}
}

/**
	@brief CablePropertiesDialog::accept
	Whatever was typed here is written into the cable as one undo step,
	and the cable works out the cable field of every conductor it feeds
	again on its own: rename the cable and every drawing which shows it
	follows.
*/
void CablePropertiesDialog::accept()
{
	apply();
	QDialog::accept();
}

/**
	@brief CablePropertiesDialog::apply
	Everything the form holds goes into the cable as one single undo
	step -- and only when something really changed, so that closing the
	dialog by any means leaves no step of undo to walk back through.
*/
void CablePropertiesDialog::apply()
{
	if (!m_cable) return;

		//A cross-section still being typed in the table: a button which
		//takes no focus does not end that typing
	const QStringList sections = shownSections();
	for (int i = 0; i < m_core_table->rowCount(); ++i) {
		auto *section = qobject_cast<QComboBox *>(
					m_core_table->cellWidget(i, 2));
		if (section && section->currentText().trimmed() != sections.value(i))
			setCoreSection(i, section->currentText());
	}

	QList<QUndoCommand *> steps;
	const CableProperties before = m_cable->properties();
	const CableProperties after = m_fields->properties();
	if (after != before)
		steps << new ChangeCablePropertiesCommand(m_cable, before, after);

		//The table: compared core by core, whatever order they are in
	const QList<CableCore> cores_before = m_cable->usedCores();
	QList<CableCore> cores_after = m_table_cores;
	std::sort(cores_after.begin(), cores_after.end(),
			  [](const CableCore &a, const CableCore &b) {return a.core < b.core;});
	if (cores_after != cores_before)
		steps << new ChangeCableCoresCommand(m_cable, cores_before, cores_after,
			QCoreApplication::translate("ChangeCableCoresCommand",
										"Change the wires of cable cores"));
		//The ticks of the free cores, and the marks of the wired ones
		//left as they were (Cable::spareMarks())
	const QList<int> spares_before = m_cable->spareMarks();
	QList<int> spares_after;
	for (int core = 0; core < m_cable->coreCount(); ++core)
	{
		bool wired = false;
		for (const CableCore &c : std::as_const(cores_after))
			wired = wired || c.core == core;
		if (wired ? spares_before.contains(core) : m_table_spares.contains(core))
			spares_after << core;
	}
	if (spares_after != spares_before)
		steps << new ChangeCableSparesCommand(m_cable, spares_before, spares_after);

	if (steps.isEmpty()) return;
	if (!m_diagram)
	{
		for (QUndoCommand *step : std::as_const(steps)) {
			step->redo();
			delete step;
		}
		return;
	}
	QUndoStack &stack = m_diagram->undoStack();
	if (steps.size() > 1)
		stack.beginMacro(tr("Edit a cable"));
	for (QUndoCommand *step : std::as_const(steps)) stack.push(step);
	if (steps.size() > 1) stack.endMacro();
}

/**
	@brief CablePropertiesDialog::wireText
	@param conductor
	@return the wire's number and where its two ends land, "12  -K1:A1 – -X1:3"
*/
QString CablePropertiesDialog::wireText(const QUuid &conductor) const
{
	QETProject *project = m_cable ? qobject_cast<QETProject *>(m_cable->parent()) : nullptr;
	Conductor *wire = project ? CableManager::conductorByUuid(project, conductor) : nullptr;
	if (!wire) return tr("Wire");

	QStringList ends;
	for (Terminal *end : {wire->terminal1, wire->terminal2})
	{
		Element *element = end ? end->parentElement() : nullptr;
		if (!element) continue;
		const QString label = DuplicateLabels::displayedLabel(element).trimmed();
		const QString name = end->name().trimmed();
		ends << (name.isEmpty() ? label : QStringLiteral("%1:%2").arg(label, name));
	}
	const QString number = wire->properties().text.trimmed();
	const QString where = ends.join(QStringLiteral(" – "));
	if (number.isEmpty()) return where.isEmpty() ? tr("Wire") : where;
	return where.isEmpty() ? number : QStringLiteral("%1  %2").arg(number, where);
}

/**
	@brief CablePropertiesDialog::setCoreWire
	@param core
	@param conductor the wire to put it on, null to take it off its wire
*/
void CablePropertiesDialog::setCoreWire(int core, const QUuid &conductor)
{
	int mine = -1, other = -1;
	for (int i = 0; i < m_table_cores.size(); ++i)
	{
		if (m_table_cores.at(i).core == core) mine = i;
		else if (!conductor.isNull() && m_table_cores.at(i).conductor == conductor) other = i;
	}

		//The wire it already has: nothing to do, and its mark must not
		//be put back where it stood when the dialog opened
	if (mine >= 0 && m_table_cores.at(mine).conductor == conductor) return;

	if (conductor.isNull())
	{
		if (mine >= 0) m_table_cores.removeAt(mine);
	}
	else if (other >= 0)
	{
			//This core takes the place of the one on that wire -- its
			//mark too, which stands where the line crosses the wire --
			//and that one takes this core's old place, or becomes free
		const CableCore taken = m_table_cores.at(other);
		CableCore moved = taken;
		moved.core = core;
		if (mine >= 0)
		{
			CableCore back = m_table_cores.at(mine);
			back.core = taken.core;
			m_table_cores[other] = back;
			m_table_cores[mine] = moved;
		}
		else
		{
			m_table_cores[other] = moved;
		}
	}
	else if (m_wire_places.contains(conductor))
	{
			//A wire no core holds any more, taken off it in this table
		CableCore moved = m_wire_places.value(conductor);
		moved.core = core;
		if (mine >= 0) m_table_cores[mine] = moved;
		else m_table_cores << moved;
	}
	fillCoreTable();
}

/**
	@brief CablePropertiesDialog::fillCoreTable
*/
void CablePropertiesDialog::fillCoreTable()
{
	if (!m_core_table) return;
	m_core_table->clearContents();
	const int count = m_cable ? m_cable->coreCount() : 0;
	m_core_table->setRowCount(count);
	m_core_table->setVisible(count > 0);
	if (!count) return;

	bool has_protective = false;
	for (const QString &colour : m_cable->coreColors())
		has_protective = has_protective || CableCoreRoles::isProtectiveColour(colour);
	QETProject *project = qobject_cast<QETProject *>(m_cable->parent());

	for (int i = 0; i < count; ++i)
	{
		QUuid on;
		for (const CableCore &core : std::as_const(m_table_cores))
			if (core.core == i) on = core.conductor;

		auto *number = new QTableWidgetItem(QString::number(i + 1));
		const QString colour = m_cable->colorOfCore(i);
		auto *colour_item = new QTableWidgetItem(colour);
			//A core on the wrong wire says so where it is listed
		if (Conductor *wire = (!on.isNull() && project)
				? CableManager::conductorByUuid(project, on) : nullptr)
		{
			const QString why = CableCoreRoles::mismatch(colour, has_protective,
														 CableCoreRoles::properties(wire));
			if (!why.isEmpty())
			{
				number->setIcon(style()->standardIcon(QStyle::SP_MessageBoxWarning));
				number->setToolTip(why);
			}
		}
		m_core_table->setItem(i, 0, number);
		m_core_table->setItem(i, 1, colour_item);

			//Written into the field of the cable, which says it for all
			//the cores (Cable::joinedSections()), and read back from it
		QComboBox *section = CablePropertiesWidget::newSectionBox(m_core_table);
			//A size in mm² and nothing else can be typed here
		section->lineEdit()->setValidator(new QRegularExpressionValidator(
			QRegularExpression(QStringLiteral(
				"^\\s*\\d*[.,]?\\d*\\s*m{0,2}[²2]?\\s*$"),
				QRegularExpression::CaseInsensitiveOption), section));
		connect(section, &QComboBox::activated, this, [this, i, section]() {
			setCoreSection(i, section->currentText());
		});
		connect(section->lineEdit(), &QLineEdit::editingFinished,
				this, [this, i, section]() {
			setCoreSection(i, section->currentText());
		});
		m_core_table->setCellWidget(i, 2, section);

		auto *wires = new QComboBox(m_core_table);
		wires->addItem(tr("Not on a wire"), QUuid());
		for (const QUuid &wire : std::as_const(m_table_wires))
			wires->addItem(wireText(wire), wire);
		wires->setCurrentIndex(qMax(0, wires->findData(on)));
		connect(wires, &QComboBox::activated, this, [this, i, wires](int index) {
			setCoreWire(i, wires->itemData(index).toUuid());
		});
		m_core_table->setCellWidget(i, 3, wires);

		auto *spare = new QCheckBox(m_core_table);
		spare->setChecked(on.isNull() && m_table_spares.contains(i));
		spare->setEnabled(on.isNull());
		connect(spare, &QCheckBox::toggled, this, [this, i](bool checked) {
			m_table_spares.removeAll(i);
			if (checked) m_table_spares << i;
		});
		m_core_table->setCellWidget(i, 4, spare);
	}
	fillCoreSections();
	m_core_table->resizeColumnToContents(0);
	m_core_table->resizeColumnToContents(1);
	m_core_table->resizeColumnToContents(4);
	const int rows = qMin(count, 8);
	m_core_table->setFixedHeight(m_core_table->horizontalHeader()->height()
								 + rows * m_core_table->verticalHeader()->defaultSectionSize()
								 + 2 * m_core_table->frameWidth());
}

/**
	@brief CablePropertiesDialog::shownSections
	@return the cross-section of each core, as the field of the cable
	says it now, written or not
*/
QStringList CablePropertiesDialog::shownSections() const
{
	const int count = m_cable ? m_cable->coreCount() : 0;
	const QString typed = m_fields->properties().cross_section;
	const QStringList sections = Cable::mixedSections(typed, count);
	return sections.isEmpty() ? QStringList(count, typed) : sections;
}

/**
	@brief CablePropertiesDialog::canSetCoreSection
	@param sections the cross-section of each core now
	@return true when one core can be given another one without losing
	that of the others: a list holds sizes only, not "1.5 mm² Cu"
*/
bool CablePropertiesDialog::canSetCoreSection(const QStringList &sections)
{
	for (const QString &section : sections) {
		if (!section.isEmpty() && Cable::plainSection(section).isEmpty())
			return false;
	}
	return true;
}

/**
	@brief CablePropertiesDialog::fillCoreSections
	Show in the table the cross-section each core gets from the field.
*/
void CablePropertiesDialog::fillCoreSections()
{
	if (!m_core_table || !m_cable) return;

	const QStringList sections = shownSections();
	const bool can_set = canSetCoreSection(sections);
	for (int i = 0; i < m_core_table->rowCount(); ++i)
	{
		auto *section = qobject_cast<QComboBox *>(
					m_core_table->cellWidget(i, 2));
		if (!section) continue;
		const QString text = sections.value(i);
		if (section->currentText() != text)
		{
				//The arrow keys start from what is shown
			section->setCurrentIndex(section->findText(text));
			section->setEditText(text);
		}
		section->setEnabled(can_set);
		section->setToolTip(can_set ? QString()
			: tr("The cross-section of the cable is not a plain size in mm². "
				 "Choose one for all cores first, then set the cores which "
				 "differ."));
	}
}

/**
	@brief CablePropertiesDialog::setCoreSection
	Give one core a cross-section, the others keeping theirs.
	@param core
	@param text what was picked or typed; empty for none. Anything which
	is no size is refused: the table shows again what the core had.
*/
void CablePropertiesDialog::setCoreSection(int core, const QString &text)
{
	QStringList sections = shownSections();
	if (core < 0 || core >= sections.size()) return;
	if (text.trimmed() == sections.at(core)) return;
	if (!canSetCoreSection(sections)) return;

		//0 is a core without a size, as it is in a list
	static const QRegularExpression none_rx(
				QStringLiteral("^\\s*(?:0+(?:[.,]0*)?)?\\s*$"));
	const QString section = Cable::plainSection(text);
	if (!section.isEmpty() || none_rx.match(text).hasMatch())
	{
			//A list holds sizes only, all written the same way: this
			//field is in mm², so "0.75" becomes "0.75 mm²", on purpose
		for (QString &other : sections) other = Cable::plainSection(other);
		sections[core] = section;
		m_fields->setCrossSection(Cable::joinedSections(sections));
	}
	fillCoreSections();
}
