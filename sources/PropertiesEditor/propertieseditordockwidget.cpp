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
#include "propertieseditordockwidget.h"
#include "ui_propertieseditordockwidget.h"
#include "propertieseditorwidget.h"

#include <QAbstractScrollArea>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QEvent>
#include <QMainWindow>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>

/**
	@brief PropertiesEditorDockWidget::PropertiesEditorDockWidget
	Constructor
	@param parent : parent widget
*/
PropertiesEditorDockWidget::PropertiesEditorDockWidget(QWidget *parent) :
	QDockWidget(parent),
	ui(new Ui::PropertiesEditorDockWidget)
{
	ui->setupUi(this);
		// The editors scroll when the dock is lower than they are, rather
		// than spilling over the dock below; see fitScrollArea()
	ui->m_scroll_contents->installEventFilter(this);
		// The background of the dock, not of a text field, in every theme
	ui->m_scroll_area->setBackgroundRole(QPalette::Window);
	ui->m_scroll_area->viewport()->setBackgroundRole(QPalette::Window);
	ui->m_scroll_contents->setAutoFillBackground(false);
	fitScrollArea();
		// Tabbed or not can change without the selection changing
	connect(this, &QDockWidget::dockLocationChanged,
		this, &PropertiesEditorDockWidget::updateSizeConstraint);
	connect(this, &QDockWidget::topLevelChanged,
		this, &PropertiesEditorDockWidget::updateSizeConstraint);
	connect(this, &QDockWidget::visibilityChanged,
		this, &PropertiesEditorDockWidget::updateSizeConstraint);
		// The heights kept for the docks of the area are out of date once
		// this dock floats: the user may resize them meanwhile. Floated
		// while empty, the window is only its title bar high
	connect(this, &QDockWidget::topLevelChanged, this, [this](bool floating) {
		m_grow_when_filled = floating && m_editor_list.isEmpty();
		if (floating) {
			m_area_docks.clear();
			m_area_heights.clear();
		}
	});
}

/**
	@brief PropertiesEditorDockWidget::~PropertiesEditorDockWidget
	Destructor
*/
PropertiesEditorDockWidget::~PropertiesEditorDockWidget()
{
	clear();
	delete ui;
}

/**
	@brief PropertiesEditorDockWidget::clear
	Remove all editor present in this dock and delete it.
	They also disabled the button box at the bottom of this dock
*/
void PropertiesEditorDockWidget::clear()
{
	if (!m_editor_list.isEmpty())
		rememberHeight();

	foreach (PropertiesEditorWidget *editor, m_editor_list)
	{
		m_editor_list.removeOne(editor);
		ui->m_main_vlayout->removeWidget(editor);
		delete editor;
	}

	m_editor_list.clear();
	updateSizeConstraint();
}

/**
	@brief PropertiesEditorDockWidget::apply
	Call the apply method for each editor present in this dock
*/
void PropertiesEditorDockWidget::apply()
{
	foreach(PropertiesEditorWidget *editor, m_editor_list)
		editor->apply();
}

/**
	@brief PropertiesEditorDockWidget::reset
	Call the reset method for each editor present in this widget
*/
void PropertiesEditorDockWidget::reset()
{
	foreach(PropertiesEditorWidget *editor, m_editor_list)
		editor->reset();
}

/**
	@brief PropertiesEditorDockWidget::addEditor
	Add an editor in this dock at index in the main vertical layout
	(note the button box are displayed at bottom of this layout by default)
	When an editor is added, we enable the button box
	@param editor : editor to add;
	@param index : index of editor in the layout
	@return true if was added (or already add)
	or false if can't be add (editor = nullptr)
*/
bool PropertiesEditorDockWidget::addEditor(PropertiesEditorWidget *editor,
					   int index)
{
	if (!editor) return false;
	if (m_editor_list.contains(editor)) return true;

	const bool was_empty = m_editor_list.isEmpty();
	ui -> m_main_vlayout -> insertWidget(index, editor);
	m_editor_list << editor;
	if (was_empty)
		restoreHeight();
	updateSizeConstraint();
	return true;
}

/**
	@brief PropertiesEditorDockWidget::editors
	@return all editor used in this dock
*/
QList<PropertiesEditorWidget *> PropertiesEditorDockWidget::editors() const
{
	return m_editor_list;
}

/**
	@brief PropertiesEditorDockWidget::removeEditor
	Remove editor from this dock.
	The editor wasn't delete a the end of this method
	If the editor was the last on this widget, we disabled the button box
	@param editor : editor to remove
	@return true on success, else false
*/
bool PropertiesEditorDockWidget::removeEditor(PropertiesEditorWidget *editor)
{
	if (m_editor_list.size() == 1 && m_editor_list.first() == editor)
		rememberHeight();

	bool result = m_editor_list.removeOne(editor);
	if (result)
		ui -> m_main_vlayout -> removeWidget(editor);
	updateSizeConstraint();

	return result;
}

/**
	@brief PropertiesEditorDockWidget::rememberHeight
	The dock shrinks to its title bar while it has no editor, and the
	other docks of its area take the room. Keep the heights the docks
	of the area have now, the heights the user gave them, to give them
	back when an editor comes back.
*/
void PropertiesEditorDockWidget::rememberHeight()
{
		// Still the shrunk height: the last editor came and went
		// before the heights were given back
	if (m_restore_pending || isFloating() || !isVisible())
		return;
		// A tabbed dock does not shrink: nothing to give back
	if (isTabbed()) {
		m_area_docks.clear();
		m_area_heights.clear();
		return;
	}
	auto main_window = qobject_cast<QMainWindow *>(parentWidget());
	if (!main_window)
		return;

	m_area_docks.clear();
	m_area_heights.clear();
	const Qt::DockWidgetArea area = main_window->dockWidgetArea(this);
	for (QDockWidget *dock : main_window->findChildren<QDockWidget *>())
	{
		if (dock->parentWidget() == main_window && !dock->isFloating()
			&& dock->isVisible()
			&& main_window->dockWidgetArea(dock) == area)
		{
			m_area_docks << dock;
			m_area_heights << dock->height();
		}
	}
}

/**
	@brief PropertiesEditorDockWidget::restoreHeight
	Give the docks of the area back the heights they had before this
	dock shrank. Without this the area is split again from the docks'
	size hints, and giving this dock alone its height back takes the
	room only from its neighbours.
*/
void PropertiesEditorDockWidget::restoreHeight()
{
	if (m_restore_pending)
		return;
		// Floating, the window keeps the height the user gave it; but
		// floated while empty, it is only its title bar high: as high as
		// the editors then, once
	if (isFloating()) {
		if (!m_grow_when_filled)
			return;
		m_grow_when_filled = false;
		QTimer::singleShot(0, this, [this]() {
			if (isFloating() && isVisible() && !m_editor_list.isEmpty()
				&& height() < sizeHint().height())
				resize(width(), sizeHint().height());
		});
		return;
	}
		// Nothing to give back (the first editor): the editors' height,
		// which the scroll area alone would not ask for
	if (m_area_docks.isEmpty()) {
		QTimer::singleShot(0, this, [this]() {
			auto main_window = qobject_cast<QMainWindow *>(parentWidget());
			if (main_window && !isFloating() && isVisible()
				&& !m_editor_list.isEmpty() && !isTabbed()
				&& height() < sizeHint().height())
				main_window->resizeDocks({this}, {sizeHint().height()}, Qt::Vertical);
		});
		return;
	}

	m_restore_pending = true;
		// Once the layout has given the dock its maximum height back
	QTimer::singleShot(0, this, [this]() {
		m_restore_pending = false;
		auto main_window = qobject_cast<QMainWindow *>(parentWidget());
		if (!main_window || isFloating() || !isVisible()
			|| m_editor_list.isEmpty() || isTabbed())
			return;

		QList<QDockWidget *> docks;
		QList<int> heights;
		const Qt::DockWidgetArea area = main_window->dockWidgetArea(this);
		for (int i = 0 ; i < m_area_docks.size() ; ++i)
		{
			QDockWidget *dock = m_area_docks.at(i);
				// Closed, moved or deleted since
			if (dock && !dock->isFloating() && dock->isVisible()
				&& main_window->dockWidgetArea(dock) == area)
			{
				docks << dock;
				heights << m_area_heights.at(i);
			}
		}
		if (docks.contains(this))
			main_window->resizeDocks(docks, heights, Qt::Vertical);
	});
}

/**
	@brief PropertiesEditorDockWidget::updateSizeConstraint
	The empty dock shrinks to its title bar, but not while it shares a tab
	stack with other docks: the stack takes the smallest maximum height of
	its tabs, so the empty dock would hold every other tab at its title bar
	and the stack could not be resized.
	Nor while it floats: a window of its own has no other dock to give the
	room to, and shrunk it lost the height the user gave it (#2039).
*/
void PropertiesEditorDockWidget::updateSizeConstraint()
{
	const bool unbounded = isTabbed() || isFloating();
	fitScrollArea();
	const QLayout::SizeConstraint constraint = unbounded
			? QLayout::SetDefaultConstraint
			: QLayout::SetMaximumSize;
	if (ui->verticalLayout->sizeConstraint() == constraint)
		return;

	ui->verticalLayout->setSizeConstraint(constraint);
		// SetMaximumSize left its maximum on the contents
	if (unbounded)
		ui->dockWidgetContents->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
}

/**
	@brief PropertiesEditorDockWidget::scrollAreaOf
	The scroll area @p widget stands in, on its way up to this dock's own
	contents -- 0 when it stands in none of them, in which case this dock
	itself is the one to scroll.
	@param widget the widget a wheel was seen over
	@return the scroll area holding that widget, or nullptr
*/
QScrollArea *PropertiesEditorDockWidget::scrollAreaOf(QWidget *widget) const
{
	for (QWidget *w = widget; w && w != ui->m_scroll_contents; w = w->parentWidget())
		if (auto *area = qobject_cast<QScrollArea *>(w))
			return area;
	return nullptr;
}

/**
	@brief PropertiesEditorDockWidget::eventFilter
	Fit the scroll area again whenever the editors' layout changes: an
	editor came or went, or one shows or hides a part of itself.
*/
bool PropertiesEditorDockWidget::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == ui->m_scroll_contents && event->type() == QEvent::LayoutRequest)
		fitScrollArea();
		// The wheel over a field that is not being edited scrolls, rather
		// than changing the field's value under the mouse -- to the scroll
		// area that very field stands in.
		// A scroll bar is no such field: it is the very thing the wheel was
		// seen over, and it scrolls itself. Handing it to this panel instead
		// is what left the bar beside the element editor's rows dead to the
		// wheel while it still worked dragged -- and it came alive after a
		// click, which gave that bar the focus this check looks for. It also
		// sent a bar its own wheel back through this filter, over and over.
	if (event->type() == QEvent::Wheel && watched != ui->m_scroll_contents) {
		auto *field = qobject_cast<QWidget *>(watched);
		if (field && !field->hasFocus() && !qobject_cast<QScrollBar *>(field)) {
			QScrollArea *own = scrollAreaOf(field);
			QCoreApplication::sendEvent(own ? own->verticalScrollBar()
												 : ui->m_scroll_area->verticalScrollBar(),
										event);
			return true;
		}
	}
	return QDockWidget::eventFilter(watched, event);
}

/**
	@brief PropertiesEditorDockWidget::fitScrollArea
	The scroll area is no higher than the editors in it, so the dock still
	shrinks to them, and to its title bar when it has none; it may be lower,
	and then scrolls. Its width follows the editors', the scroll bar
	included, as the editors do not scroll sideways.
*/
void PropertiesEditorDockWidget::fitScrollArea()
{
	const QSize hint = ui->m_scroll_contents->sizeHint();
		// An editor that grows with the dock (the wire editor, #500) or
		// has a list of its own that scrolls would be held to its size
		// hint by a maximum: none then
	bool grows = false;
	for (QWidget *editor : std::as_const(m_editor_list))
		if ((editor->sizePolicy().verticalPolicy() & QSizePolicy::ExpandFlag)
		    || editor->findChild<QAbstractScrollArea *>())
			grows = true;
		// Tabbed, the stack takes the smallest maximum height of its tabs,
		// and floating, the window keeps its height (see
		// updateSizeConstraint()): no maximum here then either
	ui->m_scroll_area->setMaximumHeight(isTabbed() || isFloating() || grows
			? QWIDGETSIZE_MAX
			: m_editor_list.isEmpty() ? 0 : hint.height());
		// One bar for one lot of rows: an editor which brings a scroll area
		// of his own scrolls those rows himself, and a bar of this panel
		// beside it only stands in the way -- the user sees two bars for
		// one lot of rows. Out of the way it goes, and the rows take the
		// height this panel has. An editor without a bar of his own keeps
		// this one: it is what stops a low panel from being drawn over by
		// the one below it. Only an area which is up counts -- a tab
		// holding one that is not shown still needs this panel's bar.
		// Set only when it changes: this runs off a LayoutRequest, and
		// handing the policy over again moves the bar and asks anew.
	bool own_bar = false;
	for (QWidget *editor : std::as_const(m_editor_list))
		for (QAbstractScrollArea *area : editor->findChildren<QAbstractScrollArea *>())
			if (area->window() == editor->window() && area->isVisibleTo(editor))
				own_bar = true;
	const Qt::ScrollBarPolicy policy = own_bar
			? Qt::ScrollBarAlwaysOff
			: Qt::ScrollBarAsNeeded;
	if (ui->m_scroll_area->verticalScrollBarPolicy() != policy)
		ui->m_scroll_area->setVerticalScrollBarPolicy(policy);
	for (QWidget *field : ui->m_scroll_contents->findChildren<QWidget *>())
		if ((qobject_cast<QAbstractSpinBox *>(field) || qobject_cast<QComboBox *>(field)
		     || qobject_cast<QAbstractSlider *>(field))
		    && !field->property("qetWheelWatched").toBool()) {
			field->setProperty("qetWheelWatched", true);
			field->setFocusPolicy(Qt::StrongFocus);
			field->installEventFilter(this);
		}
	ui->m_scroll_area->setMinimumWidth(
				ui->m_scroll_contents->minimumSizeHint().width()
				+ ui->m_scroll_area->verticalScrollBar()->sizeHint().width());
	updateGeometry();
}

/**
	@brief PropertiesEditorDockWidget::sizeHint
	The height the editors want, as without the scroll area around them:
	the main window gives a dock its size hint when the selection changes,
	and the scroll area alone asks for next to nothing. The dock can still
	be made lower, and then scrolls.
*/
QSize PropertiesEditorDockWidget::sizeHint() const
{
	QSize hint = QDockWidget::sizeHint();
	if (!m_editor_list.isEmpty())
		hint.rheight() += qMax(0, ui->m_scroll_contents->sizeHint().height()
				       - ui->m_scroll_area->sizeHint().height());
	return hint;
}

/**
	@brief PropertiesEditorDockWidget::isTabbed
	@return true if this dock shares a tab stack with other docks
*/
bool PropertiesEditorDockWidget::isTabbed() const
{
	auto main_window = qobject_cast<QMainWindow *>(parentWidget());
	return main_window && !isFloating()
			&& !main_window->tabifiedDockWidgets(
				const_cast<PropertiesEditorDockWidget *>(this)).isEmpty();
}
