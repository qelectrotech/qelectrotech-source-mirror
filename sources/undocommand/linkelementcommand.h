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
#ifndef LINKELEMENTCOMMAND_H
#define LINKELEMENTCOMMAND_H

#include "../devicebyid.h"

#include <QUndoCommand>
#include <QMap>

class Diagram;
class Element;

/**
	@brief The LinkElementCommand class
	This undo class manage link between elements.
	In the same instance of this class, we can link and unlink elements from an edited element
	This undo class support the merge.
*/
class LinkElementCommand : public QUndoCommand
{
	public:
		LinkElementCommand(Element *element_, QUndoCommand *parent = nullptr);

		int id() const override {return 2;}
		bool mergeWith(const QUndoCommand *other) override;

		static bool isLinkable (Element *element_a, Element *element_b, bool already_linked = false);
		static bool reportsShareMedium(const Element *report_a, const Element *report_b);
		static bool reportLinkNeedsPotentialChoice(Element *element_a, Element *element_b);

		void setLink (const QList<Element *>& element_list);
		void setLink (Element *element_);
		void unlink  (QList<Element *> element_list);
		void unlinkAll ();
			/// What redo() links, taken as it is: for a step whose earlier
			/// part changes what isLinkable() says (@sa ReportStar::command())
		void setLinkedAfter(const QList<Element *> &list) { m_linked_after = list; }
		void setGroupIndex(int index) { m_group_index = index; }
			/// Leave the contact with no device, waiting for the one of the ID
			/// @p id (@sa DeviceById::waitingId()); empty for none
		void setWaitingId(const QString &id);
			/// Under @p parent, let the contacts linked to @p device wait for
			/// it, where they may: for a step which takes the device away.
			/// Those on @p gone_folio and those in @p gone go with it
		static void leaveWaiting(Element *device, QUndoCommand *parent,
								 const QList<Element *> &gone,
								 const Diagram *gone_folio = nullptr);
			/// Not to show the folio of the element: for a link which is not
			/// what the user is working on
		void setQuiet(bool quiet) { m_quiet = quiet; }
		void setGroupIndices(const QMap<Element*, int> &indices) { m_group_indices = indices; }

		void undo() override;
		void redo() override;

	private:
		void setUpNewLink (const QList<Element *> &element_list, bool already_link);
		void makeLink (const QList <Element *> &element_list,
					   bool with_groups = true);
		void updateWaitingIds();

	private:
		Element *m_element;
		bool m_first_redo;
		int m_group_index = -1;
		QMap<Element*, int> m_group_indices;
			/// The partners it was linked to and the contact group, or entry
			/// of a PLC card, it had with each, -1 for none
		QMap<Element*, int> m_groups_before;
			/// The same after redo()
		QMap<Element*, int> m_groups_after;
			/// The ID m_element waits for afterwards, and the own label each
			/// contact had: linked or let go, it waits for no device
		DeviceById::KeptId m_waiting_id;
		QMap<Element*, DeviceById::KeptId> m_labels_before;
		bool m_quiet = false;
		QList<Element *> m_linked_before; //<Linked elements before this command, or when we call "undo"
		QList<Element *> m_linked_after;  //<Linked elements after this command, or when we recall "redo"
};

#endif // LINKELEMENTCOMMAND_H
