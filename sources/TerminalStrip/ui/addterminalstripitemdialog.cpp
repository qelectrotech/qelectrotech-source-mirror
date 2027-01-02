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
#include "addterminalstripitemdialog.h"
#include "ui_addterminalstripitemdialog.h"
#include <factory/ui/sheettitlewidget.h>
#include <factory/ui/tablevariables.h>
#include <qetapp.h>
#include <qetproject.h>
#include <titleblockproperties.h>
#include <titleblocktemplate.h>
#include <undocommand/addgraphicsobjectcommand.h>
#include <undocommand/changetitleblockcommand.h>
#include <TerminalStrip/terminalstrip.h>
#include <TerminalStrip/GraphicsItem/terminalstripitem.h>
#include <TerminalStrip/GraphicsItem/terminalstripdrawer.h>
#include <TerminalStrip/GraphicsItem/trueterminalstrip.h>
#include <TerminalStrip/connectorpinplan.h>
#include <project/projectpropertieshandler.h>
#include <ui/alignmenttextdialog.h>
#include <utils/qetsettings.h>
#include <diagram.h>
#include <qetgraphicsitem/element.h>

#include <qet.h>

#include <algorithm>
#include <limits>

namespace
{
		//The columns of the table: the plan, the part of it the line
		//stands for, and whether it is already placed somewhere
	constexpr int plan_column{0};
	constexpr int section_column{1};
	constexpr int placed_column{2};

		//The room between the drawing area of a folio and the plan
		//placed at one of its points
	constexpr qreal placement_gap{25};
}

/**
 * @brief AddTerminalStripItemDialog::openDialog
 * Open the dialog which offers the terminal plans of the project, to
 * place one of them on @a diagram.
 * @param diagram : the folio a plan chosen by the user is placed on
 * @param parent
 */
void AddTerminalStripItemDialog::openDialog(Diagram *diagram, QWidget *parent)
{
	AddTerminalStripItemDialog d(diagram, parent);
	d.exec();
}

AddTerminalStripItemDialog::AddTerminalStripItemDialog(Diagram *diagram, QWidget *parent) :
	QDialog{parent},
	m_diagram{diagram},
	ui{new Ui::AddTerminalStripItemDialog}
{
	ui->setupUi(this);
		//A geometry of its own: the dialog this one replaced was small,
		//and the size it was last closed with would keep this one small
	QET::trackDialogGeometry(this, QStringLiteral("terminal_strip_plan_dialog"));

	ui->m_strips_table->setColumnCount(3);
	ui->m_strips_table->setHorizontalHeaderLabels({tr("Terminal plan"), tr("Section"), tr("Placed")});

	fillTable();
	updatePlacedStates();
	applyFilters();
	updateButtons();

		//The sheet title, above the buttons: this dialog lists plans
		//rather than informations, so it offers its own four variables
	m_sheet_title = new SheetTitleWidget(this);
	ui->verticalLayout->insertWidget(ui->verticalLayout->count() - 1,
									 m_sheet_title);
	m_sheet_title->setVariables({
		{tr("Terminal strip"), QStringLiteral("strip")},
		{tr("Plant"), QStringLiteral("installation")},
		{tr("Location"), QStringLiteral("location")},
		{tr("Label"), QStringLiteral("label")}});
	connect(ui->m_search_le, &QLineEdit::textChanged, this, [this] {
		applyFilters();
		updateButtons();
	});
	connect(ui->m_hide_placed_cb, &QCheckBox::toggled, this, [this] {
		applyFilters();
		updateButtons();
	});
	connect(ui->m_place_all_cb, &QCheckBox::toggled, this, [this](bool checked_) {
			//The new sheets may have another size than this one
		if (QetSettings::stripPlanSplitToSheet()
			|| QetSettings::stripPlanSplitByHeight()) {
			fillTable();
			updatePlacedStates();
			applyFilters();
		}
			//Nothing to choose when every line not placed yet is placed
		ui->m_strips_table->setEnabled(!checked_);
		ui->m_strips_table->clearSelection();
		updateButtons();
	});
	connect(ui->m_draw_style_cb, &QComboBox::currentIndexChanged, this, [this] {
			//A realistic style draws wider terminals than the
			//schematic one: the parts are worked out again
		fillTable();
		updatePlacedStates();
		applyFilters();
		updateButtons();
	});
	connect(ui->m_strips_table, &QTableWidget::itemSelectionChanged,
			this, &AddTerminalStripItemDialog::updateButtons);
	connect(ui->m_place_pb, &QPushButton::clicked, this, &AddTerminalStripItemDialog::place);
	connect(ui->m_pos_pb, &QPushButton::clicked, this, &AddTerminalStripItemDialog::choosePlacement);
	connect(ui->m_close_pb, &QPushButton::clicked, this, &AddTerminalStripItemDialog::reject);
}

AddTerminalStripItemDialog::~AddTerminalStripItemDialog()
{
	delete ui;
}

/**
 * @brief AddTerminalStripItemDialog::selectedTerminalStrip
 * @return the strip of the selected line, nullptr when the selected
 * line is a connector drawn as a device or when no line is selected
 */
TerminalStrip *AddTerminalStripItemDialog::selectedTerminalStrip() const
{
	const int row_{selectedRow()};
	return row_ < 0 ? nullptr : m_rows.at(row_).strip.data();
}

/**
 * @brief AddTerminalStripItemDialog::selectedDevice
 * @return the head symbol of the selected line when it is a connector
 * drawn as a device, nullptr otherwise
 */
Element *AddTerminalStripItemDialog::selectedDevice() const
{
	const int row_{selectedRow()};
	return row_ < 0 ? nullptr : m_rows.at(row_).device.data();
}

/**
 * @brief AddTerminalStripItemDialog::selectedDrawStyle
 * @return The drawing style chosen for the new item,
 * as an int value of TerminalStripLayoutPattern::DrawStyle.
 * The index of the combo box is the value of the enum.
 */
int AddTerminalStripItemDialog::selectedDrawStyle() const {
	return std::clamp(ui->m_draw_style_cb->currentIndex(), 0, 2);
}

/**
 * @brief AddTerminalStripItemDialog::selectedRow
 * @return the index of the selected line of the table, -1 when no line
 * is selected. The lines of the table stand for m_rows one by one.
 */
int AddTerminalStripItemDialog::selectedRow() const
{
	const auto selected_{ui->m_strips_table->selectionModel()->selectedRows()};
	if (selected_.isEmpty()) {
		return -1;
	}
	const int row_{selected_.first().row()};
	return row_ >= 0 && row_ < m_rows.size() ? row_ : -1;
}

/**
 * @brief AddTerminalStripItemDialog::newSheet
 * @return what a sheet made for a plan looks like: the one the project has
 * for its terminal plans, with the setting, else the one of every new sheet
 */
TerminalPlanSheet AddTerminalStripItemDialog::newSheet() const
{
	auto *project_ = m_diagram->project();
	const auto own_{project_->projectPropertiesHandler()
					.terminalStripLayoutHandler().planSheet()};
	if (own_ && QetSettings::stripPlanOwnSheet()) {
		return *own_;
	}
	return {project_->defaultBorderProperties(),
			project_->defaultTitleBlockProperties()};
}

/**
 * @brief AddTerminalStripItemDialog::addSheet
 * @param row : the plan the sheet is made for. The texts of the title block
 * the project has for its terminal plans can name it with the variables of
 * the title typed in this dialog.
 * @return the new sheet
 */
Diagram *AddTerminalStripItemDialog::addSheet(const PlanRow &row) const
{
	auto *project_ = m_diagram->project();
	if (!QetSettings::stripPlanOwnSheet()
		|| !project_->projectPropertiesHandler().terminalStripLayoutHandler()
			.planSheet()) {
		return project_->addNewDiagram();
	}
	auto sheet_{newSheet()};
	auto &title_block_{sheet_.title_block};
	const auto values_{titleValues(row)};
		//A group typed for these sheets comes before the one of the folio
		//they follow, also where this plan leaves its variable empty
	const bool own_group_{!title_block_.folio_group.isEmpty()
						  || !title_block_.folio_subgroup.isEmpty()};
	const bool own_higher_{!title_block_.higher_plant.isEmpty()
						   || !title_block_.higher_location.isEmpty()};
	for (QString *text_ : {&title_block_.title, &title_block_.author,
						   &title_block_.filename, &title_block_.plant,
						   &title_block_.locmach, &title_block_.folio_group,
						   &title_block_.folio_subgroup,
						   &title_block_.higher_plant,
						   &title_block_.higher_location,
						   &title_block_.document_kind,
						   &title_block_.indexrev, &title_block_.version,
						   &title_block_.folio}) {
		*text_ = TableVariables::resolve(*text_, values_);
	}
	for (const QString &key_ : title_block_.context.keys())
	{
		const QString text_{title_block_.context.value(key_).toString()};
		const QString resolved_{TableVariables::resolve(text_, values_)};
		if (resolved_ != text_) {
			title_block_.context.addValue(key_, resolved_,
										  title_block_.context.keyMustShow(key_));
		}
	}
	if (QetSettings::newFolioTakesPreviousGroup()
		&& !project_->diagrams().isEmpty())
	{
		const auto &previous_{project_->diagrams().constLast()
							  ->border_and_titleblock};
		if (!own_group_) {
			title_block_.folio_group = previous_.folioGroup();
			title_block_.folio_subgroup = previous_.folioSubgroup();
		}
		if (!own_higher_) {
			title_block_.higher_plant = previous_.higherPlant();
			title_block_.higher_location = previous_.higherLocation();
		}
	}
	return project_->addNewDiagramWith(sheet_.border, title_block_);
}

/**
 * @brief AddTerminalStripItemDialog::newSheetRoom
 * @return the drawing area of the sheets made for the plans, without the
 * part a title block standing inside of it takes
 */
QSizeF AddTerminalStripItemDialog::newSheetRoom() const
{
	const auto new_{newSheet()};
	const auto &border_{new_.border};
	QSizeF room_{border_.columns_count * border_.columns_width
				 + (border_.display_rows ? 0 : border_.rows_header_width),
				 border_.rows_count * border_.rows_height
				 + (border_.display_columns
					? 0 : border_.columns_header_height)};
	const auto &name_{new_.title_block.template_name};
	const TitleBlockTemplate *template_{name_.isEmpty() ? nullptr
		: m_diagram->project()->embeddedTitleBlockTemplatesCollection()
				->getTemplate(name_)};
	if (!template_) {
		template_ = QETApp::defaultTitleBlockTemplate();
	}
	if (template_ && template_->align().testFlag(Qt::AlignBottom))
	{
			//At the right it is turned: its height goes off the width
		if (new_.title_block.display_at == Qt::BottomEdge) {
			room_.rheight() -= template_->height();
		} else {
			room_.rwidth() -= template_->height();
		}
	}
	return room_;
}

/**
 * @brief AddTerminalStripItemDialog::sheetRoom
 * @return the drawing area of @a folio, without the part a title block
 * standing inside of it takes
 */
QRectF AddTerminalStripItemDialog::sheetRoom(const Diagram *folio) const
{
	const auto &sheet_{folio->border_and_titleblock};
	QRectF room_{sheet_.insideBorderRect()};
	const QRectF title_{sheet_.titleBlockRect()};
	if (sheet_.titleBlockEdge() == Qt::BottomEdge) {
		room_.setBottom(qMin(room_.bottom(), title_.top()));
	} else {
		room_.setRight(qMin(room_.right(), title_.left()));
	}
	return room_;
}

/**
 * @brief AddTerminalStripItemDialog::breakWidth
 * @return the width a part of a strip does not exceed: the one of the
 * project, else, with the setting, the room of the sheet the plans go
 * on; 0 when strips are not broken
 */
qreal AddTerminalStripItemDialog::breakWidth() const
{
	const auto &handler_ = m_diagram->project()->projectPropertiesHandler()
						   .terminalStripLayoutHandler();
	if (handler_.stripBreakEnabled()) {
		return handler_.stripBreakWidth();
	}
	if (!QetSettings::stripPlanSplitToSheet()) {
		return 0;
	}
	const qreal width_{ui->m_place_all_cb->isChecked()
					   ? newSheetRoom().width()
					   : sheetRoom(m_diagram).width()};
	return qMax<qreal>(1, width_ - 2 * placement_gap);
}

/**
 * @brief AddTerminalStripItemDialog::breakHeight
 * @return the height a part of a strip should not exceed, the room of the
 * sheet the plans go on ; 0 without the setting
 */
qreal AddTerminalStripItemDialog::breakHeight() const
{
	if (!QetSettings::stripPlanSplitByHeight()) {
		return 0;
	}
	const qreal height_{ui->m_place_all_cb->isChecked()
						? newSheetRoom().height()
						: sheetRoom(m_diagram).height()};
		//Kept on the sheet, a plan can use the margin too, down to the
		//room every item has around its drawing (placementPos())
	return qMax<qreal>(1, height_ - 2 * (QetSettings::stripPlanKeptOnSheet()
										 ? TerminalStripItem::drawing_margin
										 : placement_gap));
}

/**
 * @brief AddTerminalStripItemDialog::fillTable
 * Fill m_rows and the table with the terminal plans of the project: the
 * strips in the order of the terminal strip manager, one line per part
 * of them, then the connectors drawn as a device, one line each. The
 * parts are worked out again whenever this runs: a realistic style
 * draws wider terminals than the schematic one, so the same strip does
 * not break at the same place in every style. A part never holds
 * terminals which are on a plan already beside others which are not: the
 * sheets need not be as large as the one of those plans, and the others
 * would count as placed.
 */
void AddTerminalStripItemDialog::fillTable()
{
	m_rows.clear();

	if (m_diagram && m_diagram->project())
	{
		auto *project_ = m_diagram->project();
		auto &handler_ = project_->projectPropertiesHandler().terminalStripLayoutHandler();
		const auto style_{static_cast<TerminalStripLayoutPattern::DrawStyle>(selectedDrawStyle())};
		const qreal break_width_{breakWidth()};
		const qreal break_height_{breakHeight()};
		const auto placed_{placedPlans()};

		for (auto *strip_ : project_->terminalStrip())
		{
			QVector<TerminalStripDrawer::StripSection> sections_;
				//Without a break too, the rest of a strip which was broken
				//before is a part of its own
			const bool in_parts_{std::any_of(
					placed_.cbegin(), placed_.cend(), [&](const auto &plan_) {
				return plan_.count >= 0 && plan_.strip == strip_->uuid();
			})};
			if (break_width_ > 0 || break_height_ > 0 || in_parts_)
			{
				const auto pattern_{strip_->isConnector() ? handler_.connectorLayout()
														 : handler_.defaultLayout()};
				const auto interface_ = QSharedPointer<TerminalStripDrawer::TrueTerminalStrip>::create(strip_);
				const int count_{int(interface_->physicalTerminal().size())};
				QVector<bool> drawn_(count_, false);
				for (const auto &plan_ : placed_)
				{
					if (plan_.strip.isNull() || plan_.strip != strip_->uuid()) {
						continue;
					}
					const int end_{plan_.count < 0 ? count_
						: int(qMin<qint64>(count_, qint64(plan_.first)
												   + plan_.count))};
					for (int i = qMax(0, plan_.first) ; i < end_ ; ++i) {
						drawn_[i] = true;
					}
				}
				for (int from_{0}, to_ ; from_ < count_ ; from_ = to_)
				{
					to_ = from_ + 1;
					while (to_ < count_ && drawn_.at(to_) == drawn_.at(from_)) {
						++to_;
					}
					sections_ += TerminalStripDrawer::calculateSections(
							interface_, pattern_, style_, break_width_,
							break_height_, from_, to_ - from_);
				}
			}
			if (sections_.isEmpty()) {
					//One line for the whole strip, the way every strip
					//was placed before the break existed
				sections_ << TerminalStripDrawer::StripSection{0, -1};
			}

			const int total_{int(sections_.size())};
			for (int i = 0 ; i < total_ ; ++i)
			{
				PlanRow row_;
				row_.strip = strip_;
				row_.first = sections_.at(i).first;
				row_.count = sections_.at(i).count;
				row_.section_index = i;
				row_.section_total = total_;
					//One part holds the whole strip : it draws the
					//whole strip, as every item did before the break
				if (total_ == 1) {
					row_.count = -1;
				}
				row_.label = strip_->installation() + QStringLiteral(" ")
							 + strip_->location() + QStringLiteral(" ")
							 + strip_->name();
				m_rows << row_;
			}
		}

			//The connectors drawn as a device (a head symbol with its
			//pins), after the strips: one line each, never broken
		for (Element *head_ : ConnectorPinPlan::connectorDevices(project_))
		{
			PlanRow row_;
			row_.device = head_;
			const auto label_{head_->elementInformations().value(QStringLiteral("label")).toString()};
			//: %1 is the label of a connector drawn as a device, such as "-XP1"
			row_.label = tr("%1 (connector)").arg(label_);
			m_rows << row_;
		}
	}

	ui->m_strips_table->clearContents();
	ui->m_strips_table->setRowCount(m_rows.size());
	for (int i = 0 ; i < m_rows.size() ; ++i)
	{
		const auto &row_ = m_rows.at(i);
		const QString section_text_{row_.section_total <= 1
									? QStringLiteral("1/1")
									: QStringLiteral("%1/%2").arg(row_.section_index + 1).arg(row_.section_total)};
		ui->m_strips_table->setItem(i, plan_column, new QTableWidgetItem(row_.label));
		ui->m_strips_table->setItem(i, section_column, new QTableWidgetItem(section_text_));
		ui->m_strips_table->setItem(i, placed_column, new QTableWidgetItem(row_.placed ? tr("yes") : tr("no")));
	}
}

/**
 * @brief AddTerminalStripItemDialog::applyFilters
 * Hide the lines the search field and the hide placed checkbox leave
 * out.
 */
void AddTerminalStripItemDialog::applyFilters()
{
	const QString search_{ui->m_search_le->text()};
	const bool hide_placed_{ui->m_hide_placed_cb->isChecked()};

	for (int i = 0 ; i < m_rows.size() ; ++i)
	{
		const auto &row_ = m_rows.at(i);
		bool hide_{hide_placed_ && row_.placed};
		if (!search_.isEmpty() && !row_.label.contains(search_, Qt::CaseInsensitive)) {
			hide_ = true;
		}
		ui->m_strips_table->setRowHidden(i, hide_);
	}

		//A selection on a line the filters hide is no selection at all
	const int row_{selectedRow()};
	if (row_ >= 0 && ui->m_strips_table->isRowHidden(row_)) {
		ui->m_strips_table->clearSelection();
	}
}

/**
 * @brief AddTerminalStripItemDialog::placedPlans
 * @return every terminal plan of the project, on a folio built or one not
 * built yet (lazy folios)
 */
QVector<AddTerminalStripItemDialog::PlacedPlan>
AddTerminalStripItemDialog::placedPlans() const
{
	QVector<PlacedPlan> plans_;
	if (m_diagram && m_diagram->project())
	{
		for (const auto &folio_ : m_diagram->project()->folios())
		{
			if (folio_->isLoaded())
			{
				for (const auto *qgi_ : folio_->items())
				{
					if (qgi_->type() != TerminalStripItem::Type) {
						continue;
					}
					const auto item_ = static_cast<const TerminalStripItem *>(qgi_);
					plans_ << PlacedPlan{item_->deviceUuid(),
								 item_->terminalStrip() ? item_->terminalStrip()->uuid() : QUuid(),
								 item_->sectionFirst(), item_->sectionCount()};
				}
			}
			else
			{
					//A folio not built yet (lazy folios): its items are
					//the ones its xml keeps
				for (const auto &item_ : QET::findInDomElement(folio_->deferredXml(),
															   QStringLiteral("terminal_strip_items"),
															   QStringLiteral("terminal_strip_item")))
				{
					const auto device_ = item_.firstChildElement(QStringLiteral("device"));
					const auto strip_ = item_.firstChildElement(QStringLiteral("terminal_strip"));
					const int first_{strip_.attribute(QStringLiteral("first")).toInt()};
					const int count_{strip_.hasAttribute(QStringLiteral("count"))
									 ? strip_.attribute(QStringLiteral("count")).toInt()
									 : -1};
					plans_ << PlacedPlan{QUuid(device_.attribute(QStringLiteral("uuid"))),
								 QUuid(strip_.attribute(QStringLiteral("uuid"))),
								 first_, count_};
				}
			}
		}
	}
	return plans_;
}

/**
 * @brief AddTerminalStripItemDialog::updatePlacedStates
 * Say of every line whether its plan is already placed somewhere in the
 * project, on a folio built or one not built yet (lazy folios). A line
 * is placed when a placed item draws terminals of it: the parts are
 * worked out again whenever the width or the style changes, so a line
 * and an item placed before need not stand for the same terminals any
 * more, and a terminal drawn twice is a terminal drawn twice too many.
 */
void AddTerminalStripItemDialog::updatePlacedStates()
{
	for (auto &row_ : m_rows) {
		row_.placed = false;
	}

	const auto mark_placed_ = [this](const QUuid &device_uuid, const QUuid &strip_uuid,
									 int first, int count)
	{
		for (auto &row_ : m_rows)
		{
			if (row_.device) {
				if (!device_uuid.isNull() && row_.device->uuid() == device_uuid) {
					row_.placed = true;
				}
			} else if (row_.strip && !strip_uuid.isNull() && row_.strip->uuid() == strip_uuid) {
					//A plan of terminals the strip has no more draws
					//none of it; a strip without any is placed as it is
				const qint64 row_end_{row_.count < 0
						? qMax(1, int(row_.strip->physicalTerminalCount()))
						: row_.first + row_.count};
				const qint64 item_end_{count < 0 ? std::numeric_limits<qint64>::max()
												 : first + count};
				if (first < row_end_ && row_.first < item_end_) {
					row_.placed = true;
				}
			}
		}
	};

	for (const auto &plan_ : placedPlans()) {
		mark_placed_(plan_.device, plan_.strip, plan_.first, plan_.count);
	}

	for (int i = 0 ; i < m_rows.size() ; ++i) {
		ui->m_strips_table->item(i, placed_column)->setText(m_rows.at(i).placed ? tr("yes") : tr("no"));
	}
}

/**
 * @brief AddTerminalStripItemDialog::placeRow
 * Place the plan of @a row on @a folio at the point chosen in the
 * dialog (placementPos). The line stands for the whole strip or for
 * one part of it, broken at placement.
 * @param row
 * @param folio
 */
void AddTerminalStripItemDialog::placeRow(const PlanRow &row, Diagram *folio)
{
	if (!folio) {
		return;
	}

	auto *item_ = row.strip.isNull() ? new TerminalStripItem()
									 : new TerminalStripItem(row.strip);
	item_->setDrawStyle(static_cast<TerminalStripLayoutPattern::DrawStyle>(selectedDrawStyle()));
	if (!row.strip.isNull()) {
		item_->setSection(row.first, row.count);
	}
	folio->addItem(item_);
	if (row.strip.isNull()) {
			//A connector drawn as a device : its pin plan
		item_->setDevice(row.device);
	}

	const QPointF pos_{placementPos(folio, item_->planRect(), item_->boundingRect())};
	item_->setPos(pos_);

	folio->project()->undoStack()->push(new AddGraphicsObjectCommand(item_, folio, pos_));
}

/**
 * @brief AddTerminalStripItemDialog::titleValues
 * @param row the plan placed on a sheet
 * @return what each variable of a sheet title reads on that sheet: the
 * strip the plan draws, the plant and the place it belongs to, and the
 * label the list shows for it
 */
QHash<QString, QString> AddTerminalStripItemDialog::titleValues(const PlanRow &row)
{
	QHash<QString, QString> values;
	if (row.strip) {
		values.insert(QStringLiteral("strip"), row.strip->name());
		values.insert(QStringLiteral("installation"), row.strip->installation());
		values.insert(QStringLiteral("location"), row.strip->location());
	} else if (row.device) {
			//A connector drawn as a device: no strip behind it, and
			//the label of the device is what its plan is called
		values.insert(QStringLiteral("strip"),
					  row.device->elementInformations()
					  .value(QStringLiteral("label")).toString());
		values.insert(QStringLiteral("installation"), QString());
		values.insert(QStringLiteral("location"), QString());
	}
	values.insert(QStringLiteral("label"), row.label);
	return values;
}

/**
 * @brief AddTerminalStripItemDialog::setSheetTitle
 * Put the sheet title typed in the dialog on @a folio, with its
 * variables read from @a row, the plan placed on that sheet. Nothing
 * when no title was typed, and no command at all when the sheet
 * already carries this very title.
 * @param folio : the sheet the plan is placed on
 * @param row : the plan placed on it
 */
void AddTerminalStripItemDialog::setSheetTitle(Diagram *folio, const PlanRow &row) const
{
	const QString title = m_sheet_title ? m_sheet_title->title() : QString();
	if (!folio || title.isEmpty()) {
		return;
	}
	const QString sheet_title = TableVariables::resolve(title, titleValues(row));
	const TitleBlockProperties before =
			folio->border_and_titleblock.exportTitleBlock();
	if (before.title == sheet_title) {
		return;
	}
	TitleBlockProperties after = before;
	after.title = sheet_title;
	folio->undoStack().push(new ChangeTitleBlockCommand(folio, before, after));
}

/**
 * @brief AddTerminalStripItemDialog::placementPos
 * @param folio : the folio the plan is placed on
 * @param body : the drawing of the plan itself -- the header and the
 * terminals -- in its own coordinates. It is what the point chosen in
 * the dialog is worked out for: the room the wires and the cables take
 * around it is not the plan, and would put it beside the point chosen.
 * @param bounding : the whole drawing of the plan, wires and cables
 * included, in its own coordinates
 * @return the position of the plan on @a folio: the point chosen in
 * the dialog, with the same room to the drawing area of the folio at
 * every point. A title block at the bottom of the folio is kept clear.
 */
QPointF AddTerminalStripItemDialog::placementPos(Diagram *folio, const QRectF &body, const QRectF &bounding) const
{
	if (!folio) {
		return QPointF();
	}
	const QRectF room_{folio->border_and_titleblock.insideBorderRect()};
	const QRectF title_{folio->border_and_titleblock.titleBlockEdge() == Qt::BottomEdge
						? folio->border_and_titleblock.titleBlockRect() : QRectF()};
	const bool title_below_{title_.isValid() && title_.top() < room_.bottom()};

	qreal x_{room_.left() + placement_gap - body.left()};
	if (m_placement & Qt::AlignRight) {
		x_ = room_.right() - placement_gap - body.right();
	} else if (m_placement & Qt::AlignHCenter) {
		x_ = room_.center().x() - body.center().x();
	}

	qreal y_{room_.top() + placement_gap - body.top()};
	if (m_placement & Qt::AlignBottom) {
		qreal bottom_{room_.bottom() - placement_gap};
		if (title_below_) {
			bottom_ = qMin(bottom_, title_.top() - placement_gap);
			bottom_ -= qMax<qreal>(0, bounding.bottom() - body.bottom());
		}
		y_ = bottom_ - body.bottom();
	} else if (m_placement & Qt::AlignVCenter) {
		y_ = room_.center().y() - body.center().y();
	}

	if (QetSettings::stripPlanKeptOnSheet())
	{
		QRectF sheet_{sheetRoom(folio)};
			//The margin gives way before the plan goes past the edge
		const auto margin_ = [](qreal left_over) {
			return left_over < 0 ? placement_gap
								 : qMin<qreal>(placement_gap, left_over / 2);
		};
		const qreal margin_x_{margin_(sheet_.width() - bounding.width())};
		const qreal margin_y_{margin_(sheet_.height() - bounding.height())};
		sheet_.adjust(margin_x_, margin_y_, -margin_x_, -margin_y_);
			//What is too big for the sheet starts at its top left
		x_ = qMax(qMin(x_, sheet_.right() - bounding.right()),
				  sheet_.left() - bounding.left());
		y_ = qMax(qMin(y_, sheet_.bottom() - bounding.bottom()),
				  sheet_.top() - bounding.top());
	}

	return QPointF(x_, y_);
}

/**
 * @brief AddTerminalStripItemDialog::choosePlacement
 * Ask for the point of the folio the plan is placed at: the nine
 * points of the text alignment dialog. That dialog has no OK, its
 * points are picked and it is closed with Close, so what is picked is
 * read whatever closed it.
 */
void AddTerminalStripItemDialog::choosePlacement()
{
	AlignmentTextDialog dialog(m_placement, this);
	dialog.exec();
	m_placement = dialog.alignment();
}

/**
 * @brief AddTerminalStripItemDialog::updateButtons
 * The place button works on the selected line, or on every line not
 * placed yet when the place all checkbox is checked: it is enabled when
 * there is something to place. A line already placed is not placed
 * twice.
 */
void AddTerminalStripItemDialog::updateButtons()
{
	bool enable_{false};
	if (ui->m_place_all_cb->isChecked())
	{
		for (const auto &row_ : std::as_const(m_rows)) {
			if (!row_.placed) {
				enable_ = true;
				break;
			}
		}
	}
	else
	{
		const int row_{selectedRow()};
		enable_ = row_ >= 0 && !m_rows.at(row_).placed;
	}

	ui->m_place_pb->setEnabled(enable_);
}

/**
 * @brief AddTerminalStripItemDialog::place
 * Place the plan of the selected line on the folio the dialog was opened
 * from, or, when the place all checkbox is checked, every line not
 * placed yet: every part of a broken strip on a new folio of its own.
 * The new folios and the placements of one run are one undo step.
 */
void AddTerminalStripItemDialog::place()
{
	if (!m_diagram || !m_diagram->project()) {
		return;
	}
	auto *project_ = m_diagram->project();
		//A title typed in the dialog goes back with the plan it was
		//typed for, in one step
	const bool titled = !m_sheet_title->title().isEmpty();

	if (ui->m_place_all_cb->isChecked())
	{
		project_->undoStack()->beginMacro(tr("Place the terminal plans"));
		for (const auto &row_ : std::as_const(m_rows)) {
			if (!row_.placed) {
				Diagram *folio_ = addSheet(row_);
				placeRow(row_, folio_);
				setSheetTitle(folio_, row_);
			}
		}
		project_->undoStack()->endMacro();
	}
	else
	{
		const int row_{selectedRow()};
		if (row_ < 0) {
			return;
		}
		if (titled) {
			project_->undoStack()->beginMacro(tr("Place a terminal plan"));
		}
		placeRow(m_rows.at(row_), m_diagram);
		setSheetTitle(m_diagram, m_rows.at(row_));
		if (titled) {
			project_->undoStack()->endMacro();
		}
	}

	accept();
}
