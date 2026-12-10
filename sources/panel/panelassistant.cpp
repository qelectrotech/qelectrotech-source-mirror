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
#include "panelassistant.h"

#include "panelbuilder.h"
#include "panelcheck.h"
#include "panellayout.h"
#include "panelwiring.h"
#include "../qetproject.h"
#include "../diagram.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/qetshapeitem.h"

#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGraphicsView>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTimer>
#include <QUndoStack>
#include <QVBoxLayout>

namespace {
const char *kFillLimitKey = "cabinet_layout/duct_fill_limit";

bool isStrip(const PanelDevice &d)
{
	return d.element && d.element->elementInformations().value(QStringLiteral("panel_of"))
			.toString().startsWith(QLatin1String("strip:"));
}
}

/* ------------------------------------------------------------------ */

PanelCheckDock::PanelCheckDock(QWidget *parent) :
	QDockWidget(tr("Layout check"), parent)
{
	setObjectName(QStringLiteral("panel_check_dock"));
	auto *body = new QWidget(this);
	m_summary = new QLabel(body);
	m_summary->setWordWrap(true);
	m_list = new QListWidget(body);
	m_list->setWordWrap(true);
	m_list->setToolTip(tr("Click a finding to select the part on the folio"));
	m_limit = new QDoubleSpinBox(body);
	m_limit->setRange(1, 100);
	m_limit->setDecimals(0);
	m_limit->setSuffix(QStringLiteral(" %"));
	m_limit->setValue(fillLimit());
	m_limit->setToolTip(tr("A cable duct filled to this or more is a finding"));
	auto *form = new QFormLayout;
	form->addRow(tr("Duct fill limit"), m_limit);
	auto *again = new QPushButton(tr("Check again"), body);
	auto *box = new QVBoxLayout(body);
	box->addWidget(m_summary);
	box->addWidget(m_list, 1);
	box->addLayout(form);
	box->addWidget(again);
	setWidget(body);

	m_timer = new QTimer(this);
	m_timer->setSingleShot(true);
	m_timer->setInterval(400);
	connect(m_timer, &QTimer::timeout, this, &PanelCheckDock::refresh);
		// the folio the editor shows may change at any time
	m_follow = new QTimer(this);
	m_follow->setInterval(1000);
	connect(m_follow, &QTimer::timeout, this, &PanelCheckDock::follow);
	connect(this, &QDockWidget::visibilityChanged, this, [this](bool visible) {
		if (visible) {m_follow->start(); follow(); refresh();}
		else m_follow->stop();
	});
	connect(again, &QPushButton::clicked, this, &PanelCheckDock::refresh);
	connect(m_limit, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double v) {
		setFillLimit(v);
		m_timer->start();
	});
	connect(m_list, &QListWidget::itemClicked, this, &PanelCheckDock::showItem);
	connect(m_list, &QListWidget::itemActivated, this, &PanelCheckDock::showItem);
}

void PanelCheckDock::setDiagramSource(const std::function<Diagram *()> &source)
{
	m_source = source;
	follow();
}

double PanelCheckDock::fillLimit()
{
	const double v = QSettings().value(QLatin1String(kFillLimitKey), PanelWiring::kDefaultLimitPercent).toDouble();
	return v > 0 && v <= 100 ? v : PanelWiring::kDefaultLimitPercent;
}

void PanelCheckDock::setFillLimit(double percent)
{
	QSettings().setValue(QLatin1String(kFillLimitKey), percent);
}

void PanelCheckDock::follow()
{
	Diagram *now = m_source ? m_source() : nullptr;
	if (now == m_diagram) return;
	if (m_diagram) disconnect(m_diagram->project()->undoStack(), nullptr, this, nullptr);
	m_diagram = now;
		// every change of the folio: check again a moment later
	if (m_diagram)
		connect(m_diagram->project()->undoStack(), &QUndoStack::indexChanged, this, [this]() {m_timer->start();});
	refresh();
}

void PanelCheckDock::refresh()
{
	m_list->clear();
	m_findings = 0;
	if (!m_diagram) {
		m_summary->setText(tr("No folio."));
		return;
	}
	const QList<QetShapeItem *> surfaces = PanelLayout::surfaces(m_diagram);
	if (surfaces.isEmpty()) {
		m_summary->setText(tr("This folio has no mounting surface. Use \"Build cabinet layout...\" to start."));
		return;
	}
	auto note = [this](const QString &text, const QString &tag, const QString &tip) {
		auto *item = new QListWidgetItem(text, m_list);
		item->setData(Qt::UserRole, tag);
		item->setToolTip(tip);
		item->setForeground(palette().color(QPalette::Disabled, QPalette::Text));
	};
	const double limit = fillLimit();
	for (QetShapeItem *surface : surfaces) {
		const PanelLayout layout(surface);
		for (const PanelFinding &f : PanelCheck::check(layout, limit)) {
			auto *item = new QListWidgetItem(f.text, m_list);
			item->setData(Qt::UserRole, f.part);
			item->setToolTip(layout.name());
			++m_findings;
		}
		const QString wiring = PanelWiring::route(layout).summary();
		if (!wiring.isEmpty()) note(QStringLiteral("%1: %2").arg(layout.name(), wiring), surface->panelData().designation, layout.name());
	}
	const QStringList missing = PanelCheck::notPlaced(m_diagram);
	if (!missing.isEmpty())
		note(tr("Not on a layout yet: %1").arg(missing.join(QStringLiteral(", "))), QString(), QString());
	m_summary->setText(m_findings ? tr("%n finding(s): click one to show the part.", nullptr, m_findings)
								  : tr("No findings."));
}

void PanelCheckDock::showItem(QListWidgetItem *item)
{
	if (!item || !m_diagram) return;
	const QString tag = item->data(Qt::UserRole).toString();
	if (tag.isEmpty()) return;
	QList<QGraphicsItem *> hits;
	for (QGraphicsItem *gi : m_diagram->items()) {
		if (auto *e = dynamic_cast<Element *>(gi)) {
			if (!e->parentItem() && e->actualLabel() == tag) hits << e;
		} else if (auto *s = dynamic_cast<QetShapeItem *>(gi)) {
			if (!s->panelData().isNull() && s->panelData().designation == tag) hits << s;
		}
	}
	if (hits.isEmpty()) return;
	m_diagram->clearSelection();
	QRectF area;
	for (QGraphicsItem *gi : std::as_const(hits)) {
		gi->setSelected(true);
		area |= gi->sceneBoundingRect();
	}
	for (QGraphicsView *view : m_diagram->views()) view->centerOn(area.center());
}

/* ------------------------------------------------------------------ */

PanelAssistant::PanelAssistant(Diagram *diagram, const Actions &actions, QWidget *parent) :
	QDialog(parent),
	m_diagram(diagram),
	m_actions(actions)
{
	setObjectName(QStringLiteral("panel_assistant"));
	setWindowTitle(tr("Build cabinet layout"));
	setAttribute(Qt::WA_DeleteOnClose);
	setModal(false);
	auto *grid = new QGridLayout;
	grid->setColumnStretch(2, 1);
	int row = 0;
	auto step = [&](const QString &title, const QString &help, QWidget *control) {
		auto *mark = new QLabel(this);
		mark->setMinimumWidth(22);
		auto *text = new QLabel(QStringLiteral("<b>%1</b><br>%2").arg(title.toHtmlEscaped(), help.toHtmlEscaped()), this);
		text->setWordWrap(true);
		auto *state = new QLabel(this);
		state->setWordWrap(true);
		auto *texts = new QVBoxLayout;
		texts->addWidget(text);
		texts->addWidget(state);
		grid->addWidget(mark, row, 0, Qt::AlignTop);
		grid->addWidget(new QLabel(QString::number(row + 1) + QLatin1Char('.'), this), row, 1, Qt::AlignTop);
		grid->addLayout(texts, row, 2);
		grid->addWidget(control, row, 3, Qt::AlignTop);
		m_marks << mark;
		m_states << state;
		++row;
	};
	auto button = [&](const QString &text, std::function<void()> run) {
		auto *b = new QPushButton(text, this);
		connect(b, &QPushButton::clicked, this, [this, run]() {
				// one step at a time: a dialog of a step lets events
				// through, a second click must not start it again
			if (m_running) return;
			m_running = true;
			if (run) run();
			m_running = false;
			if (m_actions.current) follow(m_actions.current());
			updateSteps();
		});
		return b;
	};

	step(tr("Mounting surface"),
		 tr("A mounting plate, door or wall of its real size, drawn to scale."),
		 button(tr("Insert..."), m_actions.surface));

	auto *grid_box = new QWidget(this);
	auto *grid_row = new QHBoxLayout(grid_box);
	grid_row->setContentsMargins(0, 0, 0, 0);
	m_rows = new QSpinBox(grid_box);
	m_rows->setRange(1, 20);
	m_rows->setValue(2);
	m_rows->setToolTip(tr("Rows of devices"));
	m_duct = new QDoubleSpinBox(grid_box);
	m_duct->setRange(10, 500);
	m_duct->setDecimals(1);
	m_duct->setSuffix(QStringLiteral(" mm"));
	m_duct->setValue(40);
	m_duct->setToolTip(tr("Width of the ducts"));
	auto *make = button(tr("Insert"), [this]() {
		const QList<QetShapeItem *> surfaces = PanelLayout::surfaces(m_diagram);
		if (surfaces.isEmpty()) {
			QMessageBox::information(this, windowTitle(), tr("Insert a mounting surface on this folio first."));
			return;
		}
		if (!PanelBuilder::addGrid(surfaces.first(), m_rows->value(), m_duct->value()))
			QMessageBox::information(this, windowTitle(),
									 tr("The mounting surface is too small for %n row(s) of this duct width.",
										nullptr, m_rows->value()));
	});
	grid_row->addWidget(m_rows);
	grid_row->addWidget(m_duct);
	grid_row->addWidget(make);
	step(tr("DIN rails and cable ducts"),
		 tr("Ducts along the edges and between the rows, one DIN rail per row. Move or stretch them afterwards."),
		 grid_box);

	step(tr("Devices from the schematic"),
		 tr("The devices of the project as rectangles of their size on the DIN rails."),
		 button(tr("Place..."), m_actions.devices));
	step(tr("Terminal strips"),
		 tr("The terminal strips of the project, as long as their terminals are wide."),
		 button(tr("Place..."), m_actions.terminals));
	step(tr("Check"),
		 tr("Parts on each other, in a duct, beyond the surface, without a hold, too close, full ducts."),
		 button(tr("Layout check"), m_actions.check));

	auto *done_box = new QWidget(this);
	auto *done_row = new QHBoxLayout(done_box);
	done_row->setContentsMargins(0, 0, 0, 0);
	done_row->addWidget(button(tr("DXF..."), m_actions.dxf));
	done_row->addWidget(button(tr("Wire list..."), m_actions.wire_list));
	step(tr("Manufacturing"),
		 tr("The drilling patterns as DXF and the wire list as CSV."),
		 done_box);

	auto *close = new QDialogButtonBox(QDialogButtonBox::Close, this);
	connect(close, &QDialogButtonBox::rejected, this, &QDialog::close);
	auto *box = new QVBoxLayout(this);
	box->addLayout(grid);
	box->addStretch();
	box->addWidget(close);

	if (m_diagram) connect(m_diagram->project()->undoStack(), &QUndoStack::indexChanged, this, &PanelAssistant::updateSteps);
	updateSteps();
}

/// go on with the folio the editor shows now
void PanelAssistant::follow(Diagram *diagram)
{
	if (!diagram || diagram == m_diagram) return;
	if (m_diagram) disconnect(m_diagram->project()->undoStack(), nullptr, this, nullptr);
	m_diagram = diagram;
	connect(m_diagram->project()->undoStack(), &QUndoStack::indexChanged, this, &PanelAssistant::updateSteps);
}

QStringList PanelAssistant::states() const
{
	QStringList out;
	for (QLabel *l : m_states) out << l->text();
	return out;
}

void PanelAssistant::updateSteps()
{
	const QList<QetShapeItem *> surfaces = PanelLayout::surfaces(m_diagram);
	int profiles = 0, devices = 0, strips = 0, findings = 0;
	for (QetShapeItem *s : surfaces) {
		const PanelLayout layout(s);
		profiles += layout.profiles().size();
		for (const PanelDevice &d : layout.devices()) {
			if (isStrip(d)) ++strips;
			else ++devices;
		}
		findings += PanelCheck::check(layout, PanelCheckDock::fillLimit()).size();
	}
	const bool any = devices + strips > 0;
	const bool done[] = {!surfaces.isEmpty(), profiles > 0, devices > 0, strips > 0, any && findings == 0, false};
	const QString state[] = {
		surfaces.isEmpty() ? tr("Not yet.") : tr("%n mounting surface(s) on this folio.", nullptr, int(surfaces.size())),
		profiles ? tr("%n DIN rail(s) and duct(s).", nullptr, profiles) : tr("Not yet."),
		devices ? tr("%n device(s) placed.", nullptr, devices) : tr("Not yet."),
		strips ? tr("%n terminal strip(s) placed.", nullptr, strips) : tr("Not yet."),
		!any ? QString() : findings ? tr("%n finding(s) to look at.", nullptr, findings) : tr("No findings."),
		QString()};
	for (int i = 0; i < m_marks.size() && i < 6; ++i) {
		m_marks.at(i)->setText(done[i] ? QStringLiteral("<span style=\"color:#2a8a2a;font-size:16px\">&#10004;</span>")
									   : QStringLiteral("<span style=\"color:#b0b0b0;font-size:16px\">&#9679;</span>"));
		m_states.at(i)->setText(state[i]);
	}
}
