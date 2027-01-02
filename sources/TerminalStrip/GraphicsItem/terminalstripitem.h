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
#ifndef TERMINALSTRIPITEM_H
#define TERMINALSTRIPITEM_H

#include <QGraphicsObject>
#include <QList>
#include <QRectF>
#include <QUuid>

#include "terminalstripdrawer.h"
#include <qetgraphicsitem/qetgraphicsitem.h>

class Diagram;
class Element;
class QETProject;
class TerminalStrip;
class PhysicalTerminal;
class RealTerminal;
namespace TerminalStripDrawer {class DevicePinPlanStrip;}

class TerminalStripItem : public QetGraphicsItem
{
		friend class TerminalStripItemXml;

		Q_OBJECT
			///The drawing style as an int, for QPropertyUndoCommand
		Q_PROPERTY(int drawStyleIndex READ drawStyleIndex WRITE setDrawStyleIndex)

	public:
			/// The room around the drawing within boundingRect()
		static constexpr qreal drawing_margin{5};

		TerminalStripItem(QPointer<TerminalStrip> strip, QGraphicsItem *parent = nullptr);
		TerminalStripItem(QGraphicsItem *parent = nullptr);

		void setTerminalStrip(TerminalStrip *strip);
		QPointer<TerminalStrip> terminalStrip() const;
			/// The drawing of the strip itself -- the header and the
			/// terminals -- without the room around it for the wires
			/// and the cables: what the placement of a plan on a folio
			/// counts
		QRectF planRect() const;
			/// Draw only one part of the terminals of the strip: the
			/// ones from @p first on, @p count of them, the way a strip
			/// too long for one drawing is broken at placement. A
			/// @p count of -1 means all of them, which is what an item
			/// placed without a break draws.
		void setSection(int first, int count);
		int sectionFirst() const;
		int sectionCount() const;
			/// True when this item draws only one part of a strip
			/// broken at placement
		bool isSection() const;
			///Draw the pin plan of a connector drawn as a device (a head
			///symbol with its pins) instead of a terminal strip
		void setDevice(Element *head);
		QPointer<Element> device() const;
			///The uuid of the device of the plan, even when it is not on a
			///folio loaded yet; null for the plan of a terminal strip
		QUuid deviceUuid() const;
			///What tells this plan from the others, in the saved project
		QUuid uuid() const {return m_uuid;}
		void setUuid(const QUuid &uuid);
		void newUuid() {setUuid(QUuid::createUuid());}

		enum {Type = UserType + 1011};
		int type() const override {return Type;}

		void paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget) override;
		QRectF boundingRect() const override;
		QString name() const override;

		void hoverMoveEvent(QGraphicsSceneHoverEvent *event) override;
		void hoverLeaveEvent(QGraphicsSceneHoverEvent *event) override;
        void mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event) override;
        void refreshPending();
        void setLayout(QSharedPointer<TerminalStripLayoutPattern> layout);
		void setDrawStyle(TerminalStripLayoutPattern::DrawStyle style);
		TerminalStripLayoutPattern::DrawStyle drawStyle() const;
		int drawStyleIndex() const;
		void setDrawStyleIndex(int index);

		/**
		 * @brief The PdfRef struct
		 * One xref of the plan which leads to an element: used to make
		 * it a clickable link in an exported PDF.
		 */
		struct PdfRef
		{
				///The folio of the element the xref points at
			Diagram *diagram = nullptr;
				///Where the text of the xref stands on the folio of this item
			QRectF here;
				///Where the element stands on its folio
			QRectF there;
		};
		QList<PdfRef> pdfRefs() const;

	public:
			///The size of the drawing may have changed -- the strip got
			///another terminal, or what is drawn above it changed with
			///the wires -- so the item reports its size again and draws
			///itself anew.
		void refreshGeometry();

	signals:
			///Something saved with this plan changed, other than its place
		void changed();

	private:
		void setDefaultLayout();
		void connectDevice(Element *head);
		QETProject *project() const;
		QString xrefToolTip(const TerminalStripDrawer::hoverTerminal &terminal) const;
		void connectStrip(TerminalStrip *strip);
		void stripChanged();
			/// The physical terminal the drawer reports @p drawer_index
			/// for: the drawer reads only the terminals of the section,
			/// so the first one of it stands ahead of the answer
		QSharedPointer<PhysicalTerminal> terminalAt(int drawer_index) const;
			/// The real terminal the drawer reports as the level @p level
			/// of the terminal @p drawer_index: it counts the levels in
			/// the order they are drawn, which the project may reverse
		QSharedPointer<RealTerminal> realTerminalAt(int drawer_index, int level) const;
			/// Hand the strip -- the whole one, or only the terminals of
			/// the section -- over to the drawer
		void updateDrawerStrip();

	private:
		QPointer<TerminalStrip> m_strip;
		QPointer<Element> m_device;
		QSharedPointer<TerminalStripDrawer::DevicePinPlanStrip> m_device_plan;
		QUuid m_pending_device_uuid;
		QUuid m_uuid{QUuid::createUuid()};
		QList<QMetaObject::Connection> m_strip_connections;
        TerminalStripDrawer::TerminalStripDrawer m_drawer;
        QUuid m_pending_strip_uuid;
			//The terminals drawn by this item, when it draws only a
			//part of a strip broken at placement
		int m_section_first{0};
		int m_section_count{-1};
};

#endif // TERMINALSTRIPITEM_H
