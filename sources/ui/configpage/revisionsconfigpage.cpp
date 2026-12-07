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
#include "revisionsconfigpage.h"

#include "../../properties/revisionlist.h"
#include "../../qeticons.h"
#include "../../qetproject.h"
#include "../../qetapp.h"
#include "../../dataBase/projectdatabase.h"

#include <QDate>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QSqlQuery>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

RevisionsConfigPage::RevisionsConfigPage(QETProject *project, QWidget *parent) :
	ProjectConfigPage(project, parent)
{
	init();
}

QString RevisionsConfigPage::title() const
{
	return tr("Revisions", "configuration page title");
}

QIcon RevisionsConfigPage::icon() const
{
	return QET::Icons::DocumentOpenRecent;
}

void RevisionsConfigPage::initWidgets()
{
	m_table = new QTableWidget(0, 7, this);
	m_table->setObjectName(QStringLiteral("revisionTable"));
	m_table->setHorizontalHeaderLabels({tr("Revision"), tr("Date"), tr("Description"),
										tr("Author"), tr("Approved by"), tr("Sheets"), tr("Status")});
	m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
	m_table->verticalHeader()->setVisible(false);
	m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_add = new QPushButton(tr("Add a revision"), this);
	m_add->setObjectName(QStringLiteral("addRevision"));
	m_remove = new QPushButton(tr("Remove"), this);
	m_remove->setObjectName(QStringLiteral("removeRevision"));
	connect(m_add, &QPushButton::clicked, this, &RevisionsConfigPage::addRevision);
	connect(m_remove, &QPushButton::clicked, this, &RevisionsConfigPage::removeRevision);
	m_folios = new QPushButton(tr("Sheets..."), this);
	m_folios->setObjectName(QStringLiteral("chooseFolios"));
	m_folios->setToolTip(tr("Tick the sheets the selected revision changed"));
	connect(m_folios, &QPushButton::clicked, this, [this]() {
		chooseFolios(m_table->currentRow());
	});
	m_start = new QPushButton(tr("Start a revision"), this);
	m_start->setObjectName(QStringLiteral("startRevision"));
	m_start->setToolTip(tr("A new revision, open: every sheet edited from now on is "
						   "ticked in its Sheets column until it is closed"));
	connect(m_start, &QPushButton::clicked, this, &RevisionsConfigPage::startRevision);
	m_close = new QPushButton(tr("Close the revision"), this);
	m_close->setObjectName(QStringLiteral("closeRevision"));
	m_close->setToolTip(tr("Finish the open revision. The project's sheets can then no "
						   "longer be edited, until a revision is started or reopened"));
	connect(m_close, &QPushButton::clicked, this, &RevisionsConfigPage::closeRevision);
	m_reopen = new QPushButton(tr("Reopen"), this);
	m_reopen->setObjectName(QStringLiteral("reopenRevision"));
	m_reopen->setToolTip(tr("Open the selected closed revision again: the sheets edited "
							"are ticked on it"));
	connect(m_reopen, &QPushButton::clicked, this, &RevisionsConfigPage::reopenRevision);
	connect(m_table, &QTableWidget::currentCellChanged, this, &RevisionsConfigPage::updateButtons);
		//The Folios cell is not typed in: a double-click opens the list
	connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int column) {
		if (column == 5)
			chooseFolios(row);
	});
}

void RevisionsConfigPage::initLayout()
{
	auto *buttons = new QHBoxLayout;
	buttons->addWidget(m_add);
	buttons->addWidget(m_remove);
	buttons->addWidget(m_folios);
	buttons->addSpacing(12);
	buttons->addWidget(m_start);
	buttons->addWidget(m_close);
	buttons->addWidget(m_reopen);
	buttons->addStretch();
	auto *layout = new QVBoxLayout(this);
	auto *help = new QLabel(tr("The project's revision history, the latest last. "
							   "A table on a folio can print it."), this);
	help->setWordWrap(true);
	layout->addWidget(help);
		//The buttons above the table: the page is as tall as the tallest
		//page of the dialog (a QStackedWidget), and the table stretches
		//to fill it, so buttons under it would be far out of view
	layout->addLayout(buttons);
	layout->addWidget(m_table);
}

void RevisionsConfigPage::readValuesFromProject()
{
	const QList<Revision> revisions = m_project->revisions().revisions();
	m_table->setRowCount(0);
	for (const Revision &r : revisions) {
		const int row = m_table->rowCount();
		m_table->insertRow(row);
		const QString values[] = {r.revision, r.date, r.description, r.author, r.approver};
		for (int column = 0 ; column < 5 ; ++column)
			m_table->setItem(row, column, new QTableWidgetItem(values[column]));
		showFolios(row, r.folios);
		showState(row, r.state);
		m_table->item(row, 6)->setData(Qt::UserRole + 1, r.items);
	}
	updateButtons();
}

void RevisionsConfigPage::adjustReadOnly()
{
		//A project locked by its revisions is unlocked here: only its
		//file being read-only stops this page
	const bool read_only = m_project->isFileReadOnly();
	m_table->setEditTriggers(read_only ? QAbstractItemView::NoEditTriggers
									   : QAbstractItemView::AllEditTriggers);
	m_add->setEnabled(!read_only);
	m_remove->setEnabled(!read_only);
	m_folios->setEnabled(!read_only);
	updateButtons();
}

void RevisionsConfigPage::applyProjectConf()
{
	QList<Revision> revisions;
	for (int row = 0 ; row < m_table->rowCount() ; ++row) {
		const auto text = [this, row](int column) {
			const QTableWidgetItem *item = m_table->item(row, column);
			return item ? item->text().trimmed() : QString();
		};
		Revision r{text(0), text(1), text(2), text(3), text(4), {}};
		if (const QTableWidgetItem *item = m_table->item(row, 5))
			r.folios = item->data(Qt::UserRole).toStringList();
		r.state = state(row);
		if (const QTableWidgetItem *item = m_table->item(row, 6))
			r.items = item->data(Qt::UserRole + 1).toStringList();
		revisions << r;
	}
	RevisionList list;
	list.setRevisions(revisions);
	m_project->setRevisions(list);
}

/**
	@brief RevisionsConfigPage::addRevision
	A new row at the end, dated today, its date typed in ISO 8601, and
	ready to be typed in
*/
void RevisionsConfigPage::addRevision()
{
	const int row = m_table->rowCount();
	m_table->insertRow(row);
	for (int column = 0 ; column < 5 ; ++column)
		m_table->setItem(row, column, new QTableWidgetItem(
			column == 1 ? QDate::currentDate().toString(Qt::ISODate) : QString()));
	showFolios(row, {});
	showState(row, Revision::State::None);
	m_table->setCurrentCell(row, 0);
	m_table->setFocus();
		//Once the new row is laid out: opened at once, the editor fails
	QTimer::singleShot(0, m_table, [this, row]() {
		if (QTableWidgetItem *item = m_table->item(row, 0))
			m_table->editItem(item);
	});
}

/**
	@brief RevisionsConfigPage::keyPressEvent
	Return or Enter typed in the table ends the edit of a cell (the cell's
	editor has already taken the text): it must not go on up to the
	dialog, whose default button would close it. Elsewhere on the page
	they reach the dialog as usual.
*/
void RevisionsConfigPage::keyPressEvent(QKeyEvent *event)
{
	if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
			&& m_table && (m_table->hasFocus() || m_table->isAncestorOf(focusWidget()))) {
		event->accept();
		return;
	}
	ProjectConfigPage::keyPressEvent(event);
}

void RevisionsConfigPage::removeRevision()
{
	const int row = m_table->currentRow();
	if (row >= 0)
		m_table->removeRow(row);
	updateButtons();
}

/**
	@brief RevisionsConfigPage::projectFolios
	@return the project's folios in order, each with its uuid and the
	text it is listed by: its position, its own number when it has one,
	and its title
*/
QList<RevisionsConfigPage::Folio> RevisionsConfigPage::projectFolios() const
{
	QList<Folio> folios;
	QSqlQuery query = m_project->dataBase()->newQuery(QStringLiteral(
		"SELECT folio_number, folio, title, folio_uuid FROM qet_folios ORDER BY folio_number"));
	if (!query.exec())
		return folios;
	while (query.next()) {
		QString text = query.value(0).toString();
		const QString number = query.value(1).toString().trimmed();
		if (!number.isEmpty() && number != text)
			text += QStringLiteral(" (%1)").arg(number);
		const QString title = query.value(2).toString().trimmed();
		if (!title.isEmpty())
			text += QStringLiteral(" - ") + title;
		folios << Folio{query.value(3).toString(), text};
	}
	return folios;
}

/**
	@brief RevisionsConfigPage::showFolios
	Show in the Folios cell of @p row the folios of @p folios, by their
	position in the project, and keep their uuids in it. A folio no
	longer in the project is kept, not shown.
*/
void RevisionsConfigPage::showFolios(int row, const QStringList &folios)
{
	QStringList positions;
	const QList<Folio> all = projectFolios();
	for (int i = 0 ; i < all.size() ; ++i)
		if (folios.contains(all.at(i).uuid))
			positions << QString::number(i + 1);
	auto *item = new QTableWidgetItem(positions.join(QStringLiteral(", ")));
	item->setData(Qt::UserRole, folios);
	item->setFlags(item->flags() & ~Qt::ItemIsEditable);
	item->setToolTip(tr("Double-click to tick the sheets this revision changed"));
	m_table->setItem(row, 5, item);
}

/**
	@brief RevisionsConfigPage::chooseFolios
	The list of the project's folios, ticked where revision @p row
	changed them: the ticks chosen go to the row
*/
void RevisionsConfigPage::chooseFolios(int row)
{
	if (row < 0 || row >= m_table->rowCount() || m_project->isFileReadOnly())
		return;
	const QTableWidgetItem *cell = m_table->item(row, 5);
	const QStringList ticked = cell ? cell->data(Qt::UserRole).toStringList() : QStringList();
	const QTableWidgetItem *index = m_table->item(row, 0);

	QDialog dialog(this);
	dialog.setWindowTitle(tr("Sheets changed by revision %1")
						  .arg(index ? index->text() : QString::number(row + 1)));
	auto *layout = new QVBoxLayout(&dialog);
	auto *list = new QListWidget(&dialog);
	list->setObjectName(QStringLiteral("revisionFolios"));
	const QList<Folio> folios = projectFolios();
	for (const Folio &folio : folios) {
		auto *item = new QListWidgetItem(folio.text, list);
		item->setData(Qt::UserRole, folio.uuid);
		item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
		item->setCheckState(ticked.contains(folio.uuid) ? Qt::Checked : Qt::Unchecked);
	}
	layout->addWidget(list);
	auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout->addWidget(box);
	if (dialog.exec() != QDialog::Accepted)
		return;

		//The folios ticked, and those no longer in the project as they were
	QStringList chosen;
	for (const QString &uuid : ticked) {
		bool in_project = false;
		for (const Folio &folio : folios)
			in_project = in_project || folio.uuid == uuid;
		if (!in_project)
			chosen << uuid;
	}
	for (int i = 0 ; i < list->count() ; ++i)
		if (list->item(i)->checkState() == Qt::Checked)
			chosen << list->item(i)->data(Qt::UserRole).toString();
	showFolios(row, chosen);
}

/**
	@brief RevisionsConfigPage::showState
	Show @p state in the Status cell of @p row, and keep it there
*/
void RevisionsConfigPage::showState(int row, Revision::State state)
{
	auto *item = new QTableWidgetItem(state == Revision::State::Open ? tr("open")
									  : state == Revision::State::Closed ? tr("closed")
									  : QString());
	item->setData(Qt::UserRole, int(state));
		//The items edited while it was open, kept as they are
	if (const QTableWidgetItem *before = m_table->item(row, 6))
		item->setData(Qt::UserRole + 1, before->data(Qt::UserRole + 1));
	item->setFlags(item->flags() & ~Qt::ItemIsEditable);
	m_table->setItem(row, 6, item);
}

Revision::State RevisionsConfigPage::state(int row) const
{
	const QTableWidgetItem *item = m_table->item(row, 6);
	return item ? Revision::State(item->data(Qt::UserRole).toInt()) : Revision::State::None;
}

/**
	@brief RevisionsConfigPage::updateButtons
	Start a revision when none is open, close the open one
*/
void RevisionsConfigPage::updateButtons()
{
	if (!m_start || !m_close || !m_reopen)
		return;
	bool open = false;
	for (int row = 0 ; row < m_table->rowCount() ; ++row)
		open = open || state(row) == Revision::State::Open;
	const bool read_only = m_project->isFileReadOnly();
	m_start->setEnabled(!read_only && !open);
	m_close->setEnabled(!read_only && open);
	const int row = m_table->currentRow();
	m_reopen->setEnabled(!read_only && !open && row >= 0 && state(row) == Revision::State::Closed);
}

/**
	@brief RevisionsConfigPage::startRevision
	A new revision at the end, open: from now on the sheets edited are
	ticked on it (QETProject::tickEditedFolios()), until it is closed.
	Its index follows the last one's when that is a letter or a number.
*/
void RevisionsConfigPage::startRevision()
{
	QString index;
	for (int row = m_table->rowCount() - 1 ; row >= 0 && index.isEmpty() ; --row) {
		const QTableWidgetItem *item = m_table->item(row, 0);
		const QString last = item ? item->text().trimmed() : QString();
		if (last.isEmpty())
			continue;
		bool number = false;
		const int value = last.toInt(&number);
		if (number)
			index = QStringLiteral("%1").arg(value + 1, last.size(), 10, QLatin1Char('0'));
		else if (last.size() == 1 && last.at(0).isLetter() && last.at(0).toUpper() != QLatin1Char('Z'))
			index = QString(QChar(last.at(0).unicode() + 1));
		else
			break;
	}
	if (index.isEmpty() && m_table->rowCount() == 0)
		index = QStringLiteral("A");
	addRevision();
	const int row = m_table->rowCount() - 1;
	m_table->item(row, 0)->setText(index);
	m_table->item(row, 3)->setText(QETApp::userName());
	showState(row, Revision::State::Open);
	updateButtons();
}

/**
	@brief RevisionsConfigPage::closeRevision
	The open revision is finished: the sheets edited are no longer ticked
*/
void RevisionsConfigPage::closeRevision()
{
	int row = -1;
	for (int r = 0 ; r < m_table->rowCount() && row < 0 ; ++r)
		if (state(r) == Revision::State::Open)
			row = r;
	if (row < 0)
		return;
	const auto text = [this, row](int column) {
		const QTableWidgetItem *item = m_table->item(row, column);
		return item ? item->text() : QString();
	};

		//What the revision was, said once it is done: its date is the
		//day it is closed
	QDialog dialog(this);
	dialog.setObjectName(QStringLiteral("closeRevisionDialog"));
	dialog.setWindowTitle(tr("Close revision %1").arg(text(0)));
	auto *form = new QFormLayout(&dialog);
	auto *description = new QLineEdit(text(2), &dialog);
	description->setObjectName(QStringLiteral("description"));
	auto *date = new QLineEdit(QDate::currentDate().toString(Qt::ISODate), &dialog);
	date->setObjectName(QStringLiteral("date"));
	auto *approver = new QLineEdit(text(4), &dialog);
	approver->setObjectName(QStringLiteral("approver"));
	form->addRow(tr("Description:"), description);
	form->addRow(tr("Date:"), date);
	form->addRow(tr("Approved by:"), approver);
	auto *note = new QLabel(tr("Once it is closed, the project's sheets can no longer be "
							   "edited until a revision is started or reopened."), &dialog);
	note->setWordWrap(true);
	form->addRow(note);
	auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	box->button(QDialogButtonBox::Ok)->setText(tr("Close the revision"));
	connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	form->addRow(box);
	if (dialog.exec() != QDialog::Accepted)
		return;

	m_table->item(row, 2)->setText(description->text().trimmed());
	m_table->item(row, 1)->setText(date->text().trimmed());
	m_table->item(row, 4)->setText(approver->text().trimmed());
	showState(row, Revision::State::Closed);
	updateButtons();
}

/**
	@brief RevisionsConfigPage::reopenRevision
	The selected closed revision is open again: the sheets edited are
	ticked on it, and a project locked by it can be edited
*/
void RevisionsConfigPage::reopenRevision()
{
	const int row = m_table->currentRow();
	if (row < 0 || state(row) != Revision::State::Closed)
		return;
	for (int r = 0 ; r < m_table->rowCount() ; ++r)
		if (state(r) == Revision::State::Open)
			return;
	showState(row, Revision::State::Open);
	updateButtons();
}

void RevisionsConfigPage::applyConf()
{
	if (!m_project || m_project->isFileReadOnly())
		return;
	applyProjectConf();
}
