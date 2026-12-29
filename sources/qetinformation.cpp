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

#include <QObject>
#include <QHash>
#include <QRegularExpression>
#include "qetinformation.h"

/**
	@brief QETInformation::titleblockInfoKeys
	@return all available key for use with a titleblock
*/
QStringList QETInformation::titleblockInfoKeys()
{
	QStringList info_list = { DIA_AUTHOR,
							  DIA_DATE,
							  DIA_TITLE,
							  DIA_FILENAME,
							  DIA_PLANT,
							  DIA_LOCMACH,
							  DIA_FOLIO_GROUP,
							  DIA_FOLIO_SUBGROUP,
							  DIA_INDEX_REV,
							  QET_VERSION,
							  DIA_FOLIO,
							  DIA_FOLIO_ID,
							  PROJECT_FOLIO_TOTAL,
							  DIA_PREVIOUS_FOLIO_NUM,
							  DIA_NEXT_FOLIO_NUM,
							  PROJECT_TITLE,
							  PROJECT_PATH,
							  PROJECT_FILE_NAME,
							  PROJECT_SAVE_DATE,
							  PROJECT_SAVE_DATE_EU,
							  PROJECT_SAVE_DATE_US,
							  PROJECT_SAVE_TIME,
							  PROJECT_SAVED_FILE_NAME,
							  PROJECT_SAVED_FILE_PATH };
	return info_list;
}

/**
	@brief QETInformation::titleblockInfoKeysToVar
	@param info
	@return var in form %{my-var} corresponding to the info.
	if there is not available var for the given info, the returned var is %{void}
*/
QString QETInformation::titleblockInfoKeysToVar(const QString &info)
{
	if (titleblockInfoKeys().contains(info))
		return infoToVar(info);
	else
		return QString("%{void}");
}

/**
	@brief QETInformation::titleblockTranslatedKeyHashVar
	@return a QHash with for key, the translated information key of title block,
	and for value the corresponding var.
*/
QHash<QString, QString> QETInformation::titleblockTranslatedKeyHashVar()
{
	QHash <QString, QString> hash_;
	for (QString str : titleblockInfoKeys()) {
		hash_.insert(translatedInfoKey(str), titleblockInfoKeysToVar(str));
	}
	return hash_;
}

/**
 * @brief QETInformation::folioReportInfoKey
 * @return The info key available for dynamic element text item of a folio report
 */
QStringList QETInformation::folioReportInfoKeys()
{
	QStringList list = { ELMT_LABEL,
						 REPORT_REMOTE_ENDPOINT,
						 COND_FUNCTION,
						 COND_TENSION_PROTOCOL,
						 COND_COLOR,
						 COND_SECTION,
						 COND_TYPE };

	return list;
}
QHash<QString, QString> QETInformation::folioReportInfoKeyToVar()
{
	QHash <QString, QString> H_;
	H_.insert(ELMT_LABEL,            infoToVar(ELMT_LABEL));
	H_.insert(REPORT_REMOTE_ENDPOINT, REPORT_REMOTE_ENDPOINT_VAR);
	H_.insert(COND_FUNCTION,         infoToVar(COND_FUNCTION));
	H_.insert(COND_TENSION_PROTOCOL, infoToVar(COND_TENSION_PROTOCOL));
	H_.insert(COND_COLOR,            infoToVar(COND_COLOR));
	H_.insert(COND_SECTION,          infoToVar(COND_SECTION));
	H_.insert(COND_TYPE,             infoToVar(COND_TYPE));

	return H_;
}

QString QETInformation::folioReportInfoToVar(const QString &info)
{
	if (QETInformation::folioReportInfoKeys().contains(info))
		return infoToVar(info);
	else
		return (QString ("%{void}"));
}

QStringList QETInformation::conductorInfoKeys()
{
	QStringList list = 	{ COND_FORMULA,
						  COND_TEXT,
						  COND_FUNCTION,
						  COND_TENSION_PROTOCOL,
						  COND_COLOR,
						  COND_SECTION,
						 COND_TYPE };
	return  list;
}

QStringList QETInformation::diagramInfoKeys()
{
	QStringList list = { DIA_TITLE,
						 DIA_AUTHOR,
						 DIA_FILENAME,
						 DIA_FOLIO,
						 DIA_PLANT,
						 DIA_LOCMACH,
						 DIA_INDEX_REV,
						 DIA_DATE,
						 DIA_DISPLAY_FOLIO };
	return list;
}

QStringList QETInformation::elementInfoKeys()
{
	QStringList list = { ELMT_FORMULA,
						 ELMT_LABEL,
						 ELMT_TERMINAL_NUMBER,
						 ELMT_PLANT,
						 ELMT_LOCATION,
						 ELMT_HIGHER_PLANT,
						 ELMT_HIGHER_LOCATION,
						 ELMT_COMMENT,
						 ELMT_FUNCTION,
						 ELMT_DESCRIPTION,
						 ELMT_DESIGNATION,
						 ELMT_MANUFACTURER,
						 ELMT_MANUFACTURER_REF,
						 ELMT_MODEL,
						 ELMT_DEVICE_TYPE,
						 ELMT_CATEGORY,
						 ELMT_VOLTAGE_RATING,
						 ELMT_CURRENT_RATING,
						 ELMT_NOTES,
						 ELMT_MACHINE_MANUFACTURER_REF,
						 ELMT_SUPPLIER,
						 ELMT_EAN,
						 ELMT_QUANTITY,
						 ELMT_UNITY,
						 ELMT_WIDTH,
						 ELMT_HEIGHT,
						 ELMT_DEPTH,
						 ELMT_RAIL_AXIS,
						 ELMT_UNIT_PRICE,
						 ELMT_LABOUR_TIME,
						 ELMT_AUX1,
						 ELMT_DESCRIPTION_AUX1,
						 ELMT_DESIGNATION_AUX1,
						 ELMT_MANUFACTURER_AUX1,
						 ELMT_MANUFACTURER_REF_AUX1,
						 ELMT_MACHINE_MANUFACTURER_REF_AUX1,
						 ELMT_SUPPLIER_AUX1,
						 ELMT_QUANTITY_AUX1,
						 ELMT_UNITY_AUX1,
						 ELMT_AUX2,
						 ELMT_DESCRIPTION_AUX2,
						 ELMT_DESIGNATION_AUX2,
						 ELMT_MANUFACTURER_AUX2,
						 ELMT_MANUFACTURER_REF_AUX2,
						 ELMT_MACHINE_MANUFACTURER_REF_AUX2,
						 ELMT_SUPPLIER_AUX2,
						 ELMT_QUANTITY_AUX2,
						 ELMT_UNITY_AUX2,
						 ELMT_AUX3,
						 ELMT_DESCRIPTION_AUX3,
						 ELMT_DESIGNATION_AUX3,
						 ELMT_MANUFACTURER_AUX3,
						 ELMT_MANUFACTURER_REF_AUX3,
						 ELMT_MACHINE_MANUFACTURER_REF_AUX3,
						 ELMT_SUPPLIER_AUX3,
						 ELMT_QUANTITY_AUX3,
						 ELMT_UNITY_AUX3,
						 ELMT_AUX4,
						 ELMT_DESCRIPTION_AUX4,
						 ELMT_DESIGNATION_AUX4,
						 ELMT_MANUFACTURER_AUX4,
						 ELMT_MANUFACTURER_REF_AUX4,
						 ELMT_MACHINE_MANUFACTURER_REF_AUX4,
						 ELMT_SUPPLIER_AUX4,
						 ELMT_QUANTITY_AUX4,
						 ELMT_UNITY_AUX4,
						 ELMT_PLC_TYPE,
						 ELMT_PLC_ADDRESS,
						 ELMT_PLC_FUNCTION,
						 ELMT_PLC_COMMENT,
					 ELMT_PLC_CROSSREF,
					 ELMT_XREF,
					 "exclude_from_bom" };
	return list;
}

/**
	@brief QETInformation::terminalConductorInfoKeys
	@param connection_count : number of connection points of the symbol
	@return the information a text of a terminal symbol can read from the
	wires on it: the wire number, colour and section of all its wires,
	then of the wires of each connection point (conductor_text_1 ...),
	numbered from 1 from top to bottom, then left to right.
	Nothing of it is stored in the symbol.
*/
QStringList QETInformation::terminalConductorInfoKeys(int connection_count)
{
	const QStringList properties = { ELMT_CONDUCTOR_TEXT,
									 COND_COLOR,
									 COND_SECTION };
	QStringList list = properties;
	for (int i = 1 ; i <= connection_count ; ++i) {
		for (const QString &property : properties) {
			list << property + QLatin1Char('_') + QString::number(i);
		}
	}
	return list;
}

/**
	@brief QETInformation::isTerminalConductorInfo
	@param info : an information key
	@param property : if not null, set to the wire property @p info reads
	(ELMT_CONDUCTOR_TEXT, COND_COLOR or COND_SECTION)
	@param connection : if not null, set to the connection point @p info
	reads, from 1, or 0 for every connection point
	@return true if @p info is one of terminalConductorInfoKeys()
*/
bool QETInformation::isTerminalConductorInfo(const QString &info,
											 QString *property,
											 int *connection)
{
	static const QRegularExpression rx(
				QStringLiteral("^(conductor_text|conductor_color|conductor_section)(?:_([1-9]\\d*))?$"));
	const QRegularExpressionMatch match = rx.match(info);
	if (!match.hasMatch()) {
		return false;
	}
	if (property) {
		*property = match.captured(1);
	}
	if (connection) {
		*connection = match.captured(2).toInt();
	}
	return true;
}

/**
	@brief QETInformation::usesTerminalConductorInfo
	@return true if @p composite_text reads one of
	terminalConductorInfoKeys(), and so changes when a wire does
*/
bool QETInformation::usesTerminalConductorInfo(const QString &composite_text)
{
	return composite_text.contains(QLatin1String("%{conductor_text"))
			|| composite_text.contains(QLatin1String("%{conductor_color"))
			|| composite_text.contains(QLatin1String("%{conductor_section"));
}

/**
	@brief QETInformation::terminalStripInfoKeys
	@return the information a text of a terminal symbol can read from the
	terminal strip it is assigned to: its name, installation and location,
	and where the other symbols joined to the same block are drawn.
	Nothing of it is stored in the symbol; it is empty while the terminal
	is in no strip.
*/
QStringList QETInformation::terminalStripInfoKeys()
{
	static const QStringList keys { ELMT_TERMINAL_STRIP,
									ELMT_TERMINAL_STRIP_INSTALLATION,
									ELMT_TERMINAL_STRIP_LOCATION,
									ELMT_TERMINAL_STRIP_DRAWINGS };
	return keys;
}

/**
	@brief QETInformation::usesTerminalStripInfo
	@return true if @p composite_text reads one of terminalStripInfoKeys(),
	and so changes when the strip, or the terminal's place in one, does
*/
bool QETInformation::usesTerminalStripInfo(const QString &composite_text)
{
	return composite_text.contains(QLatin1String("%{terminal_strip"));
}

/**
 * @brief QETInformation::elementInfoToVar
 * @param info
 * @return The info to a variable or %{void} if @info
 * is not an element information
 */
QString QETInformation::elementInfoToVar(const QString &info)
{
	if (QETInformation::elementInfoKeys().contains(info))
		return infoToVar(info);
	else
		return (QString ("%{void}"));
}

/**
 * @brief QETInformation::isNumericInfoKey
 * @param key an element information key
 * @return true for the information which holds a plain number --
 * width, height, depth, unit price, labour time -- and so is edited
 * with a NumericInfoValidator, so a list can add it up later.
 */
bool QETInformation::isNumericInfoKey(const QString &key)
{
	return key == ELMT_WIDTH || key == ELMT_HEIGHT || key == ELMT_DEPTH
			|| key == ELMT_RAIL_AXIS
			|| key == ELMT_UNIT_PRICE || key == ELMT_LABOUR_TIME;
}

/**
 * @brief QETInformation::numericInfoPattern
 * @return the pattern used to validate numeric elementInformation
 * fields (see isNumericInfoKey()): digits with an optional "."
 * as decimal separator, requiring at least one digit overall so a
 * lone "." can never be a complete, acceptable value on its own.
 * A size in mm takes two decimals; a unit price or a labour time
 * takes four, for a part bought by the reel (0.0045) or a job of a
 * few minutes (0.125 h).
 * @param key the information the value is for
 */
QRegularExpression QETInformation::numericInfoPattern(const QString &key)
{
	if (key == ELMT_UNIT_PRICE || key == ELMT_LABOUR_TIME)
		return QRegularExpression(QStringLiteral(R"(^[0-9]+$|^[0-9]*\.[0-9]{1,4}$)"));
	return QRegularExpression(QStringLiteral(R"(^[0-9]+$|^[0-9]*\.[0-9]{1,2}$)"));
}

/**
	@brief QETInformation::NumericInfoValidator::NumericInfoValidator
	@param key the information the value is for, see numericInfoPattern()
	@param parent
*/
QETInformation::NumericInfoValidator::NumericInfoValidator(const QString &key, QObject *parent) :
	QRegularExpressionValidator(numericInfoPattern(key), parent)
{
}

/**
	@brief QETInformation::NumericInfoValidator::validate
	Rewrites any "," in @a input to "." in place, then delegates to
	the base class for the actual numericInfoPattern() check. @a pos
	is left untouched by the rewrite itself -- replacing "," with "."
	never changes the string's length, so the cursor position the
	caller already tracked stays correct.
	@param input the text being validated; may be rewritten
	@param pos the cursor position within @a input
	@return the resulting validation state
*/
QValidator::State QETInformation::NumericInfoValidator::validate(QString &input, int &pos) const
{
	if (input.contains(QLatin1Char(',')))
		input.replace(QLatin1Char(','), QLatin1Char('.'));
	return QRegularExpressionValidator::validate(input, pos);
}

/**
 * @brief QETInformation::infoToVar
 * @param info
 * @return return the string @info prepended by %{ ans appended by }
 * example : if info is label, the returned string is %{label}
 */
QString QETInformation::infoToVar(const QString &info)
{
	return QString("%{")+info+QString("}");
}

/**
 * @brief QETInformation::translatedInfoKey
 * @param info
 * @return the information translated to the current local.
 * This function translate all information : element, conductor, diagram
 * Return an empty QString if don't match
 */
QString QETInformation::translatedInfoKey(const QString &info)
{
	if (info == REPORT_REMOTE_ENDPOINT)
		return QObject::tr("Remote endpoint");
	if      (info == ELMT_MODEL)                       return QObject::tr("Model");
	else if (info == ELMT_DEVICE_TYPE)                 return QObject::tr("Device type");
	else if (info == ELMT_CATEGORY)                    return QObject::tr("Category");
	else if (info == ELMT_VOLTAGE_RATING)              return QObject::tr("Rated voltage");
	else if (info == ELMT_CURRENT_RATING)              return QObject::tr("Rated current");
	else if (info == ELMT_NOTES)                       return QObject::tr("Notes");
	else if (info == DIA_AUTHOR)                       return QObject::tr("Author");
	else if (info == DIA_DATE)                         return QObject::tr("Date");
	else if (info == DIA_TITLE)                        return QObject::tr("Title");
	else if (info == DIA_FILENAME)                     return QObject::tr("File");
	else if (info == DIA_PLANT)                        return QObject::tr("Plant (=)");
	else if (info == DIA_LOCMACH)                      return QObject::tr("Location (+)");
	else if (info == DIA_FOLIO_GROUP)                  return QObject::tr("Folio group");
	else if (info == DIA_FOLIO_SUBGROUP)               return QObject::tr("Folio sub-group");
	else if (info == DIA_INDEX_REV)                    return QObject::tr("Revision index");
	else if (info == DIA_POS)                          return QObject::tr("Position");
	else if (info == QET_VERSION)                      return QObject::tr("Version of QElectroTech");
	else if (info == DIA_FOLIO)                        return QObject::tr("Sheet number");
	else if (info == DIA_FOLIO_ID)                     return QObject::tr("Sheet position");
	else if (info == PROJECT_FOLIO_TOTAL)              return QObject::tr("Number of sheets");
	else if (info == DIA_PREVIOUS_FOLIO_NUM)           return QObject::tr("Number of the previous sheet");
	else if (info == DIA_NEXT_FOLIO_NUM)               return QObject::tr("Number of the following sheet");
	else if (info == PROJECT_TITLE)                    return QObject::tr("Project title");
	else if (info == PROJECT_PATH)                     return QObject::tr("Project file path");
	else if (info == PROJECT_FILE_NAME)                return QObject::tr("File name");
	else if (info == PROJECT_SAVE_DATE)                return QObject::tr("Date of saving of the file in local date format");
	else if (info == PROJECT_SAVE_DATE_EU)             return QObject::tr("Date of saving of the file in the format DD-MM-YYYY");
	else if (info == PROJECT_SAVE_DATE_US)             return QObject::tr("Date of saving of the file in the format YYYY-MM-DD");
	else if (info == PROJECT_SAVE_TIME)                return QObject::tr("File saving time");
	else if (info == PROJECT_SAVED_FILE_NAME)          return QObject::tr("Name of the saved file");
	else if (info == PROJECT_SAVED_FILE_PATH)          return QObject::tr("Saved file path");
	else if (info == ELMT_FORMULA)                     return QObject::tr("Label formula");
	else if (info == ELMT_LABEL)                       return QObject::tr("Label");
	else if (info == ELMT_TERMINAL_NUMBER)             return QObject::tr("Terminal number");
	else if (info == ELMT_COMMENT)                     return QObject::tr("Annotation");
	else if (info == ELMT_FUNCTION)                    return QObject::tr("Function");
	else if (info == ELMT_DESCRIPTION)                 return QObject::tr("Textual description");
	else if (info == ELMT_DESIGNATION)                 return QObject::tr("Article number");
	else if (info == ELMT_MANUFACTURER)                return QObject::tr("Manufacturer");
	else if (info == ELMT_MANUFACTURER_REF)            return QObject::tr("Order number");
	else if (info == ELMT_MACHINE_MANUFACTURER_REF)    return QObject::tr("Internal number");
	else if (info == ELMT_SUPPLIER)                    return QObject::tr("Supplier");
	else if (info == ELMT_EAN)                         return QObject::tr("GTIN / EAN");
	else if (info == ELMT_QUANTITY)                    return QObject::tr("Quantity");
	else if (info == ELMT_UNITY)                       return QObject::tr("Unity");
	else if (info == ELMT_WIDTH)					   return QObject::tr("Width [mm]");
	else if (info == ELMT_HEIGHT)                      return QObject::tr("Height [mm]");
	else if (info == ELMT_DEPTH)                       return QObject::tr("Depth [mm]");
	else if (info == ELMT_RAIL_AXIS)                   return QObject::tr("Rail axis [mm]");
	else if (info == ELMT_UNIT_PRICE)                  return QObject::tr("Unit price");
	else if (info == ELMT_LABOUR_TIME)                 return QObject::tr("Labour time [h]");
	else if (info == ELMT_LOCATION)                    return QObject::tr("Location (+)");
	else if (info == ELMT_HIGHER_PLANT)                return QObject::tr("Higher-level function (==)");
	else if (info == ELMT_HIGHER_LOCATION)             return QObject::tr("Higher-level location (++)");
	else if (info == COND_FUNCTION)                    return QObject::tr("Function");
	else if (info == COND_TENSION_PROTOCOL)            return QObject::tr("Voltage / Protocol");
	else if (info == COND_COLOR)                       return QObject::tr("Wire color");
	else if (info == COND_SECTION)                     return QObject::tr("Wire section");
	else if (info == COND_TYPE)                        return QObject::tr("Conductor type");
	else if (info == COND_TEXT)                        return QObject::tr("Text");
	else if (info == COND_FORMULA)                     return QObject::tr("Text Formula");
	else if (info == ELMT_AUX1)                        return QObject::tr("Auxiliary block 1");
	else if (info == ELMT_DESCRIPTION_AUX1)                 return QObject::tr("Auxiliary 1 text description");
	else if (info == ELMT_DESIGNATION_AUX1)                 return QObject::tr("Auxiliary 1 article number");
	else if (info == ELMT_MANUFACTURER_AUX1)                return QObject::tr("Manufacturer of auxiliary 1");
	else if (info == ELMT_MANUFACTURER_REF_AUX1)            return QObject::tr("Order number auxiliary 1");
	else if (info == ELMT_MACHINE_MANUFACTURER_REF_AUX1)    return QObject::tr("Internal number of auxiliary 1");
	else if (info == ELMT_SUPPLIER_AUX1)                    return QObject::tr("supplier of auxiliary 1");
	else if (info == ELMT_QUANTITY_AUX1)                    return QObject::tr("Quantity of auxiliary 1");
	else if (info == ELMT_UNITY_AUX1)                       return QObject::tr("Unity of auxiliary 1");
	else if (info == ELMT_AUX2)                        return QObject::tr("Auxiliary block 2");
	else if (info == ELMT_DESCRIPTION_AUX2)                 return QObject::tr("Auxiliary 2 text description");
	else if (info == ELMT_DESIGNATION_AUX2)                 return QObject::tr("Auxiliary 2 article number");
	else if (info == ELMT_MANUFACTURER_AUX2)                return QObject::tr("Manufacturer of auxiliary 2");
	else if (info == ELMT_MANUFACTURER_REF_AUX2)            return QObject::tr("Order number auxiliary 2");
	else if (info == ELMT_MACHINE_MANUFACTURER_REF_AUX2)    return QObject::tr("Internal number of auxiliary 2");
	else if (info == ELMT_SUPPLIER_AUX2)                    return QObject::tr("supplier of auxiliary 2");
	else if (info == ELMT_QUANTITY_AUX2)                    return QObject::tr("Quantity of auxiliary 2");
	else if (info == ELMT_UNITY_AUX2)                       return QObject::tr("Unity of auxiliary 2");
	else if (info == ELMT_AUX3)                        return QObject::tr("Auxiliary block 3");
	else if (info == ELMT_DESCRIPTION_AUX3)                 return QObject::tr("Auxiliary 3 text description");
	else if (info == ELMT_DESIGNATION_AUX3)                 return QObject::tr("Auxiliary 3 article number");
	else if (info == ELMT_MANUFACTURER_AUX3)                return QObject::tr("Manufacturer of auxiliary 3");
	else if (info == ELMT_MANUFACTURER_REF_AUX3)            return QObject::tr("Order number auxiliary 3");
	else if (info == ELMT_MACHINE_MANUFACTURER_REF_AUX3)    return QObject::tr("Internal number of auxiliary 3");
	else if (info == ELMT_SUPPLIER_AUX3)                    return QObject::tr("supplier of auxiliary 3");
	else if (info == ELMT_QUANTITY_AUX3)                    return QObject::tr("Quantity of auxiliary 3");
	else if (info == ELMT_UNITY_AUX3)                       return QObject::tr("Unity of auxiliary 3");
	else if (info == ELMT_AUX4)                        return QObject::tr("Auxiliary block 4");
	else if (info == ELMT_DESCRIPTION_AUX4)                 return QObject::tr("Auxiliary 4 text description");
	else if (info == ELMT_DESIGNATION_AUX4)                 return QObject::tr("Auxiliary 4 article number");
	else if (info == ELMT_MANUFACTURER_AUX4)                return QObject::tr("Manufacturer of auxiliary 4");
	else if (info == ELMT_MANUFACTURER_REF_AUX4)            return QObject::tr("Order number auxiliary 4");
	else if (info == ELMT_MACHINE_MANUFACTURER_REF_AUX4)    return QObject::tr("Internal number of auxiliary 4");
	else if (info == ELMT_SUPPLIER_AUX4)                    return QObject::tr("supplier of auxiliary 4");
	else if (info == ELMT_QUANTITY_AUX4)                    return QObject::tr("Quantity of auxiliary 4");
	else if (info == ELMT_UNITY_AUX4)                       return QObject::tr("Unity of auxiliary 4");
	else if (info == ELMT_PLC_TYPE)                          return QObject::tr("Type PLC");
	else if (info == ELMT_PLC_ADDRESS)                       return QObject::tr("PLC address");
	else if (info == ELMT_PLC_FUNCTION)                      return QObject::tr("PLC function");
	else if (info == ELMT_PLC_COMMENT)                       return QObject::tr("PLC comment");
	else if (info == ELMT_PLC_CROSSREF)                      return QObject::tr("PLC cross-reference");
	else if (info == ELMT_XREF)                          return QObject::tr("Cross-reference");
	else if (info == QLatin1String("exclude_from_bom"))  return QObject::tr("Exclude from the bill of materials");
	else if (info == ELMT_CONDUCTOR_TEXT)                return QObject::tr("Wire number");
	else if (info == ELMT_TERMINAL_STRIP)                return QObject::tr("Terminal strip");
	else if (info == ELMT_TERMINAL_STRIP_INSTALLATION)   return QObject::tr("Terminal strip installation");
	else if (info == ELMT_TERMINAL_STRIP_LOCATION)       return QObject::tr("Terminal strip location");
	else if (info == ELMT_TERMINAL_STRIP_DRAWINGS)       return QObject::tr("Other drawings of the terminal");

	QString property;
	int connection = 0;
	if (isTerminalConductorInfo(info, &property, &connection) && connection) {
		return QObject::tr("%1, connection point %2")
				.arg(translatedInfoKey(property)).arg(connection);
	}
	return QString();
}

/**
 * @brief QETInformation::elementCustomInfoKeys
 * @param keys the keys of an element's information
 * @return, sorted, the keys of @p keys that are user-defined custom
 * properties (added with "Add a custom property"): every key that is
 * neither in elementInfoKeys() nor one the program stores for itself.
 */
QStringList QETInformation::elementCustomInfoKeys(const QStringList &keys)
{
	const QStringList known = elementInfoKeys()
			<< ELMT_FORMULA_ID
			<< QStringLiteral("auto_num_locked")
			<< QStringLiteral("potential_isolating")
			<< QStringLiteral("label_shown")
				//DeviceById::KeptId::own_place
			<< QStringLiteral("waits_at_own_place")
				//DeviceById::KeptId::full_id
			<< QStringLiteral("waits_for_full_id")
				//DeviceById::KeptId::waits
			<< QStringLiteral("waits_for_device")
				//A terminal's clamping points have a field of their own
				//(issue #2136)
			<< QStringLiteral("terminal_clamping_points")
				//and its sides a column in the Terminals tab
			<< QStringLiteral("terminal_sides")
			<< ELMT_OUTSIDE_BOX;

	QStringList custom;
	for (const QString &key : keys) {
		if (!known.contains(key)) {
			custom << key;
		}
	}
	custom.sort();
	return custom;
}

/**
 * @brief QETInformation::toInfoKey
 * @param name a property name as the user types it, "Address A"
 * @return @p name as an information key, "address_a": lower case,
 * accents dropped, a space becomes "_", and anything else a key cannot
 * hold (DiagramContext::isKeyAcceptable()) is left out. Every released
 * QElectroTech drops a key that does not match when it opens a project.
 */
QString QETInformation::toInfoKey(const QString &name)
{
	QString key;
	for (const QChar c : name.normalized(QString::NormalizationForm_KD).toLower())
	{
		if ((c >= QLatin1Char('a') && c <= QLatin1Char('z'))
			|| (c >= QLatin1Char('0') && c <= QLatin1Char('9'))
			|| c == QLatin1Char('-') || c == QLatin1Char('_'))
			key += c;
		else if (c.isSpace())
			key += QLatin1Char('_');
	}
	return key;
}

QStringList QETInformation::elementEditorElementInfoKeys()
{
	QStringList list = { ELMT_LABEL,
						 ELMT_PLANT,
						 ELMT_LOCATION,
						 ELMT_COMMENT,
						 ELMT_FUNCTION,
						 ELMT_DESCRIPTION,
						 ELMT_DESIGNATION,
						 ELMT_MANUFACTURER,
						 ELMT_MANUFACTURER_REF,
						 ELMT_MODEL,
						 ELMT_CATEGORY,
						 ELMT_VOLTAGE_RATING,
						 ELMT_CURRENT_RATING,
						 ELMT_NOTES,
						 ELMT_MACHINE_MANUFACTURER_REF,
						 ELMT_SUPPLIER,
						 ELMT_EAN,
						 ELMT_QUANTITY,
						 ELMT_UNITY,
						 ELMT_WIDTH,
						 ELMT_HEIGHT,
						 ELMT_DEPTH,
						 ELMT_RAIL_AXIS,
						 ELMT_UNIT_PRICE,
						 ELMT_LABOUR_TIME,
						 ELMT_AUX1,
						 ELMT_DESCRIPTION_AUX1,
						 ELMT_DESIGNATION_AUX1,
						 ELMT_MANUFACTURER_AUX1,
						 ELMT_MANUFACTURER_REF_AUX1,
						 ELMT_MACHINE_MANUFACTURER_REF_AUX1,
						 ELMT_SUPPLIER_AUX1,
						 ELMT_QUANTITY_AUX1,
						 ELMT_UNITY_AUX1,
						 ELMT_AUX2,
						 ELMT_DESCRIPTION_AUX2,
						 ELMT_DESIGNATION_AUX2,
						 ELMT_MANUFACTURER_AUX2,
						 ELMT_MANUFACTURER_REF_AUX2,
						 ELMT_MACHINE_MANUFACTURER_REF_AUX2,
						 ELMT_SUPPLIER_AUX2,
						 ELMT_QUANTITY_AUX2,
						 ELMT_UNITY_AUX2,
						 ELMT_AUX3,
						 ELMT_DESCRIPTION_AUX3,
						 ELMT_DESIGNATION_AUX3,
						 ELMT_MANUFACTURER_AUX3,
						 ELMT_MANUFACTURER_REF_AUX3,
						 ELMT_MACHINE_MANUFACTURER_REF_AUX3,
						 ELMT_SUPPLIER_AUX3,
						 ELMT_QUANTITY_AUX3,
						 ELMT_UNITY_AUX3,
						 ELMT_AUX4,
						 ELMT_DESCRIPTION_AUX4,
						 ELMT_DESIGNATION_AUX4,
						 ELMT_MANUFACTURER_AUX4,
						 ELMT_MANUFACTURER_REF_AUX4,
						 ELMT_MACHINE_MANUFACTURER_REF_AUX4,
						 ELMT_SUPPLIER_AUX4,
						 ELMT_QUANTITY_AUX4,
						 ELMT_UNITY_AUX4 };
	return list;
}
