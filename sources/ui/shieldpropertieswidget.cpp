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
#include "shieldpropertieswidget.h"

#include <cable/cable.h>
#include <cable/cablemanager.h>
#include <diagram.h>
#include <qet.h>
#include <qetgraphicsitem/element.h>
#include <shield/shieldshapeitem.h>

#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QPropertyUndoCommand/qpropertyundocommand.h>
#include <QUndoCommand>

/**
	@brief ShieldPropertiesWidget::ShieldPropertiesWidget
	@param item : the shield whose properties are edited
	@param parent
*/
ShieldPropertiesWidget::ShieldPropertiesWidget(ShieldShapeItem *item, QWidget *parent) :
	PropertiesEditorWidget(parent),
	m_item(item),
	m_direction(new QComboBox(this)),
	m_cable(new QLabel(this))
{
	auto layout = new QFormLayout(this);

	m_direction->setObjectName(QStringLiteral("direction"));
		//The four ways a connection point may face, in the order the
		//quarter turns of the symbol go
	m_direction->addItem(tr("Up"), Qet::North);
	m_direction->addItem(tr("Right"), Qet::East);
	m_direction->addItem(tr("Down"), Qet::South);
	m_direction->addItem(tr("Left"), Qet::West);
	m_direction->setToolTip(tr("Which way the wire comes to the shield's connection point"));
	layout->addRow(tr("Connection point faces"), m_direction);

	m_cable->setObjectName(QStringLiteral("cable"));
	m_cable->setWordWrap(true);
	m_cable->setTextInteractionFlags(Qt::TextSelectableByMouse);
	layout->addRow(tr("Shield of"), m_cable);

		//Applied when the choice is made: the Selection panel this also
		//serves has no Apply button of its own
	connect(m_direction, &QComboBox::activated, this, [this](int) { apply(); });

	updateUi();
}

void ShieldPropertiesWidget::setItem(ShieldShapeItem *item)
{
	if (m_item == item)
		return;
	m_item = item;
	updateUi();
}

/**
	@brief ShieldPropertiesWidget::updateUi
	Put what the shield holds into the box: the way its connection point
	faces now, and the cable it shields.
*/
void ShieldPropertiesWidget::updateUi()
{
	if (!m_item)
		return;

	const Element *connection_point = m_item->connectionPoint();
	m_direction->setEnabled(connection_point != nullptr);
	const int direction = connection_point ? (connection_point->orientation() + 4) % 4 : Qet::North;
	const int index = m_direction->findData(direction);
	m_direction->setCurrentIndex(index < 0 ? 0 : index);
	m_direction_shown = m_direction->currentData().toInt();

	QString shielded;
	if (const QUuid cable_uuid = m_item->cableUuid(); !cable_uuid.isNull()) {
		QETProject *project = m_item->diagram() ? m_item->diagram()->project() : nullptr;
		if (const Cable *cable = CableManager::cableByUuid(project, cable_uuid))
			shielded = cable->designation();
	}
	m_cable->setText(shielded.isEmpty() ? tr("None") : shielded);
}

/**
	@brief ShieldPropertiesWidget::apply
	Turn the connection point to the way chosen in the box, as one undo
	step of its own.
*/
void ShieldPropertiesWidget::apply()
{
	if (!m_item)
		return;
	Element *connection_point = m_item->connectionPoint();
	if (!connection_point)
		return;

	const int direction = m_direction->currentData().toInt();
	if (direction == m_direction_shown)
		return;

	QUndoCommand *undo = new QUndoCommand(tr("Turn the connection point of a shield"));
	new QPropertyUndoCommand(connection_point, "rotation",
							 QVariant(connection_point->rotation()),
							 QVariant(qreal(direction * 90)), undo);
	m_direction_shown = direction;

	if (Diagram *diagram = connection_point->diagram())
		diagram->undoStack().push(undo);
	else {
		undo->redo();
		delete undo;
	}
}

void ShieldPropertiesWidget::reset()
{
	updateUi();
}
