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
#include "panelmenu.h"

#include "panel3dview.h"
#include "panelassistant.h"
#include "panelbuilder.h"
#include "panelclimate.h"
#include "paneldxf.h"
#include "panellayout.h"
#include "panelwiring.h"
#include "../TerminalStrip/terminalstrip.h"
#include "../diagram.h"
#include "../diagramview.h"
#include "../projectview.h"
#include "../qetdiagrameditor.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/qetshapeitem.h"
#include "../qetproject.h"
#include "../undocommand/changeelementinformationcommand.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGraphicsObject>
#include <QHash>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSet>
#include <QSpinBox>
#include <QTableWidget>
#include <QUndoStack>
#include <QVBoxLayout>

#include <algorithm>

namespace {
QRectF sceneRectOf(QetShapeItem *shape)
{
	return shape->mapToScene(shape->rect().normalized()).boundingRect();
}

QDoubleSpinBox *mmBox(double value, double max, int decimals, QWidget *parent)
{
	auto *b = new QDoubleSpinBox(parent);
	b->setRange(0, max);
	b->setDecimals(decimals);
	b->setSuffix(QStringLiteral(" mm"));
	b->setValue(value);
	return b;
}

QDialogButtonBox *okCancel(QDialog *dialog)
{
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
	QObject::connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
	return buttons;
}

double cellNumber(QTableWidget *table, int row, int column)
{
	QTableWidgetItem *item = table->item(row, column);
	return item ? item->text().replace(QLatin1Char(','), QLatin1Char('.')).toDouble() : 0;
}
}

/**
	@brief The drilling view: drawn over a folio and never saved with it
	(a folio writes only the items it knows). Every hole the
	manufacturing gets at its real size, the outlines of the devices and
	the keep-out areas.
*/
class PanelHoleOverlay : public QGraphicsObject
{
	public:
		explicit PanelHoleOverlay(Diagram *diagram) :
			m_diagram(diagram)
		{
			setZValue(1e6);
			setAcceptedMouseButtons(Qt::NoButton);
			setFlag(QGraphicsItem::ItemIsSelectable, false);
		}

		void refresh()
		{
			prepareGeometryChange();
			m_holes.clear();
			m_outlines.clear();
			m_keepouts.clear();
			m_rect = QRectF();
			if (!m_diagram) return;
			for (QetShapeItem *surface : PanelLayout::surfaces(m_diagram))
			{
				const PanelLayout layout(surface);
				const double k = layout.mmPerUnit();
				m_rect |= layout.sceneRect().adjusted(-20, -20, 20, 20);
				for (const PanelHole &h : layout.holes()) {
					Hole s;
					s.centre = layout.toScene(QPointF(h.x, h.y));
					const bool long_kind = h.type == PanelHole::Rectangle || h.type == PanelHole::Slot;
					s.w = h.d1 / k;
					s.h = (long_kind ? h.d2 : h.d1) / k;
					s.round = h.type != PanelHole::Rectangle;
					s.thread = h.type == PanelHole::Thread;
					s.angle = h.angle;
					m_holes << s;
				}
				for (const PanelDevice &d : layout.devices()) m_outlines << layout.toSceneRect(d.rect_mm);
				for (const QRectF &r : layout.keepouts()) m_keepouts << layout.toSceneRect(r);
			}
			update();
		}

		QRectF boundingRect() const override {return m_rect;}
			// never under the mouse: the items of the folio stay clickable
		QPainterPath shape() const override {return QPainterPath();}

		void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *) override
		{
			p->setRenderHint(QPainter::Antialiasing, true);
			p->setPen(QPen(QColor(200, 0, 0, 160), 0, Qt::DashLine));
			p->setBrush(QBrush(QColor(255, 0, 0, 60), Qt::BDiagPattern));
			for (const QRectF &r : std::as_const(m_keepouts)) p->drawRect(r);
			p->setPen(QPen(QColor(0, 90, 200), 0, Qt::DashLine));
			p->setBrush(Qt::NoBrush);
			for (const QRectF &r : std::as_const(m_outlines)) p->drawRect(r);
			for (const Hole &h : std::as_const(m_holes))
			{
				p->save();
				p->translate(h.centre);
				p->rotate(-h.angle);
				const QRectF r(-h.w / 2, -h.h / 2, h.w, h.h);
				p->setPen(QPen(QColor(220, 0, 0), 0));
				p->setBrush(QColor(220, 0, 0, 60));
				if (h.round) p->drawRoundedRect(r, qMin(h.w, h.h) / 2, qMin(h.w, h.h) / 2);
				else p->drawRect(r);
				if (h.thread) {
					p->setBrush(Qt::NoBrush);
					p->drawEllipse(r.adjusted(h.w * 0.15, h.h * 0.15, -h.w * 0.15, -h.h * 0.15));
				}
				const double c = qMax(h.w, h.h) * 0.8;
				p->drawLine(QPointF(-c, 0), QPointF(c, 0));
				p->drawLine(QPointF(0, -c), QPointF(0, c));
				p->restore();
			}
		}

	private:
		struct Hole {QPointF centre; double w = 0, h = 0, angle = 0; bool round = true, thread = false;};
		QPointer<Diagram> m_diagram;
		QList<Hole> m_holes;
		QList<QRectF> m_outlines, m_keepouts;
		QRectF m_rect;
};

/* ------------------------------------------------------------------ */

PanelMenu::PanelMenu(QETDiagramEditor *editor) :
	QMenu(tr("Ca&binet layout"), editor),
	m_editor(editor)
{
	setObjectName(QStringLiteral("cabinet_layout_menu"));
	const auto add = [this](const QString &name, const QString &text, const QString &tip, auto slot) {
		QAction *a = addAction(text);
		a->setObjectName(name);
		a->setStatusTip(tip);
		connect(a, &QAction::triggered, this, slot);
		m_edit_actions << a;
		return a;
	};
	add(QStringLiteral("panel_build_assistant"), tr("Build cabinet layout..."),
		tr("The cabinet layout in a few guided steps, from the mounting surface to the manufacturing files"),
		&PanelMenu::buildAssistant);
	addSeparator();
	add(QStringLiteral("panel_insert_surface"), tr("Insert mounting surface..."),
		tr("A mounting plate, door or wall of its real size, drawn to scale"),
		&PanelMenu::insertSurface);
	addSeparator();
	add(QStringLiteral("panel_insert_din_rail"), tr("Insert DIN rail..."),
		tr("A DIN rail on the mounting surface, with its fixing holes"),
		[this]() {insertProfile(PanelData::DinRail);});
	add(QStringLiteral("panel_insert_duct"), tr("Insert cable duct..."),
		tr("A cable duct on the mounting surface, with its fixing holes"),
		[this]() {insertProfile(PanelData::Duct);});
	add(QStringLiteral("panel_insert_grid"), tr("Insert DIN rails and cable ducts..."),
		tr("Ducts along the edges and between rows of devices, one DIN rail per row"),
		&PanelMenu::insertGrid);
	addSeparator();
	add(QStringLiteral("panel_place_devices"), tr("Place devices from the schematic..."),
		tr("The devices of the project as rectangles of their size on the DIN rails"),
		&PanelMenu::placeDevices);
	add(QStringLiteral("panel_place_terminal_strips"), tr("Place terminal strips..."),
		tr("The terminal strips of the project on the DIN rails, as long as their terminals are wide"),
		&PanelMenu::placeTerminalStrips);
	addSeparator();
	add(QStringLiteral("panel_insert_cutout"), tr("Insert cut-out..."),
		tr("A hole or cut-out in the mounting surface"),
		&PanelMenu::insertCutout);
	add(QStringLiteral("panel_insert_keepout"), tr("Insert keep-out area"),
		tr("An area of the mounting surface where no hole may be drilled"),
		&PanelMenu::insertKeepout);
	addSeparator();
	m_hole_view = addAction(tr("Drilling view"));
	m_hole_view->setObjectName(QStringLiteral("panel_drilling_view"));
	m_hole_view->setCheckable(true);
	m_hole_view->setStatusTip(tr("Show the holes and the outlines of the devices over the layout"));
	connect(m_hole_view, &QAction::toggled, this, &PanelMenu::toggleHoleView);
	QAction *exp = addAction(tr("Export drilling patterns (DXF)..."));
	exp->setObjectName(QStringLiteral("panel_export_dxf"));
	exp->setStatusTip(tr("One DXF file per mounting surface of the folio with every hole and cut-out"));
	connect(exp, &QAction::triggered, this, &PanelMenu::exportDxf);
	QAction *wires = addAction(tr("Export wire list (CSV)..."));
	wires->setObjectName(QStringLiteral("panel_export_wire_list"));
	wires->setStatusTip(tr("The wires between the devices of each mounting surface, routed through the cable ducts"));
	connect(wires, &QAction::triggered, this, &PanelMenu::exportWireList);
	addSeparator();
	QAction *check = addAction(tr("Layout check"));
	check->setObjectName(QStringLiteral("panel_layout_check"));
	check->setStatusTip(tr("Show the findings of the cabinet layout in a side panel"));
	connect(check, &QAction::triggered, this, &PanelMenu::showCheck);
	addSeparator();
	QAction *view3d = addAction(tr("3D view..."));
	view3d->setObjectName(QStringLiteral("panel_3d_view"));
	view3d->setStatusTip(tr("The layout of the folio in 3D, with an export as glTF"));
	connect(view3d, &QAction::triggered, this, &PanelMenu::show3D);
	add(QStringLiteral("panel_assign_model"), tr("Assign STEP model..."),
		tr("Show the selected devices in the 3D view with a STEP file of your choice"),
		&PanelMenu::assignModel);
	QAction *climate = addAction(tr("Heat balance of the enclosure..."));
	climate->setObjectName(QStringLiteral("panel_heat_balance"));
	climate->setStatusTip(tr("Power loss of the devices, temperature inside the enclosure and the cooling or heating it needs"));
	connect(climate, &QAction::triggered, this, &PanelMenu::showHeatBalance);
	connect(this, &QMenu::aboutToShow, this, &PanelMenu::updateActions);
}

PanelMenu::~PanelMenu()
{
	delete m_overlay;
}

Diagram *PanelMenu::diagram() const
{
	if (!m_editor) return nullptr;
	DiagramView *view = m_editor->currentDiagramView();
	return view ? view->diagram() : nullptr;
}

/**
	The surface a new part goes on: the selected one, the one under a
	selected item, else the first one of the folio.
*/
QetShapeItem *PanelMenu::targetSurface(Diagram *d) const
{
	const QList<QetShapeItem *> surfaces = PanelLayout::surfaces(d);
	if (surfaces.isEmpty()) return nullptr;
	for (QGraphicsItem *item : d->selectedItems()) {
		if (auto *s = dynamic_cast<QetShapeItem *>(item))
			if (surfaces.contains(s)) return s;
		const QPointF c = item->sceneBoundingRect().center();
		for (QetShapeItem *s : surfaces)
			if (sceneRectOf(s).contains(c)) return s;
	}
	return surfaces.first();
}

void PanelMenu::updateActions()
{
	Diagram *d = diagram();
	const bool editable = d && d->project() && !d->project()->isReadOnly() && !d->isReadOnly();
	for (QAction *a : std::as_const(m_edit_actions)) a->setEnabled(editable);
	if (m_hole_view->isChecked() && d != m_overlay_diagram) toggleHoleView(true);
}

void PanelMenu::insertSurface()
{
	Diagram *d = diagram();
	if (!d) return;
	QDialog dialog(m_editor);
	dialog.setWindowTitle(tr("Insert mounting surface"));
	auto *form = new QFormLayout;
		// the first -MP<n> no surface of the project has yet
	QSet<QString> taken;
	if (d->project())
		for (Diagram *folio : d->project()->diagrams())
			for (QetShapeItem *s : PanelLayout::surfaces(folio))
				taken << s->panelData().designation;
	int number = 1;
	while (taken.contains(QStringLiteral("-MP%1").arg(number))) ++number;
	auto *designation = new QLineEdit(QStringLiteral("-MP%1").arg(number), &dialog);
	auto *w = mmBox(600, 10000, 1, &dialog);
	auto *h = mmBox(800, 10000, 1, &dialog);
	auto *t = mmBox(3, 100, 1, &dialog);
	auto *scale = new QComboBox(&dialog);
	scale->addItem(tr("Fit to the folio"), 0.0);
	for (double k : {0.25, 0.5, 1.0, 2.0, 2.5, 5.0, 10.0, 20.0})
		scale->addItem(tr("%1 mm per drawing unit").arg(k), k);
	auto *origin = new QComboBox(&dialog);
	origin->addItems({tr("bottom left"), tr("top left"), tr("top right"), tr("bottom right")});
	auto *article = new QLineEdit(&dialog);
	form->addRow(tr("Designation"), designation);
	form->addRow(tr("Width"), w);
	form->addRow(tr("Height"), h);
	form->addRow(tr("Sheet thickness"), t);
	form->addRow(tr("Scale"), scale);
	form->addRow(tr("Zero point"), origin);
	form->addRow(tr("Article"), article);
	auto *box = new QVBoxLayout(&dialog);
	box->addLayout(form);
		// a layout is not drawn over a schematic: a folio of its own
	const bool own_folio = (!d->elements().isEmpty() || !d->conductors().isEmpty())
						   && PanelLayout::surfaces(d).isEmpty();
	if (own_folio) {
		auto *hint = new QLabel(tr("This folio holds a schematic: the mounting surface goes on a new folio."), &dialog);
		hint->setWordWrap(true);
		box->addWidget(hint);
	}
	box->addWidget(okCancel(&dialog));
	if (dialog.exec() != QDialog::Accepted) return;

	PanelData data = PanelData::defaults(PanelData::Surface);
	data.designation = designation->text().trimmed();
	data.thickness = t->value();
	data.origin = origin->currentIndex();
	data.article = article->text().trimmed();
	data.mm_per_unit = scale->currentData().toDouble();
		// the new folio and the surface on it are one undo step
	QUndoStack &stack = d->undoStack();
	const bool macro = own_folio && d->project();
	if (macro) {
		stack.beginMacro(tr("insert mounting surface %1").arg(data.designation).trimmed());
		if (Diagram *folio = d->project()->addNewDiagram()) {
			d = folio;
			if (ProjectView *view = m_editor->currentProjectView()) view->showDiagram(folio);
		}
	}
	PanelBuilder::addSurface(d, w->value(), h->value(), data);
	if (macro) stack.endMacro();
	refreshHoleView();
}

void PanelMenu::insertProfile(PanelData::Role role)
{
	Diagram *d = diagram();
	if (!d) return;
	QetShapeItem *surface = targetSurface(d);
	if (!surface) {
		QMessageBox::information(m_editor, tr("Cabinet layout"), tr("Insert a mounting surface on this folio first."));
		return;
	}
	const PanelLayout layout(surface);
	PanelData data = PanelData::defaults(role);
	const bool rail = role == PanelData::DinRail;

	QDialog dialog(m_editor);
	dialog.setWindowTitle(rail ? tr("Insert DIN rail") : tr("Insert cable duct"));
	auto *form = new QFormLayout;
	auto *designation = new QLineEdit(&dialog);
	auto *orientation = new QComboBox(&dialog);
	orientation->addItems({tr("horizontal"), tr("vertical")});
	auto *length = mmBox(qMax(10.0, layout.widthMm() - 60), 20000, 1, &dialog);
		// a 35 mm DIN rail (EN 60715); ducts come in many sizes
	auto *width = mmBox(rail ? 35 : 40, 1000, 1, &dialog);
	auto *depth = mmBox(data.depth, 1000, 1, &dialog);
	auto *centre = mmBox(layout.heightMm() / 2, 20000, 1, &dialog);
	centre->setToolTip(tr("Distance of the centre line from the zero edge of the surface"));
	auto *fixing = new QComboBox(&dialog);
	fixing->addItem(tr("Tapped hole"), int(PanelHole::Thread));
	fixing->addItem(tr("Through hole"), int(PanelHole::Drill));
	auto *size = mmBox(data.fixing.d1, 100, 1, &dialog);
	size->setToolTip(tr("Nominal size of the thread (M5: 5) or diameter of the hole"));
	auto *spacing = mmBox(data.spacing, 5000, 1, &dialog);
	spacing->setToolTip(tr("0: a hole at each end only"));
	auto *end = mmBox(data.end_distance, 1000, 1, &dialog);
	auto *rows = new QSpinBox(&dialog);
	rows->setRange(1, 2);
	auto *article = new QLineEdit(&dialog);
	form->addRow(tr("Designation"), designation);
	form->addRow(tr("Orientation"), orientation);
	form->addRow(tr("Length"), length);
	form->addRow(tr("Width"), width);
	form->addRow(tr("Height above the surface"), depth);
	form->addRow(tr("Position of the centre line"), centre);
	form->addRow(tr("Fixing"), fixing);
	form->addRow(tr("Fixing size"), size);
	form->addRow(tr("Hole spacing"), spacing);
	form->addRow(tr("End distance"), end);
	form->addRow(tr("Rows of holes"), rows);
	form->addRow(tr("Article"), article);
	const double sw = layout.widthMm(), sh = layout.heightMm();
	connect(orientation, &QComboBox::currentIndexChanged, &dialog, [=](int i) {
		length->setValue(qMax(10.0, (i == 0 ? sw : sh) - 60));
		centre->setValue(i == 0 ? sh / 2 : sw / 2);
	});
	auto *box = new QVBoxLayout(&dialog);
	box->addLayout(form);
	box->addWidget(okCancel(&dialog));
	if (dialog.exec() != QDialog::Accepted) return;

	data.designation = designation->text().trimmed();
	data.depth = depth->value();
	data.fixing.type = PanelHole::Type(fixing->currentData().toInt());
	data.fixing.d1 = size->value();
	data.spacing = spacing->value();
	data.end_distance = end->value();
	data.rows = rows->value();
	data.article = article->text().trimmed();
	PanelBuilder::addProfile(surface, data, orientation->currentIndex() == 0,
							 length->value(), width->value(), centre->value());
	refreshHoleView();
}

void PanelMenu::insertGrid()
{
	Diagram *d = diagram();
	if (!d) return;
	QetShapeItem *surface = targetSurface(d);
	if (!surface) {
		QMessageBox::information(m_editor, tr("Cabinet layout"), tr("Insert a mounting surface on this folio first."));
		return;
	}
	QDialog dialog(m_editor);
	dialog.setWindowTitle(tr("Insert DIN rails and cable ducts"));
	auto *form = new QFormLayout;
	auto *rows = new QSpinBox(&dialog);
	rows->setRange(1, 20);
	rows->setValue(2);
	auto *duct = mmBox(40, 500, 1, &dialog);
	form->addRow(tr("Rows of devices"), rows);
	form->addRow(tr("Width of the ducts"), duct);
	auto *box = new QVBoxLayout(&dialog);
	box->addLayout(form);
	box->addWidget(okCancel(&dialog));
	if (dialog.exec() != QDialog::Accepted) return;
	if (!PanelBuilder::addGrid(surface, rows->value(), duct->value()))
		QMessageBox::information(m_editor, tr("Cabinet layout"),
								 tr("The mounting surface is too small for %n row(s) of this duct width.", nullptr, rows->value()));
	refreshHoleView();
}

void PanelMenu::insertCutout()
{
	Diagram *d = diagram();
	if (!d) return;
	QetShapeItem *surface = targetSurface(d);
	if (!surface) {
		QMessageBox::information(m_editor, tr("Cabinet layout"), tr("Insert a mounting surface on this folio first."));
		return;
	}
	const PanelLayout layout(surface);
	const PanelData defaults = PanelData::defaults(PanelData::Cutout);
	QDialog dialog(m_editor);
	dialog.setWindowTitle(tr("Insert cut-out"));
	auto *form = new QFormLayout;
	auto *type = new QComboBox(&dialog);
	type->addItem(tr("Round hole"), int(PanelHole::Drill));
	type->addItem(tr("Tapped hole"), int(PanelHole::Thread));
	type->addItem(tr("Rectangle"), int(PanelHole::Rectangle));
	type->addItem(tr("Slot"), int(PanelHole::Slot));
	auto *d1 = mmBox(defaults.cutout.d1, 5000, 2, &dialog);
	auto *d2 = mmBox(0, 5000, 2, &dialog);
	d2->setToolTip(tr("0: as high as wide"));
	auto *radius = mmBox(0, 1000, 2, &dialog);
	auto *x = mmBox(layout.widthMm() / 2, 20000, 1, &dialog);
	auto *y = mmBox(layout.heightMm() / 2, 20000, 1, &dialog);
	auto *designation = new QLineEdit(&dialog);
	form->addRow(tr("Kind"), type);
	form->addRow(tr("Diameter / width"), d1);
	form->addRow(tr("Height"), d2);
	form->addRow(tr("Corner radius"), radius);
	form->addRow(tr("Centre x"), x);
	form->addRow(tr("Centre y"), y);
	form->addRow(tr("Designation"), designation);
	auto *box = new QVBoxLayout(&dialog);
	box->addLayout(form);
	box->addWidget(okCancel(&dialog));
	if (dialog.exec() != QDialog::Accepted) return;

	PanelHole hole;
	hole.type = PanelHole::Type(type->currentData().toInt());
	hole.d1 = d1->value();
	hole.d2 = d2->value();
	hole.r = hole.type == PanelHole::Rectangle ? radius->value() : 0;
	hole.x = x->value();
	hole.y = y->value();
	PanelBuilder::addCutout(surface, hole, designation->text().trimmed());
	refreshHoleView();
}

void PanelMenu::insertKeepout()
{
	Diagram *d = diagram();
	if (!d) return;
	QetShapeItem *surface = targetSurface(d);
	if (!surface) {
		QMessageBox::information(m_editor, tr("Cabinet layout"), tr("Insert a mounting surface on this folio first."));
		return;
	}
	const PanelLayout layout(surface);
	const double w = layout.widthMm(), h = layout.heightMm();
	PanelBuilder::addKeepout(surface, QRectF(w * 0.4, h * 0.4, w * 0.2, h * 0.2));
	refreshHoleView();
}

/**
	@brief PanelMenu::placeDevices
	The devices of the schematic in a table: the size each one has in its
	informations width_mm, height_mm, depth_mm and rail_axis_mm (custom
	informations of the symbol), else the width, height, depth and rail
	axis of its main article (the Parts tab), can be typed or corrected
	here; the checked ones go onto the DIN rails of the mounting surface.
	The last column says where the sizes come from and, when the two places
	differ, lets the user pick one. A button moves the informations to the
	Parts tab. Both may have been typed by hand, so where they differ it
	leaves the device alone until the user has picked one or typed another.
*/
void PanelMenu::placeDevices()
{
	Diagram *d = diagram();
	if (!d) return;
	QetShapeItem *surface = targetSurface(d);
	if (!surface) {
		QMessageBox::information(m_editor, tr("Cabinet layout"), tr("Insert a mounting surface on this folio first."));
		return;
	}
	QList<PanelBuilder::Candidate> list = PanelBuilder::candidates(d);
	if (list.isEmpty()) {
		QMessageBox::information(m_editor, tr("Cabinet layout"), tr("The project has no devices with a label."));
		return;
	}
	QSet<Element *> picked;    // the devices whose place the user picked
	QDialog dialog(m_editor);
	dialog.setWindowTitle(tr("Place devices on %1").arg(PanelLayout(surface).name()));
	dialog.resize(760, 480);
	auto *table = new QTableWidget(int(list.size()), 6, &dialog);
	table->setHorizontalHeaderLabels({tr("Device"), tr("Width mm"), tr("Height mm"), tr("Depth mm"),
									   tr("Rail axis mm"), tr("Sizes from")});
	table->verticalHeader()->hide();
	const auto text = [](double v) {return v > 0 ? QString::number(v, 'g', 6) : QString();};
	QList<PanelBuilder::Sizes> shown(list.size());    // what was put in the cells
	const auto showSizes = [&](int row, const PanelBuilder::Sizes &s) {
		shown[row] = s;
		for (int i = 0; i < 4; ++i)
			table->setItem(row, i + 1, new QTableWidgetItem(text(s.at(i))));
	};
		// compared as text: a cell shows fewer digits than the size has
	const auto typed = [&](int row, int i) {
		return table->item(row, i + 1)->text() != text(shown.at(row).at(i));
	};
	const auto sizeOf = [&](int row, int i) {
		return typed(row, i) ? cellNumber(table, row, i + 1) : shown.at(row).at(i);
	};
	const auto readSizes = [&](int row, PanelBuilder::Candidate *c) {
		c->width_mm = sizeOf(row, 0);
		c->height_mm = sizeOf(row, 1);
		c->depth_mm = sizeOf(row, 2);
		c->rail_axis_mm = sizeOf(row, 3);
	};
		// a place is picked, or every size that differs was typed anew
	const auto settled = [&](int row) {
		if (picked.contains(list.at(row).element)) return true;
		for (int i = 0; i < 4; ++i)
			if (list.at(row).sizeDiffers(i) && !(typed(row, i) && cellNumber(table, row, i + 1) > 0)) return false;
		return true;
	};
		// what is left to pick, said below the table rather than asked
	auto *differing = new QLabel(&dialog);
	differing->setObjectName(QStringLiteral("differing_sizes_label"));
	differing->setWordWrap(true);
	const auto countDiffering = [&] {
		int count = 0;
		for (int i = 0; i < list.size(); ++i)
			if (!settled(i)) ++count;
		differing->setText(tr("%n device(s) have other sizes in the Parts tab than in their informations: "
							  "pick the ones to use under \"Sizes from\".", "", count));
		differing->setVisible(count > 0);
	};
		// a choice only where the two places say different things
	const auto showSource = [&](int row) {
		const PanelBuilder::Candidate &c = list.at(row);
			// depth and rail axis only where they are what differs
		const auto place = [&](const QString &name, const PanelBuilder::Sizes &s) {
			const auto size = [&](int i) {return s.at(i) > 0 ? text(s.at(i)) : QStringLiteral("-");};
			QString sizes = size(0) + QStringLiteral(" x ") + size(1);
			if (c.sizeDiffers(2)) sizes += QStringLiteral(" x ") + size(2);
			if (c.sizeDiffers(3)) sizes += QStringLiteral(", ") + tr("rail axis %1").arg(size(3));
			return QStringLiteral("%1 (%2)").arg(name, sizes);
		};
		const QString information = tr("Information"), parts = tr("Parts tab");
		table->removeCellWidget(row, 5);
		auto *item = new QTableWidgetItem;
		item->setFlags(Qt::ItemIsEnabled);
		table->setItem(row, 5, item);
		if (!c.sizesDiffer()) {
			if (!c.information.isNull() || !c.parts.isNull())
				item->setText(c.from_parts ? parts : information);
			return;
		}
		auto *source = new QComboBox(table);
		source->addItems({place(information, c.information), place(parts, c.parts)});
		source->setCurrentIndex(c.from_parts ? 1 : 0);
		source->setToolTip(tr("The informations and the Parts tab have different sizes: pick the ones to use"));
		table->setCellWidget(row, 5, source);
		connect(source, &QComboBox::activated, &dialog, [&, row](int index) {
			picked << list.at(row).element;
				// what was typed stays, but for the sizes just chosen
			QHash<int, QString> kept;
			for (int i = 0; i < 4; ++i)
				if (typed(row, i) && !list.at(row).sizeDiffers(i)) kept.insert(i, table->item(row, i + 1)->text());
			showSizes(row, index == 1 ? list.at(row).parts : list.at(row).information);
			for (auto it = kept.cbegin(); it != kept.cend(); ++it) table->item(row, it.key() + 1)->setText(it.value());
			countDiffering();
		});
	};
	for (int i = 0; i < list.size(); ++i) {
		const PanelBuilder::Candidate &c = list.at(i);
		auto *name = new QTableWidgetItem(c.placed ? tr("%1 (already placed)").arg(c.label) : c.label);
		name->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
		name->setCheckState(!c.placed && c.width_mm > 0 && c.height_mm > 0 ? Qt::Checked : Qt::Unchecked);
		table->setItem(i, 0, name);
		showSizes(i, c.sizes());
		showSource(i);
	}
	table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
	table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);

	auto *move = new QPushButton(tr("Move the sizes to the Parts tab"), &dialog);
	move->setObjectName(QStringLiteral("move_sizes_btn"));
	move->setToolTip(tr("Every device with sizes in its informations: they go to its main article "
						"(Parts tab), and the informations are removed. Where the two differ, "
						"pick one first: such a device is left as it is until then. "
						"Symbols with the same label are one device: the first one counts. "
						"The project changes at once, also if you cancel here: Undo takes it back"));
	const auto movable = [&list] {
		return std::any_of(list.cbegin(), list.cend(), [](const PanelBuilder::Candidate &c) {
			return !c.information.isNull() && !c.unreadable;
		});
	};
	move->setVisible(movable());
	connect(move, &QPushButton::clicked, &dialog, [&] {
		QList<PanelBuilder::Candidate> ready;
		for (int i = 0; i < list.size(); ++i) {
			PanelBuilder::Candidate c = list.at(i);
			if (!settled(i)) continue;
			readSizes(i, &c);
			if (!picked.contains(c.element)) {
					// not typed: the Parts tab, filled in from the informations
				const auto size = [&](int n, double read) {
					if (typed(i, n)) return read;
					return c.parts.at(n) > 0 ? c.parts.at(n) : c.information.at(n);
				};
				c.width_mm = size(0, c.width_mm);
				c.height_mm = size(1, c.height_mm);
				c.depth_mm = size(2, c.depth_mm);
				c.rail_axis_mm = size(3, c.rail_axis_mm);
			}
			ready << c;
		}
		PanelBuilder::moveSizesToParts(d, ready);
		QHash<Element *, PanelBuilder::Candidate> moved;
		for (const PanelBuilder::Candidate &c : PanelBuilder::candidates(d)) moved.insert(c.element, c);
			// the other rows keep what was typed in them
		for (int i = 0; i < list.size(); ++i) {
			if (list.at(i).information.isNull() || !moved.contains(list.at(i).element)
					|| !moved.value(list.at(i).element).information.isNull()) continue;
			list[i] = moved.value(list.at(i).element);
			showSizes(i, list.at(i).parts);
			showSource(i);
		}
		move->setVisible(movable());
		countDiffering();
	});
	countDiffering();

	QStringList not_read;
	for (const PanelBuilder::Candidate &c : std::as_const(list))
		if (c.unreadable && !c.information.isNull()) not_read << c.label;
	auto *unreadable = new QLabel(tr("Not moved, a size is not a plain number: %1")
										  .arg(not_read.join(QStringLiteral(", "))), &dialog);
	unreadable->setObjectName(QStringLiteral("unreadable_sizes_label"));
	unreadable->setWordWrap(true);
	unreadable->setVisible(!not_read.isEmpty());
	connect(table, &QTableWidget::itemChanged, &dialog, [&](QTableWidgetItem *item) {
		if (item->column() >= 1 && item->column() <= 4) countDiffering();
	});

	auto *hint = new QLabel(tr("The sizes come from the width, height, depth and rail axis of each device's "
							   "main article (Parts tab), or from its informations width_mm, height_mm, "
							   "depth_mm and rail_axis_mm; type them here for a device that has none. "
							   "The rail axis is the distance from the top of the device to the middle "
							   "of its rail clip; left empty, the device is centred on the rail."), &dialog);
	hint->setWordWrap(true);
	auto *buttons = okCancel(&dialog);
	buttons->button(QDialogButtonBox::Ok)->setText(tr("Place"));
	auto *box = new QVBoxLayout(&dialog);
	box->addWidget(table, 1);
	box->addWidget(differing);
	box->addWidget(unreadable);
	box->addWidget(move, 0, Qt::AlignRight);
	box->addWidget(hint);
	box->addWidget(buttons);
	if (dialog.exec() != QDialog::Accepted) return;

	QList<PanelBuilder::Candidate> chosen;
	for (int i = 0; i < list.size(); ++i) {
		if (table->item(i, 0)->checkState() != Qt::Checked) continue;
		PanelBuilder::Candidate c = list.at(i);
		readSizes(i, &c);
		chosen << c;
	}
	QStringList report;
	PanelBuilder::placeDevices(surface, chosen, &report);
	refreshHoleView();
	if (!report.isEmpty())
		QMessageBox::information(m_editor, tr("Cabinet layout"), report.join(QLatin1Char('\n')));
}

/**
	@brief PanelMenu::placeTerminalStrips
	The terminal strips of the project: each one as long as the widths of
	its terminals in the terminal strip editor add up to.
*/
void PanelMenu::placeTerminalStrips()
{
	Diagram *d = diagram();
	if (!d || !d->project()) return;
	QetShapeItem *surface = targetSurface(d);
	if (!surface) {
		QMessageBox::information(m_editor, tr("Cabinet layout"), tr("Insert a mounting surface on this folio first."));
		return;
	}
	QList<TerminalStrip *> strips;
	for (TerminalStrip *s : d->project()->terminalStrip())
		if (s && !s->isConnector() && s->physicalTerminalCount() > 0) strips << s;
	if (strips.isEmpty()) {
		QMessageBox::information(m_editor, tr("Cabinet layout"), tr("The project has no terminal strip with terminals."));
		return;
	}
	QDialog dialog(m_editor);
	dialog.setWindowTitle(tr("Place terminal strips"));
	dialog.resize(520, 400);
	auto *table = new QTableWidget(int(strips.size()), 3, &dialog);
	table->setHorizontalHeaderLabels({tr("Terminal strip"), tr("Terminals"), tr("Length mm")});
	table->verticalHeader()->hide();
	QList<QList<double>> widths;
	for (int i = 0; i < strips.size(); ++i) {
		widths << PanelBuilder::terminalWidths(strips.at(i));
		double length = 0;
		for (double w : widths.last()) length += w;
		auto *name = new QTableWidgetItem(strips.at(i)->name());
		name->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
		name->setCheckState(Qt::Checked);
		table->setItem(i, 0, name);
		auto *count = new QTableWidgetItem(QString::number(widths.last().size()));
		count->setFlags(Qt::ItemIsEnabled);
		table->setItem(i, 1, count);
		auto *len = new QTableWidgetItem(QString::number(length, 'f', 1));
		len->setFlags(Qt::ItemIsEnabled);
		table->setItem(i, 2, len);
	}
	table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
	auto *height = mmBox(50, 500, 1, &dialog);
	height->setToolTip(tr("How far the terminals reach across the rail"));
	auto *form = new QFormLayout;
	form->addRow(tr("Height of the terminals"), height);
	auto *hint = new QLabel(tr("The width of each terminal is the one of the terminal strip editor; "
							   "a terminal without one counts with the reference width."), &dialog);
	hint->setWordWrap(true);
	auto *buttons = okCancel(&dialog);
	buttons->button(QDialogButtonBox::Ok)->setText(tr("Place"));
	auto *box = new QVBoxLayout(&dialog);
	box->addWidget(table, 1);
	box->addLayout(form);
	box->addWidget(hint);
	box->addWidget(buttons);
	if (dialog.exec() != QDialog::Accepted) return;

	QStringList left_out;
	for (int i = 0; i < strips.size(); ++i) {
		if (table->item(i, 0)->checkState() != Qt::Checked) continue;
		if (!PanelBuilder::placeTerminalStrip(surface, strips.at(i)->name(), widths.at(i), height->value()))
			left_out << strips.at(i)->name();
	}
	refreshHoleView();
	if (!left_out.isEmpty())
		QMessageBox::information(m_editor, tr("Cabinet layout"),
								 tr("No DIN rail with room for: %1").arg(left_out.join(QStringLiteral(", "))));
}

void PanelMenu::toggleHoleView(bool on)
{
	delete m_overlay;
	m_overlay_diagram = nullptr;
	if (!on) return;
	Diagram *d = diagram();
	if (!d) return;
	auto *overlay = new PanelHoleOverlay(d);
	d->addItem(overlay);
	m_overlay = overlay;
	m_overlay_diagram = d;
		// it follows every change of the folio
	connect(d->project()->undoStack(), &QUndoStack::indexChanged, overlay, [overlay]() {overlay->refresh();});
	overlay->refresh();
}

void PanelMenu::refreshHoleView()
{
	if (auto *overlay = dynamic_cast<PanelHoleOverlay *>(m_overlay.data())) overlay->refresh();
}

/**
	@brief PanelMenu::exportDxf
	One DXF per mounting surface of the folio into a folder, named after
	the surface (PanelDxf::fileNames(): two surfaces of the same name do
	not share a file); the paths written, what was left out and the cut
	list are shown after.
*/
void PanelMenu::exportDxf()
{
	Diagram *d = diagram();
	if (!d) return;
	const QList<QetShapeItem *> surfaces = PanelLayout::surfaces(d);
	if (surfaces.isEmpty()) {
		QMessageBox::information(m_editor, tr("Cabinet layout"), tr("This folio has no mounting surface."));
		return;
	}
	QDialog dialog(m_editor);
	dialog.setWindowTitle(tr("Export drilling patterns (DXF)"));
	auto *labels = new QCheckBox(tr("Label each hole with what made it (layer LABEL)"), &dialog);
	auto *core = new QCheckBox(tr("Tapped holes as their core drill instead of the nominal size"), &dialog);
	auto *box = new QVBoxLayout(&dialog);
	box->addWidget(labels);
	box->addWidget(core);
	box->addWidget(okCancel(&dialog));
	if (dialog.exec() != QDialog::Accepted) return;
	const QString dir = QFileDialog::getExistingDirectory(m_editor, tr("Folder for the DXF files"));
	if (dir.isEmpty()) return;

	PanelDxf::Options options;
	options.labels = labels->isChecked();
	options.thread_core = core->isChecked();
	QStringList report, names;
	for (QetShapeItem *surface : surfaces) names << PanelLayout(surface).name();
	const QStringList files = PanelDxf::fileNames(names);
	for (int i = 0; i < surfaces.size(); ++i) {
		const PanelLayout layout(surfaces.at(i));
		const QString path = QDir(dir).filePath(files.at(i));
		QString error;
		if (PanelDxf::write(layout, path, options, &error))
			report << tr("%1: %n hole(s)", nullptr, int(layout.holes().size())).arg(QDir::toNativeSeparators(path));
		else
			report << tr("%1: not written: %2").arg(QDir::toNativeSeparators(path), error);
		for (const QString &c : layout.cutList()) report << QStringLiteral("  ") + c;
		for (const QString &w : layout.warnings()) report << QStringLiteral("  ! ") + w;
	}
	QMessageBox::information(m_editor, tr("Export drilling patterns (DXF)"), report.join(QLatin1Char('\n')));
}

/**
	@brief PanelMenu::buildAssistant
	"Build cabinet layout...": the steps of this menu in one window that
	stays open beside the folio.
*/
void PanelMenu::buildAssistant()
{
	PanelAssistant::Actions a;
	a.surface = [this]() {insertSurface();};
	a.devices = [this]() {placeDevices();};
	a.terminals = [this]() {placeTerminalStrips();};
	a.check = [this]() {showCheck();};
	a.dxf = [this]() {exportDxf();};
	a.wire_list = [this]() {exportWireList();};
	a.current = [this]() {return diagram();};
	auto *assistant = new PanelAssistant(diagram(), a, m_editor);
	assistant->show();
}

/**
	@brief PanelMenu::showCheck
	The layout check as a side panel of the editor, made the first time
	it is asked for.
*/
void PanelMenu::showCheck()
{
	if (!m_check_dock) {
		m_check_dock = new PanelCheckDock(m_editor);
		m_check_dock->setDiagramSource([this]() {return diagram();});
		m_editor->addDockWidget(Qt::RightDockWidgetArea, m_check_dock);
	}
	m_check_dock->show();
	m_check_dock->raise();
	m_check_dock->refresh();
}

/**
	@brief PanelMenu::exportWireList
	The wire list of every mounting surface of the folio in one CSV file
	(PanelWiring), with a reserve at each end of a wire for the cut length.
*/
void PanelMenu::exportWireList()
{
	Diagram *d = diagram();
	if (!d) return;
	const QList<QetShapeItem *> surfaces = PanelLayout::surfaces(d);
	if (surfaces.isEmpty()) {
		QMessageBox::information(m_editor, tr("Cabinet layout"), tr("This folio has no mounting surface."));
		return;
	}
	QDialog dialog(m_editor);
	dialog.setWindowTitle(tr("Export wire list (CSV)"));
	auto *reserve = mmBox(0, 1000, 0, &dialog);
	reserve->setToolTip(tr("Added at each end of a wire to its cut length"));
	auto *form = new QFormLayout;
	form->addRow(tr("Reserve at each end"), reserve);
	auto *hint = new QLabel(tr("The wires join the devices of a mounting surface that one potential of the schematic "
							   "joins, the shortest way through the cable ducts. The cross-section is the one written "
							   "on the conductors of the potential."), &dialog);
	hint->setWordWrap(true);
	auto *box = new QVBoxLayout(&dialog);
	box->addLayout(form);
	box->addWidget(hint);
	box->addWidget(okCancel(&dialog));
	if (dialog.exec() != QDialog::Accepted) return;
	const QString path = QFileDialog::getSaveFileName(m_editor, tr("Export wire list (CSV)"), QString(),
													  tr("CSV files (*.csv)"));
	if (path.isEmpty()) return;

	QString csv;
	int wires = 0;
	for (QetShapeItem *surface : surfaces) {
		const PanelLayout layout(surface);
		const PanelWiring wiring = PanelWiring::route(layout);
		wires += int(wiring.runs.size());
		if (surfaces.size() > 1) csv += layout.name() + QLatin1Char('\n');
		csv += wiring.wireListCsv(reserve->value());
	}
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
		QMessageBox::warning(m_editor, tr("Export wire list (CSV)"), file.errorString());
		return;
	}
	file.write(csv.toUtf8());
	QMessageBox::information(m_editor, tr("Export wire list (CSV)"),
							 tr("%1: %n wire(s)", nullptr, wires).arg(QDir::toNativeSeparators(path)));
}

/**
	@brief PanelMenu::show3D
	The 3D view of the layout of the current folio, in a window of its own.
*/
void PanelMenu::show3D()
{
	Diagram *d = diagram();
	if (!d) return;
	auto *dialog = new Panel3DDialog(d, m_editor);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->show();
}

/**
	@brief PanelMenu::assignModel
	Give the selected devices a STEP file of the user's choice for the 3D
	view (their information step_file, relative to the project's folder
	when the project is saved), or take it away again; one undo step.
*/
void PanelMenu::assignModel()
{
	Diagram *d = diagram();
	if (!d) return;
	QList<Element *> elements;
	for (QGraphicsItem *item : d->selectedItems())
		if (auto *e = dynamic_cast<Element *>(item))
			if (!e->parentItem()) elements << e;
	if (elements.isEmpty()) {
		QMessageBox::information(m_editor, tr("Assign STEP model"),
								 tr("Select the devices on the folio first."));
		return;
	}
	bool have_model = false;
	for (Element *e : std::as_const(elements))
		have_model = have_model || !e->elementInformations().value(Panel3D::modelKey()).toString().isEmpty();

	QString file;
	if (have_model) {
		QMessageBox box(QMessageBox::Question, tr("Assign STEP model"),
						tr("A selected device already has a STEP model."), QMessageBox::Cancel, m_editor);
		QPushButton *choose = box.addButton(tr("Choose another file..."), QMessageBox::AcceptRole);
		QPushButton *remove = box.addButton(tr("Remove the model"), QMessageBox::DestructiveRole);
		box.exec();
		if (box.clickedButton() != choose && box.clickedButton() != remove) return;
		if (box.clickedButton() == choose) have_model = false;
	}
	if (!have_model) {
		QString dir;
		if (d->project() && !d->project()->filePath().isEmpty())
			dir = QFileInfo(d->project()->filePath()).absolutePath();
		file = QFileDialog::getOpenFileName(m_editor, tr("Assign STEP model"), dir,
											tr("STEP files (*.stp *.step *.STP *.STEP)"));
		if (file.isEmpty()) return;
			// kept relative to the project, so the two can move together
		if (!dir.isEmpty()) file = QDir(dir).relativeFilePath(file);
	}

	QMap<QPointer<Element>, QPair<DiagramContext, DiagramContext>> changes;
	for (Element *e : std::as_const(elements)) {
		const DiagramContext old_info = e->elementInformations();
		DiagramContext new_info = old_info;
		if (file.isEmpty()) new_info.remove(Panel3D::modelKey());
		else new_info.addValue(Panel3D::modelKey(), file);
		if (new_info != old_info) changes.insert(e, qMakePair(old_info, new_info));
	}
	if (changes.isEmpty()) return;
	auto *undo = new ChangeElementInformationCommand(changes);
	undo->setText(file.isEmpty() ? tr("Remove STEP model") : tr("Assign STEP model"));
	d->undoStack().push(undo);
}

/**
	@brief PanelMenu::showHeatBalance
	The heat balance of the enclosure of the selected mounting surface,
	else of the first one of the folio.
*/
void PanelMenu::showHeatBalance()
{
	Diagram *d = diagram();
	if (!d) return;
	QetShapeItem *surface = targetSurface(d);
	if (!surface) {
		QMessageBox::information(m_editor, tr("Cabinet layout"), tr("This folio has no mounting surface."));
		return;
	}
	PanelClimateDialog dialog(surface, m_editor);
	dialog.exec();
}
