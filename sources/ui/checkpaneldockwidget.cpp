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
#include "checkpaneldockwidget.h"

#include "../diagram.h"
#include "../diagramcontent.h"
#include "../diagramview.h"
#include "../duplicatelabels.h"
#include "../qetdiagrameditor.h"
#include "../qetgraphicsitem/conductor.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/independenttextitem.h"
#include "../qetproject.h"
#include "../dataBase/projectdatabase.h"
#include "../projectcheck/checkfixes.h"
#include "../projectcheck/checksettings.h"
#include "titlefieldsmenu.h"

#include <QApplication>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QProgressDialog>
#include <QPushButton>
#include <QScopeGuard>
#include <QSet>
#include <QSignalBlocker>
#include <QSqlQuery>
#include <QStyle>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

CheckPanelDockWidget::CheckPanelDockWidget(QWidget *parent) :
	QDockWidget(tr("Check", "dock title"), parent)
{
	setObjectName(QStringLiteral("check_panel_dock"));
	auto *body = new QWidget(this);
	auto *layout = new QVBoxLayout(body);
	layout->setContentsMargins(4, 4, 4, 4);

	auto *top = new QHBoxLayout();
	m_run = new QPushButton(tr("Run checks"), body);
	m_run->setObjectName(QStringLiteral("checkPanelRun"));
	m_run->setToolTip(tr("Run every check on the current project"));
	top->addWidget(m_run);

	auto *options = new QToolButton(body);
	options->setObjectName(QStringLiteral("checkPanelOptions"));
	options->setText(tr("Options"));
	options->setPopupMode(QToolButton::InstantPopup);
	m_options = new QMenu(options);
	m_options->addSection(tr("Symbols with no wire"));
		// The project's own options when it has them, else the
		// application's (CheckSettings): read again each time the menu opens
	const auto option = [this](const QString &name, const QString &text,
							   CheckSettings::Option which) {
		QAction *action = m_options->addAction(text);
		action->setObjectName(name);
		action->setCheckable(true);
		action->setChecked(CheckSettings::value(m_project, which));
		connect(m_options, &QMenu::aboutToShow, action, [this, action, which]() {
			const QSignalBlocker blocker(action);
			action->setChecked(CheckSettings::value(m_project, which));
		});
		connect(action, &QAction::toggled, this, [this, which](bool on) {
			CheckSettings::setValue(m_project, which, on);
			if (m_finding_count || m_tree->topLevelItemCount())
				m_summary->setText(tr("The options changed. Run the checks again."));
		});
	};
	option(QStringLiteral("unwiredSkipWirelessFolios"), tr("Leave out folios with no wire"),
		   CheckSettings::Option::UnwiredSkipWirelessFolios);
	option(QStringLiteral("unwiredSkipStripTerminals"), tr("Leave out strip terminals"),
		   CheckSettings::Option::UnwiredSkipStripTerminals);
	option(QStringLiteral("unwiredSkipContacts"), tr("Leave out auxiliary contacts"),
		   CheckSettings::Option::UnwiredSkipContacts);
	m_options->addSection(tr("Symbols with no part number"));
	option(QStringLiteral("partNumberSkipContacts"),
		   tr("Leave out contacts linked to their device"),
		   CheckSettings::Option::PartNumberSkipContacts);
	option(QStringLiteral("partNumberOrArticle"), tr("An article number is enough"),
		   CheckSettings::Option::PartNumberOrArticle);
	m_options->addSection(tr("Accepted findings"));
	m_show_accepted = m_options->addAction(tr("Show accepted findings"));
	m_show_accepted->setObjectName(QStringLiteral("checkPanelShowAccepted"));
	m_show_accepted->setCheckable(true);
	connect(m_show_accepted, &QAction::toggled, this, [this]() {
		for (QTreeWidgetItem *root : std::as_const(m_checks)) updateCheck(root);
		updateOthers();
	});
	options->setMenu(m_options);
	top->addWidget(options);
	m_summary = new QLabel(body);
	m_summary->setObjectName(QStringLiteral("checkPanelSummary"));
	m_summary->setWordWrap(true);
	top->addWidget(m_summary, 1);
	layout->addLayout(top);

	m_tree = new QTreeWidget(body);
	m_tree->setObjectName(QStringLiteral("checkPanelTree"));
	m_tree->setColumnCount(3);
	m_tree->setHeaderLabels({tr("Finding"), tr("Folio"), tr("Cell")});
	m_tree->setRootIsDecorated(true);
	m_tree->setUniformRowHeights(true);
	m_tree->header()->setStretchLastSection(false);
	m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	m_tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	m_tree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
	m_tree->setToolTip(tr("Double-click a finding to show it on its folio. Right-click "
						  "to accept it, or to switch its check off for this project."));
	m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(m_tree, &QTreeWidget::customContextMenuRequested,
			this, &CheckPanelDockWidget::showMenu);
	layout->addWidget(m_tree);
	setWidget(body);

	connect(m_run, &QPushButton::clicked, this, &CheckPanelDockWidget::run);
	connect(m_tree, &QTreeWidget::itemActivated, this,
			[this](QTreeWidgetItem *row, int) { showRow(row); });
	clear(tr("No project is open."));
}

void CheckPanelDockWidget::setProject(QETProject *project)
{
	if (m_building) {
		m_pending = project;
		m_has_pending = true;
		return;
	}
	if (project == m_project) return;
	disconnect(m_destroyed);
	m_project = project;
	if (project)
		m_destroyed = connect(project, &QObject::destroyed, this,
							  [this]() { clear(tr("No project is open.")); });
	clear(project ? tr("Press Run checks to check the project.")
				  : tr("No project is open."));
}

void CheckPanelDockWidget::clear(const QString &summary)
{
	m_places.clear();
	m_findings.clear();
	m_checks.clear();
	m_clear = m_not_run = nullptr;
	m_tree->clear();
	m_finding_count = 0;
	m_summary->setText(summary);
	m_run->setEnabled(m_project);
}

/**
	@brief CheckPanelDockWidget::buildFolios
	Two checks read the built folios: those not built yet (lazy folios) are
	built first, with their progress shown.
*/
void CheckPanelDockWidget::buildFolios()
{
	if (!m_project || !m_project->unloadedFolioCount()) return;
	QProgressDialog progress(tr("Reading the folios..."), QString(), 0,
							 m_project->unloadedFolioCount(), window());
	progress.setWindowTitle(windowTitle());
	progress.setWindowModality(Qt::ApplicationModal);
	progress.setCancelButton(nullptr);
	progress.setMinimumDuration(0);
	QApplication::setOverrideCursor(Qt::WaitCursor);
	const auto restore = qScopeGuard([this]() {
		if (m_project) m_project->setFolioBuildObserver({});
		QApplication::restoreOverrideCursor();
	});
	m_project->setFolioBuildObserver([&progress](int built, int total) {
		progress.setMaximum(total);
		progress.setLabelText(tr("Reading folio %1 of %2...").arg(built).arg(total));
		progress.setValue(built);
		QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
	});
	m_project->loadFolios();
}

void CheckPanelDockWidget::run()
{
		// The groups opened by hand stay open when the checks run again
	QSet<int> opened;
	for (auto it = m_checks.constBegin() ; it != m_checks.constEnd() ; ++it)
		if (it.value()->isExpanded()) opened << it.key();
	const bool clear_opened = m_clear && m_clear->isExpanded();
	const bool not_run_opened = m_not_run && m_not_run->isExpanded();
	clear(QString());
	if (!m_project) {
		m_summary->setText(tr("No project is open."));
		return;
	}
	if (m_building) return;
	m_building = true;
	buildFolios();
	m_building = false;
		// The current project changed while its folios were built: the
		// results would be the old one's
	if (m_has_pending) {
		m_has_pending = false;
		if (m_pending != m_project) {
			setProject(m_pending);
			return;
		}
	}
	if (!m_project) {
		clear(tr("No project is open."));
		return;
	}
	QApplication::setOverrideCursor(Qt::WaitCursor);
	const auto restore = qScopeGuard([]() { QApplication::restoreOverrideCursor(); });
	for (ProjectCheck::Kind kind : ProjectCheck::kinds())
		fillCheck(new QTreeWidgetItem(), kind);
	updateSummary();
	for (int kind : std::as_const(opened))
		if (QTreeWidgetItem *root = m_checks.value(kind))
			if (!root->parent()) root->setExpanded(true);
	if (m_clear) m_clear->setExpanded(clear_opened);
	if (m_not_run) m_not_run->setExpanded(not_run_opened);
}

namespace {
		/// On a check's row: its ProjectCheck::Kind; its note, if any
	constexpr int kind_role = Qt::UserRole;
	constexpr int note_role = Qt::UserRole + 1;
		/// On a finding's row: CheckSettings::findingId(), its text, and
		/// whether it is accepted and with what note
	constexpr int id_role = Qt::UserRole;
	constexpr int text_role = Qt::UserRole + 1;
	constexpr int accepted_role = Qt::UserRole + 2;
	constexpr int accepted_note_role = Qt::UserRole + 3;
		/// The finding's index in its check's result, and what its
		/// correction does (CheckFixes::label()), empty if none
	constexpr int finding_role = Qt::UserRole + 4;
	constexpr int fix_role = Qt::UserRole + 5;
		/// On a row of what the check could not evaluate: true. Such a
		/// row is information, no finding: not counted, not accepted
	constexpr int unchecked_role = Qt::UserRole + 6;
		/// On a check's row: true
	constexpr int check_role = Qt::UserRole + 7;
		/// On a finding's row: its ProjectCheck::Severity
	constexpr int severity_role = Qt::UserRole + 8;
}

/**
	@brief CheckPanelDockWidget::fillCheck
	Run the check @p kind and list its findings under @p root, unless the
	project switched it off. The findings the project accepted are hidden
	unless Show accepted findings is on.
*/
void CheckPanelDockWidget::fillCheck(QTreeWidgetItem *root, ProjectCheck::Kind kind)
{
	removeFindings(root);
	m_checks.insert(int(kind), root);
	root->setData(0, check_role, true);
	root->setData(0, kind_role, int(kind));
	root->setData(0, note_role, QVariant());
	root->setToolTip(0, ProjectCheck::toolTip(kind));
	if (!m_project || !CheckSettings::ruleEnabled(m_project, kind)) {
		updateCheck(root);
		return;
	}

	const auto setPlace = [this](QTreeWidgetItem *row, const ProjectCheck::Place &place) {
		row->setText(1, place.folio);
		row->setText(2, place.cell);
		if (place.canShow()) m_places.insert(row, place);
	};

	const auto result = ProjectCheck::run(m_project, kind);
	if (!result.note.isEmpty()) root->setData(0, note_role, result.note);
	m_findings.insert(int(kind), result.findings);
	const auto accepted = CheckSettings::acceptedFindings(m_project);
		// Findings of their own severity: each row shows its sign
	const bool mixed = std::any_of(result.findings.cbegin(), result.findings.cend(),
		[](const ProjectCheck::Finding &finding) {return finding.severity.has_value();});
	for (int index = 0 ; index < result.findings.size() ; ++index) {
		const ProjectCheck::Finding &finding = result.findings.at(index);
		auto *row = new QTreeWidgetItem(root);
		const QString id = CheckSettings::findingId(kind, finding, accepted);
		const QString fix = CheckFixes::label(m_project, kind, finding);
		const auto severity = finding.severity.value_or(ProjectCheck::severity(kind));
		row->setData(0, severity_role, int(severity));
		if (mixed) row->setIcon(0, stateIcon(State(int(severity))));
		row->setData(0, finding_role, index);
		row->setData(0, fix_role, fix);
		if (!fix.isEmpty()) {
			QFont font = row->font(0);
			font.setBold(true);
			row->setFont(0, font);
		}
		row->setData(0, id_role, id);
		row->setData(0, text_role, finding.text);
		row->setData(0, accepted_role, accepted.contains(id));
		row->setData(0, accepted_note_role, accepted.value(id));
			// One place: on the finding's own row. Several: a row each,
			// and the finding shows the first that can be shown.
		if (finding.places.size() == 1) {
			setPlace(row, finding.places.first());
			continue;
		}
		for (const auto &place : finding.places) {
			auto *child = new QTreeWidgetItem(row);
			child->setText(0, place.text);
			setPlace(child, place);
			if (!m_places.contains(row) && place.canShow())
				m_places.insert(row, place);
		}
		if (m_places.contains(row)) {
			row->setText(1, m_places.value(row).folio);
			row->setText(2, m_places.value(row).cell);
		}
	}
	for (const QString &line : result.unchecked) {
		auto *row = new QTreeWidgetItem(root);
		row->setData(0, unchecked_role, true);
		row->setText(0, line);
		row->setToolTip(0, line);
		row->setIcon(0, stateIcon(State::Unchecked));
	}
	updateCheck(root);
}

/// What the row @p root of a check says: its findings which are not
/// accepted, what it could not evaluate, or why it has nothing to say
CheckPanelDockWidget::State CheckPanelDockWidget::stateOf(QTreeWidgetItem *root) const
{
	const auto kind = ProjectCheck::Kind(root->data(0, kind_role).toInt());
	if (!m_project || !CheckSettings::ruleEnabled(m_project, kind)) return State::Off;
	bool unchecked = false;
	State gravest = State::Unchecked;
	for (int i = 0 ; i < root->childCount() ; ++i) {
		const QTreeWidgetItem *row = root->child(i);
		if (row->data(0, unchecked_role).toBool())
			unchecked = true;
		else if (!row->data(0, accepted_role).toBool())
			gravest = qMin(gravest, State(row->data(0, severity_role).toInt()));
	}
	if (gravest != State::Unchecked) return gravest;
	if (unchecked) return State::Unchecked;
	if (!root->childCount() && !root->data(0, note_role).toString().isEmpty()) return State::Idle;
	return State::Clear;
}

/// A coloured disc with a sign of its own for each state: the colour
/// alone would not tell red from green to everybody
QIcon CheckPanelDockWidget::stateIcon(State state) const
{
	QColor disc(0x75, 0x75, 0x75), ink(Qt::white);
	switch (state) {
		case State::Error:     disc = QColor(0xc6, 0x28, 0x28); break;
		case State::Warning:   disc = QColor(0xef, 0x6c, 0x00); break;
		case State::Notice:    disc = QColor(0xfd, 0xd8, 0x35); ink = Qt::black; break;
		case State::Unchecked: disc = QColor(0x8e, 0x24, 0xaa); break;
		case State::Clear:     disc = QColor(0x2e, 0x7d, 0x32); break;
		case State::Idle:
		case State::Off:       break;
	}
	QIcon icon;
	const int size = style()->pixelMetric(QStyle::PM_SmallIconSize, nullptr, m_tree);
	for (int scale : {1, 2, 3}) {
		QPixmap pixmap(size * scale, size * scale);
		pixmap.fill(Qt::transparent);
		QPainter painter(&pixmap);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.scale(size * scale / 16.0, size * scale / 16.0);
		painter.setPen(Qt::NoPen);
		painter.setBrush(disc);
		painter.drawEllipse(QRectF(1, 1, 14, 14));
		painter.setPen(QPen(ink, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		painter.setBrush(Qt::NoBrush);
		switch (state) {
			case State::Error:
				painter.drawLine(QPointF(5.5, 5.5), QPointF(10.5, 10.5));
				painter.drawLine(QPointF(10.5, 5.5), QPointF(5.5, 10.5));
				break;
			case State::Warning:
				painter.drawLine(QPointF(8, 4.5), QPointF(8, 8.5));
				painter.drawPoint(QPointF(8, 11.5));
				break;
			case State::Notice:
				painter.drawPoint(QPointF(8, 4.5));
				painter.drawLine(QPointF(8, 7.5), QPointF(8, 11.5));
				break;
			case State::Unchecked: {
				QPainterPath hook(QPointF(5.8, 6.2));
				hook.cubicTo(QPointF(5.8, 3.2), QPointF(10.4, 3.2), QPointF(10.4, 6));
				hook.cubicTo(QPointF(10.4, 7.6), QPointF(8, 7.4), QPointF(8, 9));
				painter.drawPath(hook);
				painter.drawPoint(QPointF(8, 11.8));
				break;
			}
			case State::Clear:
				painter.drawPolyline(QPolygonF({QPointF(4.8, 8.3), QPointF(7.1, 10.6),
												QPointF(11.2, 5.8)}));
				break;
			case State::Idle:
			case State::Off:
				painter.drawLine(QPointF(5.2, 8), QPointF(10.8, 8));
				break;
		}
		painter.end();
		icon.addPixmap(pixmap);
	}
	return icon;
}

/**
	@brief CheckPanelDockWidget::placeCheck
	Put the check's row @p root where its state wants it: in the list,
	the gravest first, else with the checks which found nothing or with
	those not run (switched off, or nothing to check), last.
*/
void CheckPanelDockWidget::placeCheck(QTreeWidgetItem *root)
{
	const State state = stateOf(root);
		// Clear with rows: they are accepted findings
	const bool listed = state <= State::Unchecked
			|| (m_show_accepted->isChecked() && root->childCount());
	QTreeWidgetItem *top = m_tree->invisibleRootItem();
	QTreeWidgetItem *home = top;
	if (!listed) {
		QTreeWidgetItem *&closed = state == State::Clear ? m_clear : m_not_run;
		if (!closed) {
			closed = new QTreeWidgetItem();
			top->insertChild(closed == m_clear && m_not_run ? top->indexOfChild(m_not_run)
														   : top->childCount(), closed);
		}
		home = closed;
	}
	const auto before = [this](QTreeWidgetItem *a, QTreeWidgetItem *b) {
			// The two closed rows stay last, in their order
		const auto last = [this](QTreeWidgetItem *row) {
			return row == m_not_run ? 2 : row == m_clear ? 1 : 0;
		};
		if (last(a) || last(b)) return last(a) < last(b);
		const State first = stateOf(a), second = stateOf(b);
		if (first != second) return first < second;
		const auto kinds = ProjectCheck::kinds();
		return kinds.indexOf(ProjectCheck::Kind(a->data(0, kind_role).toInt()))
				< kinds.indexOf(ProjectCheck::Kind(b->data(0, kind_role).toInt()));
	};
	if (root->treeWidget()) {
		QTreeWidgetItem *from = root->parent() ? root->parent() : top;
		const int at = from->indexOfChild(root);
		if (from == home && (at == 0 || before(from->child(at - 1), root))
			&& (at == from->childCount() - 1 || before(root, from->child(at + 1))))
			return;
		from->removeChild(root);
	}
	int at = 0;
	while (at < home->childCount() && before(home->child(at), root)) ++at;
	home->insertChild(at, root);
}

/// The texts of the rows holding the checks which found nothing and those
/// not run; a row goes when it holds none
void CheckPanelDockWidget::updateOthers()
{
	for (QTreeWidgetItem **closed : {&m_clear, &m_not_run}) {
		if (!*closed) continue;
		const int count = (*closed)->childCount();
		if (!count) {
			delete *closed;
			*closed = nullptr;
			continue;
		}
		const bool clear = closed == &m_clear;
		(*closed)->setText(0, clear
			//: %1 is a number of checks
			? tr("Checks run, nothing found: %1").arg(count)
			//: %1 is a number of checks: switched off, or with nothing to check
			: tr("Checks not run: %1").arg(count));
		(*closed)->setIcon(0, stateIcon(clear ? State::Clear : State::Off));
		(*closed)->setToolTip(0, clear
			? tr("Open it to see them. Right-click a check to switch it "
				 "on or off for this project.")
			: tr("Switched off, or with nothing to check in this project. Open it to "
				 "see them. Right-click a check to switch it on or off for this project."));
	}
}

/**
	@brief CheckPanelDockWidget::updateCheck
	The text of a check's row and of its findings' rows, from what they
	hold: switched off, a note, or how many findings are open and accepted.
*/
void CheckPanelDockWidget::updateCheck(QTreeWidgetItem *root)
{
	const auto kind = ProjectCheck::Kind(root->data(0, kind_role).toInt());
	const QString title = ProjectCheck::title(kind);
		// First: a row moved shows all its children again
	placeCheck(root);
	root->setIcon(0, stateIcon(stateOf(root)));
	root->setData(0, Qt::ForegroundRole, QVariant());
	if (!m_project || !CheckSettings::ruleEnabled(m_project, kind)) {
		//: %1 is the check
		root->setText(0, tr("%1: switched off for this project").arg(title));
		root->setForeground(0, palette().brush(QPalette::Disabled, QPalette::Text));
		return;
	}
	const QString note = root->data(0, note_role).toString();
	if (!note.isEmpty() && !root->childCount()) {
		//: %1 is the check, %2 why it found nothing to check
		root->setText(0, tr("%1: %2").arg(title, note));
		root->setForeground(0, palette().brush(QPalette::Disabled, QPalette::Text));
		return;
	}
	int open = 0, accepted = 0, unchecked = 0;
	const bool show_accepted = m_show_accepted->isChecked();
	for (int i = 0 ; i < root->childCount() ; ++i) {
		QTreeWidgetItem *row = root->child(i);
		if (row->data(0, unchecked_role).toBool()) {
			++unchecked;
			continue;
		}
		const QString text = row->data(0, text_role).toString();
		if (row->data(0, accepted_role).toBool()) {
			++accepted;
			const QString why = row->data(0, accepted_note_role).toString();
			row->setText(0, why.isEmpty()
				//: %1 is a finding the project accepted
				? tr("%1 (accepted)").arg(text)
				//: %1 is a finding the project accepted, %2 the note given then
				: tr("%1 (accepted: %2)").arg(text, why));
			row->setForeground(0, palette().brush(QPalette::Disabled, QPalette::Text));
			row->setHidden(!show_accepted);
		} else {
			++open;
			row->setText(0, text);
			row->setData(0, Qt::ForegroundRole, QVariant());
			row->setHidden(false);
		}
		const QString fix = row->data(0, fix_role).toString();
		row->setToolTip(0, fix.isEmpty()
			? row->text(0)
			//: %1 is the finding, %2 what its correction does
			: tr("%1\nFix: %2").arg(row->text(0), fix));
	}
	if (!open && unchecked) {
			// Not "nothing found": the rows below say what was left out
		root->setText(0, accepted
			//: %1 is the check; %n counts the findings the project accepted
			? tr("%1: nothing found, %n accepted, not everything checked", nullptr, accepted).arg(title)
			//: %1 is the check
			: tr("%1: nothing found, not everything checked").arg(title));
		if (!note.isEmpty())
			//: %1 is the check's tool tip, %2 what it could not check
			root->setToolTip(0, tr("%1\n%2").arg(ProjectCheck::toolTip(kind), note));
		return;
	}
	if (!open) {
		root->setText(0, accepted
			//: %1 is the check; %n counts the findings the project accepted
			? tr("%1: nothing found, %n accepted", nullptr, accepted).arg(title)
			//: %1 is the check
			: tr("%1: nothing found").arg(title));
		return;
	}
	root->setText(0, accepted
		//: %1 is the check, %2 how many findings it has; %n counts those accepted
		? tr("%1 (%2, %n accepted)", nullptr, accepted).arg(title).arg(open)
		//: %1 is the check, %2 how many findings it has
		: tr("%1 (%2)").arg(title).arg(open));
	if (!note.isEmpty())
		//: %1 is the check's tool tip, %2 what it could not check
		root->setToolTip(0, tr("%1\n%2").arg(ProjectCheck::toolTip(kind), note));
}

/// The findings of the last run which are not accepted, in the summary
void CheckPanelDockWidget::updateSummary()
{
	m_finding_count = 0;
	bool unchecked = false;
	updateOthers();
	for (const QTreeWidgetItem *root : std::as_const(m_checks)) {
		for (int j = 0 ; j < root->childCount() ; ++j) {
			const QTreeWidgetItem *row = root->child(j);
			if (row->data(0, unchecked_role).toBool()) unchecked = true;
			else if (!row->data(0, accepted_role).toBool()) ++m_finding_count;
		}
	}
	if (m_finding_count)
		m_summary->setText(tr("%n finding(s). Run the checks again after a change.",
							  nullptr, m_finding_count));
	else
		m_summary->setText(unchecked
			? tr("Nothing found, but not everything could be checked: see the list.")
			: tr("Nothing found."));
}

/// Take away the findings listed under @p root
void CheckPanelDockWidget::removeFindings(QTreeWidgetItem *root)
{
	const std::function<void(QTreeWidgetItem *)> forget = [&](QTreeWidgetItem *row) {
		m_places.remove(row);
		for (int i = 0 ; i < row->childCount() ; ++i) forget(row->child(i));
	};
	for (int i = 0 ; i < root->childCount() ; ++i) forget(root->child(i));
	qDeleteAll(root->takeChildren());
}

QTreeWidgetItem *CheckPanelDockWidget::checkRow(ProjectCheck::Kind kind) const
{
	return m_checks.value(int(kind));
}

/// The check's row @p row is or is under; null for the row holding the
/// checks with nothing to say
QTreeWidgetItem *CheckPanelDockWidget::checkOf(QTreeWidgetItem *row) const
{
	while (row && !row->data(0, check_role).toBool()) row = row->parent();
	return row;
}

/// The finding's row @p row is, or is a place of; null for a check's row
/// and for a row of what a check could not evaluate
QTreeWidgetItem *CheckPanelDockWidget::findingRow(QTreeWidgetItem *row) const
{
	QTreeWidgetItem *root = checkOf(row);
	if (!root || row == root) return nullptr;
	while (row->parent() != root) row = row->parent();
	return row->data(0, unchecked_role).toBool() ? nullptr : row;
}

/**
	@brief CheckPanelDockWidget::setAccepted
	Accept the finding of @p row with @p note in the project, or (@p
	accept false) list it again. An accepted finding stays hidden after
	the project is saved and opened again.
	@return false when @p row is no finding or the project cannot change
*/
bool CheckPanelDockWidget::setAccepted(QTreeWidgetItem *row, bool accept, const QString &note)
{
	row = findingRow(row);
	if (!row || !m_project || m_project->isReadOnly()) return false;
	const QString id = row->data(0, id_role).toString();
	const auto kind = ProjectCheck::Kind(row->parent()->data(0, kind_role).toInt());
	const auto finding = m_findings.value(int(kind)).value(row->data(0, finding_role).toInt());
	if (accept)
		CheckSettings::acceptFinding(m_project, kind, finding, note);
	else
		CheckSettings::unacceptFinding(m_project, kind, finding);
		// Every row of that finding: one finding may be listed twice
		// (two places of one id)
	const auto accepted = CheckSettings::acceptedFindings(m_project);
	QTreeWidgetItem *root = row->parent();
	for (int i = 0 ; i < root->childCount() ; ++i) {
		QTreeWidgetItem *other = root->child(i);
		if (other->data(0, id_role).toString() != id) continue;
		other->setData(0, accepted_role, accepted.contains(id));
		other->setData(0, accepted_note_role, accepted.value(id));
	}
	updateCheck(root);
	updateSummary();
	return true;
}

/**
	@brief CheckPanelDockWidget::setCheckEnabled
	Switch the check @p kind on or off in the project, and run it again or
	take its findings away.
*/
bool CheckPanelDockWidget::setCheckEnabled(ProjectCheck::Kind kind, bool enabled)
{
	if (!m_project || m_project->isReadOnly() || m_building) return false;
	CheckSettings::setRuleEnabled(m_project, kind, enabled);
	if (!checkRow(kind)) return true;
	if (enabled) {
		m_building = true;
		buildFolios();
		m_building = false;
		if (m_has_pending) {
			m_has_pending = false;
			if (m_pending != m_project) {
				setProject(m_pending);
				return true;
			}
		}
		if (!m_project) return true;
	}
		// Found again: building the folios processes events
	QTreeWidgetItem *root = checkRow(kind);
	if (!root) return true;
	QApplication::setOverrideCursor(Qt::WaitCursor);
	const auto restore = qScopeGuard([]() { QApplication::restoreOverrideCursor(); });
	fillCheck(root, kind);
	updateSummary();
		// It left the others: show where it went
	if (enabled && !root->parent()) m_tree->scrollToItem(root);
	return true;
}

void CheckPanelDockWidget::showMenu(const QPoint &pos)
{
	QTreeWidgetItem *item = m_tree->itemAt(pos);
	if (!item || !m_project) return;
	QTreeWidgetItem *row = findingRow(item);
	QTreeWidgetItem *root = checkOf(item);
	if (!root) return;
	const auto kind = ProjectCheck::Kind(root->data(0, kind_role).toInt());
	const bool read_only = m_project->isReadOnly();
	QMenu menu(this);
	if (row) {
			// The rows may be listed again while the note is asked: the
			// finding is found again by its id
		const QString id = row->data(0, id_role).toString();
		const auto findAgain = [this, kind, id]() -> QTreeWidgetItem * {
			QTreeWidgetItem *check = checkRow(kind);
			for (int i = 0 ; check && i < check->childCount() ; ++i)
				if (check->child(i)->data(0, id_role).toString() == id) return check->child(i);
			return nullptr;
		};
		if (row->data(0, accepted_role).toBool()) {
			QAction *action = menu.addAction(tr("List this finding again"));
			action->setEnabled(!read_only);
			connect(action, &QAction::triggered, this, [this, findAgain]() {
				setAccepted(findAgain(), false);
			});
		} else {
			QAction *action = menu.addAction(tr("Accept this finding..."));
			action->setToolTip(tr("The finding is not listed any more in this project, "
								  "until Options > Show accepted findings."));
			action->setEnabled(!read_only);
			connect(action, &QAction::triggered, this, [this, findAgain]() {
				bool ok = false;
				const QString note = QInputDialog::getText(
					this, tr("Accept this finding"),
					tr("Why it is right as it is (kept in the project):"),
					QLineEdit::Normal, QString(), &ok);
				if (ok) setAccepted(findAgain(), true, note.trimmed());
			});
		}
		const QString fix = fixOf(row);
		if (!fix.isEmpty()) {
			//: %1 is what the correction does, such as "Link it to -K1 on folio 3"
			QAction *action = new QAction(tr("Fix: %1").arg(fix), &menu);
			action->setObjectName(QStringLiteral("checkPanelFix"));
			connect(action, &QAction::triggered, this, [this, findAgain]() {
				applyFix(findAgain());
			});
			menu.insertAction(menu.actions().value(0), action);
		}
		menu.addSeparator();
	}
	if (fixable(kind).size() > 1) {
		QAction *action = menu.addAction(tr("Fix all findings of this check that have a fix"));
		action->setObjectName(QStringLiteral("checkPanelFixAll"));
		connect(action, &QAction::triggered, this, [this, kind]() { applyAllFixes(kind); });
		menu.addSeparator();
	}
	const bool enabled = CheckSettings::ruleEnabled(m_project, kind);
	QAction *toggle = menu.addAction(enabled ? tr("Switch this check off for this project")
											 : tr("Switch this check on for this project"));
	toggle->setEnabled(!read_only);
	connect(toggle, &QAction::triggered, this, [this, kind, enabled]() {
		setCheckEnabled(kind, !enabled);
	});
		// The title block fields it looks at: listed again once the menu,
		// which stays open while fields are ticked, is closed
	const bool title_fields = kind == ProjectCheck::Kind::TitleFieldsEmpty
			|| kind == ProjectCheck::Kind::TitleFieldsDiffer;
	bool changed = false;
	const auto which = kind == ProjectCheck::Kind::TitleFieldsEmpty
			? TitleBlockCheck::Fields::Filled : TitleBlockCheck::Fields::Same;
	TitleFieldsMenu *fields = nullptr;
	if (title_fields) {
		fields = new TitleFieldsMenu(which, &menu);
		fields->setObjectName(QStringLiteral("checkPanelTitleFields"));
		fields->fill(m_project);
		fields->menuAction()->setEnabled(!read_only && !fields->isEmpty());
		connect(fields, &TitleFieldsMenu::fieldsChanged, this, [&changed]() { changed = true; });
		menu.addMenu(fields);
	}
	const QPointer<QETProject> project(m_project);
	menu.exec(m_tree->viewport()->mapToGlobal(pos));
	if (!changed || !project || project != m_project) return;
	TitleBlockCheck::setFields(project, which, fields->fields());
	if (QTreeWidgetItem *check = checkRow(kind)) {
		fillCheck(check, kind);
		updateSummary();
	}
}

/**
	@brief CheckPanelDockWidget::showRow
	Show the place of @p row on its folio (showPlace())
	@return false when the row has no place or the place no longer exists
*/
bool CheckPanelDockWidget::showRow(QTreeWidgetItem *row)
{
	if (!m_project || !m_places.contains(row)) return false;
	if (showPlace(m_project, m_places.value(row), window())) return true;
	m_summary->setText(tr("This is no longer in the project. Run the checks again."));
	return false;
}

/**
	@brief CheckPanelDockWidget::showPlace
	Show @p place on its folio: select it and zoom on it. A wire
	or a symbol read from the database is looked up by uuid now, building
	its folio when it is not built yet.
	@return false when the place no longer exists
*/
bool CheckPanelDockWidget::showPlace(QETProject *project,
									 const ProjectCheck::Place &place,
									 QWidget *window)
{
	QList<QGraphicsItem *> targets;
	Diagram *diagram = nullptr;
	if (place.item) {
		diagram = DuplicateLabels::diagramOf(place.item);
		if (diagram && project->folioIndex(diagram) >= 0)
			targets << place.item.data();
	} else if (place.canShow()) {
			// The place's folio, else the folio of its first wire, from
			// the database: only that folio is built and looked at
		if (!place.diagram.isNull())
			diagram = project->diagramByUuid(place.diagram);
		if (!diagram && !place.wires.isEmpty()) {
			QSqlQuery query = project->dataBase()->newQuery();
			query.prepare(QStringLiteral("SELECT diagram_uuid FROM conductor WHERE uuid = :uuid"));
			for (const QUuid &wire : place.wires) {
				query.bindValue(QStringLiteral(":uuid"), wire.toString());
				if (query.exec() && query.next()) {
					diagram = project->diagramByUuid(QUuid(query.value(0).toString()));
					if (diagram) break;
				}
			}
		}
		if (diagram) {
			project->buildFolioToShow(diagram);
			if (!place.element.isNull())
				for (Element *element : diagram->elements())
					if (element && element->uuid() == place.element) {
						targets << element;
						break;
					}
			if (!place.drawing.isNull())
				for (QGraphicsItem *item : diagram->items())
					if (auto *text = dynamic_cast<IndependentTextItem *>(item))
						if (text->uuid() == place.drawing) {
							targets << text;
							break;
						}
			const QSet<QUuid> uuids(place.wires.begin(), place.wires.end());
			if (!uuids.isEmpty())
				for (Conductor *conductor : diagram->content().conductors())
					if (uuids.contains(conductor->uuid()))
						targets << conductor;
		}
	}
		// A place may be the folio itself: shown as it is, nothing selected
	const bool folio_only = !place.item && place.element.isNull()
			&& place.drawing.isNull() && place.wires.isEmpty();
	if (!diagram || (targets.isEmpty() && !folio_only)) return false;

	if (auto *editor = qobject_cast<QETDiagramEditor *>(window))
		editor->activateProject(project);
	diagram->showMe();
	diagram->clearSelection();
	if (targets.isEmpty()) return true;
	QRectF bounds;
	for (QGraphicsItem *item : targets) {
		item->setSelected(true);
		bounds |= item->sceneBoundingRect();
	}
	bounds.adjust(-100, -100, 100, 100);
	for (QGraphicsView *view : diagram->views()) {
		if (auto *diagram_view = qobject_cast<DiagramView *>(view))
			diagram_view->zoomToRect(bounds);
		else {
			view->fitInView(bounds, Qt::KeepAspectRatio);
			view->centerOn(bounds.center());
		}
	}
	return true;
}

QString CheckPanelDockWidget::fixOf(QTreeWidgetItem *row) const
{
	row = findingRow(row);
	if (!row || !m_project || m_project->isReadOnly()) return QString();
	return row->data(0, fix_role).toString();
}

/**
	@brief CheckPanelDockWidget::applyFix
	Put the finding of @p row right (CheckFixes::apply()), one step on the
	project's undo stack, then run the checks again: the step may solve
	or show other findings.
	@return false when the finding has no correction or it failed
*/
bool CheckPanelDockWidget::applyFix(QTreeWidgetItem *row)
{
	row = findingRow(row);
	if (fixOf(row).isEmpty() || m_building) return false;
	const auto kind = ProjectCheck::Kind(row->parent()->data(0, kind_role).toInt());
	const auto findings = m_findings.value(int(kind));
	const int index = row->data(0, finding_role).toInt();
	if (index < 0 || index >= findings.size()) return false;
	const QString done = CheckFixes::apply(m_project, kind, findings.at(index));
	run();
	if (done.isEmpty()) return false;
	//: %1 is what the correction did, %2 the summary of the new run
	m_summary->setText(tr("Done: %1. %2").arg(done, m_summary->text()));
	return true;
}

QVector<ProjectCheck::Finding> CheckPanelDockWidget::fixable(ProjectCheck::Kind kind) const
{
	QVector<ProjectCheck::Finding> out;
	QTreeWidgetItem *root = checkRow(kind);
	const auto findings = m_findings.value(int(kind));
	for (int i = 0 ; root && i < root->childCount() ; ++i) {
		QTreeWidgetItem *row = root->child(i);
		const int index = row->data(0, finding_role).toInt();
		if (fixOf(row).isEmpty() || row->data(0, accepted_role).toBool()
			|| index < 0 || index >= findings.size()) continue;
		out << findings.at(index);
	}
	return out;
}

/**
	@brief CheckPanelDockWidget::applyAllFixes
	Put right every finding of the check @p kind that has a correction
	(CheckFixes::applyAll()), then run the checks again
	@return how many were put right
*/
int CheckPanelDockWidget::applyAllFixes(ProjectCheck::Kind kind)
{
	if (m_building || !m_project || m_project->isReadOnly()) return 0;
	int left = 0;
	const int done = CheckFixes::applyAll(m_project, kind, fixable(kind), &left);
	const QString one_by_one = left
			? tr("%n finding(s) left to fix one at a time.", "", left) : QString();
	if (!done) {
		m_summary->setText(left ? one_by_one
			: tr("No correction made: what is left can be put right in more than one way."));
		return 0;
	}
	run();
		// The corrections, not the findings: linking two reports puts
		// the findings of both right
	//: %1 is the summary of the new run
	const QString made = tr("%n correction(s) made. %1", "", done).arg(m_summary->text());
	m_summary->setText(left ? one_by_one + QLatin1Char(' ') + made : made);
	return done;
}
