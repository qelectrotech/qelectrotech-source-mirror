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
#include "conductorpropertieseditorwidget.h"
#include <undocommand/dissolvereportlinkscommand.h>
#include <qetproject.h>

#include <bridge/bridgemanager.h>

#include <conductormultiedit.h>
#include <diagram.h>
#include <qetgraphicsitem/conductor.h>
#include "conductorpropertieswidget.h"
#include <qtextorientationspinboxwidget.h>

#ifdef BUILD_WITHOUT_KF
#	include "nokde/kcolorbutton.h"
#else
#	include <KColorButton>
#endif

#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QGroupBox>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QSettings>
#include <QSizePolicy>
#include <QSlider>
#include <QVBoxLayout>

/**
	@brief ConductorPropertiesEditorWidget::ConductorPropertiesEditorWidget
	@param conductors : conductors to edit
	@param parent : parent widget
*/
ConductorPropertiesEditorWidget::ConductorPropertiesEditorWidget(
		const QList<Conductor *> &conductors, QWidget *parent) :
	PropertiesEditorWidget(parent),
	m_cpw(new ConductorPropertiesWidget(this))
{
	// The conductor widget is dialog-sized (min width ~600px), far too wide for
	// a dock. Host it in a scroll area with a small minimum width so the dock
	// can be dragged to any width (a scrollbar appears when narrower than the
	// content). QET already persists dock geometry across restarts via
	// QETDiagramEditor save/restoreState, so the chosen width is remembered.
	// "Apply to all conductors of the potential": same semantics as the modal
	// dialog's checkbox (ConductorPropertiesDialog::applyAll), pinned at the top
	// of the panel so it stays visible above the scrolling tabs (#500). Unlike
	// the dialog the choice is persisted, so a user who always wants it on (or
	// off) sets it once. It is a child of this editor, not of m_cpw, so it is
	// deliberately outside the live-edit signal wiring in connectChangeSignals()
	// (toggling it must not push an edit, only change how the next edit applies).
	// Reuse the modal dialog's exact wording for consistency (and so the
	// existing translation applies).
	m_apply_all_cb = new QCheckBox(
		tr("Apply properties to all conductors of this potential"),
		this);
	m_apply_all_cb->setChecked(QSettings().value(
		QStringLiteral("diagrameditor/conductor_apply_all"), true).toBool());
	connect(m_apply_all_cb, &QCheckBox::toggled, this, [](bool on) {
		QSettings().setValue(
			QStringLiteral("diagrameditor/conductor_apply_all"), on);
	});

		//Shown only when several conductors are selected: the fields hold
		//the first one's values, and only the edited ones reach the others.
	m_count_label = new QLabel(this);
	m_count_label->setWordWrap(true);
	m_count_label->hide();

		//The block of a global overwrite, the modal dialog's checkbox in
		//the dock (#see ConductorPropertiesDialog): it is a property of
		//the conductors the panel edits, so ticking it here pushes an
		//edit of its own, unlike the "apply to all" setting above it.
	m_block_overwrite_cb = new QCheckBox(
		tr("Block global overwrite"), this);
	m_block_overwrite_cb->setObjectName(
		QStringLiteral("m_block_overwrite_cb"));
	m_block_overwrite_cb->setToolTip(
		tr("An edit made on the whole potential leaves this conductor "
		   "alone. The other conductors of the potential are edited as "
		   "usual, and no other conductor is blocked."));
		//Three states, so a selection holding a blocked and an
		//unblocked wire says so with a dash instead of showing the
		//first wire's state as if it were the selection's
	m_block_overwrite_cb->setTristate(true);
	m_block_overwrite_cb->hide();
		//One click means one thing: "block" from off or from the dash,
		//"unblock" from on. Qt steps a three-state box
		//Unchecked -> PartiallyChecked -> Checked -> Unchecked, so
		//left to itself a click from off would land on the dash, which
		//changes nothing -- and the reload at the end of apply() would
		//put the tick straight back. The edit goes with the click here
		//rather than through toggled(), which runs while the box still
		//sits on the state the click came from.
	connect(m_block_overwrite_cb, &QCheckBox::clicked, this, [this](bool) {
		const Qt::CheckState target = m_shown_block_state == Qt::Checked
			? Qt::Unchecked : Qt::Checked;
		if (m_block_overwrite_cb->checkState() != target)
			m_block_overwrite_cb->setCheckState(target);
		if (isLiveEdit())
			apply();
	});

	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setWidget(m_cpw);
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(m_count_label);
	layout->addWidget(m_apply_all_cb);
	layout->addWidget(m_block_overwrite_cb);
	layout->addWidget(scroll);
	setMinimumWidth(120);
	// Expand vertically to fill the dock like the other editors do (otherwise
	// the panel sits at its small size hint with empty space below it, #500),
	// while keeping a minimum height so it stays usable when the dock is short.
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
	setMinimumHeight(200);
		//Enter in a field (Function, Section...) is not used by the field: it
		//goes on to the checkable "Multifilaire" or "Unifilaire" group box
		//around it, which takes it as a click and switches the wire between
		//multi-line and single-line. The modal dialog never shows this, its
		//OK button takes Enter; here nothing does, so stop it at the box.
	for (auto *gb : m_cpw->findChildren<QGroupBox *>())
		if (gb->isCheckable())
			gb->installEventFilter(this);

	setDisabled(true);
	setConductors(conductors);
}

/**
	@brief ConductorPropertiesEditorWidget::eventFilter
	Swallow Enter on the checkable group boxes, see the constructor.
*/
bool ConductorPropertiesEditorWidget::eventFilter(QObject *watched, QEvent *event)
{
	if (event->type() == QEvent::KeyPress
		|| event->type() == QEvent::KeyRelease)
	{
		const int key = static_cast<QKeyEvent *>(event)->key();
		if (key == Qt::Key_Return || key == Qt::Key_Enter)
			return true;
	}
	return PropertiesEditorWidget::eventFilter(watched, event);
}

ConductorPropertiesEditorWidget::~ConductorPropertiesEditorWidget()
{}

/**
	@brief ConductorPropertiesEditorWidget::setConductors
	Set (or change) the conductors whose properties are edited.
	@param conductors
*/
void ConductorPropertiesEditorWidget::setConductors(
		const QList<Conductor *> &conductors)
{
	if (conductors.isEmpty()) return;

	for (const QPointer<Conductor> &c : std::as_const(m_conductors))
		if (c)
			disconnect(c, &Conductor::propertiesChange,
					   this, &ConductorPropertiesEditorWidget::scheduleUpdateUi);
	m_conductors.clear();

		//The scene gives no order for its selection: sort, so the same
		//wires always show the same "first" one.
	QList<Conductor *> sorted = conductors;
	ConductorMultiEdit::sortByPosition(sorted, [](Conductor *c) {
		return c->sceneBoundingRect().topLeft();
	});

	for (Conductor *c : std::as_const(sorted))
	{
		m_conductors << c;
			//Keep the dock in sync when a conductor is edited elsewhere (e.g.
			//the modal "Edit conductor" dialog); otherwise a stale snapshot
			//would be written back on the next apply() and overwrite that
			//change (issue #500). One edit of N conductors emits N signals:
			//they are gathered into one reload.
		connect(c, &Conductor::propertiesChange,
				this, &ConductorPropertiesEditorWidget::scheduleUpdateUi,
				Qt::UniqueConnection);
	}

	const int count = conductors.size();
	m_count_label->setText(
		tr("%n conductors selected: only the fields you change are applied to them.",
		   "selection properties panel", count));
	m_count_label->setVisible(count > 1);

		//The "Customize..." button of the stroke with colour and
		//section edits the drawing of the project these conductors
		//are on
	QETProject *project = sorted.first()->diagram()
			? sorted.first()->diagram()->project()
			: nullptr;
	m_cpw->setProject(project);
		//The potential types of that project, offered here as in the
		//conductor's own dialog: choosing one is one click on the
		//conductor and one on the type
	if (project) {
		m_cpw->setPotentialTypes(project->potentialTypes());
	}

	setEnabled(true);
	updateUi();
}

/**
	@brief ConductorPropertiesEditorWidget::firstConductor
	@return the first edited conductor still alive, its values are the ones
	shown, or nullptr
*/
Conductor *ConductorPropertiesEditorWidget::firstConductor() const
{
	for (const QPointer<Conductor> &c : m_conductors)
		if (c)
			return c;
	return nullptr;
}

/**
	@brief ConductorPropertiesEditorWidget::apply
	Push the edit onto the diagram's undo stack.
*/
void ConductorPropertiesEditorWidget::apply()
{
	// Ignore the field-change signals emitted while the widget is being loaded
	// programmatically (updateUi/reset): mid-load the widget holds a partial
	// state that must not be committed onto the conductor.
	if (m_updating) return;
	Conductor *first = firstConductor();
	if (!first || !first->diagram()) return;
	if (QUndoCommand *undo = associatedUndo())
		first->diagram()->undoStack().push(undo);
	updateUi();
}

/**
	@brief ConductorPropertiesEditorWidget::scheduleUpdateUi
	Reload the widget once the current event is done, however many
	conductors changed in it.
*/
void ConductorPropertiesEditorWidget::scheduleUpdateUi()
{
	if (m_update_pending) return;
	m_update_pending = true;
	QMetaObject::invokeMethod(this, [this]() {
		if (m_update_pending) updateUi();
	}, Qt::QueuedConnection);
}

/**
	@brief ConductorPropertiesEditorWidget::setLiveEdit
	In live-edit mode (how the dock uses every editor), each field change is
	applied immediately instead of via an explicit apply() call. Without this
	override the base class is a no-op and edits in the dock were never applied
	(issue #500).
	@param live_edit true to enable live edit
	@return always true
*/
bool ConductorPropertiesEditorWidget::setLiveEdit(bool live_edit)
{
	if (m_live_edit == live_edit) return true;
	m_live_edit = live_edit;

	if (m_live_edit) connectChangeSignals();
	else             disconnectChangeSignals();

	return true;
}

/**
	@brief ConductorPropertiesEditorWidget::connectChangeSignals
	Wire every editable control of the hosted ConductorPropertiesWidget to
	apply(). Commit-style signals (editingFinished / activated / toggled /
	sliderReleased) are used rather than per-keystroke ones so each edit yields
	a single, clean undo step. Loading the widget programmatically (updateUi)
	also fires some of these, but apply() is a no-op then because
	associatedUndo() returns nullptr when the properties are unchanged.
*/
void ConductorPropertiesEditorWidget::connectChangeSignals()
{
	if (!m_cpw) return;

	const auto add = [this](QMetaObject::Connection c) {
		m_live_connections << c;
	};

	add(connect(m_cpw, &ConductorPropertiesWidget::colorCodePicked,
				this, &ConductorPropertiesEditorWidget::apply));
		//The block checkbox is deliberately not wired here: while Qt
		//is still moving it, toggled() runs and the box still reads as
		//it was, so the edit finds nothing to change and the reload at
		//the end of apply() puts the tick straight back. It is applied
		//from clicked() instead, where the state is settled
		//(@see the constructor).
	for (auto *w : m_cpw->findChildren<QLineEdit *>())
		add(connect(w, &QLineEdit::editingFinished,
					this, &ConductorPropertiesEditorWidget::apply));
	for (auto *w : m_cpw->findChildren<QAbstractSpinBox *>())
		add(connect(w, &QAbstractSpinBox::editingFinished,
					this, &ConductorPropertiesEditorWidget::apply));
	for (auto *w : m_cpw->findChildren<QComboBox *>())
		add(connect(w, QOverload<int>::of(&QComboBox::activated),
					this, &ConductorPropertiesEditorWidget::apply));
	for (auto *w : m_cpw->findChildren<QSlider *>())
		add(connect(w, &QSlider::sliderReleased,
					this, &ConductorPropertiesEditorWidget::apply));
	for (auto *w : m_cpw->findChildren<KColorButton *>())
		add(connect(w, &KColorButton::changed,
					this, &ConductorPropertiesEditorWidget::apply));
	for (auto *w : m_cpw->findChildren<QTextOrientationSpinBoxWidget *>())
		add(connect(w, QOverload<>::of(&QTextOrientationSpinBoxWidget::editingFinished),
					this, &ConductorPropertiesEditorWidget::apply));
	// Checkboxes and the checkable group boxes (single/multi wire, bicolor…).
	for (auto *w : m_cpw->findChildren<QAbstractButton *>())
		if (w->isCheckable())
			add(connect(w, &QAbstractButton::toggled,
						this, &ConductorPropertiesEditorWidget::apply));
	for (auto *w : m_cpw->findChildren<QGroupBox *>())
		if (w->isCheckable())
			add(connect(w, &QGroupBox::toggled,
						this, &ConductorPropertiesEditorWidget::apply));
}

/**
	@brief ConductorPropertiesEditorWidget::disconnectChangeSignals
	Tear down the live-edit connections made by connectChangeSignals().
*/
void ConductorPropertiesEditorWidget::disconnectChangeSignals()
{
	for (const QMetaObject::Connection &c : m_live_connections)
		disconnect(c);
	m_live_connections.clear();
}

/**
	@brief ConductorPropertiesEditorWidget::reset
	Discard the in-progress edit, restoring what the widget showed.
*/
void ConductorPropertiesEditorWidget::reset()
{
	if (!firstConductor()) return;
	m_updating = true;
	m_cpw->setProperties(m_shown);
	m_block_overwrite_cb->setCheckState(m_shown_block_state);
	m_updating = false;
}

/**
	@brief ConductorPropertiesEditorWidget::updateUi
	Reload the widget from the conductors (e.g. when the selection
	changes): the first one's values, with the text fields they do not
	agree on left blank.
*/
void ConductorPropertiesEditorWidget::updateUi()
{
	m_update_pending = false;
	QList<ConductorProperties> list;
	for (const QPointer<Conductor> &c : std::as_const(m_conductors))
		if (c)
			list << c->properties();
	if (list.isEmpty()) return;

	const auto mixed = ConductorMultiEdit::mixedTextFields(list);
	m_updating = true;
	m_cpw->setProperties(ConductorMultiEdit::shown(list, mixed));
	m_cpw->setMixedTextFields(mixed);
	m_cpw->setTextLocked(list.size() > 1);
		//Read back rather than keep the conductor's own values: a value the
		//widget cannot show exactly must not count as an edit.
	m_shown = m_cpw->properties();
		//The block has no field of its own in the widget: the box shows
		//what the selected conductors agree on, a dash when they do
		//not, and ticking or unticking it is an edit of its own
	bool all_blocked = true;
	bool none_blocked = true;
	for (const ConductorProperties &p : std::as_const(list)) {
		all_blocked = all_blocked && p.m_block_global_overwrite;
		none_blocked = none_blocked && !p.m_block_global_overwrite;
	}
	m_shown_block_state = all_blocked ? Qt::Checked
		: none_blocked ? Qt::Unchecked : Qt::PartiallyChecked;
	m_block_overwrite_cb->setCheckState(m_shown_block_state);
		//What the box reports is what the edit starts from, the dash
		//included: as long as the user leaves it alone, no edit writes
		//the block over any of the selected conductors. The state is
		//read rather than isChecked(), which does not say what a dash
		//means.
	m_shown.m_block_global_overwrite =
		m_shown_block_state == Qt::Checked;
	m_block_overwrite_cb->setVisible(true);
	m_updating = false;
}

/**
	@brief ConductorPropertiesEditorWidget::associatedUndo
	@return the edit as one undo step, or nullptr if nothing changes.

	Only the fields the user changed are applied, to each edited conductor:
	with several conductors selected, each keeps its own text, function,
	cable... unless that is the field being edited.

	When "apply to all" is ticked, every conductor on the same potential as
	an edited one is updated too, in the same undo step (one undo reverts
	them all), as the modal dialog does
	(ConductorPropertiesDialog::PropertiesDialog). A terminal element with
	its function separation enabled is not crossed by any of that -- its
	other side keeps its own text, function, color... -- but what the node
	itself describes still crosses: the voltage / protocol and the drawing
	of the wire (@see Conductor::functionSeparatedConductors).
*/
QUndoCommand *ConductorPropertiesEditorWidget::associatedUndo() const
{
		//Most calls are a field losing focus with nothing edited: answer
		//before walking the potentials.
	ConductorProperties edited = m_cpw->properties();
		//The block is not one of the widget's fields: it comes from the
		//checkbox of the panel, and only the conductors the user picked
		//themselves take it, and only when the box itself was ticked or
		//unticked (@see ConductorMultiEdit::undo). A dash, which says
		//the selection disagrees, changes nothing.
	edited.m_block_global_overwrite =
		m_block_overwrite_cb->checkState() == Qt::Checked;
	if (edited == m_shown) return nullptr;

	QList<Conductor *> selected;
	for (const QPointer<Conductor> &c : m_conductors)
		if (c)
			selected << c.data();
	const QSet<Conductor *> picked(selected.begin(), selected.end());

		//A name written over a potential stays on the folio it is written
		//on in a project chaining its reports by the wire function: the
		//folio report links of the potential go first, and the chaining
		//makes them again with the new name
	const bool renames = edited.m_function != m_shown.m_function;
	const Conductor *first = selected.value(0, nullptr);
	QETProject *project = first && first->diagram() ? first->diagram()->project() : nullptr;
	const bool stop_at_report_links = renames && project
			&& project->chainsByWireFunction();

	QSet<Conductor *> function_separated;
	const QList<Conductor *> targets = ConductorMultiEdit::targets(
		selected, m_apply_all_cb && m_apply_all_cb->isChecked(),
		&function_separated, stop_at_report_links);

		//A bridge sits across the terminals it lands on, so the voltage
		//of one of their wires reaches every wire of every terminal of it
		//-- and only the voltage crosses a bridge, never the function and
		//never the drawing, unlike a function separation. Those wires go
		//with the edit the voltage-only way.
	QList<Conductor *> all_targets = targets;
	QSet<Conductor *> bridge_reached;
	if (!targets.isEmpty() && targets.first()->diagram())
	{
		const auto over_bridges = BridgeManager::conductorsOverBridges(
					targets.first()->diagram()->project(), targets);
		for (Conductor *conductor : over_bridges)
		{
				//A conductor blocking a global overwrite is left alone,
				//the way targets() already left it out of the list
			if (conductor && !all_targets.contains(conductor)
				&& !conductor->properties().m_block_global_overwrite)
			{
				all_targets << conductor;
				bridge_reached.insert(conductor);
			}
		}
	}

		//The links go first and come back last: one undo step carries the
		//edit and the links it took away
	auto *undo = new QUndoCommand();
	if (stop_at_report_links) {
		new DissolveReportLinksCommand(selected, undo);
	}
	return ConductorMultiEdit::undo(all_targets, m_shown, edited,
					function_separated, undo, bridge_reached,
					picked);
}

/**
	@brief ConductorPropertiesEditorWidget::title
	@return the panel title.
*/
QString ConductorPropertiesEditorWidget::title() const
{
	return tr("Conductor");
}
