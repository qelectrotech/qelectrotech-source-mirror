// SPDX-License-Identifier: GPL-2.0-or-later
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
#ifndef CONDUCTORMULTIEDIT_H
#define CONDUCTORMULTIEDIT_H

#include "QPropertyUndoCommand/qpropertyundocommand.h"
#include "conductorproperties.h"

#include <QCoreApplication>
#include <QList>
#include <QPointF>
#include <QSet>

#include <algorithm>

/**
	@brief ConductorMultiEdit
	The rules for editing several conductors at once in the Selection
	properties panel (#500). They are templates over the conductor type so
	they can be tested without a diagram: T needs properties(), a
	"properties" Q_PROPERTY, and relatedPotentialConductors() returning
	QSet<T *>.
*/
namespace ConductorMultiEdit
{
	/**
		@brief sortByPosition
		Sort top to bottom, then left to right, so the panel shows the same
		"first" conductor whatever order the scene lists the selection in.
		@param list : the conductors
		@param pos_of : callable giving a conductor's position
	*/
	template <typename T, typename PosOf>
	void sortByPosition(QList<T *> &list, PosOf pos_of)
	{
		std::stable_sort(list.begin(), list.end(), [&pos_of](T *a, T *b) {
			const QPointF pa = pos_of(a);
			const QPointF pb = pos_of(b);
			if (pa.y() != pb.y())
				return pa.y() < pb.y();
			return pa.x() < pb.x();
		});
	}

	/**
		@brief targets
		@param selected : the edited conductors
		@param apply_all : true to add every conductor of their potentials
		@param function_separated : set to the conductors that share the
		potential of an edited one only by crossing a function separated
		terminal element -- conductors undo() then gives only what that
		separation lets through, the voltage / protocol and the drawing
		of the wire, and no other property. nullptr, the default, leaves
		those conductors out of the returned list entirely.
		@param stop_at_report_links : true when the edit renames the wires
		in a project chaining its folio reports by the wire function: a
		folio report does not join its two wires then, so a name written
		over a potential stays on its folio

		A conductor the user picked themselves is never part of it: the
		selection is the edit reaching that conductor, so it takes the
		full edit however remote it is from the other selected ones --
		picking a wire on each side of a separation and editing them is
		exactly that. Nor is a conductor that belongs to a potential, on
		any path, however far that potential is reached. A conductor
		blocking a global overwrite
		(ConductorProperties::m_block_global_overwrite) is left out the
		same way, unless the user picked it themselves: the block only
		stops an edit reaching it from elsewhere.
		@return each conductor an edit reaches, once
	*/
	template <typename T>
	QList<T *> targets(const QList<T *> &selected, bool apply_all,
			   QSet<T *> *function_separated = nullptr,
			   bool stop_at_report_links = false)
	{
		QList<T *> list;
		QSet<T *> seen;
			//The explicitly picked ones, so a separation met while walking
			//the list cannot demote a wire the user asked to edit.
		QSet<T *> chosen;
		for (T *conductor : selected)
			if (conductor)
				chosen.insert(conductor);
			//What the potentials reach, and what only a function separation
			//reaches. A conductor can be in both -- wired normally on one
			//path and across a separation on another -- and then belongs to
			//the potential.
		QSet<T *> potential_reached, separated_reached;

		for (T *conductor : selected)
		{
			if (!conductor)
				continue;
				//Already reached through an earlier conductor's potential or
				//separation: its own potential adds nothing new to walk over
				//-- unless the user picked it, because a separation may have
				//put it in the list before its potential was ever reached.
			const bool fresh = !seen.contains(conductor);
			if (fresh)
			{
				seen.insert(conductor);
				list << conductor;
			}
			if (!apply_all || (!fresh && !chosen.contains(conductor)))
				continue;
			const QSet<T *> potential = conductor->relatedPotentialConductors(
						true, nullptr, false, stop_at_report_links);
			for (T *other : potential)
			{
				potential_reached.insert(other);
				if (!seen.contains(other))
				{
					seen.insert(other);
					list << other;
				}
			}
			if (function_separated)
			{
				const QSet<T *> separated = conductor->functionSeparatedConductors();
				for (T *other : separated)
				{
					separated_reached.insert(other);
					if (!seen.contains(other))
					{
						seen.insert(other);
						list << other;
					}
				}
			}
		}
		//A conductor blocking a global overwrite is edited only when the
		//user picked it themselves: what a potential or a separation
		//reached on the way leaves it alone, however far that reaches.
		QSet<T *> blocked;
		for (T *conductor : list)
			if (!chosen.contains(conductor)
				&& conductor->properties().m_block_global_overwrite)
				blocked.insert(conductor);
		for (T *conductor : blocked)
			list.removeAll(conductor);

		if (function_separated)
			*function_separated = separated_reached - potential_reached - chosen - blocked;
		return list;
	}

	/**
		@brief undo
		@param targets : the conductors to change, see targets()
		@param shown : the properties as the panel showed them
		@param edited : the properties after the user's edit
		@param function_separated : the targets of targets() that only a
		function separated terminal element links to the edited
		conductors: they get what the separation lets through -- the
		voltage / protocol and the drawing of the wire -- and nothing
		else (@see ConductorProperties::applyNodePropertiesChange)
		@param bridge_reached : the targets that only a bridge links to
		the edited conductors: they get the voltage / protocol and
		nothing else, since only it crosses a bridge
		(@see ConductorProperties::applyTensionProtocolChange)
		@param picked : the conductors the user picked themselves. Only
		those take the block of a global overwrite from @p edited
		(ConductorProperties::m_block_global_overwrite), and only when
		the edit changed that block: it marks the wires it is set on and
		no other, so an edit of any other field leaves each picked
		wire's own block alone, and a wire the potential reached keeps
		the block it has, or the lack of one
		@param parent : the undo step to make, its children, instead of
		a new one -- a caller with something of its own to undo with the
		edit (DissolveReportLinksCommand) makes the step first and gives
		it here
		@return one undo step giving each target the fields that differ
		between shown and edited, or nullptr if no conductor changes
	*/
	template <typename T>
	QUndoCommand *undo(const QList<T *> &targets,
			   const ConductorProperties &shown,
			   const ConductorProperties &edited,
			   const QSet<T *> &function_separated = QSet<T *>(),
			   QUndoCommand *parent = nullptr,
			   const QSet<T *> &bridge_reached = QSet<T *>(),
			   const QSet<T *> &picked = QSet<T *>())
	{
		if (edited == shown)
			return nullptr;

		auto *undo = parent ? parent : new QUndoCommand();
		int changed = 0;
		for (T *conductor : targets)
		{
			const ConductorProperties old_properties = conductor->properties();
			ConductorProperties properties = old_properties;
			if (function_separated.contains(conductor))
				properties.applyNodePropertiesChange(shown, edited);
			else if (bridge_reached.contains(conductor))
				properties.applyTensionProtocolChange(shown, edited);
			else
				properties.applyChanges(shown, edited);
				//The block belongs to the picked wires alone, and
				//only an edit of the checkbox itself writes it: an
				//edit of any other field must leave each picked
				//wire's own block alone, or a selection holding a
				//blocked and an unblocked wire would give the first
				//one's block to both
			if (picked.contains(conductor)
				&& edited.m_block_global_overwrite
					!= shown.m_block_global_overwrite)
				properties.m_block_global_overwrite =
					edited.m_block_global_overwrite;
				//A pipe or a signal line takes no field of wires
			if (old_properties.m_medium != TerminalData::Electrical)
				properties = properties.withElectricalFieldsOf(old_properties);
			if (properties == old_properties)
				continue;

			QVariant old_value, new_value;
			old_value.setValue(old_properties);
			new_value.setValue(properties);
			new QPropertyUndoCommand(conductor, "properties", old_value, new_value, undo);
			++changed;
		}

		if (!changed)
		{
			delete undo;
			return nullptr;
		}
		undo->setText(changed == 1
			? QCoreApplication::translate("ConductorPropertiesEditorWidget",
				"Edit conductor properties", "undo caption")
			: QCoreApplication::translate("ConductorPropertiesEditorWidget",
				"Edit the properties of several conductors", "undo caption"));
		return undo;
	}

		/// The fields a user types in. When the selected conductors do not
		/// agree on one, the panel shows it blank.
	enum TextField {
		Text, Formula, Function, TensionProtocol,
		WireColor, WireSection, WireType, Cable, Bus
	};

	inline QList<TextField> textFields()
	{
		return {Text, Formula, Function, TensionProtocol,
			WireColor, WireSection, WireType, Cable, Bus};
	}

	inline QString &textField(ConductorProperties &p, TextField field)
	{
		switch (field)
		{
			case Text:            return p.text;
			case Formula:         return p.m_formula;
			case Function:        return p.m_function;
			case TensionProtocol: return p.m_tension_protocol;
			case WireColor:       return p.m_wire_color;
			case WireSection:     return p.m_wire_section;
			case WireType:        return p.m_conductor_type;
			case Cable:           return p.m_cable;
			case Bus:             break;
		}
		return p.m_bus;
	}

	/**
		@brief mixedTextFields
		@return the text fields whose value is not the same in all of list
	*/
	inline QList<TextField> mixedTextFields(QList<ConductorProperties> list)
	{
		QList<TextField> mixed;
		if (list.size() < 2)
			return mixed;
		for (TextField field : textFields())
		{
			const QString first = textField(list.first(), field);
			for (ConductorProperties &p : list)
			{
				if (textField(p, field) != first)
				{
					mixed << field;
					break;
				}
			}
		}
		return mixed;
	}

	/**
		@brief shown
		@return what the panel shows for list: the first conductor's
		properties, with the mixed text fields blank. Typing any value
		in a blank field, even the first conductor's, then differs from
		what was shown, so it is applied to every conductor.
	*/
	inline ConductorProperties shown(const QList<ConductorProperties> &list,
					 const QList<TextField> &mixed)
	{
		if (list.isEmpty())
			return ConductorProperties();
		ConductorProperties p = list.first();
		for (TextField field : mixed)
			textField(p, field).clear();
		return p;
	}
}

#endif // CONDUCTORMULTIEDIT_H
