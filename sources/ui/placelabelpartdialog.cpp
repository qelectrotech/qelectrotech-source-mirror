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
#include "placelabelpartdialog.h"

#include "../devicetype/devicetype.h"
#include "../devicetype/devicetypeassign.h"
#include "../devicetype/devicetypecheck.h"
#include "../devicetype/devicetypeplacement.h"
#include "../connectionsymbols.h"
#include "../devicebyid.h"
#include "../diagram.h"
#include "../diagramevent/macrolabels.h"
#include "../duplicatelabels.h"
#include "../TerminalStrip/realterminal.h"
#include "../TerminalStrip/terminalstripautoimport.h"
#include "../materiallist/findpartdialog.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/structureboxitem.h"
#include "../qetgraphicsitem/terminal.h"
#include "../qetgraphicsitem/terminalelement.h"
#include "../qetinformation.h"
#include "../qetproject.h"
#include "../reservedsigns.h"
#include "../undocommand/changeelementinformationcommand.h"
#include "../utils/qetsettings.h"
#include "devicetypechooser.h"

#include "../materiallist/partsearch.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QFileInfo>
#include <QCompleter>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QScrollBar>
#include <QStandardItemModel>
#include <QUndoCommand>
#include <QVBoxLayout>

#include <algorithm>

namespace
{
		/// How many parts the popup of the Part field lists
	const int SuggestionCount = 15;
		/// The role of a suggestion holding its part number
	const int PartNumberRole = Qt::UserRole + 1;
		/// The role of a suggestion holding its line of the parts lists
	const int RecordRole = Qt::UserRole + 2;

		/// The strip of the last terminal placed in @p project, and the
		/// numbers placed in each strip of each place, the last one at the
		/// end: kept on the project itself, so they go with it
	const char *LastStrip = "placeLabelPartLastStrip";
	const char *LastNumbers = "placeLabelPartLastNumbers";
		/// The symbol of the last device with a type asked about here, kept
		/// the same way
	const char *LastDevice = "placeLabelPartLastDevice";
		/// The auxiliary articles of an element
	const int AuxiliaryCount = 4;

	QString stripKey(const QString &strip, const QString &place)
	{
		return place + QLatin1Char('\x1f') + strip.toCaseFolded();
	}

	QString lastStrip(QETProject *project)
	{
		return project ? project->property(LastStrip).toString() : QString();
	}

		/// The last number placed that is still among @p held, 0 for none:
		/// one undone or deleted since is not gone on from
	int lastNumber(QETProject *project, const QString &strip,
				   const QString &place, const QSet<QString> &held)
	{
		if (!project) return 0;
		const QStringList placed = project->property(LastNumbers).toMap()
								   .value(stripKey(strip, place)).toStringList();
		for (auto it = placed.crbegin() ; it != placed.crend() ; ++it)
			if (held.contains(*it)) return it->toInt();
		return 0;
	}

	void setLastTerminal(QETProject *project, const QString &strip,
						 const QString &number, const QString &place)
	{
		if (!project) return;
		QVariantMap numbers = project->property(LastNumbers).toMap();
		const QString key = stripKey(strip, place);
		QStringList placed = numbers.value(key).toStringList();
		placed.removeAll(number);
		placed << number;
		numbers.insert(key, placed);
		project->setProperty(LastNumbers, numbers);
		project->setProperty(LastStrip, strip);
	}

	QETProject *projectOf(Element *element)
	{
		return element && element->diagram() ? element->diagram()->project() : nullptr;
	}

	QString withoutSign(QString text)
	{
		text = text.trimmed();
		if (text.startsWith(QLatin1Char('-'))) text.remove(0, 1);
		return text.trimmed();
	}

		/// X1:3 is the strip X1 and the number 3; false when it is not a terminal's label
	bool splitTerminal(const QString &label, QString *strip, QString *number)
	{
		const QString text = withoutSign(label);
		const int colon = text.lastIndexOf(QLatin1Char(':'));
		if (colon <= 0) return false;
		if (strip) *strip = text.left(colon).trimmed();
		if (number) *number = text.mid(colon + 1).trimmed();
		return true;
	}

		/// The numbers the terminals of the project hold in the strip @p strip
		/// at the place of @p symbol: X1 of =A and X1 of =B are two strips,
		/// as for the duplicate check
	QSet<QString> numbersOf(Element *symbol, const QString &strip)
	{
		QSet<QString> numbers;
		QETProject *project = projectOf(symbol);
		if (!project) return numbers;
		const QString place = DuplicateLabels::place(symbol);
		for (Diagram *diagram : project->diagrams()) {
			for (Element *element : diagram->elements()) {
				if (element == symbol || !(element->linkType() & Element::Terminale)) continue;
				QString other, number;
				if (splitTerminal(element->elementInformations()
								  .value(QETInformation::ELMT_LABEL).toString(), &other, &number)
					&& other.compare(strip, Qt::CaseInsensitive) == 0
					&& DuplicateLabels::place(element) == place)
					numbers << number;
			}
		}
		return numbers;
	}

		/// Can a drawing with these terminal names take these pins?
	bool pinsFit(const QStringList &names, const QStringList &pins)
	{
		if (pins.isEmpty()) return false;
		if (names.size() == pins.size()) return true;
		QStringList distinct = names;
		distinct.removeDuplicates();
		return distinct.size() == pins.size();
	}

	QStringList namesOf(Element *symbol)
	{
		QStringList names;
		for (Terminal *terminal : symbol->terminals())
			names << terminal->baseName().trimmed();
		return names;
	}

		/// Of several devices with one label, which one is meant: the one at
		/// the place of @p symbol, else the one placed last
	int nearness(Element *symbol, Element *element)
	{
		if (DuplicateLabels::place(symbol) == DuplicateLabels::place(element)) return 2;
		return projectOf(symbol)->property(LastDevice).toUuid() == element->uuid() ? 1 : 0;
	}

		/// The device type of another symbol of the project labelled @p label
	QString typeOfDevice(Element *symbol, const QString &label, Element **other)
	{
		QETProject *project = projectOf(symbol);
		const QString wanted = withoutSign(label);
		if (!project || wanted.isEmpty()) return QString();
		QString found;
		int nearest = -1;
		for (Diagram *diagram : project->diagrams()) {
			for (Element *element : diagram->elements()) {
				if (element == symbol) continue;
				const DiagramContext info = element->elementInformations();
				if (withoutSign(info.value(QETInformation::ELMT_LABEL).toString()).compare(wanted, Qt::CaseInsensitive) != 0)
					continue;
				const QString type = DeviceTypeCheck::typeNameOf(info);
				if (type.isEmpty()) continue;
				const int near = nearness(symbol, element);
				if (near <= nearest) continue;
				nearest = near;
				found = type;
				if (other) *other = element;
			}
		}
		return found;
	}

		/// The symbol of the project, another than @p symbol, whose label is
		/// @p label: the head of the device it names, a symbol with a
		/// device type before one without
	Element *deviceHead(Element *symbol, const QString &label)
	{
		QETProject *project = projectOf(symbol);
		const QString wanted = withoutSign(label);
		if (!project || wanted.isEmpty() || (symbol->linkType() & Element::Terminale)) return nullptr;
		Element *best = nullptr;
		int best_score = 0;
		for (Diagram *diagram : project->diagrams()) {
			for (Element *element : diagram->elements()) {
				if (element == symbol || (element->linkType() & (Element::AllReport | Element::Terminale))) continue;
					//A contact waiting for the device is not the device
				if (DeviceById::holdsKeptId(element)) continue;
				const DiagramContext info = element->elementInformations();
				if (withoutSign(info.value(QETInformation::ELMT_LABEL).toString()).compare(wanted, Qt::CaseInsensitive) != 0)
					continue;
				const int score = 1 + 4 * nearness(symbol, element) + (element->linkType() & Element::Master ? 1 : 0)
						+ (DeviceTypeCheck::typeNameOf(info).isEmpty() ? 0 : 2);
				if (score > best_score) {
					best = element;
					best_score = score;
				}
			}
		}
		return best;
	}

		/// The labels deviceHead() finds a device for, without their sign
		/// and in lower case
	QSet<QString> labelsOfDevices(Element *symbol)
	{
		QSet<QString> labels;
		for (Diagram *diagram : projectOf(symbol)->diagrams()) {
			for (Element *element : diagram->elements()) {
				if (element == symbol || (element->linkType() & (Element::AllReport | Element::Terminale))
					|| DeviceById::holdsKeptId(element)) continue;
				labels << withoutSign(element->elementInformations()
						.value(QETInformation::ELMT_LABEL).toString()).toCaseFolded();
			}
		}
		return labels;
	}

		/// @p prefix with the first number from @p from on which is free where
		/// @p symbol is; free in the whole project when a label of another
		/// device is asked about. A sign of @p prefix stays
	QString freeLabel(Element *symbol, const QString &prefix, qlonglong from = 1, int digits = 1)
	{
		Diagram *folio = symbol->diagram();
		const QString place = MacroLabels::placeOf(folio);
		const QSet<QString> taken = MacroLabels::taken(folio);
		const QSet<QString> devices = QetSettings::askLabelInUse()
				? labelsOfDevices(symbol) : QSet<QString>();
		for (qlonglong n = from ; ; ++n) {
			const QString label = prefix + QString::number(n).rightJustified(digits, QLatin1Char('0'));
			const QString bare_label = withoutSign(label);
			if (!taken.contains(place + QLatin1Char('-') + bare_label)
				&& !devices.contains(bare_label.toCaseFolded())) return label;
		}
	}

		/// @p label without the number it ends in
	QString withoutNumber(QString label)
	{
		while (!label.isEmpty() && label.back().isDigit()) label.chop(1);
		return label;
	}

		/// A label a symbol has by itself (autonumbering): "_" is none
	QString ownLabel(Element *symbol)
	{
		const QString label = symbol->elementInformations().value(QETInformation::ELMT_LABEL).toString().trimmed();
		return label == QLatin1String("_") ? QString() : label;
	}
		/// The label of the device placed last, when @p symbol draws a part
		/// it still lacks: the lamp of a lit button. Not for a second symbol
		/// of a drawing the device has already, which more often begins
		/// another device
	QString deviceToComplete(Element *symbol)
	{
		QETProject *project = projectOf(symbol);
		const QUuid last = project ? project->property(LastDevice).toUuid() : QUuid();
		if (last.isNull()) return QString();
		Element *other = nullptr;
		for (Diagram *diagram : project->diagrams())
			for (Element *element : diagram->elements())
				if (element != symbol && element->uuid() == last) other = element;
		const QString label = other ? ownLabel(other) : QString();
		if (label.isEmpty()) return QString();
			//Another device of that label, here, is the one it would join
		Element *joined = deviceHead(symbol, label);
		if (joined && DuplicateLabels::place(joined) != DuplicateLabels::place(other)) return QString();
		const QString file = QFileInfo(symbol->location().originalPath()).fileName();
		const DeviceTypeCheck::Device device = DeviceTypeCheck::checkDevice(other);
		if (file.isEmpty() || !device.known()) return QString();
		const auto draws = [&file](const DeviceType::Part &part) {
			return std::any_of(part.symbols.cbegin(), part.symbols.cend(), [&file](const DeviceType::Symbol &way) {
				return QFileInfo(way.location).fileName() == file;
			});
		};
		for (int drawn : device.drawn)
			if (drawn >= 0 && draws(device.type.parts.at(drawn))) return QString();
		for (int missing : device.missing)
			if (device.type.parts.at(missing).role != QLatin1String("slave")
				&& draws(device.type.parts.at(missing))) return label;
		return QString();
	}

	QString bare(QString text)
	{
		text = text.trimmed();
		if (text.startsWith(QLatin1Char('=')) || text.startsWith(QLatin1Char('+'))) text.remove(0, 1);
		return text.trimmed();
	}

}

/**
	@brief PlaceLabelPartDialog::PlaceLabelPartDialog
	@param symbol : the symbol just placed
	@param parent : parent widget
*/
PlaceLabelPartDialog::PlaceLabelPartDialog(Element *symbol, QWidget *parent) :
	QDialog(parent),
	m_symbol(symbol)
{
	setWindowTitle(tr("Label and part"));
	auto *layout = new QVBoxLayout(this);
	auto *form = new QFormLayout();
	layout->addLayout(form);

	m_label = new QLineEdit(this);
	m_label->setObjectName(QStringLiteral("placeLabel"));
	m_label->setText(proposedLabel(symbol));
	form->addRow(tr("Label"), m_label);

	QString path = MaterialList::configuredPath();
	if (path.isEmpty()) path = MaterialList::defaultPath();
	MaterialList::loadAll(path, &m_data);
	m_used = usedParts(symbol);
	m_part = new QLineEdit(this);
	m_part->setObjectName(QStringLiteral("placePart"));
		//The popup is ours: it lists the parts the words typed find, not
		//the parts beginning with the text
	m_suggestions = new QStandardItemModel(this);
	m_completer = new QCompleter(m_suggestions, this);
	m_completer->setWidget(m_part);
	m_completer->setCompletionMode(QCompleter::PopupCompletion);
	m_completer->setCaseSensitivity(Qt::CaseInsensitive);
	m_completer->setMaxVisibleItems(SuggestionCount);
	auto *choose = new QPushButton(tr("Choose..."), this);
	choose->setObjectName(QStringLiteral("placePartChoose"));
	choose->setAutoDefault(false);
	auto *part_row = new QHBoxLayout();
	part_row->addWidget(m_part, 1);
	part_row->addWidget(choose);
	form->addRow(tr("Part number"), part_row);
	m_suitable = FindPartDialog::suitingRows(m_data, m_symbol);
	m_suits = new QCheckBox(tr("Suits this symbol"), this);
	m_suits->setObjectName(QStringLiteral("placePartSuits"));
	m_suits->setEnabled(!m_suitable.isEmpty());
	m_suits->setChecked(!m_suitable.isEmpty());
	m_suits->setToolTip(m_suitable.isEmpty()
		? tr("No device type lists this symbol: every part is offered")
		: tr("Offers the parts whose device type draws this symbol. Unchecked, every part is offered."));
	form->addRow(QString(), m_suits);
	connect(m_suits, &QCheckBox::toggled, this, [this]() {
		if (m_part->hasFocus()) suggest(m_part->text());
	});

	m_info = new QLabel(this);
	m_info->setObjectName(QStringLiteral("placePartInfo"));
	m_info->setWordWrap(true);
	layout->addWidget(m_info);

	m_more_list = new QListWidget(this);
	m_more_list->setObjectName(QStringLiteral("placeMoreParts"));
	m_more_list->setMaximumHeight(5 * fontMetrics().lineSpacing());
	layout->addWidget(m_more_list);
	m_more_add = new QPushButton(tr("Add another part..."), this);
	m_more_add->setObjectName(QStringLiteral("placePartAdd"));
	m_more_add->setAutoDefault(false);
	m_more_add->setToolTip(tr("For a device made of several parts, such as the head, the body "
							  "and the contact blocks of a button"));
	m_more_remove = new QPushButton(tr("Remove"), this);
	m_more_remove->setObjectName(QStringLiteral("placePartRemove"));
	m_more_remove->setAutoDefault(false);
	auto *more_row = new QHBoxLayout();
	more_row->addWidget(m_more_add);
	more_row->addWidget(m_more_remove);
	more_row->addStretch();
	layout->addLayout(more_row);
	connect(m_more_add, &QPushButton::clicked, this, &PlaceLabelPartDialog::chooseMore);
	connect(m_more_remove, &QPushButton::clicked, this, [this]() {
		const int row = m_more_list->currentRow();
		if (row < 0) return;
		m_more.removeAt(row);
		showMore();
	});
	showMore();

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	layout->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::accepted, this, &PlaceLabelPartDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &PlaceLabelPartDialog::reject);
	connect(choose, &QPushButton::clicked, this, &PlaceLabelPartDialog::choosePart);
	connect(m_part, &QLineEdit::textEdited, this, &PlaceLabelPartDialog::partEdited);
	connect(m_part, &QLineEdit::textEdited, this, &PlaceLabelPartDialog::suggest);
	connect(m_label, &QLineEdit::textChanged, this, &PlaceLabelPartDialog::showPart);
	connect(m_completer, QOverload<const QModelIndex &>::of(&QCompleter::activated),
			this, &PlaceLabelPartDialog::suggestionChosen);
	m_label->selectAll();
	showPart();
}

QString PlaceLabelPartDialog::label() const {return m_label->text().trimmed();}
QString PlaceLabelPartDialog::part() const {return m_part->text().trimmed();}
MaterialRecord PlaceLabelPartDialog::record() const {return m_record;}
void PlaceLabelPartDialog::setLabel(const QString &label) {m_label->setText(label);}

/**
	Types @p part in the field, as when it is typed
*/
void PlaceLabelPartDialog::setPart(const QString &part)
{
	m_part->setText(part);
	partEdited(part);
}

/**
	The part is @p record itself, not the first one with its number
*/
void PlaceLabelPartDialog::setRecord(const MaterialRecord &record)
{
	m_part->setText(partNumberOf(record));
	m_record = record;
	showPart();
}

/**
	@return the number of @p record: its reference, the machine's else
*/
QString PlaceLabelPartDialog::partNumberOf(const MaterialRecord &record)
{
	for (const QString &column : {QStringLiteral("manufacturer_reference"),
								  QStringLiteral("machine_manufacturer_reference"),
								  QStringLiteral("designation")}) {
		const QString value = record.value(column).trimmed();
		if (!value.isEmpty()) return value;
	}
	return QString();
}

/**
	Lists in the popup of the Part field the parts the words typed find,
	best first, as "NUMBER - description - manufacturer". Nothing is
	listed when the text is a part number as it is: Return then accepts
	the dialog at once.
*/
void PlaceLabelPartDialog::suggest(const QString &text)
{
	m_suggestions->clear();
	const QString wanted = text.trimmed();
	if (wanted.isEmpty() || !m_record.values.isEmpty()) {
		m_completer->popup()->hide();
		return;
	}
	const bool suits = m_suits->isChecked();
	const QList<int> found = PartSearch::rank(m_data.records, wanted,
											  suits ? -1 : SuggestionCount, m_used);
	for (int index : found) {
		if (suits && !m_suitable.contains(index)) continue;
		if (m_suggestions->rowCount() == SuggestionCount) break;
		const MaterialRecord &record = m_data.records.at(index);
		const QString number = PartSearch::partNumber(record);
		QStringList columns{number};
		const QString description = record.value(QStringLiteral("description")).trimmed();
		const QString manufacturer = record.value(QStringLiteral("manufacturer")).trimmed();
		if (!description.isEmpty()) columns << description;
		if (!manufacturer.isEmpty()) columns << manufacturer;
		if (m_used.contains(number, Qt::CaseInsensitive))
			columns[0] = QString(QChar(0x2605)) + QLatin1Char(' ') + number;
		auto *item = new QStandardItem(columns.join(QStringLiteral(" \u2014 ")));
		item->setData(number, PartNumberRole);
		item->setData(index, RecordRole);
		m_suggestions->appendRow(item);
	}
	if (m_suggestions->rowCount() == 0) {
		m_completer->popup()->hide();
		return;
	}
	m_completer->setCompletionPrefix(QString());
		//As wide as its lines, so the descriptions can be read
	QAbstractItemView *popup = m_completer->popup();
	const int wanted_width = popup->sizeHintForColumn(0)
			+ popup->verticalScrollBar()->sizeHint().width()
			+ 2 * popup->frameWidth() + 8;
	QRect rect = m_part->rect();
	rect.setWidth(qBound(m_part->width(), wanted_width, 720));
	m_completer->complete(rect);
}

/**
	A part of the popup is chosen: its number is the field's text, and the
	part that very line, not the first one with its number
*/
void PlaceLabelPartDialog::suggestionChosen(const QModelIndex &index)
{
	const QString number = index.data(PartNumberRole).toString();
	if (number.isEmpty()) return;
	m_part->setText(number);
	m_record = m_data.records.value(index.data(RecordRole).toInt());
	showPart();
}

/**
	The part typed is a line of the material list, when one has that number
	or that EAN
*/
void PlaceLabelPartDialog::partEdited(const QString &text)
{
	const QString wanted = text.trimmed();
	m_record = MaterialRecord();
	if (!wanted.isEmpty()) {
		for (const MaterialRecord &record : std::as_const(m_data.records)) {
			if (record.value(QStringLiteral("manufacturer_reference")).trimmed().compare(wanted, Qt::CaseInsensitive) == 0
				|| record.value(QStringLiteral("machine_manufacturer_reference")).trimmed().compare(wanted, Qt::CaseInsensitive) == 0
				|| MaterialList::ean(record.values) == wanted) {
				m_record = record;
				break;
			}
		}
	}
	showPart();
}

/**
	"Choose...": the Find part window, searching what is typed in the
	field when it is not a part number as it is
*/
void PlaceLabelPartDialog::choosePart()
{
	if (m_data.records.isEmpty()) {
		QString path = MaterialList::configuredPath();
		if (path.isEmpty()) path = MaterialList::defaultPath();
		QMessageBox::information(this, tr("No materials list"),
			tr("There is no materials list file at this location:\n%1").arg(path));
		return;
	}
	const QString label = m_symbol ? resolvedLabel(m_symbol, m_label->text()) : QString();
	FindPartDialog dialog(m_data, m_symbol, label, m_used, this);
	dialog.setSuits(m_suits->isChecked());
	if (m_record.values.isEmpty()) dialog.setSearchText(m_part->text().trimmed());
	if (dialog.exec() != QDialog::Accepted) return;
	m_record = dialog.selectedRecord();
	if (m_record.values.isEmpty()) return;
	m_part->setText(partNumberOf(m_record));
	showPart();
		//Back in the Part field, Return accepts the dialog: on the
		//Choose... button it would open the window again
	m_part->setFocus();
}

/**
	"Add another part...": one more part of the same device, from the
	whole list: a contact block need not suit the symbol
*/
void PlaceLabelPartDialog::chooseMore()
{
	const QString label = m_symbol ? resolvedLabel(m_symbol, m_label->text()) : QString();
	FindPartDialog dialog(m_data, m_symbol, label, m_used, this);
	dialog.setSuits(false);
	if (dialog.exec() == QDialog::Accepted) addPart(dialog.selectedRecord());
}

void PlaceLabelPartDialog::addPart(const MaterialRecord &record)
{
	if (record.values.isEmpty() || m_more.size() >= AuxiliaryCount) return;
	m_more << record;
	showMore();
}

void PlaceLabelPartDialog::showMore()
{
	m_more_list->clear();
	for (const MaterialRecord &record : std::as_const(m_more)) {
		QStringList columns{partNumberOf(record)};
		const QString description = record.value(QStringLiteral("description")).trimmed();
		if (!description.isEmpty()) columns << description;
		m_more_list->addItem(columns.join(QStringLiteral(" \u2014 ")));
	}
	m_more_list->setCurrentRow(int(m_more.size()) - 1);
	m_more_list->setVisible(!m_more.isEmpty());
	m_more_remove->setVisible(!m_more.isEmpty());
	m_more_add->setEnabled(!m_data.records.isEmpty() && m_more.size() < AuxiliaryCount);
}

void PlaceLabelPartDialog::showPart()
{
	QStringList lines;
	const QString description = m_record.value(QStringLiteral("description")).trimmed();
	if (!description.isEmpty()) lines << description;
	const QString type = m_record.value(QStringLiteral("device_type")).trimmed();
	if (!type.isEmpty()) lines << tr("Device type: %1").arg(type);
	if (m_symbol) {
		const QString label = resolvedLabel(m_symbol, m_label->text());
		const QString place = placeToJoin(m_symbol, label);
		if (!place.isEmpty()) lines << tr("Place: %1").arg(place);
		const Pins pins = pinsFor(m_symbol, label, m_record);
		if (!pins.type.isEmpty() && type.isEmpty()) lines << tr("Device type: %1").arg(pins.type);
		if (pins.none_free)
			lines << tr("No free part of %1 for this symbol").arg(pins.type);
		else if (pins.part >= 0)
			lines << tr("Part: %1").arg(pins.names.join(QLatin1Char(' ')));
	}
	m_info->setText(lines.join(QLatin1Char('\n')));
		//As high as its lines: the pins are the last of them
	const int height_wanted = layout()->totalHeightForWidth(width());
	if (height_wanted > height()) resize(width(), height_wanted);
}

/**
	OK: a terminal number already held in its strip is asked about, and,
	when the settings say so, a label another device has; Yes keeps it, No
	puts the next free one in the field and stays here
*/
void PlaceLabelPartDialog::accept()
{
	const QString text = resolvedLabel(m_symbol, m_label->text());
	m_label->setText(text);
		//A label proposed is one the project has already
	if (m_symbol && text != proposedLabel(m_symbol)
		&& !ReservedSigns::accepts(text, m_symbol->linkType() & Element::Terminale, this)) {
		m_label->selectAll();
		m_label->setFocus();
		return;
	}
	QString strip;
	if (m_symbol && (m_symbol->linkType() & Element::Terminale) && splitTerminal(text, &strip, nullptr)
		&& terminalExists(m_symbol, text)) {
		if (QMessageBox::question(this, windowTitle(),
				//: %1 is a terminal's label, such as "X1:3"
				tr("Terminal %1 already exists. Use it again?").arg(text),
				QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
			m_label->setText(strip + QLatin1Char(':') + nextFreeTerminal(m_symbol, strip));
			m_label->setFocus();
			return;
		}
	}
	else if (QetSettings::askLabelInUse() && labelInUse(m_symbol, text, m_record)) {
		if (QMessageBox::question(this, windowTitle(),
				//: %1 is a device's label, such as "K1"
				tr("%1 is the label of another device. Use it again?").arg(text),
				QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
			m_label->setText(freeLabel(m_symbol, withoutNumber(text)));
			m_label->selectAll();
			m_label->setFocus();
			return;
		}
	}
		//Without a line of the lists the number typed would be lost
	if (!part().isEmpty() && m_record.values.isEmpty() && QetSettings::askUnknownPart()) {
		if (QMessageBox::question(this, windowTitle(),
				//: %1 is a part number
				tr("%1 is not in the materials lists. Use this part number anyway?").arg(part()),
				QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
			m_part->selectAll();
			m_part->setFocus();
			return;
		}
		m_record.setValue(QStringLiteral("manufacturer_reference"), part());
	}
	QDialog::accept();
}

/**
	@return the part numbers the elements of @p symbol's project carry,
	@p symbol apart: the parts already used in the project
*/
QStringList PlaceLabelPartDialog::usedParts(Element *symbol)
{
	QStringList parts;
	QETProject *project = projectOf(symbol);
	if (!project) return parts;
	QSet<QString> seen;
	for (Diagram *diagram : project->diagrams()) {
		for (Element *element : diagram->elements()) {
			if (element == symbol) continue;
			const DiagramContext info = element->elementInformations();
			for (const QString &key : {QETInformation::ELMT_MANUFACTURER_REF,
									   QETInformation::ELMT_MACHINE_MANUFACTURER_REF}) {
				const QString part = info.value(key).toString().trimmed();
				if (!part.isEmpty() && !seen.contains(part.toLower())) {
					seen << part.toLower();
					parts << part;
				}
			}
		}
	}
	return parts;
}

/**
	@return whether placing @p symbol asks for its label and its part. The
	corner and the tees of the wires are no device, though the corner is
	drawn as a terminal.
*/
bool PlaceLabelPartDialog::asksFor(Element *symbol)
{
	return symbol && QetSettings::askLabelAndPartPlacingSymbol()
			&& !ConnectionSymbols::isJunction(symbol->location())
			&& (symbol->linkType() & (Element::Master | Element::Simple | Element::Terminale))
			&& !(symbol->linkType() & (Element::Slave | Element::AllReport));
}

/**
	@return the lowest free number above the last one placed in the strip
	@p strip at @p symbol's place
*/
QString PlaceLabelPartDialog::nextFreeTerminal(Element *symbol, const QString &strip)
{
	const QSet<QString> held = numbersOf(symbol, withoutSign(strip));
	int number = lastNumber(projectOf(symbol), withoutSign(strip),
							DuplicateLabels::place(symbol), held) + 1;
	while (held.contains(QString::number(number))) ++number;
	return QString::number(number);
}

bool PlaceLabelPartDialog::terminalExists(Element *symbol, const QString &label)
{
	QString strip, number;
	return splitTerminal(label, &strip, &number) && numbersOf(symbol, strip).contains(number);
}

/**
	@return true if @p label is another device's: @p symbol, given
	@p part, does not draw a part which that device still lacks. The lamp
	of a lit button is the button's device, a second coil K1 is not.
*/
bool PlaceLabelPartDialog::labelInUse(Element *symbol, const QString &label,
									  const MaterialRecord &part)
{
	const Element *head = deviceHead(symbol, label);
	if (!head) return false;
	const QString type = DeviceTypeCheck::typeNameOf(head->elementInformations());
		//A part that names no type leaves the symbol the device's
	const Pins pins = pinsFor(symbol, label,
			part.value(QStringLiteral("device_type")).trimmed().isEmpty() ? MaterialRecord() : part);
	return type.isEmpty() || pins.type != type || pins.part < 0;
}

/**
	@return what is proposed as @p symbol's label
*/
QString PlaceLabelPartDialog::proposedLabel(Element *symbol)
{
	if (!symbol) return QString();
	if (symbol->linkType() & Element::Terminale) {
		const QString own = ownLabel(symbol);
		if (!own.isEmpty()) return own;
		const QString last = lastStrip(projectOf(symbol));
		const QString strip = last.isEmpty() ? QStringLiteral("X1") : last;
		return strip + QLatin1Char(':') + nextFreeTerminal(symbol, strip);
	}
	const QString own = ownLabel(symbol);
	if (!own.isEmpty()) return own;
	const QString device = deviceToComplete(symbol);
	if (!device.isEmpty()) return device;
	QString prefix = withoutSign(symbol->getPrefix());
	if (prefix.isEmpty() || !symbol->diagram()) return QString();
	QSet<QString> typed;
	MacroLabels::taken(symbol->diagram(), &typed);
	const QString label = freeLabel(symbol, prefix);
		//Written with the sign when the prefix has it, or the labels of the project do
	bool signed_label = symbol->getPrefix().trimmed().startsWith(QLatin1Char('-'));
	for (const QString &other : std::as_const(typed))
		if (other.startsWith(prefix, Qt::CaseInsensitive)) signed_label = true;
	return signed_label ? QLatin1Char('-') + label : label;
}

/**
	@return @p text as the label of @p symbol: for a terminal, a strip
	name alone (X2) is the strip's next free terminal (X2:1)
*/
QString PlaceLabelPartDialog::resolvedLabel(Element *symbol, const QString &text)
{
	const QString label = text.trimmed();
	if (label.isEmpty() || !symbol || !(symbol->linkType() & Element::Terminale)
		|| label.contains(QLatin1Char(':')))
		return label;
	return label + QLatin1Char(':') + nextFreeTerminal(symbol, label);
}

/**
	@return the undo step giving @p symbol the label @p label (when it
	is not its own), the values of @p part as the articles tab writes
	them, and the device type the part names, when the project or the
	user's library has it; nullptr if nothing changes
*/
QUndoCommand *PlaceLabelPartDialog::apply(Element *symbol, const QString &label,
										  const MaterialRecord &part,
										  const QList<MaterialRecord> &more,
										  const MaterialRecord &before)
{
	if (!symbol) return nullptr;
	const DiagramContext old_info = symbol->elementInformations();
	DiagramContext new_info = old_info;
	const QString new_label = label.trimmed();
	if (!new_label.isEmpty() && new_label != old_info.value(QETInformation::ELMT_LABEL).toString()) {
			//A label typed no longer follows a numbering's formula
		new_info.addValue(QETInformation::ELMT_LABEL, new_label);
		new_info.remove(QETInformation::ELMT_FORMULA);
		new_info.remove(QETInformation::ELMT_FORMULA_ID);
	}
		//Joining a device elsewhere: its place, the folio's and the boxes' notwithstanding
	if (!new_label.isEmpty()) {
		if (Element *head = deviceHead(symbol, new_label)) {
			const StructureBoxItem::Place wanted = StructureBoxItem::placeOf(head);
			const StructureBoxItem::Place own = StructureBoxItem::placeOf(symbol);
			if (bare(wanted.plant) != bare(own.plant) && !bare(wanted.plant).isEmpty())
				new_info.addValue(QETInformation::ELMT_PLANT, bare(wanted.plant));
			if (bare(wanted.location) != bare(own.location) && !bare(wanted.location).isEmpty())
				new_info.addValue(QETInformation::ELMT_LOCATION, bare(wanted.location));
		}
	}

		//What was changed by hand since is not the part's any more
	const QHash<QString, QString> gone = MaterialList::elementInfoFor(before, 0);
	for (auto it = gone.cbegin(); it != gone.cend(); ++it)
		if (new_info.value(it.key()).toString() == it.value()) new_info.remove(it.key());

	QString type;
	const QHash<QString, QString> values = MaterialList::elementInfoFor(part, 0);
	QETProject *project = projectOf(symbol);
	const QString named = values.value(QETInformation::ELMT_DEVICE_TYPE);
	if (!named.isEmpty() && project
		&& (!project->deviceType(named).isNull() || !DeviceTypeLibrary::load(named).isNull()))
		type = named;
	for (auto it = values.cbegin(); it != values.cend(); ++it)
		new_info.addValue(it.key(), it.value());

		//The other parts, each in the next auxiliary article that is free
	int block = 1;
	for (const MaterialRecord &record : more) {
		const auto taken = [&new_info](int b) {
			for (const QString &column : {QStringLiteral("manufacturer_reference"),
										  QStringLiteral("designation"), QStringLiteral("description")})
				if (!new_info.value(MaterialList::elementInfoKey(column, b)).toString().trimmed().isEmpty())
					return true;
			return false;
		};
		while (block <= AuxiliaryCount && taken(block)) ++block;
		if (block > AuxiliaryCount) break;
		const QHash<QString, QString> infos = MaterialList::elementInfoFor(record, block);
		for (auto it = infos.cbegin(); it != infos.cend(); ++it)
			new_info.addValue(it.key(), it.value());
	}

		//The type first, with the copy of a type of the library; the
		//information written after it holds the type's name as well
	QUndoCommand *undo = type.isEmpty() ? nullptr : DeviceTypeChooser::give(symbol, type);
	if (!undo) undo = new QUndoCommand;
	undo->setText(QObject::tr("Set the label and the part"));
	if (new_info != old_info) {
		auto *change = new ChangeElementInformationCommand(symbol, old_info, new_info, undo);
			//applyAndPush() puts it there, and asks about the wire number
		if (QetSettings::terminalsJoinStripOfLabel()
			&& TerminalStripAutoImport::namesStrip(
				qobject_cast<TerminalElement *>(symbol), new_label))
			change->setStaysInStrip();
	}
	if (!undo->childCount()) {
		delete undo;
		return nullptr;
	}

	QString strip, number;
	if ((symbol->linkType() & Element::Terminale) && splitTerminal(new_label, &strip, &number)) {
		bool numeric = false;
		number.toInt(&numeric);
		if (numeric)
			setLastTerminal(project, strip, number, DuplicateLabels::place(symbol));
	}
	return undo;
}

/**
	@return the place @p symbol takes joining the device @p label names
*/
QString PlaceLabelPartDialog::placeToJoin(Element *symbol, const QString &label)
{
	Element *head = deviceHead(symbol, label);
	if (!head) return QString();
	const StructureBoxItem::Place wanted = StructureBoxItem::placeOf(head);
	const StructureBoxItem::Place own = StructureBoxItem::placeOf(symbol);
	if (bare(wanted.plant) == bare(own.plant) && bare(wanted.location) == bare(own.location))
		return QString();
	QString place;
	if (!bare(wanted.plant).isEmpty()) place += QLatin1Char('=') + bare(wanted.plant);
	if (!bare(wanted.location).isEmpty()) place += QLatin1Char('+') + bare(wanted.location);
	return place;
}

/**
	@return the pins @p symbol would take given @p label and @p part; see Pins
*/
PlaceLabelPartDialog::Pins PlaceLabelPartDialog::pinsFor(Element *symbol, const QString &label,
														 const MaterialRecord &part)
{
	Pins pins;
	QETProject *project = projectOf(symbol);
	if (!project || !symbol->diagram()) return pins;
	Element *other = nullptr;
	QString name = part.value(QStringLiteral("device_type")).trimmed();
		//No part: the device the label names gives the type
	if (part.values.isEmpty())
		name = typeOfDevice(symbol, label, &other);
	if (name.isEmpty()) return pins;
	DeviceType type = project->deviceType(name);
	if (type.isNull()) type = DeviceTypeLibrary::load(name);
	if (type.isNull()) return pins;
	pins.type = name;
	if (!other) typeOfDevice(symbol, label, &other);

		//The parts no other symbol of the device draws, in the type's order
	QList<int> free;
	for (int i = 0 ; i < type.parts.size() ; ++i) free << i;
	if (other && DeviceTypeCheck::typeNameOf(other->elementInformations()) == name) {
		const DeviceTypeCheck::Device device = DeviceTypeCheck::checkDevice(other);
		if (device.known() && device.type.name == name) {
			QList<int> drawn;
			for (int s = 0 ; s < device.symbols.size() ; ++s)
				if (device.symbols.at(s).data() != symbol && device.drawn.value(s, -1) >= 0)
					drawn << device.drawn.at(s);
			for (int part_drawn : std::as_const(drawn)) free.removeAll(part_drawn);
		}
	}
		//The parts drawn with this very symbol, when the type has any: an
		//NO contact never takes the pins of an NC one, nor of the coil
	const QString file = QFileInfo(symbol->location().originalPath()).fileName();
	const auto drawn_so = [&file](const DeviceType::Part &p) {
		return std::any_of(p.symbols.cbegin(), p.symbols.cend(), [&file](const DeviceType::Symbol &way) {
			return QFileInfo(way.location).fileName() == file;
		});
	};
	if (!file.isEmpty() && std::any_of(type.parts.cbegin(), type.parts.cend(), drawn_so))
		free.removeIf([&](int i) {return !drawn_so(type.parts.at(i));});
	const QStringList names = namesOf(symbol);
	for (int i : std::as_const(free)) {
		const DeviceType::Part &p = type.parts.at(i);
		for (int way = 0 ; way < p.symbols.size() ; ++way) {
			if (!pinsFit(names, p.symbols.at(way).pins)) continue;
			pins.part = i;
			pins.way = way;
			pins.names = p.symbols.at(way).pins;
			return pins;
		}
	}
	pins.none_free = true;
	return pins;
}

/**
	Make the first point of a terminal with two points internal and the
	second external, in a project using the sides of its terminals. A
	terminal with a side of its own, or of its symbol, is left as it is.
*/
void PlaceLabelPartDialog::giveSides(Element *symbol)
{
	if (!needsSides(symbol)) return;
	const QList<Terminal *> points = symbol->terminals();
	const DiagramContext old_info = symbol->elementInformations();
	DiagramContext new_info = old_info;
	new_info.addValue(RealTerminal::sidesInfoKey(), RealTerminal::sidesText({
		{points.first()->stableUuid(), RealTerminal::Side::Internal},
		{points.last()->stableUuid(), RealTerminal::Side::External}}));
	symbol->diagram()->undoStack().push(
				new ChangeElementInformationCommand(symbol, old_info, new_info));
}

bool PlaceLabelPartDialog::needsSides(Element *symbol)
{
	const QETProject *project = projectOf(symbol);
	if (!project || !project->terminalSides() || !(symbol->linkType() & Element::Terminale)) return false;
	const QList<Terminal *> points = symbol->terminals();
	return points.size() == 2 && std::all_of(points.cbegin(), points.cend(), [](const Terminal *point) {
		return RealTerminal::sideOf(point) == RealTerminal::Side::Automatic;
	});
}

/**
	@brief PlaceLabelPartDialog::applyAndPush
	The undo step of apply(), and the replacement of @p symbol by the
	drawing with its part's pin names (DeviceTypeAssign), in one step of
	the folio's undo stack.
*/
Element *PlaceLabelPartDialog::applyAndPush(Element *symbol, const QString &label,
											const MaterialRecord &part, bool *none_free,
											const QList<MaterialRecord> &more,
											const MaterialRecord &before)
{
	if (none_free) *none_free = false;
	if (!symbol || !symbol->diagram()) return symbol;
	Diagram *diagram = symbol->diagram();
	QETProject *project = diagram->project();
	QUndoCommand *undo = apply(symbol, label, part, more, before);
	const QString typed = label.trimmed();
	const Pins pins = pinsFor(symbol, typed.isEmpty() ? ownLabel(symbol) : typed, part);
		//A part placed as such has its type already
	const auto remember = [project](Element *device) {
		if (!DeviceTypeCheck::typeNameOf(device->elementInformations()).isEmpty())
			project->setProperty(LastDevice, device->uuid());
	};
	const bool sides = QetSettings::terminalsPlacedWithSides() && needsSides(symbol);
	const bool strip = QetSettings::terminalsJoinStripOfLabel()
			&& TerminalStripAutoImport::namesStrip(qobject_cast<TerminalElement *>(symbol), typed);
	if (!undo && pins.type.isEmpty() && !sides && !strip) {
		remember(symbol);
		return symbol;
	}
	const QString text = QObject::tr("Set the label and the part");
	diagram->undoStack().beginMacro(text);
	if (undo) diagram->undoStack().push(undo);
	Element *result = symbol;
	if (!pins.type.isEmpty() && pins.part < 0 && none_free) *none_free = true;
	if (pins.part >= 0) {
		const DeviceType type = project->deviceType(pins.type);
		const DeviceTypeCheck::Device device = DeviceTypeAssign::deviceOf(symbol, type);
		for (const DeviceTypeAssign::Choice &choice : DeviceTypeAssign::choices(symbol, device)) {
			if (choice.part != pins.part || choice.way != pins.way || !choice.own_drawing || !choice.possible)
				continue;
			if (Element *fresh = DeviceTypeAssign::apply(symbol, device, choice)) result = fresh;
			break;
		}
	}
	if (sides) giveSides(result);
		//In the same step: one undo takes the strip away too
	if (strip)
		TerminalStripAutoImport::addToStripOfLabel(qobject_cast<TerminalElement *>(result));
	diagram->undoStack().endMacro();
	remember(result);
	return result;
}

/**
	@return the label of @p symbol, placed in a row after one labelled
	@p label: the next free number after it, in its strip for a terminal
*/
QString PlaceLabelPartDialog::labelAfter(Element *symbol, const QString &label)
{
	if (label.isEmpty()) return QString();
	if (symbol->linkType() & Element::Terminale) {
		const int colon = label.lastIndexOf(QLatin1Char(':'));
		if (colon <= 0) return QString();
		const QString strip = label.left(colon).trimmed();
		return strip + QLatin1Char(':') + nextFreeTerminal(symbol, strip);
	}
	const QString prefix = withoutNumber(label);
	const QString number = label.mid(prefix.size());
	return freeLabel(symbol, prefix, number.toLongLong() + 1, qMax(1, int(number.size())));
}

/**
	Ask the label and the part of the first of @p symbols, placed together
	in a row: the others are given the same part, and each the next free
	label. One undo step for all. Cancel leaves them as they were placed.
*/
void PlaceLabelPartDialog::askForRow(const QList<QPointer<Element>> &symbols, QWidget *parent,
									 const MaterialRecord &given)
{
	Element *first = symbols.value(0);
	if (!first || !first->diagram()) return;
	if (symbols.size() == 1) {
		askFor(first, parent, given);
		return;
	}
	QPointer<Diagram> diagram = first->diagram();
	PlaceLabelPartDialog dialog(first, parent);
	if (!given.values.isEmpty()) dialog.setRecord(given);
	if (dialog.exec() != QDialog::Accepted || !diagram) return;
		//A part the symbols have already is not given twice
	const bool same = !given.values.isEmpty() && dialog.record() == given;
	const MaterialRecord part = same ? MaterialRecord() : dialog.record();
	const QString typed = dialog.label().trimmed();
		//One left as a numbering gave it: the others keep theirs too
	const bool numbered = !typed.isEmpty() && typed == ownLabel(first);
	diagram->undoStack().beginMacro(QObject::tr("Set the label and the part"));
	QList<QPointer<Element>> placed;
	for (const QPointer<Element> &symbol : symbols) {
		if (!symbol || symbol->diagram() != diagram) continue;
		QString label = typed;
		if (symbol != symbols.first()) {
			label = numbered ? ownLabel(symbol) : QString();
			if (label.isEmpty()) label = labelAfter(symbol, typed);
		}
		placed << applyAndPush(symbol, label, part, nullptr, dialog.moreParts(),
							   same ? MaterialRecord() : given);
	}
	diagram->undoStack().endMacro();
		//The device type is asked once as well
	if (Element *head = placed.value(0); head && asksDeviceType(head))
		DeviceTypeChooser::askFor(head, parent, placed.mid(1));
}

/**
	@return whether the device type question is still to be asked for
	@p symbol: its project follows the device types, it is a master and
	has no type yet (a part may have brought one)
*/
bool PlaceLabelPartDialog::asksDeviceType(Element *symbol)
{
	QETProject *project = projectOf(symbol);
	return project && project->followDeviceTypes() && (symbol->linkType() & Element::Master)
			&& DeviceTypeCheck::typeNameOf(symbol->elementInformations()).isEmpty();
}

/**
	@brief PlaceLabelPartDialog::askFor
	Ask @p symbol's label and part, give them in one undo step; then the
	device type question, unless the part brought the type, and the parts
	of that type. Cancel leaves the symbol as it was placed.
*/
void PlaceLabelPartDialog::askFor(Element *symbol, QWidget *parent, const MaterialRecord &given)
{
	if (!symbol || !symbol->diagram()) return;
	QPointer<Element> placed = symbol;
	PlaceLabelPartDialog dialog(symbol, parent);
	if (!given.values.isEmpty()) dialog.setRecord(given);
	if (dialog.exec() == QDialog::Accepted && placed && placed->diagram()) {
			//A part the symbol has already is not given twice
		const bool same = !given.values.isEmpty() && dialog.record() == given;
			//The symbol may be replaced by one with its part's pin names
		placed = applyAndPush(placed, dialog.label(),
							  same ? MaterialRecord() : dialog.record(),
							  nullptr, dialog.moreParts(),
							  same ? MaterialRecord() : given);
	}
	if (!placed) return;
	if (asksDeviceType(placed)) DeviceTypeChooser::askFor(placed, parent);
	if (placed && (placed->linkType() & Element::Master))
		DeviceTypePlacement::offerParts(placed, parent);
}
