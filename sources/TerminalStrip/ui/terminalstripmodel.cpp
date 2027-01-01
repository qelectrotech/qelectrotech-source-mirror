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
#include "terminalstripmodel.h"
#include <TerminalStrip/terminalcatalog.h>
#include <TerminalStrip/terminalstrip.h>
#include <qetgraphicsitem/element.h>
#include <TerminalStrip/physicalterminal.h>
#include <TerminalStrip/realterminal.h>
#include <TerminalStrip/terminalcolor.h>
#include <TerminalStrip/terminalstripbridge.h>
#include <cable/cable.h>
#include <cable/cablemanager.h>
#include <qetproject.h>
#include <QLineEdit>
#include <QColor>
#include <QCoreApplication>
#include <QDebug>
#include <QLocale>
#include <QBrush>
#include <QVector>
#include <QComboBox>
#include <QSpinBox>
#include <QPainter>
#include <QApplication>
#include <QKeyEvent>
#include <QPlainTextEdit>
#include <QFrame>

/**
 * Some const int who describe what a column contain
 */
const int POS_CELL = 0;
const int LEVEL_CELL = 1;
const int LEVEL_0_CELL = 2;
const int LEVEL_1_CELL = 3;
const int LEVEL_2_CELL = 4;
const int LEVEL_3_CELL = 5;
const int LABEL_CELL = 6;
const int CONDUCTOR_CELL = 7;
const int XREF_CELL = 8;
const int CABLE_CELL = 9;
const int CABLE_WIRE_CELL = 10;
const int CABLE_TARGET_CELL = 11;
const int TYPE_CELL = 12;
const int FUNCTION_CELL = 13;
const int FORM_CELL = 14;
const int LED_CELL = 15;
const int SHIELD_CELL = 16;
const int COLOR_CELL = 17;
const int SECTION_CELL = 18;
const int WIDTH_CELL = 19;
const int SEPARATOR_CELL = 20;
const int END_STOP_CELL = 21;
const int CLAMPING_CELL = 22;
const int PART_CELL = 23;

const int COLUMN_COUNT = 24;

static QVector<bool> UNMODIFIED_CELL_VECTOR(COLUMN_COUNT, false);

/**
 * @brief modifiedCellKey
 * @return the key of the real terminal of @a data in the modified cells
 */
static const RealTerminal *modifiedCellKey(const modelRealTerminalData &data) {
	return data.real_terminal.toStrongRef().data();
}

/**
 * @brief parsePositiveNumber
 * Convert the text written by the user to a number >= 0
 * (a section in mm2 or a width in mm).
 * The comma and the dot are both accepted as decimal separator.
 * @param text
 * @param ok : true if the text is valid (empty text is valid and mean 0)
 * @return
 */
static qreal parsePositiveNumber(const QString &text, bool *ok)
{
	auto text_ = text.trimmed();
	text_.replace(QLatin1Char(','), QLatin1Char('.'));
	if (text_.isEmpty()) {
		*ok = true;
		return 0;
	}
	const auto value_ = text_.toDouble(ok);
	if (*ok && value_ < 0) {
		*ok = false;
	}
	return *ok ? value_ : 0;
}

/**
 * @brief TerminalStripModel::levelForColumn
 * Return the terminal level for column @a column
 * or -1 if column is not a level column
 * @param column
 * @return
 */
int TerminalStripModel::levelForColumn(Column column)
{
	switch (column) {
		case Level0: return 0;
		case Level1: return 1;
		case Level2: return 2;
		case Level3: return 3;
		default: return -1;
	}
}

/**
 * @brief TerminalStripModel::columnTypeForIndex
 * @param index
 * @return the thing (pos, level, type, function etc...) for @a index
 */
TerminalStripModel::Column TerminalStripModel::columnTypeForIndex(const QModelIndex &index)
{
	if (index.isValid())
	{
		switch (index.column()) {
			case 0: return Pos;
			case 1: return Level;
			case 2 : return Level0;
			case 3 : return Level1;
			case 4 : return Level2;
			case 5 : return Level3;
			case 6 : return Label;
			case 7 : return Conductor;
			case 8 : return XRef;
			case 9 : return Cable;
			case 10 : return CableWire;
			case 11 : return CableTarget;
			case 12 : return Type;
			case 13 : return Function;
			case 14 : return Form;
			case 15 : return Led;
			case 16 : return Shield;
			case 17 : return Color;
			case 18 : return Section;
			case 19 : return Width;
			case 20 : return Separator;
			case 21 : return EndStop;
			case 22 : return ClampingPoints;
			case 23 : return PartNumber;
			default : return Invalid;
		}
	}
	return Invalid;
}

/**
 * @brief TerminalStripModel::TerminalStripModel
 * @param terminal_strip
 * @param parent
 */
TerminalStripModel::TerminalStripModel(TerminalStrip *terminal_strip, QObject *parent) :
	QAbstractTableModel(parent),
	m_terminal_strip(terminal_strip)
{
	fillPhysicalTerminalData();

	connect(terminal_strip, &TerminalStrip::bridgeColorChanged, this, [this] {
		emit dataChanged(index(0, LEVEL_0_CELL),
						 index(rowCount(), LEVEL_3_CELL));
	});
	followXrefLabel();
}

/**
 * @brief TerminalStripModel::followXrefLabel
 * Show the cross-references anew when the project writes them another way.
 * The edits not applied yet are kept, which reload() would drop.
 */
void TerminalStripModel::followXrefLabel()
{
	disconnect(m_layout_connection);
	QETProject *project_ = m_terminal_strip ? m_terminal_strip->project()
											: nullptr;
	if (!project_) {
		return;
	}
	m_layout_connection = connect(
		&project_->projectPropertiesHandler().terminalStripLayoutHandler(),
		&TerminalStripLayoutsHandler::changed, this, [this] {
			if (rowCount() > 0) {
				emit dataChanged(index(0, XREF_CELL),
								 index(rowCount() - 1, XREF_CELL));
			}
		});
}

/**
 * @brief TerminalStripModel::setTerminalStrip
 * set the current terminal strip of this model to @a terminal_strip.
 * @param terminal_strip
 */
void TerminalStripModel::setTerminalStrip(TerminalStrip *terminal_strip)
{
	m_terminal_strip = terminal_strip;
	followXrefLabel();
	reload();
}

/**
 * @brief TerminalStripModel::reloadPartNumbers
 * Read the part numbers again, and nothing else: the edits not applied
 * yet are kept.
 */
void TerminalStripModel::reloadPartNumbers()
{
	if (!m_part_column) {
		return;
	}
	for (int row_ = 0 ; row_ < m_row_index.size() ; ++row_)
	{
		const auto place_ = m_row_index.at(row_);
		auto &data_ = m_physical_data[place_.physical_].real_data[place_.real_];
		const auto real_ = data_.real_terminal.toStrongRef();
		if (!real_) {
			continue;
		}
		const QString part_ = real_->terminalData().m_informations
				.value(QETInformation::ELMT_MANUFACTURER_REF).toString();
		if (part_ != data_.part_number_) {
			data_.part_number_ = part_;
			emit dataChanged(index(row_, PART_CELL), index(row_, PART_CELL));
		}
	}
}

int TerminalStripModel::rowCount(const QModelIndex &parent) const
{
	Q_UNUSED(parent)

	if (!m_terminal_strip) {
		return 0;
	}

	return m_row_count;
}

int TerminalStripModel::columnCount(const QModelIndex &parent) const
{
	Q_UNUSED(parent)
	return m_part_column ? COLUMN_COUNT : PART_CELL;
}

QVariant TerminalStripModel::data(const QModelIndex &index, int role) const
{
	if (index.row() >= rowCount(QModelIndex())) {
		return QVariant();
	}

	const auto mrtd = dataAtRow(index.row());


	if (role == ShieldCableRole && index.column() == CABLE_CELL) return mrtd.shield_cable_uuid_;
	if (mrtd.shield_cable_name_.has_value() && (role == Qt::DisplayRole || role == Qt::EditRole)) {
		if (index.column() == CABLE_CELL) return *mrtd.shield_cable_name_;
		if (index.column() == CABLE_WIRE_CELL) return QString();
	}
	if (role == Qt::DisplayRole)
	{
		switch (index.column()) {
			case POS_CELL :        return physicalDataAtIndex(index.row()).pos_;
			case LEVEL_CELL :      return mrtd.level_;
			case LABEL_CELL :      return mrtd.label_;
			case CONDUCTOR_CELL :  return mrtd.conductor_;
			case XREF_CELL :
			{
				if (mrtd.spare_) {
					return tr("Spare");
				}
					//A terminal drawn on several folios says where its
					//other drawings are (issue #2136)
				QStringList xref_{mrtd.Xref_};
				if (const auto real_ = mrtd.real_terminal.toStrongRef()) {
					xref_.first() = real_->Xref();
					for (const auto &drawing_ : real_->joinedDrawings()) {
						if (drawing_) {
							xref_.append(drawing_->Xref());
						}
					}
				}
				return xref_.join(QStringLiteral(", "));
			}
			case CABLE_CELL :      return mrtd.cable_;
			case CABLE_WIRE_CELL : return mrtd.cable_wire;
			case CABLE_TARGET_CELL : return mrtd.cable_target_;
			case TYPE_CELL :       return ElementData::translatedTerminalType(mrtd.type_);
			case FUNCTION_CELL :   return ElementData::translatedTerminalFunction(mrtd.function_);
			case FORM_CELL :       return ElementData::translatedTerminalForm(mrtd.form_);
			case COLOR_CELL :      return TerminalColor::displayName(mrtd.color_, mrtd.stripe_color_);
			case SECTION_CELL :    return mrtd.section_ > 0 ? QLocale().toString(mrtd.section_, 'g', 6) : QString();
			case WIDTH_CELL :
				if (mrtd.width_mm_ <= 0) {
					return QString();
				}
					//"6,2 - Phoenix Contact ST 4" : the width alone doesn't say which terminal it is
				return mrtd.catalog_entry_.isEmpty() ? QLocale().toString(mrtd.width_mm_, 'g', 6)
													 : QLocale().toString(mrtd.width_mm_, 'g', 6) + QStringLiteral(" - ") + mrtd.catalog_entry_;
			case CLAMPING_CELL :   return mrtd.clamping_points_;
			case PART_CELL :       return mrtd.part_number_;
			default :              return QVariant();
		}
	}
	else if (role == Qt::EditRole)
	{
		switch (index.column()) {
			case LABEL_CELL : return mrtd.label_;
			case CABLE_CELL : return mrtd.cable_;
			case CABLE_WIRE_CELL : return mrtd.cable_wire;
			case CABLE_TARGET_CELL : return mrtd.cable_target_;
			case COLOR_CELL : return TerminalColor::toSpec(mrtd.color_, mrtd.stripe_color_);
			case SECTION_CELL : return mrtd.section_ > 0 ? QLocale().toString(mrtd.section_, 'g', 6) : QString();
			case WIDTH_CELL : return mrtd.width_mm_ > 0 ? QLocale().toString(mrtd.width_mm_, 'g', 6) : QString();
			default: return QVariant();

		}
	}
	else if (role == CatalogEntryRole &&
			 index.column() == WIDTH_CELL)
	{
		return mrtd.catalog_entry_;
	}
	else if (role == Qt::CheckStateRole &&
			   index.column() == LED_CELL)
	{
		return mrtd.led_ ? Qt::Checked : Qt::Unchecked;
	}
	else if (role == Qt::CheckStateRole &&
			   index.column() == SHIELD_CELL)
	{
		return mrtd.shield_ ? Qt::Checked : Qt::Unchecked;
	}
	else if (role == Qt::CheckStateRole &&
			   index.column() == SEPARATOR_CELL)
	{
		return mrtd.separator_ ? Qt::Checked : Qt::Unchecked;
	}
	else if (role == Qt::CheckStateRole &&
			   index.column() == END_STOP_CELL)
	{
		return mrtd.end_stop_ ? Qt::Checked : Qt::Unchecked;
	}
	else if (role == Qt::ForegroundRole &&
			 index.column() == XREF_CELL && mrtd.spare_)
	{
		return QBrush(Qt::gray);	//"Spare" : not a reference to a folio
	}
	else if ((role == Qt::BackgroundRole || role == Qt::ForegroundRole)
			 && index.column() < COLUMN_COUNT
			 && !m_modified_cell.isEmpty())
	{
		const auto key_ = modifiedCellKey(mrtd);
		if (m_modified_cell.contains(key_) &&
			m_modified_cell.value(key_).at(index.column()))
		{
				//A modified cell is drawn on yellow: its text must be
				//dark too, else it stays white with a dark theme (#1708)
			return role == Qt::BackgroundRole ? QBrush(Qt::yellow)
											  : QBrush(Qt::black);
		}
	}
	else if (role == Qt::DecorationRole &&
			 index.column() == COLOR_CELL)
	{
		if (mrtd.color_.isValid()) {
			return TerminalColor::swatch(mrtd.color_, mrtd.stripe_color_);
		}
	}
	else if (role == Qt::DecorationRole &&
			 (index.column() == LEVEL_0_CELL ||
			 index.column() == LEVEL_1_CELL ||
			 index.column() == LEVEL_2_CELL ||
			 index.column() == LEVEL_3_CELL))
	{
		return bridgePixmapFor(index);
	}

	return QVariant();
}

bool TerminalStripModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
	auto mrtd = dataAtRow(index.row());
	bool modified_ = false;
	int modified_cell = -1;
	auto column_ = index.column();

		//A cell worked out from the cables of the project is read only:
		//the element never holds that value, so writing one in would only
		//show something the next reload takes away again
	if ((column_ == CABLE_CELL || column_ == CABLE_WIRE_CELL)
		&& (mrtd.cable_auto_ || (column_ == CABLE_WIRE_CELL && mrtd.shield_cable_name_.has_value()))) {
		return false;
	}
	if (column_ == CABLE_TARGET_CELL
		&& mrtd.cable_target_auto_) {
		return false;
	}

	if (column_ == LEVEL_CELL &&
		role == Qt::EditRole)
	{
		mrtd.level_ = value.toInt();
		modified_ = true;
		modified_cell = LEVEL_CELL;
	}
	else if (column_ == LED_CELL)
	{
			mrtd.led_ = value.toBool();
			modified_ = true;
			modified_cell = LED_CELL;
	}
	else if (column_ == TYPE_CELL &&
			 role == Qt::EditRole)
	{
		mrtd.type_ = value.value<ElementData::TerminalType>();
		modified_ = true;
		modified_cell = TYPE_CELL;
	}
	else if (column_ == FUNCTION_CELL &&
			 role == Qt::EditRole)
	{
		mrtd.function_ = value.value<ElementData::TerminalFunction>();
		modified_ = true;
		modified_cell = FUNCTION_CELL;
	}
	else if (column_ == FORM_CELL &&
			 role == Qt::EditRole)
	{
		mrtd.form_ = value.value<ElementData::TerminalForm>();
		modified_ = true;
		modified_cell = FORM_CELL;
	}
	else if (column_ == LABEL_CELL &&
			 role == Qt::EditRole &&
			 mrtd.label_ != value.toString())
	{
		mrtd.label_ = value.toString();
		modified_ = true;
		modified_cell = LABEL_CELL;
	}
	else if (column_ == CABLE_CELL && role == ShieldCableRole)
	{
		const auto id = value.toUuid();
		if (!mrtd.shield_ || !m_terminal_strip || !m_terminal_strip->project()
			|| m_terminal_strip->project()->isReadOnly() || mrtd.shield_cable_uuid_ == id)
			return false;
		const auto *cable = CableManager::cableByUuid(m_terminal_strip->project(), id);
		if (!cable)
			return false;
		mrtd.shield_cable_uuid_ = id;
		mrtd.shield_cable_name_ = cable->designation();
		modified_ = true;
		modified_cell = CABLE_CELL;
	}
	else if (column_ == CABLE_CELL &&
			 role == Qt::EditRole &&
			 (mrtd.cable_ != value.toString() || !mrtd.shield_cable_uuid_.isNull()))
	{
		mrtd.shield_cable_uuid_ = QUuid();
		mrtd.shield_cable_name_.reset();
		mrtd.cable_ = value.toString();
		modified_ = true;
		modified_cell = CABLE_CELL;
	}
	else if (column_ == CABLE_WIRE_CELL &&
			 role == Qt::EditRole &&
			 mrtd.cable_wire != value.toString())
	{
		mrtd.cable_wire = value.toString();
		modified_ = true;
		modified_cell = CABLE_WIRE_CELL;
	}
	else if (column_ == CABLE_TARGET_CELL &&
			 role == Qt::EditRole &&
			 mrtd.cable_target_ != value.toString())
	{
		mrtd.cable_target_ = value.toString();
		modified_ = true;
		modified_cell = CABLE_TARGET_CELL;
	}
	else if (column_ == SHIELD_CELL && (role == Qt::CheckStateRole || role == Qt::EditRole))
	{
		mrtd.shield_ = value.toBool();
		if (!mrtd.shield_) {
			mrtd.shield_cable_uuid_ = QUuid();
			mrtd.shield_cable_name_.reset();
		}
		modified_ = true;
		modified_cell = SHIELD_CELL;
	}
	else if (column_ == SEPARATOR_CELL)
	{
		mrtd.separator_ = value.toBool();
		modified_ = true;
		modified_cell = SEPARATOR_CELL;
	}
	else if (column_ == END_STOP_CELL)
	{
		mrtd.end_stop_ = value.toBool();
		modified_ = true;
		modified_cell = END_STOP_CELL;
	}
	else if (column_ == COLOR_CELL &&
			 role == Qt::EditRole)
	{
			//An empty text remove the color, an unknown text is ignored.
			//The text can be a name of the palette (gray, blue, green/yellow...),
			//or a color "#rrggbb" or "#rrggbb/#rrggbb"
		QColor color_, stripe_;
		if (TerminalColor::parse(value.toString(), &color_, &stripe_) &&
			(mrtd.color_ != color_ || mrtd.stripe_color_ != stripe_))
		{
			mrtd.color_ = color_;
			mrtd.stripe_color_ = stripe_;
			modified_ = true;
			modified_cell = COLOR_CELL;
		}
	}
	else if (column_ == SECTION_CELL &&
			 role == Qt::EditRole)
	{
		bool ok_ = false;
		const auto section_ = parsePositiveNumber(value.toString(), &ok_);
		if (ok_ && !qFuzzyCompare(1 + mrtd.section_, 1 + section_))
		{
			mrtd.section_ = section_;
			modified_ = true;
			modified_cell = SECTION_CELL;
		}
	}
	else if (column_ == WIDTH_CELL &&
			 (role == Qt::EditRole || role == CatalogEntryRole))
	{
		bool ok_ = false;
		qreal width_ = 0;
		QString entry_;
		if (role == CatalogEntryRole)
		{
				//Chosen in the list : the width and the terminal of the catalog
			const auto map_ = value.toMap();
			width_ = map_.value(QStringLiteral("mm")).toDouble(&ok_);
			ok_ = ok_ && width_ >= 0;
			entry_ = map_.value(QStringLiteral("entry")).toString();
		}
		else
		{
				//Typed or pasted : "6.2", or "6,2 - Phoenix Contact ST 4" as copied from this column
			const auto text_ = value.toString();
			const auto separator_ = text_.indexOf(QStringLiteral(" - "));
			width_ = parsePositiveNumber(separator_ < 0 ? text_ : text_.left(separator_), &ok_);
			if (ok_ && separator_ >= 0) {
				entry_ = text_.mid(separator_ + 3).trimmed();
			}
		}
			//Only a terminal of the catalog with this width is kept
		const auto *catalog_entry_ = TerminalCatalog::entryByLabel(entry_);
		if (!catalog_entry_ || width_ <= 0 ||
			!qFuzzyCompare(1 + catalog_entry_->mm, 1 + width_)) {
			entry_.clear();
		}

		if (ok_ && (!qFuzzyCompare(1 + mrtd.width_mm_, 1 + width_) ||
					mrtd.catalog_entry_ != entry_))
		{
			mrtd.width_mm_ = width_;
			mrtd.catalog_entry_ = entry_;
			modified_ = true;
			modified_cell = WIDTH_CELL;
		}
	}

		//Set the modification to the terminal data
	if (modified_)
	{
		replaceDataAtRow(mrtd, index.row());

		if (const auto key_ = modifiedCellKey(mrtd))
		{
			QVector<bool> vector_;
			if (m_modified_cell.contains(key_)) {
				vector_ = m_modified_cell.value(key_);
			} else {
				vector_ = UNMODIFIED_CELL_VECTOR;
			}

			vector_.replace(modified_cell, true);
			m_modified_cell.insert(key_, vector_);
		}
		emit dataChanged(index, modified_cell == CABLE_CELL ? index.siblingAtColumn(CABLE_WIRE_CELL) : index);
		if (modified_cell == SHIELD_CELL)
			emit dataChanged(index.siblingAtColumn(CABLE_CELL), index.siblingAtColumn(CABLE_WIRE_CELL));
		return true;
	}

	return false;
}

QVariant TerminalStripModel::headerData(int section, Qt::Orientation orientation, int role) const
{
	if (role == Qt::DisplayRole)
	{
		if (orientation == Qt::Horizontal)
		{
			switch (section) {
				case POS_CELL:        return tr("Position");
				case LEVEL_CELL:      return tr("Stage");
				case LEVEL_0_CELL:
				case LEVEL_1_CELL:
				case LEVEL_2_CELL:
				case LEVEL_3_CELL:    return QString::number(section - LEVEL_0_CELL + 1);
				case LABEL_CELL:      return tr("Label");
				case CONDUCTOR_CELL:  return tr("Number wire");
				case XREF_CELL:       return tr("Cross-reference");
				case CABLE_CELL:      return tr("Cable");
				case CABLE_WIRE_CELL: return tr("Color / wire number of the cable");
				case CABLE_TARGET_CELL: return tr("Target");
				case TYPE_CELL:       return tr("Type");
				case FUNCTION_CELL :  return tr("Function");
				case FORM_CELL :      return tr("Form");
				case LED_CELL:        return tr("led");
				case SHIELD_CELL:     return tr("Shield");
				case COLOR_CELL:      return tr("Color");
				case SECTION_CELL:    return tr("Section (mm²)");
				case WIDTH_CELL:      return tr("Width (mm)");
				case SEPARATOR_CELL:  return tr("Separator plate after");
				case END_STOP_CELL:   return tr("End stop after");
				case CLAMPING_CELL:   return tr("Clamping points");
				case PART_CELL:       return tr("Part number");
				default : return QVariant();
			}
		}
	}
	else if (role == Qt::ToolTipRole &&
			 orientation == Qt::Horizontal &&
			 section == CABLE_TARGET_CELL)
	{
			//Same three fields as the box drawn under the cable, one line
			//by field: only a line break separates them
		return tr("Installation, Location and Label (BMK) of the piece the cable lands on, past this strip, one line per field");
	}

	return QVariant();
}

Qt::ItemFlags TerminalStripModel::flags(const QModelIndex &index) const
{
	Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;

	auto c = index.column();
		//The cable cells are only edited by hand when no cable
		//of the project is wired to the terminal
	if ((c == CABLE_CELL || c == CABLE_WIRE_CELL)
		&& !dataAtRow(index.row()).cable_auto_
		&& (c == CABLE_CELL || !dataAtRow(index.row()).shield_cable_name_.has_value()))
		flags = flags | Qt::ItemIsEditable;
		//The target the project works out is read only: only the drawing
		//decides it. No target to show, or one typed in by hand, may be
		//written -- the same rule as the cable cells.
	if (c == CABLE_TARGET_CELL
		&& !dataAtRow(index.row()).cable_target_auto_)
		flags = flags | Qt::ItemIsEditable;
	if (c == LABEL_CELL || c == TYPE_CELL || c == FUNCTION_CELL
		|| c == FORM_CELL
		|| c == COLOR_CELL || c == SECTION_CELL || c == WIDTH_CELL)
		flags = flags | Qt::ItemIsEditable;
	if (c == LED_CELL || c == SHIELD_CELL || c == SEPARATOR_CELL || c == END_STOP_CELL) {
		flags = flags | Qt::ItemIsUserCheckable;
	}
	return flags;
}

/**
 * @brief TerminalStripModel::modifiedRealTerminalData
 * @return a vector of modified terminal.
 */
QVector<modelRealTerminalData> TerminalStripModel::modifiedmodelRealTerminalData() const
{
	QVector<modelRealTerminalData> returned_vector;

	const auto modified_real_terminal = m_modified_cell.keys();

	for (auto i = 0 ; i<m_physical_data.size() ; ++i)
	{
		auto ptd_ = m_physical_data.at(i);
		for (auto j = 0 ; j < ptd_.real_data.size() ; ++j)
		{
			auto mrtd_ = ptd_.real_data.at(j);
			if (modified_real_terminal.contains(modifiedCellKey(mrtd_)))
			{
				returned_vector.append(m_physical_data.at(i).real_data.at(j));
			}
		}
	}

	return returned_vector;
}

/**
 * @brief TerminalStripModel::terminalsForIndex
 * @param index_list
 * @return A vector of PhysicalTerminalData represented by index_list.
 * If sereval index point to the same terminal the vector have only one PhysicalTerminalData
 */
QVector<modelPhysicalTerminalData> TerminalStripModel::modelPhysicalTerminalDataForIndex(QModelIndexList index_list) const
{
	QVector<modelPhysicalTerminalData> vector_;
	if (index_list.isEmpty()) {
		return vector_;
	}

	QSet<int> set_;

		//We use a QSet to avoid insert several time the same terminal.
	for (auto index : index_list) {
		if (index.isValid()) {
			set_.insert(index.row());
		}
	}

	for (const auto i : set_)
	{
		const auto phy = physicalDataAtIndex(i);
		if (!vector_.contains(phy)) {
			vector_.append(phy);
		}
	}

	return vector_;
}

/**
 * @brief TerminalStripModel::realTerminalDataForIndex
 * @param index_list
 * @return
 */
QVector<modelRealTerminalData> TerminalStripModel::modelRealTerminalDataForIndex(QModelIndexList index_list) const
{
	QVector<modelRealTerminalData> vector_;
	if (index_list.isEmpty()) {
		return vector_;
	}

	QSet<int> set_;
		//We use a QSet to avoid insert several time the same terminal.
	for (auto index : index_list) {
		if (index.isValid()) {
			set_.insert(index.row());
		}
	}

	for (auto i : set_) {
		const auto rtd_ = realDataAtIndex(i);
		if (rtd_.level_ > -1) {
			vector_.append(rtd_);
		}
	}

	return vector_;
}

/**
 * @brief TerminalStripModel::realTerminalDataForIndex
 * @param index
 * @return modelRealTerminalData at index @a index or null modelRealTerminalData if invalid
 */
modelRealTerminalData TerminalStripModel::modelRealTerminalDataForIndex(const QModelIndex &index) const
{
	if (index.isValid()) {
		return realDataAtIndex(index.row());
	} else {
		return modelRealTerminalData();
	}
}

/**
 * @brief TerminalStripModel::buildBridgePixmap
 * Build the pixmap of bridge.
 * You should call this method when you know the
 * size to use in the bridge cell of a QTableView.
 * @param pixmap_size
 */
void TerminalStripModel::buildBridgePixmap(const QSize &pixmap_size)
{
	m_bridge_pixmap_size = pixmap_size;
	m_bridges_pixmaps.clear();
}

// Draw the actual colour of the bar, including custom colours from a folio.
TerminalStripModel::BridgePixmap TerminalStripModel::pixmapsForColor(const QColor &color_) const
{
	const auto found = m_bridges_pixmaps.constFind(color_);
	if (found != m_bridges_pixmaps.cend()) return found.value();
	if (m_bridge_pixmap_size.isEmpty()) return {};
	const auto pixmap_size = m_bridge_pixmap_size;
	QPen pen;
	pen.setColor(color_);
	pen.setWidth(1);

	QBrush brush;
	brush.setColor(color_);
	brush.setStyle(Qt::SolidPattern);

	QPixmap top_(pixmap_size);
	top_.fill(Qt::lightGray);
	QPainter top_p(&top_);
	top_p.setPen(pen);
	top_p.setBrush(brush);

	QPixmap middle_(pixmap_size);
	middle_.fill(Qt::lightGray);
	QPainter middle_p(&middle_);
	middle_p.setPen(pen);
	middle_p.setBrush(brush);

	QPixmap bottom_(pixmap_size);
	bottom_.fill(Qt::lightGray);
	QPainter bottom_p(&bottom_);
	bottom_p.setPen(pen);
	bottom_p.setBrush(brush);

	QPixmap none_(pixmap_size);
	none_.fill(Qt::lightGray);
	QPainter none_p(&none_);
	none_p.setPen(pen);
	none_p.setBrush(brush);


	auto w_ = pixmap_size.width();
	auto h_ = pixmap_size.height();

		//Draw circle
	top_p.drawEllipse(QPoint(w_/2, h_/2), w_/4, h_/4);
	middle_p.drawEllipse(QPoint(w_/2, h_/2), w_/4, h_/4);
	bottom_p.drawEllipse(QPoint(w_/2, h_/2), w_/4, h_/4);

		//Draw top line
	middle_p.drawRect((w_/2)-(w_/8), 0, w_/4, h_/2);
	bottom_p.drawRect((w_/2)-(w_/8), 0, w_/4, h_/2);
	none_p.drawRect((w_/2)-(w_/8), 0, w_/4, h_/2);

		//Draw bottom line
	top_p.drawRect((w_/2)-(w_/8), h_/2, w_/4, h_/2);
	middle_p.drawRect((w_/2)-(w_/8), h_/2, w_/4, h_/2);
	none_p.drawRect((w_/2)-(w_/8), h_/2, w_/4, h_/2);

	BridgePixmap bpxm;
	bpxm.top_ = top_;
	bpxm.middle_ = middle_;
	bpxm.bottom_ = bottom_;
	bpxm.none_ = none_;
	m_bridges_pixmaps.insert(color_, bpxm);
	return bpxm;
}

/**
 * @brief TerminalStripModel::reload
 * Reload (reset) the model
 */
void TerminalStripModel::reload()
{
	beginResetModel();
	m_physical_data.clear();
	m_modified_cell.clear();
	fillPhysicalTerminalData();
	endResetModel();
}

void TerminalStripModel::fillPhysicalTerminalData()
{
	m_row_index.clear();

		//Get all physical terminal
	if (m_terminal_strip)
	{
		for (const auto &phy_t : m_terminal_strip->physicalTerminal())
		{
			modelPhysicalTerminalData mptd;
			mptd.pos_ = phy_t->pos();
			mptd.uuid_ = phy_t->uuid();

			const auto physical_index = static_cast<int>(m_physical_data.size());
			for (const auto &real_t : phy_t->realTerminals())
			{
				if (!real_t.isNull())
				{
					mptd.real_data.append(modelRealTerminalData::data(real_t));
					m_row_index.append({physical_index,
										static_cast<int>(mptd.real_data.size()) - 1});
				}
			}

			m_physical_data.append(mptd);
		}
	}

	m_row_count = m_row_index.size();
}

modelRealTerminalData TerminalStripModel::dataAtRow(int row) const
{
	if (row < 0 || row >= m_row_count) {
		return modelRealTerminalData();
	}

	const auto &place_ = m_row_index.at(row);
	return m_physical_data.at(place_.physical_).real_data.at(place_.real_);
}

/**
 * @brief TerminalStripModel::replaceDataAtRow
 * Replace the data at row \p row by \p data
 * @param data
 * @param row
 */
void TerminalStripModel::replaceDataAtRow(modelRealTerminalData data, int row)
{
	if (row < 0 || row >= m_row_count) {
		return;
	}

	const auto &place_ = m_row_index.at(row);
	m_physical_data[place_.physical_].real_data.replace(place_.real_, data);
}

/**
 * @brief TerminalStripModel::physicalDataAtIndex
 * @param index
 * @return the physical terminal data at \p index.
 * We need to use this method because the model can have more index than physical
 * terminal, because physical terminal can be multi-level and each level
 * have is own row.
 * If \p index is out of range, return a default PhysicalTerminalData (pos_ is set to -1 by default)
 */
modelPhysicalTerminalData TerminalStripModel::physicalDataAtIndex(int index) const
{
	if (m_physical_data.isEmpty()) {
		return modelPhysicalTerminalData();
	}

		//A row always belongs to the physical terminal it is a level of,
		//m_row_index says which one (negative index: the first physical
		//terminal, as the walk this replaces used to give)
	if (index < 0) {
		return m_physical_data.first();
	}
	if (index >= m_row_count) {
		return modelPhysicalTerminalData();
	}

	return m_physical_data.at(m_row_index.at(index).physical_);
}

/**
 * @brief TerminalStripModel::realDataAtIndex
 * @param index
 * @return the realTerminalData at index \p index.
 */
modelRealTerminalData TerminalStripModel::realDataAtIndex(int index) const
{
	if (index < 0 || index >= m_row_count) {
		return modelRealTerminalData();
	}

	const auto &place_ = m_row_index.at(index);
	return m_physical_data.at(place_.physical_).real_data.at(place_.real_);
}

/**
 * @brief bridgeWalkStep
 * The three fields the neighbour walk of bridgePixmapFor() reads: level,
 * bridge and identity. The whole row data would answer as well, but filling
 * it reads the cables of the project (RealTerminal::cableTarget() and
 * friends) -- work done for every step of a walk which the view runs for
 * every bridge cell it paints and measures.
 * @param real_t : the terminal to look at, may be null (no previous one)
 * @return the data the walk needs, everything else left as it defaults
 */
static modelRealTerminalData bridgeWalkStep(const QSharedPointer<RealTerminal> &real_t)
{
	modelRealTerminalData mrtd;
	if (!real_t.isNull())
	{
		mrtd.level_ = real_t->stage();
		mrtd.bridged_ = real_t->isBridged();
		mrtd.real_terminal = real_t.toWeakRef();
	}
	return mrtd;
}

QPixmap TerminalStripModel::bridgePixmapFor(const QModelIndex &index) const
{
	if (!index.isValid() || m_terminal_strip.isNull()) {
		return QPixmap();
	}

	auto level_column = levelForColumn(columnTypeForIndex(index));
	if (level_column == -1) {
		return QPixmap();
	}

		//Without a bridge on this strip there is nothing to draw in the
		//bridge cells: the check at the end of this function ends on an
		//empty pixmap, and every step of the walk below to reach it used
		//to fill the row data of a terminal (which reads the cables of the
		//whole project). Skip the walk when there is no bridge at all.
	if (!m_terminal_strip->hasBridges()) {
		return QPixmap();
	}

	auto mrtd = modelRealTerminalDataForIndex(index);

		//Which of the four columns a bar sits in is the groove of the
		//bridge itself: two bars lying across the same terminals run side
		//by side, one per column, and the second one would vanish inside
		//the first if they shared one. The columns of the table are those
		//four grooves and nothing else -- they only ever draw bridges.
	const auto bar_in_column =
			[this](const QSharedPointer<RealTerminal> &real_t, int column)
			-> QSharedPointer<TerminalStripBridge>
	{
		if (!real_t) {
			return {};
		}
		for (const auto &bridge_ : m_terminal_strip->bridgesOf(real_t)) {
			if (bridge_ && qBound(1, bridge_->track(), 4) - 1 == column) {
				return bridge_;
			}
		}
		return {};
	};

		//A bar of this terminal sits in this column -- several bars may
		//lie across one terminal, one per column, and the one drawn here
		//is the one whose groove this column is. A terminal the bar only
		//runs across holds none of them: the bar is plugged into the
		//terminals it was drawn over and no other.
	const auto bridge_here = bar_in_column(mrtd.real_terminal.toStrongRef(), level_column);

		//The nearest bar of this column above and below: it answers
		//whether this one runs on, and what runs over a terminal it is
		//not plugged into. Rows stand in strip order, so the neighbour of
		//a row is the row next to it -- and a bar runs across as many
		//rows between its terminals as the strip has there.
	QSharedPointer<TerminalStripBridge> previous_bridge, next_bridge;
	for (int row = index.row() - 1 ; row >= 0 ; --row) {
		previous_bridge = bar_in_column(dataAtRow(row).real_terminal.toStrongRef(), level_column);
		if (previous_bridge) {
			break;
		}
	}
	for (int row = index.row() + 1 ; row < m_row_count ; ++row) {
		next_bridge = bar_in_column(dataAtRow(row).real_terminal.toStrongRef(), level_column);
		if (next_bridge) {
			break;
		}
	}

	if (bridge_here)
	{
		const bool runs_up = (previous_bridge == bridge_here);
		const bool runs_down = (next_bridge == bridge_here);
		const auto pixmap_ = pixmapsForColor(bridge_here->color());
		if (runs_up && runs_down) {
			return pixmap_.middle_;
		} else if (runs_up) {
			return pixmap_.bottom_;
		} else if (runs_down) {
			return pixmap_.top_;
		}
			//Plugged in here alone: there is no bar to draw between it
			//and anything
		return QPixmap();
	}

		//A bar running across a terminal it is not plugged into
	if (previous_bridge && previous_bridge == next_bridge) {
		return pixmapsForColor(previous_bridge->color()).none_;
	}

	return QPixmap();
}

/***********************************************************
 * A little delegate for add a combobox to edit type
 * and a spinbox to edit the level of a terminal
 **********************************************************/

namespace {
QString widthItemText(double mm, const QString &label = QString())
{
	const auto text_ = QCoreApplication::translate("TerminalStripModelDelegate", "%1 mm").arg(QLocale().toString(mm, 'g', 6));
	return label.isEmpty() ? text_ : text_ + QStringLiteral(" - ") + label;
}
}

TerminalStripModelDelegate::TerminalStripModelDelegate(QObject *parent) :
	QStyledItemDelegate(parent)
{}

/**
 * @brief TerminalStripModelDelegate::setManufacturer
 * @param manufacturer : manufacturer of the terminals proposed
 * in the Width column, an empty string proposes all the manufacturers.
 */
void TerminalStripModelDelegate::setManufacturer(const QString &manufacturer) {
	m_manufacturer = manufacturer;
}

QVector<::Cable *> TerminalStripModel::projectCables() const
{
	return m_terminal_strip && m_terminal_strip->project()
		? m_terminal_strip->project()->cables() : QVector<::Cable *>();
}

QWidget *TerminalStripModelDelegate::createEditor(QWidget *parent, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
	if (index.column() == CABLE_CELL && index.flags().testFlag(Qt::ItemIsEditable)
		&& index.siblingAtColumn(SHIELD_CELL).data(Qt::CheckStateRole) == Qt::Checked) {
		const auto *model = qobject_cast<const TerminalStripModel *>(index.model());
		if (!model)
			return QStyledItemDelegate::createEditor(parent, option, index);
		const auto cables = model->projectCables();
		const auto link = index.data(TerminalStripModel::ShieldCableRole).toUuid();
		if (!cables.isEmpty() || !link.isNull()) {
			auto *combo = new QComboBox(parent);
			combo->setEditable(true);
			combo->setInsertPolicy(QComboBox::NoInsert);
			combo->setCompleter(nullptr);
			// The first entry keeps free text, even if a cable has the same name.
			combo->addItem(QString());
			QHash<QString, int> names;
			if (link.isNull())
				++names[index.data(Qt::EditRole).toString()];
			for (const auto *cable : cables)
				++names[cable->designation()];
			for (const auto *cable : cables) {
				auto name = cable->designation();
				if (name.isEmpty() || names.value(name) > 1)
					name += QStringLiteral(" [%1]").arg(cable->uuid().toString(QUuid::WithoutBraces));
				combo->addItem(name, cable->uuid());
			}
			return combo;
		}
	}
	if (index.column() == TYPE_CELL) {
		auto qcb = new QComboBox(parent);
		qcb->setObjectName(QStringLiteral("terminal_type"));
		qcb->addItem(ElementData::translatedTerminalType(ElementData::TTGeneric),   ElementData::TTGeneric);
		qcb->addItem(ElementData::translatedTerminalType(ElementData::TTFuse),      ElementData::TTFuse);
		qcb->addItem(ElementData::translatedTerminalType(ElementData::TTSectional), ElementData::TTSectional);
		qcb->addItem(ElementData::translatedTerminalType(ElementData::TTDiode),     ElementData::TTDiode);
		qcb->addItem(ElementData::translatedTerminalType(ElementData::TTGround),    ElementData::TTGround);
		qcb->addItem(ElementData::translatedTerminalType(ElementData::TTAntiParallelDiodes), ElementData::TTAntiParallelDiodes);
		qcb->addItem(ElementData::translatedTerminalType(ElementData::TTResistor),     ElementData::TTResistor);
		qcb->addItem(ElementData::translatedTerminalType(ElementData::TTVaristor),     ElementData::TTVaristor);
		qcb->addItem(ElementData::translatedTerminalType(ElementData::TTTestSocket),   ElementData::TTTestSocket);
		qcb->addItem(ElementData::translatedTerminalType(ElementData::TTDiodeReversed), ElementData::TTDiodeReversed);

		return qcb;
	}
	if (index.column() == FUNCTION_CELL) {
		auto qcb = new QComboBox(parent);
		qcb->setObjectName(QStringLiteral("terminal_function"));
		qcb->addItem(ElementData::translatedTerminalFunction(ElementData::TFGeneric), ElementData::TFGeneric);
		qcb->addItem(ElementData::translatedTerminalFunction(ElementData::TFPhase),   ElementData::TFPhase);
		qcb->addItem(ElementData::translatedTerminalFunction(ElementData::TFNeutral), ElementData::TFNeutral);

		return qcb;
	}
	if (index.column() == SECTION_CELL) {
		auto qcb = new QComboBox(parent);
		qcb->setObjectName(QStringLiteral("terminal_section"));
		qcb->addItem(tr("None (default)"), 0.0);
			//Usual sections, in mm2
		for (const auto section_ : TerminalCatalog::sections()) {
			qcb->addItem(TerminalCatalog::sectionText(section_, tr("%1 mm²").arg(QLocale().toString(section_, 'g', 6))), section_);
		}

		return qcb;
	}
	if (index.column() == WIDTH_CELL) {
		auto qcb = new QComboBox(parent);
		qcb->setObjectName(QStringLiteral("terminal_width"));
		qcb->addItem(tr("None (default)"), 0.0);

			// Show the terminals of the selected manufacturer (all if none),
			// compatible with the section selected in this row.
		const auto manufacturer_ok = [this](const TerminalCatalog::WidthEntry &entry) {
			return m_manufacturer.isEmpty() || m_manufacturer == QString::fromUtf8(entry.manufacturer);
		};
		const auto section_index = index.sibling(index.row(), SECTION_CELL);
		bool section_ok = false;
		const auto section = parsePositiveNumber(section_index.data(Qt::EditRole).toString(), &section_ok);
		bool has_compatible_entry = false;
		if (section_ok && section > 0.0) {
			for (const auto &entry : TerminalCatalog::widthEntries()) {
				if (manufacturer_ok(entry) && qFuzzyCompare(1 + entry.section, 1 + section)) {
					has_compatible_entry = true;
					break;
				}
			}
		}
			// If the section has no catalog match (or is unspecified), keep all widths available.
		for (const auto &entry : TerminalCatalog::widthEntries()) {
			if (manufacturer_ok(entry) &&
				(!has_compatible_entry || qFuzzyCompare(1 + entry.section, 1 + section))) {
				qcb->addItem(widthItemText(entry.mm, QString::fromUtf8(entry.label)), entry.mm);
				qcb->setItemData(qcb->count() - 1, QString::fromUtf8(entry.label), TerminalStripModel::CatalogEntryRole);
			}
		}

		return qcb;
	}
	if (index.column() == COLOR_CELL) {
		auto qcb = new QComboBox(parent);
		qcb->setObjectName(QStringLiteral("terminal_color"));
		qcb->addItem(tr("None (default)"), QString());
		for (const auto &entry : TerminalColor::palette())
		{
			const auto spec_ = TerminalColor::specOf(entry);
			QColor main_, stripe_;
			TerminalColor::parse(spec_, &main_, &stripe_);
			qcb->addItem(QIcon(TerminalColor::swatch(main_, stripe_)),
						 TerminalColor::translatedName(entry),
						 spec_);
		}

		return qcb;
	}
	if (index.column() == CABLE_TARGET_CELL) {
			//The Target cell holds one line by field, so it takes a multi
			//line editor : Return writes a new line (the cell gives its
			//text back when the focus goes somewhere else), Ctrl+Return
			//hands it over at once, Escape throws the text away
		auto te = new QPlainTextEdit(parent);
		te->setObjectName(QStringLiteral("terminal_cable_target"));
		te->setFrameStyle(QFrame::NoFrame);
		te->setTabChangesFocus(true);
		te->setToolTip(tr("One line per field: Installation, Location, Label (BMK).\n"
						  "Ctrl+Return gives the cell back, Escape throws the text away."));
		te->installEventFilter(const_cast<TerminalStripModelDelegate *>(this));

		return te;
	}

	return QStyledItemDelegate::createEditor(parent, option, index);
}

/**
 * @brief TerminalStripModelDelegate::eventFilter
 * The filter taken on by the Target cell editor: only the key which is
 * handled here is the one giving the text back to the table. The filter
 * of the base class is left aside for that cell on purpose, it is written
 * for one line editors and would take Return away from the text.
 * @param object the editor of the cell
 * @param event the event sent to it
 * @return true when the event is taken by this delegate
 */
bool TerminalStripModelDelegate::eventFilter(QObject *object, QEvent *event)
{
	if (object && object->objectName() == QLatin1String("terminal_cable_target"))
	{
		if (event && event->type() == QEvent::KeyPress)
		{
			const auto key_event = static_cast<QKeyEvent *>(event);
			if ((key_event->key() == Qt::Key_Return ||
				 key_event->key() == Qt::Key_Enter) &&
				key_event->modifiers().testFlag(Qt::ControlModifier))
			{
				auto editor_ = qobject_cast<QWidget *>(object);
				emit commitData(editor_);
				emit closeEditor(editor_, QAbstractItemDelegate::NoHint);

				return true;
			}
		}
		return false;
	}

	return QStyledItemDelegate::eventFilter(object, event);
}

void TerminalStripModelDelegate::setEditorData(QWidget *editor, const QModelIndex &index) const
{
	if (index.column() == CABLE_CELL) {
		if (auto *combo = qobject_cast<QComboBox *>(editor)) {
			const auto linked = combo->findData(index.data(TerminalStripModel::ShieldCableRole));
			combo->setItemText(0, linked < 1 ? index.data(Qt::EditRole).toString() : QString());
			combo->setCurrentIndex(qMax(0, linked));
			return;
		}
	}
	if (index.isValid() &&
		editor->objectName() == QLatin1String("terminal_color"))
	{
		if (auto qcb = dynamic_cast<QComboBox *>(editor))
		{
			const auto spec_ = index.data(Qt::EditRole).toString();
			auto pos_ = qcb->findData(spec_);
			if (pos_ < 0)
			{
					//The color is not in the palette (typed or pasted), keep it in the list
				QColor main_, stripe_;
				TerminalColor::parse(spec_, &main_, &stripe_);
				qcb->addItem(QIcon(TerminalColor::swatch(main_, stripe_)), spec_, spec_);
				pos_ = qcb->count() - 1;
			}
			qcb->setCurrentIndex(pos_);
		}
		return;
	}

	if (index.isValid() &&
		editor->objectName() == QLatin1String("terminal_section"))
	{
		if (auto qcb = dynamic_cast<QComboBox *>(editor))
		{
			bool ok_ = false;
			const auto section_ = parsePositiveNumber(index.data(Qt::EditRole).toString(), &ok_);
			auto pos_ = -1;
			for (auto i = 0 ; i < qcb->count() ; ++i)
			{
				if (qFuzzyCompare(1 + qcb->itemData(i).toDouble(), 1 + section_)) {
					pos_ = i;
					break;
				}
			}
			if (pos_ < 0)
			{
					//The section is not in the list (typed or pasted), keep it in the list
				qcb->addItem(TerminalCatalog::sectionText(section_, tr("%1 mm²").arg(QLocale().toString(section_, 'g', 6))), section_);
				pos_ = qcb->count() - 1;
			}
			qcb->setCurrentIndex(pos_);
		}
		return;
	}

	if (index.isValid() &&
		editor->objectName() == QLatin1String("terminal_width"))
	{
		if (auto qcb = dynamic_cast<QComboBox *>(editor))
		{
			bool ok_ = false;
			const auto width_ = parsePositiveNumber(index.data(Qt::EditRole).toString(), &ok_);
			const auto entry_ = index.data(TerminalStripModel::CatalogEntryRole).toString();
				//The terminal chosen in the catalog. A width typed or set before
				//the catalog entry was stored is not tied to a terminal of the
				//catalog : it must not take the first one with the same width.
			auto pos_ = entry_.isEmpty() ? -1 : qcb->findData(entry_, TerminalStripModel::CatalogEntryRole);
			for (auto i = 0 ; pos_ < 0 && entry_.isEmpty() && i < qcb->count() ; ++i)
			{
				if (qcb->itemData(i, TerminalStripModel::CatalogEntryRole).toString().isEmpty() &&
					qFuzzyCompare(1 + qcb->itemData(i).toDouble(), 1 + width_)) {
					pos_ = i;
				}
			}
			if (pos_ < 0)
			{
					//The width or the terminal is not in the list
					//(typed, pasted, or another manufacturer), keep it in the list
				qcb->addItem(widthItemText(width_, entry_), width_);
				if (!entry_.isEmpty()) {
					qcb->setItemData(qcb->count() - 1, entry_, TerminalStripModel::CatalogEntryRole);
				}
				pos_ = qcb->count() - 1;
			}
			qcb->setCurrentIndex(pos_);
		}
		return;
	}

	if (index.isValid() &&
		editor->objectName() == QLatin1String("terminal_cable_target"))
	{
		if (auto te = dynamic_cast<QPlainTextEdit *>(editor)) {
				//The cell shows one line by field: the editor gets them
				//back exactly as they are, nothing joined, nothing split
			te->setPlainText(index.data(Qt::EditRole).toString());
		}
		return;
	}

	QStyledItemDelegate::setEditorData(editor, index);
}

void TerminalStripModelDelegate::setModelData(QWidget *editor, QAbstractItemModel *model, const QModelIndex &index) const
{
	if (index.column() == CABLE_CELL) {
		if (auto *combo = qobject_cast<QComboBox *>(editor)) {
			const auto row = combo->currentIndex();
			const auto text = combo->currentText();
			if (row > 0 && text == combo->itemText(row) && !combo->lineEdit()->isModified())
				model->setData(index, combo->currentData(), TerminalStripModel::ShieldCableRole);
			else if (combo->lineEdit()->isModified() || text != index.data(Qt::EditRole).toString())
				model->setData(index, text, Qt::EditRole);
			return;
		}
	}
	if (index.isValid())
	{
		if (editor->objectName() == QLatin1String("terminal_type"))
		{
			if (auto qcb = dynamic_cast<QComboBox *>(editor)) {
				model->setData(index, qcb->currentData(), Qt::EditRole);
			}
		}
		else if (editor->objectName() == QLatin1String("terminal_function"))
		{
			if (auto qcb = dynamic_cast<QComboBox *>(editor)) {
				model->setData(index, qcb->currentData(), Qt::EditRole);
			}
		}
		else if (editor->objectName() == QLatin1String("terminal_section"))
		{
			if (auto qcb = dynamic_cast<QComboBox *>(editor)) {
				model->setData(index, qcb->currentData().toDouble(), Qt::EditRole);
			}
		}
		else if (editor->objectName() == QLatin1String("terminal_width"))
		{
			if (auto qcb = dynamic_cast<QComboBox *>(editor)) {
				QVariantMap map_;
				map_.insert(QStringLiteral("mm"), qcb->currentData().toDouble());
				map_.insert(QStringLiteral("entry"), qcb->currentData(TerminalStripModel::CatalogEntryRole).toString());
				model->setData(index, map_, TerminalStripModel::CatalogEntryRole);
			}
		}
		else if (editor->objectName() == QLatin1String("terminal_color"))
		{
			if (auto qcb = dynamic_cast<QComboBox *>(editor)) {
				model->setData(index, qcb->currentData(), Qt::EditRole);
			}
		}
		else if (editor->objectName() == QLatin1String("terminal_cable_target"))
		{
			if (auto te = dynamic_cast<QPlainTextEdit *>(editor)) {
					//The lines are handed over as they were written, so a
					//" / " inside a field is part of it and never a separator
				model->setData(index, te->toPlainText(), Qt::EditRole);
			}
		}
		else {
			QStyledItemDelegate::setModelData(editor, model, index);
		}
	}
}

/**
 * @brief TerminalStripModelDelegate::paint
 * By default on a QTableView, Qt draw pixmap in cell with a little margin at left.
 * Override the function to draw the pixmap of bridge without the margin at left.
 * @param painter
 * @param option
 * @param index
 */
void TerminalStripModelDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
	auto column = index.column();
	if (column == LEVEL_0_CELL ||
		column == LEVEL_1_CELL ||
		column == LEVEL_2_CELL ||
		column == LEVEL_3_CELL)
	{
		auto variant = index.data(Qt::DecorationRole);
		if (variant.isNull()) {
			QStyledItemDelegate::paint(painter, option, index);
		}
		else
		{
			if (option.state & QStyle::State_Selected)
			{
				QStyleOptionViewItem opt_ = option;
				initStyleOption(&opt_, index);
				QStyle *style = QApplication::style();
				auto px = style->generatedIconPixmap(QIcon::Selected, variant.value<QPixmap>(), &opt_);
				style->drawItemPixmap(painter, option.rect, Qt::AlignLeft, px);
			}
			else {
				painter->drawPixmap(option.rect, variant.value<QPixmap>());
			}
		}
	}
	else {
		QStyledItemDelegate::paint(painter, option, index);
	}
}
