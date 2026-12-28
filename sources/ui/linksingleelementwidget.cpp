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
#include "linksingleelementwidget.h"
#include "../undocommand/reportstarcommand.h"
#include "../undocommand/pairrepresentation.h"
#include <QMessageBox>
#include <QPushButton>
#include "../qetgraphicsitem/reportelement.h"
#include "contactgroupselectiondialog.h"
#include <qetgraphicsitem/conductor.h>
#include <diagram.h>
#include <diagramposition.h>
#include <qetgraphicsitem/element.h>
#include <elementprovider.h>
#include <undocommand/linkelementcommand.h>
#include <qetinformation.h>
#include <qetproject.h>
#include <qetgraphicsitem/masterelement.h>
#include <ElementsCollection/elementslocation.h>
#include <ui_linksingleelementwidget.h>

#include <QTreeWidgetItem>
#include <QPointer>
#include <QTimer>

#include "../devicetype/devicetypelink.h"
#include <QCompleter>
#include <QKeyEvent>
#include <QInputDialog>
#include <QMessageBox>

#include <bridge/bridgemanager.h>
#include <QCheckBox>
#include <QSettings>
#include <QSignalBlocker>


namespace {
	/**
		@return whether the master @p symbol, on a folio not built yet
		(lazy folios), is full: the rule of MasterElement::isFull(), its
		links and kind information read from the project database and its
		contact groups from its definition, without building its folio
	*/
	bool unbuiltMasterIsFull(QETProject *project, const projectDataBase::FolioSymbol &symbol)
	{
		const int linked = int(project->dataBase()->linkedSymbols(symbol.uuid).size());
		ElementData data;
		const QDomElement definition = ElementsLocation(symbol.location, project).xml();
		if (!definition.isNull()) {
			data.fromXml(definition);
		}
		if (!data.m_slave_contact_groups.isEmpty()) {
			return linked >= data.m_slave_contact_groups.size();
		}
		const QVariant max_slaves = project->dataBase()->elementKindInformation(symbol.uuid)
				.value(QStringLiteral("max_slaves"));
		if (!max_slaves.isValid() || max_slaves.toString().isEmpty()
				|| max_slaves.toInt() == -1) {
			return false;
		}
		return linked >= max_slaves.toInt();
	}
}

/**
	@brief LinkSingleElementWidget::LinkSingleElementWidget
	Default constructor
	@param elmt
	the edited element
	@param parent
	the parent widget
*/
LinkSingleElementWidget::LinkSingleElementWidget(Element *elmt,
						 QWidget *parent) :
	AbstractElementPropertiesEditorWidget(parent),
	ui(new Ui::LinkSingleElementWidget)
{
	ui->setupUi(this);
	
	ui->m_tree_widget->setContextMenuPolicy(Qt::CustomContextMenu);
	m_context_menu  = new QMenu(this);
	m_link_action   = new QAction(tr("Link the item"), this);
	m_show_qtwi     = new QAction(tr("Show item"), this);
	m_show_element  = new QAction(tr("Show slave element"), this);
	m_save_header_state = new QAction(tr("Save the layout"), this);

	// Hide the full-masters checkbox for non-slave elements
	const bool is_slave = (elmt && elmt->elementData().m_type == ElementData::Slave);
	ui->m_hide_full_masters_cb->setVisible(is_slave);

	// Restore persisted state before connecting to avoid toggled firing buildTree()
	// while m_element is still null.
	{
		const QSignalBlocker blocker(ui->m_hide_full_masters_cb);
		QSettings settings;
		ui->m_hide_full_masters_cb->setChecked(
			settings.value(QStringLiteral("link-element-widget/hideFullMasters"), false).toBool());
	}

	connect(ui->m_hide_full_masters_cb, &QCheckBox::toggled,
		this, &LinkSingleElementWidget::hideFullMastersToggled);

		//A folio report may be a star: linked to every free report of the
		//other kind with its name on another folio (@sa ReportStar)
	m_star_cb = new QCheckBox(tr("Star: link every report of this name on the other folios"), this);
	m_star_cb->setToolTip(tr("One source going out to many folios, a +24V say: the report "
							 "is linked to every free report of the other kind with its "
							 "name and shows all their positions."));
	ui->gridLayout->addWidget(m_star_cb, ui->gridLayout->rowCount(), 0, 1, -1);
	m_star_cb->setVisible(elmt && (elmt->elementData().m_type & ElementData::AllReport));
		//A contact may be shown on another folio as a pair
		//cross-reference (@sa PairRepresentation)
	m_pair_pb = new QPushButton(tr("Show as pair cross-reference..."), this);
	m_pair_pb->setToolTip(tr("Draw this contact once more on another folio, as a drawing "
							 "only: it follows the label and terminals of this contact, "
							 "and the two point at each other"));
	ui->gridLayout->addWidget(m_pair_pb, ui->gridLayout->rowCount(), 0, 1, -1);
	connect(m_pair_pb, &QPushButton::clicked, this, [this]() {
		Element *real = m_element.data();
		if (!real || !real->diagram()) return;
		if (real->isPairRepresentation()) {
				//On a representation the button goes to the real contact
			if (Element *other = PairRepresentation::realOf(real)) {
				other->diagram()->showMe();
				other->setHighlighted(true);
			} else if (QUndoCommand *undo = PairRepresentation::release(real)) {
					//Its real contact is gone (deleted): it becomes one
				real->diagram()->undoStack().push(undo);
				updateUi();
			}
			return;
		}
		QETProject *project = real->diagram()->project();
		QStringList names;
		const QList<Diagram *> folios = project->diagrams();
		for (Diagram *d : folios)
			names << QStringLiteral("%1 - %2").arg(d->folioIndex() + 1).arg(d->title());
		bool ok = false;
		const QString chosen = QInputDialog::getItem(this, tr("Pair cross-reference"),
				tr("Folio to show the contact on:"), names,
				int(folios.indexOf(real->diagram())), false, &ok);
		if (!ok) return;
		Diagram *folio = folios.value(int(names.indexOf(chosen)));
		if (!folio) return;
			//Beside the contact on its own folio, at its place on another
		const QPointF pos = folio == real->diagram() ? real->pos() + QPointF(40, 0) : real->pos();
		QString problem;
		Element *rep = PairRepresentation::create(real, folio, pos, &problem);
		if (!rep) {
			QMessageBox::warning(this, tr("Pair cross-reference"), problem);
			return;
		}
		folio->showMe();
		rep->setSelected(true);
	});

	setUpIdField();

	connect(m_star_cb, &QCheckBox::toggled, this, [this](bool star) {
		auto *report = dynamic_cast<ReportElement *>(m_element.data());
		if (!report || !report->diagram()) return;
		if (QUndoCommand *cmd = ReportStar::command(report, star))
			report->diagram()->undoStack().push(cmd);
	});
	
	connect(m_show_qtwi, &QAction::triggered, this, [this]()
	{
		this->on_m_tree_widget_itemDoubleClicked(this->m_qtwi_at_context_menu, 0);
	});

	connect(m_link_action,
			&QAction::triggered,
			this,
			&LinkSingleElementWidget::linkTriggered);
	
	connect(m_show_element,  &QAction::triggered, this, [this]()
	{
		this->m_element->diagram()->showMe();
		this->m_element->setHighlighted(true);
		if(this->m_showed_element)
			m_showed_element->setHighlighted(false);
	});
	
	QHeaderView *qhv = ui->m_tree_widget->header();
	qhv->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(qhv,
		&QHeaderView::customContextMenuRequested,
		this,
		&LinkSingleElementWidget::headerCustomContextMenuRequested);
	connect(m_save_header_state, &QAction::triggered, [this, qhv]()
	{
		QByteArray qba = qhv->saveState();
		QSettings settings;
		
		const auto elmt_type{this->m_element->elementData().m_type};
		if (elmt_type & ElementData::AllReport)
			settings.setValue(QStringLiteral("link-element-widget/report-state"), qba);
		else if (elmt_type == ElementData::Slave)
			settings.setValue(QStringLiteral("link-element-widget/slave-state"), qba);
	});
			
	setElement(elmt);
}

/**
	@brief LinkSingleElementWidget::~LinkSingleElementWidget
	Default destructor
*/
LinkSingleElementWidget::~LinkSingleElementWidget()
{
		//Losing the focus on the way out is not an answer
	ui->m_id_field->disconnect(this);
	if(m_showed_element)
		m_showed_element->setHighlighted(false);
	
	if(m_element)
	{
		m_element->setHighlighted(false);		
		if (!m_element->isFree())
			m_element->linkedElements().first()->setHighlighted(false);
	}
	delete ui;
}

/**
	@brief LinkSingleElementWidget::setElement
	Set element to be the edited element.
	@param element
*/
void LinkSingleElementWidget::setElement(Element *element)
{
	if (m_element == element)
		return;

		//Remove connection of previous edited element
	if (m_element)
	{
			//An element just taken off its folio (a contact replaced by its
			//copy with the terminals of its device type) has no diagram:
			//the connection to its project stays, made unique below
		if (m_element->diagram())
			disconnect(m_element->diagram()->project(),
				   &QETProject::diagramRemoved,
				   this,
				   &LinkSingleElementWidget::diagramWasRemovedFromProject);
		disconnect(m_element.data(),
			   &Element::linkedElementChanged,
			   this,
			   &LinkSingleElementWidget::updateUi);
		disconnect(m_element.data(), &Element::elementInfoChange,
				   this, &LinkSingleElementWidget::waitingIdChanged);
		m_element->setHighlighted(false);
	}
	
	if(m_showed_element)
		m_showed_element->setHighlighted(false);
	
	m_wait = false;
	m_unlink = false;
	m_showed_element = nullptr;
	m_element_to_link = nullptr;
	m_pending_qtwi = nullptr;

		//Setup the new element, connection and ui
	m_element = element;

	const auto elmt_type{m_element->elementData().m_type};
	if (elmt_type == ElementData::Slave)
		m_filter = ElementData::Master;
	else if (elmt_type & ElementData::AllReport)
		m_filter = elmt_type == ElementData::NextReport
				? ElementData::PreviousReport
				: ElementData::NextReport;
	else
		m_filter = ElementData::Simple;

	connect(m_element->diagram()->project(), &QETProject::diagramRemoved,
		this, &LinkSingleElementWidget::diagramWasRemovedFromProject,
		Qt::UniqueConnection);
	connect(m_element.data(), &Element::linkedElementChanged,
		this, &LinkSingleElementWidget::updateUi, Qt::QueuedConnection);
	connect(m_element.data(), &Element::elementInfoChange,
		this, &LinkSingleElementWidget::waitingIdChanged);

	updateUi();
}

/**
	@brief LinkSingleElementWidget::apply
	Apply the new property of the edited element by pushing
	the associated undo command to parent project undo stack
*/
void LinkSingleElementWidget::apply()
{
		//A bridge and a wire may not meet through a link: a bar in the
		//cabinet and a wire on the drawing are not one thing, whatever
		//brings them to the same connection. Said here, where the link
		//is made -- while a line is drawn nobody knows yet what it will
		//meet.
	if (m_element_to_link && m_element
		&& BridgeManager::linkJoinsBridgeToWire(
				m_element->diagram() ? m_element->diagram()->project() : nullptr,
				m_element,
				m_element_to_link))
	{
		QMessageBox::warning(this,
							  tr("That link cannot be made"),
							  tr("A bridge and a wire cannot be joined through these "
								 "items: what one side carries and what the other "
								 "carries are two different things.\n\n"
								 "Connect a bridge to a bridge, or a wire to a wire."));
		if (m_pending_qtwi) {
			for (int i = 0 ; i < 6 ; ++i) {
				m_pending_qtwi->setBackground(i, QBrush(Qt::white, Qt::NoBrush));
			}
		}
		m_unlink = false;
		m_element_to_link = nullptr;
		m_pending_qtwi = nullptr;
		m_pending_group_index = -1;
		return;
	}

		//One bar of a bridge lies across one Klemmleiste, whatever
		//sheet it stands on: a link joining bridges of two of them may
		//not be made. Said here, where the link is made.
	if (m_element_to_link && m_element
		&& BridgeManager::linkJoinsDifferentStrips(
				m_element->diagram() ? m_element->diagram()->project() : nullptr,
				m_element, m_element_to_link))
	{
		QMessageBox::warning(this,
							  tr("That link cannot be made"),
							  tr("A bridge lies across one terminal strip: the "
								 "bridges these items carry are of two of them, "
								 "and a link would join them.\n\n"
								 "Bring them into one terminal strip first."));
		m_unlink = false;
		m_element_to_link = nullptr;
		m_pending_qtwi = nullptr;
		m_pending_group_index = -1;
		return;
	}

		//A contact going to another master is a step of its own: merged
		//with the step which linked it (LinkElementCommand::mergeWith()),
		//undoing it would not bring it back to the master it had
	const bool move = m_wait || (m_element_to_link && m_element
			&& m_element->linkType() == Element::Slave && !m_element->isFree());
	QUndoCommand *undo = associatedUndo();
	if (undo) {
		QUndoStack &stack = m_element->diagram()->undoStack();
		if (move) stack.beginMacro(undo->text());
		stack.push(undo);
		if (move) stack.endMacro();
	}
	
	m_wait = false;
	m_unlink = false;
	m_element_to_link = nullptr;
	m_pending_qtwi = nullptr;
	m_pending_group_index = -1;
}

/**
	@brief LinkSingleElementWidget::associatedUndo
	@return the undo command associated to the current edition
	if there isn't change, return nulptr
*/
QUndoCommand *LinkSingleElementWidget::associatedUndo() const
{
	LinkElementCommand *undo = new LinkElementCommand(m_element);

	if (m_wait) {
		undo->setWaitingId(m_waiting_id);
		return undo;
	}
	if (m_element_to_link || m_unlink)
	{
		if (m_element_to_link) {
				//A star keeps the reports it has and takes this one too
			if (m_element->isReportStar())
				undo->setLink(m_element->linkedElements() << m_element_to_link);
				//A contact linked already goes to another master in one
				//step: setLink() takes a free one only
			else if (m_element->linkType() == Element::Slave && !m_element->isFree())
				undo->setLinkedAfter({m_element_to_link});
			else
				undo->setLink(m_element_to_link);
			if (m_pending_group_index >= 0) {
				undo->setGroupIndex(m_pending_group_index);
			}
		}
		else if (m_unlink)
			undo->unlinkAll();

		return undo;
	}

	return nullptr;
}

/**
	@brief LinkSingleElementWidget::title
	@return the title used for this editor
*/
QString LinkSingleElementWidget::title() const
{
	if (m_element->elementData().m_type & ElementData::AllReport)
		return tr("Sheet reference");
	else
		return tr("Cross-reference (slave)");
}

/**
	@brief LinkSingleElementWidget::updateUi
	Update the content of this widget
*/
void LinkSingleElementWidget::updateUi()
{
	m_unlink = false;

		//Update the behavior of link/unlink button
	if (m_element->isFree())
		hideButtons();
	else
		showButtons();
		//A pair cross-reference lives only through its link: unlinking it
		//would leave an orphan drawing, so it is deleted instead
	const bool orphan = m_element->isPairRepresentation()
			&& !PairRepresentation::realOf(m_element.data());
	if (m_element->isPairRepresentation() && !orphan)
		ui->m_unlink_pb->hide();

	if (m_pair_pb) {
		const bool slave = m_element->elementData().m_type == ElementData::Slave
				&& m_element->elementData().m_slave_type != ElementData::PLCSlave;
		m_pair_pb->setVisible(slave && (m_element->isPairRepresentation() || !m_element->isFree()));
		m_pair_pb->setText(orphan
				? tr("Make it an ordinary contact (its real contact is gone)")
				: m_element->isPairRepresentation()
				? tr("Go to the real contact (this is its pair cross-reference)")
				: tr("Show as pair cross-reference..."));
	}
	if (m_star_cb) {
		const bool report = m_element->elementData().m_type & ElementData::AllReport;
		m_star_cb->setVisible(report);
		const QSignalBlocker blocker(m_star_cb);
		m_star_cb->setChecked(report && m_element->isReportStar());
			//A star takes more reports while it has some
		if (report && m_element->isReportStar())
			ui->m_search_field->show();
	}
	
	updateIdField();
	buildTree();
}

/**
	@brief LinkSingleElementWidget::buildTree
	Build the content of the QTreeWidget
*/
void LinkSingleElementWidget::buildTree()
{
	clearTreeWidget();
	setUpHeaderLabels();
	QSettings settings;
	
	const auto elmt_vector{availableElements()};

	if (m_element->elementData().m_type == ElementData::Slave)
	{
		m_full_masters.clear();
		
		for(const auto &elmt : elmt_vector)
		{
			QStringList search_list;
			QStringList str_list;

			str_list << elmt->actualLabel();
			if(!str_list.last().isEmpty()) {
				search_list << str_list.last();
			}
			
			str_list << elmt->elementInformations()[QETInformation::ELMT_COMMENT].toString();
			if (!str_list.last().isEmpty())
				search_list << str_list.last();
			
			if (const auto diag = elmt->diagram())
			{
				if (settings.value(QStringLiteral("genericpanel/folio"), false).toBool())
				{
					autonum::sequentialNumbers seq;
					QString F =autonum::AssignVariables::formulaToLabel(
								diag->border_and_titleblock.folio(), seq, diag, elmt);
					str_list << F;
				}
				else
				{
					str_list << QString::number(diag->folioIndex() + 1);
				}
				str_list << diag->convertPosition(elmt->scenePos()).toString();
				str_list << diag->title();
			}
			else
			{
				qDebug() << "In method void LinkSingleElementWidget::updateUi(), provided element must be in a diagram";
			}
			
			QTreeWidgetItem *qtwi = new QTreeWidgetItem(ui->m_tree_widget, str_list);
			m_qtwi_elmt_hash.insert(qtwi, elmt);
			m_qtwi_strl_hash.insert(qtwi, search_list);

			// Check if this master is full
			if (elmt->linkType() == Element::Master) {
				MasterElement *me = qobject_cast<MasterElement*>(elmt);
				if (me && me->isFull()) {
					m_full_masters.insert(qtwi);
					if (ui->m_hide_full_masters_cb->isChecked())
						qtwi->setHidden(true);
				}
			}
		}
		
		
		QVariant v = settings.value(QStringLiteral("link-element-widget/slave-state"));
		if(!v.isNull())
			ui->m_tree_widget->header()->restoreState(v.toByteArray());
	}
	
	else if (m_element->elementData().m_type & ElementData::AllReport)
	{	
		for(const auto &elmt : elmt_vector)
		{
			QStringList search_list;
			QStringList str_list;
			
			if (!elmt->conductors().isEmpty())
			{
					//Its first wire, else its first pipe or signal line
				const QList<Conductor *> lines = elmt->conductors();
				const Conductor *wire = Conductor::firstWire(lines);
				ConductorProperties cp = (wire ? wire : lines.first())->properties();
				str_list << cp.text;
				if (!str_list.last().isEmpty())
					search_list << str_list.last();
				str_list << cp.m_function;
				if (!str_list.last().isEmpty())
					search_list << str_list.last();
				str_list << cp.m_tension_protocol;
				if (!str_list.last().isEmpty())
					search_list << str_list.last();
				str_list << cp.m_wire_color;
				if (!str_list.last().isEmpty())
					search_list << str_list.last();
				str_list << cp.m_wire_section;
				if (!str_list.last().isEmpty())
					search_list << str_list.last();
			}
			else
				str_list << "" << "" << "" << "" << "";
			
			if (Diagram *diag = elmt->diagram())
			{
				if (settings.value(QStringLiteral("genericpanel/folio"), false).toBool())
				{
					autonum::sequentialNumbers seq;
					QString F =autonum::AssignVariables::formulaToLabel(diag->border_and_titleblock.folio(), seq, diag, elmt);
					str_list << F;
				}
				else
				{
					str_list << QString::number(diag->folioIndex() + 1);
				}
				str_list << diag->convertPosition(elmt->scenePos()).toString();
				str_list << diag->title();
			}
			else
			{
				qDebug() << "In method void LinkSingleElementWidget::updateUi(), provided element must be in a diagram";
			}
			
			QTreeWidgetItem *qtwi = new QTreeWidgetItem(ui->m_tree_widget, str_list);
			m_qtwi_elmt_hash.insert(qtwi, elmt);
			m_qtwi_strl_hash.insert(qtwi, search_list);
		}
		
		QSettings settings;
		QVariant v = settings.value(QStringLiteral("link-element-widget/report-state"));
		auto *header = ui->m_tree_widget->header();
		if (v.isNull() || !header->restoreState(v.toByteArray()))
		{
			// Keep logical column IDs stable for saved layouts, but show the
			// folio identity first even when the candidate has no conductor.
			for (int column = 5; column < 8; ++column)
				header->moveSection(header->visualIndex(column), column - 5);
			ui->m_tree_widget->resizeColumnToContents(5);
			ui->m_tree_widget->resizeColumnToContents(6);
		}
	}
	addUnbuiltRows();
	setUpCompleter();
}

/**
	@brief LinkSingleElementWidget::setLiveEdit
	@param live_edit
	@return
*/
bool LinkSingleElementWidget::setLiveEdit(bool live_edit)
{
	m_live_edit = live_edit;
	return true;
}

/**
	@brief LinkSingleElementWidget::availableElements
	@return A QList with all available elements
	to be linked with the edited element.
	This method takes care of the "find in diagram" combo box
*/
QVector <QPointer<Element>> LinkSingleElementWidget::availableElements()
{
	QVector <QPointer<Element>> elmt_vector;
	//if element isn't free and unlink isn't pressed, return an empty list
	if (!m_element->isFree() && !m_unlink)
		return elmt_vector;
	
	if (!m_element->diagram() || !m_element->diagram()->project()) return elmt_vector;
	
	ElementProvider ep(m_element->diagram()->project());
		//The folios not built yet (lazy folios) are listed from the
		//project database by addUnbuiltRows(), without building them
	ep.setBuiltOnly(true);
	if (m_filter & ElementData::AllReport)
		elmt_vector = ep.freeElement(m_filter);
	else
		elmt_vector = ep.find(m_filter);
	
	//If element is linked, remove is parent from the list
	if(!m_element->isFree()) elmt_vector.removeAll(m_element->linkedElements().first());

	// Filter out incompatible elements: PLC and non-PLC must not mix
	const bool element_is_plc = (m_element->elementData().m_type == ElementData::Slave &&
				     m_element->elementData().m_slave_type == ElementData::PLCSlave);
	for (int i = elmt_vector.size() - 1; i >= 0; --i) {
		Element *elmt = elmt_vector.at(i);

			//A wire does not go on as a pipe on another folio
		if ((m_filter & ElementData::AllReport)
				&& !LinkElementCommand::reportsShareMedium(m_element, elmt)) {
			elmt_vector.removeAt(i);
			continue;
		}

		if (elmt->linkType() == Element::Master) {
			const bool master_is_plc = (elmt->elementData().m_master_type == ElementData::PLC);

			// PLC slave can only link to PLC master, and vice versa
			if (element_is_plc != master_is_plc) {
				elmt_vector.removeAt(i);
				continue;
			}

				// A master at its declared limit stays in the list. Removing
				// it made a full master indistinguishable from one that does
				// not exist: the candidate simply was not there, with nothing
				// to say why. The limit is advisory -- see the prompt in
				// MasterPropertiesWidget::on_link_button_clicked() -- so the
				// user decides, rather than the list deciding for them.
		}
	}
	return elmt_vector;
}

/**
	@brief LinkSingleElementWidget::setUpCompleter
	Setup the completer of search_field
*/
void LinkSingleElementWidget::setUpCompleter()
{
	ui->m_search_field->clear();
	if(ui->m_search_field->completer())
		delete ui->m_search_field->completer();
	
	QStringList search;
	for(const auto &str_list : m_qtwi_strl_hash.values())
		search.append(str_list);
	
	QCompleter *c = new QCompleter(search, ui->m_search_field);
	c->setCaseSensitivity(Qt::CaseInsensitive);
	ui->m_search_field->setCompleter(c);
}

/**
	@brief LinkSingleElementWidget::clearTreeWidget
	Clear the tree widget.
	Delete all QTreeWidget (in the tree widget and in the hash).
	Clear the hash.
*/
void LinkSingleElementWidget::clearTreeWidget()
{
	m_pending_qtwi = nullptr;

	while(ui->m_tree_widget->topLevelItemCount())
	{
		QTreeWidgetItem *qtwi = ui->m_tree_widget->takeTopLevelItem(0);
		if (!m_qtwi_elmt_hash.contains(qtwi))
			delete qtwi;
	}
	
	foreach(QTreeWidgetItem *qtwi, m_qtwi_elmt_hash.keys())
		delete qtwi;
	
	m_qtwi_elmt_hash.clear();
	m_qtwi_uuid_hash.clear();
	m_qtwi_strl_hash.clear();
	m_full_masters.clear();
}

void LinkSingleElementWidget::setUpHeaderLabels()
{
	QStringList list;
	const QSettings settings;
	
	const auto elmt_type{m_element->elementData().m_type};
	if (elmt_type == ElementData::Slave)
	{
		if (settings.value(QStringLiteral("genericpanel/folio"), false).toBool())
		{
			list << tr("Label")
			     << tr("Annotation")
			     << tr("Sheet label")
			     << tr("Position")
			     << tr("Sheet title");
		}
		else
		{
			list << tr("Label")
			     << tr("Annotation")
			     << tr("Sheet no.")
			     << tr("Position")
			     << tr("Sheet title");
		}
	}
	
	if (elmt_type & ElementData::AllReport)
	{
		if (settings.value(QStringLiteral("genericpanel/folio"), false).toBool())
		{
			list << tr("N° wire")
			     << tr("Function")
			     << tr("Voltage / Protocol")
			     << tr("Conductor color")
			     << tr("Conductor section")
			     << tr("Sheet label")
			     << tr("Position")
			     << tr("Sheet title");
		}
		else
		{
			list << tr("N° wire")
			     << tr("Function")
			     << tr("Voltage / Protocol")
			     << tr("Conductor color")
			     << tr("Conductor section")
			     << tr("Sheet no.")
			     << tr("Position")
			     << tr("Sheet title");
		}
	}
	
	ui->m_tree_widget->setHeaderLabels(list);
}

/**
	@brief LinkSingleElementWidget::diagramWasRemovedFromProject
	This slot is called when a diagram
	is removed from the parent project of edited element
	to update the content of this widget
*/
void LinkSingleElementWidget::diagramWasRemovedFromProject()
{
	// We use a timer because if the removed diagram
	// contains the master element linked to the edited element
	// we must wait for this elements to be unlinked,
	// or else the list of available master isn't up to date
	QTimer::singleShot(10, this, &LinkSingleElementWidget::updateUi);
}

void LinkSingleElementWidget::showedElementWasDeleted()
{
	m_showed_element = nullptr;
}

/**
	@brief LinkSingleElementWidget::linkTriggered
	Action linkis triggered
*/
void LinkSingleElementWidget::linkTriggered()
{
	if(!m_qtwi_at_context_menu)
		return;

	m_wait = false;
	m_element_to_link = elementOf(m_qtwi_at_context_menu);
	if (!prepareLink())
		return;

	if(m_live_edit)
	{
		apply();
		updateUi();
	}
	else
	{
		setPendingRow(m_qtwi_at_context_menu);
		updateIdField();
	}
}

/**
	@brief LinkSingleElementWidget::prepareLink
	Ask what linking to m_element_to_link needs to know, its contact group
	or PLC point, and refuse a device whose device type has no free part
	for this contact.
	@return whether the link is to be made; m_element_to_link is null if not
*/
bool LinkSingleElementWidget::prepareLink()
{
	m_pending_group_index = -1;

		//A device with a device type, in a project following the types:
		//only one whose type has a free part for this contact, which then
		//takes that part's terminals once linked
	if (m_element->linkType() == Element::Slave && m_element_to_link
		&& m_element_to_link->linkType() == Element::Master
		&& DeviceTypeLink::limits(m_element_to_link))
	{
		if (DeviceTypeLink::refuses(m_element_to_link, m_element)) {
			QMessageBox::warning(this, tr("That link cannot be made"),
								 tr("This device has no free contact of this kind: every "
									"part of its device type is drawn."));
			m_element_to_link = nullptr;
			return false;
		}
		QPointer<Element> slave = m_element;
		connect(m_element, &Element::linkedElementChanged, m_element, [slave]() {
				//After the link's own step: the symbol is replaced
			QTimer::singleShot(0, slave, [slave]() {
				if (!slave || slave->linkedElements().isEmpty()) return;
				Diagram *diagram = slave->diagram();
				Element *fresh = DeviceTypeLink::takeNextFreePart(slave);
				if (fresh && fresh != slave && diagram) {
					diagram->clearSelection();
					fresh->setSelected(true);
				}
			});
		}, Qt::SingleShotConnection);
	}

	//If linking a slave to a master with contact groups, show group selection dialog
	if (m_element->linkType() == Element::Slave
		&& m_element_to_link
		&& m_element_to_link->linkType() == Element::Master)
	{
		// Check if this is a PLC master
		if (m_element_to_link->elementData().m_master_type == ElementData::PLC)
		{
			// Show PLC IO selection dialog
			const auto &plc_data = m_element_to_link->elementData().plcMasterData();
			if (!plc_data.ios.isEmpty())
			{
				// Collect already-used IO indices from the master
				QSet<int> used_indices;
				for (Element *linked : m_element_to_link->linkedElements()) {
					int idx = m_element_to_link->groupIndexForElement(linked);
					if (idx >= 0) {
						used_indices.insert(idx);
					}
				}

				// Build selection dialog
				QStringList items;
				for (int i = 0; i < plc_data.ios.size(); ++i) {
					const auto &io = plc_data.ios.at(i);
					QString label = QString("[%1] %2 - %3")
						.arg(i + 1)
						.arg(io.address)
						.arg(io.functionText);
					if (used_indices.contains(i))
						label += tr(" (already used)");
					items << label;
				}

				bool ok = false;
				int selected = QInputDialog::getInt(
					this,
					tr("Select a PLC I/O"),
					tr("Available I/O:"),
					0, 0, plc_data.ios.size() - 1, 1, &ok);

				if (ok && selected >= 0) {
					m_pending_group_index = selected;
				} else {
					m_element_to_link = nullptr;
					return false;
				}
			}
		}
		else
		{
			// Normal contact group selection for non-PLC masters
			const auto &groups = m_element_to_link->elementData().m_slave_contact_groups;
			if (!groups.isEmpty())
			{
				// Collect already-used group indices from the master
				QSet<int> used_indices;
				for (Element *linked : m_element_to_link->linkedElements()) {
					int idx = m_element_to_link->groupIndexForElement(linked);
					if (idx >= 0) {
						used_indices.insert(idx);
					}
				}

				ContactGroupSelectionDialog dlg(groups, used_indices,
					m_element->elementData(), this);
				if (dlg.exec() == QDialog::Accepted && dlg.selectedIndex() >= 0) {
					m_pending_group_index = dlg.selectedIndex();
				} else {
					m_element_to_link = nullptr;
					return false;
				}
			}
		}
	}

	return true;
}

/**
	@brief LinkSingleElementWidget::setPendingRow
	Without live edit, show the row of the element which will be linked
	when the user presses the apply button on green
	@param row : the row, nullptr when the list has none for it
*/
void LinkSingleElementWidget::setPendingRow(QTreeWidgetItem *row)
{
	if (m_pending_qtwi)
		for (int i=0 ; i<6 ; i++)
			m_pending_qtwi->setBackground(i, QBrush(Qt::white, Qt::NoBrush));
	if (row)
		for (int i=0 ; i<6 ; i++)
			row->setBackground(i, QBrush(Qt::green, Qt::SolidPattern));
	m_pending_qtwi = row;
}

/**
	@brief LinkSingleElementWidget::setUpIdField
	The field where the ID of its device is typed to link a contact. It
	takes Enter for itself, which would else close the properties window.
*/
void LinkSingleElementWidget::setUpIdField()
{
	ui->m_id_message->hide();
	ui->m_id_field->installEventFilter(this);
	connect(ui->m_id_field, &QLineEdit::textEdited, this, [this]() { idEdited(); });
	connect(ui->m_id_field, &QLineEdit::editingFinished, this, [this]() { idEntered(); });
}

/**
	@brief LinkSingleElementWidget::updateIdField
	Show the ID of the device this contact is linked to, or will be; the
	field is for contacts only, PLC channels and drawings of another
	contact have none
*/
void LinkSingleElementWidget::updateIdField()
{
	const bool contact = m_element->linkType() == Element::Slave
			&& m_element->elementData().m_slave_type != ElementData::PLCSlave
			&& !m_element->isPairRepresentation();
	ui->m_id_label->setVisible(contact);
	ui->m_id_field->setVisible(contact);
	ui->m_id_message->hide();
	m_id_edited = false;
	if (!contact) return;
	Element *master = m_element_to_link;
	if (!master && !m_unlink && !m_element->isFree())
		master = m_element->linkedElements().value(0);
	if (master) ui->m_id_field->setText(DeviceById::idOf(master));
	else if (m_wait) ui->m_id_field->setText(m_waiting_id);
	else ui->m_id_field->setText(m_unlink ? QString() : DeviceById::waitingId(m_element));
	if (!master && !m_wait && !ui->m_id_field->text().isEmpty()) {
		ui->m_id_message->setText(tr("Waiting for the device with this ID."));
		ui->m_id_message->show();
	}
}

/**
	@brief LinkSingleElementWidget::idEdited
	The ID is being typed: what was chosen before is taken back. The IDs
	it suggests are read now, not each time a contact is selected.
*/
void LinkSingleElementWidget::idEdited()
{
	if (!m_id_edited) {
		QStringList ids;
		m_devices = DeviceById::devicesFor(m_element);
		for (const DeviceById::Device &device : std::as_const(m_devices))
			if (!ids.contains(device.id)) ids << device.id;
		delete ui->m_id_field->completer();
		auto *completer = new QCompleter(ids, ui->m_id_field);
		completer->setCaseSensitivity(Qt::CaseInsensitive);
		completer->setFilterMode(Qt::MatchContains);
			//An ID picked from the list is entered. Once the field has it
		connect(completer, qOverload<const QString &>(&QCompleter::activated),
				this, [this]() { idEntered(); }, Qt::QueuedConnection);
		ui->m_id_field->setCompleter(completer);
	}
	m_id_edited = true;
	m_wait = false;
	m_unlink = false;
	m_element_to_link = nullptr;
	m_pending_group_index = -1;
	setPendingRow(nullptr);
	ui->m_id_message->hide();
}

/**
	@brief LinkSingleElementWidget::idEntered
	Link the contact to the device whose ID was typed, at once with live
	edit, else with the properties window. Several devices with that ID:
	the user says which. An empty ID unlinks it.
*/
void LinkSingleElementWidget::idEntered()
{
	if (!m_id_edited || m_id_entering || !m_element || !m_element->diagram()) return;
	m_id_edited = false;
	m_id_entering = true;
	const auto say = [this](const QString &message) {
		ui->m_id_message->setText(message);
		ui->m_id_message->show();
		m_id_entering = false;
	};

	const QString typed = ui->m_id_field->text().trimmed();
	Element *linked = m_element->isFree() ? nullptr : m_element->linkedElements().value(0);
	const bool can_wait = DeviceById::canWait(m_element);
	if (typed.isEmpty()) {
		m_unlink = linked;
		if (!linked && !DeviceById::waitingId(m_element).isEmpty()) {
			waitFor(QString());
			m_id_entering = false;
		} else if (!linked) {
			m_id_entering = false;
		} else if (m_live_edit) {
			m_id_entering = false;
			apply();
			updateUi();
		} else {
			say(tr("Will be unlinked."));
		}
		return;
	}

	const QList<DeviceById::Device> found = DeviceById::find(m_devices, typed);
	if (found.isEmpty() && can_wait) {
			//The label a linked one has is from before: it waits for none
		if (linked || !(DeviceById::toKeep(m_element, typed) == DeviceById::keptId(m_element)))
			waitFor(typed);
		say(tr("No device has the ID %1 yet: this contact waits for it.").arg(typed));
		return;
	}
	if (found.isEmpty()) {
		say(tr("No device in this project has the ID %1.").arg(typed));
		return;
	}
	int chosen = 0;
	if (found.size() > 1) {
		QStringList rows;
		for (const DeviceById::Device &device : found)
				//: %1 is a device's ID, %2 the number of its sheet, %3 its place there
			rows << tr("%1 (sheet %2, %3)").arg(device.id).arg(device.folio).arg(device.position);
			//Two of one ID at one place of two folios still differ by folio;
			//two on one spot do not: numbered, so that each row is its own
		for (int i = 1 ; i < rows.size() ; ++i)
			if (rows.indexOf(rows.at(i)) < i) rows[i] += QStringLiteral(" [%1]").arg(i + 1);
		bool ok = false;
		const QString row = QInputDialog::getItem(this, tr("Link the contact"),
				tr("Several devices have the ID %1. Which one does this contact belong to?").arg(typed),
				rows, 0, false, &ok);
		if (!ok) {
			say(tr("Not linked: several devices have the ID %1.").arg(typed));
			return;
		}
		chosen = int(rows.indexOf(row));
	}

	Element *master = m_element->diagram()->project()->buildSymbol(found.at(chosen).uuid);
	if (!master) {
		say(tr("No device in this project has the ID %1.").arg(typed));
		return;
	}
	if (master == linked) {
		m_id_entering = false;
		updateIdField();
		return;
	}
	m_element_to_link = master;
	if (!acceptsFullMaster(master) || !prepareLink()) {
		m_element_to_link = nullptr;
		say(tr("Not linked to %1.").arg(found.at(chosen).id));
		return;
	}
	m_id_entering = false;
	if (m_live_edit) {
		apply();
		updateUi();
		return;
	}
	QTreeWidgetItem *row = m_qtwi_elmt_hash.key(master);
	if (!row) row = m_qtwi_uuid_hash.key(master->uuid());
	setPendingRow(row);
	updateIdField();
	say(tr("Will be linked to %1.").arg(found.at(chosen).id));
}

/**
	@brief LinkSingleElementWidget::waitFor
	Let the contact wait for the device of the ID @p id, for none when it
	is empty: at once with live edit, else with the properties window
*/
void LinkSingleElementWidget::waitFor(const QString &id)
{
	m_wait = true;
	m_waiting_id = id;
	if (!m_live_edit) return;
	apply();
	updateUi();
}

/**
	@brief LinkSingleElementWidget::waitingIdChanged
	The ID the contact waits for may be another one now, by undo for
	instance. An ID being typed or chosen here stays
*/
void LinkSingleElementWidget::waitingIdChanged()
{
	if (!m_element || !m_element->isFree() || !DeviceById::canWait(m_element)) return;
	if (m_id_edited || m_id_entering || m_wait || m_element_to_link || m_unlink) return;
	if (ui->m_id_field->text() != DeviceById::waitingId(m_element)) updateIdField();
}

/**
	@brief LinkSingleElementWidget::acceptsFullMaster
	@return whether to link to @p master: asked when it has its number of
	contacts already, which the list shows and a typed ID does not. The
	number is a hint, as in MasterPropertiesWidget::on_link_button_clicked();
	a device type is not (prepareLink()), and contact groups show theirs.
*/
bool LinkSingleElementWidget::acceptsFullMaster(Element *master)
{
	const auto *device = qobject_cast<MasterElement *>(master);
	if (!device || !device->isFull() || DeviceTypeLink::limits(master)
		|| !master->elementData().m_slave_contact_groups.isEmpty()) return true;
	return QMessageBox::warning(this, tr("Maximum number of contacts reached"),
			tr("%1 has all its contacts already (%2). Link this contact to it all the same?")
				.arg(DeviceById::idOf(master)).arg(device->linkedElements().size()),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) == QMessageBox::Yes;
}

/**
	@brief LinkSingleElementWidget::eventFilter
	Enter in the ID field looks the ID up, and goes no further: it would
	press the OK button of the properties window.
	Undo and redo with nothing typed to take back are those of the project:
	a line edit keeps these keys even then
*/
bool LinkSingleElementWidget::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == ui->m_id_field && event->type() == QEvent::KeyPress) {
		const int key = static_cast<QKeyEvent *>(event)->key();
			//Enter on the ID it waits for looks it up again: several devices
			//may have it by now
		if ((key == Qt::Key_Return || key == Qt::Key_Enter) && !m_id_edited
			&& !ui->m_id_field->text().isEmpty()
			&& ui->m_id_field->text() == DeviceById::waitingId(m_element))
			idEdited();
		if ((key == Qt::Key_Return || key == Qt::Key_Enter) && m_id_edited) {
			idEntered();
			return true;
		}
	}
	if (watched == ui->m_id_field && event->type() == QEvent::ShortcutOverride) {
		auto *key_event = static_cast<QKeyEvent *>(event);
		if ((key_event->matches(QKeySequence::Undo) && !ui->m_id_field->isUndoAvailable())
			|| (key_event->matches(QKeySequence::Redo) && !ui->m_id_field->isRedoAvailable())) {
			event->ignore();
			return true;
		}
	}
	return AbstractElementPropertiesEditorWidget::eventFilter(watched, event);
}

/**
	@brief LinkSingleElementWidget::hideButtons
	Hide the button displayed when element is already linked
*/
void LinkSingleElementWidget::hideButtons()
{
	ui->m_label->hide();
	ui->m_unlink_pb->hide();
	ui->m_show_linked_pb->hide();
	ui->m_show_this_pb->hide();
	ui->m_search_field->show();
	ui->m_hide_full_masters_cb->show();
}

/**
	@brief LinkSingleElementWidget::showButtons
	Show the button displayed when element is already linked
*/
void LinkSingleElementWidget::showButtons()
{
	ui->m_label->show();
	ui->m_unlink_pb->show();
	ui->m_show_linked_pb->show();
	ui->m_show_this_pb->show();
	ui->m_search_field->hide();
	ui->m_hide_full_masters_cb->hide();
}

void LinkSingleElementWidget::headerCustomContextMenuRequested(
		const QPoint &pos)
{
	m_context_menu->clear();
	m_context_menu->addAction(m_save_header_state);
	m_context_menu->popup(ui->m_tree_widget->header()->mapToGlobal(pos));
}

void LinkSingleElementWidget::on_m_unlink_pb_clicked()
{
	m_wait = false;
	m_unlink = true;
	
	if(m_live_edit)
	{
		apply();
		updateUi();
	}
	else
		buildTree();
}

/**
	@brief LinkSingleElementWidget::on_m_tree_widget_itemDoubleClicked
	Highlight the element represented by item
	@param item
	@param column
*/
void LinkSingleElementWidget::on_m_tree_widget_itemDoubleClicked(
		QTreeWidgetItem *item,
		int column)
{
	Q_UNUSED(column);
	
	if (m_showed_element)
	{
		disconnect(m_showed_element, &QObject::destroyed, this, &LinkSingleElementWidget::showedElementWasDeleted);
		m_showed_element->setHighlighted(false);
	}
	
	Element *elmt = elementOf(item);
	if (!elmt || !elmt->diagram()) {
		return;
	}
	elmt->diagram()->showMe();
	elmt->setHighlighted(true);
	m_showed_element = elmt;
	connect(m_showed_element, &QObject::destroyed, this, &LinkSingleElementWidget::showedElementWasDeleted);
	
}

void LinkSingleElementWidget::on_m_tree_widget_customContextMenuRequested(
		const QPoint &pos)
{
	//add the size of the header to display the topleft of the QMenu
	//at the position of the mouse.
	//See doc about QWidget::customContextMenuRequested
	//section related to QAbstractScrollArea
	QPoint point = pos;
	point.ry()+=ui->m_tree_widget->header()->height();
	point = ui->m_tree_widget->mapToGlobal(point);
	
	m_context_menu->clear();
	
	if (ui->m_tree_widget->currentItem())
	{
		m_qtwi_at_context_menu = ui->m_tree_widget->currentItem();
		m_context_menu->addAction(m_link_action);
		m_context_menu->addAction(m_show_qtwi);
	}
	
	m_context_menu->addAction(m_show_element);
	m_context_menu->popup(point);
}

void LinkSingleElementWidget::on_m_show_linked_pb_clicked()
{
	if (!m_element->isFree())
	{
		Element *elmt = m_element->linkedElements().first();
		elmt->diagram()->showMe();
		elmt->setHighlighted(true);
	}
}

void LinkSingleElementWidget::on_m_show_this_pb_clicked()
{
	m_show_element->trigger();
}

/**
	@brief LinkSingleElementWidget::on_m_search_field_textEdited
	Search all items which match with arg1 and shows it,
	other items is hidden.
	If arg1 is empty, show all items.
	@param arg1
*/
void LinkSingleElementWidget::on_m_search_field_textEdited(const QString &)
{
	updateItemsVisibility();
}

void LinkSingleElementWidget::hideFullMastersToggled(bool checked)
{
	QSettings settings;
	settings.setValue(QStringLiteral("link-element-widget/hideFullMasters"), checked);
	updateItemsVisibility();
}

void LinkSingleElementWidget::updateItemsVisibility()
{
	const QString text = ui->m_search_field->text();
	const bool hide_full = ui->m_hide_full_masters_cb->isChecked();

	for (auto it = m_qtwi_strl_hash.cbegin(); it != m_qtwi_strl_hash.cend(); ++it)
	{
		bool match = text.isEmpty();
		if (!match) {
			for (const QString &str : it.value()) {
				if (str.contains(text, Qt::CaseInsensitive)) {
					match = true;
					break;
				}
			}
		}
		it.key()->setHidden(!match
			|| (hide_full && m_full_masters.contains(it.key())));
	}
}

/**
	@brief LinkSingleElementWidget::elementOf
	@return the symbol of the row @p qtwi. A row of a folio not built yet
	(lazy folios) has none until now: its folio is built, and only it.
*/
Element *LinkSingleElementWidget::elementOf(QTreeWidgetItem *qtwi)
{
	Element *element = m_qtwi_elmt_hash.value(qtwi);
	if (!element && m_qtwi_uuid_hash.contains(qtwi)
			&& m_element->diagram() && m_element->diagram()->project()) {
		element = m_element->diagram()->project()->buildSymbol(m_qtwi_uuid_hash.value(qtwi));
		if (element) {
			m_qtwi_elmt_hash.insert(qtwi, element);
		}
	}
	return element;
}

/**
	@brief LinkSingleElementWidget::addUnbuiltRows
	Add a row for each symbol to link on a folio not built yet (lazy
	folios), read from the project database (#1842): filling the list
	builds no folio. The same filters as availableElements(): free folio
	reports, masters of the same kind (PLC or not). A full master is
	marked as a built one is.
*/
void LinkSingleElementWidget::addUnbuiltRows()
{
	if (!m_element->isFree() && !m_unlink) {
		return;
	}
	QETProject *project = m_element->diagram() ? m_element->diagram()->project() : nullptr;
	if (!project) {
		return;
	}
	const bool reports = m_filter & ElementData::AllReport;
	const QList<projectDataBase::FolioSymbol> symbols = project->unbuiltSymbols(m_filter, reports);
	if (symbols.isEmpty()) {
		return;
	}
	QList<QUuid> uuids;
	for (const auto &symbol : symbols)
		uuids << symbol.uuid;
	const QHash<QUuid, projectDataBase::LinkRow> rows = project->dataBase()->linkRows(uuids, reports);
	QHash<QUuid, Diagram *> folios;
	for (Diagram *folio : project->folios())
		folios.insert(folio->uuid(), folio);

	const bool element_is_plc = (m_element->elementData().m_type == ElementData::Slave &&
								 m_element->elementData().m_slave_type == ElementData::PLCSlave);
	const QString plc = ElementData::masterTypeToString(ElementData::PLC);
	QSettings settings;
	const bool folio_label = settings.value(QStringLiteral("genericpanel/folio"), false).toBool();
	for (const auto &symbol : symbols)
	{
		Diagram *diag = folios.value(symbol.folio);
		if (!diag || !rows.contains(symbol.uuid)) {
			continue;
		}
		const projectDataBase::LinkRow row = rows.value(symbol.uuid);
		QStringList str_list;
		if (reports) {
			str_list << row.wire_number << row.wire_function << row.wire_voltage
					 << row.wire_colour << row.wire_section;
		} else {
				//PLC slave to PLC master only, and the other way round
			if (element_is_plc != (row.sub_kind == plc)) {
				continue;
			}
			str_list << row.label << row.comment;
		}
		QStringList search_list;
		for (const QString &text : std::as_const(str_list))
			if (!text.isEmpty()) search_list << text;
		if (folio_label) {
			autonum::sequentialNumbers seq;
			str_list << autonum::AssignVariables::formulaToLabel(
							diag->border_and_titleblock.folio(), seq, diag, nullptr);
		} else {
			str_list << QString::number(diag->folioIndex() + 1);
		}
		str_list << row.position << diag->title();

		auto *qtwi = new QTreeWidgetItem(ui->m_tree_widget, str_list);
		m_qtwi_elmt_hash.insert(qtwi, nullptr);
		m_qtwi_uuid_hash.insert(qtwi, symbol.uuid);
		m_qtwi_strl_hash.insert(qtwi, search_list);
		if (!reports && unbuiltMasterIsFull(project, symbol)) {
			m_full_masters.insert(qtwi);
			if (ui->m_hide_full_masters_cb->isChecked())
				qtwi->setHidden(true);
		}
	}
}
