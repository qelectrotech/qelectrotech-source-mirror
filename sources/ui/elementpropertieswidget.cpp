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
#include "elementpropertieswidget.h"
#include "potentialsourceswidget.h"

#include <diagram.h>
#include <diagramposition.h>
#include <drawinglayers/drawinglayers.h>
#include <qetapp.h>
#include <qetproject.h>
#include <undocommand/changeelementinformationcommand.h>
#include <undocommand/drawinglayerscommand.h>
#include <undocommand/freezeelementlabelcommand.h>
#include <QComboBox>
#include <QSettings>
#include <qetgraphicsitem/dynamicelementtextitem.h>
#include <qetgraphicsitem/element.h>
#include <qetgraphicsitem/elementtextitemgroup.h>
#include <qetgraphicsitem/masterelement.h>
#include <qeticons.h>
#include "dynamicelementtextitemeditor.h"
#include "elementarticleswidget.h"
#include "elementinfowidget.h"
#include "elementterminalswidget.h"
#include "terminalpropertieswidget.h"
#include "linksingleelementwidget.h"
#include "masterpropertieswidget.h"
#include "plclinkwidget.h"
#include "dockfit.h"

#include <dataBase/qetdbfile.h>

#include <QCheckBox>
#include <QDateTime>
#include <QFileInfo>
#include <QClipboard>
#include <QGuiApplication>
#include <QLabel>
#include <QLocale>
#include <QUndoStack>
#include <QVBoxLayout>

namespace {
	//The tab last picked in the selection properties panel
QString s_live_tab;
}

/**
	@brief ElementPropertiesWidget::ElementPropertiesWidget
	Default constructor
	@param elmt
	@param parent
*/
ElementPropertiesWidget::ElementPropertiesWidget(Element *elmt,
						 QWidget *parent) :
	AbstractElementPropertiesEditorWidget (parent),
	m_diagram (elmt->diagram()),
	m_tab (nullptr),
	m_general_widget(nullptr)
{
	buildGui();
	setElement(elmt);
}

ElementPropertiesWidget::ElementPropertiesWidget(const QList<Element *> &elements,
						 QWidget *parent) :
	AbstractElementPropertiesEditorWidget(parent),
	m_diagram(nullptr),
	m_tab(nullptr),
	m_general_widget(nullptr)
{
	buildGui();
	setElements(elements);
}

/**
	@brief ElementPropertiesWidget::ElementPropertiesWidget
	Same as default constructor, the edited element,
	is the parent element of text.
	The only difference with default constructor,
	is that the current tab is the tab for dynamic texts,
	and the item in the tree that represent text is expanded and selected.
	@param text
	@param parent
*/
ElementPropertiesWidget::ElementPropertiesWidget(DynamicElementTextItem *text,
						 QWidget *parent) :
	AbstractElementPropertiesEditorWidget (parent),
	m_tab (nullptr),
	m_general_widget(nullptr)
{
	if(text->parentElement())
	{
		m_diagram = text->parentElement()->diagram();
		buildGui();
		setDynamicText(text);
	}
}

/**
	@brief ElementPropertiesWidget::ElementPropertiesWidget
	Same as default constructor, the edited element,
	is the parent element of group.
	The only difference with default constructor,
	is that the current tab is the tab for dynamic texts,
	and the item in the tree that represent group is expanded and selected.
	@param group
	@param parent
*/
ElementPropertiesWidget::ElementPropertiesWidget(ElementTextItemGroup *group,
						 QWidget *parent) :
	AbstractElementPropertiesEditorWidget (parent),
	m_tab (nullptr),
	m_general_widget(nullptr)
{
	if(group->parentItem() && group->parentItem()->type() == Element::Type)
	{
		Element *elmt = static_cast<Element *>(group->parentItem());
		m_diagram = elmt->diagram();
		buildGui();
		setTextsGroup(group);
	}
}

/**
	@brief ElementPropertiesWidget::setElement
	Set element to be the edited element
	@param element
*/
void ElementPropertiesWidget::setElement(Element *element)
{
	if (m_element == element && m_elements.isEmpty()) return;
	m_elements.clear();
	Element *previous_element = m_element;
	m_element = element;
	m_diagram = m_element ? m_element->diagram() : nullptr;

	if (previous_element)
	{
			//If previous element is same type as new element we just call setElement for each editor
		if(previous_element->linkType() == m_element->linkType())
		{
			bool chained_changed = false;
			if (m_element->linkType() & Element::AllReport) {
				bool prev_chained = previous_element->diagram() && previous_element->diagram()->project() && previous_element->diagram()->project()->chainedReports();
				bool new_chained = m_element->diagram() && m_element->diagram()->project() && m_element->diagram()->project()->chainedReports();
				chained_changed = (prev_chained != new_chained);
			}
			if (!chained_changed) {
				foreach (AbstractElementPropertiesEditorWidget *aepew, m_list_editor)
				{
					aepew->setElement(m_element);
					addGeneralWidget();
				}
				return;
			}
		}
	}
	updateUi();
}

void ElementPropertiesWidget::setElements(const QList<Element *> &elements)
{
	m_elements.clear();
	for (Element *el : elements) {
		if (el && el->diagram() && !el->diagram()->isReadOnly()) {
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
	m_diagram = m_element ? m_element->diagram() : nullptr;
	updateUi();
}

/**
	@brief ElementPropertiesWidget::setDynamicText
	convenience function:
	same as call : ElementPropertiesWidget::setElement,
	with parameter the parent element of text.
	Set the dynamics text tab as current tab,
	expand and select the item that represent text
	@param text
*/
void ElementPropertiesWidget::setDynamicText(DynamicElementTextItem *text)
{
	if(text->parentElement())
	{
		setElement(text->parentElement());
		for(AbstractElementPropertiesEditorWidget *aepew : m_list_editor)
		{
			if (QString(aepew->metaObject()->className()) == "DynamicElementTextItemEditor")
			{
				DynamicElementTextItemEditor *detie = static_cast<DynamicElementTextItemEditor *>(aepew);
				m_tab->setCurrentWidget(detie);
				m_text_tab_wanted = true;
				detie->setCurrentText(text);
			}
		}
	}
}

/**
	@brief ElementPropertiesWidget::setTextsGroup
	Convenience function :
	same as call : ElementPropertiesWidget::setElement,
	with parameter the parent element of group.
	Set the dynamics text tab as current tab,
	expand and select the item that represent group
	@param group
*/
void ElementPropertiesWidget::setTextsGroup(ElementTextItemGroup *group)
{
	if(group->parentItem() && group->parentItem()->type() == Element::Type)
	{
		setElement(static_cast<Element *>(group->parentItem()));
		for(AbstractElementPropertiesEditorWidget *aepew : m_list_editor)
		{
			if (QString(aepew->metaObject()->className()) == "DynamicElementTextItemEditor")
			{
				DynamicElementTextItemEditor *detie = static_cast<DynamicElementTextItemEditor *>(aepew);
				m_tab->setCurrentWidget(detie);
				m_text_tab_wanted = true;
				detie->setCurrentGroup(group);
			}
		}
	}
}

namespace {
	const QString kMixedLayerSentinel = QStringLiteral("__qet_mixed_layer__");

	class SetElementsMovableCommand : public QUndoCommand
	{
	public:
		SetElementsMovableCommand(const QList<QPair<QPointer<Element>, bool>> &changes,
								  bool new_movable,
								  QUndoCommand *parent = nullptr) :
			QUndoCommand(QObject::tr("Lock or unlock element position"), parent),
			m_changes(changes),
			m_new_movable(new_movable)
		{}

		void redo() override
		{
			for (const auto &entry : std::as_const(m_changes)) {
				if (entry.first) {
					entry.first->setMovable(m_new_movable);
				}
			}
		}

		void undo() override
		{
			for (const auto &entry : std::as_const(m_changes)) {
				if (entry.first) {
					entry.first->setMovable(entry.second);
				}
			}
		}

	private:
		QList<QPair<QPointer<Element>, bool>> m_changes;
		bool m_new_movable = true;
	};
}

/**
	@brief ElementPropertiesWidget::apply
	Apply the new properties by pushing an undo command
	to the parent project's undo stack of element
*/
void ElementPropertiesWidget::apply()
{
	if (isMultiEdit())
	{
		QList<Element *> alive;
		for (const auto &ptr : std::as_const(m_elements)) {
			if (ptr && ptr->diagram() && !ptr->diagram()->isReadOnly()) {
				alive << ptr.data();
			}
		}
		if (alive.isEmpty()) {
			return;
		}

		QHash<Element *, DiagramContext> contexts;
		for (Element *el : std::as_const(alive)) {
			contexts.insert(el, el->elementInformations());
		}
		QList<QPair<Element *, bool>> freeze_changes;
		QList<QUndoCommand *> extra_undos;

		for (AbstractElementPropertiesEditorWidget *aepew : std::as_const(m_list_editor))
		{
			if (auto *info_w = qobject_cast<ElementInfoWidget *>(aepew)) {
				info_w->applyMultiChanges(contexts, &freeze_changes);
			} else if (auto *art_w = qobject_cast<ElementArticlesWidget *>(aepew)) {
				art_w->applyMultiChanges(contexts);
			} else if (auto *term_w = qobject_cast<ElementTerminalsWidget *>(aepew)) {
				extra_undos << term_w->associatedUndos();
				term_w->applyMultiChanges(contexts);
			} else if (auto *txt_w = qobject_cast<DynamicElementTextItemEditor *>(aepew)) {
				extra_undos << txt_w->associatedUndos();
			}
		}

		QMap<QPointer<Element>, QPair<DiagramContext, DiagramContext>> info_changes;
		for (Element *el : std::as_const(alive)) {
			const DiagramContext old_ctx = el->elementInformations();
			const DiagramContext &new_ctx = contexts[el];
			if (old_ctx != new_ctx) {
				info_changes.insert(QPointer<Element>(el), qMakePair(old_ctx, new_ctx));
			}
		}

		// Layer changes from General tab
		QHash<QGraphicsObject *, QString> layer_items;
		QETProject *project = alive.first()->diagram()->project();
		if (m_multi_layer_cb && m_multi_layer_touched && project) {
			const QString chosen_layer = m_multi_layer_cb->currentData().toString();
			if (chosen_layer != kMixedLayerSentinel) {
				for (Element *el : std::as_const(alive)) {
					if (el->layer() != chosen_layer) {
						layer_items.insert(el, chosen_layer);
					}
				}
			}
		}

		// Lock Position changes from General tab
		QList<QPair<QPointer<Element>, bool>> movable_changes;
		bool new_movable = true;
		if (m_multi_lock_cb && m_multi_lock_touched
			&& m_multi_lock_cb->checkState() != Qt::PartiallyChecked)
		{
			new_movable = !m_multi_lock_cb->isChecked();
			for (Element *el : std::as_const(alive)) {
				if (el->isMovable() != new_movable) {
					movable_changes.append(qMakePair(QPointer<Element>(el), el->isMovable()));
				}
			}
		}

		if (!info_changes.isEmpty() || !freeze_changes.isEmpty()
			|| !extra_undos.isEmpty() || !layer_items.isEmpty()
			|| !movable_changes.isEmpty())
		{
			QUndoStack &stack = alive.first()->diagram()->undoStack();
			stack.beginMacro(tr("Edit properties of %n element(s)", "", alive.size()));
			if (!info_changes.isEmpty()) {
				stack.push(new ChangeElementInformationCommand(info_changes));
			}
			for (const auto &fc : std::as_const(freeze_changes)) {
				stack.push(new FreezeElementLabelCommand(fc.first, fc.first->isFreezeLabel(), fc.second, nullptr));
			}
			for (QUndoCommand *u : std::as_const(extra_undos)) {
				stack.push(u);
			}
			if (!layer_items.isEmpty() && project) {
				stack.push(new DrawingLayersCommand(project, project->drawingLayers(), layer_items));
			}
			if (!movable_changes.isEmpty()) {
				stack.push(new SetElementsMovableCommand(movable_changes, new_movable));
			}
			stack.endMacro();
		}

		m_multi_layer_touched = false;
		m_multi_lock_touched = false;
		for (PropertiesEditorWidget *pew : std::as_const(m_list_editor)) {
			pew->updateUi();
		}
		return;
	}

	QUndoStack &stack = m_element->diagram()->undoStack();
	bool macro_started = false;

		//Evaluate and push each editor's undo sequentially so editors sharing
		//m_element->elementInformations() (Information and Articles) merge cleanly.
	for (PropertiesEditorWidget *pew : std::as_const(m_list_editor))
	{
		if (QUndoCommand *undo = pew->associatedUndo())
		{
			if (!macro_started)
			{
				stack.beginMacro(undo->text());
				macro_started = true;
			}
			stack.push(undo);
		}
	}

	if (macro_started)
		stack.endMacro();

	foreach(PropertiesEditorWidget *pew, m_list_editor)
		pew->updateUi();
}

/**
	@brief ElementPropertiesWidget::reset
	Reset the edited properties
*/
void ElementPropertiesWidget::reset()
{
	foreach (PropertiesEditorWidget *pew, m_list_editor) pew->reset();
}

bool ElementPropertiesWidget::setLiveEdit(bool live_edit)
{
	if (m_live_edit == live_edit) return true;
	m_live_edit = live_edit;

	foreach (AbstractElementPropertiesEditorWidget *aepew, m_list_editor)
		aepew->setLiveEdit(m_live_edit);

	if (m_live_edit && !m_text_tab_wanted && !s_live_tab.isEmpty())
	{
		for (int i = 0 ; i < m_tab->count() ; ++i)
		{
			if (m_tab->tabText(i) == s_live_tab)
			{
				m_tab->setCurrentIndex(i);
				break;
			}
		}
	}

	return true;
}

/**
	@brief ElementPropertiesWidget::findInPanel
	If m_element is a custom element, emit findElementRequired
*/
void ElementPropertiesWidget::findInPanel()
{
	if (m_element && m_diagram)
	{
		m_diagram->findElementRequired(m_element.data()->location().forFindAndEdit());
		emit findEditClicked();
	}
}

/**
	@brief ElementPropertiesWidget::editElement
	If m_element is a custom element, emit findElementRequired and editElementRequired
*/
void ElementPropertiesWidget::editElement()
{
	if (m_element && m_diagram)
	{
		const ElementsLocation location = m_element.data()->location().forFindAndEdit();
		m_diagram->findElementRequired(location);
			//Close the properties dialog, if any, first: it is
			//application modal, and would block the symbol editor
		emit findEditClicked();
		QETApp::instance()->openElementLocations(QList<ElementsLocation>() << location);
	}
}

/**
	@brief ElementPropertiesWidget::build
	Build the content of this widget
*/
void ElementPropertiesWidget::buildGui()
{
	m_tab = new QTabWidget(this);
		//The selection properties panel builds a new editor each time
		//the selection goes from one element to something else and back:
		//it opens on the tab last picked there (#1439)
	connect(m_tab, &QTabWidget::tabBarClicked, this, [this](int index) {
		if (m_live_edit && index >= 0) {
			s_live_tab = m_tab->tabText(index);
		}
	});
	QVBoxLayout *main_layout = new QVBoxLayout(this);
	main_layout -> addWidget(m_tab);
	setLayout(main_layout);
}

/**
	@brief ElementPropertiesWidget::updateUi
	Update the content of this widget
*/
void ElementPropertiesWidget::updateUi()
{
		//We keep the current title of the tab, to return to the same tab
		//if possible, at the end of this method
	QString tab_text;
	tab_text = m_tab->tabText(m_tab->currentIndex());

		//Purge the tab widget and delete all widget
	m_tab->clear();
	qDeleteAll(m_list_editor);
	m_list_editor.clear();
	if(m_general_widget) {
		delete m_general_widget;
		m_general_widget = nullptr;
	}
	m_multi_lock_cb = nullptr;
	m_multi_layer_cb = nullptr;
	m_multi_lock_touched = false;
	m_multi_layer_touched = false;

	if (isMultiEdit())
	{
		QList<Element *> alive;
		for (const auto &ptr : std::as_const(m_elements)) {
			if (ptr) {
				alive << ptr.data();
			}
		}
		m_list_editor << new ElementInfoWidget(alive, this);
		m_list_editor << new ElementArticlesWidget(alive, this);
		m_list_editor << new ElementTerminalsWidget(alive, this);
		m_list_editor << new DynamicElementTextItemEditor(alive, this);

		for (AbstractElementPropertiesEditorWidget *aepew : std::as_const(m_list_editor))
		{
			aepew->setLiveEdit(false);
			m_tab->addTab(aepew, aepew->title());
		}

		m_general_widget = multiGeneralWidget(alive);
		m_tab->addTab(m_general_widget, tr("General"));

		if (!tab_text.isEmpty())
		{
			for (int i = 0; i < m_tab->count(); ++i)
			{
				if (tab_text == m_tab->tabBar()->tabText(i))
				{
					m_tab->setCurrentIndex(i);
					break;
				}
			}
		}
		return;
	}

	auto addInfoAndArticlesTabs = [this]()
	{
		m_list_editor << new ElementInfoWidget(m_element, this);
		m_list_editor << new ElementArticlesWidget(m_element, this);
	};

		//Create editor according to the type of element
	switch (m_element -> linkType())	{
		case Element::Simple:
			addInfoAndArticlesTabs();
			break;
		case Element::Thumbnail:
			addInfoAndArticlesTabs();
			break;
		case Element::NextReport:
		case Element::PreviousReport: {
			bool enable_chained = false;
			if (m_element->diagram() && m_element->diagram()->project()) {
				enable_chained = m_element->diagram()->project()->chainedReports();
			} else {
				enable_chained = QSettings().value(QStringLiteral("project/enable-chained-reports"), false).toBool();
			}
			if (enable_chained) {
				addInfoAndArticlesTabs();
			}
			m_list_editor << new LinkSingleElementWidget(m_element, this);
			break;
		}
		case Element::Master:
			m_list_editor << new MasterPropertiesWidget(m_element, this);
			addInfoAndArticlesTabs();
			break;
		case Element::Slave:
			if (m_element->elementData().m_slave_type == ElementData::PLCSlave)
				m_list_editor << new PlcLinkWidget(m_element, this);
			else
				m_list_editor << new LinkSingleElementWidget(m_element, this);
			break;
		case Element::Terminale:
			m_list_editor << new TerminalPropertiesWidget(m_element, this);
			addInfoAndArticlesTabs();
			break;
		case Element::Junction:
			//A junction is a connection point on a wire rather than a
			//part: it takes no label, no formula and no description of
			//its own, so the information page would have nothing to say
			//(#1500). What a junction does take -- which of its
			//connections the wire comes in at and where it goes on to --
			//belongs to the symbol and is set in the element editor.
			break;
		case Element::ConductorDefinition:
			break;

		default:
			break;
	}
		//The types its terminals give, in a project that takes them there
	if (PotentialSourcesWidget::isWanted(m_element))
		m_list_editor << new PotentialSourcesWidget(m_element, this);
		//The names of the terminals and how they are drawn, this copy of
		//the symbol's own
	m_list_editor << new ElementTerminalsWidget(m_element, this);
	m_list_editor << new DynamicElementTextItemEditor(m_element, this);

		//Add each editors in tab widget
	for (AbstractElementPropertiesEditorWidget *aepew : m_list_editor)
	{
		aepew->setLiveEdit(m_live_edit);
		m_tab->addTab(aepew, aepew->title());
	}
	addGeneralWidget();

		//Go to the tab, edited at the beginning of this method
	if (!tab_text.isEmpty())
	{
		for(int i=0 ; i<m_tab->count() ; ++i)
		{
			if (tab_text == m_tab->tabBar()->tabText(i))
			{
				m_tab->setCurrentIndex(i);
				break;
			}
		}
	}
}

/**
	@brief ElementPropertiesWidget::addGeneralWidget
	Add or update the general widget on this tab widget
*/
void ElementPropertiesWidget::addGeneralWidget()
{
	int index = m_tab->currentIndex();
	if (m_general_widget)
	{
		m_tab->removeTab(m_tab->indexOf(m_general_widget));
		delete m_general_widget;
	}
	m_general_widget = generalWidget();
	m_tab -> addTab(m_general_widget, tr("General"));
	m_tab->setCurrentIndex(index);
}

/**
	@brief ElementPropertiesWidget::generalWidget
	@return build and return the "general" widget
*/
QWidget *ElementPropertiesWidget::generalWidget()
{
	QString description_string(tr("Element\n"));

		// some element characteristic
	description_string += QString(tr("Name : %1\n")).arg(m_element -> name());
	int folio_index = m_diagram -> folioIndex();
	if (folio_index != -1) {
		description_string += QString(tr("Sheet : %1\n")).arg(folio_index + 1);
	}
	description_string += QString(tr("Type: %1\n")).arg(m_element->elementData().typeToString());
	description_string += QString(tr("Sub-type : %1\n")).arg(m_element ->kindInformations()["type"].toString());
	description_string += QString(tr("Position : %1\n")).arg(m_diagram -> convertPosition(m_element -> scenePos()).toString());
	description_string += QString(tr("Rotation : %1°\n")).arg(m_element.data()->rotation());
	description_string += QString(tr("Dimensions : %1 × %2\n")).arg(m_element -> size().width()).arg(m_element -> size().height());
	description_string += QString(tr("Terminals : %1\n")).arg(m_element -> terminals().count());
	if (m_element->linkType() == Element::Master)
	{
			//The declared limit is optional: -1 means the element sets no
			//limit at all, which is worth saying rather than printing "-1".
		const int max_slaves = m_element->elementData().m_max_slaves;
		description_string += max_slaves == -1
				? QString(tr("Maximum number of slave contacts defined:  not defined\n"))
				: QString(tr("Maximum number of slave contacts defined:  %1\n")).arg(max_slaves);

			//Left as a count of linked elements: the line above is a number
			//of slots, and a slave fills one slot however many contacts it
			//carries, so the two stay in the same unit.
		description_string += QString(tr("Number of slave contacts used : %1\n")).arg(m_element->linkedElements().count());

			//The breakdown below is in contacts, not slots: it answers how
			//many contacts an auxiliary block must provide.
		const MasterElement *master =
				static_cast<const MasterElement *>(m_element.data());
		const ContactUsage usage    = master->contactUsage();
		const ContactUsage capacity = master->contactCapacity();

		if (capacity.total() > 0)
		{
				//The element declares contact groups, so it can say not
				//only what has been used but what it has to offer. A type
				//used beyond what is declared shows as e.g. "1/0", which
				//is the point: it says this contact does not fit the part.
			description_string += QString(tr("    Contacts : NO : %1/%2, NC : %3/%4, changeover : %5/%6, other : %7/%8\n"))
					.arg(usage.no).arg(capacity.no)
					.arg(usage.nc).arg(capacity.nc)
					.arg(usage.sw).arg(capacity.sw)
					.arg(usage.other).arg(capacity.other);
		}
		else if (usage.total() > 0)
		{
				//No declared groups, so a plain count of what is in use.
			description_string += QString(tr("    Contacts : NO : %1, NC : %2, changeover : %3, other : %4\n"))
					.arg(usage.no)
					.arg(usage.nc)
					.arg(usage.sw)
					.arg(usage.other);
		}
	}
		//Who last changed it, from the history its .qetdb keeps if it
		//keeps one: as saved, not the edits since (QETDB-S6-SCOPE.md S6-5).
		//Before the location, which can wrap onto several lines
	QETProject *project = m_diagram->project();
	if (project && QetDbFile::isDatabasePath(project->filePath()) && QFileInfo::exists(project->filePath())) {
			//"ord  time  who@host  added|changed"
		const QString last = QetDbFile::lastChange(project->filePath(), m_element->uuid().toString(), nullptr);
		if (!last.isEmpty()) {
			const QDateTime when = QDateTime::fromString(last.section(QStringLiteral("  "), 1, 1), Qt::ISODate);
			description_string += tr("Last changed: save %1, %2, by %3\n")
					.arg(last.section(QStringLiteral("  "), 0, 0),
						 QLocale().toString(when.toLocalTime(), QLocale::ShortFormat),
						 last.section(QStringLiteral("  "), 2, 2).section(QLatin1Char('@'), 0, 0));
		}
	}
		//Narrow docks: a zero-width space after each slash lets the long
		//path wrap there, rather than hold the panel at its whole length
	const bool narrow = DockFit::enabled();
	QString location = m_element.data()->location().toString();
	if (narrow)
		location.replace(QLatin1Char('/'), QStringLiteral("/\u200B"));
	description_string += QString(tr("Location : %1\n")).arg(location);

		// widget himself
	QWidget *general_widget = new QWidget (m_tab);
	QVBoxLayout *vlayout_ = new QVBoxLayout (general_widget);
	general_widget -> setLayout(vlayout_);

		//widget for the text
	QLabel *label = new QLabel (description_string, general_widget);
	label->setWordWrap(true);
	label->setTextInteractionFlags(Qt::TextEditorInteraction);
	vlayout_->addWidget(label);
	if (narrow) {
			//What is copied from the text gets no zero-width spaces
		connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, label, [label] {
			QClipboard *clipboard = QGuiApplication::clipboard();
			const QString text = clipboard->text();
			if (label->hasFocus() && text.contains(QChar(0x200B)))
				clipboard->setText(QString(text).remove(QChar(0x200B)));
		});
	}

		//checkbox to lock the element position on the diagram
		//(same mechanism already used by images and drawn shapes)
	QCheckBox *lock_pos_cb = new QCheckBox(tr("Lock Position"), general_widget);
	lock_pos_cb->setChecked(!m_element->isMovable());
	QPointer<Element> element = m_element;
	connect(lock_pos_cb, &QCheckBox::clicked, this, [element](bool checked) {
		if (element) {
			element->setMovable(!checked);
		}
	});
	vlayout_->addWidget(lock_pos_cb);

		//layer assignment for the element (e.g. installation plans: EDV, Elektroinstallation)
	if (project) {
		QHBoxLayout *layer_layout = new QHBoxLayout;
		QLabel *layer_label = new QLabel(tr("Layer:"), general_widget);
		QComboBox *layer_cb = new QComboBox(general_widget);
		layer_cb->setObjectName(QStringLiteral("m_element_layer_cb"));
		layer_cb->addItem(tr("Default (none)"), QString());
		for (const auto &choice : DrawingLayers::availableLayerChoices(project->drawingLayers())) {
			const DrawingLayers::FixedKind fk = DrawingLayers::fixedKindOf(choice.first);
			if (fk == DrawingLayers::FixedKind::FrameAndTitleBlock ||
				fk == DrawingLayers::FixedKind::WireNumbers ||
				fk == DrawingLayers::FixedKind::SymbolTexts ||
				fk == DrawingLayers::FixedKind::CrossReferences) {
				continue;
			}
			const QString label_text = choice.second.isEmpty()
				? choice.first
				: QStringLiteral("%1 - %2").arg(choice.first, choice.second);
			layer_cb->addItem(label_text, choice.first);
		}
		const QString cur_layer = m_element->layer();
		int idx = layer_cb->findData(cur_layer);
		if (idx < 0 && !cur_layer.isEmpty()) {
			layer_cb->addItem(cur_layer, cur_layer);
			idx = layer_cb->count() - 1;
		}
		layer_cb->setCurrentIndex(idx >= 0 ? idx : 0);
		QPointer<QETProject> proj_ptr = project;
		connect(layer_cb, QOverload<int>::of(&QComboBox::activated), this,
				[element, proj_ptr, layer_cb](int index) {
			if (!element || !proj_ptr) return;
			const QString new_layer = layer_cb->itemData(index).toString();
			if (element->layer() == new_layer) return;
			QHash<QGraphicsObject *, QString> items;
			items.insert(element.data(), new_layer);
			proj_ptr->undoStack()->push(
				new DrawingLayersCommand(proj_ptr, proj_ptr->drawingLayers(), items));
		});
		layer_layout->addWidget(layer_label);
		layer_layout->addWidget(layer_cb, 1);
		vlayout_->addLayout(layer_layout);
	}

		//widget for the pixmap
	QLabel *pix = new QLabel(general_widget);
	vlayout_->addWidget(pix, 0, Qt::AlignHCenter);
	vlayout_ -> addStretch();

		//button widget
	QPushButton *find_in_panel = new QPushButton(QET::Icons::ZoomDraw, tr("Find in the panel"), general_widget);
	connect(find_in_panel, &QPushButton::clicked, this, &ElementPropertiesWidget::findInPanel);
	QPushButton *edit_element = new QPushButton(QET::Icons::ElementEdit, tr("Edit element"), general_widget);
	connect(edit_element, &QPushButton::clicked, this, &ElementPropertiesWidget::editElement);
	if (narrow) {
			//Below each other: side by side, the two held the panel at
			//the width of both
		vlayout_->addWidget(find_in_panel);
		vlayout_->addWidget(edit_element);
	} else {
		QHBoxLayout *hlayout_ = new QHBoxLayout;
		hlayout_->addWidget(find_in_panel);
		hlayout_->addWidget(edit_element);
		vlayout_->addLayout(hlayout_);
	}

		//Set the maximum size of the pixmap to the minimum size of the layout
	QPixmap pixmap = m_element->pixmap();
	int margin = vlayout_->contentsMargins().left() + vlayout_->contentsMargins().right();
	int width_ = vlayout_->minimumSize().width()-margin;

	if (pixmap.size().width() > width_ || pixmap.size().height() > width_) {
		pix->setPixmap(m_element->pixmap().scaled (width_, width_, Qt::KeepAspectRatio, Qt::SmoothTransformation));
	}
	else {
		pix->setPixmap(pixmap);
	}

	return general_widget;
}

QWidget *ElementPropertiesWidget::multiGeneralWidget(const QList<Element *> &elements)
{
	QWidget *general_widget = new QWidget(m_tab);
	QVBoxLayout *vlayout = new QVBoxLayout(general_widget);

	QString summary = tr("%n element(s) selected", "", elements.size());
	if (!elements.isEmpty()) {
		QStringList types;
		for (Element *el : elements) {
			const QString t = el->elementData().typeToString();
			if (!types.contains(t)) {
				types << t;
			}
		}
		summary += QStringLiteral("\n") + tr("Type: %1").arg(types.join(QStringLiteral(", ")));
	}
	QLabel *info_lb = new QLabel(summary, general_widget);
	info_lb->setWordWrap(true);
	vlayout->addWidget(info_lb);

	// Lock Position checkbox (tri-state when mixed)
	m_multi_lock_cb = new QCheckBox(tr("Lock Position"), general_widget);
	m_multi_lock_cb->setObjectName(QStringLiteral("m_multi_lock_cb"));
	m_multi_lock_touched = false;
	if (!elements.isEmpty()) {
		const bool first_locked = !elements.first()->isMovable();
		bool mixed_lock = false;
		for (int i = 1; i < elements.size(); ++i) {
			if ((!elements.at(i)->isMovable()) != first_locked) {
				mixed_lock = true;
				break;
			}
		}
		if (mixed_lock) {
			m_multi_lock_cb->setTristate(true);
			m_multi_lock_cb->setCheckState(Qt::PartiallyChecked);
		} else {
			m_multi_lock_cb->setTristate(false);
			m_multi_lock_cb->setChecked(first_locked);
		}
	}
	connect(m_multi_lock_cb, &QCheckBox::clicked, this, [this]() {
		if (m_multi_lock_cb->isTristate()) {
			m_multi_lock_cb->setTristate(false);
			m_multi_lock_cb->setChecked(true);
		}
		m_multi_lock_touched = true;
	});
	vlayout->addWidget(m_multi_lock_cb);

	// Layer assignment combo box
	QETProject *project = (!elements.isEmpty() && elements.first()->diagram())
		? elements.first()->diagram()->project()
		: nullptr;
	if (project) {
		QHBoxLayout *layer_layout = new QHBoxLayout;
		QLabel *layer_label = new QLabel(tr("Layer:"), general_widget);
		m_multi_layer_cb = new QComboBox(general_widget);
		m_multi_layer_cb->setObjectName(QStringLiteral("m_element_layer_cb"));
		m_multi_layer_touched = false;

		const QString first_layer = elements.first()->layer();
		bool mixed_layer = false;
		for (int i = 1; i < elements.size(); ++i) {
			if (elements.at(i)->layer() != first_layer) {
				mixed_layer = true;
				break;
			}
		}
		if (mixed_layer) {
			m_multi_layer_cb->addItem(QStringLiteral("..."), kMixedLayerSentinel);
		}
		m_multi_layer_cb->addItem(tr("Default (none)"), QString());
		for (const auto &choice : DrawingLayers::availableLayerChoices(project->drawingLayers())) {
			const DrawingLayers::FixedKind fk = DrawingLayers::fixedKindOf(choice.first);
			if (fk == DrawingLayers::FixedKind::FrameAndTitleBlock ||
				fk == DrawingLayers::FixedKind::WireNumbers ||
				fk == DrawingLayers::FixedKind::SymbolTexts ||
				fk == DrawingLayers::FixedKind::CrossReferences) {
				continue;
			}
			const QString label_text = choice.second.isEmpty()
				? choice.first
				: QStringLiteral("%1 - %2").arg(choice.first, choice.second);
			m_multi_layer_cb->addItem(label_text, choice.first);
		}
		if (mixed_layer) {
			m_multi_layer_cb->setCurrentIndex(0);
		} else {
			int idx = m_multi_layer_cb->findData(first_layer);
			if (idx < 0 && !first_layer.isEmpty()) {
				m_multi_layer_cb->addItem(first_layer, first_layer);
				idx = m_multi_layer_cb->count() - 1;
			}
			m_multi_layer_cb->setCurrentIndex(idx >= 0 ? idx : 0);
		}
		connect(m_multi_layer_cb, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
				[this](int) {
			m_multi_layer_touched = true;
		});
		layer_layout->addWidget(layer_label);
		layer_layout->addWidget(m_multi_layer_cb, 1);
		vlayout->addLayout(layer_layout);
	}

	vlayout->addStretch();
	return general_widget;
}
