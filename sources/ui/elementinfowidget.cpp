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
#include "elementinfowidget.h"
#include <TerminalStrip/realterminal.h>
#include <QRegularExpressionValidator>
#include <QLineEdit>
#include <qet.h>
#include "dockfit.h"
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <autoNum/elementautonumschemecommand.h>
#include <undocommand/freezeelementlabelcommand.h>
#include <diagram.h>
#include "elementarticleswidget.h"
#include <qetapp.h>
#include <qetgraphicsitem/element.h>
#include <qetmessagebox.h>
#include <dataBase/projectdatabase.h>
#include <qetinformation.h>
#include <qetproject.h>
#include <ui/projectpropertiesdialog.h>
#include <ui_elementinfowidget.h>
#include <undocommand/changeelementinformationcommand.h>
#include <devicetype/devicetype.h>
#include "customelementinfopartwidget.h"
#include "elementinfopartwidget.h"
#include "placesuggestions.h"

namespace {
const QString kMultiValuePlaceholder = QStringLiteral("...");

bool elementSupportsInfo(const Element *element)
{
	if (!element || element->isDrawingAid()) {
		return false;
	}
	switch (element->linkType()) {
		case Element::Simple:
		case Element::Thumbnail:
		case Element::Master:
		case Element::Terminale:
			return true;
		case Element::NextReport:
		case Element::PreviousReport:
			if (element->diagram() && element->diagram()->project()) {
				return element->diagram()->project()->chainedReports();
			}
			return false;
		default:
			return false;
	}
}
} // namespace

/**
	@brief ElementInfoWidget::ElementInfoWidget
	Constructor
	@param elmt element to edit information
	@param parent parent widget
*/
ElementInfoWidget::ElementInfoWidget(Element *elmt, QWidget *parent) :
	AbstractElementPropertiesEditorWidget(parent),
	ui(new Ui::ElementInfoWidget),
	m_first_activation (false)
{
	ui->setupUi(this);
		//Narrow docks: no smallest width of its own
	if (DockFit::enabled())
		setMinimumWidth(0);
	setElement(elmt);
}

ElementInfoWidget::ElementInfoWidget(const QList<Element *> &elements, QWidget *parent) :
	AbstractElementPropertiesEditorWidget(parent),
	ui(new Ui::ElementInfoWidget),
	m_first_activation (false)
{
	ui->setupUi(this);
	if (DockFit::enabled())
		setMinimumWidth(0);
	setElements(elements);
}

/**
	@brief ElementInfoWidget::~ElementInfoWidget
	Destructor
*/
ElementInfoWidget::~ElementInfoWidget()
{
	qDeleteAll(m_eipw_list);
	qDeleteAll(m_custom_eipw_list);
	delete ui;
}

/**
	@brief ElementInfoWidget::setElement
	Set element to be the edited element
	@param element
*/
void ElementInfoWidget::setElement(Element *element)
{
	if (m_element == element && m_elements.isEmpty()) return;

	m_elements.clear();
	if (m_element)
		disconnect(m_element.data(), &Element::elementInfoChange, this, &ElementInfoWidget::elementInfoChange);

	m_element = element;
	updateUi();

		//A drawing aid has no label nor information of its own
	const bool aid = m_element && m_element->isDrawingAid();
	setDisabled(aid);
	setToolTip(aid ? tr("A drawing aid (an interruption point) has no label: "
						"it is not printed, and is left out of every list.")
				   : QString());

	const auto formula_info_widget = infoPartWidgetForKey(QETInformation::ELMT_FORMULA);
	const auto label_info_widget = infoPartWidgetForKey(QETInformation::ELMT_LABEL);

	if (formula_info_widget && label_info_widget)
	{
		if (formula_info_widget->text().isEmpty())
			label_info_widget->setEnabled(true);
		else
			label_info_widget->setDisabled(true);

		connect(formula_info_widget, &ElementInfoPartWidget::textChanged, this, [label_info_widget](const QString text)
		{
			label_info_widget->setEnabled(text.isEmpty()? true : false);
		});
	}

	connect(m_element.data(), &Element::elementInfoChange, this, &ElementInfoWidget::elementInfoChange);
	watchTerminalLabelling();
}

void ElementInfoWidget::setElements(const QList<Element *> &elements)
{
	if (m_element) {
		disconnect(m_element.data(), &Element::elementInfoChange, this, &ElementInfoWidget::elementInfoChange);
	}
	m_elements.clear();
	for (Element *el : elements) {
		if (el) {
			m_elements << QPointer<Element>(el);
		}
	}
	if (m_elements.size() == 1) {
		Element *single = m_elements.first().data();
		m_elements.clear();
		m_element = nullptr;
		setElement(single);
		return;
	}
	m_element = m_elements.isEmpty() ? nullptr : m_elements.first().data();
	updateUi();
	watchTerminalLabelling();
}

void ElementInfoWidget::applyMultiChanges(QHash<Element *, DiagramContext> &contexts,
										  QList<QPair<Element *, bool>> *freeze_changes) const
{
	if (!isMultiEdit() || !isEnabled()) {
		return;
	}

	QList<Element *> alive;
	for (const auto &ptr : m_elements) {
		if (ptr) {
			alive << ptr.data();
		}
	}
	if (alive.isEmpty()) {
		return;
	}

	for (const ElementInfoPartWidget *eipw : std::as_const(m_eipw_list))
	{
		if (!eipw->isEnabled() || !eipw->hasAcceptableInput()) {
			continue;
		}
		const QString key = eipw->key();
		const QString text = eipw->text();
		if (m_multi_mixed_keys.contains(key)) {
			if (!m_multi_edited_keys.contains(key) || text == kMultiValuePlaceholder) {
				continue;
			}
		} else if (text == m_multi_initial_values.value(key)) {
			continue;
		}

		for (Element *el : std::as_const(alive)) {
			DiagramContext &ctx = contexts[el];
			ctx.remove(key);
			if (!text.isEmpty()) {
				ctx.addValue(key, text);
			}
			if (key == QETInformation::ELMT_FORMULA) {
				ctx.remove(QETInformation::ELMT_FORMULA_ID);
			}
		}
	}

	auto applyBoolFlag = [&](QCheckBox *cb, const QString &key, bool removeWhenFalse, bool removeWhenTrue) {
		if (!cb || cb->isHidden() || !cb->isEnabled()) {
			return;
		}
		const Qt::CheckState st = cb->checkState();
		if (st == Qt::PartiallyChecked || st == m_multi_initial_checks.value(cb)) {
			return;
		}
		const bool checked = (st == Qt::Checked);
		for (Element *el : std::as_const(alive)) {
			DiagramContext &ctx = contexts[el];
			if (checked) {
				if (removeWhenTrue) {
					ctx.remove(key);
				} else {
					ctx.addValue(key, QStringLiteral("true"));
				}
			} else {
				if (removeWhenFalse) {
					ctx.remove(key);
				} else {
					ctx.addValue(key, QStringLiteral("false"));
				}
			}
		}
	};

	applyBoolFlag(ui->m_auto_num_locked_cb, QStringLiteral("auto_num_locked"), false, false);
	applyBoolFlag(m_potential_isolating_cb, QStringLiteral("potential_isolating"), false, false);
	applyBoolFlag(m_exclude_from_bom_cb, QStringLiteral("exclude_from_bom"), false, false);
	applyBoolFlag(m_outside_box_cb, QETInformation::ELMT_OUTSIDE_BOX, true, false);
		//While the project hides the names, a ticked box is a choice which
		//must be kept (@sa QETProject::terminalNameHidden)
	const Diagram *d = alive.first()->diagram();
	const bool name_hidden_by_project = d && d->project()
			&& d->project()->terminalNameHidden();
	applyBoolFlag(m_label_shown_cb, QStringLiteral("label_shown"), false,
				  !name_hidden_by_project);

	if (freeze_changes && m_freeze_cb && !m_freeze_cb->isHidden() && m_freeze_cb->isEnabled()) {
		const Qt::CheckState st = m_freeze_cb->checkState();
		if (st != Qt::PartiallyChecked && st != m_multi_initial_checks.value(m_freeze_cb)) {
			const bool want_frozen = (st == Qt::Checked);
			for (Element *el : std::as_const(alive)) {
				if (el->isFreezeLabel() != want_frozen) {
					freeze_changes->append(qMakePair(el, want_frozen));
				}
			}
		}
	}
}

/**
	@brief ElementInfoWidget::apply
	Apply the new information with a new undo command (got with method associatedUndo)
	pushed to the stack of element project.
*/
void ElementInfoWidget::apply()
{
	if (auto undo = associatedUndo())
		m_element -> diagram() -> undoStack().push(undo);
}

/**
	@brief ElementInfoWidget::reset
	Forget the edits not applied yet: show again the information
	the element has.
*/
void ElementInfoWidget::reset()
{
	if (m_element) {
		updateUi();
	}
}

/**
	@brief ElementInfoWidget::associatedUndo
	If the edited info is different of the actual element info,
	return a QUndoCommand with the change.
	If no change return nullptr;
	@return
*/
QUndoCommand* ElementInfoWidget::associatedUndo() const
{
	auto new_info = currentInfo();
	const auto old_info = m_element -> elementInformations();

	const bool was_frozen = m_element->isFreezeLabel();
	const bool want_frozen = m_freeze_cb ? m_freeze_cb->isChecked() : was_frozen;

		//A numbering chosen in the list is given to the element the way
		//a placed one gets it: its formula, and the next number of the
		//numbering, which moves on. That is a command of its own, first,
		//so the other edited fields are changed on top of its result.
	const QString chosen = chosenScheme();
	const bool assign_wanted = !chosen.isEmpty()
			&& chosen != followedScheme()
			&& m_element->diagram();
		//A number picked among the free ones, for an element which keeps its numbering
	const bool number_wanted = !assign_wanted && m_number_cb && m_number_row
			&& !m_number_row->isHidden() && m_number_cb->isEnabled()
			&& m_number_cb->currentData().toInt() > 0
			&& m_number_cb->currentData().toInt() != m_number_current
			&& m_element->diagram();

	if (!assign_wanted && !number_wanted && was_frozen == want_frozen)
	{
		if (old_info != new_info)
			return (new ChangeElementInformationCommand(m_element, old_info, new_info));
		return nullptr;
	}

	auto *macro = new QUndoCommand(
				QObject::tr("Edit information of the element : %1")
				.arg(m_element->name()));
	DiagramContext base_info = old_info;
	bool state_frozen = was_frozen;

	if (assign_wanted || number_wanted)
	{
		RenumberElementsCommand *assign = assign_wanted
				? ElementAutoNumSchemeCommand::assign(
					  m_element->diagram()->project(), chosen,
					  {m_element.data()}, true, nullptr, macro)
				: ElementAutoNumSchemeCommand::assignNumber(
					  m_element->diagram()->project(), m_element.data(),
					  m_number_cb->currentData().toInt(), nullptr, macro);
		if (assign && !assign->changes().isEmpty())
		{
			const auto &change = assign->changes().first();
			base_info = change.new_infos;
			state_frozen = change.new_frozen;
			for (const QString &key : {QETInformation::ELMT_FORMULA,
									   QETInformation::ELMT_FORMULA_ID,
									   QETInformation::ELMT_LABEL}) {
				if (base_info.contains(key)) {
					new_info.addValue(key, base_info.value(key), key != QETInformation::ELMT_FORMULA_ID);
				}
			}
		}
	}

	if (base_info != new_info) {
		new ChangeElementInformationCommand(m_element, base_info, new_info, macro);
	}
	if (state_frozen != want_frozen) {
		new FreezeElementLabelCommand(m_element, state_frozen, want_frozen, macro);
	}

	if (macro->childCount() == 0) {
		delete macro;
		return nullptr;
	}
	return macro;
}

/**
	@brief ElementInfoWidget::setLiveEdit
	@param live_edit true : enable the live edit mode, false disable
	@return always true;
*/
bool ElementInfoWidget::setLiveEdit(bool live_edit)
{
	if (m_live_edit == live_edit) return true;
	m_live_edit = live_edit;

	if (m_live_edit)
		enableLiveEdit();
	else
		disableLiveEdit();

	return true;
}

/**
	@brief ElementInfoWidget::event
	Reimplemented from QWidget::event
	Only give focus to the first line edit at first activation.
	After send the event to QWidget.
	@param event
	@return
*/
bool ElementInfoWidget::event(QEvent *event)
{
	if (m_first_activation)
	{
		if (event -> type() == QEvent::WindowActivate || event -> type() == QEvent::Show)
		{
			QTimer::singleShot(250, this, &ElementInfoWidget::firstActivated);
			m_first_activation = false;
		}
	}
	return(QWidget::event(event));
}

/**
	@brief ElementInfoWidget::enableLiveEdit
	Enable the live edit mode
*/
void ElementInfoWidget::enableLiveEdit()
{
	for (ElementInfoPartWidget *eipw : m_eipw_list)
		connect(eipw, &ElementInfoPartWidget::textChanged, this, &ElementInfoWidget::apply);
	connect(ui->m_auto_num_locked_cb, &QCheckBox::clicked, this, &ElementInfoWidget::apply);

	if (m_potential_isolating_cb) {
		connect(m_potential_isolating_cb, &QCheckBox::clicked, this, &ElementInfoWidget::apply);
	}
	if (m_exclude_from_bom_cb) {
		connect(m_exclude_from_bom_cb, &QCheckBox::clicked, this, &ElementInfoWidget::apply);
	}
	if (m_outside_box_cb) {
		connect(m_outside_box_cb, &QCheckBox::clicked, this, &ElementInfoWidget::apply);
	}
	if (m_freeze_cb) {
		connect(m_freeze_cb, &QCheckBox::clicked, this, &ElementInfoWidget::apply);
	}
	if (m_label_shown_cb) {
		connect(m_label_shown_cb, &QCheckBox::clicked, this, &ElementInfoWidget::apply);
	}
	if (m_clamping_points_le) {
		connect(m_clamping_points_le, &QLineEdit::editingFinished, this,
				&ElementInfoWidget::apply);
	}
	if (m_number_cb) {
		connect(m_number_cb, QOverload<int>::of(&QComboBox::activated), this, &ElementInfoWidget::apply);
	}
}

/**
	@brief ElementInfoWidget::disableLiveEdit
	disable the live edit mode
*/
void ElementInfoWidget::disableLiveEdit()
{
	for (ElementInfoPartWidget *eipw : m_eipw_list)
		disconnect(eipw, &ElementInfoPartWidget::textChanged, this, &ElementInfoWidget::apply);
	disconnect(ui->m_auto_num_locked_cb, &QCheckBox::clicked, this, &ElementInfoWidget::apply);

	if (m_potential_isolating_cb) {
		disconnect(m_potential_isolating_cb, &QCheckBox::clicked, this, &ElementInfoWidget::apply);
	}
	if (m_freeze_cb) {
		disconnect(m_freeze_cb, &QCheckBox::clicked, this, &ElementInfoWidget::apply);
	}
	if (m_label_shown_cb) {
		disconnect(m_label_shown_cb, &QCheckBox::clicked, this, &ElementInfoWidget::apply);
	}
	if (m_clamping_points_le) {
		disconnect(m_clamping_points_le, &QLineEdit::editingFinished, this,
				&ElementInfoWidget::apply);
	}
	if (m_number_cb) {
		disconnect(m_number_cb, QOverload<int>::of(&QComboBox::activated), this, &ElementInfoWidget::apply);
	}
	if (m_exclude_from_bom_cb) {
		disconnect(m_exclude_from_bom_cb, &QCheckBox::clicked, this, &ElementInfoWidget::apply);
	}
	if (m_outside_box_cb) {
		disconnect(m_outside_box_cb, &QCheckBox::clicked, this, &ElementInfoWidget::apply);
	}
}

/**
	@brief ElementInfoWidget::buildInterface
	Build the widget
*/
void ElementInfoWidget::buildInterface()
{
	QStringList keys = QETInformation::elementInfoKeys();

		//"exclude_from_bom" is part of elementInfoKeys() because the project
		//database builds the element_info table from that list, but it is not
		//a free-text property: it already has its own check box below. Without
		//this it also gets a generic edit row, and since translatedInfoKey()
		//has no entry for it that row carries no label at all - an anonymous
		//line that currentInfo() then fills with "true"/"false".
	keys.removeAll(QStringLiteral("exclude_from_bom"));

		//The terminal number is not a property of the element: it is
		//derived from its label, so an edit row here would store a value
		//nothing reads -- and the nomenclature query has no such column,
		//which is why the export does not offer it either. The number
		//stays a text variable (%{terminal_number}) of the element editor.
	keys.removeAll(QETInformation::ELMT_TERMINAL_NUMBER);

		//Article-related fields (main article + auxiliary blocks 1..4) live in the
		//dedicated Articles tab so they are not duplicated in Information.
	for (const QString &article_key : ElementArticlesWidget::managedKeys()) {
		keys.removeAll(article_key);
	}

		//Rows the symbol and the link write themselves: the PLC ones are
		//taken from the symbol's own I/O definition when it is read, the
		//cross reference from the link it belongs to. An edit here was
		//overwritten by the next load, and they belong to a PLC module
		//rather than to an overview of the element. Taking them out of
		//the list keeps their values: currentInfo() starts from what the
		//element already holds and only writes back the rows it shows.
	for (const QString &key : {QETInformation::ELMT_PLC_TYPE,
							   QETInformation::ELMT_PLC_ADDRESS,
							   QETInformation::ELMT_PLC_FUNCTION,
							   QETInformation::ELMT_PLC_COMMENT,
							   QETInformation::ELMT_PLC_CROSSREF,
							   QETInformation::ELMT_XREF}) {
		keys.removeAll(key);
	}

	for (auto str : keys)
	{
		ElementInfoPartWidget *eipw = new ElementInfoPartWidget(str, QETInformation::translatedInfoKey(str), this);
		connect(eipw, &ElementInfoPartWidget::textEdited, this, [this, str]() {
			if (!m_multi_updating) {
				m_multi_edited_keys.insert(str);
			}
		});
		connect(eipw, &ElementInfoPartWidget::suggestionActivated, this, [this, str]() {
			if (!m_multi_updating) {
				m_multi_edited_keys.insert(str);
			}
		});
			//The ID of a device links the contacts which wait for it: what
			//takes the ID back takes back those links
		if (str == QETInformation::ELMT_LABEL || str == QETInformation::ELMT_PLANT
			|| str == QETInformation::ELMT_LOCATION)
			eipw->setUndoneByProject([this]() {
				return m_live_edit && m_element && m_element->diagram()
						&& m_element->diagram()->project()->contactsFollowId();
			});
		ui->scroll_vlayout->addWidget(eipw);
		m_eipw_list << eipw;
	}

	setupSchemeRow();
	setupNumberRow();
	setupFreezeRow();
	setupLabelShownRow();
	setupClampingPointsRow();

	m_add_custom_property_btn = new QPushButton(tr("Add a custom property"), this);
	connect(m_add_custom_property_btn, &QPushButton::clicked, this, [this]() { addCustomProperty(); });
	ui->scroll_vlayout->addWidget(m_add_custom_property_btn);

	ui->scroll_vlayout->addStretch();

	// Existing function separation checkbox (stored as the
	// "potential_isolating" element information)
	m_potential_isolating_cb = new QCheckBox(tr("Function separation"), this);
	m_potential_isolating_cb->setStyleSheet(QStringLiteral("margin: 5px; font-weight: bold;"));

	// English: Initialize and style the BOM exclusion checkbox
	m_exclude_from_bom_cb = new QCheckBox(tr("Exclude from the bill of materials"), this);
	m_exclude_from_bom_cb->setStyleSheet(QStringLiteral("margin: 5px; font-weight: bold;"));

		//IEC 61082-1, 7.1.6.5: drawn inside a structure box without
		//belonging to it. Any symbol may be, so it is always shown.
	m_outside_box_cb = new QCheckBox(tr("Not part of the box around it"), this);
	m_outside_box_cb->setObjectName(QStringLiteral("m_outside_box_cb"));
	m_outside_box_cb->setStyleSheet(QStringLiteral("margin: 5px; font-weight: bold;"));
	m_outside_box_cb->setToolTip(tr("For a symbol drawn inside a structure box that it does not "
									"belong to (IEC 61082-1, 7.1.6.5). It takes no plant, location "
									"or prefix from the box, and its name is drawn with \">\" in front."));

	if (QVBoxLayout *mainLayout = qobject_cast<QVBoxLayout*>(this->layout())) {
		mainLayout->insertWidget(1, m_potential_isolating_cb);
		// English: Insert the new checkbox into the main vertical layout
		mainLayout->insertWidget(2, m_exclude_from_bom_cb);
		mainLayout->insertWidget(3, m_outside_box_cb);
	}
		//A folio report's name says where its other end is, not what it
		//is: no box takes part in it
	m_outside_box_cb->setVisible(!(m_element->linkType() & Element::AllReport));

	// English: BOM exclusion applies to all elements, so it's always visible
	m_exclude_from_bom_cb->setVisible(true);

	// Show checkbox only if the element is a terminal
	if (m_element.data()->elementData().m_type == ElementData::Terminal) {
		ui->m_auto_num_locked_cb->setVisible(true);
		m_potential_isolating_cb->setVisible(true);
	} else {
		ui->m_auto_num_locked_cb->setVisible(false);
		m_potential_isolating_cb->setVisible(false);
	}
}
/**
	@brief ElementInfoWidget::addCustomProperty
	Append a new user-defined key/value row to the widget.
	@param key initial key, left empty for a freshly added row
	@param value initial value
*/
void ElementInfoWidget::addCustomProperty(const QString &key, const QString &value)
{
	auto *widget = new CustomElementInfoPartWidget(key, value, this);
	if (m_element && m_element->elementData().m_custom_info_keys.contains(key)) {
		widget->setDefinedBySymbol(true);
	}

	const int insert_index = ui->scroll_vlayout->indexOf(m_add_custom_property_btn);
	ui->scroll_vlayout->insertWidget(insert_index >= 0 ? insert_index : ui->scroll_vlayout->count(), widget);
	m_custom_eipw_list << widget;

	connect(widget, &CustomElementInfoPartWidget::removeRequested, this, &ElementInfoWidget::removeCustomProperty);
	connect(widget, &CustomElementInfoPartWidget::changed, this, [this]() {
		if (m_live_edit) apply();
	});

	if (key.isEmpty()) {
		widget->setFocus();
	}
}

/**
	@brief ElementInfoWidget::removeCustomProperty
	Remove a user-defined key/value row.
	@param widget the row to remove
*/
void ElementInfoWidget::removeCustomProperty(CustomElementInfoPartWidget *widget)
{
	if (!m_custom_eipw_list.removeOne(widget))
		return;

	ui->scroll_vlayout->removeWidget(widget);
	widget->deleteLater();

	if (m_live_edit) apply();
}

/**
	@brief ElementInfoWidget::infoPartWidgetForKey
	@param key
	@return the ElementInfoPartWidget with key key,
	if not found return nullptr;
*/
ElementInfoPartWidget *ElementInfoWidget::infoPartWidgetForKey(const QString &key) const
{
	for (const auto &eipw : std::as_const(m_eipw_list))
	{
		if (eipw->key() == key)
			return eipw;
	}

	return nullptr;
}

/**
	@brief ElementInfoWidget::populateSuggestions
	Offer, for each information widget in @p widgets, the values already used by
	other elements of @p element's project.
*/
void ElementInfoWidget::populateSuggestions(Element *element,
											const QList<ElementInfoPartWidget *> &widgets)
{
	Diagram *diagram = element ? element->diagram() : nullptr;
	QETProject *project = diagram ? diagram->project() : nullptr;
	if (!project || !project->dataBase()) {
		return;
	}

		//Only a column of element_info can be queried. The key is checked
		//against that list rather than trusted, because it becomes part of
		//the SQL text.
	const QStringList columns = QETInformation::elementInfoKeys();
	const QString uuid = element->uuid().toString();
		//Read once for the plant and the location fields together
	const auto places = PlaceSuggestions::places(project, uuid);

	for (ElementInfoPartWidget *eipw : widgets)
	{
		const QString key = eipw->key();
			//A label identifies one element, suggesting the others is noise
		if (key == QETInformation::ELMT_LABEL || !columns.contains(key)) {
			continue;
		}

			//"Schneider" and "schneider" are offered once, spelled the way
			//most elements spell it: SQLite takes the bare column v from
			//the row that holds MAX(n).
		QStringList values;
		auto query = project->dataBase()->newQuery(QStringLiteral(
			"SELECT v, MAX(n) FROM ("
				"SELECT \"%1\" AS v, COUNT(*) AS n FROM element_info "
				"WHERE \"%1\" IS NOT NULL AND \"%1\" != '' "
				"AND element_uuid != '%2' "
				"GROUP BY \"%1\") "
			"GROUP BY v COLLATE NOCASE "
			"ORDER BY v COLLATE NOCASE").arg(key, uuid));
		while (query.next()) {
			values << query.value(0).toString();
		}
			//The device types of the project and the user's library
		if (key == QETInformation::ELMT_DEVICE_TYPE) {
			QStringList types;
			for (const DeviceType &type : project->deviceTypes())
				types << type.name;
			types << DeviceTypeLibrary::names();
			for (const QString &type : std::as_const(types))
				if (!values.contains(type, Qt::CaseInsensitive))
					values << type;
			values.sort(Qt::CaseInsensitive);
		}
			//The places of the project too: a plant that only a folio or a
			//structure box holds is not in any symbol's own information
		if (key == QETInformation::ELMT_PLANT)
			values = PlaceSuggestions::merged(values, PlaceSuggestions::plants(places));
		else if (key == QETInformation::ELMT_LOCATION)
			values = PlaceSuggestions::merged(values, PlaceSuggestions::locations(places, QString()));
		eipw->setSuggestions(values);
	}
}

/**
	@brief ElementInfoWidget::updateSuggestions
*/
void ElementInfoWidget::updateSuggestions()
{
	populateSuggestions(m_element, m_eipw_list);
}

/**
	@brief ElementInfoWidget::updateUi
	fill information fetch in m_element_info to the
	corresponding line edit
*/
void ElementInfoWidget::updateUi()
{
	if (!m_ui_builded) {
		buildInterface();
		m_ui_builded = true;
	}
		//We disable live edit to avoid wrong undo when we fill the line edit with new text
	if (m_live_edit) disableLiveEdit();

		//The clamping points are a symbol's own: there is no value to
		//give several symbols at once (issue #2136)
	if (m_clamping_points_le) {
		m_clamping_points_le->parentWidget()->setVisible(!isMultiEdit());
	}

	if (isMultiEdit())
	{
		m_multi_updating = true;
		m_multi_initial_values.clear();
		m_multi_mixed_keys.clear();
		m_multi_edited_keys.clear();
		m_multi_initial_checks.clear();

		QList<Element *> alive;
		for (const auto &ptr : std::as_const(m_elements)) {
			if (ptr) {
				alive << ptr.data();
			}
		}

		bool all_support_info = !alive.isEmpty();
		bool any_terminal = false;
		bool all_terminal = !alive.isEmpty();
		bool any_non_report = false;
		bool any_id = false;
		bool all_non_report = !alive.isEmpty();
		for (Element *el : std::as_const(alive)) {
			if (!elementSupportsInfo(el)) {
				all_support_info = false;
			}
			const bool is_term = (el->elementData().m_type == ElementData::Terminal);
			any_terminal = any_terminal || is_term;
			all_terminal = all_terminal && is_term;
			any_id = any_id || (el->linkType()
						& (Element::Master | Element::Simple | Element::Terminale));
			const bool is_report = (el->linkType() & Element::AllReport);
			any_non_report = any_non_report || !is_report;
			all_non_report = all_non_report && !is_report;
		}

		setEnabled(all_support_info);
		setToolTip(all_support_info
			? QString()
			: tr("Information fields are disabled because not all selected elements support them."));

		for (ElementInfoPartWidget *eipw : std::as_const(m_eipw_list)) {
			const QString key = eipw->key();
			bool mixed = false;
			QString common;
			for (int i = 0; i < alive.size(); ++i) {
				const QString val = alive.at(i)->elementInformations().value(key).toString();
				if (i == 0) {
					common = val;
				} else if (val != common) {
					mixed = true;
					break;
				}
			}
			if (mixed) {
				m_multi_mixed_keys.insert(key);
				eipw->setText(kMultiValuePlaceholder);
			} else {
				m_multi_initial_values.insert(key, common);
				eipw->setText(common);
			}
				//After the text: what is there already is not refused
			if (key == QETInformation::ELMT_LABEL)
				eipw->setIsId(any_id, any_terminal);
			eipw->setEnabled(all_support_info);
		}

		if (auto *formula_w = infoPartWidgetForKey(QETInformation::ELMT_FORMULA)) {
			if (auto *label_w = infoPartWidgetForKey(QETInformation::ELMT_LABEL)) {
				const bool all_have_formula = !m_multi_mixed_keys.contains(QETInformation::ELMT_FORMULA)
					&& !formula_w->text().isEmpty();
				label_w->setEnabled(all_support_info && !all_have_formula);
			}
		}

		if (m_scheme_row) {
			m_scheme_row->setEnabled(false);
		}
		if (m_number_row) {
			m_number_row->setEnabled(false);
		}
		if (m_add_custom_property_btn) {
			m_add_custom_property_btn->setEnabled(false);
		}
		while (!m_custom_eipw_list.isEmpty()) {
			CustomElementInfoPartWidget *w = m_custom_eipw_list.takeLast();
			ui->scroll_vlayout->removeWidget(w);
			delete w;
		}

		auto initCheckBox = [&](QCheckBox *cb, bool visible, bool enabled, auto getter) {
			if (!cb) return;
			cb->setVisible(visible);
			cb->setEnabled(all_support_info && enabled);
			if (!visible || alive.isEmpty()) return;
			bool first = getter(alive.first());
			bool mixed = false;
			for (int i = 1; i < alive.size(); ++i) {
				if (getter(alive.at(i)) != first) {
					mixed = true;
					break;
				}
			}
			cb->setTristate(mixed);
			const Qt::CheckState st = mixed ? Qt::PartiallyChecked : (first ? Qt::Checked : Qt::Unchecked);
			cb->setCheckState(st);
			m_multi_initial_checks.insert(cb, st);
		};

		initCheckBox(ui->m_auto_num_locked_cb, any_terminal, all_terminal, [](Element *el) {
			return QET::infoFlagIsTrue(el->elementInformations().value(QStringLiteral("auto_num_locked")).toString());
		});
		initCheckBox(m_potential_isolating_cb, any_terminal, all_terminal, [](Element *el) {
			return QET::infoFlagIsTrue(el->elementInformations().value(QStringLiteral("potential_isolating")).toString());
		});
		initCheckBox(m_exclude_from_bom_cb, true, true, [](Element *el) {
			return QET::infoFlagIsTrue(el->elementInformations().value(QStringLiteral("exclude_from_bom")).toString());
		});
		initCheckBox(m_outside_box_cb, any_non_report, all_non_report, [](Element *el) {
			return el->outsideBox();
		});
		initCheckBox(m_freeze_cb, true, true, [](Element *el) {
			return el->isFreezeLabel();
		});
			//A terminal only may have its name hidden (Element::labelShown)
		initCheckBox(m_label_shown_cb, any_terminal, all_terminal, [](Element *el) {
			return el->labelShown();
		});

		updateSuggestions();
		m_multi_updating = false;
		return;
	}

	const auto element_info{m_element->elementInformations()};
	
	for (ElementInfoPartWidget *eipw : m_eipw_list) {
		eipw -> setText (element_info[eipw->key()].toString());
	}
		//A contact may name the place of its device: +CP1-K1
	const auto type = m_element->linkType();
	if (auto *label = infoPartWidgetForKey(QETInformation::ELMT_LABEL))
		label->setIsId(type & (Element::Master | Element::Simple | Element::Terminale),
					   type & Element::Terminale);
	refreshSchemeRow();
	if (m_freeze_cb) {
		m_freeze_cb->setChecked(m_element->isFreezeLabel());
		updateFreezeRow();
	}
	if (m_label_shown_cb) {
		m_label_shown_cb->setChecked(m_element->labelShown());
		m_label_shown_filled = m_label_shown_cb->isChecked();
	}
	if (m_clamping_points_le) {
		m_clamping_points_le->setText(
				element_info.value(
				RealTerminal::clampingPointsInfoKey()).toString());
	}
	refreshNumberRow();
	updateSuggestions();

	// Rebuild the custom-property rows to match whatever
	// user-defined keys this element currently carries.
	while (!m_custom_eipw_list.isEmpty()) {
		CustomElementInfoPartWidget *w = m_custom_eipw_list.takeLast();
		ui->scroll_vlayout->removeWidget(w);
		delete w;
	}
	for (const QString &key : QETInformation::elementCustomInfoKeys(element_info.keys())) {
		addCustomProperty(key, element_info[key].toString());
	}

	// Load the lock status for auto numbering
	if (m_element->elementData().m_type == ElementData::Terminal) {
		QString lock_value = element_info.value(QStringLiteral("auto_num_locked")).toString();
		ui->m_auto_num_locked_cb->setChecked(QET::infoFlagIsTrue(lock_value));

		// English: Load the potential isolating status from the element information mapping
		if (m_potential_isolating_cb) {
			QString isolating_value = element_info.value(QStringLiteral("potential_isolating")).toString();
			m_potential_isolating_cb->setChecked(QET::infoFlagIsTrue(isolating_value));
		}
	}
	// English: Load the BOM exclusion status from the element information mapping
	if (m_exclude_from_bom_cb) {
		QString exclude_bom_value = element_info.value(QStringLiteral("exclude_from_bom")).toString();
		m_exclude_from_bom_cb->setChecked(QET::infoFlagIsTrue(exclude_bom_value));
	}
	if (m_outside_box_cb) {
		m_outside_box_cb->setChecked(m_element->outsideBox());
	}

	if (m_live_edit) {
		enableLiveEdit();
	}
}

/**
	@brief ElementInfoWidget::currentInfo
	@return the info currently edited
*/
DiagramContext ElementInfoWidget::currentInfo() const
{
	// Start from the element's current information so keys managed in other tabs
	// (e.g. ElementArticlesWidget) are preserved untouched.
	DiagramContext info_ = m_element ? m_element->elementInformations() : DiagramContext();

	for (const QString &key : QETInformation::elementCustomInfoKeys(info_.keys())) {
		info_.remove(key);
	}

	for (const auto &eipw : std::as_const(m_eipw_list))
	{
		if (!eipw->hasAcceptableInput())
			continue;

		info_.remove(eipw->key());
		//add value only if they're something to store
		if (!eipw->text().isEmpty())
		{
				//Kept as it is, line breaks included: every field
				//is written back when any one is edited, so taking
				//them out here lost them from fields nobody touched
				//(bugtracker #348).
			info_.addValue(eipw->key(), eipw->text());
		}
	}

	const QStringList declared = m_element ? m_element->elementData().m_custom_info_keys
										   : QStringList();
	for (const auto &custom : std::as_const(m_custom_eipw_list))
	{
			//A property the symbol defines is kept empty: the element
			//shows it empty too, so an untouched row is no change
		if (custom->hasValidKey()
			&& (!custom->value().isEmpty() || declared.contains(custom->key())))
		{
			info_.addValue(custom->key(), custom->value());
		}
	}

	// Save the auto numbering lock status
	if (m_element && m_element->elementData().m_type == ElementData::Terminal) {
		info_.addValue(QStringLiteral("auto_num_locked"), ui->m_auto_num_locked_cb->isChecked() ? QStringLiteral("true") : QStringLiteral("false"));

		if (m_potential_isolating_cb) {
			info_.addValue(QStringLiteral("potential_isolating"), m_potential_isolating_cb->isChecked() ? QStringLiteral("true") : QStringLiteral("false"));
		}
	}

	if (m_exclude_from_bom_cb) {
		info_.addValue(QStringLiteral("exclude_from_bom"), m_exclude_from_bom_cb->isChecked() ? QStringLiteral("true") : QStringLiteral("false"));
	}

	// Only a ticked box is written, so symbols that never had it ticked
	// keep their files exactly as they are.
	if (m_outside_box_cb) {
		if (m_outside_box_cb->isChecked()) {
			info_.addValue(QETInformation::ELMT_OUTSIDE_BOX, QStringLiteral("true"));
		} else {
			info_.remove(QETInformation::ELMT_OUTSIDE_BOX);
		}
	}

	// The name is drawn unless the element says otherwise: only a name
	// which is not drawn needs an information, so that elements which
	// draw it keep their files exactly as they are.
	// A box which says what it said when it was filled is no choice: the
	// project may have changed what it stands for since.
	if (m_label_shown_cb
		&& m_label_shown_cb->isChecked() != m_label_shown_filled) {
		const Diagram *d = m_element->diagram();
		const bool name_hidden_by_project = d && d->project()
				&& d->project()->terminalNameHidden();
		if (m_label_shown_cb->isChecked()) {
				//While the project hides the names, a ticked box is a
				//choice which must be kept
			if (name_hidden_by_project) {
				info_.addValue(QStringLiteral("label_shown"), QStringLiteral("true"));
			} else {
				info_.remove(QStringLiteral("label_shown"));
			}
		} else {
			info_.addValue(QStringLiteral("label_shown"), QStringLiteral("false"));
		}
	}

		//Only a terminal that names its clamping points carries the
		//information: the others keep their files as they are
	if (m_clamping_points_le) {
		const QString points_ = m_clamping_points_le->text().trimmed();
		if (points_.isEmpty()) {
			info_.remove(RealTerminal::clampingPointsInfoKey());
		} else if (RealTerminal::parseClampingPoints(points_).isEmpty()) {
				//Not understood ("4-3"): what the symbol had stays
		} else {
			info_.addValue(RealTerminal::clampingPointsInfoKey(), points_);
		}
	}

		//The element keeps following its numbering scheme as long as its
		//formula is left as it is; a formula edited by hand is its own.
	const DiagramContext &elmt_info = m_element->elementInformations();
	if (elmt_info.contains(QETInformation::ELMT_FORMULA_ID)
			&& !info_.value(QETInformation::ELMT_FORMULA).toString().isEmpty()
			&& info_.value(QETInformation::ELMT_FORMULA) == elmt_info.value(QETInformation::ELMT_FORMULA)) {
		info_.addValue(QETInformation::ELMT_FORMULA_ID,
					   elmt_info.value(QETInformation::ELMT_FORMULA_ID), false);
	} else {
		info_.remove(QETInformation::ELMT_FORMULA_ID);
	}
	return info_;
}
/**
	@brief ElementInfoWidget::setupSchemeRow
	Add above the formula the list of the numberings of the project, the
	formula of the element being the one of the numbering picked there:
	no formula to type, a numbering to choose, and a button to open the
	numberings without leaving this window.
*/
void ElementInfoWidget::setupSchemeRow()
{
	ElementInfoPartWidget *formula = infoPartWidgetForKey(QETInformation::ELMT_FORMULA);
	if (!formula || !m_element || !m_element->diagram()) {
		return;
	}

		//A junction is never numbered: no numbering to choose, no formula to
		//show, and no number to freeze -- it carries no label, because a label
		//on it would name nothing (#1500). setupNumberRow() follows this row,
		//so it stays away too.
	if (m_element->linkType() == Element::Junction) {
		formula->setDisabled(true);
		return;
	}

	m_scheme_row = new QWidget(this);
	auto *layout = new QHBoxLayout(m_scheme_row);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(new QLabel(tr("Automatic numbering"), m_scheme_row));

	m_scheme_cb = new QComboBox(m_scheme_row);
	m_scheme_cb->setObjectName(QStringLiteral("m_scheme_cb"));
	m_scheme_cb->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	layout->addWidget(m_scheme_cb, 1);

	auto *open = new QPushButton(tr("…"), m_scheme_row);
	open->setToolTip(tr("Open the project's element numberings"));
	open->setMaximumWidth(32);
	layout->addWidget(open);

	ui->scroll_vlayout->insertWidget(ui->scroll_vlayout->indexOf(formula), m_scheme_row);

		//The formula is shown, not typed: it comes from the numbering
	formula->setDisabled(true);

	connect(m_scheme_cb, QOverload<int>::of(&QComboBox::activated),
			this, &ElementInfoWidget::schemeChosen);
	connect(m_scheme_cb, QOverload<int>::of(&QComboBox::activated),
			this, &ElementInfoWidget::updateNumberRow);
	connect(open, &QPushButton::clicked, this, &ElementInfoWidget::openSchemePage);
}

/**
	@brief ElementInfoWidget::setupFreezeRow
	Add below the label a check box which freezes it: a frozen label is
	not touched by the numbering of elements, and its number is not given
	to another element.
*/
void ElementInfoWidget::setupFreezeRow()
{
	ElementInfoPartWidget *label = infoPartWidgetForKey(QETInformation::ELMT_LABEL);
	if (!label || !m_element) {
		return;
	}
		//Nothing to freeze: a junction carries no label (#1500)
	if (m_element->linkType() == Element::Junction) {
		return;
	}
	m_freeze_cb = new QCheckBox(tr("Freeze name"), this);
	m_freeze_cb->setToolTip(tr("A frozen name is not changed by automatic numbering, and its "
							   "number is not given to another element."));
	ui->scroll_vlayout->insertWidget(ui->scroll_vlayout->indexOf(label) + 1, m_freeze_cb);
	connect(m_freeze_cb, &QCheckBox::toggled, this, &ElementInfoWidget::updateNumberRow);
}

/**
	@brief ElementInfoWidget::updateFreezeRow
	Freezing means something for a label a formula gives: the box can be
	ticked when there is one, and always unticked, so that a frozen
	element can be given back.
*/
void ElementInfoWidget::updateFreezeRow()
{
	ElementInfoPartWidget *formula = infoPartWidgetForKey(QETInformation::ELMT_FORMULA);
	if (!m_freeze_cb || !formula) {
		return;
	}
	m_freeze_cb->setEnabled(!formula->text().isEmpty() || m_freeze_cb->isChecked());
	updateNumberRow();
}

/**
	@brief ElementInfoWidget::watchTerminalLabelling
	Follow the terminal labelling of the project of the edited elements
*/
void ElementInfoWidget::watchTerminalLabelling()
{
	disconnect(m_labelling_connection);
	const Diagram *d = m_element ? m_element->diagram() : nullptr;
	if (d && d->project()) {
		m_labelling_connection = connect(
					d->project(), &QETProject::terminalLabellingChanged,
					this, &ElementInfoWidget::terminalLabellingChanged);
	}
}

/**
	@brief ElementInfoWidget::labelShownState
	@return what the "Show name" box must say of the edited elements
*/
Qt::CheckState ElementInfoWidget::labelShownState() const
{
	if (!isMultiEdit()) {
		return m_element && m_element->labelShown() ? Qt::Checked
													: Qt::Unchecked;
	}
	int shown = 0;
	int all = 0;
	for (const auto &element : m_elements) {
		if (element) {
			++all;
			if (element->labelShown()) ++shown;
		}
	}
	return shown == 0 ? Qt::Unchecked
					  : shown == all ? Qt::Checked : Qt::PartiallyChecked;
}

/**
	@brief ElementInfoWidget::terminalLabellingChanged
	The project draws the names of its terminals another way: the "Show
	name" box says what is drawn now. A choice not applied yet stays.
*/
void ElementInfoWidget::terminalLabellingChanged()
{
	if (!m_label_shown_cb || !m_element) {
		return;
	}
	const Qt::CheckState state = labelShownState();
	if (isMultiEdit()) {
		const bool chosen = m_label_shown_cb->checkState()
				!= m_multi_initial_checks.value(m_label_shown_cb);
		m_multi_initial_checks.insert(m_label_shown_cb, state);
		if (!chosen) {
			m_label_shown_cb->setTristate(state == Qt::PartiallyChecked);
			m_label_shown_cb->setCheckState(state);
		}
		return;
	}
	const bool chosen = m_label_shown_cb->isChecked() != m_label_shown_filled;
	m_label_shown_filled = state == Qt::Checked;
	if (!chosen) {
		m_label_shown_cb->setChecked(m_label_shown_filled);
	}
}

/**
	@brief ElementInfoWidget::setupLabelShownRow
	Add under the freeze box a check box which decides whether the name
	of this element is drawn on the sheet: the choice belongs to the
	placed element, not to the symbol, so everyone can decide for
	himself.
*/
void ElementInfoWidget::setupLabelShownRow()
{
		//The box means something for a terminal only, so it is drawn
		//for a terminal only - the same rule as the function separation
		//box just below it.
	if (!m_element || m_element->elementData().m_type != ElementData::Terminal) {
		return;
	}
	m_label_shown_cb = new QCheckBox(tr("Show name"), this);
	m_label_shown_cb->setObjectName(QStringLiteral("m_label_shown_cb"));
	m_label_shown_cb->setToolTip(tr("Untick to not draw the name of this element on the sheet: "
									"its data is kept, and a terminal keeps its number."));

	int row = ui->scroll_vlayout->indexOf(m_freeze_cb);
	if (row < 0) {
		ElementInfoPartWidget *label = infoPartWidgetForKey(QETInformation::ELMT_LABEL);
		row = label ? ui->scroll_vlayout->indexOf(label) : -1;
	}
	if (row >= 0) {
		ui->scroll_vlayout->insertWidget(row + 1, m_label_shown_cb);
	} else {
		ui->scroll_vlayout->addWidget(m_label_shown_cb);
	}
}

/**
	@brief ElementInfoWidget::setupClampingPointsRow
	Add, for a terminal, the field naming the clamping points of its
	terminal block that its connection points are (issue #2136): two
	symbols drawing one block on two folios share its clamping points out.
*/
void ElementInfoWidget::setupClampingPointsRow()
{
	if (!m_element
			|| m_element->elementData().m_type != ElementData::Terminal) {
		return;
	}
	auto *row_ = new QWidget(this);
	auto *layout_ = new QHBoxLayout(row_);
	layout_->setContentsMargins(0, 0, 0, 0);
	auto *label_ = new QLabel(tr("Clamping points:"), row_);
	m_clamping_points_le = new QLineEdit(row_);
	m_clamping_points_le->setObjectName(QStringLiteral("m_clamping_points_le"));
	m_clamping_points_le->setPlaceholderText(tr("1, 2, ... in pin order"));
	m_clamping_points_le->setToolTip(tr(
			"Which clamping points of the terminal block the connection points "
			"of this symbol are, in their order (top to bottom, then left to "
			"right): \"3,4\" or \"3-4\". Empty: the first is 1, the next 2, "
			"and so on. For one terminal block drawn on several folios."));
	m_clamping_points_le->setValidator(new QRegularExpressionValidator(
			QRegularExpression(QStringLiteral(
					"^\\s*(\\d+(\\s*-\\s*\\d+)?"
					"(\\s*,\\s*\\d+(\\s*-\\s*\\d+)?)*)?\\s*$")),
			m_clamping_points_le));
		//Text the field lets through but that names no clamping point
		//("4-3", "0") is not kept: the field shows what the symbol has
	connect(m_clamping_points_le, &QLineEdit::editingFinished, this, [this]() {
		const QString text_ = m_clamping_points_le->text().trimmed();
		if (m_element && !text_.isEmpty()
				&& RealTerminal::parseClampingPoints(text_).isEmpty()) {
			m_clamping_points_le->setText(m_element->elementInformations()
					.value(RealTerminal::clampingPointsInfoKey()).toString());
		}
	});
	label_->setBuddy(m_clamping_points_le);
	layout_->addWidget(label_);
	layout_->addWidget(m_clamping_points_le, 1);

	int row = m_label_shown_cb ? ui->scroll_vlayout->indexOf(m_label_shown_cb)
			: -1;
	if (row >= 0) {
		ui->scroll_vlayout->insertWidget(row + 1, row_);
	} else {
		ui->scroll_vlayout->addWidget(row_);
	}
}

/**
	@brief ElementInfoWidget::setupNumberRow
	Add under the numbering a list of the numbers the element may be given
	by hand: its own, then the free ones, each with the label it would give.
	For an element which follows a numbering whose numbers are one sequence.
*/
void ElementInfoWidget::setupNumberRow()
{
	if (!m_scheme_row || !m_element || !m_element->diagram()) {
		return;
	}
	m_number_row = new QWidget(this);
	auto *layout = new QHBoxLayout(m_number_row);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(new QLabel(tr("Number"), m_number_row));
	m_number_cb = new QComboBox(m_number_row);
	m_number_cb->setObjectName(QStringLiteral("m_number_cb"));
	m_number_cb->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	m_number_cb->setToolTip(tr("Only free numbers are offered: an element that must keep its real number "
							   "can get it back if nobody else has it."));
	layout->addWidget(m_number_cb, 1);
	ui->scroll_vlayout->insertWidget(ui->scroll_vlayout->indexOf(m_scheme_row) + 1, m_number_row);
	m_number_row->hide();
	connect(m_number_cb, QOverload<int>::of(&QComboBox::activated), this, &ElementInfoWidget::numberChosen);
}

/**
	@brief ElementInfoWidget::refreshNumberRow
	Fill the list of numbers: the element's own, then the free ones. Hidden
	when the element follows no numbering, or one whose numbers are not one
	sequence.
*/
void ElementInfoWidget::refreshNumberRow()
{
	if (!m_number_cb || !m_element || !m_element->diagram()) {
		return;
	}
	QETProject *project = m_element->diagram()->project();
	const QString title = followedScheme();
	const auto support = title.isEmpty()
			? ElementAutoNumSchemeCommand::NumberSupport()
			: ElementAutoNumSchemeCommand::numberSupport(project->elementAutoNum().value(title));

	const QSignalBlocker blocker(m_number_cb);
	m_number_cb->clear();
	m_number_current = -1;
	if (!support.supported) {
		m_number_row->hide();
		return;
	}
	if (const auto own = ElementAutoNumSchemeCommand::numberOf(support, m_element)) {
		m_number_current = *own;
		m_number_cb->addItem(tr("%1  (current)").arg(*own), *own);
	} else {
		m_number_cb->addItem(tr("— (unknown number)"), 0);
	}
	for (int n : ElementAutoNumSchemeCommand::freeNumbers(project, title, m_element)) {
		if (n == m_number_current) continue;
		m_number_cb->addItem(tr("%1  →  %2").arg(n).arg(
								 ElementAutoNumSchemeCommand::labelForNumber(project, title, m_element, n)), n);
	}
	m_number_cb->setCurrentIndex(0);
	m_number_row->show();
	updateNumberRow();
}

/**
	@brief ElementInfoWidget::updateNumberRow
	A number is chosen only for an element which keeps its numbering and
	whose name is not frozen.
*/
void ElementInfoWidget::updateNumberRow()
{
	if (!m_number_cb || !m_number_row || m_number_row->isHidden()) {
		return;
	}
	const bool keeps = chosenScheme() == followedScheme() && !chosenScheme().isEmpty();
	const bool frozen = m_freeze_cb ? m_freeze_cb->isChecked() : m_element->isFreezeLabel();
	m_number_cb->setEnabled(keeps && !frozen);
	m_number_cb->setToolTip(
				frozen ? tr("The name is frozen: unfreeze it to change its number.")
				: !keeps ? tr("The number can be chosen when the element keeps its numbering.")
				: tr("Only free numbers are offered: an element that must keep its real number "
					 "can get it back if nobody else has it."));
}

/**
	@brief ElementInfoWidget::numberChosen
	Show the label the number picked gives, in the field of the label.
*/
void ElementInfoWidget::numberChosen()
{
	ElementInfoPartWidget *label = infoPartWidgetForKey(QETInformation::ELMT_LABEL);
	if (!label || !m_element || !m_element->diagram()) {
		return;
	}
	const int number = m_number_cb->currentData().toInt();
	if (number <= 0 || number == m_number_current) {
		label->setText(m_element->elementInformations().value(QETInformation::ELMT_LABEL).toString());
		return;
	}
	label->setText(ElementAutoNumSchemeCommand::labelForNumber(
					   m_element->diagram()->project(), followedScheme(), m_element, number));
}

/**
	@brief ElementInfoWidget::followedScheme
	@return the title of the numbering the element follows, empty if none
*/
QString ElementInfoWidget::followedScheme() const
{
	if (!m_element || !m_element->diagram()) {
		return QString();
	}
	return m_element->diagram()->project()->elementAutoNumTitle(
				QUuid(m_element->elementInformations()
					  .value(QETInformation::ELMT_FORMULA_ID).toString()));
}

/**
	@brief ElementInfoWidget::chosenScheme
	@return the title of the numbering picked in the list, empty if the
	element is to follow none
*/
QString ElementInfoWidget::chosenScheme() const
{
	const QString data = m_scheme_cb ? m_scheme_cb->currentData().toString() : QString();
	return data == QLatin1String("\x01") ? QString() : data;
}

/**
	@brief ElementInfoWidget::refreshSchemeRow
	Fill the list with the numberings of the project and show the one the
	element follows. An element with a formula of its own, followed from
	no numbering, gets an entry for it, so that it is neither hidden nor
	lost by looking at it.
*/
void ElementInfoWidget::refreshSchemeRow()
{
	if (!m_scheme_cb || !m_element || !m_element->diagram()) {
		return;
	}
	QETProject *project = m_element->diagram()->project();

	const QSignalBlocker blocker(m_scheme_cb);
	m_scheme_cb->clear();
	m_scheme_cb->addItem(tr("None (name entered by hand)"), QString());

	QStringList titles(project->elementAutoNum().keys());
	titles.sort(Qt::CaseInsensitive);
	for (const QString &title : titles) {
		m_scheme_cb->addItem(title, title);
	}

	const QString followed = followedScheme();
	if (!followed.isEmpty()) {
		m_scheme_cb->setCurrentIndex(m_scheme_cb->findData(followed));
		m_scheme_index = m_scheme_cb->currentIndex();
		return;
	}

	const QString formula = m_element->elementInformations()
			.value(QETInformation::ELMT_FORMULA).toString();
	if (!formula.isEmpty()) {
			//Same data as "none" would clash: the entry is for display only
		m_scheme_cb->insertItem(1, tr("Custom formula: %1").arg(formula), QStringLiteral("\x01"));
		m_scheme_cb->setCurrentIndex(1);
	}
	m_scheme_index = m_scheme_cb->currentIndex();
}

/**
	@brief ElementInfoWidget::schemeChosen
	The user picked an entry of the list.

	The formula shown is the one of the numbering picked; the label is
	typed only when there is no formula. Leaving a numbering, or the
	element's own formula, for "none" also empties the label: what stays
	would pass for a number the numbering gave, and could be given again
	to another element. Going back to what the element has at present
	gives its label back.

	An element whose label is frozen is changed only if the user agrees.
*/
void ElementInfoWidget::schemeChosen()
{
	ElementInfoPartWidget *formula = infoPartWidgetForKey(QETInformation::ELMT_FORMULA);
	ElementInfoPartWidget *label = infoPartWidgetForKey(QETInformation::ELMT_LABEL);
	if (!formula || !label || !m_element || !m_element->diagram()) {
		return;
	}

	const DiagramContext info = m_element->elementInformations();
	const QString own_formula = info.value(QETInformation::ELMT_FORMULA).toString();
	const bool own_entry = m_scheme_cb->currentData().toString() == QLatin1String("\x01");
	const QString chosen = chosenScheme();
	const bool unchanged = own_entry
			|| (!chosen.isEmpty() && chosen == followedScheme())
			|| (chosen.isEmpty() && own_formula.isEmpty());

	const bool frozen_now = m_freeze_cb ? m_freeze_cb->isChecked() : m_element->isFreezeLabel();
	if (!unchanged && frozen_now)
	{
		const auto answer = QET::QetMessageBox::question(
					this,
					tr("Frozen name"),
					tr("This element's name is frozen.\n"
					   "Changing its numbering will replace or erase it.\n"
					   "\n"
					   "Continue?"),
					QMessageBox::Yes | QMessageBox::No,
					QMessageBox::No);
		if (answer != QMessageBox::Yes) {
			m_scheme_cb->setCurrentIndex(m_scheme_index);
			return;
		}
	}
	m_scheme_index = m_scheme_cb->currentIndex();
		//The user agreed: the element is no longer protected
	if (!unchanged && m_freeze_cb) {
		m_freeze_cb->setChecked(false);
	}

		//Setting the fields one by one must not apply each step
	const bool live = m_live_edit;
	if (live) disableLiveEdit();

	if (unchanged) {
		formula->setText(own_formula);
		label->setText(info.value(QETInformation::ELMT_LABEL).toString());
	} else if (chosen.isEmpty()) {
		formula->setText(QString());
		if (!own_formula.isEmpty()) {
			label->setText(QString());
		}
	} else {
		formula->setText(m_element->diagram()->project()->elementAutoNumFormula(chosen));
	}
	updateFreezeRow();

	if (live) {
		enableLiveEdit();
		apply();
	}
}

/**
	@brief ElementInfoWidget::openSchemePage
	Open the numberings of the project, on the one of elements, then show
	again the list, which may have changed.
*/
void ElementInfoWidget::openSchemePage()
{
	if (!m_element || !m_element->diagram()) {
		return;
	}
	const QString before = chosenScheme();

	ProjectPropertiesDialog ppd(m_element->diagram()->project(), this);
	ppd.setCurrentPage(ProjectPropertiesDialog::Autonum);
	ppd.changeToElement();
	ppd.exec();

	refreshSchemeRow();
	const int index = m_scheme_cb->findData(before);
	if (index >= 0) {
		m_scheme_cb->setCurrentIndex(index);
	}
}

/**
	@brief ElementInfoWidget::firstActivated
	Slot activated when this widget is show.
	Set the focus to the first line edit provided by this widget
*/
void ElementInfoWidget::firstActivated()
{
	if (!m_eipw_list.isEmpty()) {
		m_eipw_list.first()->setFocusTolineEdit();
	}
}

/**
	@brief ElementInfoWidget::elementInfoChange
	This slot is called when m_element::elementInformation change.
*/
void ElementInfoWidget::elementInfoChange()
{
	auto elmt_info = m_element->elementInformations();
	auto current_info = currentInfo();

		//If both info have a formula, we remove the label
		//value before compare the equality, because the
		//label of the information returned by the element
		//can be different of the current label because
		//updated by the element to reflect the actual
		//displayed label according the current formula.
	if (current_info.contains(QETInformation::ELMT_FORMULA) &&
		elmt_info.contains(QETInformation::ELMT_FORMULA))
	{
		elmt_info.remove(QETInformation::ELMT_LABEL);
		current_info.remove((QETInformation::ELMT_LABEL ));
	}

		//currentInfo() leaves a box nobody clicked out: an undo or a
		//redo may have changed what it must say
	const bool box_is_right = !m_label_shown_cb
			|| m_label_shown_cb->isChecked() == m_element->labelShown();

	if (current_info != elmt_info || !box_is_right) {
		updateUi();
	} else if (m_label_shown_cb) {
			//The choice is stored: from now on the box is as filled
		m_label_shown_filled = m_label_shown_cb->isChecked();
	}
}
