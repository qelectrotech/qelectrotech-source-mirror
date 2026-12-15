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
#include "layersdialog.h"

#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QGraphicsObject>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QShortcut>
#include <QTableWidget>
#include <QToolButton>
#include <QUndoStack>
#include <QVBoxLayout>
#include <dataBase/projectdatabase.h>
#include <diagram.h>
#include <diagramview.h>
#include <drawinglayers/drawinglayers.h>
#include <projectview.h>
#include <qet.h>
#include <qetapp.h>
#include <qetdiagrameditor.h>
#include <qetgraphicsitem/conductortextitem.h>
#include <qetgraphicsitem/crossrefitem.h>
#include <qetgraphicsitem/diagramimageitem.h>
#include <qetgraphicsitem/diagramtextitem.h>
#include <qetgraphicsitem/dynamicelementtextitem.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/independenttextitem.h>
#include <qetgraphicsitem/qetshapeitem.h>
#include <qetgraphicsitem/structureboxitem.h>
#include <qetmessagebox.h>
#include <qetproject.h>
#include <shownkinds.h>
#include <undocommand/deleteqgraphicsitemcommand.h>
#include <undocommand/drawinglayerscommand.h>

namespace
{
	void paintColorButton(QPushButton* button, const QColor& color)
	{
		const QString obj = button->objectName().isEmpty() ?
								QStringLiteral("layerColorBtn") :
								button->objectName();
		if (button->objectName().isEmpty()) button->setObjectName(obj);

		if (color.isValid())
		{
			const QString hex = color.name().toUpper();
			const double  lum = 0.299 * color.red() + 0.587 * color.green()
								+ 0.114 * color.blue();
			const QString text_color = lum > 140 ? QStringLiteral("#000000") :
												   QStringLiteral("#FFFFFF");
			button->setStyleSheet(
				QStringLiteral(
					"#%1 { background-color: %2; color: %3; "
					"font-weight: bold; border: 1px solid #555555; "
					"border-radius: 2px; padding: 2px 6px; }")
					.arg(obj, hex, text_color));
			button->setIcon(QIcon());
			button->setText(hex);
			button->setToolTip(
				hex + QStringLiteral(" (") + QObject::tr("Right-click to reset")
				+ QStringLiteral(")"));
		}
		else
		{
			button->setStyleSheet(
				QStringLiteral(
					"#%1 { background-color: #000000; color: #FFFFFF; "
					"font-weight: bold; border: 1px solid #333333; "
					"border-radius: "
					"2px; padding: 2px 6px; }")
					.arg(obj));
			button->setIcon(QIcon());
			button->setText(QObject::tr("Default"));
			button->setToolTip(
				QObject::tr("Individual element color (default: #000000)"));
		}
	}
} // namespace

using DrawingLayers::Set;

LayersDialog::LayersDialog(QETProject* project, QWidget* parent) :
	QDialog(parent),
	m_project(project),
	m_layers(new QTableWidget(0, 6, this)),
	m_groups(new QListWidget(this)),
	m_members(new QListWidget(this)),
	m_summary(new QLabel(this))
{
	setWindowTitle(tr("Layers"));
	resize(780, 680);
	auto* layout = new QVBoxLayout(this);
	m_summary->setWordWrap(true);
	m_summary->setObjectName(QStringLiteral("layersSummary"));
	m_summary->setText(
		tr("A layer holds lines, shapes, free texts and pictures. "
		   "What is on a layer switched off is hidden on the screen, in print "
		   "and in exports."));
	layout->addWidget(m_summary);

	auto* layers_box	= new QGroupBox(tr("Layers"), this);
	auto* layers_layout = new QHBoxLayout(layers_box);
	auto* layers_vbox	= new QVBoxLayout();

	auto* filter_layout = new QHBoxLayout();
	auto* filter_label	= new QLabel(tr("Filter:"), this);
	m_filter_edit		= new QLineEdit(this);
	m_filter_edit->setObjectName(QStringLiteral("layerFilterEdit"));
	m_filter_edit->setPlaceholderText(tr("Search by name or description..."));
	m_filter_edit->setClearButtonEnabled(true);
	filter_layout->addWidget(filter_label);
	filter_layout->addWidget(m_filter_edit);
	layers_vbox->addLayout(filter_layout);

	m_layers->setObjectName(QStringLiteral("layersTable"));
	m_layers->setColumnCount(6);
	m_layers->setHorizontalHeaderLabels(
		{tr("Layer"),
		 tr("Description"),
		 tr("Color"),
		 tr("Shown"),
		 tr("Print"),
		 tr("Locked")});
	m_layers->verticalHeader()->setVisible(false);
	m_layers->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_layers->setSelectionMode(QAbstractItemView::SingleSelection);
	m_layers->horizontalHeader()->setSectionResizeMode(
		0,
		QHeaderView::ResizeToContents);
	m_layers->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
	m_layers->horizontalHeader()->setSectionResizeMode(
		2,
		QHeaderView::ResizeToContents);
	m_layers->horizontalHeader()->setSectionResizeMode(
		3,
		QHeaderView::ResizeToContents);
	m_layers->horizontalHeader()->setSectionResizeMode(
		4,
		QHeaderView::ResizeToContents);
	m_layers->horizontalHeader()->setSectionResizeMode(
		5,
		QHeaderView::ResizeToContents);
	layers_vbox->addWidget(m_layers, 1);
	layers_layout->addLayout(layers_vbox, 1);

	auto*	   layer_buttons = new QVBoxLayout();
	const auto button =
		[this](QVBoxLayout* column, const QString& text, const char* name)
	{
		auto* b = new QPushButton(text, this);
		b->setObjectName(QLatin1String(name));
		b->setAutoDefault(false);
		column->addWidget(b);
		return b;
	};
	auto* add = button(layer_buttons, tr("Add new layer..."), "layerAdd");
	m_rename_btn =
		button(layer_buttons, tr("Rename layer..."), "layerRename");
	m_remove_btn = button(layer_buttons, tr("Remove layer"), "layerRemove");
	m_put_btn	 = button(layer_buttons, tr("Add to layer"), "layerPut");
	m_take_btn	 = button(layer_buttons, tr("Remove from layer"), "layerTake");
	auto* import_btn = button(layer_buttons, tr("Import..."), "layerImport");
	auto* export_btn = button(layer_buttons, tr("Export..."), "layerExport");
	auto* load_standards_btn =
		button(layer_buttons, tr("Load standard layers"), "layerLoadStandards");
	layer_buttons->addStretch();
	layers_layout->addLayout(layer_buttons);
	layout->addWidget(layers_box, 2);

	m_items_box = new QGroupBox(tr("Elements on selected layer"), this);
	auto* items_layout = new QHBoxLayout(m_items_box);
	m_layer_items	   = new QTableWidget(0, 3, this);
	m_layer_items->setObjectName(QStringLiteral("layerItemsTable"));
	m_layer_items->setHorizontalHeaderLabels(
		{tr("Folio"), tr("Type"), tr("Element / Text")});
	m_layer_items->verticalHeader()->setVisible(false);
	m_layer_items->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_layer_items->setSelectionMode(QAbstractItemView::ExtendedSelection);
	m_layer_items->setEditTriggers(QAbstractItemView::NoEditTriggers);
	m_layer_items->setContextMenuPolicy(Qt::CustomContextMenu);
	m_layer_items->horizontalHeader()->setSectionResizeMode(
		0,
		QHeaderView::ResizeToContents);
	m_layer_items->horizontalHeader()->setSectionResizeMode(
		1,
		QHeaderView::ResizeToContents);
	m_layer_items->horizontalHeader()->setSectionResizeMode(
		2,
		QHeaderView::Stretch);
	items_layout->addWidget(m_layer_items, 1);

	auto* items_buttons = new QVBoxLayout();
	m_items_select_all =
		button(items_buttons, tr("Select all"), "layerItemsSelectAll");
	m_items_show_btn = button(items_buttons, tr("Show"), "layerItemsShow");
	m_items_take_btn = button(
		items_buttons,
		tr("Remove from layer"),
		"layerItemsRemoveFromLayer");
	m_items_delete_btn =
		button(items_buttons, tr("Delete"), "layerItemsDelete");
	items_buttons->addStretch();
	items_layout->addLayout(items_buttons);
	layout->addWidget(m_items_box, 2);

	auto* groups_container = new QWidget(this);
	auto* groups_vbox	   = new QVBoxLayout(groups_container);
	groups_vbox->setContentsMargins(0, 0, 0, 0);
	groups_vbox->setSpacing(4);

	m_groups_toggle = new QToolButton(this);
	m_groups_toggle->setObjectName(QStringLiteral("layerGroupsToggle"));
	m_groups_toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	m_groups_toggle->setArrowType(Qt::RightArrow);
	m_groups_toggle->setText(tr("Layer groups: the layers to show together"));
	m_groups_toggle->setCheckable(true);
	m_groups_toggle->setChecked(false);
	m_groups_toggle->setAutoRaise(true);
	groups_vbox->addWidget(m_groups_toggle, 0, Qt::AlignLeft);

	m_groups_content = new QWidget(this);
	m_groups_content->setObjectName(QStringLiteral("layerGroupsContent"));
	auto* groups_layout = new QHBoxLayout(m_groups_content);
	groups_layout->setContentsMargins(0, 0, 0, 0);
	m_groups->setObjectName(QStringLiteral("layerGroups"));
	m_members->setObjectName(QStringLiteral("layerGroupMembers"));
	groups_layout->addWidget(m_groups, 1);
	groups_layout->addWidget(m_members, 1);
	auto* group_buttons = new QVBoxLayout();
	auto* add_group		= button(group_buttons, tr("Add..."), "groupAdd");
	auto* remove_group	= button(group_buttons, tr("Remove"), "groupRemove");
	auto* show_group =
		button(group_buttons, tr("Show this group"), "groupShow");
	group_buttons->addStretch();
	groups_layout->addLayout(group_buttons);
	m_groups_content->setVisible(false);
	groups_vbox->addWidget(m_groups_content);
	layout->addWidget(groups_container, 0);

	connect(
		m_groups_toggle,
		&QToolButton::toggled,
		this,
		[this](bool expanded)
		{
			m_groups_toggle->setArrowType(
				expanded ? Qt::DownArrow : Qt::RightArrow);
			m_groups_content->setVisible(expanded);
		});

	auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);

	connect(
		m_filter_edit,
		&QLineEdit::textChanged,
		this,
		&LayersDialog::filterLayers);

	connect(
		load_standards_btn,
		&QPushButton::clicked,
		this,
		&LayersDialog::loadStandardLayers);

	connect(
		import_btn,
		&QPushButton::clicked,
		this,
		[this]()
		{
			const QString file = QFileDialog::getOpenFileName(
				this,
				tr("Import layers"),
				QString(),
				tr("Layer files (*.csv *.qetlayers *.xml);;CSV files "
				   "(*.csv);;XML files (*.qetlayers *.xml)"));
			if (! file.isEmpty()) importLayers(file);
		});
	connect(
		export_btn,
		&QPushButton::clicked,
		this,
		[this]()
		{
			const QString file = QFileDialog::getSaveFileName(
				this,
				tr("Export layers"),
				QStringLiteral("layers.csv"),
				tr("CSV files (*.csv);;XML files (*.qetlayers *.xml)"));
			if (! file.isEmpty()) exportLayers(file);
		});

	connect(
		add,
		&QPushButton::clicked,
		this,
		[this]()
		{
			const QString name = QInputDialog::getText(
				this,
				tr("Add a layer"),
				tr("Name of the layer:"));
			if (! name.trimmed().isEmpty() && ! addLayer(name.trimmed()))
				QET::QetMessageBox::warning(
					this,
					tr("Layers"),
					tr("There already is a layer of this name."));
		});
	connect(
		m_rename_btn,
		&QPushButton::clicked,
		this,
		[this]()
		{
			const QString current = currentLayer();
			if (current.isEmpty()) return;
			const QString name = QInputDialog::getText(
				this,
				tr("Rename the layer"),
				tr("Name of the layer:"),
				QLineEdit::Normal,
				current);
			if (! name.trimmed().isEmpty() && name.trimmed() != current
				&& ! renameLayer(current, name.trimmed()))
				QET::QetMessageBox::warning(
					this,
					tr("Layers"),
					tr("There already is a layer of this name."));
		});
	connect(
		m_remove_btn,
		&QPushButton::clicked,
		this,
		[this]()
		{
			const QString current = currentLayer();
			if (current.isEmpty() || ! m_project) return;
			buildFolios();
			int count = 0;
			for (Diagram* folio : m_project->diagrams())
			{
				for (QGraphicsItem* item : folio->items())
				{
					if (DrawingLayers::layerOf(item) == current) ++count;
				}
			}
			if (count > 0)
			{
				const auto answer = QET::QetMessageBox::question(
					this,
					tr("Remove layer"),
					tr("Layer \"%1\" still contains %2 element(s).\n"
					   "Do you really want to remove this layer?\n"
					   "(The elements will remain on the sheet without a "
					   "layer.)")
						.arg(current)
						.arg(count),
					QMessageBox::Yes | QMessageBox::No,
					QMessageBox::No);
				if (answer != QMessageBox::Yes) return;
			}
			removeLayer(current);
		});
	connect(
		m_put_btn,
		&QPushButton::clicked,
		this,
		[this]()
		{
			if (! currentLayer().isEmpty()) putSelectionOnLayer(currentLayer());
		});
	connect(
		m_take_btn,
		&QPushButton::clicked,
		this,
		[this]() { putSelectionOnLayer(QString()); });
	connect(
		m_layers,
		&QTableWidget::itemSelectionChanged,
		this,
		[this]()
		{
			updateButtonStates();
			showLayerItems();
		});
	connect(
		m_layer_items,
		&QTableWidget::cellDoubleClicked,
		this,
		[this](int row, int /*column*/) { navigateToLayerItem(row); });
	connect(
		m_layer_items,
		&QTableWidget::itemSelectionChanged,
		this,
		&LayersDialog::updateLayerItemButtons);
	connect(
		m_items_select_all,
		&QPushButton::clicked,
		m_layer_items,
		&QAbstractItemView::selectAll);
	connect(
		m_items_show_btn,
		&QPushButton::clicked,
		this,
		&LayersDialog::navigateToSelectedLayerItems);
	connect(
		m_items_take_btn,
		&QPushButton::clicked,
		this,
		&LayersDialog::removeSelectedLayerItemsFromLayer);
	connect(
		m_items_delete_btn,
		&QPushButton::clicked,
		this,
		&LayersDialog::deleteSelectedLayerItems);

	auto* select_all_sc = new QShortcut(
		QKeySequence::SelectAll,
		m_layer_items,
		nullptr,
		nullptr,
		Qt::WidgetWithChildrenShortcut);
	connect(
		select_all_sc,
		&QShortcut::activated,
		m_layer_items,
		&QAbstractItemView::selectAll);

	auto* delete_sc = new QShortcut(
		QKeySequence::Delete,
		m_layer_items,
		nullptr,
		nullptr,
		Qt::WidgetWithChildrenShortcut);
	connect(
		delete_sc,
		&QShortcut::activated,
		this,
		&LayersDialog::deleteSelectedLayerItems);

	connect(
		m_layer_items,
		&QWidget::customContextMenuRequested,
		this,
		[this](const QPoint& pos)
		{
			if (auto* item = m_layer_items->itemAt(pos))
			{
				const int row = item->row();
				if (! selectedLayerItemRows().contains(row))
				{
					m_layer_items->selectRow(row);
				}
			}
			const bool has_rows = m_layer_items->rowCount() > 0;
			const bool has_sel	= ! selectedLayerItemRows().isEmpty();
			if (! has_rows) return;

			QMenu menu(this);
			auto* show_action = menu.addAction(tr("Show"));
			show_action->setEnabled(has_sel);
			auto* select_all_action = menu.addAction(tr("Select all"));
			select_all_action->setShortcut(QKeySequence::SelectAll);
			menu.addSeparator();
			auto* remove_layer_action =
				menu.addAction(tr("Remove from layer"));
			remove_layer_action->setEnabled(
				m_items_take_btn && m_items_take_btn->isEnabled());
			auto* delete_action = menu.addAction(tr("Delete"));
			delete_action->setShortcut(QKeySequence::Delete);
			delete_action->setEnabled(
				m_items_delete_btn && m_items_delete_btn->isEnabled());

			QAction* chosen =
				menu.exec(m_layer_items->viewport()->mapToGlobal(pos));
			if (chosen == show_action)
			{
				navigateToSelectedLayerItems();
			}
			else if (chosen == select_all_action)
			{
				m_layer_items->selectAll();
			}
			else if (chosen == remove_layer_action)
			{
				removeSelectedLayerItemsFromLayer();
			}
			else if (chosen == delete_action)
			{
				deleteSelectedLayerItems();
			}
		});
	connect(
		m_layers,
		&QTableWidget::itemChanged,
		this,
		[this](QTableWidgetItem* item)
		{
			if (m_refreshing) return;
			auto* name_item = m_layers->item(item->row(), 0);
			if (! name_item) return;
			const QVariant data = name_item->data(Qt::UserRole);
			const QString  layer_name =
				data.isValid() ? data.toString() : name_item->text();

			if (item->column() == 1)
			{
				setLayerDescription(layer_name, item->text().trimmed());
			}
			else if (item->column() == 3)
			{
				setLayerVisible(layer_name, item->checkState() == Qt::Checked);
			}
			else if (item->column() == 4)
			{
				setLayerPrintable(
					layer_name,
					item->checkState() == Qt::Checked);
			}
			else if (item->column() == 5)
			{
				setLayerLocked(layer_name, item->checkState() == Qt::Checked);
			}
		});
	connect(
		add_group,
		&QPushButton::clicked,
		this,
		[this]()
		{
			const QString name = QInputDialog::getText(
				this,
				tr("Add a layer group"),
				tr("Name of the group:"));
			if (! name.trimmed().isEmpty() && ! addGroup(name.trimmed()))
				QET::QetMessageBox::warning(
					this,
					tr("Layers"),
					tr("There already is a group of this name."));
		});
	connect(
		remove_group,
		&QPushButton::clicked,
		this,
		[this]()
		{
			if (! currentGroup().isEmpty()) removeGroup(currentGroup());
		});
	connect(
		show_group,
		&QPushButton::clicked,
		this,
		[this]()
		{
			if (! currentGroup().isEmpty()) showGroup(currentGroup());
		});
	connect(
		m_groups,
		&QListWidget::currentRowChanged,
		this,
		&LayersDialog::showGroupMembers);
	connect(
		m_members,
		&QListWidget::itemChanged,
		this,
		[this]()
		{
			if (m_refreshing || currentGroup().isEmpty()) return;
			QStringList layers;
			for (int i = 0; i < m_members->count(); ++i)
			{
				if (m_members->item(i)->checkState() == Qt::Checked)
				{
					const QVariant data =
						m_members->item(i)->data(Qt::UserRole);
					layers
						<< (data.isValid() ? data.toString() :
											 m_members->item(i)->text());
				}
			}
			setGroupLayers(currentGroup(), layers);
		});
	if (project)
	{
		connect(project, &QObject::destroyed, this, &QDialog::close);
		connect(
			project->undoStack(),
			&QUndoStack::indexChanged,
			this,
			&LayersDialog::refresh);
	}
	QET::trackDialogGeometry(this);
	refresh();
}

/**
	@brief LayersDialog::buildFolios
	Renaming or removing a layer concerns what is on it on every folio.
*/
void LayersDialog::buildFolios()
{
	if (m_project && m_project->unloadedFolioCount())
	{
		QApplication::setOverrideCursor(Qt::WaitCursor);
		m_project->loadFolios();
		QApplication::restoreOverrideCursor();
	}
}

void LayersDialog::updateButtonStates()
{
	const QString current		= currentLayer();
	const bool	  has_selection = ! current.isEmpty();
	const bool	  fixed			= DrawingLayers::isFixed(current);
	const bool	  can_put = has_selection
							&& (! fixed
								|| current
									   == DrawingLayers::fixedKindName(
										   DrawingLayers::FixedKind::Graphics)
								|| current
									   == DrawingLayers::fixedKindName(
										   DrawingLayers::FixedKind::Pictures)
								|| current
									   == DrawingLayers::fixedKindName(
										   DrawingLayers::FixedKind::
											   InstallationSymbols)
								|| current
									   == DrawingLayers::fixedKindName(
										   DrawingLayers::FixedKind::Building));

	if (m_rename_btn) m_rename_btn->setEnabled(has_selection && ! fixed);
	if (m_remove_btn) m_remove_btn->setEnabled(has_selection && ! fixed);
	if (m_put_btn) m_put_btn->setEnabled(can_put);
}

void LayersDialog::filterLayers(const QString& filter_text)
{
	const QString text = filter_text.trimmed();
	for (int row = 0; row < m_layers->rowCount(); ++row)
	{
		if (text.isEmpty())
		{
			m_layers->setRowHidden(row, false);
			continue;
		}
		auto*		  name_item = m_layers->item(row, 0);
		auto*		  desc_item = m_layers->item(row, 1);
		const QString name		= name_item ? name_item->text() : QString();
		const QString desc		= desc_item ? desc_item->text() : QString();
		const bool	  match		= name.contains(text, Qt::CaseInsensitive)
								  || desc.contains(text, Qt::CaseInsensitive);
		m_layers->setRowHidden(row, ! match);
	}
}

QString LayersDialog::currentLayer() const
{
	const int row = m_layers->currentRow();
	if (row < 0 || ! m_layers->item(row, 0)) return QString();
	const QVariant data = m_layers->item(row, 0)->data(Qt::UserRole);
	return data.isValid() ? data.toString() : m_layers->item(row, 0)->text();
}

QString LayersDialog::currentGroup() const
{
	return m_groups->currentItem() ? m_groups->currentItem()->text() :
									 QString();
}

void LayersDialog::refresh()
{
	if (! m_project) return;
	m_refreshing		= true;
	const QString layer = currentLayer(), group = currentGroup();
	const Set&	  set = m_project->drawingLayers();
	m_layers->setRowCount(int(set.layers.size()));
	for (int row = 0; row < set.layers.size(); ++row)
	{
		const auto& l = set.layers.at(row);

		// Col 0: Name
		auto* name_item = new QTableWidgetItem(l.name);
		name_item->setData(Qt::UserRole, l.name);
		name_item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
		m_layers->setItem(row, 0, name_item);

		// Col 1: Description
		auto* desc_item = new QTableWidgetItem(l.description);
		desc_item->setFlags(
			Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable);
		m_layers->setItem(row, 1, desc_item);

		// Col 2: Color
		auto* color_btn = new QPushButton(this);
		color_btn->setObjectName(
			QStringLiteral("layerColorBtn_%1").arg(l.name));
		paintColorButton(color_btn, l.color);
		color_btn->setContextMenuPolicy(Qt::CustomContextMenu);
		connect(
			color_btn,
			&QPushButton::clicked,
			this,
			[this, layer_name = l.name, color_btn]()
			{ chooseLayerColor(layer_name, color_btn); });
		connect(
			color_btn,
			&QPushButton::customContextMenuRequested,
			this,
			[this, layer_name = l.name, color_btn](const QPoint& pos)
			{
				QMenu menu;
				auto* reset_action =
					menu.addAction(tr("Reset to individual color"));
				auto* choose_action = menu.addAction(tr("Choose color..."));
				auto* selected		= menu.exec(color_btn->mapToGlobal(pos));
				if (selected == reset_action)
				{
					setLayerColor(layer_name, QColor());
				}
				else if (selected == choose_action)
				{
					chooseLayerColor(layer_name, color_btn);
				}
			});
		m_layers->setCellWidget(row, 2, color_btn);

		// Col 3: Shown
		auto* shown = new QTableWidgetItem();
		shown->setFlags(
			Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
		shown->setCheckState(l.visible ? Qt::Checked : Qt::Unchecked);
		m_layers->setItem(row, 3, shown);

		// Col 4: Print
		auto* printable = new QTableWidgetItem();
		printable->setFlags(
			Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
		printable->setCheckState(l.printable ? Qt::Checked : Qt::Unchecked);
		m_layers->setItem(row, 4, printable);

		// Col 5: Locked
		auto* locked = new QTableWidgetItem();
		locked->setFlags(
			Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
		locked->setCheckState(l.locked ? Qt::Checked : Qt::Unchecked);
		m_layers->setItem(row, 5, locked);

		if (l.name == layer) m_layers->setCurrentCell(row, 0);
	}
	m_groups->clear();
	for (const auto& g : set.groups)
	{
		m_groups->addItem(g.name);
		if (g.name == group) m_groups->setCurrentRow(m_groups->count() - 1);
	}
	m_refreshing = false;
	showGroupMembers();
	updateButtonStates();
	showLayerItems();
	if (m_filter_edit && ! m_filter_edit->text().isEmpty())
	{
		filterLayers(m_filter_edit->text());
	}
}

void LayersDialog::showLayerItems()
{
	if (! m_layer_items || ! m_items_box) return;
	m_layer_items->setRowCount(0);
	m_item_entries.clear();

	const QString layer = currentLayer();
	if (! m_project || layer.isEmpty())
	{
		m_items_box->setTitle(tr("Elements on selected layer"));
		return;
	}

	const DrawingLayers::FixedKind fk	  = DrawingLayers::fixedKindOf(layer);
	const QString				   desc	  = m_project->drawingLayers().description(layer);
	const QString				   header = desc.isEmpty() ?
												layer :
												QStringLiteral("%1 - %2").arg(layer, desc);

	auto addRow = [this](
					  Diagram*		   folio,
					  QGraphicsObject* obj,
					  const QString&   folio_label,
					  const QString&   type_label,
					  const QString&   detail)
	{
		const int row = m_layer_items->rowCount();
		m_layer_items->insertRow(row);
		m_layer_items->setItem(row, 0, new QTableWidgetItem(folio_label));
		m_layer_items->setItem(row, 1, new QTableWidgetItem(type_label));
		m_layer_items->setItem(row, 2, new QTableWidgetItem(detail));
		m_item_entries.append({folio, obj});
	};

	int folio_index = 0;
	for (Diagram* folio : m_project->diagrams())
	{
		++folio_index;
		const QString folio_title = folio->title().trimmed();
		const QString folio_label =
			folio_title.isEmpty() ?
				tr("Folio %1").arg(folio_index) :
				QStringLiteral("%1 - %2").arg(folio_index).arg(folio_title);

		if (fk == DrawingLayers::FixedKind::FrameAndTitleBlock)
		{
			addRow(
				folio,
				nullptr,
				folio_label,
				tr("Frame and title block"),
				folio_title.isEmpty() ? tr("Sheet border") : folio_title);
			continue;
		}

		for (QGraphicsItem* item : folio->items())
		{
			bool		  matched		 = false;
			const QString explicit_layer = DrawingLayers::layerOf(item);

			if (! explicit_layer.isEmpty())
			{
				if (explicit_layer == layer
					|| (fk != DrawingLayers::FixedKind::None
						&& DrawingLayers::fixedKindOf(explicit_layer) == fk))
				{
					matched = true;
				}
			}
			else
			{
				const QVariant val = item->data(ShownKinds::data_key);
				if (val.isValid())
				{
					const int kind = val.toInt();
					if ((kind == ShownKinds::WireNumbers
						 && fk == DrawingLayers::FixedKind::WireNumbers)
						|| (kind == ShownKinds::SymbolTexts
							&& fk == DrawingLayers::FixedKind::SymbolTexts)
						|| (kind == ShownKinds::CrossReferences
							&& fk == DrawingLayers::FixedKind::CrossReferences))
					{
						matched = true;
					}
				}
			}

			if (! matched) continue;

			QString type_label;
			QString detail;

			if (auto* box = qgraphicsitem_cast<StructureBoxItem*>(item))
			{
				type_label = tr("Structure box");
				detail	   = box->structureId();
				if (detail.isEmpty()) detail = tr("Structure box");
			}
			else if (auto* shape = qgraphicsitem_cast<QetShapeItem*>(item))
			{
				switch (shape->shapeType())
				{
				case QetShapeItem::Line: type_label = tr("Line"); break;
				case QetShapeItem::Rectangle:
					type_label = tr("Rectangle");
					break;
				case QetShapeItem::Ellipse: type_label = tr("Ellipse"); break;
				case QetShapeItem::Polygon: type_label = tr("Polygon"); break;
				case QetShapeItem::Path: type_label = tr("Path"); break;
				default: type_label = tr("Shape"); break;
				}
				const QPointF pos = shape->scenePos();
				detail = QStringLiteral("(%1, %2)")
							 .arg(qRound(pos.x()))
							 .arg(qRound(pos.y()));
			}
			else if (auto* text = qgraphicsitem_cast<IndependentTextItem*>(item))
			{
				type_label = tr("Free text");
				detail	   = text->toPlainText().simplified();
			}
			else if (auto* img = qgraphicsitem_cast<DiagramImageItem*>(item))
			{
				type_label = tr("Picture");
				const QPixmap pm = img->pixmap();
				detail = QStringLiteral("%1 x %2 px")
							 .arg(pm.width())
							 .arg(pm.height());
			}
			else if (
				auto* dyn = qgraphicsitem_cast<DynamicElementTextItem*>(item))
			{
				type_label		  = tr("Symbol text");
				const QString txt = dyn->toPlainText().simplified();
				QString		  parent_label;
				if (Element* el = dyn->parentElement())
				{
					parent_label =
						el->elementInformations()[QStringLiteral("label")]
							.toString()
							.trimmed();
				}
				if (! parent_label.isEmpty() && parent_label != txt)
					detail = QStringLiteral("%1: %2").arg(parent_label, txt);
				else
					detail = txt;
			}
			else if (auto* ct = qgraphicsitem_cast<ConductorTextItem*>(item))
			{
				type_label = tr("Wire number");
				detail	   = ct->toPlainText().simplified();
			}
			else if (auto* xref = qgraphicsitem_cast<CrossRefItem*>(item))
			{
				type_label = tr("Cross-reference");
				Element* el = qgraphicsitem_cast<Element*>(xref->parentItem());
				if (! el)
				{
					if (auto* dyn_parent =
							qgraphicsitem_cast<DynamicElementTextItem*>(
								xref->parentItem()))
						el = dyn_parent->parentElement();
				}
				if (el)
				{
					detail = el->elementInformations()[QStringLiteral("label")]
								 .toString()
								 .trimmed();
				}
				if (detail.isEmpty()) detail = tr("Cross-reference");
			}
			else if (auto* el = qgraphicsitem_cast<Element*>(item))
			{
				type_label = tr("Symbol");
				detail = el->elementInformations()[QStringLiteral("label")]
							 .toString()
							 .trimmed();
				if (detail.isEmpty()) detail = el->name();
			}
			else if (auto* dt = dynamic_cast<DiagramTextItem*>(item))
			{
				type_label = tr("Text");
				detail	   = dt->toPlainText().simplified();
			}
			else
			{
				type_label = tr("Element");
			}

			addRow(
				folio,
				item->toGraphicsObject(),
				folio_label,
				type_label,
				detail);
		}
	}

	m_items_box->setTitle(
		tr("Elements on layer \"%1\" (%2)")
			.arg(header, QString::number(m_layer_items->rowCount())));
	updateLayerItemButtons();
}

QList<int> LayersDialog::selectedLayerItemRows() const
{
	QList<int> rows;
	if (! m_layer_items || ! m_layer_items->selectionModel()) return rows;
	const auto indexes = m_layer_items->selectionModel()->selectedRows();
	rows.reserve(indexes.size());
	for (const QModelIndex& idx : indexes) rows.append(idx.row());
	std::sort(rows.begin(), rows.end());
	return rows;
}

void LayersDialog::updateLayerItemButtons()
{
	const bool has_rows = m_layer_items && m_layer_items->rowCount() > 0;
	const auto rows		= selectedLayerItemRows();
	const bool has_sel	= ! rows.isEmpty();

	bool any_layer_item = false;
	bool any_deletable	= false;
	for (int row : rows)
	{
		if (row < 0 || row >= m_item_entries.size()) continue;
		const auto& entry = m_item_entries.at(row);
		if (! entry.folio || ! entry.item || entry.item->scene() != entry.folio)
			continue;
		if (DrawingLayers::canBeOnLayer(entry.item))
		{
			any_layer_item = true;
			if (! entry.folio->isReadOnly()) any_deletable = true;
		}
	}

	if (m_items_select_all) m_items_select_all->setEnabled(has_rows);
	if (m_items_show_btn) m_items_show_btn->setEnabled(has_sel);
	if (m_items_take_btn) m_items_take_btn->setEnabled(any_layer_item);
	if (m_items_delete_btn) m_items_delete_btn->setEnabled(any_deletable);
}

void LayersDialog::navigateToLayerItem(int row)
{
	if (row < 0 || row >= m_item_entries.size()) return;
	const LayerItemEntry& entry = m_item_entries.at(row);
	if (! entry.folio) return;

	if (auto* editor = qobject_cast<QETDiagramEditor*>(parentWidget()))
	{
		if (ProjectView* view = editor->currentProjectView())
		{
			view->showDiagram(entry.folio);
			if (entry.item && entry.item->scene() == entry.folio)
			{
				entry.folio->clearSelection();
				if (entry.item->flags() & QGraphicsItem::ItemIsSelectable)
					entry.item->setSelected(true);
				if (DiagramView* dv = view->currentDiagram())
					dv->centerOn(entry.item);
			}
		}
	}
}

void LayersDialog::navigateToSelectedLayerItems()
{
	const auto rows = selectedLayerItemRows();
	if (rows.isEmpty()) return;
	if (rows.size() == 1)
	{
		navigateToLayerItem(rows.first());
		return;
	}

	Diagram*		 first_folio = nullptr;
	QGraphicsObject* first_item	 = nullptr;
	for (int row : rows)
	{
		if (row < 0 || row >= m_item_entries.size()) continue;
		const auto& entry = m_item_entries.at(row);
		if (! entry.folio) continue;
		if (! first_folio) first_folio = entry.folio;
		if (entry.folio == first_folio && entry.item && ! first_item)
			first_item = entry.item;
	}
	if (! first_folio) return;

	if (auto* editor = qobject_cast<QETDiagramEditor*>(parentWidget()))
	{
		if (ProjectView* view = editor->currentProjectView())
		{
			view->showDiagram(first_folio);
			first_folio->clearSelection();
			for (int row : rows)
			{
				if (row < 0 || row >= m_item_entries.size()) continue;
				const auto& entry = m_item_entries.at(row);
				if (entry.folio == first_folio && entry.item
					&& entry.item->scene() == first_folio
					&& (entry.item->flags() & QGraphicsItem::ItemIsSelectable))
				{
					entry.item->setSelected(true);
				}
			}
			if (first_item)
			{
				if (DiagramView* dv = view->currentDiagram())
					dv->centerOn(first_item);
			}
		}
	}
}

void LayersDialog::removeSelectedLayerItemsFromLayer()
{
	if (! m_project) return;
	QHash<QGraphicsObject*, QString> items;
	for (int row : selectedLayerItemRows())
	{
		if (row < 0 || row >= m_item_entries.size()) continue;
		const auto& entry = m_item_entries.at(row);
		if (entry.item && entry.folio && entry.item->scene() == entry.folio
			&& DrawingLayers::canBeOnLayer(entry.item))
		{
			items.insert(entry.item, QString());
		}
	}
	if (items.isEmpty()) return;
	m_project->undoStack()->push(
		new DrawingLayersCommand(m_project, m_project->drawingLayers(), items));
}

void LayersDialog::deleteSelectedLayerItems()
{
	if (! m_project) return;
	QHash<Diagram*, DiagramContent> per_folio;
	for (int row : selectedLayerItemRows())
	{
		if (row < 0 || row >= m_item_entries.size()) continue;
		const auto& entry = m_item_entries.at(row);
		if (! entry.folio || entry.folio->isReadOnly() || ! entry.item
			|| entry.item->scene() != entry.folio)
			continue;

		DiagramContent& dc = per_folio[entry.folio];
		if (auto* el = qgraphicsitem_cast<Element*>(entry.item.data()))
		{
			if (! dc.m_elements.contains(el)) dc.m_elements.append(el);
		}
		else if (
			auto* iti =
				qgraphicsitem_cast<IndependentTextItem*>(entry.item.data()))
		{
			dc.m_text_fields.insert(iti);
		}
		else if (
			auto* img =
				qgraphicsitem_cast<DiagramImageItem*>(entry.item.data()))
		{
			dc.m_images.insert(img);
		}
		else if (auto* shape = dynamic_cast<QetShapeItem*>(entry.item.data()))
		{
			dc.m_shapes.insert(shape);
		}
		else if (
			auto* deti =
				qgraphicsitem_cast<DynamicElementTextItem*>(entry.item.data()))
		{
			dc.m_element_texts.insert(deti);
		}
	}

	QList<QPair<Diagram*, DiagramContent>> valid;
	for (auto it = per_folio.begin(); it != per_folio.end(); ++it)
	{
		if (it.value().count() > 0
			&& ! DeleteQGraphicsItemCommand::hasNonDeletableTerminal(
				it.value()))
		{
			valid.append({it.key(), it.value()});
		}
	}
	if (valid.isEmpty()) return;

	if (valid.size() == 1)
	{
		m_project->undoStack()->push(new DeleteQGraphicsItemCommand(
			valid.first().first,
			valid.first().second));
	}
	else
	{
		auto* macro = new QUndoCommand(tr("Delete selected layer elements"));
		for (const auto& pair : valid)
		{
			new DeleteQGraphicsItemCommand(pair.first, pair.second, macro);
		}
		m_project->undoStack()->push(macro);
	}
}

void LayersDialog::showGroupMembers()
{
	if (m_refreshing || ! m_project) return;
	m_refreshing = true;
	m_members->clear();
	const QString name = currentGroup();
	if (! name.isEmpty())
	{
		QStringList in_group;
		for (const auto& g : m_project->drawingLayers().groups)
			if (g.name == name) in_group = g.layers;
		for (const auto& layer : m_project->drawingLayers().layers)
		{
			const QString display_name =
				layer.isFixed() ?
					DrawingLayers::fixedKindDisplayName(layer.fixed_kind) :
					layer.name;
			auto* item = new QListWidgetItem(display_name, m_members);
			item->setData(Qt::UserRole, layer.name);
			item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
			item->setCheckState(
				in_group.contains(layer.name) ? Qt::Checked : Qt::Unchecked);
		}
	}
	m_refreshing = false;
}

bool LayersDialog::addLayer(const QString& name, const QString& description)
{
	if (! m_project || name.isEmpty() || DrawingLayers::isFixed(name)
		|| m_project->drawingLayers().contains(name))
		return false;
	Set set = m_project->drawingLayers();
	set.layers.append(
		{name, description, true, true, false, DrawingLayers::FixedKind::None});
	m_project->undoStack()->push(new DrawingLayersCommand(m_project, set));
	return true;
}

bool LayersDialog::renameLayer(const QString& name, const QString& new_name)
{
	if (! m_project || new_name.isEmpty() || DrawingLayers::isFixed(name)
		|| DrawingLayers::isFixed(new_name)
		|| m_project->drawingLayers().contains(new_name))
		return false;
	buildFolios();
	Set set = m_project->drawingLayers();
	for (auto& layer : set.layers)
		if (layer.name == name) layer.name = new_name;
	for (auto& group : set.groups)
		group.layers.replaceInStrings(
			QRegularExpression(
				QStringLiteral("^") + QRegularExpression::escape(name)
				+ QStringLiteral("$")),
			new_name);
	QHash<QGraphicsObject*, QString> items;
	for (Diagram* folio : m_project->diagrams())
		for (QGraphicsItem* item : folio->items())
			if (DrawingLayers::layerOf(item) == name
				&& item->toGraphicsObject())
				items.insert(item->toGraphicsObject(), new_name);
	m_project->undoStack()->push(
		new DrawingLayersCommand(m_project, set, items));
	return true;
}

/**
	@brief LayersDialog::removeLayer
	What is on it stays on the folios, on no layer.
*/
void LayersDialog::removeLayer(const QString& name)
{
	if (! m_project || DrawingLayers::isFixed(name)) return;
	buildFolios();
	Set set = m_project->drawingLayers();
	set.layers.erase(
		std::remove_if(
			set.layers.begin(),
			set.layers.end(),
			[&name](const DrawingLayers::Layer& layer)
			{ return layer.name == name; }),
		set.layers.end());
	for (auto& group : set.groups) group.layers.removeAll(name);
	QHash<QGraphicsObject*, QString> items;
	for (Diagram* folio : m_project->diagrams())
		for (QGraphicsItem* item : folio->items())
			if (DrawingLayers::layerOf(item) == name
				&& item->toGraphicsObject())
				items.insert(item->toGraphicsObject(), QString());
	m_project->undoStack()->push(
		new DrawingLayersCommand(m_project, set, items));
}

void LayersDialog::setLayerVisible(const QString& name, bool visible)
{
	if (! m_project) return;
	Set set = m_project->drawingLayers();
	for (auto& layer : set.layers)
		if (layer.name == name) layer.visible = visible;
	if (set != m_project->drawingLayers())
		m_project->undoStack()->push(new DrawingLayersCommand(m_project, set));
}

void LayersDialog::setLayerPrintable(const QString& name, bool printable)
{
	if (! m_project) return;
	Set set = m_project->drawingLayers();
	for (auto& layer : set.layers)
		if (layer.name == name) layer.printable = printable;
	if (set != m_project->drawingLayers())
		m_project->undoStack()->push(new DrawingLayersCommand(m_project, set));
}

void LayersDialog::setLayerLocked(const QString& name, bool locked)
{
	if (! m_project) return;
	Set set = m_project->drawingLayers();
	for (auto& layer : set.layers)
		if (layer.name == name) layer.locked = locked;
	if (set != m_project->drawingLayers())
		m_project->undoStack()->push(new DrawingLayersCommand(m_project, set));
}

void LayersDialog::setLayerColor(const QString& name, const QColor& color)
{
	if (! m_project) return;
	Set set = m_project->drawingLayers();
	set.setColor(name, color);
	if (set != m_project->drawingLayers())
		m_project->undoStack()->push(new DrawingLayersCommand(m_project, set));
}

void LayersDialog::chooseLayerColor(const QString& name, QWidget* /*button*/)
{
	if (! m_project) return;
	const QColor current_color = m_project->drawingLayers().color(name);
	const QColor chosen		   = QColorDialog::getColor(
		current_color.isValid() ? current_color : Qt::black,
		this,
		tr("Choose layer color"),
		QColorDialog::ShowAlphaChannel);
	if (chosen.isValid()) { setLayerColor(name, chosen); }
}

void LayersDialog::setLayerDescription(
	const QString& name, const QString& description)
{
	if (! m_project) return;
	Set set = m_project->drawingLayers();
	for (auto& layer : set.layers)
		if (layer.name == name) layer.description = description;
	if (set != m_project->drawingLayers())
		m_project->undoStack()->push(new DrawingLayersCommand(m_project, set));
}

/**
	@brief LayersDialog::putSelectionOnLayer
	@param folio : the folio whose selection it is; by default, the one the
	editor shows
	@return how many items were put on it. Symbols and wires selected with
	them are left as they are.
*/
int LayersDialog::putSelectionOnLayer(const QString& layer, Diagram* folio)
{
	const bool is_fixed = DrawingLayers::isFixed(layer)
						  && layer
								 != DrawingLayers::fixedKindName(
									 DrawingLayers::FixedKind::Graphics)
						  && layer
								 != DrawingLayers::fixedKindName(
									 DrawingLayers::FixedKind::Pictures)
						  && layer
								 != DrawingLayers::fixedKindName(
									 DrawingLayers::FixedKind::
										 InstallationSymbols)
						  && layer
								 != DrawingLayers::fixedKindName(
									 DrawingLayers::FixedKind::Building);
	if (! m_project || is_fixed) return 0;
	if (! folio)
	{
		if (auto* editor = qobject_cast<QETDiagramEditor*>(parentWidget()))
			if (ProjectView* view = editor->currentProjectView())
				if (DiagramView* diagram_view = view->currentDiagram())
					folio = diagram_view->diagram();
	}
	if (! folio || folio->project() != m_project) return 0;
	QHash<QGraphicsObject*, QString> items;
	for (QGraphicsItem* item : folio->selectedItems())
		if (DrawingLayers::canBeOnLayer(item) && item->toGraphicsObject())
			items.insert(item->toGraphicsObject(), layer);
	if (items.isEmpty()) return 0;
	m_project->undoStack()->push(
		new DrawingLayersCommand(m_project, m_project->drawingLayers(), items));
	return int(items.size());
}

bool LayersDialog::addGroup(const QString& name)
{
	if (! m_project || name.isEmpty()) return false;
	Set set = m_project->drawingLayers();
	for (const auto& group : set.groups)
		if (group.name == name) return false;
	set.groups.append({name, {}});
	m_project->undoStack()->push(new DrawingLayersCommand(m_project, set));
	return true;
}

void LayersDialog::removeGroup(const QString& name)
{
	if (! m_project) return;
	Set set = m_project->drawingLayers();
	set.groups.erase(
		std::remove_if(
			set.groups.begin(),
			set.groups.end(),
			[&name](const DrawingLayers::Group& group)
			{ return group.name == name; }),
		set.groups.end());
	m_project->undoStack()->push(new DrawingLayersCommand(m_project, set));
}

void LayersDialog::setGroupLayers(
	const QString& name, const QStringList& layers)
{
	if (! m_project) return;
	Set set = m_project->drawingLayers();
	for (auto& group : set.groups)
		if (group.name == name) group.layers = layers;
	if (set != m_project->drawingLayers())
		m_project->undoStack()->push(new DrawingLayersCommand(m_project, set));
}

/**
	@brief LayersDialog::showGroup
	The layers of the group on, the others off.
*/
void LayersDialog::showGroup(const QString& name)
{
	if (! m_project) return;
	for (const auto& group : m_project->drawingLayers().groups)
	{
		if (group.name != name) continue;
		const Set set = m_project->drawingLayers().showing(group);
		if (set != m_project->drawingLayers())
			m_project->undoStack()->push(
				new DrawingLayersCommand(m_project, set));
		return;
	}
}

bool LayersDialog::exportLayers(const QString& file_path)
{
	if (! m_project || file_path.isEmpty()) return false;
	QFile f(file_path);
	if (! f.open(QIODevice::WriteOnly | QIODevice::Text))
	{
		QET::QetMessageBox::critical(
			this,
			tr("Export layers"),
			tr("Unable to open file for writing: %1").arg(file_path));
		return false;
	}
	if (file_path.endsWith(QStringLiteral(".xml"), Qt::CaseInsensitive)
		|| file_path.endsWith(
			QStringLiteral(".qetlayers"),
			Qt::CaseInsensitive))
	{
		f.write(DrawingLayers::exportToXml(m_project->drawingLayers()));
	}
	else
	{
		f.write(
			DrawingLayers::exportToCsv(m_project->drawingLayers()).toUtf8());
	}
	f.close();
	QET::QetMessageBox::information(
		this,
		tr("Export layers"),
		tr("Layers exported successfully."));
	return true;
}

bool LayersDialog::importLayers(const QString& file_path)
{
	if (! m_project || file_path.isEmpty()) return false;
	QFile f(file_path);
	if (! f.open(QIODevice::ReadOnly))
	{
		QET::QetMessageBox::critical(
			this,
			tr("Import layers"),
			tr("Unable to open file for reading: %1").arg(file_path));
		return false;
	}
	const QByteArray data = f.readAll();
	f.close();

	Set	 set   = m_project->drawingLayers();
	int	 count = 0;
	bool ok	   = false;
	if (file_path.endsWith(QStringLiteral(".xml"), Qt::CaseInsensitive)
		|| file_path.endsWith(
			QStringLiteral(".qetlayers"),
			Qt::CaseInsensitive))
	{
		ok = DrawingLayers::importFromXml(set, data, &count);
	}
	else
	{
		ok = DrawingLayers::importFromCsv(set, QString::fromUtf8(data), &count);
	}
	if (! ok || count == 0)
	{
		QET::QetMessageBox::warning(
			this,
			tr("Import layers"),
			tr("No valid layers found in file."));
		return false;
	}
	m_project->undoStack()->push(new DrawingLayersCommand(m_project, set));
	QET::QetMessageBox::information(
		this,
		tr("Import layers"),
		tr("Successfully imported %1 layers.").arg(count));
	return true;
}

void LayersDialog::loadStandardLayers()
{
	if (! m_project) return;
	Set set = m_project->drawingLayers();
	DrawingLayers::loadStandardPresets(set);
	if (set != m_project->drawingLayers())
	{
		m_project->undoStack()->push(new DrawingLayersCommand(m_project, set));
	}
}

QString LayersDialog::resolveMissingLayer(
	QETProject* project, const QString& layer_name, QWidget* parent)
{
	const QString clean = layer_name.trimmed();
	if (! project || clean.isEmpty()) return QString();
	if (project->drawingLayers().contains(clean)) return clean;

	DrawingLayers::Set set = project->drawingLayers();

	// Non-interactive mode (CLI / unit tests) never pops up modal dialogs
	if (QET::QetMessageBox::isNonInteractive())
	{
		switch (set.missing_layer_policy)
		{
		case DrawingLayers::MissingLayerPolicy::UseExisting:
			return set.missing_layer_fallback;
		case DrawingLayers::MissingLayerPolicy::NoLayer: return QString();
		case DrawingLayers::MissingLayerPolicy::AutoCreate:
		case DrawingLayers::MissingLayerPolicy::Ask:
		default:
			if (DrawingLayers::ensureLayer(set, clean, true))
				project->setDrawingLayers(set);
			return clean;
		}
	}

	switch (set.missing_layer_policy)
	{
	case DrawingLayers::MissingLayerPolicy::AutoCreate:
		if (DrawingLayers::ensureLayer(set, clean, true))
			project->setDrawingLayers(set);
		return clean;
	case DrawingLayers::MissingLayerPolicy::UseExisting:
		return set.missing_layer_fallback;
	case DrawingLayers::MissingLayerPolicy::NoLayer: return QString();
	case DrawingLayers::MissingLayerPolicy::Ask: break;
	}

	QDialog dialog(parent ? parent : QApplication::activeWindow());
	dialog.setWindowTitle(tr("Unknown layer"));
	auto* vbox = new QVBoxLayout(&dialog);

	auto* msg = new QLabel(
		tr("The symbol uses layer \"%1\", which does not exist in this project yet.\n"
		   "How would you like to proceed?")
			.arg(clean),
		&dialog);
	msg->setWordWrap(true);
	vbox->addWidget(msg);

	auto* create_rb =
		new QRadioButton(tr("Create new layer \"%1\"").arg(clean), &dialog);
	create_rb->setChecked(true);
	vbox->addWidget(create_rb);

	auto* desc_row = new QHBoxLayout();
	desc_row->setContentsMargins(24, 0, 0, 4);
	auto* desc_label = new QLabel(tr("Description:"), &dialog);
	auto* desc_edit	 = new QLineEdit(&dialog);
	desc_edit->setPlaceholderText(tr("Optional (e.g. Klimatechnik)"));
	desc_row->addWidget(desc_label);
	desc_row->addWidget(desc_edit, 1);
	vbox->addLayout(desc_row);

	auto* existing_rb =
		new QRadioButton(tr("Assign to existing layer:"), &dialog);
	vbox->addWidget(existing_rb);

	auto* existing_row = new QHBoxLayout();
	existing_row->setContentsMargins(24, 0, 0, 4);
	auto* existing_cb = new QComboBox(&dialog);
	for (const auto& choice : DrawingLayers::availableLayerChoices(set))
	{
		const DrawingLayers::FixedKind fk =
			DrawingLayers::fixedKindOf(choice.first);
		if (fk == DrawingLayers::FixedKind::FrameAndTitleBlock
			|| fk == DrawingLayers::FixedKind::WireNumbers
			|| fk == DrawingLayers::FixedKind::SymbolTexts
			|| fk == DrawingLayers::FixedKind::CrossReferences)
		{
			continue;
		}
		const QString label =
			choice.second.isEmpty() ?
				choice.first :
				QStringLiteral("%1 - %2").arg(choice.first, choice.second);
		existing_cb->addItem(label, choice.first);
	}
	existing_cb->setEnabled(false);
	existing_row->addWidget(existing_cb, 1);
	vbox->addLayout(existing_row);

	auto* none_rb =
		new QRadioButton(tr("Place without a layer (default)"), &dialog);
	vbox->addWidget(none_rb);

	QObject::connect(
		create_rb,
		&QRadioButton::toggled,
		desc_edit,
		&QWidget::setEnabled);
	QObject::connect(
		create_rb,
		&QRadioButton::toggled,
		desc_label,
		&QWidget::setEnabled);
	QObject::connect(
		existing_rb,
		&QRadioButton::toggled,
		existing_cb,
		&QWidget::setEnabled);

	vbox->addSpacing(6);
	auto* remember_cb = new QCheckBox(
		tr("Use this choice as default for further unknown layers in this "
		   "project (do not ask again)"),
		&dialog);
	remember_cb->setToolTip(
		tr("You can re-enable this prompt anytime in Project > Properties."));
	vbox->addWidget(remember_cb);

	auto* buttons = new QDialogButtonBox(
		QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
		&dialog);
	QObject::connect(
		buttons,
		&QDialogButtonBox::accepted,
		&dialog,
		&QDialog::accept);
	QObject::connect(
		buttons,
		&QDialogButtonBox::rejected,
		&dialog,
		&QDialog::reject);
	vbox->addWidget(buttons);

	if (dialog.exec() != QDialog::Accepted) return QString();

	QString resolved;
	if (create_rb->isChecked())
	{
		const QString desc = desc_edit->text().trimmed();
		set.layers.append(
			{clean, desc, true, true, false, DrawingLayers::FixedKind::None});
		if (remember_cb->isChecked())
		{
			set.missing_layer_policy =
				DrawingLayers::MissingLayerPolicy::AutoCreate;
			set.missing_layer_fallback.clear();
		}
		project->setDrawingLayers(set);
		resolved = clean;
	}
	else if (existing_rb->isChecked())
	{
		resolved = existing_cb->currentData().toString();
		if (remember_cb->isChecked())
		{
			set.missing_layer_policy =
				DrawingLayers::MissingLayerPolicy::UseExisting;
			set.missing_layer_fallback = resolved;
			project->setDrawingLayers(set);
		}
	}
	else
	{
		resolved = QString();
		if (remember_cb->isChecked())
		{
			set.missing_layer_policy =
				DrawingLayers::MissingLayerPolicy::NoLayer;
			set.missing_layer_fallback.clear();
			project->setDrawingLayers(set);
		}
	}
	return resolved;
}

// ============================================================================
// StandardLayersDialog
// ============================================================================

StandardLayersDialog::StandardLayersDialog(QWidget* parent) :
	QDialog(parent),
	m_layers_list(DrawingLayers::standardPresetSet().layers),
	m_reset_to_builtin(! DrawingLayers::hasCustomStandardPresetLayers())
{
	setWindowTitle(tr("Define standard layers"));
	setMinimumSize(680, 460);

	auto* layout = new QVBoxLayout(this);
	auto* hint	 = new QLabel(
		tr("Define standard layers. These layers are loaded by "
		   "\"Load standard layers\" and can be added automatically when "
		   "creating new projects."),
		this);
	hint->setWordWrap(true);
	layout->addWidget(hint);

	auto* layers_box	= new QGroupBox(tr("Define standard layers"), this);
	auto* layers_layout = new QHBoxLayout(layers_box);
	auto* layers_vbox	= new QVBoxLayout();

	auto* filter_layout = new QHBoxLayout();
	filter_layout->addWidget(new QLabel(tr("Filter:"), this));
	m_filter_edit = new QLineEdit(this);
	m_filter_edit->setObjectName(QStringLiteral("standardLayerFilterEdit"));
	m_filter_edit->setPlaceholderText(tr("Search by name or description..."));
	m_filter_edit->setClearButtonEnabled(true);
	filter_layout->addWidget(m_filter_edit, 1);
	layers_vbox->addLayout(filter_layout);

	m_table = new QTableWidget(0, 6, this);
	m_table->setObjectName(QStringLiteral("standardLayersTable"));
	m_table->setHorizontalHeaderLabels(
		{tr("Layer"),
		 tr("Description"),
		 tr("Color"),
		 tr("Show"),
		 tr("Print"),
		 tr("Locked")});
	m_table->verticalHeader()->setVisible(false);
	m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_table->setSelectionMode(QAbstractItemView::SingleSelection);
	m_table->horizontalHeader()->setSectionResizeMode(
		0,
		QHeaderView::ResizeToContents);
	m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
	m_table->horizontalHeader()->setSectionResizeMode(
		2,
		QHeaderView::ResizeToContents);
	m_table->horizontalHeader()->setSectionResizeMode(
		3,
		QHeaderView::ResizeToContents);
	m_table->horizontalHeader()->setSectionResizeMode(
		4,
		QHeaderView::ResizeToContents);
	m_table->horizontalHeader()->setSectionResizeMode(
		5,
		QHeaderView::ResizeToContents);
	layers_vbox->addWidget(m_table, 1);
	layers_layout->addLayout(layers_vbox, 1);

	auto*	   btn_col = new QVBoxLayout();
	const auto button  =
		[this](QVBoxLayout* column, const QString& text, const char* name)
	{
		auto* b = new QPushButton(text, this);
		b->setObjectName(QLatin1String(name));
		b->setAutoDefault(false);
		column->addWidget(b);
		return b;
	};
	auto* add_btn = button(btn_col, tr("Add new layer..."), "stdLayerAdd");
	m_rename_btn  = button(btn_col, tr("Rename layer..."), "stdLayerRename");
	m_remove_btn  = button(btn_col, tr("Remove layer"), "stdLayerRemove");
	auto* import_btn = button(btn_col, tr("Import..."), "stdLayerImport");
	auto* export_btn = button(btn_col, tr("Export..."), "stdLayerExport");
	auto* reset_btn =
		button(btn_col, tr("Reset to defaults"), "stdLayerResetDefaults");
	btn_col->addStretch();
	layers_layout->addLayout(btn_col);
	layout->addWidget(layers_box, 1);

	auto* footnote = new QLabel(
		tr("* Standard layers cannot be renamed or removed."),
		this);
	footnote->setObjectName(QStringLiteral("standardLayersFootnote"));
	footnote->setWordWrap(true);
	layout->addWidget(footnote);

	auto* buttons = new QDialogButtonBox(
		QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
		this);
	connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
		save();
		accept();
	});
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);

	connect(
		m_filter_edit,
		&QLineEdit::textChanged,
		this,
		&StandardLayersDialog::filterLayers);
	connect(
		m_table,
		&QTableWidget::itemSelectionChanged,
		this,
		&StandardLayersDialog::updateButtonStates);

	connect(
		m_table,
		&QTableWidget::itemChanged,
		this,
		[this](QTableWidgetItem* item)
		{
			if (m_refreshing || ! item) return;
			const int row = item->row();
			if (row < 0 || row >= m_layers_list.size()) return;
			auto& layer = m_layers_list[row];
			if (item->column() == 1)
			{
				layer.description  = item->text().trimmed();
				m_reset_to_builtin = false;
			}
			else if (item->column() == 3)
			{
				layer.visible	   = (item->checkState() == Qt::Checked);
				m_reset_to_builtin = false;
			}
			else if (item->column() == 4)
			{
				layer.printable	   = (item->checkState() == Qt::Checked);
				m_reset_to_builtin = false;
			}
			else if (item->column() == 5)
			{
				layer.locked	   = (item->checkState() == Qt::Checked);
				m_reset_to_builtin = false;
			}
		});

	connect(
		add_btn,
		&QPushButton::clicked,
		this,
		[this]()
		{
			bool		  ok   = false;
			const QString name = QInputDialog::getText(
									 this,
									 tr("Add new layer"),
									 tr("Layer name (e.g. 100, Dimensions):"),
									 QLineEdit::Normal,
									 QString(),
									 &ok)
									 .trimmed();
			if (! ok || name.isEmpty()) return;
			if (DrawingLayers::isFixed(name))
			{
				QMessageBox::information(
					this,
					tr("Add new layer"),
					tr("Layer \"%1\" is a built-in layer.").arg(name));
				return;
			}
			for (const auto& l : m_layers_list)
			{
				if (l.name == name)
				{
					QMessageBox::information(
						this,
						tr("Add new layer"),
						tr("A layer named \"%1\" already exists.").arg(name));
					return;
				}
			}
			const QString desc =
				QInputDialog::getText(
					this,
					tr("Layer description"),
					tr("Description for \"%1\" (optional):").arg(name),
					QLineEdit::Normal,
					QString(),
					&ok)
					.trimmed();
			if (! ok) return;
			addLayer(name, desc);
		});

	connect(
		m_rename_btn,
		&QPushButton::clicked,
		this,
		[this]()
		{
			const QString old_name = currentLayer();
			if (old_name.isEmpty()) return;
			bool		  ok	   = false;
			const QString new_name = QInputDialog::getText(
										 this,
										 tr("Rename layer"),
										 tr("New name for \"%1\":").arg(old_name),
										 QLineEdit::Normal,
										 old_name,
										 &ok)
										 .trimmed();
			if (! ok || new_name.isEmpty() || new_name == old_name) return;
			if (! renameLayer(old_name, new_name))
			{
				QMessageBox::information(
					this,
					tr("Rename layer"),
					tr("Cannot rename layer to \"%1\".").arg(new_name));
			}
		});

	connect(
		m_remove_btn,
		&QPushButton::clicked,
		this,
		[this]()
		{
			const QString name = currentLayer();
			if (! name.isEmpty()) removeLayer(name);
		});

	connect(
		import_btn,
		&QPushButton::clicked,
		this,
		[this]() { importLayers(); });
	connect(
		export_btn,
		&QPushButton::clicked,
		this,
		[this]() { exportLayers(); });
	connect(
		reset_btn,
		&QPushButton::clicked,
		this,
		&StandardLayersDialog::resetToDefaults);

	refresh();
}

QString StandardLayersDialog::currentLayer() const
{
	const int row = m_table ? m_table->currentRow() : -1;
	if (row < 0 || ! m_table->item(row, 0)) return QString();
	const QVariant data = m_table->item(row, 0)->data(Qt::UserRole);
	return data.isValid() ? data.toString() : m_table->item(row, 0)->text();
}

void StandardLayersDialog::updateButtonStates()
{
	const QString selected		= currentLayer();
	const bool	  has_selection = ! selected.isEmpty();
	const bool	  fixed			= has_selection && DrawingLayers::isFixed(selected);
	if (m_rename_btn) m_rename_btn->setEnabled(has_selection && ! fixed);
	if (m_remove_btn) m_remove_btn->setEnabled(has_selection && ! fixed);
}

void StandardLayersDialog::filterLayers(const QString& filter_text)
{
	const QString text = filter_text.trimmed();
	for (int row = 0; row < m_table->rowCount(); ++row)
	{
		if (text.isEmpty())
		{
			m_table->setRowHidden(row, false);
			continue;
		}
		const QString name =
			m_table->item(row, 0) ? m_table->item(row, 0)->text() : QString();
		const QString desc =
			m_table->item(row, 1) ? m_table->item(row, 1)->text() : QString();
		const bool match = name.contains(text, Qt::CaseInsensitive)
						   || desc.contains(text, Qt::CaseInsensitive);
		m_table->setRowHidden(row, ! match);
	}
}

void StandardLayersDialog::refresh()
{
	m_refreshing		  = true;
	const QString current = currentLayer();
	m_table->setRowCount(int(m_layers_list.size()));
	for (int row = 0; row < m_layers_list.size(); ++row)
	{
		const auto& l = m_layers_list.at(row);

		const QString display_name =
			l.isFixed() ? QStringLiteral("%1 *").arg(l.name) : l.name;
		auto* name_item = new QTableWidgetItem(display_name);
		name_item->setData(Qt::UserRole, l.name);
		name_item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
		m_table->setItem(row, 0, name_item);

		auto* desc_item = new QTableWidgetItem(l.description);
		desc_item->setFlags(
			Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable);
		m_table->setItem(row, 1, desc_item);

		auto* color_btn = new QPushButton(this);
		paintColorButton(color_btn, l.color);
		color_btn->setContextMenuPolicy(Qt::CustomContextMenu);
		connect(
			color_btn,
			&QPushButton::clicked,
			this,
			[this, layer_name = l.name, color_btn]()
			{ chooseLayerColor(layer_name, color_btn); });
		connect(
			color_btn,
			&QPushButton::customContextMenuRequested,
			this,
			[this, layer_name = l.name, color_btn](const QPoint& pos)
			{
				QMenu menu;
				auto* reset_action =
					menu.addAction(tr("Reset to individual color"));
				auto* choose_action = menu.addAction(tr("Choose color..."));
				auto* selected		= menu.exec(color_btn->mapToGlobal(pos));
				if (selected == reset_action)
					setLayerColor(layer_name, QColor());
				else if (selected == choose_action)
					chooseLayerColor(layer_name, color_btn);
			});
		m_table->setCellWidget(row, 2, color_btn);

		auto* shown = new QTableWidgetItem();
		shown->setFlags(
			Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
		shown->setCheckState(l.visible ? Qt::Checked : Qt::Unchecked);
		m_table->setItem(row, 3, shown);

		auto* printable = new QTableWidgetItem();
		printable->setFlags(
			Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
		printable->setCheckState(l.printable ? Qt::Checked : Qt::Unchecked);
		m_table->setItem(row, 4, printable);

		auto* locked = new QTableWidgetItem();
		locked->setFlags(
			Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
		locked->setCheckState(l.locked ? Qt::Checked : Qt::Unchecked);
		m_table->setItem(row, 5, locked);

		if (l.name == current) m_table->setCurrentCell(row, 0);
	}
	m_refreshing = false;
	if (m_filter_edit && ! m_filter_edit->text().isEmpty())
		filterLayers(m_filter_edit->text());
	updateButtonStates();
}

bool StandardLayersDialog::addLayer(
	const QString& name, const QString& description)
{
	const QString clean = name.trimmed();
	if (clean.isEmpty() || DrawingLayers::isFixed(clean)) return false;
	for (const auto& l : m_layers_list)
	{
		if (l.name == clean) return false;
	}
	m_layers_list.append(DrawingLayers::Layer(
		clean,
		description.trimmed(),
		true,
		true,
		false,
		DrawingLayers::FixedKind::None));
	m_reset_to_builtin = false;
	refresh();
	for (int row = 0; row < m_table->rowCount(); ++row)
	{
		if (m_table->item(row, 0) && m_table->item(row, 0)->text() == clean)
		{
			m_table->setCurrentCell(row, 0);
			break;
		}
	}
	return true;
}

bool StandardLayersDialog::renameLayer(
	const QString& name, const QString& new_name)
{
	const QString clean = new_name.trimmed();
	if (clean.isEmpty() || clean == name || DrawingLayers::isFixed(name)
		|| DrawingLayers::isFixed(clean))
		return false;
	for (const auto& l : m_layers_list)
	{
		if (l.name == clean) return false;
	}
	for (auto& l : m_layers_list)
	{
		if (l.name == name)
		{
			l.name			   = clean;
			m_reset_to_builtin = false;
			refresh();
			return true;
		}
	}
	return false;
}

void StandardLayersDialog::removeLayer(const QString& name)
{
	if (DrawingLayers::isFixed(name)) return;
	for (int i = 0; i < m_layers_list.size(); ++i)
	{
		if (m_layers_list.at(i).name == name)
		{
			m_layers_list.removeAt(i);
			m_reset_to_builtin = false;
			refresh();
			return;
		}
	}
}

void StandardLayersDialog::resetToDefaults()
{
	m_layers_list	   = DrawingLayers::builtInStandardPresetSet().layers;
	m_reset_to_builtin = true;
	refresh();
}

void StandardLayersDialog::setLayerColor(
	const QString& name, const QColor& color)
{
	for (auto& l : m_layers_list)
	{
		if (l.name == name)
		{
			l.color			   = color;
			m_reset_to_builtin = false;
			refresh();
			return;
		}
	}
}

void StandardLayersDialog::chooseLayerColor(
	const QString& name, QWidget* button)
{
	QColor current;
	for (const auto& l : m_layers_list)
	{
		if (l.name == name)
		{
			current = l.color;
			break;
		}
	}
	const QColor chosen = QColorDialog::getColor(
		current.isValid() ? current : Qt::black,
		button ? button : this,
		tr("Layer color for \"%1\"").arg(name));
	if (chosen.isValid()) setLayerColor(name, chosen);
}

bool StandardLayersDialog::exportLayers(const QString& file_path)
{
	QString path = file_path;
	if (path.isEmpty())
	{
		path = QFileDialog::getSaveFileName(
			this,
			tr("Export standard layers"),
			QETApp::lastFileDir(QETApp::documentDir()),
			tr("Layer files (*.csv *.xml);;CSV files (*.csv);;XML files "
			   "(*.xml)"));
	}
	if (path.isEmpty()) return false;
	QETApp::rememberFileDir(path);

	DrawingLayers::Set set;
	set.layers.clear();
	for (const auto& l : m_layers_list) set.layers.append(l);
	set.ensureFixedLayers();

	QFile file(path);
	if (! file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
	if (path.endsWith(QLatin1String(".xml"), Qt::CaseInsensitive))
		file.write(DrawingLayers::exportToXml(set));
	else
		file.write(DrawingLayers::exportToCsv(set).toUtf8());
	return true;
}

bool StandardLayersDialog::importLayers(const QString& file_path)
{
	QString path = file_path;
	if (path.isEmpty())
	{
		path = QFileDialog::getOpenFileName(
			this,
			tr("Import standard layers"),
			QETApp::lastFileDir(QETApp::documentDir()),
			tr("Layer files (*.csv *.xml);;CSV files (*.csv);;XML files "
			   "(*.xml)"));
	}
	if (path.isEmpty()) return false;
	QETApp::rememberFileDir(path);

	QFile file(path);
	if (! file.open(QIODevice::ReadOnly)) return false;
	const QByteArray raw = file.readAll();

	DrawingLayers::Set set;
	set.layers.clear();
	for (const auto& l : m_layers_list) set.layers.append(l);
	set.ensureFixedLayers();

	int	 imported = 0;
	bool ok		  = false;
	if (path.endsWith(QLatin1String(".xml"), Qt::CaseInsensitive))
		ok = DrawingLayers::importFromXml(set, raw, &imported);
	else
		ok = DrawingLayers::importFromCsv(
			set,
			QString::fromUtf8(raw),
			&imported);
	if (! ok) return false;

	m_layers_list	   = set.layers;
	m_reset_to_builtin = false;
	refresh();
	return true;
}

void StandardLayersDialog::save()
{
	if (m_reset_to_builtin)
		DrawingLayers::resetStandardPresetLayers();
	else
		DrawingLayers::saveStandardPresetLayers(m_layers_list);
}
