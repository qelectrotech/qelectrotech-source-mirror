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
#include "slaveelement.h"
#include "../bordertitleblock.h"
#include "../qetproject.h"
#include "../qetinformation.h"
#include <QTimer>

#include <diagram.h>
#include "dynamicelementtextitem.h"

/**
	@brief SlaveElement::SlaveElement
	Default constructor
	@param location location of xml definition
	@param qgi parent QGraphicItem
	@param state int used to know if the creation of element have error
*/
SlaveElement::SlaveElement(const ElementsLocation &location,
			   QGraphicsItem *qgi,
			   int *state) :
	Element(location, qgi, state, Element::Slave)
{}

/**
	@brief SlaveElement::~SlaveElement
	default destructor
*/
SlaveElement::~SlaveElement()
{
	unlinkAllElements();
}

/**
	@brief SlaveElement::linkToElement
	Link this slave to another element
	For this class element must be a master
	@param elmt
*/
void SlaveElement::linkToElement(Element *elmt)
{
		// check if element is master and if isn't already linked
		//The stored list, not linkedElements(): a master whose folio
		//is away is left out of that one, so the check would never see
		//the link it is standing in -- and these two functions call
		//each other, which ends in a stack overflow
	if (elmt->linkType() == Master && !connected_elements.contains(elmt))
	{
		//The stored partners, not the ones to show: taking another
		//master has to drop what is kept here, whichever folio it
		//stands on, or it stays behind as a dangling pointer
		if(!connected_elements.isEmpty())
			unlinkAllElements();

		connected_elements << elmt;

		elmt -> linkToElement(this);
		watchPlcMaster(elmt);
		emit linkedElementChanged();
	}
}

/**
	@brief SlaveElement::unlinkAllElements
	Unlink all of the element in the QList connected_elements
*/
void SlaveElement::unlinkAllElements()
{
		// if this element is free no need to do something
		//("free" as in nothing stored: a partner whose folio is away
		//still has to be unlinked here, or the element it points at
		//is freed while this list goes on holding it)
	if (!connected_elements.isEmpty())
	{
		foreach(Element *elmt, connected_elements)
			unlinkElement(elmt);
		emit linkedElementChanged();
	}
}

/**
	@brief SlaveElement::unlinkElement
	Unlink the given element in parameter
	@param elmt
*/
void SlaveElement::unlinkElement(Element *elmt)
{
		//Ensure elmt is linked to this element
	if (connected_elements.contains(elmt))
	{
		connected_elements.removeOne(elmt);
		watchPlcMaster(nullptr);

		elmt -> unlinkElement  (this) ;
		elmt -> setHighlighted (false);
		emit linkedElementChanged();
	}
}

/**
	@brief SlaveElement::watchPlcMaster
	A PLC slave keeps where its master stands (%{plc_crossref}): it is
	written when they are linked. Follow what changes it from then on,
	as the cross reference of any other slave does (@sa
	DynamicElementTextItem::updateXref()): the master moving or its
	information changing; its folio's information, rows and columns or
	row letters; the order of the folios, a folio added or removed; the
	project's information and its cross reference formulas.
	@param master : the master linked, or nullptr to stop following
*/
void SlaveElement::watchPlcMaster(Element *master)
{
	for (const auto &connection : std::as_const(m_plc_watch))
		disconnect(connection);
	m_plc_watch.clear();
	if (!master || m_data.m_slave_type != ElementData::PLCSlave
		|| master->elementData().m_master_type != ElementData::PLC
		|| !master->diagram() || !master->diagram()->project())
		return;
	Diagram *folio = master->diagram();
	BorderTitleBlock *border = &folio->border_and_titleblock;
	QETProject *project = folio->project();
	const auto refresh = [this]() {schedulePlcCrossRefRefresh();};
	m_plc_watch
		<< connect(master, &Element::xChanged, this, refresh)
		<< connect(master, &Element::yChanged, this, refresh)
		<< connect(master, &Element::elementInfoChange, this, refresh)
		<< connect(folio, &Diagram::diagramInformationChanged,
				   this, refresh)
		<< connect(border, &BorderTitleBlock::borderChanged, this, refresh)
		<< connect(border, &BorderTitleBlock::displayChanged, this, refresh)
		<< connect(project, &QETProject::projectDiagramsOrderChanged,
				   this, refresh)
		<< connect(project, &QETProject::diagramAdded, this, refresh)
		<< connect(project, &QETProject::diagramRemoved, this, refresh)
		<< connect(project, &QETProject::projectInformationsChanged,
				   this, refresh)
		<< connect(project, &QETProject::XRefPropertiesChanged,
				   this, refresh);
		//What it keeps may be from before the master last moved: a slave
		//of a folio built later, or a project saved by an older version
	schedulePlcCrossRefRefresh();
}

/**
	@brief SlaveElement::schedulePlcCrossRefRefresh
	Queue refreshPlcCrossRef(), once however many times it is asked
	before it runs: a drag moves the master at every step.
*/
void SlaveElement::schedulePlcCrossRefRefresh()
{
	if (m_plc_refresh_queued) return;
	m_plc_refresh_queued = true;
	QTimer::singleShot(0, this, &SlaveElement::refreshPlcCrossRef);
}

/**
	@brief SlaveElement::refreshPlcCrossRef
	Write where the master stands now into %{plc_crossref}, when it is
	not what is kept. Only a slave linked to an entry of the master's
	I/O table: the link gives no cross reference to any other.
*/
void SlaveElement::refreshPlcCrossRef()
{
	m_plc_refresh_queued = false;
	if (connected_elements.isEmpty()) return;
	Element *master = connected_elements.first();
	if (!master || master->elementData().m_master_type != ElementData::PLC
		|| !master->diagram())
		return;
	const int entry = master->groupIndexForElement(this);
	if (entry < 0
		|| entry >= master->elementData().plcMasterData().ios.size())
		return;
	DiagramContext info = elementInformations();
	const QString now = master->plcCrossRefText(diagram());
	if (info.value(QETInformation::ELMT_PLC_CROSSREF).toString() == now)
		return;
	info.addValue(QETInformation::ELMT_PLC_CROSSREF, now);
	setElementInformations(info);
}
