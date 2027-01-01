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
#include "terminalstripeditor.h"
#include "ui_terminalstripeditor.h"
#include <TerminalStrip/UndoCommand/addterminaltostripcommand.h>
#include <qetproject.h>
#include <TerminalStrip/terminalstrip.h>
#include <TerminalStrip/UndoCommand/changeterminalstripdata.h>
#include <undocommand/changeelementdatacommand.h>
#include "terminalstripmodel.h"
#include <diagram.h>
#include <TerminalStrip/UndoCommand/setstripbridgescommand.h>
#include <TerminalStrip/UndoCommand/sortterminalstripcommand.h>
#include <TerminalStrip/UndoCommand/groupterminalscommand.h>
#include <TerminalStrip/UndoCommand/jointerminalscommand.h>
#include <TerminalStrip/UndoCommand/changeterminallevel.h>
#include <TerminalStrip/UndoCommand/bridgeterminalscommand.h>
#include <TerminalStrip/UndoCommand/changeterminalstripcolor.h>
#include <TerminalStrip/physicalterminal.h>
#include <TerminalStrip/terminalstripbridge.h>
#include <TerminalStrip/terminalcolor.h>
#include <TerminalStrip/terminalcatalog.h>
#include <TerminalStrip/realterminal.h>
#include <TerminalStrip/GraphicsItem/terminalstripdrawer.h>
#include <qetinformation.h>
#include <cable/cable.h>
#include <materiallist/findpartdialog.h>
#include <materiallist/materiallist.h>
#include <ui/devicetypechooser.h>
#include <ui/placelabelpartdialog.h>
#include <utils/qetsettings.h>

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QRegularExpression>
#include <QPushButton>
#include <QSpinBox>
#include <QScrollArea>
#include <QMap>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>
#include <bridge/bridgemanager.h>
#include <bridge/bridgepart.h>
#include <QListWidget>
#include <QPainter>
#include <QSignalBlocker>

	//The terminals of @p strip in @p model_data, each once, in the order of
	//the strip: the one higher in the strip first, the one a join keeps
static QVector<QSharedPointer<RealTerminal>> inStripOrder(
		TerminalStrip *strip, const QVector<modelRealTerminalData> &model_data)
{
	QVector<QSharedPointer<RealTerminal>> selected_;
	for (const auto &mrtd : model_data)
	{
		const auto real_ = mrtd.real_terminal.toStrongRef();
		if (real_ && !selected_.contains(real_)) {
			selected_.append(real_);
		}
	}
	if (strip) {
		std::stable_sort(selected_.begin(), selected_.end(),
						 [strip](const QSharedPointer<RealTerminal> &a,
								const QSharedPointer<RealTerminal> &b)
		{
			const int pos_a = a->physicalTerminal()
					? strip->pos(a->physicalTerminal()) : -1;
			const int pos_b = b->physicalTerminal()
					? strip->pos(b->physicalTerminal()) : -1;
			return pos_a != pos_b ? pos_a < pos_b : a->level() < b->level();
		});
	}
	return selected_;
}

/**
 * @brief TerminalStripEditor::TerminalStripEditor
 * @param project : Project to manage the terminal strip
 * @param parent : paent widget
 */
TerminalStripEditor::TerminalStripEditor(QETProject *project, QWidget *parent) :
	QWidget{parent},
	ui{new Ui::TerminalStripEditor},
	m_project{project}
{
	ui->setupUi(this);

		//Join several symbols as one terminal block drawn on several
		//folios, and take them apart again (issue #2136): under the
		//group buttons, at the foot of their grid
	m_join_pb = new QPushButton(tr("Join as one terminal block"), this);
	m_join_pb->setToolTip(tr(
			"The other selected terminals become further drawings of the one "
			"highest in the strip: "
			"one terminal drawn on several folios. Each keeps its own "
			"clamping points (symbol property \"Clamping points\")."));
	m_unjoin_pb = new QPushButton(tr("Unjoin the terminal block"), this);
	m_unjoin_pb->setToolTip(tr(
			"The further drawings of the selected terminals become terminals "
			"of their own again."));
	m_join_labels_pb =
			new QPushButton(tr("Join terminals with the same label..."), this);
	m_join_labels_pb->setToolTip(tr(
			"Proposes to join, in this strip, the terminals that have the same "
			"label."));
	m_up_pb = new QPushButton(tr("Move up"), this);
	m_up_pb->setObjectName(QStringLiteral("stripMoveUp"));
	m_down_pb = new QPushButton(tr("Move down"), this);
	m_down_pb->setObjectName(QStringLiteral("stripMoveDown"));
	m_after_pb = new QPushButton(tr("Move after..."), this);
	m_after_pb->setObjectName(QStringLiteral("stripMoveAfter"));
	m_after_pb->setToolTip(tr(
			"Put the selected terminals together after another terminal of "
			"the strip."));
	for (auto *button_ : {m_up_pb, m_down_pb, m_after_pb}) {
		button_->setDisabled(true);
	}
	connect(m_up_pb, &QPushButton::clicked, this,
			[this]() {moveSelected(true);});
	connect(m_down_pb, &QPushButton::clicked, this,
			[this]() {moveSelected(false);});
	connect(m_after_pb, &QPushButton::clicked, this,
			&TerminalStripEditor::moveSelectedAfter);
	m_part_pb = new QPushButton(tr("Part number..."), this);
	m_part_pb->setObjectName(QStringLiteral("stripPart"));
	m_part_pb->setToolTip(tr(
			"Give the selected terminals one part of the parts lists. A "
			"terminal of several levels is one part: its first level takes "
			"it."));
	m_part_pb->setDisabled(true);
	connect(m_part_pb, &QPushButton::clicked, this,
			&TerminalStripEditor::choosePart);
	if (
			auto *grid_ =
			qobject_cast<QGridLayout *>(
			ui->m_ungroup_pb->parentWidget()->layout()))
	{
		const int row_ = grid_->rowCount();
		grid_->addWidget(m_join_pb, row_, 1, 1, 2);
		grid_->addWidget(m_unjoin_pb, row_ + 1, 1, 1, 2);
		grid_->addWidget(m_join_labels_pb, row_ + 2, 1, 1, 2);
		auto *moves_ = new QHBoxLayout();
		moves_->addWidget(m_up_pb, 1);
		moves_->addWidget(m_down_pb, 1);
		grid_->addLayout(moves_, row_ + 3, 1, 1, 2);
		grid_->addWidget(m_after_pb, row_ + 4, 1, 1, 2);
		grid_->addWidget(m_part_pb, row_ + 5, 1, 1, 2);
	}
	connect(m_join_labels_pb, &QPushButton::clicked, this,
			&TerminalStripEditor::joinSameLabels);
	m_join_pb->setDisabled(true);
	m_unjoin_pb->setDisabled(true);
	m_join_labels_pb->setDisabled(true);
	connect(m_join_pb, &QPushButton::clicked, this,
			&TerminalStripEditor::joinTerminals);
	connect(m_unjoin_pb, &QPushButton::clicked, this,
			&TerminalStripEditor::unjoinTerminals);
	ui->m_cable_sides_pb->setEnabled(false);

	auto delegate_ = new TerminalStripModelDelegate{this};
	ui->m_table_widget->setItemDelegate(delegate_);

		//What the strip is: a terminal strip, or one side of a connector
	ui->m_kind_cb->addItem(tr("Terminal strip"), static_cast<int>(TerminalStripData::Kind::Terminals));
	ui->m_kind_cb->addItem(tr("Plug"), static_cast<int>(TerminalStripData::Kind::Plug));
	ui->m_kind_cb->setItemData(1, tr("A plug: the male side of a connector"), Qt::ToolTipRole);
	ui->m_kind_cb->addItem(tr("Socket"), static_cast<int>(TerminalStripData::Kind::Socket));
	ui->m_kind_cb->setItemData(2, tr("A socket: the female side of a connector"), Qt::ToolTipRole);

		//The device type of a connector : its pins. Only a connector has one
	ui->m_device_type_choose_pb->setToolTip(tr("The device type says the pins of this connector: "
											   "the check of the device types reports a pin it does not have, "
											   "a pin drawn twice and the pins not drawn."));
	connect(ui->m_kind_cb, &QComboBox::currentIndexChanged, this, &TerminalStripEditor::updateDeviceTypeRow);
	connect(ui->m_device_type_choose_pb, &QPushButton::clicked, this, [this]()
	{
		if (!m_project) return;
		DeviceTypeChooser chooser(m_project, ui->m_name_le->text(), this, ui->m_device_type_le->text());
		if (chooser.exec() == QDialog::Accepted && !chooser.chosen().isEmpty()) {
			ui->m_device_type_le->setText(chooser.chosen());
			DeviceTypeChooser::remember(chooser.chosen());
		}
	});
	connect(ui->m_device_type_clear_pb, &QPushButton::clicked, this, [this]()
	{
		ui->m_device_type_le->clear();
	});
	updateDeviceTypeRow();

		//Manufacturer of the terminals proposed in the Width column
	ui->m_manufacturer_cb->addItem(tr("All manufacturers"), QString());
	for (const auto &name_ : TerminalCatalog::manufacturers()) {
		ui->m_manufacturer_cb->addItem(name_, name_);
	}
	connect(ui->m_manufacturer_cb, QOverload<int>::of(&QComboBox::currentIndexChanged),
			this, [this, delegate_]() {
		delegate_->setManufacturer(ui->m_manufacturer_cb->currentData().toString());
	});

		//Copy, paste and delete of the cells with the keyboard
	ui->m_table_widget->installEventFilter(this);

		//Filter bar above the table
	setUpFilterBar();

		//Setup the bridge color
	ui->m_bridge_color_cb->setColors(TerminalStripBridge::bridgeColor().toList());

		//What the button really does is more than its label says: it
		//brings the bridges of the drawing in with the sorting
	ui->m_auto_ordering_pb->setToolTip(tr(
		"Sort the terminals the way the drawing is laid out, or by label "
		"when the general settings ask for it."));
	ui->m_set_bridges_pb->setToolTip(tr(
		"Bring the bridges drawn on the folios into the terminal blocks: "
		"what happens to the bridges the blocks hold, and which blocks "
		"it reaches, is asked. What the drawing brought is read-only "
		"here: it is changed in the drawing or not at all."));

		//Call for update the state of child widgets
	selectionChanged();

		//Go the diagram of double clicked terminal
	connect(ui->m_table_widget, &QAbstractItemView::doubleClicked, this, [this](const QModelIndex &index)
	{
		if (m_model->columnTypeForIndex(index) == TerminalStripModel::XRef)
		{
			const auto mrtd = m_model->modelRealTerminalDataForIndex(index);
			if (mrtd.element_) {
				QetGraphicsItem::showItem(mrtd.element_);
			}
		}
	});

		//The cable cells are worked out from the cables of the project,
		//so the table follows them while the user wires the drawing
	watchCableChanges();
	followSettings();
	followUndoStack();
}

/**
 * @brief TerminalStripEditor::~TerminalStripEditor
 */
TerminalStripEditor::~TerminalStripEditor() {
	delete ui;
}

void TerminalStripEditor::setProject(QETProject *project)
{
    m_project = project;
	watchCableChanges();
    setCurrentStrip(nullptr);
	followSettings();
	followUndoStack();
}

/**
 * @brief TerminalStripEditor::followSettings
 * Show the buttons the settings ask for now: the window is kept from one
 * opening to the next
 */
void TerminalStripEditor::followSettings()
{
	for (auto *button_ : {m_up_pb, m_down_pb, m_after_pb}) {
		button_->setVisible(QetSettings::stripTerminalsMovedByHand());
	}
	m_part_pb->setVisible(QetSettings::stripTerminalsGivenPart());
}

/**
 * @brief TerminalStripEditor::followUndoStack
 * A part given to a terminal, here or on its folio, undone or done again,
 * changes the part number column
 */
void TerminalStripEditor::followUndoStack()
{
	disconnect(m_undo_connection);
	if (!m_project) {
		return;
	}
	m_undo_connection = connect(m_project->undoStack(), &QUndoStack::indexChanged,
								this, [this]() {
		if (m_model && m_current_strip) {
			m_model->reloadPartNumbers();
		}
	});
}

/**
 * @brief TerminalStripEditor::watchCableChanges
 * Follow the cables of the project: the cable cells are worked out from
 * them, so a cable renamed, given cores or taken away changes what the
 * cells say, and the window stays open while the user wires the drawing.
 * The project the editor followed before is let go first, since the
 * window may be shown on another project.
 */
void TerminalStripEditor::watchCableChanges()
{
	if (m_watched_project) {
			//Only the connections made here go to the project
		m_watched_project->disconnect(nullptr, this);
		for (Cable *cable : m_watched_project->cables()) {
			cable->disconnect(nullptr, this);
		}
	}
	m_watched_project = m_project;
	if (!m_project) {
		return;
	}

	connect(m_project, &QETProject::cableAdded, this, [this](Cable *cable) {
		watchCable(cable);
	});
	connect(m_project, &QETProject::cableRemoved, this, [this](Cable *cable) {
			//The project stopped feeding its labels already, so the
			//cells show what is left: the typed in value, or nothing
		if (cable) {
			cable->disconnect(nullptr, this);
		}
		reloadOnCableChange();
	});
	for (Cable *cable : m_project->cables()) {
		watchCable(cable);
	}
}

/**
 * @brief TerminalStripEditor::watchCable
 * Reload the table when @a cable changes. The project runs its own
 * connection first (made when the cable entered it), so the labels of
 * the conductors are worked out again before this reload reads them.
 * @param cable
 */
void TerminalStripEditor::watchCable(Cable *cable)
{
	if (!cable) {
		return;
	}
	cable->disconnect(nullptr, this);
	connect(cable, &Cable::changed, this, &TerminalStripEditor::reloadOnCableChange);
}

/**
 * @brief TerminalStripEditor::reloadOnCableChange
 * Take up a change of the cables: reload so the cable cells say what
 * they now must, never at the price of the user's own work -- cell
 * edits not applied yet, or a cell being typed in, are kept and catch
 * up with the next reload of any kind.
 */
void TerminalStripEditor::reloadOnCableChange()
{
	if (!m_current_strip || !m_model) {
		return;
	}
	if (!m_model->modifiedmodelRealTerminalData().isEmpty()) {
		return;
	}
		//A cell being typed in keeps its editor: the reload would close
		//it under the fingers of the user (the edit itself is picked up
		//by the next reload once it has been made)
	if (ui->m_table_widget->isAncestorOf(QApplication::focusWidget())) {
		return;
	}
	reload();
}

/**
 * @brief TerminalStripEditor::setCurrentStrip
 * Set the current terminal strip edited to \p strip_
 * @param strip_
 */
void TerminalStripEditor::setCurrentStrip(TerminalStrip *strip_)
{
	ui->m_cable_sides_pb->setEnabled(strip_ && m_project &&
									!m_project->isReadOnly());
	if (strip_ == m_current_strip) {
		return;
	}

	if (m_current_strip) {
		disconnect(m_current_strip, &TerminalStrip::orderChanged, this, &TerminalStripEditor::reload);
		disconnect(m_current_strip, &TerminalStrip::bridgeChanged, this, &TerminalStripEditor::reload);
		disconnect(m_data_connection);
        disconnect(m_current_strip, &QObject::destroyed, this, &TerminalStripEditor::clear);
	}

	ui->m_move_to_cb->clear();

    if (!strip_) {
        clear();
	}
    else {
		m_current_strip = strip_;
		showData(false);
		setManufacturerFilter(strip_->manufacturer());
		ui->m_move_to_cb->addItem(tr("Independent terminals"), QUuid());

		const auto project_{strip_->project()};
		if (project_)
		{
			const auto strip_vector = project_->terminalStrip();
			for (const auto &strip : strip_vector)
			{
				if (strip == strip_) {
					continue;
				}

				ui->m_move_to_cb->addItem(QString{strip->installation() + " " + strip->location() + " " + strip->name()},
										  strip->uuid());
			}
		}

		if (m_model) {
			m_model->setTerminalStrip(strip_);
		}
		else
		{
			m_model = new TerminalStripModel{strip_, this};
			ui->m_table_widget->setModel(m_model);
				//The Target column is worked out from the drawing: it takes
				//the width of its own text, never a cut off Installation
			ui->m_table_widget->horizontalHeader()->setSectionResizeMode(
				TerminalStripModel::CableTarget, QHeaderView::ResizeToContents);
				//That column holds one line by field: its rows must be tall
				//enough for as many lines as a cell shows, while a cell of
				//one line keeps the height the rows have always had
			auto v_header_ = ui->m_table_widget->verticalHeader();
			v_header_->setMinimumSectionSize(qMax(
				v_header_->defaultSectionSize(),
				ui->m_table_widget->rowHeight(0)));
			v_header_->setSectionResizeMode(QHeaderView::ResizeToContents);
			m_model->buildBridgePixmap(setUpBridgeCellWidth());
			connect(ui->m_table_widget->selectionModel(), &QItemSelectionModel::selectionChanged, this, &TerminalStripEditor::selectionChanged);
			connect(ui->m_table_widget->selectionModel(), &QItemSelectionModel::selectionChanged, this, &TerminalStripEditor::dropHiddenRowsFromSelection);
			fillFilterColumns();
		}

		spanMultiLevelTerminals();
		applyRowFilter();
		selectionChanged();	//Used to update child widgets

		connect(m_current_strip, &TerminalStrip::orderChanged, this, &TerminalStripEditor::reload);
		connect(m_current_strip, &TerminalStrip::bridgeChanged, this, &TerminalStripEditor::reload);
		m_data_connection = connect(m_current_strip, &TerminalStrip::dataChanged,
									this, [this]() {showData(true);});
        connect(m_current_strip, &QObject::destroyed, this, &TerminalStripEditor::clear);
	}
}

/**
 * @brief TerminalStripEditor::reload
 * Reload this editor and and reset all
 * unapplied change.
 */
void TerminalStripEditor::reload()
{
	if (m_current_strip) {
		showData(false);
	}
	if (m_model)
	{
		m_model->reload();
		spanMultiLevelTerminals();
		applyRowFilter();
			//The reset of the model drops the selection without a
			//selectionChanged signal: the buttons follow it all the same
		selectionChanged();
	}
}

/**
 * @brief TerminalStripEditor::showData
 * Show the data of the strip in the fields above the table
 * @param keep_typed : leave the fields the user changed since. The
 * others follow an undo, which would else look like something typed.
 */
void TerminalStripEditor::showData(bool keep_typed)
{
	const TerminalStripData before_ = m_shown_data;
	const TerminalStripData edited_ = editedData();
	m_shown_data = m_current_strip->data();
	const auto &now_ = m_shown_data;
	const auto follows_ = [keep_typed](const auto &edited, const auto &before,
									   const auto &now) {
		return !keep_typed || (edited == before && before != now);
	};
	if (follows_(edited_.m_installation, before_.m_installation, now_.m_installation)) {
		ui->m_installation_le->setText(now_.m_installation);
	}
	if (follows_(edited_.m_location, before_.m_location, now_.m_location)) {
		ui->m_location_le->setText(now_.m_location);
	}
	if (follows_(edited_.m_name, before_.m_name, now_.m_name)) {
		ui->m_name_le->setText(now_.m_name);
	}
	if (follows_(edited_.m_comment, before_.m_comment, now_.m_comment)) {
		ui->m_comment_le->setText(now_.m_comment);
	}
	if (follows_(edited_.m_description, before_.m_description, now_.m_description)) {
		ui->m_description_te->setPlainText(now_.m_description);
	}
	if (follows_(edited_.m_kind, before_.m_kind, now_.m_kind)) {
		setKindCombo(now_.m_kind);
	}
	if (follows_(ui->m_device_type_le->text(), before_.m_device_type, now_.m_device_type)) {
		ui->m_device_type_le->setText(now_.m_device_type);
	}
		//It also narrows the Width column: a reload leaves it as it is
	if (keep_typed && follows_(edited_.m_manufacturer, before_.m_manufacturer, now_.m_manufacturer)) {
		setManufacturerFilter(now_.m_manufacturer);
	}
}

/**
 * @brief TerminalStripEditor::editedData
 * @return the data of the strip as the fields above the table show them
 */
TerminalStripData TerminalStripEditor::editedData() const
{
		//Start from the current data : keep the uuid of the strip
	TerminalStripData data = m_current_strip->data();
	data.m_installation = ui->m_installation_le->text();
	data.m_location     = ui->m_location_le->text();
	data.m_name         = ui->m_name_le->text();
	data.m_comment      = ui->m_comment_le->text();
	data.m_description  = ui->m_description_te->toPlainText();
	data.m_kind         = static_cast<TerminalStripData::Kind>(ui->m_kind_cb->currentData().toInt());
	data.m_manufacturer = ui->m_manufacturer_cb->currentData().toString();
		//Only a connector has a device type
	data.m_device_type  = data.m_kind == TerminalStripData::Kind::Terminals
			? QString() : ui->m_device_type_le->text();
	return data;
}

/**
 * @brief TerminalStripEditor::hasPendingEdits
 * @return true if something typed in the table or above it is not applied
 * yet and would be lost by reload(). The manufacturer is not: reload()
 * leaves it alone.
 */
bool TerminalStripEditor::hasPendingEdits() const
{
	if (!m_current_strip) {
		return false;
	}
	if (m_model && !m_model->modifiedmodelRealTerminalData().isEmpty()) {
		return true;
	}
	const auto &now_ = m_shown_data;
	const auto edited_ = editedData();
	return edited_.m_installation != now_.m_installation
			|| edited_.m_location != now_.m_location
			|| edited_.m_name != now_.m_name
			|| edited_.m_comment != now_.m_comment
			|| edited_.m_description != now_.m_description
			|| edited_.m_kind != now_.m_kind
			|| (edited_.m_kind != TerminalStripData::Kind::Terminals
				&& edited_.m_device_type != now_.m_device_type);
}

/**
 * @brief TerminalStripEditor::apply
 * Apply current edited values.
 */
void TerminalStripEditor::apply()
{

	if (m_current_strip)
	{
		m_project->undoStack()->beginMacro(tr("Modify terminal strip properties"));

		const TerminalStripData data = editedData();
		if (data.m_device_type != m_current_strip->deviceType()) {
				//A type of the user's library becomes a type of the project
			auto *copy = new QUndoCommand(tr("Add a device type"));
			DeviceTypeChooser::copyToProject(m_project, data.m_device_type, copy);
			if (copy->childCount()) m_project->undoStack()->push(copy);
			else delete copy;
		}

			//The labels as the table shows them: those not edited there
			//may follow the new name of the strip
		QHash<RealTerminal *, QString> labels;
		for (const auto &real_t : m_current_strip->realTerminals()) {
			labels.insert(real_t.data(), real_t->label());
		}
		m_project->undoStack()->push(new ChangeTerminalStripData(m_current_strip, data, nullptr));

		if (m_model)
		{
			for (const auto &data_ : m_model->modifiedmodelRealTerminalData())
			{
				const auto real_t = data_.real_terminal.toStrongRef();
				auto element = data_.element_;
					//A spare terminal (on no folio) has its own data, not the data of an element
				if (!real_t || (!element && !data_.spare_)) {
					continue;
				}

				const auto old_data = element ? element->elementData() : real_t->spareData();
				auto current_data = old_data;
				current_data.setTerminalType(data_.type_);
				current_data.setTerminalFunction(data_.function_);
				current_data.setTerminalForm(data_.form_);
				current_data.setTerminalLED(data_.led_);
				const bool renamed = labels.value(real_t.data(), real_t->label()) != real_t->label();
				if (!renamed || data_.label_ != labels.value(real_t.data())) {
					QString typed = data_.label_;
						//The table still shows the old name of the strip
					const QString before = labels.value(real_t.data());
					const auto strip_of = [](const QString &label) {
						return label.left(label.indexOf(QLatin1Char(':')) + 1);
					};
					if (renamed && !strip_of(before).isEmpty()
						&& strip_of(typed) == strip_of(before)) {
						typed.replace(0, strip_of(before).size(), strip_of(real_t->label()));
					}
					current_data.m_informations.addValue(QStringLiteral("label"), typed);
				}
				//The cable data are only stored when they are used
				const auto set_info = [&current_data](const QString &key, const QString &value) {
					if (!value.isEmpty() || current_data.m_informations.contains(key)) {
						current_data.m_informations.addValue(key, value);
					}
				};
					//A cable worked out from the cables of the project is
					//never written in the element: it would stay there,
					//out of date, once the cable is renamed or removed
				if (!data_.cable_auto_) {
					set_info(RealTerminal::cableInfoKey(), data_.cable_);
					set_info(RealTerminal::cableWireInfoKey(), data_.cable_wire);
				}
					//The same for the target: a target worked out from the
					//project is never written in the element, only the one
					//typed in by hand is stored
				if (!data_.cable_target_auto_) {
					set_info(RealTerminal::cableTargetInfoKey(), data_.cable_target_);
				}
				set_info(RealTerminal::shieldCableInfoKey(), data_.shield_cable_uuid_.isNull()
						? QString() : data_.shield_cable_uuid_.toString());
				set_info(RealTerminal::shieldInfoKey(), data_.shield_ ? QStringLiteral("true") : QString());
				//The color and the section are stored with the dot as decimal separator, whatever the locale
				set_info(RealTerminal::colorInfoKey(), TerminalColor::toSpec(data_.color_, data_.stripe_color_));
				set_info(RealTerminal::sectionInfoKey(), data_.section_ > 0 ? QString::number(data_.section_, 'g', 6) : QString());
				set_info(RealTerminal::widthInfoKey(), data_.width_mm_ > 0 ? QString::number(data_.width_mm_, 'g', 6) : QString());
				//The terminal chosen in the catalog, its manufacturer and its reference
				//(only written when the user didn't type them)
				RealTerminal::applyCatalogEntry(current_data.m_informations,
												data_.width_mm_ > 0 ? data_.catalog_entry_ : QString());
				set_info(RealTerminal::separatorInfoKey(), data_.separator_ ? QStringLiteral("true") : QString());
				set_info(RealTerminal::endStopInfoKey(), data_.end_stop_ ? QStringLiteral("true") : QString());

				if (old_data != current_data)
				{
					if (element) {
						m_project->undoStack()->push(new ChangeElementDataCommand(element, current_data));
					} else {
						m_project->undoStack()->push(new ChangeSpareTerminalDataCommand(real_t, current_data));
					}
				}
				if (data_.level_ != real_t->stage())
					m_project->undoStack()->push(new ChangeTerminalLevel(m_current_strip, data_.real_terminal, data_.level_));
			}
		}

		m_project->undoStack()->endMacro();
	}

	reload();
}

void TerminalStripEditor::clear()
{
    ui->m_installation_le ->clear();
    ui->m_location_le     ->clear();
    ui->m_name_le         ->clear();
    ui->m_comment_le      ->clear();
    ui->m_description_te  ->clear();
    setKindCombo(TerminalStripData::Kind::Terminals);
    ui->m_device_type_le  ->clear();
    m_current_strip.clear();

    ui->m_table_widget->setModel(nullptr);
    if (m_model) {
        m_model->deleteLater();
        m_model = nullptr;
    }
    setManufacturerFilter(QString());
    applyRowFilter();	//Only clears the count of the filter bar
}

/**
 * @brief TerminalStripEditor::setKindCombo
 * Select \p kind in the kind combo box
 * @param kind
 */
void TerminalStripEditor::setKindCombo(TerminalStripData::Kind kind)
{
	const auto index_ = ui->m_kind_cb->findData(static_cast<int>(kind));
	ui->m_kind_cb->setCurrentIndex(index_ > 0 ? index_ : 0);
}

/**
 * @brief TerminalStripEditor::updateDeviceTypeRow
 * The device type is a connector's : hidden for a terminal strip
 */
void TerminalStripEditor::updateDeviceTypeRow()
{
	const bool connector = static_cast<TerminalStripData::Kind>(
				ui->m_kind_cb->currentData().toInt()) != TerminalStripData::Kind::Terminals;
	ui->m_device_type_label->setVisible(connector);
	ui->m_device_type_le->setVisible(connector);
	ui->m_device_type_choose_pb->setVisible(connector);
	ui->m_device_type_clear_pb->setVisible(connector);
}

/**
 * @brief TerminalStripEditor::setManufacturerFilter
 * Select @a manufacturer in the manufacturer combo box : only the terminals
 * of this manufacturer are proposed in the Width column.
 * Each terminal strip stores its own manufacturer (TerminalStripData),
 * an empty or unknown manufacturer proposes all the manufacturers.
 * @param manufacturer
 */
void TerminalStripEditor::setManufacturerFilter(const QString &manufacturer)
{
	const auto index_ = ui->m_manufacturer_cb->findData(manufacturer);
	ui->m_manufacturer_cb->setCurrentIndex(index_ > 0 ? index_ : 0);
}

/**
 * @brief TerminalStripEditor::spanMultiLevelTerminals
 * Span row of m_table_widget for multi-level terminal
 */
void TerminalStripEditor::spanMultiLevelTerminals()
{
	if (!m_current_strip) {
		return;
	}

	ui->m_table_widget->clearSpans();
	auto current_row = 0;
	for (auto i = 0 ; i < m_current_strip->physicalTerminalCount() ; ++i)
	{
		const auto level_count = m_current_strip->physicalTerminal(i)->realTerminalCount();
		if (level_count > 1) {
			ui->m_table_widget->setSpan(current_row, 0, level_count, 1);
		}
		current_row += level_count;
	}
}

/**
 * @brief TerminalStripEditor::selectionChanged
 * Update the editor according to the current selection
 */
void TerminalStripEditor::selectionChanged()
{
	if (!m_model) {
		ui->m_auto_ordering_pb  ->setDisabled(true);
		ui->m_group_terminals_pb->setDisabled(true);
		ui->m_ungroup_pb        ->setDisabled(true);
		m_join_pb               ->setDisabled(true);
		m_unjoin_pb             ->setDisabled(true);
		m_join_labels_pb        ->setDisabled(true);
		m_up_pb                 ->setDisabled(true);
		m_down_pb               ->setDisabled(true);
		m_after_pb              ->setDisabled(true);
		m_part_pb               ->setDisabled(true);
		ui->m_level_sb          ->setDisabled(true);
		ui->m_type_cb           ->setDisabled(true);
		ui->m_function_cb       ->setDisabled(true);
		ui->m_form_cb           ->setDisabled(true);
		ui->m_led_cb            ->setDisabled(true);
		ui->m_cable_le          ->setDisabled(true);
		ui->m_cable_apply_pb    ->setDisabled(true);

		ui->m_bridge_terminals_pb  ->setDisabled(true);
		ui->m_unbridge_terminals_pb->setDisabled(true);
		ui->m_edit_bridge_pb->setDisabled(true);
		ui->m_create_bridge_pb->setDisabled(true);
		ui->m_bridge_color_cb      ->setDisabled(true);
		ui->m_add_spare_pb         ->setDisabled(true);
		return;
	}

	ui->m_auto_ordering_pb->setEnabled(true);
	ui->m_add_spare_pb    ->setEnabled(true);

	const auto index_list = ui->m_table_widget->selectionModel()->selectedIndexes();

	if (index_list.isEmpty()) {
		ui->m_type_cb     ->setDisabled(true);
		ui->m_function_cb ->setDisabled(true);
		ui->m_form_cb     ->setDisabled(true);
		ui->m_led_cb      ->setDisabled(true);
		ui->m_cable_le      ->setDisabled(true);
		ui->m_cable_apply_pb->setDisabled(true);
	} else {
		ui->m_type_cb     ->setEnabled(true);
		ui->m_function_cb ->setEnabled(true);
		ui->m_form_cb     ->setEnabled(true);
		ui->m_led_cb      ->setEnabled(true);
		ui->m_cable_le      ->setEnabled(true);
		ui->m_cable_apply_pb->setEnabled(true);
	}

	const auto model_physical_terminal_vector = m_model->modelPhysicalTerminalDataForIndex(index_list);
	const auto model_real_terminal_vector = m_model->modelRealTerminalDataForIndex(index_list);
	ui->m_create_bridge_pb->setEnabled(m_current_strip && m_project && !m_project->isReadOnly()
			&& model_real_terminal_vector.size() == 1
			&& !model_real_terminal_vector.first().real_terminal.isNull());
	ui->m_edit_bridge_pb->setEnabled(m_current_strip && model_real_terminal_vector.size() == 1
		&& !m_current_strip->bridgesOf(model_real_terminal_vector.first().real_terminal.toStrongRef()).isEmpty());

		//Enable/disable group button
	ui->m_group_terminals_pb->setEnabled(model_physical_terminal_vector.size() > 1 ? true : false);

		//Enable/disable ungroup button
	auto it_= std::find_if(model_physical_terminal_vector.constBegin(), model_physical_terminal_vector.constEnd(), [](const modelPhysicalTerminalData &data)
	{
		if (data.real_data.size() >= 2) {
			return true;
		} else {
			return false;
		}
	});
	ui->m_ungroup_pb->setDisabled(it_ == model_physical_terminal_vector.constEnd());

		//Enable/disable join and unjoin: the selected terminal highest in
		//the strip is the one the others join
	{
		const auto selected_ =
				inStripOrder(m_current_strip, model_real_terminal_vector);
		bool has_joined_ = false;
		for (const auto &real_ : selected_) {
			has_joined_ = has_joined_ || !real_->joinedDrawings().isEmpty();
		}
		const bool editable_ = m_current_strip && m_project
				&& !m_project->isReadOnly();
		m_join_pb->setEnabled(editable_ && selected_.size() > 1
				&& m_current_strip->canJoinTerminals(selected_.first(),
						selected_.mid(1)));
		m_unjoin_pb->setEnabled(editable_ && has_joined_);
		m_join_labels_pb->setEnabled(editable_);
	}

	updateHandButtons();

		//Enable/disable level spinbox
	bool enable_ = false;
	for (const auto &physical : model_physical_terminal_vector)
	{
		if (physical.real_data.size() > 1) {
			enable_ = true;
			break;
		}
	}
	ui->m_level_sb->setEnabled(enable_);

		//Enable/disable bridge and unbridge
	bool enable_bridge = false;
	bool enable_unbridge = false;
	bool enable_bridge_color = false;

		//One column must be selected and the column must be a level column
	int level_ = TerminalStripModel::levelForColumn(isSingleColumnSelected());
	if (level_ >= 0 && m_current_strip)
	{
			//Select only terminals of corresponding level cell selection
		QVector<QSharedPointer<RealTerminal>> real_terminal_in_level_vector;
		for (const auto &mrtd : model_real_terminal_vector)
		{
			if (mrtd.level_ == level_) {
				real_terminal_in_level_vector.append(mrtd.real_terminal.toStrongRef());
				if (!enable_bridge_color && mrtd.bridged_) {
					enable_bridge_color = true;
				}
			}
		}
		enable_bridge = m_current_strip->isBridgeable(real_terminal_in_level_vector);
		enable_unbridge = m_current_strip->canUnBridge(real_terminal_in_level_vector);
	}
	ui->m_bridge_terminals_pb->setEnabled(enable_bridge);
	ui->m_unbridge_terminals_pb->setEnabled(enable_unbridge);
	ui->m_bridge_color_cb->setEnabled(enable_bridge_color);

		//Enable or not the 'move to' buttons
	bool enabled_move_to{!model_physical_terminal_vector.isEmpty()};
	for (const auto &model_physical : model_physical_terminal_vector)
	{
		for (const auto &model_real_data : model_physical.real_data)
		{
			if (model_real_data.bridged_) {
				enabled_move_to = false;
				break;
			}
		}
	}
	ui->m_move_to_label->setEnabled(enabled_move_to);
	ui->m_move_to_cb->setEnabled(enabled_move_to);
	ui->m_move_to_pb->setEnabled(enabled_move_to);
}

QSize TerminalStripEditor::setUpBridgeCellWidth()
{
	if (ui->m_table_widget->verticalHeader() &&
		m_model)
	{
		auto section_size = ui->m_table_widget->verticalHeader()->defaultSectionSize();
		auto h_header = ui->m_table_widget->horizontalHeader();

		for (int i = TerminalStripModel::Level0 ; i<(TerminalStripModel::Level3+1) ; ++i) {
			ui->m_table_widget->setColumnWidth(i, section_size);
			h_header->setSectionResizeMode(i, QHeaderView::Fixed);
		}

		return QSize(section_size, section_size);
	}

	return QSize(0,0);
}

/**
 * @brief TerminalStripEditor::setUpFilterBar
 * Put a filter bar above the table : the terminals whose text matches
 * (for example every terminal of the potential 24V) can be shown alone
 * and selected in one go, to apply a type, a function, a cable or a
 * bridge to all of them.
 */
void TerminalStripEditor::setUpFilterBar()
{
	auto table_ = ui->m_table_widget;
	auto container_ = new QWidget(ui->m_layout_tab);
	auto v_layout_ = new QVBoxLayout(container_);
	v_layout_->setContentsMargins(0, 0, 0, 0);

	auto bar_ = new QHBoxLayout;

	m_filter_column_cb = new QComboBox(container_);
	m_filter_column_cb->setToolTip(tr("Column searched by the filter"));

	m_filter_le = new QLineEdit(container_);
	m_filter_le->setClearButtonEnabled(true);
	m_filter_le->setPlaceholderText(tr("Filter, for example 24V or K1*"));
	m_filter_le->setToolTip(tr(
		"Text searched in the column, whatever the case and the spaces: "
		"\"24 v\" finds 24V. * stands for any text and ? for one character. "
		"Return selects the terminals found."));

	m_filter_hide_cb = new QCheckBox(tr("Hide the others"), container_);
	m_filter_hide_cb->setChecked(true);
	m_filter_hide_cb->setToolTip(tr(
		"Show only the terminals found. A terminal of several levels "
		"stays whole when one of its levels is found."));

	m_filter_target_cb = new QComboBox(container_);
	m_filter_target_cb->addItem(tr("Whole rows"), -1);
	for (int level_ = 0 ; level_ < 4 ; ++level_) {
		m_filter_target_cb->addItem(tr("Bridge, level %1").arg(level_),
									TerminalStripModel::Level0 + level_);
	}
	m_filter_target_cb->setToolTip(tr(
		"What is selected: whole rows for the type, the function, the LED, "
		"the cable or the move, or the cells of one level to bridge them."));

	auto select_pb_ = new QPushButton(tr("Select"), container_);
	select_pb_->setToolTip(tr("Select the terminals found"));

	m_filter_count_label = new QLabel(container_);

	bar_->addWidget(m_filter_column_cb);
	bar_->addWidget(m_filter_le, 1);
	bar_->addWidget(m_filter_hide_cb);
	bar_->addWidget(m_filter_target_cb);
	bar_->addWidget(select_pb_);
	bar_->addWidget(m_filter_count_label);

	const int index_ = ui->horizontalLayout_2->indexOf(table_);
	ui->horizontalLayout_2->removeWidget(table_);
	v_layout_->addLayout(bar_);
	v_layout_->addWidget(table_);
	ui->horizontalLayout_2->insertWidget(index_, container_);

	fillFilterColumns();

	connect(m_filter_le, &QLineEdit::textChanged, this, &TerminalStripEditor::applyRowFilter);
	connect(m_filter_le, &QLineEdit::returnPressed, this, &TerminalStripEditor::selectFilteredRows);
	connect(m_filter_hide_cb, &QCheckBox::toggled, this, &TerminalStripEditor::applyRowFilter);
	connect(m_filter_column_cb, QOverload<int>::of(&QComboBox::currentIndexChanged),
			this, &TerminalStripEditor::applyRowFilter);
	connect(select_pb_, &QPushButton::clicked, this, &TerminalStripEditor::selectFilteredRows);
}

/**
 * @brief TerminalStripEditor::fillFilterColumns
 * Fill the column combo box of the filter bar with the titles
 * of the columns of the model, so that they read as in the table.
 */
void TerminalStripEditor::fillFilterColumns()
{
	if (!m_filter_column_cb) {
		return;
	}

	const auto current_ = m_filter_column_cb->currentData();
	m_filter_column_cb->blockSignals(true);
	m_filter_column_cb->clear();
	m_filter_column_cb->addItem(tr("All columns"), -1);
	if (m_model)
	{
		const QVector<TerminalStripModel::Column> columns_ {
			TerminalStripModel::Label,
			TerminalStripModel::Conductor,
			TerminalStripModel::XRef,
			TerminalStripModel::Cable,
			TerminalStripModel::CableWire,
			TerminalStripModel::CableTarget,
			TerminalStripModel::Type,
			TerminalStripModel::Function,
			TerminalStripModel::Led,
			TerminalStripModel::Color,
			TerminalStripModel::Section,
			TerminalStripModel::Width,
			TerminalStripModel::PartNumber};
		for (const auto column_ : columns_)
		{
			if (column_ >= m_model->columnCount()) {
				continue;
			}
			const auto title_ = m_model->headerData(column_, Qt::Horizontal).toString();
			m_filter_column_cb->addItem(title_.isEmpty() ? QString::number(column_) : title_,
										static_cast<int>(column_));
		}
	}
	const auto index_ = m_filter_column_cb->findData(current_);
	m_filter_column_cb->setCurrentIndex(index_ > 0 ? index_ : 0);
	m_filter_column_cb->blockSignals(false);
}

/**
 * @brief TerminalStripEditor::filterExpression
 * @return the expression of the text of the filter bar, or an invalid
 * expression when the filter is empty. The spaces are left out, the
 * case is ignored, * stands for any text and ? for one character.
 */
QRegularExpression TerminalStripEditor::filterExpression() const
{
	QString text_ = m_filter_le ? m_filter_le->text() : QString();
	text_.remove(QRegularExpression(QStringLiteral("\\s")));
	if (text_.isEmpty()) {
		return QRegularExpression(QStringLiteral("("));	//invalid on purpose
	}

	QString pattern_;
	for (const auto &char_ : text_)
	{
		if (char_ == QLatin1Char('*')) {
			pattern_ += QStringLiteral(".*");
		} else if (char_ == QLatin1Char('?')) {
			pattern_ += QLatin1Char('.');
		} else {
			pattern_ += QRegularExpression::escape(QString(char_));
		}
	}
	return QRegularExpression(pattern_, QRegularExpression::CaseInsensitiveOption);
}

/**
 * @brief TerminalStripEditor::rowMatchesFilter
 * @param row
 * @param expression
 * @return true if the text of @a row, in the column chosen in the
 * filter bar (or in any column), matches @a expression
 */
bool TerminalStripEditor::rowMatchesFilter(int row, const QRegularExpression &expression) const
{
	if (!m_model) {
		return false;
	}

	QVector<int> columns_;
	const int chosen_ = m_filter_column_cb ? m_filter_column_cb->currentData().toInt() : -1;
	if (chosen_ >= 0) {
		columns_.append(chosen_);
	} else {
		for (int i = 1 ; i < m_filter_column_cb->count() ; ++i) {
			columns_.append(m_filter_column_cb->itemData(i).toInt());
		}
	}

	static const QRegularExpression spaces_(QStringLiteral("\\s"));
	for (const auto column_ : columns_)
	{
		auto text_ = m_model->data(m_model->index(row, column_), Qt::DisplayRole).toString();
		text_.remove(spaces_);
		if (!text_.isEmpty() && expression.match(text_).hasMatch()) {
			return true;
		}
	}
	return false;
}

/**
 * @brief TerminalStripEditor::applyRowFilter
 * Show only the terminals found by the filter bar when "Hide the others"
 * is checked, and tell how many were found. A physical terminal of
 * several levels is shown or hidden whole, so that its spanned
 * position cell is never cut.
 */
void TerminalStripEditor::applyRowFilter()
{
	if (!m_model || !m_current_strip)
	{
		if (m_filter_count_label) {
			m_filter_count_label->clear();
		}
		return;
	}

	const auto expression_ = filterExpression();
	const bool filtering_ = expression_.isValid();
	const bool hide_ = filtering_ && m_filter_hide_cb && m_filter_hide_cb->isChecked();

	int found_ = 0;
	int row_ = 0;
	for (int i = 0 ; i < m_current_strip->physicalTerminalCount() ; ++i)
	{
		const int level_count_ = qMax(1, m_current_strip->physicalTerminal(i)->realTerminalCount());
		bool physical_found_ = false;
		for (int level_ = 0 ; level_ < level_count_ ; ++level_)
		{
			if (filtering_ && rowMatchesFilter(row_ + level_, expression_)) {
				physical_found_ = true;
				++found_;
			}
		}
		for (int level_ = 0 ; level_ < level_count_ ; ++level_) {
			ui->m_table_widget->setRowHidden(row_ + level_, hide_ && !physical_found_);
		}
		row_ += level_count_;
	}
		//Rows the strip does not know, if any, are never hidden
	for ( ; row_ < m_model->rowCount() ; ++row_) {
		ui->m_table_widget->setRowHidden(row_, false);
	}

	if (m_filter_count_label) {
		m_filter_count_label->setText(filtering_ ? tr("%n found", "", found_) : QString());
	}

	dropHiddenRowsFromSelection();
	updateHandButtons();
}

/**
 * @brief TerminalStripEditor::selectFilteredRows
 * Select the terminals found by the filter bar: their whole rows, or
 * their cell of the bridge level chosen in the filter bar.
 */
void TerminalStripEditor::selectFilteredRows()
{
	if (!m_model || !ui->m_table_widget->selectionModel()) {
		return;
	}

	const auto expression_ = filterExpression();
	if (!expression_.isValid()) {
		return;
	}

	const int target_ = m_filter_target_cb ? m_filter_target_cb->currentData().toInt() : -1;
	const int first_column_ = target_ >= 0 ? target_ : 0;
	const int last_column_  = target_ >= 0 ? target_ : m_model->columnCount() - 1;

	QItemSelection selection_;
	int first_row_ = -1;
	for (int row_ = 0 ; row_ < m_model->rowCount() ; ++row_)
	{
		if (ui->m_table_widget->isRowHidden(row_) ||
			!rowMatchesFilter(row_, expression_)) {
			continue;
		}
		selection_.select(m_model->index(row_, first_column_),
						  m_model->index(row_, last_column_));
		if (first_row_ < 0) {
			first_row_ = row_;
		}
	}

	ui->m_table_widget->selectionModel()->select(selection_, QItemSelectionModel::ClearAndSelect);
	if (first_row_ >= 0) {
		ui->m_table_widget->scrollTo(m_model->index(first_row_, first_column_));
	}
	ui->m_table_widget->setFocus();
}

/**
 * @brief TerminalStripEditor::dropHiddenRowsFromSelection
 * A hidden row must never be changed by the buttons of the editor:
 * remove the hidden rows from the selection (Ctrl+A selects them too).
 */
void TerminalStripEditor::dropHiddenRowsFromSelection()
{
	if (m_dropping_hidden_rows || !m_model || !ui->m_table_widget->selectionModel()) {
		return;
	}

	QItemSelection hidden_;
	for (const auto &index_ : ui->m_table_widget->selectionModel()->selectedIndexes())
	{
		if (ui->m_table_widget->isRowHidden(index_.row())) {
			hidden_.select(index_, index_);
		}
	}
	if (hidden_.isEmpty()) {
		return;
	}

	m_dropping_hidden_rows = true;
	ui->m_table_widget->selectionModel()->select(hidden_, QItemSelectionModel::Deselect);
	m_dropping_hidden_rows = false;
}

/**
 * @brief TerminalStripEditor::selectedTerminals
 * @return the uuids of the terminals selected, whole ones with all their
 * levels, in the order of the strip
 */
QList<QUuid> TerminalStripEditor::selectedTerminals() const
{
	QList<QUuid> selected_;
	if (!m_model || !m_current_strip || !ui->m_table_widget->selectionModel()) {
		return selected_;
	}
	const auto data_ = m_model->modelPhysicalTerminalDataForIndex(
				ui->m_table_widget->selectionModel()->selectedIndexes());
	for (const auto &phy_ : m_current_strip->physicalTerminal()) {
		for (const auto &one_ : data_) {
			if (one_.uuid_ == phy_->uuid() && !selected_.contains(one_.uuid_)) {
				selected_ << one_.uuid_;
			}
		}
	}
	return selected_;
}

/**
 * @brief TerminalStripEditor::isShown
 * @return false if the filter bar hides the rows of @a terminal
 */
bool TerminalStripEditor::isShown(
		const QSharedPointer<PhysicalTerminal> &terminal) const
{
	int row_ = 0;
	for (const auto &phy_ : m_current_strip->physicalTerminal()) {
		if (phy_ == terminal) {
			break;
		}
		row_ += qMax(1, phy_->realTerminalCount());
	}
	return !ui->m_table_widget->isRowHidden(row_);
}

/**
 * @brief TerminalStripEditor::updateHandButtons
 * Enable the buttons that move the selected terminals when there is room
 * that way, and the one that gives them a part
 */
void TerminalStripEditor::updateHandButtons()
{
	const auto chosen_ = selectedTerminals();
	const bool editable_ = m_current_strip && m_project
			&& !m_project->isReadOnly() && !chosen_.isEmpty();
		//Only past the terminals in sight, and not when all are at the end
		//they move to already
	QList<bool> shown_;
	if (editable_ && QetSettings::stripTerminalsMovedByHand()) {
		for (const auto &phy_ : m_current_strip->physicalTerminal()) {
			if (isShown(phy_)) {
				shown_ << chosen_.contains(phy_->uuid());
			}
		}
	}
	const auto count_ = chosen_.size();
	m_up_pb->setEnabled(shown_.size() > count_
						&& shown_.mid(0, count_).contains(false));
	m_down_pb->setEnabled(shown_.size() > count_
						  && shown_.mid(shown_.size() - count_).contains(false));
	m_after_pb->setEnabled(editable_
			&& count_ < m_current_strip->physicalTerminalCount());
	m_part_pb->setEnabled(editable_);
}

/**
 * @brief TerminalStripEditor::orderTerminals
 * Put the terminals of the strip in the order @a order makes of theirs,
 * and select @a moved again. What was typed and not applied yet is
 * applied first, in the same undo step: the table is read again when the
 * order changes, which would drop it.
 */
void TerminalStripEditor::orderTerminals(
		const std::function<void (QVector<QSharedPointer<PhysicalTerminal>> &)> &order,
		const QList<QUuid> &moved)
{
	auto *stack_ = m_project->undoStack();
	const bool edited_ = hasPendingEdits();
	if (edited_) {
		stack_->beginMacro(tr("Move terminals in %1").arg(m_current_strip->name()));
		apply();
	}
	auto order_ = m_current_strip->physicalTerminal();
	order(order_);
	if (order_ != m_current_strip->physicalTerminal()) {
		stack_->push(new SortTerminalStripCommand(m_current_strip, order_));
	}
	if (edited_) {
		stack_->endMacro();
	}
	selectTerminals(moved);
}

/**
 * @brief TerminalStripEditor::selectTerminals
 * Select the rows of the terminals @a uuids of the strip
 */
void TerminalStripEditor::selectTerminals(const QList<QUuid> &uuids)
{
	QItemSelection selection_;
	int first_row_ = -1, row_ = 0;
	for (const auto &phy_ : m_current_strip->physicalTerminal())
	{
		const int levels_ = phy_->realTerminalCount();
		if (uuids.contains(phy_->uuid())) {
			selection_.select(m_model->index(row_, 0),
							  m_model->index(row_ + levels_ - 1,
											 m_model->columnCount() - 1));
			if (first_row_ < 0) {
				first_row_ = row_;
			}
		}
		row_ += levels_;
	}
	ui->m_table_widget->selectionModel()->select(
				selection_, QItemSelectionModel::ClearAndSelect);
	if (first_row_ >= 0) {
		ui->m_table_widget->scrollTo(
					m_model->index(first_row_, TerminalStripModel::Label));
	}
}

/**
 * @brief TerminalStripEditor::moveSelected
 * Move the selected terminals one place up or down in the strip. Those
 * already at that end stay there and the others close up to them.
 */
void TerminalStripEditor::moveSelected(bool up)
{
	if (!m_current_strip || !m_project || m_project->isReadOnly()) {
		return;
	}
	const auto moved_ = selectedTerminals();
		//Past the next terminal in sight, and those hidden before it
	QSet<QUuid> hidden_;
	for (const auto &phy_ : m_current_strip->physicalTerminal()) {
		if (!isShown(phy_)) {
			hidden_ << phy_->uuid();
		}
	}
	orderTerminals([&](QVector<QSharedPointer<PhysicalTerminal>> &order_) {
		const int step_ = up ? -1 : 1;
		const auto inside_ = [&](int pos) {return pos >= 0 && pos < order_.size();};
		for (int i = up ? 0 : int(order_.size()) - 1 ; inside_(i) ; i -= step_)
		{
			if (!moved_.contains(order_.at(i)->uuid())) {
				continue;
			}
			int to_ = i + step_;
			while (inside_(to_) && hidden_.contains(order_.at(to_)->uuid())) {
				to_ += step_;
			}
			if (inside_(to_) && !moved_.contains(order_.at(to_)->uuid())) {
				order_.move(i, to_);
			}
		}
	}, moved_);
}

/**
 * @brief TerminalStripEditor::moveSelectedAfter
 * Ask for a terminal and put the selected ones after it, together
 */
void TerminalStripEditor::moveSelectedAfter()
{
	if (!m_current_strip || !m_project || m_project->isReadOnly()) {
		return;
	}
	const auto moved_ = selectedTerminals();
	QVector<QSharedPointer<PhysicalTerminal>> others_;
	for (const auto &phy_ : m_current_strip->physicalTerminal()) {
		if (!moved_.contains(phy_->uuid())) {
			others_ << phy_;
		}
	}
	if (moved_.isEmpty() || others_.isEmpty()) {
		return;
	}
		//The labels as the table shows them, applied or not
	QHash<RealTerminal *, QString> typed_;
	for (const auto &data_ : m_model->modifiedmodelRealTerminalData()) {
		if (const auto real_ = data_.real_terminal.toStrongRef()) {
			typed_.insert(real_.data(), data_.label_);
		}
	}

	QDialog dialog(this);
	dialog.setWindowTitle(tr("Move terminals"));
	auto *layout_ = new QFormLayout(&dialog);
	auto *after_cb = new QComboBox(&dialog);
	after_cb->setObjectName(QStringLiteral("stripMoveTarget"));
	after_cb->addItem(tr("(start of the strip)"));
	for (const auto &phy_ : std::as_const(others_))
	{
		QStringList labels_;
		for (const auto &real_ : phy_->realTerminals()) {
			labels_ << typed_.value(real_.data(), real_->label());
		}
		labels_.removeAll(QString());
		after_cb->addItem(tr("%1 (position %2)", "label and place of a terminal")
						  .arg(labels_.join(QStringLiteral(", ")))
						  .arg(m_current_strip->pos(phy_)));
	}
	layout_->addRow(tr("After the terminal:"), after_cb);
	auto *buttons_ = new QDialogButtonBox(
				QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	connect(buttons_, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(buttons_, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout_->addRow(buttons_);
	if (dialog.exec() != QDialog::Accepted) {
		return;
	}

	const QUuid after_ = after_cb->currentIndex() > 0
			? others_.at(after_cb->currentIndex() - 1)->uuid() : QUuid();
	orderTerminals([&](QVector<QSharedPointer<PhysicalTerminal>> &order_) {
		QVector<QSharedPointer<PhysicalTerminal>> taken_, rest_;
		int at_ = 0;
		for (const auto &phy_ : std::as_const(order_)) {
			(moved_.contains(phy_->uuid()) ? taken_ : rest_) << phy_;
			if (phy_->uuid() == after_) {
				at_ = int(rest_.size());
			}
		}
		for (const auto &phy_ : std::as_const(taken_)) {
			rest_.insert(at_++, phy_);
		}
		order_ = rest_;
	}, moved_);
}

/**
 * @brief TerminalStripEditor::choosePart
 * Ask for a part of the parts lists and give it to the selected terminals
 */
void TerminalStripEditor::choosePart()
{
	if (!m_current_strip || !m_project || m_project->isReadOnly()) {
		return;
	}
		//One part for a terminal, whatever its number of levels: a parts
		//list would count one per level
	const auto selected_ = selectedTerminals();
	QVector<QSharedPointer<RealTerminal>> terminals_;
	for (const auto &uuid_ : selected_) {
		const auto levels_ =
				m_current_strip->physicalTerminal(uuid_)->realTerminals();
		if (!levels_.isEmpty()) {
			terminals_ << levels_.first();
		}
	}
	if (terminals_.isEmpty()) {
		return;
	}

	QString path_ = MaterialList::configuredPath();
	if (path_.isEmpty()) {
		path_ = MaterialList::defaultPath();
	}
	MaterialListData data_;
	MaterialList::loadAll(path_, &data_);
	Element *symbol_ = nullptr;
	for (const auto &real_ : std::as_const(terminals_)) {
		if (!symbol_) {
			symbol_ = real_->element();
		}
	}
	FindPartDialog dialog(data_, symbol_, terminals_.first()->label(),
						  PlaceLabelPartDialog::usedParts(symbol_), this);
	if (dialog.exec() == QDialog::Accepted) {
		givePart(terminals_, dialog.selectedRecord());
	}
}

/**
 * @brief TerminalStripEditor::givePart
 * Give @a part to each of @a terminals, in one undo step: the values the
 * articles tab writes and the device type. A spare terminal, on no folio,
 * takes the values.
 */
void TerminalStripEditor::givePart(
		const QVector<QSharedPointer<RealTerminal>> &terminals,
		const MaterialRecord &part)
{
	if (part.values.isEmpty()) {
		return;
	}
	const auto selected_ = selectedTerminals();
	auto *stack_ = m_project->undoStack();
	bool open_ = false;
	const auto start_ = [&]() {
		if (!open_) {
			stack_->beginMacro(tr("Give a part number to terminals of %1")
							   .arg(m_current_strip->name()));
			open_ = true;
		}
	};
	const auto push_ = [&](QUndoCommand *command) {
		start_();
		stack_->push(command);
	};
		//Typed and not applied yet: reload() would drop it
	if (hasPendingEdits()) {
		start_();
		apply();
	}
	for (const auto &real_ : terminals)
	{
			//A part another level had is not ordered as well
		const auto physical_ = real_->physicalTerminal();
		const auto levels_ = physical_ ? physical_->realTerminals()
									   : QVector<QSharedPointer<RealTerminal>>();
		for (const auto &level_ : levels_)
		{
			if (level_ == real_) {
				continue;
			}
			const auto old_ = level_->terminalData();
			const auto filled_ = [&old_](const QString &key) {
				return !old_.m_informations.value(key).toString().trimmed().isEmpty();
			};
			if (!filled_(QETInformation::ELMT_MANUFACTURER_REF)
				&& !filled_(QETInformation::ELMT_DESIGNATION)
				&& !filled_(RealTerminal::catalogEntryInfoKey())) {
				continue;
			}
			auto data_ = old_;
				//Nor does the terminal chosen in the Width column, or the
				//device type of the part, bring it back
			data_.m_informations.remove(RealTerminal::catalogEntryInfoKey());
			data_.m_informations.remove(QETInformation::ELMT_DEVICE_TYPE);
			for (const auto &column_ : MaterialList::columnsForBlock(0)) {
				if (MaterialList::isArticleBound(column_)) {
					data_.m_informations.remove(
								MaterialList::elementInfoKey(column_, 0));
				}
			}
			if (Element *element_ = level_->element()) {
				push_(new ChangeElementDataCommand(element_, data_));
			} else if (level_->isSpare()) {
				push_(new ChangeSpareTerminalDataCommand(level_, data_));
			}
		}
			//The terminal chosen in the Width column would write its
			//reference again where the part has none
		const QString catalog_ = RealTerminal::catalogEntryInfoKey();
		if (Element *element_ = real_->element()) {
			auto data_ = element_->elementData();
			if (data_.m_informations.contains(catalog_)) {
				data_.m_informations.remove(catalog_);
				push_(new ChangeElementDataCommand(element_, data_));
			}
			if (auto *undo_ = PlaceLabelPartDialog::apply(
						element_, QString(), part)) {
				push_(undo_);
			}
		} else if (real_->isSpare()) {
			const auto old_ = real_->spareData();
			auto data_ = old_;
			data_.m_informations.remove(catalog_);
			const auto values_ = MaterialList::elementInfoFor(part, 0);
			for (auto it = values_.cbegin() ; it != values_.cend() ; ++it) {
				data_.m_informations.addValue(it.key(), it.value());
			}
			if (data_ != old_) {
				push_(new ChangeSpareTerminalDataCommand(real_, data_));
			}
		}
	}
	if (open_) {
		stack_->endMacro();
	}
	reload();
	selectTerminals(selected_);
}

/**
 * @brief TerminalStripEditor::isSingleColumnSelected
 * If all current QModelIndex are in the same column
 * return the column type
 * @sa TerminalStripModel::Column
 * @return the column or TerminalStripModel::Invalid if several column are selected
 */
TerminalStripModel::Column TerminalStripEditor::isSingleColumnSelected() const
{
	if (m_current_strip &&
		ui->m_table_widget->selectionModel())
	{
		const auto index_list = ui->m_table_widget->selectionModel()->selectedIndexes();
		if (index_list.isEmpty()) {
			return TerminalStripModel::Invalid;
		}

		auto column_ = index_list.first().column();
		for (const auto &index : index_list) {
			if (index.column() != column_) {
				return TerminalStripModel::Invalid;
			}
		}

		return TerminalStripModel::columnTypeForIndex(index_list.first());
	}

	return TerminalStripModel::Invalid;
}

/**
 * @brief TerminalStripEditor::singleColumnData
 * @return a QPair with for first value the column and for second value the data
 * of selected cell of the table widget, only if the selected cells are
 * in the same column. If selected cells are not in the same column the first value
 * of the QPair is TerminalStripModel::Invalid.
 */
QPair<TerminalStripModel::Column, QVector<modelRealTerminalData> > TerminalStripEditor::singleColumnData() const
{
	if (m_current_strip)
	{
		auto level_ = isSingleColumnSelected();
		if (level_ != TerminalStripModel::Invalid)
		{
			const auto index_list = ui->m_table_widget->selectionModel()->selectedIndexes();
			const auto mrtd_vector = m_model->modelRealTerminalDataForIndex(index_list);
			return qMakePair(level_, mrtd_vector);
		}
	}

	return qMakePair(TerminalStripModel::Invalid, QVector<modelRealTerminalData>());
}

/**
 * @brief TerminalStripEditor::on_m_auto_pos_pb_clicked
 */
		//The sorting orders the terminals of its block; the bridges of
		//the drawing are brought in by the button of their own
void TerminalStripEditor::on_m_auto_ordering_pb_clicked()
{
	if (m_project && m_current_strip) {
		m_project->undoStack()->push(new SortTerminalStripCommand(m_current_strip));
	}
}

/**
 * @brief TerminalStripEditor::on_m_set_bridges_pb_clicked
 * Bring the bridges drawn on the folios into the terminal blocks. What
 * happens to the bridges the blocks hold, and which blocks it reaches,
 * is asked first.
 */
void TerminalStripEditor::on_m_set_bridges_pb_clicked()
{
	if (!m_project || !m_current_strip) {
		return;
	}

		//First what happens to the bridges the block holds: they may be
		//deleted once and rebuilt from the drawing, the ones set here by
		//hand among them
	bool delete_ = false;
	if (m_current_strip->hasBridges()) {
		delete_ = QMessageBox::question(
					  this,
					  tr("Delete the existing bridges?"),
					  tr("The bridges drawn on the folios are brought into the terminal blocks.\n\n"
						 "Delete the bridges the blocks hold now and rebuild them from the drawing? "
						 "The bridges set here by hand are deleted with them."),
					  QMessageBox::Yes | QMessageBox::No,
					  QMessageBox::No) == QMessageBox::Yes;
	}

		//Then which blocks the drawing's bridges are set in
	QMessageBox box(QMessageBox::Question,
					tr("Set the bridges"),
					tr("Set the bridges drawn on the folios in every terminal block of the "
					   "project, or only in this one?"),
					QMessageBox::Cancel, this);
	auto *only_ = box.addButton(tr("Only this terminal block"), QMessageBox::AcceptRole);
	auto *all_ = box.addButton(tr("Every terminal block"), QMessageBox::YesRole);
	box.setDefaultButton(only_);
	box.exec();
	SetStripBridgesCommand::Scope scope_;
	if (box.clickedButton() == all_) {
		scope_ = SetStripBridgesCommand::EveryBlock;
	} else if (box.clickedButton() == only_) {
		scope_ = SetStripBridgesCommand::OneBlock;
	} else {
		return;
	}

	m_project->undoStack()->push(new SetStripBridgesCommand(m_current_strip, scope_, delete_));
}

/**
 * @brief TerminalStripEditor::on_m_group_terminals_pb_clicked
 */
void TerminalStripEditor::on_m_group_terminals_pb_clicked()
{
	if (m_model && m_current_strip && m_project)
	{
		auto mrtd_vector = m_model->modelRealTerminalDataForIndex(ui->m_table_widget->selectionModel()->selectedIndexes());
		if (mrtd_vector.size() >= 2)
		{
				//At this step get the first physical terminal as receiver
			auto receiver_ = mrtd_vector.first().real_terminal.toStrongRef()->physicalTerminal();

			QVector<QSharedPointer<RealTerminal>> vector_;
			int count_ = 0;
			for (const auto & mrtd : mrtd_vector)
			{
				const auto real_t = mrtd.real_terminal.toStrongRef();
				vector_.append(real_t);

					//Get the better physical terminal as receiver
					//(physical terminal with the max of real terminal)
				const auto current_physical = real_t->physicalTerminal();
				int real_t_count = current_physical->realTerminalCount();
				if (real_t_count > 1 && real_t_count > count_) {
					count_ = real_t_count;
					receiver_ = real_t->physicalTerminal();
				}

			}

				//Now we remove from vector_ all real terminal of receiver
			for (const auto &real_t : receiver_->realTerminals()) {
				vector_.removeOne(real_t);
			}

			m_project->undoStack()->push(new GroupTerminalsCommand(m_current_strip,
																   receiver_,
																   vector_));
		}
	}
}

/**
 * @brief TerminalStripEditor::on_m_ungroup_pb_clicked
 */
void TerminalStripEditor::on_m_ungroup_pb_clicked()
{
	if (m_model && m_current_strip)
	{
		const auto mrtd_vector = m_model->modelRealTerminalDataForIndex(ui->m_table_widget->selectionModel()->selectedIndexes());

		QVector<QSharedPointer<RealTerminal>> vector_;
		for (const auto &mrtd : mrtd_vector) {
			vector_.append(mrtd.real_terminal.toStrongRef());
		}
		m_project->undoStack()->push(new UnGroupTerminalsCommand(m_current_strip,vector_));
	}
}

/**
 * @brief TerminalStripEditor::joinTerminals
 * Join the selected terminals to the one highest in the strip (issue #2136)
 */
void TerminalStripEditor::joinTerminals()
{
	if (!m_model || !m_current_strip || !m_project) {
		return;
	}
	const auto selected_ = inStripOrder(m_current_strip,
			m_model->modelRealTerminalDataForIndex(
					ui->m_table_widget->selectionModel()->selectedIndexes()));
	if (selected_.size() > 1
		&& m_current_strip->canJoinTerminals(selected_.first(),
				selected_.mid(1))) {
			//Joined terminals being one circuit, their wires may carry
			//different numbers: asked about, and given in the same step
		QList<Element *> symbols_;
		for (const auto &real_ : selected_) {
			if (real_->element()) symbols_ << real_->element();
		}
		BridgeManager::JoinedNumber number_;
		if (!BridgeManager::chooseJoinedNumber(m_project, symbols_, &number_,
				this, BridgeManager::Joint::OneTerminal)) {
			return;
		}
		auto *command_ = new QUndoCommand(tr("Join as one terminal block"));
		new JoinTerminalsCommand(m_current_strip, selected_.first(),
								 selected_.mid(1), command_);
		BridgeManager::giveJoinedNumber(number_, command_);
		m_project->undoStack()->push(command_);
	}
}

/**
 * @brief TerminalStripEditor::joinSameLabels
 * Propose the joins of the terminals of this strip that share a label,
 * and make them once the user agrees: one undo step
 */
void TerminalStripEditor::joinSameLabels()
{
	if (!m_current_strip || !m_project || m_project->isReadOnly()) {
		return;
	}
	const auto joins_ = m_current_strip->sameLabelJoins();
	if (joins_.isEmpty()) {
		QMessageBox::information(this, tr("Join terminals with the same label"),
								 tr(
										"No two terminals of this strip that "
										"can be joined have the same label."));
		return;
	}
	QStringList lines_;
	for (const auto &join_ : joins_) {
		lines_
				<< tr("%1: %n further drawing(s)", "",
				static_cast<int>(join_.second.size()))
				  .arg(join_.first->label());
	}
	if (QMessageBox::question(this, tr("Join terminals with the same label"),
							  tr(
									"Join these terminals as one terminal "
									"block each?") + QStringLiteral("\n\n")
							  + lines_.join(QLatin1Char('\n')))
		!= QMessageBox::Yes) {
		return;
	}
		//Each join is done before the next is asked about: two of them may
		//meet on one circuit, whose number the first question settled.
		//A question cancelled leaves that terminal out, the others join
	auto *command_ = new QUndoCommand(tr("Join terminals with the same label"));
	for (const auto &join_ : joins_)
	{
		QList<Element *> symbols_ {join_.first->element()};
		for (const auto &drawing_ : join_.second) {
			symbols_ << drawing_->element();
		}
		BridgeManager::JoinedNumber number_;
		if (!BridgeManager::chooseJoinedNumber(m_project, symbols_, &number_,
				this, BridgeManager::Joint::OneTerminal)) {
			continue;
		}
		auto *step_ = new QUndoCommand(command_);
		new JoinTerminalsCommand(m_current_strip, join_.first, join_.second,
								 step_);
		BridgeManager::giveJoinedNumber(number_, step_);
		step_->redo();
	}
	if (!command_->childCount()) {
		delete command_;
		return;
	}
		//Pushing does it all again
	command_->undo();
	m_project->undoStack()->push(command_);
}

/**
 * @brief TerminalStripEditor::unjoinTerminals
 * Take the further drawings of the selected terminals out of their block
 */
void TerminalStripEditor::unjoinTerminals()
{
	if (!m_model || !m_current_strip || !m_project) {
		return;
	}
	QVector<QSharedPointer<RealTerminal>> drawings_;
	for (const auto &mrtd
			: m_model->modelRealTerminalDataForIndex(
			ui->m_table_widget->selectionModel()->selectedIndexes()))
	{
		if (const auto real_ = mrtd.real_terminal.toStrongRef()) {
			for (const auto &drawing_ : real_->joinedDrawings()) {
				if (!drawings_.contains(drawing_)) {
					drawings_.append(drawing_);
				}
			}
		}
	}
	if (!drawings_.isEmpty()) {
		m_project->undoStack()->push(
				new JoinTerminalsCommand(m_current_strip, drawings_));
	}
}

/**
 * @brief TerminalStripEditor::on_m_level_sb_valueChanged
 * @param arg1
 */
void TerminalStripEditor::on_m_level_sb_valueChanged(int arg1)
{
	if (m_model)
	{
		const auto index_list = ui->m_table_widget->selectionModel()->selectedIndexes();

		for (auto index : index_list)
		{
			auto level_index = m_model->index(index.row(), TerminalStripModel::Level, index.parent());
			if (level_index.isValid())
			{
				m_model->setData(level_index, arg1);
			}
		}
	}
}

void TerminalStripEditor::on_m_type_cb_activated(int index)
{
	if (m_model)
	{
		const auto index_list = ui->m_table_widget->selectionModel()->selectedIndexes();

		for (auto model_index : index_list)
		{
			auto type_index = m_model->index(model_index.row(), TerminalStripModel::Type, model_index.parent());
			if (type_index.isValid())
			{
				ElementData::TerminalType override_type;
				switch (index) {
					case 0:
						override_type = ElementData::TTGeneric; break;
					case 1:
						override_type = ElementData::TTFuse; break;
					case 2:
						override_type = ElementData::TTSectional; break;
					case 3:
						override_type = ElementData::TTDiode; break;
					case 4:
						override_type = ElementData::TTGround; break;
					case 5:
						override_type = ElementData::TTAntiParallelDiodes; break;
					case 6:
						override_type = ElementData::TTResistor; break;
					case 7:
						override_type = ElementData::TTVaristor; break;
					case 8:
						override_type = ElementData::TTTestSocket; break;
					case 9:
						override_type = ElementData::TTDiodeReversed; break;
					default:
						override_type = ElementData::TTGeneric; break;
				}
				m_model->setData(type_index, override_type);
			}
		}
	}
}


void TerminalStripEditor::on_m_function_cb_activated(int index)
{
	if (m_model)
	{
		const auto index_list = ui->m_table_widget->selectionModel()->selectedIndexes();

		for (auto model_index : index_list)
		{
			auto function_index = m_model->index(model_index.row(), TerminalStripModel::Function, model_index.parent());
			if (function_index.isValid())
			{
				ElementData::TerminalFunction override_function;
				switch (index) {
					case 0:
						override_function = ElementData::TFGeneric; break;
					case 1:
						override_function = ElementData::TFPhase; break;
					case 2:
						override_function = ElementData::TFNeutral; break;
					default:
						override_function = ElementData::TFGeneric; break;
				}
				m_model->setData(function_index, override_function);
			}
		}
	}
}


void TerminalStripEditor::on_m_form_cb_activated(int index)
{
	if (m_model)
	{
		const auto index_list = ui->m_table_widget->selectionModel()->selectedIndexes();

		for (auto model_index : index_list)
		{
			auto form_index = m_model->index(model_index.row(), TerminalStripModel::Form, model_index.parent());
			if (form_index.isValid())
			{
					//The combo lists the forms in the order of the enum
				m_model->setData(form_index, static_cast<ElementData::TerminalForm>(index));
			}
		}
	}
}

void TerminalStripEditor::on_m_led_cb_activated(int index)
{
	if (m_model)
	{
		const auto index_list = ui->m_table_widget->selectionModel()->selectedIndexes();

		for (auto model_index : index_list)
		{
			auto led_index = m_model->index(model_index.row(), TerminalStripModel::Led, model_index.parent());

			if (led_index.isValid()) {
				m_model->setData(led_index,
								 index == 0 ? false : true);
			}
		}
	}
}

namespace {
/**
 * @return true if the cell at @a index contain a free text
 * (label, cable, wire of the cable, target of the cable, color, section
 * or width), so a text can be pasted in it.
 */
bool cellAcceptText(const QModelIndex &index)
{
	const auto column_ = TerminalStripModel::columnTypeForIndex(index);
	return column_ == TerminalStripModel::Label
			|| column_ == TerminalStripModel::Cable
			|| column_ == TerminalStripModel::CableWire
			|| column_ == TerminalStripModel::CableTarget
			|| column_ == TerminalStripModel::Color
			|| column_ == TerminalStripModel::Section
			|| column_ == TerminalStripModel::Width;
}
}

/**
 * @brief TerminalStripEditor::eventFilter
 * Manage the shortcuts copy, paste and delete in the table
 * @param watched
 * @param event
 * @return
 */
bool TerminalStripEditor::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == ui->m_table_widget &&
		event->type() == QEvent::KeyPress &&
		m_model)
	{
		const auto key_event = static_cast<QKeyEvent *>(event);
		if (key_event->matches(QKeySequence::Copy)) {
			copySelectionToClipboard();
			return true;
		}
		if (key_event->matches(QKeySequence::Paste)) {
			pasteFromClipboard();
			return true;
		}
		if (key_event->matches(QKeySequence::Delete)) {
			clearSelectedTexts();
			return true;
		}
	}

	return QWidget::eventFilter(watched, event);
}

/**
 * @brief TerminalStripEditor::copySelectionToClipboard
 * Copy the selected cells to the clipboard, as a text where the columns
 * are separated by a tabulation and the rows by a new line
 * (the format used by the spreadsheets).
 */
void TerminalStripEditor::copySelectionToClipboard()
{
	if (!m_model || !ui->m_table_widget->selectionModel()) {
		return;
	}

	const auto selection = ui->m_table_widget->selectionModel()->selectedIndexes();
	if (selection.isEmpty()) {
		return;
	}

	int top{std::numeric_limits<int>::max()}, left{std::numeric_limits<int>::max()}, bottom{-1}, right{-1};
	QHash<qint64, QString> texts;
	for (const auto &index : selection)
	{
		top    = std::min(top,    index.row());
		left   = std::min(left,   index.column());
		bottom = std::max(bottom, index.row());
		right  = std::max(right,  index.column());
		texts.insert((qint64(index.row()) << 32) | qint64(index.column()),
					 index.data(Qt::DisplayRole).toString());
	}

	QStringList lines;
	for (auto row = top ; row <= bottom ; ++row)
	{
		QStringList cells;
		for (auto column = left ; column <= right ; ++column)
		{
				//A cell may hold several lines (the Target cell holds one
				//line by field): the text of the clipboard keeps one line by
				//row, the fields of that cell are joined back the way a
				//spreadsheet reads them
			QString cell_{texts.value((qint64(row) << 32) | qint64(column))};
			cell_.replace(QLatin1Char('\n'), QStringLiteral(" / "));
			cells << cell_;
		}
		lines << cells.join(QLatin1Char('\t'));
	}

	QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
}

/**
 * @brief TerminalStripEditor::pasteFromClipboard
 * Paste the text of the clipboard in the table.
 * - If the text is only one value and several cells are selected,
 *   the value is set to every selected cell.
 * - Otherwise the text is read like a table (tabulation between the columns
 *   and new line between the rows) and written from the top left selected cell.
 * Only the label, cable, cable wire, color, section and width cells are modified.
 */
void TerminalStripEditor::pasteFromClipboard()
{
	if (!m_model || !ui->m_table_widget->selectionModel()) {
		return;
	}

	auto text = QApplication::clipboard()->text();
	if (text.isEmpty()) {
		return;
	}
	text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
	text.replace(QLatin1Char('\r'), QLatin1Char('\n'));

	auto lines = text.split(QLatin1Char('\n'));
		//A spreadsheet end the last row with a new line
	if (lines.size() > 1 && lines.last().isEmpty()) {
		lines.removeLast();
	}

	const auto selection = ui->m_table_widget->selectionModel()->selectedIndexes();

		//One value, several cells : set the value to all of them
	if (lines.size() == 1 &&
		!lines.first().contains(QLatin1Char('\t')) &&
		selection.size() > 1)
	{
		for (const auto &index : selection)
		{
			if (cellAcceptText(index)) {
				m_model->setData(index, lines.first(), Qt::EditRole);
			}
		}
		return;
	}

		//Else write the text like a table, from the top left selected cell
	int first_row{-1}, first_column{-1};
	if (selection.isEmpty())
	{
		const auto current_ = ui->m_table_widget->currentIndex();
		if (!current_.isValid()) {
			return;
		}
		first_row = current_.row();
		first_column = current_.column();
	}
	else
	{
		first_row = std::numeric_limits<int>::max();
		first_column = std::numeric_limits<int>::max();
		for (const auto &index : selection) {
			first_row    = std::min(first_row,    index.row());
			first_column = std::min(first_column, index.column());
		}
	}

	for (auto i = 0 ; i < lines.size() ; ++i)
	{
		const auto row = first_row + i;
		if (row >= m_model->rowCount()) {
			break;
		}

		const auto cells = lines.at(i).split(QLatin1Char('\t'));
		for (auto j = 0 ; j < cells.size() ; ++j)
		{
			const auto column = first_column + j;
			if (column >= m_model->columnCount()) {
				break;
			}

			const auto index = m_model->index(row, column);
			if (cellAcceptText(index)) {
				m_model->setData(index, cells.at(j), Qt::EditRole);
			}
		}
	}
}

/**
 * @brief TerminalStripEditor::clearSelectedTexts
 * Erase the text of the selected cells who accept a text.
 */
void TerminalStripEditor::clearSelectedTexts()
{
	if (!m_model || !ui->m_table_widget->selectionModel()) {
		return;
	}

	const auto selection = ui->m_table_widget->selectionModel()->selectedIndexes();
	for (const auto &index : selection)
	{
		if (cellAcceptText(index)) {
			m_model->setData(index, QString(), Qt::EditRole);
		}
	}
}

void TerminalStripEditor::on_m_cable_sides_pb_clicked()
{
	if (!m_current_strip || !m_project || m_project->isReadOnly()) return;
	const auto strip = m_current_strip;
	QMap<QString, QString> names;
		//The cables with a core this choice is for: one whose connection
		//points all have a side is drawn there
	QSet<QString> free_cables;
	for (const auto &terminal : strip->realTerminals()) {
		for (const auto &cable : terminal->cableConnections()) {
			names.insert(cable.key(), cable.name);
			if (cable.edge == TerminalStripDrawer::Edge::Automatic) {
				free_cables.insert(cable.key());
			}
		}
	}

	QDialog dialog(this);
	dialog.setWindowTitle(tr("Cable sides"));
	auto *layout = new QVBoxLayout(&dialog);
	QMap<QString, QComboBox *> choices;
	if (names.isEmpty()) {
		layout->addWidget(new QLabel(tr("This strip has no cables."), &dialog));
	} else {
		auto *scroll = new QScrollArea(&dialog);
		auto *form_widget = new QWidget(scroll);
		auto *form = new QFormLayout(form_widget);
		for (auto it = names.cbegin(); it != names.cend(); ++it) {
			auto *side = new QComboBox(form_widget);
			side->addItem(tr("Below"), false);
			side->addItem(tr("Above"), true);
			side->setCurrentIndex(strip->cableAbove(it.key()) ? 1 : 0);
			side->setEnabled(free_cables.contains(it.key()));
			auto *label = new QLabel(it.value(), form_widget);
			label->setTextFormat(Qt::PlainText);
			label->setBuddy(side);
			form->addRow(label, side);
			choices.insert(it.key(), side);
		}
		scroll->setWidget(form_widget);
		scroll->setWidgetResizable(true);
		layout->addWidget(scroll);
		int height = form_widget->sizeHint().height() + 85;
		if (free_cables.size() < names.size()) {
			auto *help = new QLabel(tr("The cables in grey are drawn on the side "
									   "their connection points have."), &dialog);
			help->setWordWrap(true);
			layout->addWidget(help);
			height += help->heightForWidth(340) + layout->spacing();
		}
		dialog.resize(360, qMin(420, height));
	}
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok |
									   QDialogButtonBox::Cancel, &dialog);
	connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout->addWidget(buttons);
	if (dialog.exec() != QDialog::Accepted || !strip || !m_project ||
		strip != m_current_strip || m_project->isReadOnly()) return;

	auto data = strip->data();
	bool changed = false;
	for (auto it = choices.cbegin(); it != choices.cend(); ++it) {
		const bool above = it.value()->currentData().toBool();
		if (above != data.cableAbove(it.key())) {
			data.setCableAbove(it.key(), above);
			changed = true;
		}
	}
	if (changed) {
		auto *command = new ChangeTerminalStripData(strip, data, nullptr);
		command->setText(tr("Change the sides of terminal strip cables"));
		m_project->undoStack()->push(command);
	}
}

/**
 * @brief TerminalStripEditor::on_m_cable_apply_pb_clicked
 * Set the cable name written in the line edit
 * to every selected terminal.
 */
void TerminalStripEditor::on_m_cable_apply_pb_clicked()
{
	if (m_model)
	{
		const auto index_list = ui->m_table_widget->selectionModel()->selectedIndexes();
		const auto cable_name = ui->m_cable_le->text();

		for (auto model_index : index_list)
		{
			const auto cable_index = m_model->index(model_index.row(), TerminalStripModel::Cable, model_index.parent());
			if (cable_index.isValid()) {
				m_model->setData(cable_index, cable_name, Qt::EditRole);
			}
		}
	}
}

/**
 * @brief TerminalStripEditor::on_m_bridge_terminals_pb_clicked
 */
void TerminalStripEditor::on_m_bridge_terminals_pb_clicked()
{
	if (m_current_strip)
	{
		int level_ = isSingleColumnSelected();
		if (level_ >= TerminalStripModel::Level0 &&
			level_ <= TerminalStripModel::Level3)
		{
			if(level_ == TerminalStripModel::Level0){level_ = 0;}
			else if(level_ == TerminalStripModel::Level1){level_ = 1;}
			else if(level_ == TerminalStripModel::Level2){level_ = 2;}
			else if(level_ == TerminalStripModel::Level3){level_ = 3;}

			const auto index_list = ui->m_table_widget->selectionModel()->selectedIndexes();
			const auto mrtd_vector = m_model->modelRealTerminalDataForIndex(index_list);
			QVector <QSharedPointer<RealTerminal>> match_vector;
			for (const auto &mrtd : mrtd_vector)
			{
				if (mrtd.level_ == level_) {
					match_vector.append(mrtd.real_terminal.toStrongRef());
				}
			}

			if (m_current_strip->isBridgeable(match_vector)) {
					//A bridge set here is his own: the drawing knows
					//nothing of it and never will. Say so once -- the way
					//the plan would grow it is to draw it there -- and let
					//him do it anyway.
				const QMessageBox::StandardButton answer = QMessageBox::warning(
							this,
							tr("A bridge of your own"),
							tr("This bridge is set here only: it is not added to "
							   "the drawing, where bridges belong.\n\n"
							   "Set it here anyway?"),
							QMessageBox::Yes | QMessageBox::No,
							QMessageBox::No);
				if (answer != QMessageBox::Yes) {
					return;
				}
					//Bridges joining the circuit (#2048): the wires of the
					//terminals bridged here may carry different numbers,
					//asked about and given in the same undo step
				QList<Element *> blocks;
				for (const auto &real_t : std::as_const(match_vector)) {
					if (real_t && real_t->element()) blocks << real_t->element();
				}
				BridgeManager::JoinedNumber number;
				if (!BridgeManager::chooseJoinedNumber(m_project, blocks, &number, this)) {
					return;
				}
				auto *command = new QUndoCommand(tr("Bridging terminals together"));
				new BridgeTerminalsCommand(m_current_strip, match_vector, command);
				BridgeManager::giveJoinedNumber(number, command);
				m_project->undoStack()->push(command);
			}
		}
	}
}

/**
 * @brief TerminalStripEditor::on_m_unbridge_terminals_pb_clicked
 */
void TerminalStripEditor::on_m_unbridge_terminals_pb_clicked()
{
	if (m_current_strip)
	{
		int level_ = isSingleColumnSelected();
		if (level_ >= TerminalStripModel::Level0 &&
			level_ <= TerminalStripModel::Level3)
		{
			if(level_ == TerminalStripModel::Level0){level_ = 0;}
			else if(level_ == TerminalStripModel::Level1){level_ = 1;}
			else if(level_ == TerminalStripModel::Level2){level_ = 2;}
			else if(level_ == TerminalStripModel::Level3){level_ = 3;}

			const auto index_list = ui->m_table_widget->selectionModel()->selectedIndexes();
			const auto mrtd_vector = m_model->modelRealTerminalDataForIndex(index_list);
			QVector<QSharedPointer<RealTerminal>> match_vector;
			for (const auto &mrtd : mrtd_vector)
			{
				if (mrtd.level_ == level_
					&& mrtd.bridged_) {
					match_vector.append(mrtd.real_terminal.toStrongRef());
				}
			}
			m_project->undoStack()->push(new UnBridgeTerminalsCommand(m_current_strip, match_vector));
		}
	}
}


namespace {
using Members = QVector<QSharedPointer<RealTerminal>>;

QString terminalLabel(const QSharedPointer<RealTerminal> &terminal)
{
	const QString label = terminal->label();
	return label.isEmpty() ? QObject::tr("Position %1").arg(terminal->physicalTerminal()->pos() + 1) : label;
}

QString memberLabels(const Members &members)
{
	QStringList labels;
	for (const auto &terminal : members) labels << terminalLabel(terminal);
	return labels.join(QStringLiteral(", "));
}

void updateBridgePreview(QListWidget *list, const QColor &color)
{
	// In the preview a dot is a contact. A line alone crosses the row.
	const QSignalBlocker blocker(list);
	int first = list->count(), last = -1;
	for (int i = 0; i < list->count(); ++i) {
		if (list->item(i)->checkState() == Qt::Checked) {
			first = qMin(first, i);
			last = i;
		}
	}
	for (int i = 0; i < list->count(); ++i) {
		QPixmap icon(16, 16);
		icon.fill(Qt::transparent);
		QPainter painter(&icon);
		painter.setPen(QPen(color, 3));
		if (i >= first && i <= last) {
			painter.drawLine(8, i == first ? 8 : 0, 8, i == last ? 8 : 16);
			if (list->item(i)->checkState() == Qt::Checked) {
				painter.setBrush(color);
				painter.drawEllipse(QPoint(8, 8), 3, 3);
			}
		}
		painter.end();
		list->item(i)->setIcon(QIcon(icon));
	}
}

}

void TerminalStripEditor::on_m_edit_bridge_pb_clicked()
{
	manageBridge(false);
}

void TerminalStripEditor::on_m_create_bridge_pb_clicked()
{
	manageBridge(true);
}

void TerminalStripEditor::manageBridge(bool create)
{
	if (!m_model || !m_current_strip || !m_project) return;
	const auto selected = m_model->modelRealTerminalDataForIndex(
			ui->m_table_widget->selectionModel()->selectedIndexes());
	if (selected.size() != 1) return;
	const auto terminal = selected.first().real_terminal.toStrongRef();
	auto bars = m_current_strip->bridgesOf(terminal);
	if (!terminal || (!create && bars.isEmpty()) || (create && m_project->isReadOnly())) return;
	// Applying a bridge reloads the strip, including its property fields.
	if (!m_model->modifiedmodelRealTerminalData().isEmpty()
			|| m_current_strip->name() != ui->m_name_le->text()
			|| m_current_strip->installation() != ui->m_installation_le->text()
			|| m_current_strip->location() != ui->m_location_le->text()
			|| m_current_strip->comment() != ui->m_comment_le->text()
			|| m_current_strip->description() != ui->m_description_te->toPlainText()
			|| int(m_current_strip->kind()) != ui->m_kind_cb->currentData().toInt()
			|| m_current_strip->deviceType() != ui->m_device_type_le->text()) {
		QMessageBox::information(this, tr("Unapplied edits"),
				tr("Apply your terminal strip edits before editing a bridge."));
		return;
	}

	QDialog dialog(this);
	dialog.setWindowTitle((create ? tr("Create a bridge at %1") : tr("Bridges of %1")).arg(terminalLabel(terminal)));
	auto *layout = new QVBoxLayout(&dialog);
	auto *choice = new QComboBox;
	choice->setAccessibleName(create ? tr("Track") : tr("Bridge"));
	auto *list = new QListWidget;
	list->setAccessibleName(tr("Connected terminals"));
	layout->addWidget(list);
	Members candidates;
	for (const auto &member : m_current_strip->realTerminals()) {
		if (member->stage() == terminal->stage()) {
			candidates << member;
			new QListWidgetItem(terminalLabel(member), list);
		}
	}
	auto *preview = new QLabel;
	preview->setTextFormat(Qt::PlainText);
	preview->setWordWrap(true);
	layout->addWidget(preview);
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	layout->addWidget(buttons);
	auto checked = [&]() {
		Members result;
		for (int i = 0; i < list->count(); ++i)
			if (list->item(i)->checkState() == Qt::Checked) result << candidates.at(i);
		return result;
	};
	connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	if (create) {
		auto *color = new KColorCombo(&dialog);
		color->setObjectName("bridgeColor");
		choice->setObjectName("bridgeTrack");
		auto colors = TerminalStripBridge::bridgeColor();
		colors.append(QColor(255, 165, 0));
		color->setColors(colors);
		color->setColor(Qt::darkGray);
		auto *form = new QFormLayout;
		form->addRow(tr("Track"), choice);
		form->addRow(tr("Color"), color);
		layout->insertLayout(0, form);
		for (int i = 0; i < candidates.size(); ++i) {
			auto *row = list->item(i);
			const bool anchor = candidates.at(i) == terminal;
			row->setCheckState(anchor ? Qt::Checked : Qt::Unchecked);
			if (anchor) row->setFlags(row->flags() & ~Qt::ItemIsUserCheckable);
		}
		auto refreshCreation = [&]() {
			const auto members = checked();
			const int previous = choice->currentData().toInt();
			const auto tracks = m_current_strip->availableBridgeTracks(members);
			choice->clear();
			for (int track : tracks)
				choice->addItem(QString::number(track), track);
			if (tracks.contains(previous)) choice->setCurrentIndex(choice->findData(previous));
			updateBridgePreview(list, color->color());
			buttons->button(QDialogButtonBox::Ok)->setEnabled(members.size() >= 2 && !tracks.isEmpty());
			if (tracks.isEmpty())
				preview->setText(tr("All four tracks are occupied across these terminals."));
			else if (members.size() < 2)
				preview->setText(tr("Select at least two terminals."));
			else
				preview->setText(tr("Connected: %1").arg(memberLabels(members)));
		};
		connect(list, &QListWidget::itemChanged, &dialog, refreshCreation);
		connect(color, &QComboBox::currentIndexChanged, &dialog, refreshCreation);
		refreshCreation();
		if (dialog.exec() != QDialog::Accepted || !m_project || m_project->isReadOnly() || !m_current_strip)
			return;
		const auto members = checked();
		const int track = choice->currentData().toInt();
		if (members.size() < 2 || !m_current_strip->availableBridgeTracks(members).contains(track))
			return;
		QList<Element *> blocks;
		for (const auto &t : members)
			if (t->element()) blocks << t->element();
		BridgeManager::JoinedNumber number;
		if (!BridgeManager::chooseJoinedNumber(m_project, blocks, &number, this)) return;
		auto *command = new QUndoCommand(tr("Create terminal strip bridge"));
		new CreateStripBridgeCommand(m_current_strip, members, track, color->color(), command);
		BridgeManager::giveJoinedNumber(number, command);
		m_project->undoStack()->push(command);
		return;
	}
	std::stable_sort(bars.begin(), bars.end(), [](const auto &a, const auto &b) {
		return a->track() < b->track();
	});
	layout->insertWidget(0, choice);
	for (const auto &bar : bars) {
		QPixmap swatch(16, 16);
		swatch.fill(bar->color());
		choice->addItem(QIcon(swatch), tr("Track %1: %2")
				.arg(bar->track()).arg(memberLabels(bar->realTerminals())));
	}
	auto *go = buttons->addButton(tr("Go to drawing"), QDialogButtonBox::ActionRole);
	auto refresh = [&]() {
		const auto bar = bars.at(choice->currentIndex());
		const auto members = checked();
		const auto before = bar->realTerminals();
		updateBridgePreview(list, bar->color());
		const auto kept = std::count_if(before.cbegin(), before.cend(),
				[&](const auto &t) { return members.contains(t); });
		const bool changed = kept != before.size() || kept != members.size();
		// Choose the common wire number against the actual remaining circuit.
		const bool splitFirst = m_project && m_project->bridgesJoinPotential()
				&& kept < before.size() && kept < members.size();
		const bool valid = m_current_strip && m_current_strip->canSetBridgeMembers(bar, members);
		buttons->button(QDialogButtonBox::Ok)->setEnabled(changed && valid && !splitFirst
				&& m_project && !m_project->isReadOnly());
		choice->setEnabled(!changed);
		go->setVisible(bar->automatic());
		if (bar->automatic())
			preview->setText(tr("This bridge is edited in the drawing."));
		else if (splitFirst)
			preview->setText(tr("Apply removals before adding terminals when bridges join potentials."));
		else if (members.size() < 2)
			preview->setText(tr("Select at least two terminals."));
		else if (!valid)
			preview->setText(tr("Another bridge occupies this track."));
		else
			preview->setText(tr("Connected: %1").arg(memberLabels(members)));
	};
	auto showBar = [&]() {
		const auto bar = bars.at(choice->currentIndex());
		const QSignalBlocker blocker(list);
		list->setEnabled(!bar->automatic() && m_project && !m_project->isReadOnly());
		for (int i = 0; i < candidates.size(); ++i)
			list->item(i)->setCheckState(bar->realTerminals().contains(candidates.at(i))
					? Qt::Checked : Qt::Unchecked);
		refresh();
	};
	connect(choice, &QComboBox::currentIndexChanged, &dialog, showBar);
	connect(list, &QListWidget::itemChanged, &dialog, refresh);
	connect(go, &QPushButton::clicked, &dialog, [&]() {
		auto *drawn = BridgeManager::bridgeByUuid(m_project, bars.at(choice->currentIndex())->source());
		if (!drawn || drawn->parts().isEmpty()) return;
		if (auto *folio = m_project->diagramByUuid(drawn->parts().first().diagram)) folio->ensureLoaded();
		for (auto *part : BridgePart::allParts()) {
			if (part->bridge() == drawn) {
				dialog.reject();
				QetGraphicsItem::showItem(part);
				break;
			}
		}
	});
	showBar();
	if (dialog.exec() != QDialog::Accepted || !m_project || m_project->isReadOnly()) return;
	const auto bar = bars.at(choice->currentIndex());
	const auto selectedMembers = checked();
	auto members = bar->realTerminals();
	members.removeIf([&](const auto &t) { return !selectedMembers.contains(t); });
	const auto kept = members.size();
	for (const auto &t : selectedMembers)
		if (!members.contains(t)) members << t;
	if (!m_current_strip || !m_current_strip->canSetBridgeMembers(bar, members)) return;
	BridgeManager::JoinedNumber number;
	if (members.size() > kept) {
		QList<Element *> blocks;
		for (const auto &t : members)
			if (t->element()) blocks << t->element();
		if (!BridgeManager::chooseJoinedNumber(m_project, blocks, &number, this))
			return;
	}
	auto *command = new QUndoCommand(tr("Edit terminal strip bridge"));
	new EditBridgeMembersCommand(m_current_strip, bar, members, command);
	BridgeManager::giveJoinedNumber(number, command);
	m_project->undoStack()->push(command);
}

void TerminalStripEditor::on_m_bridge_color_cb_activated(const QColor &col)
{
	const auto data_vector = singleColumnData();
	const auto column_ = data_vector.first;
	if (column_ == TerminalStripModel::Level0 ||
		column_ == TerminalStripModel::Level1 ||
		column_ == TerminalStripModel::Level2 ||
		column_ == TerminalStripModel::Level3)
	{
		const auto level_ = TerminalStripModel::levelForColumn(column_);
		for (const auto &mrtd : data_vector.second)
		{
			if (mrtd.level_ == level_ && mrtd.bridged_) {
				auto bridge_ = mrtd.real_terminal.toStrongRef()->bridge();
					//The colour of a bridge the drawing brought here is
					//the drawing's business: it is changed there or not
					//at all
				if (bridge_ && bridge_->automatic()) {
					break;
				}
				if (bridge_->color() != col)
					m_project->undoStack()->push(new ChangeTerminalStripColor(bridge_, col));
				break;
			}
		}
	}
}


void TerminalStripEditor::on_m_move_to_pb_clicked()
{
	if (!m_model || !m_current_strip || !m_current_strip->project()) {
		return;
	}

		//Get selected physical terminal
	const auto index_vector = m_model->modelPhysicalTerminalDataForIndex(ui->m_table_widget->selectionModel()->selectedIndexes());
	QVector<QSharedPointer<PhysicalTerminal>> phy_vector;
	for (const auto &index : index_vector)
	{
		const auto shared_{m_current_strip->physicalTerminal(index.uuid_)};
		if (shared_)
			phy_vector.append(shared_);
	}

	if (phy_vector.isEmpty()) {
		return;
	}

	const auto uuid_{ui->m_move_to_cb->currentData().toUuid()};
		//Uuid is null we move the selected terminal to indepandant terminal
	if (uuid_.isNull()) {
		m_current_strip->project()->undoStack()->push(new RemoveTerminalFromStripCommand(phy_vector, m_current_strip));
	}
	else
	{
		TerminalStrip *receiver_strip{nullptr};
		for (const auto &strip_ : m_current_strip->project()->terminalStrip())
		{
			if (strip_->uuid() == uuid_) {
				receiver_strip = strip_;
				break;
			}
		}

		if (!receiver_strip) {
			return;
		}

		auto *command_ = new MoveTerminalCommand(phy_vector, m_current_strip,
												 receiver_strip);
		command_->askForNumbers(this);
		m_project->undoStack()->push(command_);
	}
}


namespace {
/**
 * @brief The NumberedLabel struct
 * A terminal label split in a prefix and a number : "X1:12" is "X1:" and 12.
 */
struct NumberedLabel
{
		QString prefix;
		int number = 0;		///< 0 if the label has no number
		int width = 0;		///< Number of digits, to keep the leading zeros ("X1:05")
};

/**
 * @brief splitLabel
 * @param label : a terminal label, like "X1:12", "12" or "PE"
 * @return the label split in a prefix and its last number
 */
NumberedLabel splitLabel(const QString &label)
{
	static const QRegularExpression re_(QStringLiteral("^(.*?)(\\d+)$"));
	NumberedLabel numbered_;
	const auto match_ = re_.match(label.trimmed());
	if (match_.hasMatch())
	{
		numbered_.prefix = match_.captured(1);
		numbered_.number = match_.captured(2).toInt();
		const auto digits_ = match_.captured(2);
		numbered_.width = digits_.startsWith(QLatin1Char('0')) ? digits_.size() : 0;
	}
	else {
		numbered_.prefix = label.trimmed();
	}
	return numbered_;
}

/**
 * @brief numberedLabel
 * @return @a prefix followed by @a number, with leading zeros up to @a width digits
 */
QString numberedLabel(const QString &prefix, int number, int width) {
	return prefix + QStringLiteral("%1").arg(number, width, 10, QLatin1Char('0'));
}
}

/**
 * @brief TerminalStripEditor::on_m_add_spare_pb_clicked
 * Add spare terminals (on no folio) after the selected terminal,
 * or at the end of the strip if no terminal is selected.
 * The labels continue the number of the selected terminal ("X1:12" ->
 * "X1:13", "X1:14"...), the user can change or remove them in the table.
 * The properties of the selected terminal (type, section, width, terminal
 * of the catalog, color, manufacturer...) can be copied to the spare terminals,
 * which then are the same part in the bill of materials.
 */
void TerminalStripEditor::on_m_add_spare_pb_clicked()
{
	if (!m_model || !m_current_strip || !m_project) {
		return;
	}

		//The last selected physical terminal in the strip, else the last one of the strip
	int insert_pos_ = -1;
	QSharedPointer<PhysicalTerminal> reference_;
	const auto selected_ = m_model->modelPhysicalTerminalDataForIndex(
							   ui->m_table_widget->selectionModel()->selectedIndexes());
	for (const auto &data_ : selected_)
	{
		const auto phy_t = m_current_strip->physicalTerminal(data_.uuid_);
		const auto pos_ = m_current_strip->pos(phy_t);
		if (phy_t && pos_ >= insert_pos_) {
			insert_pos_ = pos_;
			reference_ = phy_t;
		}
	}
	if (reference_) {
		++insert_pos_;		//After the selected terminal
	} else {
		insert_pos_ = -1;	//At the end of the strip
		if (m_current_strip->physicalTerminalCount()) {
			reference_ = m_current_strip->physicalTerminal(m_current_strip->physicalTerminalCount() - 1);
		}
	}
	QSharedPointer<RealTerminal> reference_real_;
	if (reference_ && !reference_->realTerminals().isEmpty()) {
		reference_real_ = reference_->realTerminals().last();
	}

		//Proposed numbering : the one of the reference terminal, continued
	const auto numbered_ = splitLabel(reference_real_ ? reference_real_->label() : QString());

	QDialog dialog(this);
	dialog.setWindowTitle(tr("Add spare terminals"));
	auto layout_ = new QFormLayout(&dialog);

	auto count_sb = new QSpinBox(&dialog);
	count_sb->setRange(1, 999);
	count_sb->setValue(1);
	layout_->addRow(tr("Number of terminals :"), count_sb);

	auto numbering_cb = new QCheckBox(tr("Number the terminals"), &dialog);
	numbering_cb->setChecked(true);
	layout_->addRow(numbering_cb);

	auto prefix_le = new QLineEdit(numbered_.prefix, &dialog);
	layout_->addRow(tr("Prefix :"), prefix_le);

	auto first_sb = new QSpinBox(&dialog);
	first_sb->setRange(0, 999999);
	first_sb->setValue(numbered_.number + 1);
	layout_->addRow(tr("First number :"), first_sb);

	connect(numbering_cb, &QCheckBox::toggled, prefix_le, &QWidget::setEnabled);
	connect(numbering_cb, &QCheckBox::toggled, first_sb, &QWidget::setEnabled);

	auto copy_cb = new QCheckBox(tr("Same terminal as %1 (type, section, width, color, manufacturer...)")
								 .arg(reference_real_ && !reference_real_->label().isEmpty()
									  ? reference_real_->label() : tr("the selected terminal")),
								 &dialog);
	copy_cb->setChecked(!reference_real_.isNull());
	copy_cb->setEnabled(!reference_real_.isNull());
	layout_->addRow(copy_cb);

	auto buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	connect(buttons_, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(buttons_, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout_->addRow(buttons_);

	if (dialog.exec() != QDialog::Accepted) {
		return;
	}

		//The data shared by every spare terminal
	ElementData model_;
	if (copy_cb->isChecked() && reference_real_)
	{
		const auto reference_data_ = reference_real_->terminalData();
		model_.setTerminalType(reference_data_.terminalType());
		model_.setTerminalFunction(reference_data_.terminalFunction());
		model_.setTerminalForm(reference_data_.terminalForm());
		model_.setTerminalLED(reference_data_.terminalLed());
			//What makes the part, not what belongs to this terminal (label, cable...)
		for (const auto &key_ : {RealTerminal::sectionInfoKey(), RealTerminal::widthInfoKey(),
								 RealTerminal::catalogEntryInfoKey(), RealTerminal::colorInfoKey(),
								 QETInformation::ELMT_MANUFACTURER, QETInformation::ELMT_MANUFACTURER_REF,
								 QETInformation::ELMT_DESIGNATION, QETInformation::ELMT_EAN,
								 QETInformation::ELMT_PLANT, QETInformation::ELMT_LOCATION})
		{
			const auto value_ = reference_data_.m_informations.value(key_).toString();
			if (!value_.isEmpty()) {
				model_.m_informations.addValue(key_, value_);
			}
		}
	}

	QVector<QSharedPointer<RealTerminal>> spare_vector;
	for (int i = 0 ; i < count_sb->value() ; ++i)
	{
		auto data_ = model_;
		if (numbering_cb->isChecked()) {
			data_.m_informations.addValue(QStringLiteral("label"),
										  numberedLabel(prefix_le->text(), first_sb->value() + i, numbered_.width));
		}
		spare_vector.append(RealTerminal::createSpare(data_));
	}

	m_project->undoStack()->push(new AddSpareTerminalsCommand(m_current_strip, insert_pos_, spare_vector));
}
