// SPDX-License-Identifier: GPL-2.0-or-later
// A contact draws the BMK of its master, a PLC contact as well. The
// master's label comes from its numbering formula, and that formula holds
// the page number, so moving the sheet to another place changes the label:
// the contact must show the new one at once, whether it is a coil's
// contact or a PLC one.
//
// A PLC contact stores a copy of the master's label for its %{plc_*}
// information. Nothing writes that copy when only the folio numbering
// changes, so the label it draws has to come from the master itself --
// and so has the label its information holds, which is what the file and
// the lists read (@sa Element::actualLabel()).
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "autoNum/elementautonumschemecommand.h"
#include "autoNum/numerotationcontext.h"
#include "dataBase/projectdatabase.h"
#include "factory/elementfactory.h"
#include "properties/elementdata.h"
#include "qetapptest.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetinformation.h"
#include "qetmessagebox.h"
#include "qetproject.h"
#include "titleblockproperties.h"
#include "undocommand/linkelementcommand.h"
#include "undocommand/removediagramcommand.h"

#include <QDomDocument>
#include <QFile>
#include <QTemporaryDir>

class tst_plcslavelabel : public QObject
{
	Q_OBJECT
	QTemporaryDir m_definitions;
	int			  m_position = 0;

	// The symbol of @p kind, written once and put in the project's own
	// embedded collection, the way the editor's symbols are built.
	Element* symbol(Diagram* diagram, const QString& kind)
	{
		const QString path = m_definitions.filePath(kind + ".elmt");
		if (! QFile::exists(path))
		{
			QFile file(path);
			if (! file.open(QIODevice::WriteOnly)) return nullptr;
			file.write(definitionXml(kind).toUtf8());
		}
		auto* collection = diagram->project()->embeddedElementCollection();
		if (! collection->exist("import/" + kind + ".elmt"))
		{
			QFile			file(path);
			QDomDocument	definition;
			if (! file.open(QIODevice::ReadOnly)
				|| ! definition.setContent(&file)) return nullptr;
			if (! collection->addElementDefinition(
					"import", kind, definition.documentElement()))
				return nullptr;
		}
		int		 state = 0;
		Element* element = ElementFactory::Instance()->createElement(
			ElementsLocation(
				"embed://import/" + kind + ".elmt", diagram->project()),
			nullptr,
			&state);
		if (state || ! element) return nullptr;
		diagram->addItem(element);
		element->setPos(120 + 160 * m_position++, 240);
		return element;
	}

	// plc_master and plc_slave are a PLC master with one I/O and its
	// contact; coil_master and coil_slave are a coil and its contact.
	static QString definitionXml(const QString& kind)
	{
		const bool master = kind.endsWith(QLatin1String("master"));
		const bool plc	   = kind.startsWith(QLatin1String("plc"));
		return QStringLiteral(
				   R"(<definition type="element" link_type="%1" uuid="%2" width="40" height="60"
hotspot_x="20" hotspot_y="30">
<names><name lang="en">%3</name></names>
<kindInformations>
<kindInformation name="type">%4</kindInformation>
%5
</kindInformations>
<description>
<line x1="-20" y1="-30" x2="20" y2="-30"/>
<dynamic_text x="0" y="-46" z="7" text_width="-1" Halignment="AlignLeft"
Valignment="AlignTop" frame="false" rotation="0" keep_visual_rotation="false"
text_from="ElementInfo" uuid="%6" font="Liberation Sans,9,-1,5,50,0,0,0,0,0,Regular">
<info_name>label</info_name>
</dynamic_text>
<dynamic_text x="0" y="-64" z="8" text_width="-1" Halignment="AlignLeft"
Valignment="AlignTop" frame="false" rotation="0" keep_visual_rotation="false"
text_from="CompositeText" uuid="%8" font="Liberation Sans,9,-1,5,50,0,0,0,0,0,Regular">
<composite_text>%{label}</composite_text>
</dynamic_text>
<terminal x="0" y="30" orientation="s" uuid="%7"/>
</description>
</definition>)")
			.arg(
				master ? QStringLiteral("master") : QStringLiteral("slave"),
				QUuid::createUuid().toString(),
				kind,
				master ? (plc ? QStringLiteral("plc") : QStringLiteral("coil"))
					   : (plc ? QStringLiteral("plc") : QStringLiteral("simple")),
				master && plc
					? QStringLiteral(R"(<plcMasterData>
<plcIOs>
<plcIO address="1.0" functionText="Funktion 1" terminalCount="1"/>
</plcIOs>
</plcMasterData>)")
					: QString(),
				QUuid::createUuid().toString(),
				QUuid::createUuid().toString(),
				QUuid::createUuid().toString());
	}

	// The label field of @p element, the one the sheet draws.
	static DynamicElementTextItem* labelText(Element* element)
	{
		for (DynamicElementTextItem* text : element->dynamicTextItems())
			if (text->textFrom() == DynamicElementTextItem::ElementInfo
				&& text->infoName() == QLatin1String("label"))
				return text;
		return nullptr;
	}

	// What the label field of @p element draws on the sheet.
	static QString shownLabel(Element* element)
	{
		DynamicElementTextItem* text = labelText(element);
		return text ? text->toPlainText() : QString();
	}

	// The copy of the label @p element itself keeps, before anything
	// works it out again (@sa Element::ownInformations())
	static QString ownLabel(const Element* element)
	{
		return element->ownInformations()
			.value(QETInformation::ELMT_LABEL)
			.toString();
	}

	// The label of @p element as the file writes it: the
	// <elementInformation name="label"> of its <elementInformations>
	static QString savedLabel(Element* element)
	{
		QDomDocument document;
		QHash<Terminal*, int> ids;
		const QDomElement xml = element->toXml(document, ids);
		const QDomElement informations =
			xml.firstChildElement(QStringLiteral("elementInformations"));
		for (QDomElement info = informations.firstChildElement();
			 !info.isNull();
			 info = info.nextSiblingElement())
		{
			if (info.attribute(QStringLiteral("name")) ==
				QETInformation::ELMT_LABEL)
			{
				return info.text();
			}
		}
		return QString();
	}

	// What the composite text of @p element draws: the one using %{label},
	// which reads its own element's information -- and so, for a contact,
	// has to reach the master for the label (@sa labelSource()).
	static QString shownCompositeLabel(Element* element)
	{
		for (DynamicElementTextItem* text : element->dynamicTextItems())
			if (text->textFrom() == DynamicElementTextItem::CompositeText
				&& text->compositeText().contains(QLatin1String("%{label}")))
				return text->toPlainText();
		return QString();
	}

	static void settle()
	{
		QApplication::processEvents();
		QApplication::processEvents();
	}

	// Links @p contact to @p master, gives @p master a numbering whose label
	// carries the page number and checks both show it; then the page
	// numbering moves on -- @p insert_first puts a sheet before the others,
	// otherwise a sheet is moved to another place -- and both must show the
	// new label.
	void pageChangeKeepsContactOnMaster(
		QETProject& project,
		Diagram*	folio,
		Element*	master,
		Element*	contact,
		const QString& title,
		bool			insert_first)
	{
		auto* link = new LinkElementCommand(contact);
		link->setLink(master);
		link->setGroupIndex(0);
		project.undoStack()->push(link);
		settle();
		QVERIFY(contact->linkedElements().contains(master));
		QCOMPARE(master->groupIndexForElement(contact), 0);

		NumerotationContext nc;
		nc.addValue(QStringLiteral("string"), QStringLiteral("-K"));
		nc.addValue(QStringLiteral("idfolio"));
		auto* create = ElementAutoNumSchemeCommand::create(
			&project, title, nc);
		QVERIFY(create);
		project.undoStack()->push(create);
		auto* assign = ElementAutoNumSchemeCommand::assign(
			&project, title, {master}, false);
		QVERIFY(assign);
		project.undoStack()->push(assign);
		settle();

		QCOMPARE(master->actualLabel(), QStringLiteral("-K1"));
		QCOMPARE(shownLabel(master), QStringLiteral("-K1"));
		QCOMPARE(shownLabel(contact), QStringLiteral("-K1"));
		QCOMPARE(shownCompositeLabel(contact), QStringLiteral("-K1"));

		if (insert_first)
		{
			Diagram* added = project.addNewDiagram(0);
			QVERIFY(added);
			settle();
			QCOMPARE(project.diagrams().size(), 2);
			QCOMPARE(project.folioIndex(folio), 1);
		}
		else
		{
			Diagram* added = project.addNewDiagram();
			QVERIFY(added);
			QCOMPARE(project.diagrams().size(), 2);
			QCOMPARE(project.folioIndex(folio), 0);
			project.diagramOrderChanged(1, 0);
			settle();
			QCOMPARE(project.folioIndex(folio), 1);
		}

		QCOMPARE(master->actualLabel(), QStringLiteral("-K2"));
		QCOMPARE(shownLabel(master), QStringLiteral("-K2"));
		QVERIFY2(
			shownLabel(contact) == QStringLiteral("-K2"),
			"the contact must show its master's new label");
		QVERIFY2(
			shownCompositeLabel(contact) == QStringLiteral("-K2"),
			"the composite %{label} of the contact must show its master's new label");
	}

  private slots:
	void initTestCase()
	{
		QVERIFY(m_definitions.isValid());
		QETProject::setBackupEnabled(false);
		QET::QetMessageBox::setNonInteractive(true);
	}

	void init() { m_position = 0; }

	void plcContactFollowsItsMasterOverAFolioChange()
	{
		QETProject project;
		Diagram*	folio = project.addNewDiagram();
		QVERIFY(folio);

		Element* master  = symbol(folio, "plc_master");
		Element* contact = symbol(folio, "plc_slave");
		QVERIFY(master);
		QVERIFY(contact);
		QCOMPARE(master->linkType(), Element::Master);
		QCOMPARE(contact->linkType(), Element::Slave);
		QCOMPARE(master->elementData().m_master_type, ElementData::PLC);
		QCOMPARE(contact->elementData().m_slave_type, ElementData::PLCSlave);
		QCOMPARE(master->elementData().plcMasterData().ios.size(), 1);

		pageChangeKeepsContactOnMaster(
			project, folio, master, contact, "PLC page numbering", false);

		// What the contact's information holds follows its master,
		// though nothing writes the copy it keeps: that copy is written
		// when the master's label is written, not by renumbering
		QCOMPARE(contact->elementInformations()
				 .value(QETInformation::ELMT_LABEL).toString(),
				 QStringLiteral("-K2"));
	}

	// A sheet inserted before the others moves every sheet after it one
	// number up: the labels carrying a page number must follow, the drawn
	// ones as much as the calculated value behind them.
	void sheetInsertedKeepsContactOnMaster()
	{
		QETProject project;
		Diagram*	folio = project.addNewDiagram();
		QVERIFY(folio);

		Element* master  = symbol(folio, "plc_master");
		Element* contact = symbol(folio, "plc_slave");
		QVERIFY(master);
		QVERIFY(contact);

		pageChangeKeepsContactOnMaster(
			project, folio, master, contact, "PLC page numbering", true);
	}

	void coilContactFollowsItsMasterOverAFolioChange()
	{
		QETProject project;
		Diagram*	folio = project.addNewDiagram();
		QVERIFY(folio);

		Element* master  = symbol(folio, "coil_master");
		Element* contact = symbol(folio, "coil_slave");
		QVERIFY(master);
		QVERIFY(contact);
		QCOMPARE(master->elementData().m_master_type, ElementData::Coil);
		QCOMPARE(contact->elementData().m_slave_type, ElementData::SSimple);

		pageChangeKeepsContactOnMaster(
			project, folio, master, contact, "Coil page numbering", false);
	}

	// A contact which is not a PLC one keeps the label of its own: its
	// text fields draw its coil's BMK, but the label its information
	// holds -- and the file writes -- is its own, and numbering the coil
	// must not replace it by the coil's
	void aCoilContactKeepsItsOwnLabel()
	{
		QETProject project;
		Diagram* folio = project.addNewDiagram();
		QVERIFY(folio);

		Element* master  = symbol(folio, "coil_master");
		Element* contact = symbol(folio, "coil_slave");
		QVERIFY(master);
		QVERIFY(contact);

		auto* link = new LinkElementCommand(contact);
		link->setLink(master);
		link->setGroupIndex(0);
		project.undoStack()->push(link);
		settle();
		QVERIFY(contact->linkedElements().contains(master));

		DiagramContext information = contact->elementInformations();
		information.addValue(QETInformation::ELMT_LABEL,
							 QStringLiteral("-K9"));
		contact->setElementInformations(information);
		settle();
		QCOMPARE(ownLabel(contact), QStringLiteral("-K9"));

		NumerotationContext nc;
		nc.addValue(QStringLiteral("string"), QStringLiteral("-K"));
		nc.addValue(QStringLiteral("idfolio"));
		auto* create = ElementAutoNumSchemeCommand::create(
			&project, "Coil numbering", nc);
		QVERIFY(create);
		project.undoStack()->push(create);
		auto* assign = ElementAutoNumSchemeCommand::assign(
			&project, "Coil numbering", {master}, false);
		QVERIFY(assign);
		project.undoStack()->push(assign);
		settle();
		QCOMPARE(master->actualLabel(), QStringLiteral("-K1"));

		QCOMPARE(contact->actualLabel(), QStringLiteral("-K9"));
		QCOMPARE(ownLabel(contact), QStringLiteral("-K9"));
		QCOMPARE(savedLabel(contact), QStringLiteral("-K9"));
	}

	// Numbering a PLC master writes the label it gives into the copy its
	// contact keeps: that copy is what the file and the lists read, and
	// only a change of the master's label writes it
	void theMastersLabelChangeWritesTheContactsCopy()
	{
		QETProject project;
		Diagram* folio = project.addNewDiagram();
		QVERIFY(folio);

		Element* master  = symbol(folio, "plc_master");
		Element* contact = symbol(folio, "plc_slave");
		QVERIFY(master);
		QVERIFY(contact);

		auto* link = new LinkElementCommand(contact);
		link->setLink(master);
		link->setGroupIndex(0);
		project.undoStack()->push(link);
		settle();
		QVERIFY(contact->linkedElements().contains(master));

		DiagramContext information = master->elementInformations();
		information.addValue(QETInformation::ELMT_LABEL,
							 QStringLiteral("-K1"));
		master->setElementInformations(information);
		settle();
		QCOMPARE(ownLabel(contact), QStringLiteral("-K1"));

		information = master->elementInformations();
		information.addValue(QETInformation::ELMT_LABEL,
							 QStringLiteral("-K2"));
		master->setElementInformations(information);
		settle();

		QCOMPARE(ownLabel(master), QStringLiteral("-K2"));
		QCOMPARE(ownLabel(contact), QStringLiteral("-K2"));
		QCOMPARE(contact->elementInformations()
					 .value(QETInformation::ELMT_LABEL).toString(),
				 QStringLiteral("-K2"));
	}

	// A folio's number typed in by hand changes no row of its own: only
	// the number changes, and what a formula makes of it has to follow,
	// in the drawing and in what the database keeps. A PLC contact keeps
	// a copy of its master's label with no formula of its own, and that
	// copy has to be written again too: it is what the file and the lists
	// read
	void aContactsCopyFollowsAFolioNumberEditedByHand()
	{
		QETProject project;
		Diagram* folio = project.addNewDiagram();
		QVERIFY(folio);

		Element* master  = symbol(folio, "plc_master");
		Element* contact = symbol(folio, "plc_slave");
		QVERIFY(master);
		QVERIFY(contact);

		auto* link = new LinkElementCommand(contact);
		link->setLink(master);
		link->setGroupIndex(0);
		project.undoStack()->push(link);
		settle();
		QVERIFY(contact->linkedElements().contains(master));
			//The contact's row holds the copy with no formula behind it
		QVERIFY(contact->elementInformations()
				.value(QETInformation::ELMT_FORMULA).toString().isEmpty());

			//The master's label is made of the number the title block
			//shows, so only that number can change it
		DiagramContext information = master->elementInformations();
		information.addValue(QETInformation::ELMT_FORMULA,
							 QStringLiteral("%F"));
		master->setElementInformations(information);
		settle();
		const QString first = folio->border_and_titleblock.finalfolio();
		QVERIFY(!first.isEmpty());
		QCOMPARE(master->actualLabel(), first);
		QCOMPARE(ownLabel(contact), first);

			//The database is brought up to date first, as saving the
			//project does: what follows is only a number changing
		project.dataBase()->updateDB();
		QCOMPARE(ownLabel(contact), first);

		TitleBlockProperties properties =
			folio->border_and_titleblock.exportTitleBlock();
		properties.folio = QStringLiteral("42");
		folio->border_and_titleblock.importTitleBlock(properties);
		settle();
		QCOMPARE(master->actualLabel(), QStringLiteral("42"));
		QCOMPARE(ownLabel(contact), first);

			//The next update of the database, which saving the project
			//always is, writes the copy back
		project.dataBase()->updateDB();
		QCOMPARE(ownLabel(contact), QStringLiteral("42"));
		QCOMPARE(contact->elementInformations()
					 .value(QETInformation::ELMT_LABEL).toString(),
				 QStringLiteral("42"));
		QCOMPARE(savedLabel(contact), QStringLiteral("42"));
	}

	// A frozen master keeps the label it stores: its contact keeps the
	// copy of that one too, rather than follow a sheet numbering under a
	// master which does not
	void aContactKeepsItsCopyWhileItsMasterIsFrozen()
	{
		QETProject project;
		Diagram* folio = project.addNewDiagram();
		QVERIFY(folio);

		Element* master  = symbol(folio, "plc_master");
		Element* contact = symbol(folio, "plc_slave");
		QVERIFY(master);
		QVERIFY(contact);

		auto* link = new LinkElementCommand(contact);
		link->setLink(master);
		link->setGroupIndex(0);
		project.undoStack()->push(link);
		settle();
		QVERIFY(contact->linkedElements().contains(master));

		NumerotationContext nc;
		nc.addValue(QStringLiteral("string"), QStringLiteral("-K"));
		nc.addValue(QStringLiteral("idfolio"));
		auto* create = ElementAutoNumSchemeCommand::create(
			&project, "Frozen master numbering", nc);
		QVERIFY(create);
		project.undoStack()->push(create);
		auto* assign = ElementAutoNumSchemeCommand::assign(
			&project, "Frozen master numbering", {master}, false);
		QVERIFY(assign);
		project.undoStack()->push(assign);
		settle();
		QCOMPARE(master->actualLabel(), QStringLiteral("-K1"));
		QCOMPARE(ownLabel(contact), QStringLiteral("-K1"));

		master->freezeLabel(true);
		Diagram* added = project.addNewDiagram(0);
		QVERIFY(added);
		settle();
		QCOMPARE(project.folioIndex(folio), 1);

		QCOMPARE(master->actualLabel(), QStringLiteral("-K2"));
		QCOMPARE(ownLabel(master), QStringLiteral("-K1"));
		QCOMPARE(contact->actualLabel(), QStringLiteral("-K1"));
		QCOMPARE(ownLabel(contact), QStringLiteral("-K1"));
	}

	// A PLC contact keeps a copy of its master's label, and that copy is
	// what the file and the lists read: when the label it copies is
	// empty, the copy is emptied with it rather than go on holding the
	// text of a label which is not there any more
	void aContactsCopyIsEmptiedWithTheLabelItCopies()
	{
		QETProject project;
		Diagram* folio = project.addNewDiagram();
		QVERIFY(folio);

		Element* master  = symbol(folio, "plc_master");
		Element* contact = symbol(folio, "plc_slave");
		QVERIFY(master);
		QVERIFY(contact);

		auto* link = new LinkElementCommand(contact);
		link->setLink(master);
		link->setGroupIndex(0);
		project.undoStack()->push(link);
		settle();
		QVERIFY(contact->linkedElements().contains(master));
		QVERIFY2(master->ownInformations()
					 .value(QETInformation::ELMT_LABEL).toString().isEmpty(),
				 "the master has no label to copy yet");

			//A copy left over from a label the master had then
		DiagramContext information = contact->elementInformations();
		information.addValue(QETInformation::ELMT_LABEL,
							 QStringLiteral("-K1"));
		contact->setElementInformations(information);
		settle();
		QCOMPARE(ownLabel(contact), QStringLiteral("-K1"));

		QCOMPARE(contact->elementInformations()
					 .value(QETInformation::ELMT_LABEL).toString(),
				 QString());
		QCOMPARE(savedLabel(contact), QString());
	}

	// A text which becomes an element info field afterwards must watch the
	// master it draws the label from: the master's label moves on with the
	// numbering given again, and nothing writes the copy the contact keeps
	// then, so only that watch redraws the contact's text.
	void contactTextSwitchedToElementInfoFollowsItsMaster()
	{
		QETProject project;
		Diagram*	folio = project.addNewDiagram();
		QVERIFY(folio);

		Element* master  = symbol(folio, "plc_master");
		Element* contact = symbol(folio, "plc_slave");
		QVERIFY(master);
		QVERIFY(contact);
		DynamicElementTextItem* text = labelText(contact);
		QVERIFY(text);

			//The text is a user text while the link and the numbering
			//happen, as a text the user switches to element info later is
		text->setTextFrom(DynamicElementTextItem::UserText);
		settle();

		auto* link = new LinkElementCommand(contact);
		link->setLink(master);
		link->setGroupIndex(0);
		project.undoStack()->push(link);
		settle();
		QVERIFY(contact->linkedElements().contains(master));

			//A numbering with a counter, so that numbering the master again
			//gives it another label while the page stays the one
		NumerotationContext nc;
		nc.addValue(QStringLiteral("string"), QStringLiteral("-K"));
		nc.addValue(QStringLiteral("idfolio"));
		nc.addValue(QStringLiteral("string"), QStringLiteral("-"));
		nc.addValue(QStringLiteral("unit"));
		auto* create = ElementAutoNumSchemeCommand::create(
			&project, "Counter numbering", nc);
		QVERIFY(create);
		project.undoStack()->push(create);
		auto* assign = ElementAutoNumSchemeCommand::assign(
			&project, "Counter numbering", {master}, false);
		QVERIFY(assign);
		project.undoStack()->push(assign);
		settle();
		QCOMPARE(master->actualLabel(), QStringLiteral("-K1-1"));

		text->setTextFrom(DynamicElementTextItem::ElementInfo);
		settle();
		QCOMPARE(shownLabel(contact), QStringLiteral("-K1-1"));

			//The master is numbered again: its label moves on, and the copy
			//the contact stores is left where it was
		master->setUpFormula(true);
		settle();
		QCOMPARE(master->actualLabel(), QStringLiteral("-K1-2"));
		QVERIFY2(
			shownLabel(contact) == QStringLiteral("-K1-2"),
			"the contact's text must follow its master directly");
	}

	// The contact's folio is gone. The master must let go of it, or it
	// goes on counting a contact that is not there any more -- it stays
	// full, takes no new one, and the panel keeps listing the dead one.
	// The folio is detached, not destroyed: undo() puts it back, so the
	// link itself may not be thrown away, only not counted while its
	// folio is away.
	void masterLetsGoOfAContactWhoseFolioIsGone()
	{
		QETProject project;
		Diagram* folio = project.addNewDiagram();
		Diagram* other = project.addNewDiagram();
		QVERIFY(folio);
		QVERIFY(other);
		QVERIFY(folio != other);

		Element* master  = symbol(folio, "plc_master");
		Element* contact = symbol(other, "plc_slave");
		QVERIFY(master);
		QVERIFY(contact);
		QCOMPARE(master->linkType(), Element::Master);
		QCOMPARE(contact->linkType(), Element::Slave);

		auto* link = new LinkElementCommand(contact);
		link->setLink(master);
		link->setGroupIndex(0);
		project.undoStack()->push(link);
		settle();
		QVERIFY(contact->linkedElements().contains(master));
		QVERIFY2(master->linkedElements().contains(contact),
				 "the master has to know its contact first");

			// The folio the contact stands on is removed: detached
			// from the project, still alive for undo. Pushed the way
			// the Delete sheet command does it -- QETProject::
			// removeDiagram() would take the same thing out without
			// putting it on the undo stack at all
		project.undoStack()->push(new RemoveDiagramCommand(&project, other));
		settle();

		QVERIFY2(!master->linkedElements().contains(contact),
				 "the master still lists a contact whose folio is gone");
		QVERIFY2(master->linkedElements().isEmpty(),
				 "the master still holds something after its contact's folio went");

			// undo() puts the folio back, and the link with it: nothing
			// may have been thrown away
		project.undoStack()->undo();
		settle();
		QVERIFY2(master->linkedElements().contains(contact),
				 "undo did not bring the contact back to its master");
	}

	// The PLC table draws a contact over the master's contact groups.
	// Its folio is gone: the table may not go on naming a contact on a
	// page the project does not hold, with that page's old number.
	// Nothing is unlinked, so undo() gets the contact back unchanged.
	void plcTableLetsGoOfAContactWhoseFolioIsGone()
	{
		QETProject project;
		Diagram* folio = project.addNewDiagram();
		Diagram* other = project.addNewDiagram();
		QVERIFY(folio);
		QVERIFY(other);
		QVERIFY(folio != other);

		Element* master  = symbol(folio, "plc_master");
		Element* contact = symbol(other, "plc_slave");
		QVERIFY(master);
		QVERIFY(contact);
		QCOMPARE(master->elementData().plcMasterData().ios.size(), 1);

		auto* link = new LinkElementCommand(contact);
		link->setLink(master);
		link->setGroupIndex(0);
		project.undoStack()->push(link);
		settle();
		QCOMPARE(master->groupIndexForElement(contact), 0);
		QCOMPARE(master->linkedSlaveForIo(0), contact);

			// The folio the contact stands on is taken out of the
			// project, the way the Delete sheet command does it
		project.undoStack()->push(new RemoveDiagramCommand(&project, other));
		settle();

		QVERIFY2(master->linkedSlaveForIo(0) == nullptr,
				 "the PLC table still draws a contact whose folio is gone");

			// The contact is not unlinked, only not drawn: undo() brings
			// its folio back and with it the contact in the table
		project.undoStack()->undo();
		settle();
		QCOMPARE(master->linkedSlaveForIo(0), contact);
	}

	// The contact's master is on a folio that is deleted, and the
	// contact is linked to another master meanwhile. Undoing both
	// steps puts the contact back on its first master, as on a
	// project where no folio was deleted.
	void relinkWhileTheMasterIsAwayUndoesBack()
	{
		QETProject project;
		Diagram* folio = project.addNewDiagram();
		Diagram* other = project.addNewDiagram();
		QVERIFY(folio);
		QVERIFY(other);
		QVERIFY(folio != other);

		Element* contact = symbol(folio, "plc_slave");
		Element* second  = symbol(folio, "plc_master");
		Element* master  = symbol(other, "plc_master");
		QVERIFY(contact);
		QVERIFY(second);
		QVERIFY(master);

		auto* link = new LinkElementCommand(contact);
		link->setLink(master);
		link->setGroupIndex(0);
		project.undoStack()->push(link);
		settle();
		QVERIFY(contact->linkedElements().contains(master));

		project.undoStack()->push(new RemoveDiagramCommand(&project, other));
		settle();

		auto* relink = new LinkElementCommand(contact);
		relink->setLink(second);
		relink->setGroupIndex(0);
		project.undoStack()->push(relink);
		settle();
		QVERIFY(contact->linkedElements().contains(second));

			// The relink, then the deletion
		project.undoStack()->undo();
		settle();
		project.undoStack()->undo();
		settle();

		QVERIFY2(contact->linkedElements().contains(master),
				 "undo left the contact without its first master");
		QVERIFY2(master->linkedElements().contains(contact),
				 "undo left the first master without its contact");
		QVERIFY2(!contact->linkedElements().contains(second),
				 "the contact is still on the master of the undone link");
	}
};

QET_APP_TEST_MAIN(tst_plcslavelabel)
#include "tst_plcslavelabel.moc"
