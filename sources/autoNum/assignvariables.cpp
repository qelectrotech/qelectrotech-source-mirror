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
#include <bordercelllabels.h>
#include "assignvariables.h"

#include <QRegularExpression>

#include <diagram.h>
#include <diagramposition.h>
#include <qetapp.h>
#include <qetinformation.h>
#include <qetgraphicsitem/conductor.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/structureboxitem.h>
#include <qetxml.h>
#include <qetproject.h>
#include <ElementsCollection/qetlabelsfile.h>
#include <QDir>
#include <QDomDocument>
#include <QStringList>
#include <QVariant>
#include <algorithm>
#include <utility>

namespace {
	/**
		@return @p value with the IEC 81346 sign @p sign in front of it,
		unless it already starts with that sign: a label typed as "-K1"
		stays "-K1", not "--K1".
	*/
	QString withSign(QChar sign, const QString &value)
	{
		if (value.startsWith(sign))
			return value;
		return sign + value;
	}
}

namespace autonum
{
	/**
		@brief sequentialNumbers::sequentialNumbers
	*/
	sequentialNumbers::sequentialNumbers()
	{}

	sequentialNumbers::sequentialNumbers(const sequentialNumbers &other)
	{
		unit          = other.unit;
		wrap          = other.wrap;
		unit_folio    = other.unit_folio;
		ten           = other.ten;
		ten_folio     = other.ten_folio;
		hundred       = other.hundred;
		hundred_folio = other.hundred_folio;
		alpha         = other.alpha;
	}

	sequentialNumbers::~sequentialNumbers()
	{}

	sequentialNumbers &sequentialNumbers::operator=(
			const sequentialNumbers &other)
	{
		if (&other == this || other == *this)
			return (*this);

		unit          = other.unit;
		wrap          = other.wrap;
		unit_folio    = other.unit_folio;
		ten           = other.ten;
		ten_folio     = other.ten_folio;
		hundred       = other.hundred;
		hundred_folio = other.hundred_folio;
		alpha         = other.alpha;

		return (*this);
	}

	bool sequentialNumbers::operator==(const sequentialNumbers &other) const
	{
		if (unit          == other.unit && \
			wrap          == other.wrap && \
			unit_folio    == other.unit_folio && \
			ten           == other.ten && \
			ten_folio     == other.ten_folio && \
			hundred       == other.hundred && \
			hundred_folio == other.hundred_folio && \
			alpha         == other.alpha)
			return true;
		else
			return false;
	}

	bool sequentialNumbers::operator!=(const sequentialNumbers &other) const
	{
		if (*this == other)
			return false;
		else
			return true;
	}

	/**
		@brief sequentialNumbers::toXml
		export this sequential numbers into a QDomElement.
		@param document : QDomDocument used to create the QDomElement
		@param tag_name : the tag name used for the QDomElement.
		@return A QDomElement, if this sequential have no value,
		the returned QDomELement is empty
	*/
	QDomElement sequentialNumbers::toXml(QDomDocument &document,
					     const QString& tag_name) const
	{
		QDomElement element = document.createElement(tag_name);

		if (!unit.isEmpty())
			element.appendChild(QETXML::textToDomElement(
						    document,
						    "unit",
						    unit.join(";")));
		if (!wrap.isEmpty())
			element.appendChild(QETXML::textToDomElement(
						    document,
						    "wrap",
						    wrap.join(";")));
		if (!unit_folio.isEmpty())
			element.appendChild(QETXML::textToDomElement(
						    document,
						    "unitFolio",
						    unit_folio.join(";")));
		if(!ten.isEmpty())
			element.appendChild(QETXML::textToDomElement(
						    document,
						    "ten",
						    ten.join(";")));
		if(!ten_folio.isEmpty())
			element.appendChild(QETXML::textToDomElement(
						    document,
						    "tenFolio",
						    ten_folio.join(";")));
		if(!hundred.isEmpty())
			element.appendChild(QETXML::textToDomElement(
						    document,
						    "hundred",
						    hundred.join(";")));
		if(!hundred_folio.isEmpty())
			element.appendChild(QETXML::textToDomElement(
						    document,
						    "hundredFolio",
						    hundred_folio.join(";")));
		if(!alpha.isEmpty())
			element.appendChild(QETXML::textToDomElement(
						    document,
						    "alpha",
						    alpha.join(";")));

		return element;
	}

	/**
		@brief sequentialNumbers::fromXml
		Import sequential values from a QDomElement
		@param element
	*/
	void sequentialNumbers::fromXml(const QDomElement &element)
	{
		if (!element.hasChildNodes())
			return;

		QDomElement from;

		from = element.firstChildElement("unit");
		unit = from.text().split(";");

			//Absent from files written before cyclic parts could be
			//rendered; an empty list is the correct reading of that.
		from = element.firstChildElement("wrap");
		wrap = from.text().split(";");

		from = element.firstChildElement("unitFolio");
		unit_folio = from.text().split(";");

		from = element.firstChildElement("ten");
		ten = from.text().split(";");

		from = element.firstChildElement("tenFolio");
		ten_folio = from.text().split(";");

		from = element.firstChildElement("hundred");
		hundred = from.text().split(";");

		from = element.firstChildElement("hundredFolio");
		hundred_folio = from.text().split(";");

		from = element.firstChildElement("alpha");
		alpha = from.text().split(";");
	}
	
		//Clear this sequence
	void sequentialNumbers::clear()
	{
		unit.clear();
		wrap.clear();
		unit_folio.clear();
		ten.clear();
		ten_folio.clear();
		hundred.clear();
		hundred_folio.clear();
		alpha.clear();
	}

	/**
		@brief AssignVariables::formulaToLabel
		Return the formula with variable assigned
		(ready to be displayed)
		@param formula - the formula to work
		@param seqStruct - struct where is stocked int values
		(struct is passed as a reference
		and modified by this static method)
		@param diagram - the diagram where occure the formula.
		@param elmt - parent element (if any) of the formula
		@param cndr - parent conductor (if any) of the formula
		@param seen_from - the folio the text is drawn on, when that is
		not @p diagram: a cross reference or a report pointing at
		@p elmt. %sf and %sF are left out when it is @p diagram itself.
		@return the string with variable assigned.
	*/
	QString AssignVariables::formulaToLabel(QString formula,
						sequentialNumbers &seqStruct,
						Diagram *diagram,
						const Element *elmt,
						const Conductor *cndr,
						const Diagram *seen_from)
	{
		if (!diagram) {
			return formula;
		}

		FormulaContext context;
		context.same_folio = seen_from && seen_from == diagram;
		const BorderTitleBlock &border = diagram->border_and_titleblock;
		context.folio = border.folio();
		context.folio_title = border.title();
		context.folio_index = diagram->folioIndex();
		context.folio_total = border.folioTotal();
		context.plant = border.plant();
		context.locmach = border.locmach();
		context.title_block_fields = border.additionalFields();
		context.project_properties = diagram->project()->projectProperties();
		if (elmt)
		{
			context.has_element = true;
			context.element_position = diagram->convertPosition(elmt->scenePos());
			context.element_prefix = elmt->getPrefix();
		}
		if (cndr)
		{
			context.has_conductor = true;
			context.wire_function = cndr->properties().m_function;
			context.wire_tension_protocol = cndr->properties().m_tension_protocol;
			context.wire_color = cndr->properties().m_wire_color;
			context.wire_section = cndr->properties().m_wire_section;
			context.wire_type = cndr->properties().m_conductor_type;
			context.wire_cable = cndr->properties().m_cable;
		}
		return formulaToLabel(std::move(formula), seqStruct, context);
	}

	/**
		@brief AssignVariables::formulaToLabel
		Return the formula with its variables assigned from @p context,
		which describes a folio and the element or conductor the formula
		belongs to without needing either to be built.
		@param formula - the formula to work
		@param seqStruct - struct where is stocked int values
		(struct is passed as a reference
		and modified by this static method)
		@param context - what the variables are read from
		@return the string with variable assigned.
	*/
	QString AssignVariables::formulaToLabel(QString formula,
						sequentialNumbers &seqStruct,
						const FormulaContext &context)
	{
		AssignVariables av(std::move(formula),
				   seqStruct,
				   context);
		seqStruct = av.m_seq_struct;
		return av.m_assigned_label;
	}
	
	/**
		@brief AssignVariables::replaceVariable
		Replace the variables in formula in form %{my-var}
		to the corresponding value stored in dc.
		%{plant} and %{location} are replaced by the element's own
		value only, so existing projects look as they always did; when
		its project says so (QETProject::plantAndLocationInherited()),
		by the place the element takes instead, as in
		%{structure_id_full} below.
		%{structure_id_full} composes =plant+location-label (IEC 81346);
		there an empty plant or location is taken from the smallest
		StructureBoxItem the element is visually inside that gives one,
		then the next box around it, else from the containing diagram's
		title block installation (=) / location (+) fields (discussion
		#649). An empty part is left out.
		%{structure_id} is the same, reduced by dropping the =plant
		or +location part that equals that reference point (IEC 81346's
		allowance for a designation implied by context).
		@param formula
		@param dc
		@param elmt the element the formula belongs to, if any;
		used for the box/folio fallback of %{structure_id} and
		%{structure_id_full} and for the %{prefix} token. May be null.
		@return
	*/
	QString AssignVariables::replaceVariable(const QString &formula,
						 const DiagramContext &dc,
						 const Element *elmt)
	{
		QString str = formula;

		Diagram *diagram = elmt ? elmt->diagram() : nullptr;

		const QString own_plant = dc.value("plant").toString();
		const QString own_location = dc.value("location").toString();

			//The reference point: the box the element is inside, else its
			//folio. Only the structure_id tokens use it.
			//Field by field: an empty plant or location of a box is the one
			//of the next box around it, then of the folio. A box that only
			//says +FIELD keeps the =plant of its folio.
		QString reference_plant, reference_location, product_value;
			//The == and ++ levels above them: the folio's alone
		QString higher_plant, higher_location;
		if (elmt && elmt->diagram()) {
			const StructureBoxItem::Place reference = StructureBoxItem::referencePlace(elmt);
			reference_plant = reference.plant;
			reference_location = reference.location;
				//The levels above the label are the boxes' alone: a symbol
				//has no product level of its own to override them
			product_value = reference.product;
			higher_plant = reference.higher_plant;
			higher_location = reference.higher_location;
		} else if (diagram) {
			reference_plant = diagram->border_and_titleblock.plant();
			reference_location = diagram->border_and_titleblock.locmach();
			higher_plant = diagram->border_and_titleblock.higherPlant();
			higher_location = diagram->border_and_titleblock.higherLocation();
		}

		QString plant_value = own_plant;
		if (plant_value.isEmpty())
			plant_value = reference_plant;

		QString location_value = own_location;
		if (location_value.isEmpty())
			location_value = reference_location;

			//The symbol's own == and ++ over its boxes' and its folio's
		const QString reference_higher_plant = higher_plant;
		const QString reference_higher_location = higher_location;
		if (!dc.value("higher_plant").toString().trimmed().isEmpty())
			higher_plant = dc.value("higher_plant").toString();
		if (!dc.value("higher_location").toString().trimmed().isEmpty())
			higher_location = dc.value("higher_location").toString();
		const QString plant_part = withHigherLevel(QLatin1Char('='), higher_plant, plant_value);
		const QString location_part = withHigherLevel(QLatin1Char('+'), higher_location, location_value);

		QString prefix_value = elmt ? elmt->getPrefix() : QString();
		QString label_value = dc.value("label").toString();
			//A symbol inside a box it does not belong to (IEC 61082-1,
			//7.1.6.5) gets ">" in front of its designation below; one
			//typed in front of its label is that mark, not part of it
		const bool outside = elmt && elmt->outsideBox();
		const QString id_label = outside ? withoutOutsideBoxMark(label_value) : label_value;

			//Full IEC 81346 reference designation (=plant+location-label),
			//each segment omitted when its underlying value is empty.
		QString structure_id_full = buildStructureId(
			plant_part, location_part, product_value, id_label);

			//Reduced form relative to the reference point (IEC 81346's own
			//allowance for dropping higher-level parts already implied by
			//context): the =/+ segments are also omitted when they match it,
			//since an empty value already resolves to it.
			//An own plant or location other than the folio's shows with the
			//folio's == or ++ in front, so it says which one it is under.
		QString structure_id = buildStructureId(
			plant_part != withHigherLevel(QLatin1Char('='), reference_higher_plant, reference_plant)
				? plant_part : QString(),
			location_part != withHigherLevel(QLatin1Char('+'), reference_higher_location, reference_location)
				? location_part : QString(),
				//The symbol is in the boxes that give it its levels, so
				//the reference point already has all of them
			QString(),
			id_label);

		str.replace("%{label}", label_value);
			//The place the element takes, as %{structure_id_full} gives it,
			//when its project says so; else its own values only
		const bool inherited = diagram && diagram->project()
				&& diagram->project()->plantAndLocationInherited();
		str.replace("%{plant}", inherited ? plant_value : own_plant);
		str.replace("%{location}", inherited ? location_value : own_location);
		str.replace("%{prefix}", prefix_value);
		str.replace("%{structure_id_full}", outsideBoxMark(structure_id_full, outside));
		str.replace("%{structure_id}", outsideBoxMark(structure_id, outside));
		str.replace("%{comment}", dc.value("comment").toString());
		str.replace("%{description}", dc.value("description").toString());
		str.replace("%{designation}", dc.value("designation").toString());
		str.replace("%{manufacturer}", dc.value("manufacturer").toString());
		str.replace("%{manufacturer_reference}",
				dc.value("manufacturer_reference").toString());
		str.replace("%{supplier}", dc.value("supplier").toString());
		str.replace("%{ean}", dc.value("ean").toString());
		str.replace("%{quantity}", dc.value("quantity").toString());
		str.replace("%{unity}", dc.value("unity").toString());

		str.replace("%{auxiliary1}", dc.value("auxiliary1").toString());
		str.replace("%{description_auxiliary1}", dc.value("description_auxiliary1").toString());
		str.replace("%{designation_auxiliary1}", dc.value("designation_auxiliary1").toString());
		str.replace("%{manufacturer_auxiliary1}", dc.value("manufacturer_auxiliary1").toString());
		str.replace("%{manufacturer_reference_auxiliary1}", dc.value("manufacturer_reference_auxiliary1").toString());
		str.replace("%{machine_manufacturer_reference_auxiliary1}", dc.value("machine_manufacturer_reference_auxiliary1").toString());
		str.replace("%{supplier_auxiliary1}", dc.value("supplier_auxiliary1").toString());
		str.replace("%{quantity_auxiliary1}", dc.value("quantity_auxiliary1").toString());
		str.replace("%{unity_auxiliary1}", dc.value("unity_auxiliary1").toString());
		
		str.replace("%{auxiliary2}", dc.value("auxiliary2").toString());
		str.replace("%{description_auxiliary2}", dc.value("description_auxiliary2").toString());
		str.replace("%{designation_auxiliary2}", dc.value("designation_auxiliary2").toString());
		str.replace("%{manufacturer_auxiliary2}", dc.value("manufacturer_auxiliary2").toString());
		str.replace("%{manufacturer_reference_auxiliary2}", dc.value("manufacturer_reference_auxiliary2").toString());
		str.replace("%{machine_manufacturer_reference_auxiliary2}", dc.value("machine_manufacturer_reference_auxiliary2").toString());
		str.replace("%{supplier_auxiliary2}", dc.value("supplier_auxiliary2").toString());
		str.replace("%{quantity_auxiliary2}", dc.value("quantity_auxiliary2").toString());
		str.replace("%{unity_auxiliary2}", dc.value("unity_auxiliary2").toString());
		
		
		str.replace("%{auxiliary3}", dc.value("auxiliary3").toString());
		str.replace("%{description_auxiliary3}", dc.value("description_auxiliary3").toString());
		str.replace("%{designation_auxiliary3}", dc.value("designation_auxiliary3").toString());
		str.replace("%{manufacturer_auxiliary3}", dc.value("manufacturer_auxiliary3").toString());
		str.replace("%{manufacturer_reference_auxiliary3}", dc.value("manufacturer_reference_auxiliary3").toString());
		str.replace("%{machine_manufacturer_reference_auxiliary3}", dc.value("machine_manufacturer_reference_auxiliary3").toString());
		str.replace("%{supplier_auxiliary3}", dc.value("supplier_auxiliary3").toString());
		str.replace("%{quantity_auxiliary3}", dc.value("quantity_auxiliary3").toString());
		str.replace("%{unity_auxiliary3}", dc.value("unity_auxiliary3").toString());
		
		
		str.replace("%{auxiliary4}", dc.value("auxiliary4").toString());
		str.replace("%{description_auxiliary4}", dc.value("description_auxiliary4").toString());
		str.replace("%{designation_auxiliary4}", dc.value("designation_auxiliary4").toString());
		str.replace("%{manufacturer_auxiliary4}", dc.value("manufacturer_auxiliary4").toString());
		str.replace("%{manufacturer_reference_auxiliary4}", dc.value("manufacturer_reference_auxiliary4").toString());
		str.replace("%{machine_manufacturer_reference_auxiliary4}", dc.value("machine_manufacturer_reference_auxiliary4").toString());
		str.replace("%{supplier_auxiliary4}", dc.value("supplier_auxiliary4").toString());
		str.replace("%{quantity_auxiliary4}", dc.value("quantity_auxiliary4").toString());
		str.replace("%{unity_auxiliary4}", dc.value("unity_auxiliary4").toString());
		
		
		str.replace("%{machine_manufacturer_reference}", dc.value("machine_manufacturer_reference").toString());

		str.replace("%{function}", dc.value("function").toString());
		str.replace("%{tension_protocol}", dc.value("tension_protocol").toString());
		str.replace("%{conductor_section}", dc.value("conductor_section").toString());
		str.replace("%{conductor_color}", dc.value("conductor_color").toString());
		str.replace("%{conductor_text}", dc.value("conductor_text").toString());
			//The wires of one connection point of a terminal symbol
			//(@sa QETInformation::terminalConductorInfoKeys)
		if (str.contains(QLatin1String("%{conductor_"))) {
			static const QRegularExpression rx(
						QStringLiteral("%\\{(conductor_(?:text|color|section)_[1-9]\\d*)\\}"));
			QRegularExpressionMatch match;
			int from = 0;
			while ((match = rx.match(str, from)).hasMatch()) {
				const QString value = dc.value(match.captured(1)).toString();
				str.replace(match.capturedStart(), match.capturedLength(), value);
				from = match.capturedStart() + value.size();
			}
		}

		str.replace("%{void}", QString());

		str.replace("%{plc_type}", dc.value("plc_type").toString());
		str.replace("%{plc_address}", dc.value("plc_address").toString());
		str.replace("%{plc_function}", dc.value("plc_function").toString());
		str.replace("%{plc_comment}", dc.value("plc_comment").toString());
		str.replace("%{plc_crossref}", dc.value("plc_crossref").toString());
		str.replace("%{plc_tc}", dc.value("plc_tc").toString());
		str.replace("%{plc_t1}", dc.value("plc_t1").toString());
		str.replace("%{plc_t2}", dc.value("plc_t2").toString());
		str.replace("%{plc_t3}", dc.value("plc_t3").toString());
		str.replace("%{plc_t4}", dc.value("plc_t4").toString());

			//A user-defined custom property, %{address_a}
		if (str.contains(QLatin1String("%{"))) {
			for (const QString &key : QETInformation::elementCustomInfoKeys(dc.keys())) {
				str.replace("%{" + key + "}", dc.value(key).toString());
			}
		}

		return str;
	}

	/**
	 * @brief AssignVariables::genericXref
	 * @param element
	 * @return a simple Xref string in form of 'folio-letterNumber'
	 */
	QString AssignVariables::genericXref(const Element *element)
	{
		QString str;
		if (!element->diagram()) {
			return str;
		}


		QSettings settings;
		auto diagram = element->diagram();
		if (settings.value(QLatin1String("genericpanel/folio"), true).toBool()) {
			str = diagram->border_and_titleblock.finalfolio();
		} else {
			str = QString::number(diagram->folioIndex()+1);
		}

		str.append("-");
		str.append(diagram->convertPosition(element->scenePos()).toString());

		return str;
	}
	
	
	/**
		@brief AssignVariables::genericXrefLabel
		@return the formula which writes a cross-reference the way
		genericXref() does: with the number of the folio or with its
		place in the project, as the settings say
	*/
	QString AssignVariables::genericXrefLabel()
	{
		return QSettings().value(QLatin1String("genericpanel/folio"), true).toBool()
				? QStringLiteral("%F-%l%c")
				: QStringLiteral("%f-%l%c");
	}

	/**
		@brief AssignVariables::withPlainFolio
		@param formula a formula
		@return @p formula with %sf and %sF written as %f and %F: what
		code looking for the variables a formula uses, to know which
		changes to follow, has to see
	*/
	QString AssignVariables::withPlainFolio(QString formula)
	{
		formula.replace(QLatin1String("%sf"), QLatin1String("%f"));
		formula.replace(QLatin1String("%sF"), QLatin1String("%F"));
		return formula;
	}

	AssignVariables::AssignVariables(const QString& formula,
					 const sequentialNumbers& seqStruct,
					 const FormulaContext &context):
	m_context(context),
	m_arg_formula(formula),
	m_assigned_label(formula),
	m_seq_struct(seqStruct)
	{
			//%sf and %sF are %f and %F, left out when the place they name
			//is on the folio the text is read on: "/%sf.%l%c" gives
			//"/3.B2", or "/.B2" on the same sheet (IEC 61082-1, 5.8).
			//Neither is a part of %f or %F, so the order does not matter.
		m_assigned_label.replace("%sf", m_context.same_folio
					 ? QString() : QString::number(m_context.folio_index+1));
		m_assigned_label.replace("%sF", m_context.same_folio
					 ? QString() : m_context.folio);
		m_assigned_label.replace("%F", m_context.folio);
		m_assigned_label.replace("%f",
					 QString::number(m_context.folio_index+1));
		m_assigned_label.replace("%id",
					 QString::number(m_context.folio_index+1));
		m_assigned_label.replace("%total",
					 QString::number(m_context.folio_total));
		m_assigned_label.replace("%M", m_context.plant);
		m_assigned_label.replace("%LM", m_context.locmach);

		if (m_context.has_element)
		{
		QSettings settings;
		if (settings.value("border-columns_0", BorderCellLabels::defaultColumnsFromZero).toBool()){
			m_assigned_label.replace("%c", QString::number(m_context.element_position.number() - 1));
			}else{
			m_assigned_label.replace("%c", QString::number(m_context.element_position.number()));
			}
			m_assigned_label.replace("%l", m_context.element_position.letter());
			m_assigned_label.replace("%prefix", m_context.element_prefix);
		}

		if (m_context.has_conductor)
		{
			m_assigned_label.replace("%wf", m_context.wire_function);
			m_assigned_label.replace("%wv", m_context.wire_tension_protocol);
			m_assigned_label.replace("%wc", m_context.wire_color);
			m_assigned_label.replace("%ws", m_context.wire_section);
			m_assigned_label.replace("%wt", m_context.wire_type);
			m_assigned_label.replace("%wb", m_context.wire_cable);
		}

		assignTitleBlockVar();
		assignProjectVar();
		assignSequence();

			//The folio title last: it is free text, and a title such as
			//"Schema %c" must stay as typed, not have the variables in it
			//replaced. %T on its own only, not the start of a longer word.
		static const QRegularExpression folio_title(QStringLiteral("%T(?![A-Za-z0-9_])"));
		m_assigned_label.replace(folio_title, m_context.folio_title);
	}

	/**
		@brief AssignVariables::buildStructureId
		Assemble an IEC 81346 reference designation from its three aspects,
		omitting any segment whose value is empty.
		@param plant the "=" installation aspect
		@param location the "+" location aspect
		@param suffix the "-" product/component aspect
		@return the assembled designation, e.g. "=E1+A2-K3"
	*/
	QString AssignVariables::buildStructureId(const QString &plant, const QString &location, const QString &suffix)
	{
		QString id;
		if (!plant.isEmpty())
			id += withSign(QLatin1Char('='), plant);
		if (!location.isEmpty())
			id += withSign(QLatin1Char('+'), location);
		if (!suffix.isEmpty())
			id += withSign(QLatin1Char('-'), suffix);
		return id;
	}

	/**
		@brief AssignVariables::buildStructureId
		@sa the declaration
	*/
	QString AssignVariables::buildStructureId(const QString &plant, const QString &location,
											  const QString &product, const QString &label)
	{
		QString id = buildStructureId(plant, location, QString());
		if (label.isEmpty())
			return id;
		const QString signed_label = withSign(QLatin1Char('-'), label);
			//Typed in full already: "-A1-K1", or "-A1" itself, inside A1.
			//Not "-A10" inside A1: the level ends at the next sign.
		const bool has_levels = !product.isEmpty()
				&& signed_label.startsWith(product)
				&& (signed_label.size() == product.size()
					|| signed_label.at(product.size()) == QLatin1Char('-'));
		return id + (has_levels ? QString() : product) + signed_label;
	}

	/**
		@brief AssignVariables::addProductLevel
		@sa the declaration
	*/
	QString AssignVariables::addProductLevel(const QString &chain, const QString &prefix)
	{
		const QString level = prefix.trimmed();
		return level.isEmpty() ? chain : chain + withSign(QLatin1Char('-'), level);
	}

	/**
		@brief AssignVariables::outsideBoxMark
		@sa the declaration
	*/
	QString AssignVariables::outsideBoxMark(const QString &designation, bool outside)
	{
		if (!outside || designation.isEmpty()
				|| designation.startsWith(QLatin1Char('>'))) {
			return designation;
		}
		return QLatin1Char('>') + designation;
	}

	/**
		@brief AssignVariables::withoutOutsideBoxMark
		@sa the declaration
	*/
	QString AssignVariables::withoutOutsideBoxMark(const QString &label)
	{
		return label.startsWith(QLatin1Char('>')) ? label.mid(1) : label;
	}

	/**
		@brief AssignVariables::withHigherLevel
		@sa the declaration
	*/
	QString AssignVariables::withHigherLevel(QChar sign, const QString &higher, const QString &value)
	{
		QString level = higher.trimmed();
		if (level.isEmpty())
			return value;
		const QString doubled = QString(2, sign);
		while (level.startsWith(sign))
			level.remove(0, 1);
		if (level.isEmpty())
			return value;
		return doubled + level + (value.isEmpty() ? QString() : withSign(sign, value));
	}

	void AssignVariables::assignTitleBlockVar()
	{
		DiagramContext fields = m_context.title_block_fields;
		for (int i = 0; i < fields.count(); i++)
		{
			QString folio_variable = fields.keys().at(i);
			QVariant folio_value = fields[folio_variable];

			if (m_assigned_label.contains(folio_variable)) {
				m_assigned_label.replace("%{" + folio_variable + "}", folio_value.toString());
				m_assigned_label.replace("%"  + folio_variable      , folio_value.toString());
			}
		}
	}

	void AssignVariables::assignProjectVar()
	{
		DiagramContext properties = m_context.project_properties;
		for (int i = 0; i < properties.count(); i++)
		{
			QString folio_variable = properties.keys().at(i);
			QVariant folio_value = properties[folio_variable];

			if (m_assigned_label.contains(folio_variable)) {
				m_assigned_label.replace("%{" + folio_variable + "}", folio_value.toString());
				m_assigned_label.replace("%"  + folio_variable      , folio_value.toString());
			}
		}
	}

	void AssignVariables::assignSequence()
	{
		int max = qMax(
						qMax(
							qMax(m_seq_struct.unit_folio.size(),
								 m_seq_struct.ten_folio.size()),
							qMax(m_seq_struct.hundred_folio.size(),
								 m_seq_struct.unit.size())),
						qMax(
							qMax(m_seq_struct.hundred.size(),
								 m_seq_struct.ten.size()),
							qMax(m_seq_struct.alpha.size(),
								 m_seq_struct.wrap.size()))
					);

			// Highest number first: "%sequ_1" is also the start of
			// "%sequ_10", so replacing 1 before 10 would turn %sequ_10
			// into the first value followed by a "0".
		for (int i=max; i>=1 ; i--)
		{
			if (m_assigned_label.contains("%sequ_" + QString::number(i)) && m_seq_struct.unit.size() >= i) {
				m_assigned_label.replace("%sequ_" + QString::number(i),m_seq_struct.unit.at(i-1));
			}
			if (m_assigned_label.contains("%seqw_" + QString::number(i)) && m_seq_struct.wrap.size() >= i) {
				m_assigned_label.replace("%seqw_" + QString::number(i),m_seq_struct.wrap.at(i-1));
			}
			if (m_assigned_label.contains("%seqt_" + QString::number(i)) && m_seq_struct.ten.size() >= i) {
				m_assigned_label.replace("%seqt_" + QString::number(i),m_seq_struct.ten.at(i-1));
			}
			if (m_assigned_label.contains("%seqh_" + QString::number(i)) && m_seq_struct.hundred.size() >= i) {
				m_assigned_label.replace("%seqh_" + QString::number(i),m_seq_struct.hundred.at(i-1));
			}
			if (m_assigned_label.contains("%sequf_" + QString::number(i)) && m_seq_struct.unit_folio.size() >= i) {
				m_assigned_label.replace("%sequf_" + QString::number(i),m_seq_struct.unit_folio.at(i-1));
			}
			if (m_assigned_label.contains("%seqtf_" + QString::number(i)) && m_seq_struct.ten_folio.size() >= i) {
				m_assigned_label.replace("%seqtf_" + QString::number(i),m_seq_struct.ten_folio.at(i-1));
			}
			if (m_assigned_label.contains("%seqhf_" + QString::number(i)) && m_seq_struct.hundred_folio.size() >= i) {
				m_assigned_label.replace("%seqhf_" + QString::number(i),m_seq_struct.hundred_folio.at(i-1));
			}
			if (m_assigned_label.contains("%seqa_" + QString::number(i)) && m_seq_struct.alpha.size() >= i) {
				m_assigned_label.replace("%seqa_" + QString::number(i),m_seq_struct.alpha.at(i-1));
			}
		}
	}

	/**
		@brief setSequentialToList
		Append all sequential of type type owned by context in list
		@param list : list to have value inserted
		@param context : numerotation context to retrieve value
		@param type : type of sequential
		(unit, unitfolio, ten, tenfolio, hundred, hundredfolio)
	*/
	void setSequentialToList(QStringList &list,
				 NumerotationContext &context,
				 const QString& type)
	{
		for (int i = 0; i < context.size(); i++)
		{
				//A plant counter is numbered like a unit, under the
				//same %sequ_ placeholders, in the order of the parts
			if (context.itemAt(i).at(0) == type
					|| (type == QLatin1String("unit")
						&& context.itemAt(i).at(0) == QLatin1String("unitplant")))
			{
				const QStringList item = context.itemAt(i);
					//A zero-padding mask, spreadsheet style: its length is the
					//minimum number of digits. It overrides the width implied
					//by the part type, so "Chiffre 01" with a mask of "0000"
					//pads to four. An absent mask -- which is every context
					//written before the field existed -- falls through to the
					//type's own width, so nothing about existing projects
					//changes.
				const QString mask = NumerotationContext::formatOf(item);
				QString number;
				if (type == "alpha")
						//Alphabetic value, not an integer -- used as-is.
					number = item.at(1);
				else if (!mask.isEmpty())
					number = QString("%1").arg(item.at(1).toInt(), mask.length(), 10, QChar('0'));
				else if (type == "ten" || type == "tenfolio")
					number = QString("%1").arg(item.at(1).toInt(), 2, 10, QChar('0'));
				else if (type == "hundred" || type == "hundredfolio")
					number = QString("%1").arg(item.at(1).toInt(), 3, 10, QChar('0'));
				else number = QString::number(item.at(1).toInt());
					list.append(number);
			}
		}
	}

	/**
		@brief setFolioSequentialToHash
		Insert all value of list in hash with key autoNumName
		@param list : list to get values from
		@param hash : hash to have values inserted
		@param autoNumName : name to use as key of hash
	*/
	void setFolioSequentialToHash(QStringList &list,
				      QHash<QString,
				      QStringList> &hash,
				      const QString& autoNumName)
	{
		if (hash.isEmpty() || !hash.contains(autoNumName))
		{
			QStringList max;
			for (int i = 0; i < list.size(); i++)
			{
				max.append(list.at(i));
			}
			hash.insert(autoNumName,max);
		}
		else if (hash.contains(autoNumName))
		{
				//Load the String List and update it
			QStringList max = hash.value(autoNumName);
			for (int i = 0; i < list.size(); i++)
			{
					//The rule has more parts than when this
					//folio was last numbered
				if (i >= max.size())
				{
					max.append(list.at(i));
					hash.insert(autoNumName,max);
				}
				else if ((list.at(i).toInt()) > max.at(i).toInt())
				{
					max.replace(i,list.at(i));
					hash.remove(autoNumName);
					hash.insert(autoNumName,max);
				}
			}
		}
	}

	namespace
	{
			///Where @p diagram keeps the counters of one level for @p owner
		QHash<QString, QStringList> &folioHash(
				Diagram *diagram, FolioCounterOwner owner,
				QHash<QString, QStringList> Diagram::*element,
				QHash<QString, QStringList> Diagram::*conductor)
		{
			return diagram->*(owner == FolioCounterOwner::Conductor
					  ? conductor : element);
		}

			///What Diagram::setFolioSeqValues() calls @p owner
		QString ownerName(FolioCounterOwner owner)
		{
			return owner == FolioCounterOwner::Conductor
					? QStringLiteral("conductor")
					: QStringLiteral("element");
		}
	}

	/**
		@brief storeFolioSequential
		The numbers @p seq has just given on @p diagram under the name
		@p key are what that folio's own counter reads now.

		setFolioSequentialToHash() only ever raises the counter, which
		is right while numbers only go up and wrong as soon as a folio
		is numbered over from the start or its counter is put back by
		hand: the old high value would be read again the next time the
		folio is opened, and the numbering would go on from there.
		Both the hash and the saved rows are written, the way
		insertFolioSeqHash() writes them.
	*/
	void storeFolioSequential(Diagram *diagram, const QString &key,
				  const sequentialNumbers &seq,
				  FolioCounterOwner owner)
	{
		if (!diagram || owner == FolioCounterOwner::None) {
			return;
		}
		const struct {
			const QString level;
			const QStringList *values;
		} levels[] = {
			{QStringLiteral("unitfolio"),   &seq.unit_folio},
			{QStringLiteral("tenfolio"),    &seq.ten_folio},
			{QStringLiteral("hundredfolio"), &seq.hundred_folio},
		};
		for (const auto &level : levels)
		{
			if (level.values->isEmpty()) {
				continue;
			}
			diagram->setFolioSeqValues(ownerName(owner),
						  level.level, key, *level.values);
		}
	}

	/**
		@brief folioCounterState
		@return where @p diagram has got to in @p owner's numbering @p key
	*/
	FolioCounterState folioCounterState(Diagram *diagram, const QString &key,
					    FolioCounterOwner owner)
	{
		using D = Diagram;
		FolioCounterState state;
		state.diagram = diagram;
		state.key = key;
		state.owner = owner;
		if (diagram && owner != FolioCounterOwner::None) {
			state.unit = folioHash(diagram, owner,
					&D::m_elmt_unitfolio_max,
					&D::m_cnd_unitfolio_max).value(key);
			state.ten = folioHash(diagram, owner,
					&D::m_elmt_tenfolio_max,
					&D::m_cnd_tenfolio_max).value(key);
			state.hundred = folioHash(diagram, owner,
					&D::m_elmt_hundredfolio_max,
					&D::m_cnd_hundredfolio_max).value(key);
		}
		return state;
	}

	/**
		@brief restoreFolioCounters
		Put the folio of @p state back to where it was when
		folioCounterState() read it, a level which had handed out nothing
		included
	*/
	void restoreFolioCounters(const FolioCounterState &state)
	{
		if (!state.diagram || state.owner == FolioCounterOwner::None) {
			return;
		}
		const QString owner = ownerName(state.owner);
		state.diagram->setFolioSeqValues(owner, QStringLiteral("unitfolio"),
						 state.key, state.unit);
		state.diagram->setFolioSeqValues(owner, QStringLiteral("tenfolio"),
						 state.key, state.ten);
		state.diagram->setFolioSeqValues(owner, QStringLiteral("hundredfolio"),
						 state.key, state.hundred);
	}

	/**
		@brief moveFolioCounters
		What an undo command does to a folio's counter: take it from @p from
		to @p to. A level which is not at @p from any more was set by the
		user since (the numbering panel is not on the undo stack): it stays.

		A folio which has handed out nothing has no value, but opening it
		writes one, a step below the rule's start
		(Diagram::insertFolioSeqHash()): that is still @p from. Any other
		value was set by the user.
	*/
	void moveFolioCounters(const FolioCounterState &from,
			       const FolioCounterState &to)
	{
		FolioCounterState now = folioCounterState(to.diagram, to.key,
							  to.owner);
		NumerotationContext rule;
		if (to.diagram && to.diagram->project()) {
			QETProject *project = to.diagram->project();
			rule = to.owner == FolioCounterOwner::Conductor
					? project->conductorAutoNum(to.key)
					: project->elementAutoNum(to.key);
		}
		const auto opened = [&rule](const QString &level)
		{
			QStringList values;
			for (int i = 0 ; i < rule.size() ; ++i) {
				const QStringList part = rule.itemAt(i);
				if (part.size() > 3 && part.at(0) == level) {
					values << QString::number(part.at(3).toInt()
								  - part.at(2).toInt());
				}
			}
			return values;
		};
			//By value: the panel writes "1" where a numbering wrote "01"
		const auto same = [](const QStringList &a, const QStringList &b)
		{
			return std::equal(a.cbegin(), a.cend(), b.cbegin(), b.cend(),
					  [](const QString &x, const QString &y)
					  { return x.toInt() == y.toInt(); });
		};
		const auto move = [&opened, &same](QStringList &value,
					    const QStringList &before,
					    const QStringList &after,
					    const QString &level)
		{
			if (same(value, before)
			    || (before.isEmpty() && same(value, opened(level)))) {
				value = after;
			}
		};
		move(now.unit, from.unit, to.unit, QStringLiteral("unitfolio"));
		move(now.ten, from.ten, to.ten, QStringLiteral("tenfolio"));
		move(now.hundred, from.hundred, to.hundred,
		     QStringLiteral("hundredfolio"));
		restoreFolioCounters(now);
	}

	/**
		@brief setSequential
		Fill seqStruct
		@param label : label of sequential to fill
		(%sequ_, %sequf_, %seqt_, ect....)
		@param seqStruct : struct to fill
		@param context : numerotation context use
		to know the current sequential num.
		@param diagram : diagram where the sequential occur,
		notably use when label is folio type
		(%sequf_, %seqtf_, %seqhf_),
		to keep up to date the current sequential of folio.
		@param hashKey :
		the hash key used to store the sequential for folio type.
		@param owner : whose counters of the folio those are
	*/
	void setSequential(const QString& label,
			   sequentialNumbers &seqStruct,
			   NumerotationContext &context,
			   Diagram *diagram,
			   const QString& hashKey,
			   FolioCounterOwner owner)
	{
		const auto keep = [&](QStringList &list,
				QHash<QString, QStringList> Diagram::*element,
				QHash<QString, QStringList> Diagram::*conductor)
		{
			if (owner != FolioCounterOwner::None) {
				setFolioSequentialToHash(
					list,
					folioHash(diagram, owner, element, conductor),
					hashKey);
			}
		};
		if (!context.isEmpty())
		{
			if (label.contains("%sequ_"))
			{
				autonum::setSequentialToList(seqStruct.unit, context,"unit");
			}
			if (label.contains("%seqw_"))
			{
				autonum::setSequentialToList(seqStruct.wrap, context,"wrap");
			}
			if (label.contains("%sequf_"))
			{
				autonum::setSequentialToList(seqStruct.unit_folio, context,"unitfolio");
				keep(seqStruct.unit_folio,
				     &Diagram::m_elmt_unitfolio_max,
				     &Diagram::m_cnd_unitfolio_max);
			}
			if (label.contains("%seqt_"))
			{
				autonum::setSequentialToList(seqStruct.ten, context,"ten");
			}
			if (label.contains("%seqtf_"))
			{
				autonum::setSequentialToList(seqStruct.ten_folio, context,"tenfolio");
				keep(seqStruct.ten_folio,
				     &Diagram::m_elmt_tenfolio_max,
				     &Diagram::m_cnd_tenfolio_max);
			}
			if (label.contains("%seqh_"))
			{
				autonum::setSequentialToList(seqStruct.hundred, context,"hundred");
			}
			if (label.contains("%seqhf_"))
			{
				autonum::setSequentialToList(seqStruct.hundred_folio, context,"hundredfolio");
				keep(seqStruct.hundred_folio,
				     &Diagram::m_elmt_hundredfolio_max,
				     &Diagram::m_cnd_hundredfolio_max);
			}
			if (label.contains("%seqa_"))
			{
				autonum::setSequentialToList(seqStruct.alpha, context,"alpha");
			}
		}
	}

	/**
		@brief resetFolioCounters
		@param nc the rule to read
		@return the same rule, with the parts whose counter belongs to a
		single folio put back to the beginning that folio is numbered
		from -- the initial value the rule carries for it -- while the
		parts counting over the whole project are left alone
	*/
	NumerotationContext resetFolioCounters(const NumerotationContext &nc)
	{
		NumerotationContext out = nc;
		for (int i = 0; i < out.size(); ++i)
		{
			const QStringList parts = out.itemAt(i);
			if (parts.isEmpty()) continue;

			const QString &type = parts.at(0);
			if (type == QLatin1String("unitfolio")
					|| type == QLatin1String("tenfolio")
					|| type == QLatin1String("hundredfolio"))
			{
					//The beginning a folio is numbered from is the one
					//written into the rule, never a hard 1: a counter
					//starting at 5 starts every folio at 5.
				const bool has_start = parts.size() > 3
						&& !parts.at(3).isEmpty();
				out.replaceValue(i, has_start ? parts.at(3)
											  : QStringLiteral("1"));
			}
		}
		return out;
	}

	/**
		@brief folioCounters
		@param nc the rule to read, its counters as they are
		@param diagram the folio which is being numbered
		@param key the numbering's name in the folio's own counters
		@return @p nc with its folio-bound counters set to where
		@p diagram has got to under @p key -- the numbers it has handed
		out, plus one step -- or to where the rule says a folio starts
		when it has handed out none yet. The parts which count over the
		whole project are left exactly as they are.
	*/
	NumerotationContext folioCounters(const NumerotationContext &nc,
					  Diagram *diagram,
					  const QString &key,
					  FolioCounterOwner owner)
	{
		NumerotationContext out = nc;
		if (!diagram) {
			return out;
		}
		const FolioCounterState at = folioCounterState(diagram, key, owner);
		const QStringList unit = at.unit;
		const QStringList ten = at.ten;
		const QStringList hundred = at.hundred;
		int i_unit = 0;
		int i_ten = 0;
		int i_hundred = 0;

		for (int i = 0 ; i < out.size() ; ++i)
		{
			const QStringList parts = out.itemAt(i);
			if (parts.isEmpty()) {
				continue;
			}
			const QString &type = parts.at(0);
			const QStringList *given = nullptr;
			int *index = nullptr;
			if (type == QLatin1String("unitfolio")) {
				given = &unit;
				index = &i_unit;
			} else if (type == QLatin1String("tenfolio")) {
				given = &ten;
				index = &i_ten;
			} else if (type == QLatin1String("hundredfolio")) {
				given = &hundred;
				index = &i_hundred;
			} else {
				continue;
			}

				//The beginning a folio is numbered from is the one
				//written into the rule, never a hard 1: a counter
				//starting at 5 starts every folio at 5.
			const bool has_start = parts.size() > 3
					&& !parts.at(3).isEmpty();
			const int start = has_start ? parts.at(3).toInt() : 1;
				//A wire part with a step of 0 only moves with a cyclic
				//part: its counter reads the next number already
				//(folioNumbersBefore())
			int increase = parts.size() > 2 && !parts.at(2).isEmpty()
					? parts.at(2).toInt() : 1;
			if (owner != FolioCounterOwner::Conductor) {
				increase = std::max(1, increase);
			}

			const int value = *index < given->size()
					? given->at(*index).toInt() + increase
					: start;
			++(*index);
			out.replaceValue(i, QString::number(value));
		}
		return out;
	}

	/**
		@brief plantCounters
		@param nc the conductor numbering rule, its counters as they are
		@param project the project which keeps the plant counters
		@param plant the plant (=) of the folio being numbered
		@param scheme the numbering's name
		@return @p nc with its plant counters ("unitplant" parts) set to
		where @p plant has got to under @p scheme -- the numbers it has
		been given, plus one step -- or to where the rule starts when it
		has been given none yet. Other parts are left as they are: a plant
		counter numbers each plant on its own, as projects numbered per
		installation do, while a unit counts over the whole project.
	*/
	NumerotationContext plantCounters(const NumerotationContext &nc,
					  QETProject *project,
					  const QString &plant,
					  const QString &scheme)
	{
		if (!project) {
			return nc;
		}
		return plantCounters(nc, project->conductorPlantCounter(scheme, plant));
	}

	/**
		@brief plantCounters
		@return @p nc with its plant counters set to follow @p given, the
		values they last gave (none: the rule's start)
	*/
	NumerotationContext plantCounters(const NumerotationContext &nc,
					  const QStringList &given)
	{
		NumerotationContext out = nc;
		int index = 0;
		for (int i = 0 ; i < out.size() ; ++i)
		{
			const QStringList parts = out.itemAt(i);
			if (parts.isEmpty() || parts.at(0) != QLatin1String("unitplant")) {
				continue;
			}
			const bool has_start = parts.size() > 3
					&& !parts.at(3).isEmpty();
			const int start = has_start ? parts.at(3).toInt() : 1;
			const int increase = parts.size() > 2
					&& !parts.at(2).isEmpty()
					? std::max(1, parts.at(2).toInt()) : 1;
			const int value = index < given.size()
					? given.at(index).toInt() + increase
					: start;
			++index;
			out.replaceValue(i, QString::number(value));
		}
		return out;
	}

	/**
		@brief storePlantCounters
		Keep the values the plant counters of @p given (the rule a conductor
		was just numbered with) gave in @p plant, for the next conductor
		there. Nothing is kept for a rule without plant counters.
	*/
	void storePlantCounters(QETProject *project, const QString &plant,
				const QString &scheme,
				const NumerotationContext &given)
	{
		if (!project) {
			return;
		}
		const QStringList values = plantCounterValues(given);
		if (!values.isEmpty()) {
			project->setConductorPlantCounter(scheme, plant, values);
		}
	}

	/**
		@brief plantCounterValues
		@return the values of the plant counters of @p nc, in order
	*/
	QStringList plantCounterValues(const NumerotationContext &nc)
	{
		QStringList values;
		for (int i = 0 ; i < nc.size() ; ++i)
		{
			const QStringList parts = nc.itemAt(i);
			if (!parts.isEmpty() && parts.at(0) == QLatin1String("unitplant")) {
				values << parts.at(1);
			}
		}
		return values;
	}

	/**
		@brief sequenceOf
		@return the sequential numbers a label numbered with @p nc carries,
		every kind of counter, as setSequential() fills them -- without
		touching any folio's counters
	*/
	sequentialNumbers sequenceOf(const NumerotationContext &nc)
	{
		sequentialNumbers seq;
		NumerotationContext context = nc;
		setSequentialToList(seq.unit, context, QStringLiteral("unit"));
		setSequentialToList(seq.wrap, context, QStringLiteral("wrap"));
		setSequentialToList(seq.unit_folio, context, QStringLiteral("unitfolio"));
		setSequentialToList(seq.ten, context, QStringLiteral("ten"));
		setSequentialToList(seq.ten_folio, context, QStringLiteral("tenfolio"));
		setSequentialToList(seq.hundred, context, QStringLiteral("hundred"));
		setSequentialToList(seq.hundred_folio, context, QStringLiteral("hundredfolio"));
		setSequentialToList(seq.alpha, context, QStringLiteral("alpha"));
		return seq;
	}

	/**
		@brief folioNumbersBefore
		@param next the rule as it stands for the next number
		@return what the counter of the folio reads
	*/
	sequentialNumbers folioNumbersBefore(const NumerotationContext &next)
	{
		NumerotationContext at = next;
		for (int i = 0 ; i < at.size() ; ++i) {
			const QStringList part = at.itemAt(i);
			if (part.size() > 2
					&& (part.at(0) == QLatin1String("unitfolio")
					    || part.at(0) == QLatin1String("tenfolio")
					    || part.at(0) == QLatin1String("hundredfolio"))) {
				at.replaceValue(i, QString::number(
						part.at(1).toInt() - part.at(2).toInt()));
			}
		}
		return sequenceOf(at);
	}

	/**
		@brief resetContextCounters
		@param nc the rule to read
		@return the same rule, with every part which counts set back to
		the value it started from
	*/
	NumerotationContext resetContextCounters(const NumerotationContext &nc)
	{
		NumerotationContext out = resetFolioCounters(nc);
		for (int i = 0; i < out.size(); ++i)
		{
			const QStringList parts = out.itemAt(i);
			if (parts.isEmpty()) continue;

			const QString &type = parts.at(0);
			if (type == QLatin1String("unit")
					|| type == QLatin1String("ten")
					|| type == QLatin1String("hundred"))
			{
				out.replaceValue(i, QStringLiteral("1"));
			}
			else if (type == QLatin1String("wrap"))
			{
					//A cyclic part walks over [0, modulus), so it goes
					//back to 0 rather than to 1
				out.replaceValue(i, QStringLiteral("0"));
			}
			else if (type == QLatin1String("alpha"))
			{
				out.replaceValue(i, QStringLiteral("a"));
			}
		}
		return out;
	}

	/**
		@brief numerotationContextToFormula
		@param nc
		@return the numerotation context, converted to formula
	*/
	QString numerotationContextToFormula(const NumerotationContext &nc)
	{
		QString type;
		QString value;
		QString formula;
		int count_unit = 0;
		int count_wrap = 0;
		int count_unitf = 0;
		int count_ten = 0;
		int count_tenf = 0;
		int count_hundred = 0;
		int count_hundredf = 0;
		int count_alpha = 0;

		for(int i=0 ; i<nc.size() ; i++)
		{
			type = nc.itemAt(i).at(0);
			value = nc.itemAt(i).at(1);

			if (type == "idfolio") {
				formula.append("%id");
			}
			else if (type == "folio") {
				formula.append("%F");
			}
			else if (type == "plant") {
				formula.append("%M");
			}
			else if (type == "locmach") {
				formula.append("%LM");
			}


			else if (type == "elementcolumn") {
				formula.append("%c");
			}
			else if (type == "elementline") {
				formula.append("%l");
			}
			else if (type == "elementprefix") {
				formula.append("%prefix");
			}
			else if (type == "string") {
				formula.append(value);
			}
			else if (type == "unit" || type == "unitplant") {
				count_unit++;
				formula.append("%sequ_" + QString::number(count_unit));
			}
			else if (type == "wrap") {
				count_wrap++;
				formula.append("%seqw_" + QString::number(count_wrap));
			}
			else if (type == "unitfolio") {
				count_unitf++;
				formula.append("%sequf_" + QString::number(count_unitf));
			}
			else if (type == "ten") {
				count_ten++;
				formula.append("%seqt_" + QString::number(count_ten));
			}
			else if (type == "tenfolio") {
				count_tenf++;
				formula.append("%seqtf_" + QString::number(count_tenf));
			}
			else if (type == "hundred") {
				count_hundred++;
				formula.append("%seqh_" + QString::number(count_hundred));
			}
			else if (type == "hundredfolio") {
				count_hundredf++;
				formula.append("%seqhf_" + QString::number(count_hundredf));
			}
			else if (type == "alpha") {
				count_alpha++;
				formula.append("%seqa_" + QString::number(count_alpha));
			}
		}

		return formula;
	}

	/**
		@brief elementPrefixForLocation
		@param location
		@return the prefix for an element represented by location,
			prefix can be null.
		Search for a prefix only if location represent
		an element embedded in a project
	*/
	QString elementPrefixForLocation(const ElementsLocation &location)
	{
		if (!location.isProject())
			return QString();

			//Directory names from the element up to (not including) the
			//collection root, outermost last -- path[dirLevel] is the
			//top-level category, path[1] the element's immediate parent
			//directory, path[0] the element's own file name (matched too:
			//a symbol may have a category, so a prefix, of its own). An unbounded
			//QStringList rather than a fixed-size array, because a custom
			//collection can nest deeper than the shipped one -- see
			//bugtracker #671 item 3.
		QStringList path;
			//A copy with the pins of a device type takes the prefix of the
			//symbol it is of: its own folder is described nowhere
		const QString origin = location.originalPath();
		if (origin != location.collectionPath()) {
			QStringList folders = origin.section(QStringLiteral("://"), 1)
					.split(QLatin1Char('/'), Qt::SkipEmptyParts);
			if (folders.size() > 1 && folders.first() == QLatin1String("import"))
				folders.removeFirst();
			if (!folders.isEmpty()) {
				const QString root = folders.size() > 1
						? folders.takeFirst() : QStringLiteral("import");
				for (const QString &folder : std::as_const(folders)) path.prepend(folder);
				return elementPrefixForTree(path, root);
			}
		}
		ElementsLocation current_location = location;
		while ((current_location.parent() != current_location)
			   && (current_location.parent().fileName() != "import"))
		{
			path << current_location.fileName();
			current_location = current_location.parent();
		}
			//User element without folder treatment
		if (path.isEmpty()) {
			path << current_location.fileName();
			current_location = current_location.parent();
		}
		return elementPrefixForTree(path, current_location.fileName());
	}

	/**
		@brief elementPrefixForTree
		The prefix of elementPrefixForLocation(), from where the element
		is in its collection
		@param path : the element's file name, then its folders up to (not
		including) the top-level tree of the collection, outermost last
		@param collection_root : the name of that top-level tree, e.g.
		"10_electric" -- or, for a custom/company collection not organised
		that way, whatever its top-level folder happens to be called
		@return the prefix, possibly null
	*/
	QString elementPrefixForTree(const QStringList &path,
								 const QString &collection_root)
	{
		const int dirLevel = path.size() - 1;

			//Every top-level common-collection tree (10_electric,
			//20_logic, 30_hydraulic, ...) may carry its own
			//qet_labels.xml, with categories relative to that tree, the
			//same way 10_electric/qet_labels.xml already does -- not just
			//10_electric, which is all the hardcoded check this replaces
			//used to allow (bugtracker #671 item 2). commonElementsDir()
			//-- unlike customElementsDir(), which normalises this itself
			//-- returns whatever path the user configured verbatim, with
			//no guaranteed trailing separator; concatenating a suffix onto
			//it directly used to silently mangle the path (and so the
			//prefix lookup) for any install relocated to a directory
			//without a trailing slash (#671 item 1). QDir::filePath()
			//joins correctly either way.
		{
			const QString common_file = QDir(QETApp::commonElementsDir())
					.filePath(collection_root + QStringLiteral("/qet_labels.xml"));
			const QString prefix = QetLabelsFile::prefixForPath(common_file, path, dirLevel);
			if (!prefix.isNull()) {
				return prefix;
			}
		}

			/* Which collection an element actually came from is not
			 * recoverable post-import (addElement() strips the protocol),
			 * so custom and company labels files are tried against two
			 * possible layouts: with the collection's top-level tree name
			 * folded into the path (a custom/company file organised as a
			 * mirror of the common collection, tree name included) and
			 * without it (a file scoped to just this one tree, matching
			 * how the common collection's own files are written). Custom
			 * is tried before company, so a user override wins over a
			 * shared one.
			 */
		QStringList path_from_root = path;
		path_from_root << collection_root;

		const QStringList candidate_dirs = {
			QETApp::customElementsDir(),
			QETApp::companyElementsDir()
		};
		for (const QString &dir : candidate_dirs) {
			const QString candidate =
					QDir(dir).filePath(QStringLiteral("qet_labels.xml"));
			for (const QStringList &segments : {path_from_root, path}) {
				const QString prefix = QetLabelsFile::prefixForPath(
							candidate, segments, segments.size() - 1);
				if (!prefix.isNull()) {
					return prefix;
				}
			}
		}
		return QString();
	}
}
