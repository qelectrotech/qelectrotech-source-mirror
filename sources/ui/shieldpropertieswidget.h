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
#ifndef SHIELDPROPERTIESWIDGET_H
#define SHIELDPROPERTIESWIDGET_H

#include "../PropertiesEditor/propertieseditorwidget.h"

class QComboBox;
class QLabel;
class ShieldShapeItem;

/**
	@brief The ShieldPropertiesWidget class
	What there is to say about a shield: which way its connection point
	faces, and which cable it shields.

	A shield is the ring of a cable and nothing else, so this is all it
	is offered -- the properties of an ordinary shape, its material and
	its transform, are not part of it.
*/
class ShieldPropertiesWidget : public PropertiesEditorWidget
{
		Q_OBJECT

	public:
		explicit ShieldPropertiesWidget(ShieldShapeItem *item, QWidget *parent = nullptr);

			///Point the window at another shield: the Selection panel
			///keeps one window and retargets it as the selection moves
		void setItem(ShieldShapeItem *item);

		void apply() override;
		void reset() override;
		void updateUi() override;
		QString title() const override { return tr("Edit the properties of a shield"); }

	private:
		ShieldShapeItem *m_item;
		QComboBox *m_direction;
		QLabel *m_cable;
			///The direction the connection point was facing when
			///updateUi() put it in the box, so apply() only writes a
			///direction the user actually chose
		int m_direction_shown = -1;
};

#endif // SHIELDPROPERTIESWIDGET_H
