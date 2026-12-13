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
#include "elementdialog.h"

#include "ElementsCollection/elementcollectionitem.h"
#include "ElementsCollection/elementscollectionmodel.h"
#include "ElementsCollection/elementstreeview.h"
#include "qet.h"
#include "qetapp.h"
#include "qetmessagebox.h"
#include "qfilenameedit.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QTreeView>
#include <QVBoxLayout>

/**
	@brief ElementDialog::ElementDialog
	@param mode
	@param parent
*/
ElementDialog::ElementDialog(uint mode, QWidget *parent) :
	QDialog(parent),
	m_mode(mode)
{
	setUpWidget();
	setUpConnection();
	QET::trackDialogGeometry(this);
}

/**
	@brief ElementDialog::setUpWidget
	Build and setup the widgets of this dialog
*/
void ElementDialog::setUpWidget()
{
	setWindowModality(Qt::WindowModal);
#ifdef Q_OS_MACOS
	setWindowFlags(Qt::Sheet);
#endif

	QVBoxLayout *layout = new QVBoxLayout(this);

	QString title_, label_;
	switch (m_mode)
	{
		case OpenElement:
			title_ = tr("Open an element", "dialog title");
			label_ = tr("Choose the element you wish to open.", "dialog content");
			break;
		case SaveElement:
			title_ = tr("Save an element", "dialog title");
			label_ = tr("Choose the element you wish to save your definition into.", "dialog content");
			break;
		case OpenCategory:
			title_ = tr("Open a category", "dialog title");
			label_ = tr("Choose a category.", "dialog content");
			break;
		case SaveCategory:
			title_ = tr("Save a category", "dialog title");
			label_ = tr("Choose a category.", "dialog content");
			break;
		case SaveTemplate:
			title_ = tr("Save a template", "dialog title");
			label_ = tr("Select the location where you want to save your template.", "dialog content");
			break;
		default:
			title_ = tr("Title");
			label_ = tr("Label");
			break;
	}
	setWindowTitle(title_);

	layout->addWidget(new QLabel(label_));


	m_tree_view = new ElementsTreeView(this);

	m_model = new ElementsCollectionModel(m_tree_view);

	QList <QETProject *> prjs;
	foreach(QETProject *prj, QETApp::registeredProjects())
			prjs.append(prj);

	if (m_mode == OpenElement) {
		m_model->loadCollections(true, true, true, prjs);
	} else if (m_mode == SaveTemplate) {
		// Load only the templates/macros collection for the template save dialog
		m_model->loadMacrosCollection();
	} else {
		m_model->loadCollections(false, true, true, prjs);
	}

	m_tree_view->setModel(m_model);
	m_tree_view->setHeaderHidden(true);

		//The same search as the collections panel's tree: what does not
		//match is hidden, what does is shown with its folders open.
	m_search_field = new QLineEdit(this);
	m_search_field->setPlaceholderText(tr("Search..."));
	m_search_field->setClearButtonEnabled(true);
	m_search_timer.setInterval(300);
	m_search_timer.setSingleShot(true);
	layout->addWidget(m_search_field);
		//Only shown when symbols are replaced, see setFit()
	m_fit_cb = new QCheckBox(tr("Only symbols that fit"), this);
	m_fit_cb->setToolTip(tr("Offer only symbols of the same kind: a terminal "
				"for a terminal, a coil for a coil, a contact for a "
				"contact..."));
	m_fit_cb->hide();
	layout->addWidget(m_fit_cb);
	layout->addWidget(m_tree_view);

	m_buttons_box = new QDialogButtonBox(this);

	if (m_mode == SaveCategory || m_mode == SaveElement || m_mode == SaveTemplate)
	{
		m_buttons_box->setStandardButtons(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
		m_buttons_box->button(QDialogButtonBox::Save)->setDisabled(true);

		m_text_field = new QFileNameEdit();
		m_text_field->setDisabled(true);

		if (m_mode == SaveCategory) {
			m_text_field->setPlaceholderText(tr("Name the new folder"));
		} else if (m_mode == SaveTemplate) {
			m_text_field->setPlaceholderText(tr("Name of the new template"));
		} else {
			// This is the element's file name, not its display name: the field
			// only accepts file-name characters (QFileNameEdit). The visible
			// element name is edited separately in the element properties.
			m_text_field->setPlaceholderText(
				tr("Element file name",
				   "placeholder: the element's file name, not its display name"));
			m_text_field->setToolTip(
				tr("The element's file name: digits, lowercase letters, '-', "
				   "'_' and '.' only.\n"
				   "The element's display name is edited separately in the "
				   "element properties.",
				   "tooltip for the element file-name field"));
		}

		layout->addWidget(m_text_field);
	}
	else
	{
		m_buttons_box->setStandardButtons(QDialogButtonBox::Open | QDialogButtonBox::Cancel);
		m_buttons_box->button(QDialogButtonBox::Open)->setDisabled(true);
			//Enter in the search field opens what it picked
		m_buttons_box->button(QDialogButtonBox::Open)->setDefault(true);
	}

	layout->addWidget(m_buttons_box);
}

/**
	@brief ElementDialog::setUpConnection
	Setup connection of this dialog
*/
void ElementDialog::setUpConnection()
{
	connect(m_tree_view, &QTreeView::clicked, this, &ElementDialog::indexClicked);
		//Arrow keys pick as a click does, so a search can be followed
		//by Down and Enter.
	connect(m_tree_view->selectionModel(), &QItemSelectionModel::currentChanged,
		this, [this](const QModelIndex &index) {
			if (index.isValid())
				indexClicked(index);
		});
	connect(m_search_field, &QLineEdit::textEdited,
		this, [this]() { m_search_timer.start(); });
	connect(&m_search_timer, &QTimer::timeout, this, &ElementDialog::filterTree);
		//The collection's search data arrives while it loads: search again
		//once it is all there.
	connect(m_model, &ElementsCollectionModel::loadingFinished,
		this, [this]() {
			if (!m_search_field->text().isEmpty() || fitOn())
				filterTree();
		});
	connect(m_fit_cb, &QCheckBox::toggled, this, [this](bool on) {
		QSettings().setValue(QStringLiteral("elementdialog/only_fitting_symbols"), on);
		filterTree();
	});
	auto *to_tree = new QShortcut(QKeySequence(Qt::Key_Down), m_search_field);
	to_tree->setContext(Qt::WidgetShortcut);
	connect(to_tree, &QShortcut::activated, m_tree_view,
		[this]() { m_tree_view->setFocus(); });
	connect(m_buttons_box, &QDialogButtonBox::accepted, this, &ElementDialog::checkAccept);
	connect(m_buttons_box, &QDialogButtonBox::rejected, this, &QDialog::reject);

	if (m_text_field) { connect(m_text_field, &QFileNameEdit::textChanged, this, &ElementDialog::checkCurrentLocation); }
}

/**
	@brief ElementDialog::indexClicked
	@param index
*/
void ElementDialog::indexClicked(const QModelIndex &index)
{
	ElementCollectionItem *eci = static_cast<ElementCollectionItem*> (m_model->itemFromIndex(index));
	m_location = ElementsLocation(eci->collectionPath());
	checkCurrentLocation();
}

/**
	@brief ElementDialog::hideRows
	Hide or show every row under @a parent, at every depth.
*/
void ElementDialog::hideRows(const QModelIndex &parent, bool hide)
{
	for (int row = 0 ; row < m_model->rowCount(parent) ; ++row) {
		m_tree_view->setRowHidden(row, parent, hide);
		hideRows(m_model->index(row, 0, parent), hide);
	}
}

/**
	@brief ElementDialog::setFit
	Offer the "Only symbols that fit" choice, for a symbol that replaces
	others. Whether it is on is remembered; off, the first time.
*/
void ElementDialog::setFit(const Fit &fit)
{
	m_fit = fit;
	m_fit_cb->show();
	const QSignalBlocker blocker(m_fit_cb);
	m_fit_cb->setChecked(QSettings().value(
		QStringLiteral("elementdialog/only_fitting_symbols"), false).toBool());
	if (fitOn())
		filterTree();
}

/**
	@brief ElementDialog::fitOn
	@return true when only the symbols that fit are offered
*/
bool ElementDialog::fitOn() const
{
		//isHidden(), not isVisible(): true also before the dialog shows
	return m_fit_cb && !m_fit_cb->isHidden() && m_fit_cb->isChecked();
}

/**
	@brief ElementDialog::fits
	@return true if the element at @a index is of the kind setFit()
	asked for
*/
bool ElementDialog::fits(const QModelIndex &index) const
{
	const QString kind = index.data(ElementCollectionItem::LinkTypeRole).toString();
	if (kind.isEmpty())
		return false; //Not read yet: filterTree() runs again once it is
	return m_fit.link_type.isEmpty() || kind == m_fit.link_type;
}

/**
	@brief ElementDialog::addElements
	Append every element under @a parent, at every depth, to @a list.
*/
void ElementDialog::addElements(const QModelIndex &parent, QModelIndexList &list) const
{
	for (int row = 0 ; row < m_model->rowCount(parent) ; ++row) {
		const QModelIndex index = m_model->index(row, 0, parent);
		auto *eci = static_cast<ElementCollectionItem *>(m_model->itemFromIndex(index));
		if (eci && eci->isElement())
			list << index;
		addElements(index, list);
	}
}

/**
	@brief ElementDialog::filterTree
	Show only what matches the search field, as the collections panel's
	tree search does: from three letters on, "+" between several words.
	With "Only symbols that fit" on, only those symbols are shown, with or
	without a search. When opening, the first symbol a search finds is
	picked, so Enter opens it. With neither, the whole collection shows.
*/
void ElementDialog::filterTree()
{
	const QString text = m_search_field->text().trimmed();
	const bool searching = text.size() >= 3;
	const bool fit = fitOn();
	if (!searching && !fit) {
		if (!text.isEmpty())
			return; //One or two letters: wait for the third
		hideRows(QModelIndex(), false);
		m_tree_view->collapseAll();
		if (m_tree_view->currentIndex().isValid())
			m_tree_view->scrollTo(m_tree_view->currentIndex());
		return;
	}

	QModelIndexList candidates;
	if (searching) {
		for (const QString &term : text.split(QLatin1Char('+'), Qt::SkipEmptyParts))
			candidates << m_model->match(m_model->index(0, 0),
				ElementCollectionItem::SearchRole, QVariant(term.trimmed()), -1,
				Qt::MatchContains | Qt::MatchRecursive);
	} else {
		addElements(QModelIndex(), candidates);
	}

	hideRows(QModelIndex(), true);
	QModelIndex first_element;
	for (const QModelIndex &index : std::as_const(candidates))
	{
		auto *eci = static_cast<ElementCollectionItem *>(m_model->itemFromIndex(index));
		const bool element = eci && eci->isElement();
			//A folder found by its name says nothing about what fits
		if (fit && (!element || !fits(index)))
			continue;
		for (QModelIndex i = index ; i.isValid() ; i = i.parent()) {
			m_tree_view->setRowHidden(i.row(), i.parent(), false);
			if (i != index)
				m_tree_view->expand(i);
		}
		if (!first_element.isValid() && element)
			first_element = index;
	}

	if (searching && m_mode == OpenElement && first_element.isValid()) {
		m_tree_view->setCurrentIndex(first_element);
		m_tree_view->scrollTo(first_element);
	}
}

/**
	@brief ElementDialog::checkCurrentLocation
	Update this dialog according to the current selected location and the current mode
*/
void ElementDialog::checkCurrentLocation()
{
	if (m_mode == OpenElement) {
		m_buttons_box->button(QDialogButtonBox::Open)->setEnabled(m_location.isElement() && m_location.exist());
	}
	else if (m_mode == SaveElement || m_mode == SaveTemplate)
	{
		m_buttons_box->button(QDialogButtonBox::Save)->setDisabled(true);

		//Location doesn't exist
		if (!m_location.exist()) { return; }

		// Accept .elmt for elements, and .qetmak for templates
		bool is_valid_file = m_location.isElement() || (m_mode == SaveTemplate && m_location.path().endsWith(".qetmak"));

		if (is_valid_file)
		{
			m_text_field->setDisabled(true);
			m_buttons_box->button(QDialogButtonBox::Save)->setEnabled(true);
		}
		else if (m_location.isDirectory())
		{
			m_text_field->setEnabled(true);

			if (m_text_field->text().isEmpty()) { return; }

			//Only enable save button if the location at path doesn't exist.
			QString new_path = m_text_field->text();
			QString extension = (m_mode == SaveTemplate) ? ".qetmak" : ".elmt";
			if (!new_path.endsWith(extension)) new_path += extension;

			ElementsLocation loc = m_location;
			loc.addToPath(new_path);

			m_buttons_box->button(QDialogButtonBox::Save)->setDisabled(loc.exist() ? true : false);
		}
	}
}

void ElementDialog::checkAccept()
{
	ElementsLocation loc = location();

	if (m_mode == OpenElement)
	{
		if (loc.isElement() && loc.exist()) {accept();}
		if (!loc.exist())
		{
			QET::QetMessageBox::critical(this,
										 tr("Non-existent selection", "message box title"),
										 tr("The selection does not exist.", "message box content"));
			return;
		}
		else if (!loc.isElement())
		{
			QET::QetMessageBox::critical(this,
										 tr("Wrong selection", "message box title"),
										 tr("The selection is not an element.", "message box content"));
			return;
		}
	}
	else if (m_mode == SaveElement || m_mode == SaveTemplate)
	{
		bool is_valid_file = loc.isElement() || (m_mode == SaveTemplate && loc.path().endsWith(".qetmak"));

		if (is_valid_file)
		{
			if (loc.exist())
			{
				QString msgTitle = (m_mode == SaveTemplate) ? tr("Overwrite the template?", "message box title") : tr("Overwrite the element?", "message box title");
				QString msgContent = (m_mode == SaveTemplate) ? tr("The template already exists. Do you want to overwrite it?", "message box content") : tr("The element already exists. Do you want to overwrite it?", "message box content");
				QMessageBox::StandardButton answer = QET::QetMessageBox::question(this,
																				  msgTitle,
																				  msgContent,
																				  QMessageBox::Yes | QMessageBox::No,
																				  QMessageBox::No);
				if (answer == QMessageBox::Yes) {accept();}
				else {return;}
			}
			else {accept();}
		}
		else
		{
			QET::QetMessageBox::critical(this,
										 tr("Wrong selection", "message box title"),
										 tr("You must select an element or category with a name for the element.", "message box content"));
			return;
		}
	}
}

/**
	@brief ElementDialog::location
	@return The selected location or a null location if user has selected nothing
	or selection isn't compatible with the current mode
*/
ElementsLocation ElementDialog::location() const
{
	if (m_mode == OpenElement)
	{
		if (m_location.isElement()) { return m_location; }
		else {return ElementsLocation(); }
	}

	else if (m_mode == SaveElement || m_mode == SaveTemplate)
	{
		//Current selected location is element or template, we return this location
		bool is_valid_file = m_location.isElement() || (m_mode == SaveTemplate && m_location.path().endsWith(".qetmak"));
		if (is_valid_file) { return m_location; }

		//Current selected location is directory, we return a location at path :
		//m_location->collectionPath + m_text_field->text
		else if (m_location.isDirectory())
		{
			QString new_path = m_text_field->text();
			if (new_path.isEmpty()) { return ElementsLocation(); }

			QString extension = (m_mode == SaveTemplate) ? ".qetmak" : ".elmt";
			if (!new_path.endsWith(extension)) { new_path += extension; }

			ElementsLocation loc = m_location;
			loc.addToPath(new_path);
			return loc;
		}
	}

	return ElementsLocation();
}

/**
	@brief ElementDialog::getOpenElementLocation
	Display a dialog for open an element through her location
	@param parentWidget
	@return The location of the selected element
*/
ElementsLocation ElementDialog::getOpenElementLocation(QWidget *parentWidget) {
	return(ElementDialog::execConfiguredDialog(ElementDialog::OpenElement, parentWidget));
}

/**
	@brief ElementDialog::getSaveElementLocation
	Display a dialog that allow to user to select an element (existing or not) who he want to save
	@param parentWidget
	@return The location where the element must be save
*/
ElementsLocation ElementDialog::getSaveElementLocation(QWidget *parentWidget) {
	return(ElementDialog::execConfiguredDialog(ElementDialog::SaveElement, parentWidget));
}

/**
	@brief ElementDialog::getReplacementLocation
	Display a dialog to pick the symbol that replaces others, which can
	offer only the symbols that @a fit
	@param fit
	@param parentWidget
	@return The location of the selected element
*/
ElementsLocation ElementDialog::getReplacementLocation(const Fit &fit,
						       QWidget *parentWidget)
{
	ElementDialog dialog(ElementDialog::OpenElement, parentWidget);
	dialog.setFit(fit);
	dialog.exec();
	return dialog.location();
}

/**
 * @brief ElementDialog::getSaveTemplateLocation
 * Display a dialog that allow to user to select a location for saving a template
 * @param parentWidget
 * @return The location where the template must be save
 */
ElementsLocation ElementDialog::getSaveTemplateLocation(QWidget *parentWidget) {
	return(ElementDialog::execConfiguredDialog(ElementDialog::SaveTemplate, parentWidget));
}

/**
	@brief ElementDialog::execConfiguredDialog
	launch a dialog with the chosen mode
	@param mode : mode of the dialog
	@param parentWidget : parent widget of the dialog
	@return the chosen location
*/
ElementsLocation ElementDialog::execConfiguredDialog(int mode, QWidget *parentWidget)
{
	ElementDialog *element_dialog = new ElementDialog(mode, parentWidget);
	element_dialog->exec();
	ElementsLocation location = element_dialog->location();
	delete element_dialog;
	return(location);
}
