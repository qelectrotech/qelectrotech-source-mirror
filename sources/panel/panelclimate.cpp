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
#include "panelclimate.h"

#include "panelcommands.h"
#include "panellayout.h"
#include "../ElementsCollection/elementslocation.h"
#include "../diagram.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/qetshapeitem.h"
#include "../qetproject.h"
#include "../undocommand/changeelementinformationcommand.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QUndoStack>
#include <QVBoxLayout>

namespace {
QString fmt(double v, int decimals = 1)
{
	return QLocale().toString(v, 'f', decimals);
}

double number(QString text, bool *ok = nullptr)
{
	return text.replace(QLatin1Char(','), QLatin1Char('.')).trimmed().toDouble(ok);
}

	// a power loss as typed into the table, in the decimal point of the locale
QString editText(double watts)
{
	return QString::number(watts, 'g', 10).replace(QLatin1Char('.'), QLocale().decimalPoint());
}

	// a power loss read from text: false when empty or not a number
bool lossFrom(const QString &text, double *watts)
{
	if (text.trimmed().isEmpty()) return false;
	bool ok = false;
	const double v = number(text, &ok);
	if (!ok) return false;
	*watts = qMax(0.0, v);
	return true;
}

	// The surface factors b of IEC/TR 60890 (table of the effective
	// cooling surface A_e = sum(A_0 * b)); the floor is not counted.
constexpr double kTopExposed = 1.4;
constexpr double kTopCovered = 0.7;
constexpr double kSideExposed = 0.9;
constexpr double kSideCovered = 0.5;
}

/* ------------------------------------------------------------------ */

/**
	@brief PanelClimate::effectiveArea
	The effective surface A_e = sum(A_0 * b) of IEC/TR 60890, each face
	A_0 times its surface factor b: an exposed top 1.4, a covered top 0.7,
	an exposed side, front or back 0.9, a covered one (against a wall or a
	neighbouring enclosure) 0.5; the floor does not count.
	Which faces are covered follows from the installation:
	1 single, free; 2 single, against a wall; 3 first or last of a row,
	free; 4 first or last of a row, against a wall; 5 middle of a row,
	free; 6 middle of a row, against a wall; 7 as 6 with the top covered.
	@param width_m, height_m, depth_m outside sizes in metres
*/
double PanelClimate::effectiveArea(int installation, double width_m, double height_m, double depth_m)
{
	installation = qBound(1, installation, 7);
	const bool wall = installation == 2 || installation == 4 || installation >= 6;
	const int neighbours = installation <= 2 ? 0 : installation <= 4 ? 1 : 2;
	const double top = installation == 7 ? kTopCovered : kTopExposed;
	const double front_back = kSideExposed + (wall ? kSideCovered : kSideExposed);
	const double sides = (2 - neighbours) * kSideExposed + neighbours * kSideCovered;
	return top * width_m * depth_m + front_back * width_m * height_m + sides * depth_m * height_m;
}

QString PanelClimate::installationName(int installation)
{
	switch (installation) {
		case 1: return tr("Single enclosure, free-standing");
		case 2: return tr("Single enclosure, against a wall");
		case 3: return tr("First or last of a row, free-standing");
		case 4: return tr("First or last of a row, against a wall");
		case 5: return tr("Middle of a row, free-standing");
		case 6: return tr("Middle of a row, against a wall");
		case 7: return tr("Middle of a row, against a wall, top covered");
		default: return QString();
	}
}

bool PanelClimate::powerLoss(Element *element, bool in_definition, double *watts)
{
	if (!element) return false;
	if (!in_definition)
		return lossFrom(element->elementInformations().value(QStringLiteral("power_loss_w")).toString(), watts);
		// an element placed before its definition had the value
	const QDomElement infos = element->location().xml().firstChildElement(QStringLiteral("elementInformations"));
	for (QDomElement i = infos.firstChildElement(QStringLiteral("elementInformation")); !i.isNull();
		 i = i.nextSiblingElement(QStringLiteral("elementInformation")))
		if (i.attribute(QStringLiteral("name")) == QLatin1String("power_loss_w"))
			return lossFrom(i.text(), watts);
	return false;
}

/**
	@brief PanelClimate::airFactor
	f = 3600 s/h / (rho * c_p) in m³ K / (W h), so that a fan moving
	V = f * Q / dT takes away Q watts while the air warms by dT.
	Dry air from the constants of the ISO standard atmosphere (ISO 2533):
	sea-level pressure p = 101325 Pa, gas constant R = 287.05287 J/(kg K),
	ratio of specific heats kappa = 1.4; rho = p / (R * T) (ideal gas) and
	c_p = kappa * R / (kappa - 1) = 1004.7 J/(kg K). At 25 °C f = 3.03.
	Thinner air higher up makes f larger: not counted.
	@param air_c temperature of the air the fan moves, °C
*/
double PanelClimate::airFactor(double air_c)
{
	constexpr double p = 101325;
	constexpr double r = 287.05287;
	constexpr double kappa = 1.4;
	const double t = qMax(1.0, air_c + 273.15);
	const double rho = p / (r * t);
	const double cp = kappa * r / (kappa - 1);
	return 3600 / (rho * cp);
}

PanelClimate PanelClimate::compute(QetShapeItem *surface)
{
	return compute(surface, surface ? surface->panelData().climate : PanelClimateSettings());
}

PanelClimate PanelClimate::compute(QetShapeItem *surface, const PanelClimateSettings &settings)
{
	PanelClimate c;
	c.settings = settings;
	if (!surface || surface->panelData().role != PanelData::Surface) {
		c.evaluate();
		return c;
	}
	const PanelLayout layout(surface);
	c.name = layout.name();

		// the size: given, else the mounting surface with a margin on
		// every side and the deepest device with room in front of it
		// (an estimate of this program, said so in the dialog)
	double deepest = 0;
	for (const PanelDevice &d : layout.devices()) deepest = qMax(deepest, d.depth_mm);
	c.width_mm = settings.width_mm > 0 ? settings.width_mm : layout.widthMm() + 2 * kMarginMm;
	c.height_mm = settings.height_mm > 0 ? settings.height_mm : layout.heightMm() + 2 * kMarginMm;
	c.depth_mm = settings.depth_mm > 0 ? settings.depth_mm : qMax(kMinDepthMm, deepest + kDepthMarginMm);
	c.size_estimated = settings.width_mm <= 0 || settings.height_mm <= 0 || settings.depth_mm <= 0;

		// the value of a device: its own on the layout, else its symbol's,
		// else the one of the device of the schematic of the same label
		// (the largest, when several elements carry one: a coil and its
		// contacts). The fallback is kept for the dialog, where clearing
		// the own value brings it back.
	QHash<QString, double> wanted;      // label -> W, < 0: none found
	for (const PanelDevice &d : layout.devices()) {
		if (!d.element) continue;
		const QString of = d.element->elementInformations().value(QStringLiteral("panel_of")).toString();
			// terminal strips: left out (a few mW per terminal)
		if (of.startsWith(QLatin1String("strip:"))) continue;
		Device x;
		x.element = d.element;
		x.designation = d.designation;
		x.own = powerLoss(d.element, false, &x.watts);
		if (powerLoss(d.element, true, &x.fallback_watts)) x.fallback_source = tr("symbol");
		else if (!of.isEmpty()) wanted.insert(of, -1);
		c.devices << x;
	}
	auto *diagram = qobject_cast<Diagram *>(surface->scene());
	if (!wanted.isEmpty() && diagram && diagram->project()) {
		for (Diagram *folio : diagram->project()->diagrams()) {
			if (!PanelLayout::surfaces(folio).isEmpty()) continue;
			for (Element *e : folio->elements()) {
				const auto it = wanted.find(e->actualLabel().trimmed());
				double w = 0;
				if (it != wanted.end() && (powerLoss(e, false, &w) || powerLoss(e, true, &w)))
					it.value() = qMax(it.value(), w);
			}
		}
	}
	for (Device &x : c.devices) {
		if (x.fallback_source.isEmpty()) {
			const double w = wanted.value(x.element->elementInformations()
											  .value(QStringLiteral("panel_of")).toString(), -1);
			if (w >= 0) {
				x.fallback_watts = w;
				x.fallback_source = tr("schematic");
			}
		}
		if (x.own) x.source = tr("layout");
		else {
			x.watts = x.fallback_watts;
			x.source = x.fallback_source;
		}
	}
	c.evaluate();
	return c;
}

/**
	@brief PanelClimate::evaluate
	The heat balance of the enclosure, T_u the air outside, T_i the air
	inside (the numbers are the ones in the code below):

	1. P = g * sum(P_i) + P_x: the devices' power loss times the share g
	   of it there at the same time, plus a further loss P_x (wiring,
	   busbars). g is a planning value of the user; a circuit loaded with
	   a rated diversity factor RDF of its current (IEC 61439-1) has
	   about RDF² of the power loss at rated current.
	2. A_e = sum(A_0 * b), surface factors of IEC/TR 60890
	   (effectiveArea()).
	3. Heat through the walls Q_w = k * A_e * (T_i - T_u): the heat
	   transmission of a building element, U = 1 / R_T with
	   R_T = R_si + R_wall + R_se (EN ISO 6946). The default k is
	   1 / (0.13 + 0.13) m² K / W: still air on both sides of a thin metal
	   wall, whose own resistance is negligible.
	4. Without cooling Q_w = P (steady state): dT = P / (k * A_e),
	   T_i = T_u + dT. Derived from 3.
	5. Cooling to keep T_i,max: Q_c = P - k * A_e * (T_i,max - T_u),
	   none when Q_c <= 0. Derived from 3; when the outside is warmer
	   than allowed inside, the walls bring heat in and Q_c > P.
	6. Heating to keep T_i,min at T_u,min with the devices off:
	   Q_h = k * A_e * (T_i,min - T_u,min), none when Q_h <= 0. Derived
	   from 3; the devices' own heat is not counted, as it is missing
	   while they are switched off.
	7. When T_u < T_i,max: a filter fan of V = f * Q_c / (T_i,max - T_u)
	   (airFactor() at T_u, the air it takes in), or an air/air heat
	   exchanger of Q_c / (T_i,max - T_u) in W/K. Derived from the heat
	   the air takes away, Q = rho * c_p * V * dT.
*/
void PanelClimate::evaluate()
{
	device_w = 0;
	without_loss = 0;
	for (const Device &d : std::as_const(devices)) {
		device_w += qMax(0.0, d.watts);
		if (d.watts <= 0 && d.source.isEmpty()) ++without_loss;
	}
	const PanelClimateSettings &s = settings;
	power_w = s.simultaneity * device_w + s.extra_w;                            // 1
	area_m2 = effectiveArea(s.installation, width_mm / 1000, height_mm / 1000,
							depth_mm / 1000);                                   // 2
	wall_w_k = s.k * area_m2;                                                   // 3
	rise_k = wall_w_k > 0 ? power_w / wall_w_k : 0;                             // 4
	inside_c = s.ambient_c + rise_k;
	cooling_w = power_w - wall_w_k * (s.inside_c - s.ambient_c);                // 5
	heating_w = wall_w_k * (s.inside_min_c - s.ambient_min_c);                  // 6
	fan_m3h = 0;
	exchanger_w_k = 0;
	const double dt = s.inside_c - s.ambient_c;
	if (needsCooling() && dt > 0) {                                             // 7
		fan_m3h = airFactor(s.ambient_c) * cooling_w / dt;
		exchanger_w_k = cooling_w / dt;
	}
}

/* ------------------------------------------------------------------ */

PanelClimateDialog::PanelClimateDialog(QetShapeItem *surface, QWidget *parent) :
	QDialog(parent),
	m_surface(surface)
{
	setWindowTitle(tr("Heat balance of the enclosure"));
	const PanelClimateSettings own = surface ? surface->panelData().climate : PanelClimateSettings();
	m_stored = own;
	PanelClimateSettings worked_out = own;
	worked_out.width_mm = worked_out.height_mm = worked_out.depth_mm = 0;
	m_base = PanelClimate::compute(surface, worked_out);

	auto spin = [this](double value, double lo, double hi, int decimals, const QString &suffix) {
		auto *b = new QDoubleSpinBox(this);
		b->setRange(lo, hi);
		b->setDecimals(decimals);
		b->setSuffix(suffix);
		b->setValue(value);
			// rounded to its decimals and clamped to its range: settings()
			// keeps the stored value while the box still shows this one
		b->setProperty("loaded", b->value());
		connect(b, &QDoubleSpinBox::valueChanged, this, &PanelClimateDialog::recompute);
		return b;
	};
	const QString celsius = QStringLiteral(" °C");
	m_installation = new QComboBox(this);
	for (int i = 1; i <= 7; ++i) m_installation->addItem(PanelClimate::installationName(i), i);
	m_installation->setCurrentIndex(qBound(1, own.installation, 7) - 1);
	m_stored_installation = m_installation->currentIndex();
	m_installation->setToolTip(tr("Which faces of the enclosure give off heat (surface factors of IEC/TR 60890)"));
	connect(m_installation, &QComboBox::currentIndexChanged, this, &PanelClimateDialog::recompute);
	m_ambient = spin(own.ambient_c, -50, 80, 1, celsius);
	m_inside = spin(own.inside_c, -50, 100, 1, celsius);
	m_inside->setToolTip(tr("The warmest air the devices allow inside the enclosure"));
	m_ambient_min = spin(own.ambient_min_c, -50, 80, 1, celsius);
	m_inside_min = spin(own.inside_min_c, -50, 100, 1, celsius);
	m_inside_min->setToolTip(tr("The coldest air the devices allow inside the enclosure"));
	m_k = spin(own.k, 0.1, 100, 2, QStringLiteral(" W/(m²·K)"));
	m_k->setToolTip(tr("Heat transfer coefficient of the walls. 3.85 is 1/(0.13 + 0.13): "
					   "still air on both sides of a thin metal wall (EN ISO 6946)"));
	m_simultaneity = spin(own.simultaneity, 0, 1, 2, QString());
	m_simultaneity->setSingleStep(0.1);
	m_simultaneity->setToolTip(tr("The share of the devices' power loss there at the same time (1: all at full load)"));
	m_extra = spin(own.extra_w, 0, 1e6, 1, QStringLiteral(" W"));
	m_extra->setToolTip(tr("Power loss not in the table: wiring, busbars, devices not on the layout"));
	auto size = [&](double value, double worked) {
		QDoubleSpinBox *b = spin(value, 0, 1e5, 0, QStringLiteral(" mm"));
		b->setSpecialValueText(tr("estimated: %1 mm").arg(fmt(worked, 0)));
		return b;
	};
	m_width = size(own.width_mm, m_base.width_mm);
	m_height = size(own.height_mm, m_base.height_mm);
	m_depth = size(own.depth_mm, m_base.depth_mm);

	auto *conditions = new QGroupBox(tr("Enclosure"), this);
	auto *form = new QFormLayout(conditions);
	form->addRow(tr("Installation:"), m_installation);
	form->addRow(tr("Width:"), m_width);
	form->addRow(tr("Height:"), m_height);
	form->addRow(tr("Depth:"), m_depth);
	form->addRow(tr("Heat transfer of the walls k:"), m_k);
	form->addRow(tr("Highest ambient temperature:"), m_ambient);
	form->addRow(tr("Highest inside temperature allowed:"), m_inside);
	form->addRow(tr("Lowest ambient temperature:"), m_ambient_min);
	form->addRow(tr("Lowest inside temperature allowed:"), m_inside_min);
	form->addRow(tr("Simultaneity factor:"), m_simultaneity);
	form->addRow(tr("Further power loss:"), m_extra);

	m_table = new QTableWidget(int(m_base.devices.size()), 3, this);
	m_table->setHorizontalHeaderLabels({tr("Device"), tr("Power loss (W)"), tr("From")});
	m_table->verticalHeader()->hide();
	m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
	m_table->setToolTip(tr("The power loss of each device; a value typed here, 0 included, is kept by "
						   "the device on the layout (information power_loss_w). Clear the cell to take "
						   "the value of the symbol or the schematic again."));
	for (int i = 0; i < m_base.devices.size(); ++i) {
		const PanelClimate::Device &d = m_base.devices.at(i);
		m_rows << Row{d.own, d.own ? d.watts : 0};
		auto *name = new QTableWidgetItem(d.designation);
		name->setFlags(name->flags() & ~Qt::ItemIsEditable);
		m_table->setItem(i, 0, name);
			// text, so that a cell can be cleared; empty: no value known
		m_table->setItem(i, 1, new QTableWidgetItem(d.source.isEmpty() ? QString() : editText(d.watts)));
		auto *from = new QTableWidgetItem(d.source);
		from->setFlags(from->flags() & ~Qt::ItemIsEditable);
		m_table->setItem(i, 2, from);
	}
	connect(m_table, &QTableWidget::itemChanged, this, &PanelClimateDialog::powerLossEdited);

	m_result = new QLabel(this);
	m_result->setObjectName(QStringLiteral("panel_climate_result"));
	m_result->setWordWrap(true);
	m_result->setTextFormat(Qt::RichText);
	m_result->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_result->setAlignment(Qt::AlignTop | Qt::AlignLeft);

	auto *top = new QHBoxLayout;
	top->addWidget(conditions);
	top->addWidget(m_result, 1);
	auto *hint = new QLabel(tr("A guide value for planning: even power loss, mixed air inside, sea level. "
							   "It does not replace the verification of the temperature rise of IEC 61439-1."), this);
	hint->setWordWrap(true);
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &PanelClimateDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	auto *box = new QVBoxLayout(this);
	box->addLayout(top);
	box->addWidget(m_table, 1);
	box->addWidget(hint);
	box->addWidget(buttons);
	recompute();
}

/**
	@brief PanelClimateDialog::settings
	The conditions as the dialog shows them. A box the user has not
	changed gives the value the surface keeps, not the one it shows
	rounded to its decimals or clamped to its range, so that OK does not
	record a change that was not made.
*/
PanelClimateSettings PanelClimateDialog::settings() const
{
	auto value = [](const QDoubleSpinBox *b, double stored) {
		return b->value() == b->property("loaded").toDouble() ? stored : b->value();
	};
	PanelClimateSettings s;
	s.installation = m_installation->currentIndex() == m_stored_installation
			? m_stored.installation : m_installation->currentData().toInt();
	s.ambient_c = value(m_ambient, m_stored.ambient_c);
	s.inside_c = value(m_inside, m_stored.inside_c);
	s.ambient_min_c = value(m_ambient_min, m_stored.ambient_min_c);
	s.inside_min_c = value(m_inside_min, m_stored.inside_min_c);
	s.k = value(m_k, m_stored.k);
	s.simultaneity = value(m_simultaneity, m_stored.simultaneity);
	s.extra_w = value(m_extra, m_stored.extra_w);
	s.width_mm = value(m_width, m_stored.width_mm);
	s.height_mm = value(m_height, m_stored.height_mm);
	s.depth_mm = value(m_depth, m_stored.depth_mm);
	return s;
}

PanelClimate PanelClimateDialog::current() const
{
	PanelClimate c = m_base;
	c.settings = settings();
	if (c.settings.width_mm > 0) c.width_mm = c.settings.width_mm;
	if (c.settings.height_mm > 0) c.height_mm = c.settings.height_mm;
	if (c.settings.depth_mm > 0) c.depth_mm = c.settings.depth_mm;
	c.size_estimated = c.settings.width_mm <= 0 || c.settings.height_mm <= 0 || c.settings.depth_mm <= 0;
	for (int i = 0; i < c.devices.size() && i < m_rows.size(); ++i) {
		PanelClimate::Device &d = c.devices[i];
		d.own = m_rows.at(i).own;
		d.watts = d.own ? m_rows.at(i).watts : d.fallback_watts;
		d.source = d.own ? PanelClimate::tr("layout") : d.fallback_source;
	}
	c.evaluate();
	return c;
}

/**
	@brief PanelClimateDialog::powerLossEdited
	A power loss typed in, 0 included, is the device's own value; a cell
	cleared drops it and shows the symbol's or the schematic's again;
	text that is not a number puts the cell back.
*/
void PanelClimateDialog::powerLossEdited(QTableWidgetItem *item)
{
	const int i = item ? item->row() : -1;
	if (!item || item->column() != 1 || i < 0 || i >= m_rows.size()) return;
	const PanelClimate::Device &d = m_base.devices.at(i);
	Row &row = m_rows[i];
	double w = 0;
	if (item->text().trimmed().isEmpty()) row.own = false;
	else if (lossFrom(item->text(), &w)) row = Row{true, w};
	{
		const QSignalBlocker blocker(m_table);
		if (row.own) item->setText(editText(row.watts));
		else item->setText(d.fallback_source.isEmpty() ? QString() : editText(d.fallback_watts));
		if (QTableWidgetItem *from = m_table->item(i, 2))
			from->setText(row.own ? PanelClimate::tr("layout") : d.fallback_source);
	}
	recompute();
}

void PanelClimateDialog::recompute()
{
	if (!m_result) return;
	const PanelClimate c = current();
	const PanelClimateSettings &s = c.settings;
	QString html = QStringLiteral("<p><b>%1</b></p>").arg(c.name.toHtmlEscaped());
	if (c.size_estimated)
		html += QStringLiteral("<p>%1</p>").arg(tr("A size not given is estimated from the mounting surface."));
	html += QStringLiteral("<table cellspacing=\"2\">");
	auto row = [&](const QString &what, const QString &value) {
		html += QStringLiteral("<tr><td>%1</td><td align=\"right\">&nbsp;&nbsp;<b>%2</b></td></tr>").arg(what, value);
	};
	row(tr("Power loss of the devices"), tr("%1 W").arg(fmt(c.device_w)));
	if (c.without_loss) row(tr("Devices without power loss"), QString::number(c.without_loss));
	row(tr("Power loss counted P"), tr("%1 W").arg(fmt(c.power_w)));
	row(tr("Effective surface A<sub>e</sub>"), tr("%1 m²").arg(fmt(c.area_m2, 2)));
	row(tr("Heat through the walls k·A<sub>e</sub>"), tr("%1 W/K").arg(fmt(c.wall_w_k, 2)));
	row(tr("Temperature rise without cooling"), tr("%1 K").arg(fmt(c.rise_k)));
	row(tr("Inside without cooling"), tr("%1 °C").arg(fmt(c.inside_c)));
	html += QStringLiteral("</table>");
	if (!c.needsCooling()) {
		html += QStringLiteral("<p>%1</p>").arg(tr("No cooling needed: the walls give off the power loss "
												  "below %1 °C inside.").arg(fmt(s.inside_c)));
	} else {
		html += QStringLiteral("<p><b>%1</b></p>").arg(tr("Cooling needed: take away %1 W to keep %2 °C inside.")
														   .arg(fmt(c.cooling_w, 0), fmt(s.inside_c)));
		if (c.fan_m3h > 0) {
			html += QStringLiteral("<ul><li>%1</li><li>%2</li></ul>")
						.arg(tr("Filter fan: at least %1 m³/h").arg(fmt(c.fan_m3h, 0)),
							 tr("Air/air heat exchanger: at least %1 W/K").arg(fmt(c.exchanger_w_k, 1)));
		} else {
			html += QStringLiteral("<p>%1</p>").arg(tr("The air outside is not cooler than allowed inside: "
													  "a fan or a heat exchanger cannot do it."));
		}
	}
	if (c.needsHeating())
		html += QStringLiteral("<p><b>%1</b></p>")
					.arg(tr("Heating needed: bring in %1 W to keep %2 °C inside at %3 °C outside, devices off.")
							 .arg(fmt(c.heating_w, 0), fmt(s.inside_min_c), fmt(s.ambient_min_c)));
	else
		html += QStringLiteral("<p>%1</p>").arg(tr("No heating needed."));
	m_result->setText(html);
}

void PanelClimateDialog::accept()
{
	auto *d = m_surface ? qobject_cast<Diagram *>(m_surface->scene()) : nullptr;
		// a project open read-only keeps what it has
	if (d && d->project() && !d->project()->isReadOnly() && !d->isReadOnly()) {
		auto *macro = new QUndoCommand(tr("edit heat balance of %1").arg(m_base.name));
		PanelData data = m_surface->panelData();
		const PanelClimateSettings s = settings();
		if (data.climate != s) {
			data.climate = s;
			new ChangePanelDataCommand(m_surface, data, macro);
		}
			// a power loss typed in, 0 included, is kept by the device on
			// the layout; a cleared one is removed from it, so that the
			// symbol's or the schematic's counts again
		for (int i = 0; i < m_base.devices.size() && i < m_rows.size(); ++i) {
			const PanelClimate::Device &dev = m_base.devices.at(i);
			const Row &row = m_rows.at(i);
			const bool same = row.own == dev.own && (!row.own || qAbs(row.watts - dev.watts) < 1e-9);
			if (!dev.element || same) continue;
			const DiagramContext old_info = dev.element->elementInformations();
			DiagramContext new_info = old_info;
			if (row.own)
				new_info.addValue(QStringLiteral("power_loss_w"), QString::number(row.watts, 'g', 10), false);
			else
				new_info.remove(QStringLiteral("power_loss_w"));
			new ChangeElementInformationCommand(dev.element, old_info, new_info, macro);
		}
		if (macro->childCount()) d->undoStack().push(macro);
		else delete macro;
	}
	QDialog::accept();
}
