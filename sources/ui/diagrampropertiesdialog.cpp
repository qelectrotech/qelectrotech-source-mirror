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
#include "diagrampropertiesdialog.h"

#include <diagram.h>
#include <diagramcommands.h>
#include <qetproject.h>
#include <qetgraphicsitem/conductor.h>
#include <qetgraphicsitem/conductortextitem.h>
#include <undocommand/changetitleblockcommand.h>
#include <QPropertyUndoCommand/qpropertyundocommand.h>
#include "borderpropertieswidget.h"
#include "conductorpropertieswidget.h"
#include "projectpropertiesdialog.h"
#include "titleblockpropertieswidget.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QListWidget>
#include <QScreen>
#include <QScrollArea>

/**
	@brief DiagramPropertiesDialog::DiagramPropertiesDialog
	Default constructor
	@param diagram : diagram to edit properties
	@param parent : parent widget
*/
DiagramPropertiesDialog::DiagramPropertiesDialog(Diagram *diagram, QWidget *parent) :
	QDialog (parent),
	m_diagram (diagram)
{
	bool diagram_is_read_only = diagram -> isReadOnly();

	// Get some properties of edited diagram
	TitleBlockProperties titleblock = diagram -> border_and_titleblock.exportTitleBlock();
	BorderProperties     border     = diagram -> border_and_titleblock.exportBorder();
	ConductorProperties  conductors = diagram -> defaultConductorProperties;

	setWindowModality(Qt::WindowModal);
#ifdef Q_OS_MACOS
	setWindowFlags(Qt::Sheet);
#endif

	setWindowTitle(tr("Sheet properties", "window title"));

	//Border widget
	BorderPropertiesWidget *border_infos = new BorderPropertiesWidget(border, this);
	border_infos -> setReadOnly(diagram_is_read_only);
	const qreal px_per_mm = diagram -> project()
		? diagram -> project() -> paperPxPerMm() : 0;
	if (px_per_mm > 0)
		border_infos -> setPxPerMm(px_per_mm);

	//Title block widget
	TitleBlockPropertiesWidget  *titleblock_infos;

	if (QETProject *parent_project = diagram -> project())
		titleblock_infos = new TitleBlockPropertiesWidget(parent_project -> embeddedTitleBlockTemplatesCollection(), titleblock, false, diagram->project(), this);
	else
		titleblock_infos = new TitleBlockPropertiesWidget(titleblock, false, diagram->project(), this);

	titleblock_infos -> setReadOnly(diagram_is_read_only);
	connect(titleblock_infos, &TitleBlockPropertiesWidget::openAutoNumFolioEditor, this, &DiagramPropertiesDialog::editAutoFolioNum);
	border_infos -> setTitleBlockSize(titleblock_infos -> currentTitleBlockHeight(),
									  titleblock_infos -> currentTitleBlockEdge(),
									  titleblock_infos -> currentTitleBlockAlign());
	connect(titleblock_infos, &TitleBlockPropertiesWidget::titleBlockSizeChanged,
			border_infos, &BorderPropertiesWidget::setTitleBlockSize);
	//titleblock_infos->setMinimumSize(590,480); //Minimum Size needed for correct display

		//Conductor widget
	m_cpw = new ConductorPropertiesWidget(conductors, this);
	m_cpw -> setReadOnly(diagram_is_read_only);
	m_cpw -> setProject(diagram->project());

	QComboBox *autonum_combobox = m_cpw->autonumComboBox();
	autonum_combobox->addItems(diagram->project()->conductorAutoNum().keys());
	autonum_combobox->setCurrentIndex(autonum_combobox->findText(diagram->conductorsAutonumName()));

	connect(m_cpw->editAutonumPushButton(), &QPushButton::clicked, this, &DiagramPropertiesDialog::editAutonum);

		// Buttons
	QDialogButtonBox boutons(diagram_is_read_only ? QDialogButtonBox::Ok : QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	connect(&boutons, &QDialogButtonBox::accepted, this, &DiagramPropertiesDialog::accept);
	connect(&boutons, &QDialogButtonBox::rejected, this, &DiagramPropertiesDialog::reject);

		//The revisions that changed this folio (#2069): the same ticks
		//as the Folios column of Project properties > Revisions
	QETProject *project = diagram -> project();
	const QString folio_uuid = diagram -> uuid().toString();
	const RevisionList revisions = project ? project -> revisions() : RevisionList();
	QListWidget *revision_list = nullptr;
	QGroupBox *revision_box = nullptr;
	if (!revisions.isEmpty())
	{
		revision_box = new QGroupBox(tr("Revisions that changed this sheet"), this);
		auto *box_layout = new QVBoxLayout(revision_box);
		revision_list = new QListWidget(revision_box);
		revision_list -> setObjectName(QStringLiteral("folioRevisions"));
		const QList<Revision> list = revisions.revisions();
		for (const Revision &r : list)
		{
			QString text = r.revision.isEmpty() ? QStringLiteral("-") : r.revision;
			if (!r.date.isEmpty())
				text += QStringLiteral("  ") + r.date;
			if (!r.description.isEmpty())
				text += QStringLiteral("  ") + r.description;
			auto *item = new QListWidgetItem(text, revision_list);
			item -> setFlags(diagram_is_read_only ? (item -> flags() & ~Qt::ItemIsUserCheckable & ~Qt::ItemIsEnabled)
												  : (item -> flags() | Qt::ItemIsUserCheckable));
			item -> setCheckState(r.changed(folio_uuid) ? Qt::Checked : Qt::Unchecked);
		}
		box_layout -> addWidget(revision_list);
	}

		//A cabinet layout: the boxes of the devices are drawn on this
		//folio at a scale 1:n, in front or side view
	auto *layout_box = new QGroupBox(tr("Cabinet layout"), this);
	layout_box->setCheckable(true);
	layout_box->setChecked(diagram->cabinetLayoutEnabled());
	layout_box->setToolTip(tr("The devices are placed on this sheet as boxes of their size, "
							  "from their width, height and depth"));
	auto *layout_scale_sb = new QDoubleSpinBox(layout_box);
	layout_scale_sb->setPrefix(tr("1 : "));
	layout_scale_sb->setDecimals(1);
	layout_scale_sb->setRange(0.1, 10000);
	layout_scale_sb->setValue(diagram->cabinetLayoutScale());
	auto *layout_view_cb = new QComboBox(layout_box);
	layout_view_cb->addItem(tr("Front (width × height)"), int(Diagram::CabinetLayoutFront));
	layout_view_cb->addItem(tr("Side (depth × height)"), int(Diagram::CabinetLayoutSide));
	layout_view_cb->setCurrentIndex(diagram->cabinetLayoutView() == Diagram::CabinetLayoutSide ? 1 : 0);
	auto *layout_form = new QFormLayout(layout_box);
	layout_form->addRow(tr("Scale:"), layout_scale_sb);
	layout_form->addRow(tr("View of new boxes:"), layout_view_cb);
	layout_box->setEnabled(!diagram_is_read_only);

	QGridLayout *glayout = new QGridLayout;
	glayout->addWidget(border_infos,0,0);
	glayout->addWidget(titleblock_infos, 1, 0);
	glayout->addWidget(layout_box, 2, 0);
	if (revision_box)
	{
		auto *right = new QVBoxLayout;
		right -> addWidget(m_cpw);
		right -> addWidget(revision_box);
		glayout -> addLayout(right, 0, 1, 3, 1);
	}
	else
		glayout->addWidget(m_cpw, 0, 1, 3, 1);

		//The content goes in a scroll area: with the revisions box and
		//the paper size options it can be taller than a laptop screen
		//(900 px, or 1080 px at 125 % scaling), and without it the OK
		//button ends up off screen and the dialog cannot be shrunk.
	QWidget *content = new QWidget;
	content -> setLayout(glayout);
	QScrollArea *scroll_area = new QScrollArea(this);
	scroll_area -> setWidget(content);
	scroll_area -> setWidgetResizable(true);
	scroll_area -> setFrameShape(QFrame::NoFrame);

	QVBoxLayout vlayout(this);
	vlayout.addWidget(scroll_area);
	vlayout.addWidget(&boutons);

		//A scroll area proposes a small size of its own: start from the
		//size the content wants, never more than the screen offers
	const QScreen *screen = parentWidget() && parentWidget() -> screen()
		? parentWidget() -> screen() : QGuiApplication::primaryScreen();
	const QSize available = screen
		? screen -> availableGeometry().size() * 0.9 : QSize(1024, 640);
	const QSize wanted = content -> sizeHint()
		+ QSize(2 * scroll_area -> frameWidth(), 2 * scroll_area -> frameWidth())
		+ QSize(0, boutons.sizeHint().height() + vlayout.spacing())
		+ QSize(vlayout.contentsMargins().left() + vlayout.contentsMargins().right(),
				vlayout.contentsMargins().top() + vlayout.contentsMargins().bottom());
	resize(wanted.boundedTo(available));

	QET::trackDialogGeometry(this);

		//A geometry saved on a bigger screen, or before the dialog was
		//scrollable, must not push the buttons out of this screen
	resize(size().boundedTo(available));

	// if dialog is accepted
	if (this -> exec() == QDialog::Accepted && !diagram_is_read_only)
	{
		TitleBlockProperties new_titleblock = titleblock_infos  -> properties();
		BorderProperties     new_border     = border_infos -> properties();
		ConductorProperties  new_conductors = m_cpw -> properties();

		// Title block have change
		if (new_titleblock != titleblock) {
			diagram -> undoStack().push(new ChangeTitleBlockCommand(diagram, titleblock, new_titleblock));
		}

		// Border have change
		if (new_border != border) {
			diagram -> undoStack().push(new ChangeBorderCommand(diagram, border, new_border));
		}

			// The cabinet layout settings: one step of the undo stack
		const Diagram::CabinetLayoutView new_view =
				Diagram::CabinetLayoutView(layout_view_cb->currentData().toInt());
		auto *layout_undo = new QUndoCommand(tr("Change the cabinet layout of the sheet"));
		if (layout_box->isChecked() != diagram->cabinetLayoutEnabled())
			new QPropertyUndoCommand(diagram, "cabinetLayoutEnabled",
									 diagram->cabinetLayoutEnabled(), layout_box->isChecked(), layout_undo);
		if (!qFuzzyCompare(layout_scale_sb->value(), diagram->cabinetLayoutScale()))
			new QPropertyUndoCommand(diagram, "cabinetLayoutScale",
									 diagram->cabinetLayoutScale(), layout_scale_sb->value(), layout_undo);
		if (new_view != diagram->cabinetLayoutView())
			new QPropertyUndoCommand(diagram, "cabinetLayoutView",
									 QVariant::fromValue(diagram->cabinetLayoutView()),
									 QVariant::fromValue(new_view), layout_undo);
		if (layout_undo->childCount())
			diagram->undoStack().push(layout_undo);
		else
			delete layout_undo;

		// Conducteur have change
		if (new_conductors != conductors) {
#if TODO_LIST
#pragma message("@TODO implement an undo command to allow the user to undo/redo this action")
#endif
			/// TODO implement an undo command to allow the user to undo/redo this action
			diagram -> defaultConductorProperties = new_conductors;
			diagram->queueValuesStore();

				// "One text per potential" changed: show or hide the
				// conductor texts now, not at the next edit or reload.
			if (new_conductors.m_one_text_per_folio != conductors.m_one_text_per_folio)
			{
				const QList<Conductor *> conductor_list = diagram -> conductors();
				for (Conductor *c : conductor_list)
					c -> updateTextVisibility();
				for (Conductor *c : conductor_list)
					c -> calculateTextItemPosition();
			}
		}

			// The revisions that changed this folio: only the ticks the
			// user changed, on the list as it is now -- an edit made
			// above may have ticked this folio on the open revision
		if (revision_list)
		{
			const QList<Revision> shown = revisions.revisions();
			QList<Revision> list = project -> revisions().revisions();
			bool changed = false;
			for (int i = 0 ; i < list.size() && i < shown.size()
				 && i < revision_list -> count() ; ++i)
			{
				const bool ticked = revision_list -> item(i) -> checkState() == Qt::Checked;
				if (ticked != shown.at(i).changed(folio_uuid)
					&& ticked != list.at(i).changed(folio_uuid))
				{
					list[i].setChanged(folio_uuid, ticked);
					changed = true;
				}
			}
			if (changed)
			{
				RevisionList new_revisions;
				new_revisions.setRevisions(list);
				project -> setRevisions(new_revisions);
			}
		}
			// Conductor autonum name
		if (autonum_combobox->currentText() != diagram->conductorsAutonumName())
		{
			diagram->setConductorsAutonumName (autonum_combobox->currentText());
			diagram->project()->conductorAutoNumChanged();
		}
	}
}

/**
	@brief DiagramPropertiesDialog::diagramPropertiesDialog
	Static method to get a DiagramPropertiesDialog.
	@param diagram : diagram to edit properties
	@param parent : parent widget
*/
void DiagramPropertiesDialog::diagramPropertiesDialog(Diagram *diagram, QWidget *parent) {
	DiagramPropertiesDialog dialog(diagram, parent);
}

/**
	@brief DiagramPropertiesDialog::editAutonum
	Open conductor autonum editor
*/
void DiagramPropertiesDialog::editAutonum()
{
	ProjectPropertiesDialog ppd (m_diagram->project(), this);
	ppd.setCurrentPage(ProjectPropertiesDialog::Autonum);
	ppd.exec();
	m_cpw->autonumComboBox()->clear();
	m_cpw->autonumComboBox()->addItems(m_diagram->project()->conductorAutoNum().keys());
}

/**
	@brief DiagramPropertiesDialog::editAutonum
	Open folio autonum editor
*/
void DiagramPropertiesDialog::editAutoFolioNum ()
{
	ProjectPropertiesDialog ppd (m_diagram->project(), this);
	ppd.setCurrentPage(ProjectPropertiesDialog::Autonum);
	ppd.changeToFolio();
	ppd.exec();
}
