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
#include "conductorproperties.h"
#include <QPainter>
#include <QMetaEnum>
#include <QRegularExpression>
#include <QtDebug>
/**
	Constructeur par defaut
*/
SingleLineProperties::SingleLineProperties() :
	hasGround(true),
	hasNeutral(true),
	is_pen(false),
	phases(1)
{
}

/// Destructeur
SingleLineProperties::~SingleLineProperties()
{
}

/**
	Definit le nombre de phases (0, 1, 2, ou 3)
	@param n Nombre de phases
*/
void SingleLineProperties::setPhasesCount(int n) {
	phases = qBound(0, n, 3);
}

/// @return le nombre de phases (0, 1, 2, ou 3)
unsigned short int SingleLineProperties::phasesCount()
{
	return(phases);
}

/**
	@return true if the singleline conductor should be drawn using the PEN
	(Protective Earth Neutral) representation and if it features the ground and
	the neutral.
*/
bool SingleLineProperties::isPen() const
{
	return(hasNeutral && hasGround && is_pen);
}

/**
	Dessine les symboles propres a un conducteur unifilaire
	@param painter QPainter a utiliser pour dessiner les symboles
	@param direction direction du segment sur lequel les symboles apparaitront
	@param rect rectangle englobant le dessin ; utilise pour specifier a la fois la position et la taille du dessin
*/
void SingleLineProperties::draw(QPainter *painter,
				QET::ConductorSegmentType direction,
				const QRectF &rect) {
	// s'il n'y a rien a dessiner, on retourne immediatement
	if (!hasNeutral && !hasGround && !phases) return;

	// prepare le QPainter
	painter -> save();
	QPen pen(painter -> pen());
	pen.setCapStyle(Qt::FlatCap);
	pen.setJoinStyle(Qt::MiterJoin);
	pen.setStyle(Qt::SolidLine);
	pen.setWidthF(1);
	painter -> setPen(pen);
	painter -> setRenderHint(QPainter::Antialiasing, true);

	uint symbols_count = (hasNeutral ? 1 : 0) + (hasGround ? 1 : 0) - (isPen() ? 1 : 0) + phases;
	qreal interleave_base = (direction == QET::Horizontal ? rect.width() : rect.height());
	qreal interleave = interleave_base / (symbols_count + 1);;
	qreal symbol_width = interleave_base / 12;

	for (uint i = 1 ; i <= symbols_count ; ++ i) {
		// dessine le tronc du symbole
		QPointF symbol_p1, symbol_p2;
		if (direction == QET::Horizontal) {
			symbol_p1 = QPointF(rect.x() + (i * interleave) + symbol_width, rect.y() + rect.height() * 0.75);
			symbol_p2 = QPointF(rect.x() + (i * interleave) - symbol_width, rect.y() + rect.height() * 0.25);
		} else {
			symbol_p2 = QPointF(rect.x() + rect.width() * 0.75, rect.y() + (i * interleave) - symbol_width);
			symbol_p1 = QPointF(rect.x() + rect.width() * 0.25, rect.y() + (i * interleave) + symbol_width);
		}
		painter -> drawLine(QLineF(symbol_p1, symbol_p2));

		// dessine le reste des symboles terre et neutre
		if (isPen()) {
			if (i == 1) {
				drawPen(painter, direction, symbol_p2, symbol_width);
			}
		} else {
			if (hasGround && i == 1) {
				drawGround(painter, direction, symbol_p2, symbol_width * 2.0);
			} else if (hasNeutral && ((i == 1 && !hasGround) || (i == 2 && hasGround))) {
				drawNeutral(painter, symbol_p2, symbol_width * 1.5);
			}
		}
	}
	painter -> restore();
}

/**
	Dessine le segment correspondant au symbole de la terre sur un conducteur unifilaire
	@param painter QPainter a utiliser pour dessiner le segment
	@param direction direction du segment sur lequel le symbole apparaitra
	@param center centre du segment
	@param size taille du segment
*/
void SingleLineProperties::drawGround(QPainter *painter,
				      QET::ConductorSegmentType direction,
				      QPointF center,
				      qreal size) {
	painter -> save();

	// prepare le QPainter
	painter -> setRenderHint(QPainter::Antialiasing, false);
	QPen pen2(painter -> pen());
	pen2.setCapStyle(Qt::SquareCap);
	painter -> setPen(pen2);

	// dessine le segment representant la terre
	qreal half_size = size / 2.0;
	QPointF offset_point(
		(direction == QET::Horizontal) ? half_size : 0.0,
		(direction == QET::Horizontal) ? 0.0 : half_size
	);
	painter -> drawLine(
		QLineF(
			center + offset_point,
			center - offset_point
		)
	);

	painter -> restore();
}

/**
	Dessine le cercle correspondant au symbole du neutre sur un conducteur unifilaire
	@param painter QPainter a utiliser pour dessiner le segment
	@param center centre du cercle
	@param size diametre du cercle
*/
void SingleLineProperties::drawNeutral(
		QPainter *painter,
		QPointF center,
		qreal size)
{
	painter -> save();

	// prepare le QPainter
	if (painter -> brush() == Qt::NoBrush) painter -> setBrush(Qt::black);
	painter -> setPen(Qt::NoPen);

	// desine le cercle representant le neutre
	painter -> drawEllipse(
		QRectF(
			center - QPointF(size / 2.0, size / 2.0),
			QSizeF(size, size)
		)
	);

	painter -> restore();
}

/**
	@brief SingleLineProperties::drawPen
	Draw the PEN (Protective Earth Neutral) symbol using
	\a painter at position \a center, using a size hint of \a size.
	@param painter
	@param direction :
	Indicate the direction of the underlying conductor segment
	@param center
	@param size
*/
void SingleLineProperties::drawPen(QPainter *painter,
				   QET::ConductorSegmentType direction,
				   QPointF center,
				   qreal size) {
	painter -> save();

	//painter -> setBrush(Qt::white);
	// desine le cercle representant le neutre
	//painter -> drawEllipse(
	//	QRectF(
	//		center - QPointF(size * 1.5 / 2.0, size * 1.5 / 2.0),
	//		QSizeF(size * 1.5, size * 1.5)
	//	)
	//);
	drawNeutral(painter, center, size * 1.5);

	int offset = (size * 1.5 / 2.0);
	QPointF pos = center + (direction == QET::Horizontal ? QPointF(0.0, -offset - 0.5) : QPointF(offset + 0.5, 0.0));
	drawGround(painter, direction, pos, 2.0 * size);
	painter -> restore();
}

/**
	Exporte les parametres du conducteur unifilaire sous formes d'attributs XML
	ajoutes a l'element e.
	@param e Element XML auquel seront ajoutes des attributs
*/
void SingleLineProperties::toXml(QDomElement &e) const
{
	for (const auto &attribute : attributes())
		e.setAttribute(attribute.first, attribute.second);
}

/**
	@brief SingleLineProperties::attributes
	@return the attributes toXml() writes, in its order
*/
QList<QPair<QString, QString>> SingleLineProperties::attributes() const
{
	QList<QPair<QString, QString>> a;
	a << qMakePair(QStringLiteral("ground"), QString::fromLatin1(hasGround ? "true" : "false"));
	a << qMakePair(QStringLiteral("neutral"), QString::fromLatin1(hasNeutral ? "true" : "false"));
	a << qMakePair(QStringLiteral("phase"), QString::number(phases));
	if (isPen()) a << qMakePair(QStringLiteral("pen"), QStringLiteral("true"));
	return a;
}

/**
	Importe les parametres du conducteur unifilaire a partir des attributs XML
	de l'element e
	@param e Element XML dont les attributs seront lus
*/
void SingleLineProperties::fromXml(QDomElement &e) {
	hasGround  = e.attribute("ground")  == "true";
	hasNeutral = e.attribute("neutral") == "true";
	setPhasesCount(e.attribute("phase").toInt());
	is_pen = (hasGround && hasNeutral && e.attribute("pen", "false") == "true");
}

/**
	Constructeur : par defaut, les proprietes font un conducteur
	multifilaire noir dont le texte est "_"
*/
ConductorProperties::ConductorProperties() :
	type(Multi),
	color(Qt::black),
	text_color(Qt::black),
	text("_"),
	text_size(9),
	cond_size(1),
	verti_rotate_text(270),
	horiz_rotate_text(0),
	m_show_text(true),
	m_one_text_per_folio(false),
	style(Qt::SolidLine)
{}

/**
	Destructeur
*/
ConductorProperties::~ConductorProperties()
{
}


/**
	@brief ConductorProperties::toXml
	Export conductor properties to the XML element 'e'
	@param e the xml element
*/
void ConductorProperties::toXml(QDomElement &e) const
{
	for (const auto &attribute : attributes())
		e.setAttribute(attribute.first, attribute.second);
}

/**
	@brief ConductorProperties::attributes
	@return the attributes toXml() writes, in the order it writes them: the
	project database stores a placed wire's properties as these.
*/
QList<QPair<QString, QString>> ConductorProperties::attributes() const
{
	QList<QPair<QString, QString>> a;
	auto add = [&a](const char *name, const QString &value) {
		a << qMakePair(QString::fromLatin1(name), value);
	};
	add("type", typeToString(type));

		//Written only for a medium other than electrical: a wire is saved
		//exactly as it always was
	if (m_medium != TerminalData::Electrical)
		add("medium", TerminalData::mediumToString(m_medium));

	if (color != QColor(Qt::black))
		add("color", color.name());

	add("bicolor", m_bicolor? "true" : "false");
	add("color2", m_color_2.name());
	add("dash-size", QString::number(m_dash_size));

		//Written only when set, so a project without a custom pattern
		//is saved exactly as before
	if (m_dash_pattern != ConductorDashPattern())
	{
		add("custom-dash-pattern", m_dash_pattern.enabled? "true" : "false");
		add("pattern-dash", QString::number(m_dash_pattern.dash, 'g', 17));
		add("pattern-gap", QString::number(m_dash_pattern.gap, 'g', 17));
		add("pattern-dot", QString::number(m_dash_pattern.dot, 'g', 17));
		add("pattern-dot-gap", QString::number(m_dash_pattern.dot_gap, 'g', 17));
	}

	if (type == Single)
		a << singleLineProperties.attributes();

	add("num", text);
	add("text_color", text_color.name());
	add("formula", m_formula);
	add("cable", m_cable);
	if (!m_cable_uuid.isNull())
	{
			//Only written when there is a cable: a conductor which is no
			//part of one keeps whatever cable text it had and no reference
			//at all, so a hand written value is never mistaken for a
			//generated one.
		add("cable_uuid", m_cable_uuid.toString());
		add("cable_slot", QString::number(m_cable_slot));
	}
		//Written only when the cable gives a cross-section
	if (m_section_from_cable)
		add("section_from_cable", QStringLiteral("true"));
		//and, under it, the wire's own when it had one
	if (m_section_from_cable && !m_section_under_cable.isEmpty())
		add("section_under_cable", m_section_under_cable);
	add("bus", m_bus);
	add("function", m_function);
		//Written only when set, so a conductor without a potential type
		//is saved exactly as before
	if (!m_potential_type.isEmpty())
		add("potential_type", m_potential_type);
	add("tension_protocol", m_tension_protocol);
	add("conductor_color", m_wire_color);
	add("conductor_section", m_wire_section);
		//Only written when set: a project which does not use it stays
		//exactly as it was
	if (!m_conductor_type.isEmpty())
		add("conductor_type", m_conductor_type);
	add("numsize", QString::number(text_size));
	add("condsize", QString::number(cond_size));
	add("displaytext", QString::number(m_show_text));
	add("onetextperfolio", QString::number(m_one_text_per_folio));
	add("vertirotatetext", QString::number(verti_rotate_text));
	add("horizrotatetext", QString::number(horiz_rotate_text));
		//Only written when shown: a project without marks stays as it was
	if (m_definition_mark) {
		add("definition_mark", QStringLiteral("1"));
		add("definition_mark_at", QString::number(m_definition_mark_at));
		if (m_definition_mark_hides_text)
			add("definition_mark_hides_text", QStringLiteral("1"));
	}
	if (m_end_labels)
		add("end_labels", QStringLiteral("1"));
		//Only written when set: a project which blocks nothing is saved
		//exactly as before
	if (m_block_global_overwrite)
		add("block_global_overwrite", QStringLiteral("true"));

	QMetaEnum me = QMetaEnum::fromType<Qt::Alignment>();
	add("horizontal-alignment", QString::fromLatin1(me.valueToKey(m_horizontal_alignment)));
	add("vertical-alignment", QString::fromLatin1(me.valueToKey(m_vertical_alignment)));

	QString conductor_style = writeStyle();
	if (!conductor_style.isEmpty())
		add("style", conductor_style);
	return a;
}


/**
	@brief ConductorProperties::fromXml
	Import conductor properties from the attribute of the xml element 'e'
	@param e the xml document
*/
void ConductorProperties::fromXml(QDomElement &e)
{
	m_medium = TerminalData::mediumFromString(e.attribute("medium"));

		// get conductor color
	QColor xml_color= QColor(e.attribute("color"));
	color = (xml_color.isValid()? xml_color : QColor(Qt::black));

	QString bicolor_str = e.attribute("bicolor", "false");
	m_bicolor = bicolor_str == "true"? true : false;

	QColor xml_color_2 = QColor(e.attribute("color2"));
	m_color_2 = xml_color_2.isValid()? xml_color_2 : QColor(Qt::black);

	m_dash_size = e.attribute("dash-size", QString::number(1)).toInt();

	m_dash_pattern = ConductorDashPattern();
	m_dash_pattern.enabled = e.attribute("custom-dash-pattern", "false") == "true";
	m_dash_pattern.dash    = e.attribute("pattern-dash", "6").toDouble();
	m_dash_pattern.gap     = e.attribute("pattern-gap", "4").toDouble();
	m_dash_pattern.dot     = e.attribute("pattern-dot", "1").toDouble();
	m_dash_pattern.dot_gap = e.attribute("pattern-dot-gap", "4").toDouble();
	if (!m_dash_pattern.valid())
		m_dash_pattern = ConductorDashPattern();

		// read style of conductor
	readStyle(e.attribute("style"));

	if (e.attribute("type") == typeToString(Single))
	{
			// get specific properties for single conductor
		singleLineProperties.fromXml(e);
		type = Single;
	}
	else
		type = Multi;

	text                 = e.attribute("num");
	// get text color
	QColor xml_text_color= QColor(e.attribute("text_color"));
	text_color = (xml_text_color.isValid()? xml_text_color : QColor(Qt::black));
	m_formula            = e.attribute("formula");
	m_cable              = e.attribute("cable");
	m_cable_uuid         = QUuid(e.attribute("cable_uuid"));
	m_cable_slot         = e.attribute("cable_slot", QString::number(-1)).toInt();
	m_section_from_cable = e.attribute("section_from_cable") == QLatin1String("true");
	m_section_under_cable = m_section_from_cable
			? e.attribute("section_under_cable") : QString();
	m_bus                = e.attribute("bus");
	m_function           = e.attribute("function");
	m_potential_type     = e.attribute("potential_type");
	m_tension_protocol   = e.attribute("tension_protocol");
	m_wire_color         = e.attribute("conductor_color");
	m_wire_section       = e.attribute("conductor_section");
	m_conductor_type     = e.attribute("conductor_type");
	text_size            = e.attribute("numsize", QString::number(9)).toInt();
	cond_size            = e.attribute("condsize", QString::number(1)).toDouble();
	m_show_text          = e.attribute("displaytext", QString::number(1)).toInt();
	m_one_text_per_folio = e.attribute("onetextperfolio", QString::number(0)).toInt();
	verti_rotate_text    = e.attribute("vertirotatetext").toDouble();
	horiz_rotate_text    = e.attribute("horizrotatetext").toDouble();
	m_definition_mark    = e.attribute("definition_mark").toInt();
	m_definition_mark_at = e.attribute("definition_mark_at", QStringLiteral("-1")).toDouble();
	m_definition_mark_hides_text = e.attribute("definition_mark_hides_text").toInt();
	m_end_labels         = e.attribute("end_labels").toInt();
	m_block_global_overwrite = e.attribute("block_global_overwrite") == QLatin1String("true");
	if (!qIsFinite(m_definition_mark_at) || m_definition_mark_at > 1) m_definition_mark_at = -1;

	QMetaEnum me = QMetaEnum::fromType<Qt::Alignment>();
	m_horizontal_alignment = Qt::Alignment(
				me.keyToValue(
					e.attribute(
						"horizontal-alignment",
						"AlignBottom"
						).toStdString().data()));
	m_vertical_alignment = Qt::Alignment(
				me.keyToValue(
					e.attribute(
						"vertical-alignment",
						"AlignRight"
						).toStdString().data()));
}

/**
	@param settings Parametres a ecrire
	@param prefix prefixe a ajouter devant les noms des parametres
*/
void ConductorProperties::toSettings(QSettings &settings, const QString &prefix) const
{
	settings.setValue(prefix + "color", color.name());
	settings.setValue(prefix + "bicolor", m_bicolor);
	settings.setValue(prefix + "color2", m_color_2.name());
	settings.setValue(prefix + "dash-size", m_dash_size);
	settings.setValue(prefix + "custom-dash-pattern", m_dash_pattern.enabled);
	settings.setValue(prefix + "pattern-dash", m_dash_pattern.dash);
	settings.setValue(prefix + "pattern-gap", m_dash_pattern.gap);
	settings.setValue(prefix + "pattern-dot", m_dash_pattern.dot);
	settings.setValue(prefix + "pattern-dot-gap", m_dash_pattern.dot_gap);
	settings.setValue(prefix + "style", writeStyle());
	settings.setValue(prefix + "type", typeToString(type));
	settings.setValue(prefix + "text", text);
	settings.setValue(prefix + "text_color", text_color.name());
	settings.setValue(prefix + "formula", m_formula);
	settings.setValue(prefix + "cable", m_cable);
	settings.setValue(prefix + "bus", m_bus);
	settings.setValue(prefix + "function", m_function);
	settings.setValue(prefix + "tension_protocol", m_tension_protocol);
	settings.setValue(prefix + "conductor_color", m_wire_color);
	if (!m_conductor_type.isEmpty())
		settings.setValue(prefix + "conductor_type", m_conductor_type);
	settings.setValue(prefix + "conductor_section", m_wire_section);
	settings.setValue(prefix + "textsize", QString::number(text_size));
	settings.setValue(prefix + "size", QString::number(cond_size));
	settings.setValue(prefix + "displaytext", m_show_text);
	settings.setValue(prefix + "onetextperfolio", m_one_text_per_folio);
	settings.setValue(prefix + "vertirotatetext", QString::number(verti_rotate_text));
	settings.setValue(prefix + "horizrotatetext", QString::number(horiz_rotate_text));
	settings.setValue(prefix + "definition_mark", m_definition_mark);
	settings.setValue(prefix + "definition_mark_hides_text", m_definition_mark_hides_text);
	settings.setValue(prefix + "end_labels", m_end_labels);

	QMetaEnum me = QMetaEnum::fromType<Qt::Alignment>();
	settings.setValue(prefix + "horizontal-alignment", me.valueToKey(m_horizontal_alignment));
	settings.setValue(prefix + "vertical-alignment", me.valueToKey(m_vertical_alignment));

	singleLineProperties.toSettings(settings, prefix);
}

/**
	@param settings Parametres a lire
	@param prefix prefixe a ajouter devant les noms des parametres
*/
void ConductorProperties::fromSettings(QSettings &settings, const QString &prefix)
{
	QColor settings_color = QColor(settings.value(prefix + "color").toString());
	color = (settings_color.isValid()? settings_color : QColor(Qt::black));

	QColor settings_color_2 = QColor(settings.value(prefix + "color2").toString());
	m_color_2 = (settings_color_2.isValid()? settings_color_2 : QColor(Qt::black));

	m_bicolor   = settings.value(prefix + "bicolor", false).toBool();
	m_dash_size = settings.value(prefix + "dash-size", 1).toInt();
	m_dash_pattern = ConductorDashPattern();
	m_dash_pattern.enabled = settings.value(prefix + "custom-dash-pattern", false).toBool();
	m_dash_pattern.dash    = settings.value(prefix + "pattern-dash", 6).toDouble();
	m_dash_pattern.gap     = settings.value(prefix + "pattern-gap", 4).toDouble();
	m_dash_pattern.dot     = settings.value(prefix + "pattern-dot", 1).toDouble();
	m_dash_pattern.dot_gap = settings.value(prefix + "pattern-dot-gap", 4).toDouble();
	if (!m_dash_pattern.valid())
		m_dash_pattern = ConductorDashPattern();

	QString setting_type = settings.value(prefix + "type", typeToString(Multi)).toString();
	type = (setting_type == typeToString(Single)? Single : Multi);

	singleLineProperties.fromSettings(settings, prefix);

	text                 = settings.value(prefix + "text", "_").toString();
	QColor settings_text_color = QColor(settings.value(prefix + "text_color").toString());
	text_color = (settings_text_color.isValid()? settings_text_color : QColor(Qt::black));
	m_formula            = settings.value(prefix + "formula", "").toString();
	m_cable              = settings.value(prefix + "cable", "").toString();
	m_bus                = settings.value(prefix + "bus", "").toString();
	m_function           = settings.value(prefix + "function", "").toString();
	m_tension_protocol   = settings.value(prefix + "tension_protocol", "").toString();
	m_wire_color         = settings.value(prefix + "conductor_color", "").toString();
	m_conductor_type     = settings.value(prefix + "conductor_type", "").toString();
	m_wire_section       = settings.value(prefix + "conductor_section", "").toString();
	text_size            = settings.value(prefix + "textsize", "7").toInt();
		// Saved with QString::number(cond_size): a decimal such as 1.4,
		// which toInt() would read as 0.
	cond_size            = settings.value(prefix + "size", "1").toDouble();
	if (!qIsFinite(cond_size) || cond_size <= 0) cond_size = 1;
	m_show_text          = settings.value(prefix + "displaytext", true).toBool();
	m_one_text_per_folio = settings.value(prefix + "onetextperfolio", false).toBool();
	verti_rotate_text    = settings.value((prefix + "vertirotatetext"), "270").toDouble();
	horiz_rotate_text    = settings.value((prefix + "horizrotatetext"), "0").toDouble();
	m_definition_mark    = settings.value(prefix + "definition_mark", false).toBool();
	m_definition_mark_hides_text = settings.value(prefix + "definition_mark_hides_text", false).toBool();
	m_end_labels         = settings.value(prefix + "end_labels", false).toBool();

	QMetaEnum me = QMetaEnum::fromType<Qt::Alignment>();
	m_horizontal_alignment = Qt::Alignment(me.keyToValue(settings.value(prefix + "horizontal-alignment", "AlignBottom").toString().toStdString().data()));
	m_vertical_alignment = Qt::Alignment(me.keyToValue(settings.value(prefix + "vertical-alignment", "AlignRight").toString().toStdString().data()));

	readStyle(settings.value(prefix + "style").toString());
}

/**
	@param t type du conducteur
*/
QString ConductorProperties::typeToString(ConductorType t)
{
	switch(t)
	{
		case Single: return("single");
		case Multi:  return("multi");
	}
	return QString();
}

/**
	@brief ConductorProperties::followDrawingStandard
	Place the text as the drawing standard chosen asks: IEC 61082-1
	(7.1.3.5) puts it above a horizontal conductor and to the left of a
	vertical one (@p iec), QElectroTech has always put it below and to
	the right. Only a side still as the other standard gives it changes,
	so a side the user chose is kept.
	@return true when a side changed
*/
bool ConductorProperties::followDrawingStandard(bool iec)
{
	const Qt::Alignment from_horizontal = iec ? Qt::AlignBottom : Qt::AlignTop;
	const Qt::Alignment from_vertical   = iec ? Qt::AlignRight  : Qt::AlignLeft;
	bool changed = false;
	if (m_horizontal_alignment == from_horizontal) {
		m_horizontal_alignment = iec ? Qt::AlignTop : Qt::AlignBottom;
		changed = true;
	}
	if (m_vertical_alignment == from_vertical) {
		m_vertical_alignment = iec ? Qt::AlignLeft : Qt::AlignRight;
		changed = true;
	}
	return changed;
}

/**
	@brief cableFreeSection
	@param properties
	@return the cross-section @p properties holds as the wire's own: not
	the one its cable gave (@see ConductorProperties::m_section_from_cable)
*/
static QString cableFreeSection(const ConductorProperties &properties)
{
	return properties.m_section_from_cable ? properties.m_section_under_cable
										   : properties.m_wire_section;
}

/**
	@brief ConductorProperties::applyForEqualAttributes
	Test each attribute of properties in the list separatly.
	For each attributes, if is equal, the attribute is apply to this.
	@param list
*/
void ConductorProperties::applyForEqualAttributes(QList<ConductorProperties> list)
{
	const QList<ConductorProperties> clist = std::move(list);

	if (clist.isEmpty())
		return;

	if (clist.size() == 1)
	{
		ConductorProperties cp = clist.first();
		color                = cp.color;
		m_bicolor            = cp.m_bicolor;
		m_color_2            = cp.m_color_2;
		m_dash_size          = cp.m_dash_size;
		m_dash_pattern       = cp.m_dash_pattern;
		text                 = cp.text;
		text_color           = cp.text_color;
		m_formula            = cp.m_formula;
		m_cable              = cp.m_cable;
		m_bus                = cp.m_bus;
		m_function           = cp.m_function;
		m_potential_type     = cp.m_potential_type;
		m_tension_protocol   = cp.m_tension_protocol;
		m_wire_color         = cp.m_wire_color;
		if (!m_section_from_cable)
			m_wire_section   = cableFreeSection(cp);
		m_conductor_type     = cp.m_conductor_type;
		text_size            = cp.text_size;
		cond_size            = cp.cond_size;
		m_show_text          = cp.m_show_text;
		m_one_text_per_folio = cp.m_one_text_per_folio;
		verti_rotate_text    = cp.verti_rotate_text;
		horiz_rotate_text    = cp.horiz_rotate_text;
		m_vertical_alignment = cp.m_vertical_alignment;
		m_horizontal_alignment = cp.m_horizontal_alignment;
		style                = cp.style;
		m_definition_mark    = cp.m_definition_mark;
		m_definition_mark_at = cp.m_definition_mark_at;
		m_definition_mark_hides_text = cp.m_definition_mark_hides_text;
		m_end_labels         = cp.m_end_labels;

		return;
	}

	bool equal = true;
	QColor c_value;
	bool b_value;
	QString s_value;
	int i_value;
	double d_value;
	Qt::Alignment align_value;

		//Color
	c_value = clist.first().color;
	for(ConductorProperties cp : clist)
	{
		if (cp.color != c_value)
			equal = false;
	}
	if (equal)
		color = c_value;
	equal = true;

		//bicolor
	b_value = clist.first().m_bicolor;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_bicolor != b_value)
			equal = false;
	}
	if (equal)
		m_bicolor = b_value;
	equal = true;

		//second color
	c_value = clist.first().m_color_2;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_color_2 != c_value)
			equal = false;
	}
	if (equal)
		m_color_2 = c_value;
	equal = true;

		//Dash size
	i_value = clist.first().m_dash_size;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_dash_size != i_value)
			equal = false;
	}
	if (equal)
		m_dash_size = i_value;
	equal = true;

		//Dash pattern, each length on its own
	const auto common_pattern_field = [this, &clist](auto member) {
		const auto value = clist.first().m_dash_pattern.*member;
		for (const ConductorProperties &cp : clist)
		{
			if (cp.m_dash_pattern.*member != value)
				return;
		}
		m_dash_pattern.*member = value;
	};
	common_pattern_field(&ConductorDashPattern::enabled);
	common_pattern_field(&ConductorDashPattern::dash);
	common_pattern_field(&ConductorDashPattern::gap);
	common_pattern_field(&ConductorDashPattern::dot);
	common_pattern_field(&ConductorDashPattern::dot_gap);

		//style
	Qt::PenStyle pen_style;
	pen_style = clist.first().style;
	for(ConductorProperties cp : clist)
	{
		if (cp.style != pen_style)
			equal = false;
	}
	if (equal)
		style = pen_style;
	equal = true;

		//text
	s_value = clist.first().text;
	for(ConductorProperties cp : clist)
	{
		if (cp.text != s_value)
			equal = false;
	}
	if (equal)
		text = s_value;
	equal = true;

		//text color
	c_value = clist.first().text_color;
	for(ConductorProperties cp : clist)
	{
		if (cp.text_color != c_value)
			equal = false;
	}
	if (equal)
		text_color = c_value;
	equal = true;

		//formula
	s_value = clist.first().m_formula;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_formula != s_value)
			equal = false;
	}
	if (equal)
		m_formula = s_value;
	equal = true;

	//cable
	s_value = clist.first().m_cable;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_cable != s_value)
			equal = false;
	}
	if (equal)
		m_cable = s_value;
	equal = true;

	//bus
	s_value = clist.first().m_bus;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_bus != s_value)
			equal = false;
	}
	if (equal)
		m_bus = s_value;
	equal = true;

	//function
	s_value = clist.first().m_function;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_function != s_value)
			equal = false;
	}
	if (equal)
		m_function = s_value;
	equal = true;

		//Potential type
	s_value = clist.first().m_potential_type;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_potential_type != s_value)
			equal = false;
	}
	if (equal)
		m_potential_type = s_value;
	equal = true;

		//Tension protocol
	s_value = clist.first().m_tension_protocol;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_tension_protocol != s_value)
			equal = false;
	}
	if (equal)
		m_tension_protocol = s_value;
	equal = true;

		//conductor_color
	s_value = clist.first().m_wire_color;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_wire_color != s_value)
			equal = false;
	}
	if (equal)
		m_wire_color = s_value;
	equal = true;

		//conductor_section: one a cable gives its core is no value of
		//the potential, and a core keeps the one its cable gives
	s_value = cableFreeSection(clist.first());
	for(ConductorProperties cp : clist)
	{
		if (cableFreeSection(cp) != s_value)
			equal = false;
	}
	if (equal && !m_section_from_cable)
		m_wire_section = s_value;
	equal = true;

		//Conductor type
	s_value = clist.first().m_conductor_type;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_conductor_type != s_value)
			equal = false;
	}
	if (equal)
		m_conductor_type = s_value;
	equal = true;


		//text size
	i_value = clist.first().text_size;
	for(ConductorProperties cp : clist)
	{
		if (cp.text_size != i_value)
			equal = false;
	}
	if (equal)
		text_size = i_value;
	equal = true;

		//conductor size
	d_value = clist.first().cond_size;
	for(ConductorProperties cp : clist)
	{
		if (cp.cond_size != d_value)
			equal = false;
	}
	if (equal)
		cond_size = d_value;
	equal = true;

		//show text
	b_value = clist.first().m_show_text;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_show_text != b_value)
			equal = false;
	}
	if (equal)
		m_show_text = b_value;
	equal = true;

		//Definition mark, and where it stands
	b_value = clist.first().m_definition_mark;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_definition_mark != b_value)
			equal = false;
	}
	if (equal)
		m_definition_mark = b_value;
	equal = true;

	d_value = clist.first().m_definition_mark_at;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_definition_mark_at != d_value)
			equal = false;
	}
	if (equal)
		m_definition_mark_at = d_value;
	equal = true;

	b_value = clist.first().m_definition_mark_hides_text;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_definition_mark_hides_text != b_value)
			equal = false;
	}
	if (equal)
		m_definition_mark_hides_text = b_value;
	equal = true;

	b_value = clist.first().m_end_labels;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_end_labels != b_value)
			equal = false;
	}
	if (equal)
		m_end_labels = b_value;
	equal = true;

		//One text per folio
	b_value = clist.first().m_one_text_per_folio;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_one_text_per_folio != b_value)
			equal = false;
	}
	if (equal)
		m_one_text_per_folio = b_value;
	equal = true;

		//Text rotation for vertical conducor
	d_value = clist.first().verti_rotate_text;
	for(ConductorProperties cp : clist)
	{
		if (cp.verti_rotate_text != d_value)
			equal = false;
	}
	if (equal)
		verti_rotate_text = d_value;
	equal = true;

		//Text rotation for horizontal conducor
	d_value = clist.first().horiz_rotate_text;
	for(ConductorProperties cp : clist)
	{
		if (cp.horiz_rotate_text != d_value)
			equal = false;
	}
	if (equal)
		horiz_rotate_text = d_value;
	equal = true;

		//Text alignment for horizontal conducor
	align_value = clist.first().m_horizontal_alignment;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_horizontal_alignment != align_value)
			equal = false;
	}
	if (equal)
		m_horizontal_alignment = align_value;
	equal = true;

		//Text alignment for vertical conducor
	align_value = clist.first().m_vertical_alignment;
	for(ConductorProperties cp : clist)
	{
		if (cp.m_vertical_alignment != align_value)
			equal = false;
	}
	if (equal)
		m_vertical_alignment = align_value;
	equal = true;
}

/**
	@brief ConductorProperties::dropCableSection
	Take away the cross-section a cable gave, for a wire which is no core
	of it: a section of the wire's own stays, and one it held under the
	cable's comes back.
*/
void ConductorProperties::dropCableSection()
{
	if (!m_section_from_cable) return;
	m_section_from_cable = false;
	m_wire_section = m_section_under_cable;
	m_section_under_cable.clear();
}

/**
	@brief ConductorProperties::keepCableOf
	Before these properties go to another wire of the potential: what a
	cable says of its core stays with that core. The wire keeps its own
	cable reference, and its own cross-section when either of the two shows
	one its cable gives. Between two wires of no cable, nothing is kept.
	@param wire : the properties of the wire they go to
*/
void ConductorProperties::keepCableOf(const ConductorProperties &wire)
{
	if (m_section_from_cable || wire.m_section_from_cable) {
		m_wire_section        = wire.m_wire_section;
		m_section_from_cable  = wire.m_section_from_cable;
		m_section_under_cable = wire.m_section_under_cable;
	}
	if (!m_cable_uuid.isNull() || !wire.m_cable_uuid.isNull()) {
		m_cable      = wire.m_cable;
		m_cable_uuid = wire.m_cable_uuid;
		m_cable_slot = wire.m_cable_slot;
	}
}

/**
	@brief ConductorProperties::applyChanges
	Copy into this every attribute that differs between before and after,
	and leave every other attribute as it is. The Selection properties
	panel applies an edit this way, so a conductor keeps everything the
	user did not change: its own text, function, cable... and any value
	the panel cannot show exactly. A core of a cable keeps its section,
	colour and type as well: those three come from the cable.
	@param before : the properties as they were shown to the user
	@param after : the properties after the user's edit
*/
void ConductorProperties::applyChanges(const ConductorProperties &before,
				       const ConductorProperties &after)
{
	const auto take = [](auto &mine, const auto &was, const auto &now) {
		if (was != now)
			mine = now;
	};

	take(type,                   before.type,                   after.type);
	take(color,                  before.color,                  after.color);
	take(m_bicolor,              before.m_bicolor,              after.m_bicolor);
	take(m_color_2,              before.m_color_2,              after.m_color_2);
	take(m_dash_size,            before.m_dash_size,            after.m_dash_size);
	take(m_dash_pattern.enabled, before.m_dash_pattern.enabled, after.m_dash_pattern.enabled);
	take(m_dash_pattern.dash,    before.m_dash_pattern.dash,    after.m_dash_pattern.dash);
	take(m_dash_pattern.gap,     before.m_dash_pattern.gap,     after.m_dash_pattern.gap);
	take(m_dash_pattern.dot,     before.m_dash_pattern.dot,     after.m_dash_pattern.dot);
	take(m_dash_pattern.dot_gap, before.m_dash_pattern.dot_gap, after.m_dash_pattern.dot_gap);
	take(style,                  before.style,                  after.style);
	take(text,                   before.text,                   after.text);
	take(text_color,             before.text_color,             after.text_color);
	take(m_formula,              before.m_formula,              after.m_formula);
	take(m_cable,                before.m_cable,                after.m_cable);
	take(m_bus,                  before.m_bus,                  after.m_bus);
	take(m_function,             before.m_function,             after.m_function);
	take(m_potential_type,       before.m_potential_type,       after.m_potential_type);
	take(m_tension_protocol,     before.m_tension_protocol,     after.m_tension_protocol);
		//A core of a cable takes its section, colour and type from its
		//cable: no edit writes over those three, the way a potential and
		//the conductor dialog leave a core alone
		//(@see Conductor::setPropertyToPotential)
	if (m_cable_uuid.isNull()) {
		take(m_wire_color,       before.m_wire_color,       after.m_wire_color);
		take(m_wire_section,     before.m_wire_section,     after.m_wire_section);
		take(m_conductor_type,   before.m_conductor_type,   after.m_conductor_type);
	}
	take(m_show_text,            before.m_show_text,            after.m_show_text);
	take(text_size,              before.text_size,              after.text_size);
	take(cond_size,              before.cond_size,              after.cond_size);
	take(verti_rotate_text,      before.verti_rotate_text,      after.verti_rotate_text);
	take(horiz_rotate_text,      before.horiz_rotate_text,      after.horiz_rotate_text);
	take(m_one_text_per_folio,   before.m_one_text_per_folio,   after.m_one_text_per_folio);
	take(m_horizontal_alignment, before.m_horizontal_alignment, after.m_horizontal_alignment);
	take(m_vertical_alignment,   before.m_vertical_alignment,   after.m_vertical_alignment);
	take(m_definition_mark,      before.m_definition_mark,      after.m_definition_mark);
	take(m_definition_mark_at,  before.m_definition_mark_at,  after.m_definition_mark_at);
	take(m_definition_mark_hides_text, before.m_definition_mark_hides_text, after.m_definition_mark_hides_text);
	take(m_end_labels,           before.m_end_labels,           after.m_end_labels);

		//Single-line symbols, one by one
	SingleLineProperties slp_before = before.singleLineProperties;
	SingleLineProperties slp_after  = after.singleLineProperties;
	take(singleLineProperties.hasGround,  slp_before.hasGround,  slp_after.hasGround);
	take(singleLineProperties.hasNeutral, slp_before.hasNeutral, slp_after.hasNeutral);
	take(singleLineProperties.is_pen,     slp_before.is_pen,     slp_after.is_pen);
	if (slp_before.phasesCount() != slp_after.phasesCount())
		singleLineProperties.setPhasesCount(slp_after.phasesCount());
}

/**
	@brief ConductorProperties::applyTensionProtocolChange
	Copy into this the voltage / protocol when it differs between before
	and after, and leave every other attribute as it is. This is the one
	property a bridge carries over the wires it sits on (@see
	BridgeManager::writeInformation): the voltage / protocol describes
	the electrical node itself, while the text, the function, the wire
	color... describe one wire and stay local to it.

	Both arguments describe one edit -- what was shown to the user, and
	what the user made of it -- so that only an edit which really
	changed the voltage / protocol passes it on. Passing the far wire's
	own properties as @a before instead would make every edit overwrite
	its voltage: the two sides differ on that field just as often as
	not, so the comparison would hold no matter what was edited.
	@param before : the properties as they were shown to the user
	@param after : the properties after the user's edit
*/
void ConductorProperties::applyTensionProtocolChange(const ConductorProperties &before,
						     const ConductorProperties &after)
{
	if (before.m_tension_protocol != after.m_tension_protocol)
		m_tension_protocol = after.m_tension_protocol;
}

/**
	@brief ConductorProperties::applyNodePropertiesChange
	Copy into this the fields a function separated terminal element lets
	through, when they differ between before and after, and leave every
	other attribute as it is (@see Conductor::functionSeparatedConductors):
	the voltage / protocol, which describes the electrical node itself,
	and the drawing of the wire -- colour, line style and width -- which
	the node draws the same on both sides of the separation. The text,
	the function, the wire color... describe one side of the separation
	and stay local to it.

	Both arguments describe one edit, as for
	applyTensionProtocolChange(): only an edit which really changed one
	of those fields passes it on.
	@param before : the properties as they were shown to the user
	@param after : the properties after the user's edit
*/
void ConductorProperties::applyNodePropertiesChange(const ConductorProperties &before,
						    const ConductorProperties &after)
{
	const auto take = [](auto &mine, const auto &was, const auto &now) {
		if (was != now)
			mine = now;
	};

	take(m_tension_protocol, before.m_tension_protocol, after.m_tension_protocol);
	take(color,                  before.color,                  after.color);
	take(m_bicolor,              before.m_bicolor,              after.m_bicolor);
	take(m_color_2,              before.m_color_2,              after.m_color_2);
	take(style,                  before.style,                  after.style);
	take(m_dash_size,            before.m_dash_size,            after.m_dash_size);
	take(m_dash_pattern.enabled, before.m_dash_pattern.enabled, after.m_dash_pattern.enabled);
	take(m_dash_pattern.dash,    before.m_dash_pattern.dash,    after.m_dash_pattern.dash);
	take(m_dash_pattern.gap,     before.m_dash_pattern.gap,     after.m_dash_pattern.gap);
	take(m_dash_pattern.dot,     before.m_dash_pattern.dot,     after.m_dash_pattern.dot);
	take(m_dash_pattern.dot_gap, before.m_dash_pattern.dot_gap, after.m_dash_pattern.dot_gap);
	take(cond_size,              before.cond_size,              after.cond_size);
}

/**
	@brief ConductorProperties::applyAgreedNodeProperties
	Copy into this the fields a function separated terminal element lets
	through (@see applyNodePropertiesChange) that every properties of
	@p list agrees on; a field they do not agree on is left as it is.

	A new conductor whose own side of the separation holds no wire takes
	those fields from the wires the other side holds this way: as if the
	terminal had no function separation, the drawing and the voltage of
	the node cross, while the wire's own text and number stay new
	(@see Conductor::applySeparatedNodeProperties).
	@param list : the properties to take the fields from
*/
void ConductorProperties::applyAgreedNodeProperties(const QList<ConductorProperties> &list)
{
	if (list.isEmpty()) {
		return;
	}
	const ConductorProperties &first = list.first();
	const auto take = [&first, &list](auto &mine, auto field) {
		for (const ConductorProperties &p : list) {
			if (p.*field != first.*field) {
				return;
			}
		}
		mine = first.*field;
	};

	take(m_tension_protocol, &ConductorProperties::m_tension_protocol);
	take(color,                  &ConductorProperties::color);
	take(m_bicolor,              &ConductorProperties::m_bicolor);
	take(m_color_2,              &ConductorProperties::m_color_2);
	take(style,                  &ConductorProperties::style);
	take(m_dash_size,            &ConductorProperties::m_dash_size);
	take(m_dash_pattern,         &ConductorProperties::m_dash_pattern);
	take(cond_size,              &ConductorProperties::cond_size);
}

/**
	@brief ConductorProperties::copyNodeProperties
	Copy into this the fields a node lets through as they stand in
	@a from -- the voltage / protocol and the drawing of the wire
	(@see applyNodePropertiesChange). Where those fields say nothing of
	the change that was made, applyNodePropertiesChange() leaves them
	out; this takes them all, so that one drawing is given to a set of
	wires however they stood before (@see BridgeManager::writeInformation).
	@param from : the properties to take the fields from
*/
void ConductorProperties::copyNodeProperties(const ConductorProperties &from)
{
	m_tension_protocol = from.m_tension_protocol;
	color                  = from.color;
	m_bicolor              = from.m_bicolor;
	m_color_2              = from.m_color_2;
	style                  = from.style;
	m_dash_size            = from.m_dash_size;
	m_dash_pattern         = from.m_dash_pattern;
	cond_size              = from.cond_size;
}

/**
	@brief ConductorProperties::sameValuesAs
	Whether @p other holds every field this does, the block of a global
 overwrite excepted (@see ConductorProperties::m_block_global_overwrite)
	@param other : the properties to compare with
	@return true when the two agree on everything but that block
*/
bool ConductorProperties::sameValuesAs(const ConductorProperties &other) const
{
	if (m_block_global_overwrite == other.m_block_global_overwrite)
		return *this == other;

	ConductorProperties one = *this;
	ConductorProperties two = other;
	one.m_block_global_overwrite = false;
	two.m_block_global_overwrite = false;
	return one == two;
}

/**
	@brief ConductorProperties::withoutBlock
	@return these properties without the block of a global overwrite
*/
ConductorProperties ConductorProperties::withoutBlock() const
{
	ConductorProperties properties = *this;
	properties.m_block_global_overwrite = false;
	return properties;
}

/**
	@brief ConductorProperties::defaultProperties
	@return the default properties stored in the setting file
*/
ConductorProperties ConductorProperties::defaultProperties()
{
	QSettings settings;

	ConductorProperties def;
	def.fromSettings(settings, "diagrameditor/defaultconductor");

	return(def);
}

/**
	@brief ConductorProperties::defaultsFor
	The properties a new conductor of @p medium starts with. An electrical
	conductor takes @p electrical, the defaults of its folio. A conductor of
	another medium (a pipe, a signal) takes none of them: they are made for
	wires (a wire number, its color, its section...). It starts as a plain
	black line, without text.
	@param medium : the medium of the new conductor
	@param electrical : the defaults of the folio, for a wire
	@return the properties to give the conductor
*/
ConductorProperties ConductorProperties::defaultsFor(TerminalData::Medium medium,
						     const ConductorProperties &electrical)
{
	if (medium == TerminalData::Electrical) {
		return electrical;
	}
	ConductorProperties properties;
	properties.m_medium = medium;
	properties.text.clear();
	properties.m_show_text = false;
	return properties;
}

/**
	@brief ConductorProperties::withElectricalFieldsOf
	These properties with, from @p own, the fields that only mean something
	for an electrical wire: the single-line symbols (ground, neutral), the
	definition mark, the text at each end, the cable, the wire color,
	section and type, the potential type, the voltage / protocol, the bus,
	the function and the second color of a bicolor wire.
	What any line uses -- its color, style and width, its text and
	formula -- stays the one of these properties.
	@param own : the properties of a conductor of another medium, which
	takes none of these fields and loses none a file gives it
	@return the properties to give that conductor
*/
ConductorProperties ConductorProperties::withElectricalFieldsOf(const ConductorProperties &own) const
{
	ConductorProperties properties = *this;
	properties.type = own.type;
	properties.singleLineProperties = own.singleLineProperties;
	properties.m_definition_mark = own.m_definition_mark;
	properties.m_definition_mark_at = own.m_definition_mark_at;
	properties.m_definition_mark_hides_text = own.m_definition_mark_hides_text;
	properties.m_end_labels = own.m_end_labels;
	properties.m_cable = own.m_cable;
	properties.m_cable_uuid = own.m_cable_uuid;
	properties.m_cable_slot = own.m_cable_slot;
	properties.m_section_from_cable = own.m_section_from_cable;
	properties.m_section_under_cable = own.m_section_under_cable;
	properties.m_wire_color = own.m_wire_color;
	properties.m_wire_section = own.m_wire_section;
	properties.m_conductor_type = own.m_conductor_type;
	properties.m_potential_type = own.m_potential_type;
	properties.m_tension_protocol = own.m_tension_protocol;
	properties.m_bus = own.m_bus;
	properties.m_function = own.m_function;
	properties.m_bicolor = own.m_bicolor;
	properties.m_color_2 = own.m_color_2;
	return properties;
}

/**
	@brief ConductorProperties::operator ==
	@param other
	@return true if other == this
*/
bool ConductorProperties::operator==(const ConductorProperties &other) const
{
	return(
		other.type == type &&\
		other.m_medium == m_medium &&\
		other.color == color &&\
		other.m_bicolor == m_bicolor &&\
		other.m_color_2 == m_color_2 &&\
		other.m_dash_size == m_dash_size &&\
		other.m_dash_pattern == m_dash_pattern &&\
		other.style == style &&\
		other.text == text &&\
		other.text_color == text_color &&\
		other.m_formula == m_formula &&\
		other.m_cable == m_cable &&\
		other.m_cable_uuid == m_cable_uuid &&\
		other.m_cable_slot == m_cable_slot &&\
		other.m_section_from_cable == m_section_from_cable &&\
		other.m_section_under_cable == m_section_under_cable &&\
		other.m_bus == m_bus &&\
		other.m_function == m_function &&\
		other.m_potential_type == m_potential_type &&\
		other.m_tension_protocol == m_tension_protocol &&\
		other.m_wire_color == m_wire_color && \
		other.m_wire_section == m_wire_section && \
		other.m_conductor_type == m_conductor_type && \
		other.m_show_text == m_show_text &&\
		other.text_size == text_size &&\
		other.cond_size == cond_size &&\
		other.verti_rotate_text == verti_rotate_text &&\
		other.horiz_rotate_text == horiz_rotate_text &&\
		other.singleLineProperties == singleLineProperties &&\
		other.m_one_text_per_folio == m_one_text_per_folio &&\
		other.m_horizontal_alignment == m_horizontal_alignment &&\
		other.m_vertical_alignment == m_vertical_alignment &&\
		other.m_definition_mark == m_definition_mark &&\
		other.m_definition_mark_at == m_definition_mark_at &&\
		other.m_definition_mark_hides_text == m_definition_mark_hides_text &&\
		other.m_end_labels == m_end_labels &&\
		other.m_block_global_overwrite == m_block_global_overwrite
	);
}

/**
	@param other l'autre ensemble de proprietes avec lequel il faut effectuer la comparaison
	@return true si les deux ensembles de proprietes sont differents, false sinon
*/
bool ConductorProperties::operator!=(const ConductorProperties &other) const{
	return(!(*this == other));
}

/**
	Applique les styles passes en parametre dans cet objet
	@param style_string Chaine decrivant le style du conducteur
*/
void ConductorProperties::readStyle(const QString &style_string) {
	style = Qt::SolidLine; // style par defaut

	if (style_string.isEmpty()) return;

	// recupere la liste des couples style / valeur
	QStringList styles = style_string.split(";", Qt::SkipEmptyParts);

	QRegularExpression Rx("^(?<name>[a-z-]+): (?<value>[a-z-]+)$");
	if (!Rx.isValid())
	{
		qWarning() <<QObject::tr("this is an error in the code")
			  << Rx.errorString()
			  << Rx.patternErrorOffset();
		return;
	}
	foreach (QString style_str, styles)
	{
		QRegularExpressionMatch match = Rx.match(style_str);
		if (!match.hasMatch())
		{
			qDebug()<<"no Match"
			       <<style_str;
		} else {
			QString style_name = match.captured("name");
			QString style_value = match.captured("value");
			if (style_name == "line-style") {
				if (style_value == "dashed") style = Qt::DashLine;
				else if (style_value == "dashdotted") style = Qt::DashDotLine;
				else if (style_value == "normal") style = Qt::SolidLine;
				else {
					qWarning()<<"style_value not known"
						 <<style_value;
				}
			}
		}
	}
}

/**
	Exporte le style du conducteur sous forme d'une chaine de caracteres
	@return une chaine de caracteres decrivant le style du conducteur
*/
QString ConductorProperties::writeStyle() const
{
	if (style == Qt::DashLine) {
		return("line-style: dashed;");
	} else if (style == Qt::DashDotLine) {
		return("line-style: dashdotted");
	} else {
		return(QString());
	}
}

/**
	@param other l'autre ensemble de proprietes avec lequel il faut effectuer la comparaison
	@return true si les deux ensembles de proprietes sont identiques, false sinon
*/
int SingleLineProperties::operator==(const SingleLineProperties &other) const
{
	return(
		other.hasGround == hasGround &&\
		other.hasNeutral == hasNeutral &&\
		other.is_pen == is_pen &&\
		other.phases == phases
	);
}

/**
	@param other l'autre ensemble de proprietes avec lequel il faut effectuer la comparaison
	@return true si les deux ensembles de proprietes sont differents, false sinon
*/
int SingleLineProperties::operator!=(const SingleLineProperties &other) const
{
	return(!(other == (*this)));
}

/**
	@param settings Parametres a ecrire
	@param prefix prefix a ajouter devant les noms des parametres
*/
void SingleLineProperties::toSettings(QSettings &settings,
				      const QString &prefix) const
{
	settings.setValue(prefix + "hasGround",  hasGround);
	settings.setValue(prefix + "hasNeutral", hasNeutral);
	settings.setValue(prefix + "phases",     phases);
	settings.setValue(prefix + "pen",        is_pen);
}

/**
	@param settings Parametres a lire
	@param prefix prefix a ajouter devant les noms des parametres
*/
void SingleLineProperties::fromSettings(QSettings &settings,
					const QString &prefix) {
	hasGround  = settings.value(prefix + "hasGround",  true).toBool();
	hasNeutral = settings.value(prefix + "hasNeutral", true).toBool();
	phases     = settings.value(prefix + "phases",     1).toInt();
	is_pen     = settings.value(prefix + "pen",        false).toBool();
}
