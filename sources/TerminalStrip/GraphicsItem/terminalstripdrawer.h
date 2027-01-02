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
#ifndef TERMINALSTRIPDRAWER_H
#define TERMINALSTRIPDRAWER_H

#include <QColor>
#include <QPointer>
#include <QStringList>
#include <QUuid>
#include <QVector>

#include "properties/terminalstriplayoutpattern.h"
#include <properties/elementdata.h>

class QPainter;
class TerminalStrip;

namespace TerminalStripDrawer
{
		/// The edge of the strip a wire or a cable core leaves at, when
		/// the side of its connection point says so
		/// (RealTerminal::Side): internal at the top, external at the
		/// bottom. Automatic: where the plan always drew it.
	enum class Edge { Automatic, Top, Bottom };

	struct CableConnection
	{
		QUuid uuid;
		QString name;
		QString wire;
		int slot{-1};
			///True for the stub a shield of that cable comes down by,
			///false for the terminal's own wires: a terminal can be the
			///shield of a cable and have wires of its own at once
		bool shield{false};
		Edge edge{Edge::Automatic};

		QString key() const
		{
			return uuid.isNull() ? QStringLiteral("name:") + name
								 : uuid.toString();
		}
	};

	/**
	 * @brief The hoverTerminal struct
	 * Just a little struct use to know what is the physical and real terminal
	 * when the mouse hover the Xref string of a terminal.
	 * If mouse don't hover a Xref the value is set to -1;
	 */
	struct hoverTerminal{
		int physical{-1};
		int real{-1};
	};

	/**
	 * @brief The XrefRect struct
	 * Where the xref text of a real terminal was drawn, in the coordinates
	 * of the item, with the physical and real index of that terminal.
	 * Filled by paint(): used to make the xref clickable in an exported PDF.
	 */
	struct XrefRect{
		QRectF rect;
		int physical{-1};
		int real{-1};
	};

    class AbstractBridgeInterface
    {
        public:
            AbstractBridgeInterface() {}
            virtual ~AbstractBridgeInterface() {}
            virtual QUuid uuid() const = 0;
				//Which of the four grooves its bar sits in: two bars
				//lying across the same terminals run side by side.
				//Not pure virtual: an implementation without grooves
				//simply sits in the first one.
            virtual int track() const { return 1; }
    };

    class AbstractRealTerminalInterface
    {
        public:
            AbstractRealTerminalInterface() {}
            virtual ~AbstractRealTerminalInterface() {}
            virtual QString label() const = 0;
            virtual bool isBridged() const = 0;
            virtual AbstractBridgeInterface* bridge() const = 0;
				//Every bridge this terminal sits in: several bars may lie
				//across the same terminal, one per groove of the rail, and
				//asking for "the" bridge of a terminal only ever gave back
				//one of them -- the others were never drawn at all. The
				//caller owns the answers.
            virtual QVector<AbstractBridgeInterface *> bridges() const
            {
                QVector<AbstractBridgeInterface *> list;
                if (auto *one = bridge()) {
                    list << one;
                }
                return list;
            }
			virtual QString xref() const = 0;
			//Type and led are only used to draw the symbol of the terminal.
			//They are not pure virtual, so an implementation can ignore them.
			virtual ElementData::TerminalType type() const { return ElementData::TTGeneric; }
			//Form of the terminal (through terminal, multi-level...), the second
			//choice of the Terminal page beside the type: what the terminal is
			//built as, and what the strip draws because of it
		virtual ElementData::TerminalForm form() const { return ElementData::TFormNone; }
			virtual bool isLed() const { return false; }
			//Cable (hose) connected to the terminal, drawn under the strip.
			virtual QString cable() const { return QString(); }
			virtual QString cableWire() const { return QString(); }
			virtual QStringList cableCoreTargets(const QString &, const QUuid &,
												 int) const { return {}; }
			//Type, part number, length and free cores of that cable
			virtual QStringList cableDetails(const QUuid &) const { return {}; }
			virtual QVector<CableConnection> cableConnections() const
			{
				const QString name = cable();
				if (name.isEmpty()) return {};
				return {{QUuid(), name, cableWire()}};
			}
			virtual bool isShield() const { return false; }
			//Installation, Location and Label (BMK) of the piece the cable
			//goes to at its far end -- the same three fields the cable list
			//shows for a target -- drawn in a box under the cable. Empty
			//when the terminal has no cable, or when the cable lands on
			//nothing past the strip's own terminals.
			virtual QVector<QString> cableTarget() const { return QVector<QString>(); }
			virtual QVector<QString> cableTarget(const QUuid &) const
			{
				return cableTarget();
			}
			//One entry per wire of the terminal which is no core of a
			//cable: what the wire's other end is called ("12K1:A1"), and
			//what it is made of in the order type, colour and section
			//with the empty ones left out. A terminal with a twin sleeve
			//carries two wires and gets two entries; empty when it has
			//none -- a cable says all of that itself and is drawn under
			//the strip.
			struct Wire
			{
				QString target;
				QStringList definition;
					//The clamping point of the terminal block the wire
					//lands on, from 1; 0 when unknown (issue #2136)
				int clamping_point{0};
				Edge edge{Edge::Automatic};
					//Where the symbol the wire is drawn on is ("12-C4"),
					//for a terminal drawn by several joined symbols
				QString place;
			};
			virtual QVector<Wire> wires() const { return QVector<Wire>(); }
			//How many clamping points the terminal block has, 0 when unknown
			virtual int clampingPointCount() const { return 0; }
			//Whether the terminal has a wire of its own at all, whatever
			//there is to say about it: the stub is drawn for every one of
			//them, like the cables get one.
			virtual bool hasWire() const { return false; }
			//Whether the edge of the wires is to be asked at all: only in
			//a project which gives its terminals an internal and an
			//external side
			virtual bool usesEdges() const { return false; }
			//Color and width (mm) of the terminal, only used to draw the terminal.
			//An invalid color means "no override" : the default color of the type is used.
			//A width <= 0 means "unknown" : the default width of the layout is used.
			virtual QColor color() const { return QColor(); }
			//Second color of a two-tone color (like green/yellow), drawn as stripes over color()
			virtual QColor stripeColor() const { return QColor(); }
			virtual qreal widthMm() const { return 0; }
			//Label of the terminal chosen in the catalog (TerminalCatalog), empty if unknown.
			//The realistic styles draw its clamp (screw or push-in) instead of the one of the layout.
			virtual QString catalogEntry() const { return QString(); }
			//A separator plate is mounted after the terminal (drawn by the realistic styles)
			virtual bool hasSeparatorAfter() const { return false; }
			//An end stop is mounted after the terminal
			virtual bool hasEndStopAfter() const { return false; }
			//The stage of the terminal within its block: 0 at the foot (the
			//PE of a multi-level one), the ones above count up. The realistic
			//styles work the size of a level column and the row it stands in
			//out of it, so that the stages of two terminals of the strip stand
			//at the same height whatever the number of levels they have.
			virtual int stage() const { return 0; }
    };

	class AbstractPhysicalTerminalInterface
	{
		public:
			AbstractPhysicalTerminalInterface() {}
			virtual ~AbstractPhysicalTerminalInterface() {}
			virtual QVector<QSharedPointer<AbstractRealTerminalInterface>> realTerminals() const = 0;
	};

		///The cables of a project which have a shield drawn: @a ring
		///the ones a strip draws a ring around, @a pe the ones whose
		///shield lands on no terminal at all and goes to the earth
		///instead -- a shield landing on a terminal of another strip is
		///drawn as that terminal's shield, not as PE
	struct ShieldedCables
	{
		QVector<QUuid> ring;
		QVector<QUuid> pe;
	};

	class AbstractTerminalStripInterface
	{
		public:
			AbstractTerminalStripInterface() {}
			virtual ~AbstractTerminalStripInterface() {}
			virtual QString installation() const = 0;
			virtual QString location() const = 0;
			virtual QString name() const = 0;
			virtual bool cableAbove(const QString &) const { return false; }
			//Which cables of the project have a shield drawn, and of
			//those which go to the earth because their shield lands on
			//no terminal at all
		virtual ShieldedCables shieldsOf() const { return {}; }
			/**
				Whether the levels of a multi-level terminal are drawn
				highest first, from the left, rather than foot first:
				a setting of the project (Project properties > Terminal
				plan), read at every drawing. The levels of a block are
				then handed over in that order, and the slot a level
				stands in is worked out from the foot of the block
				anyway, so the foot keeps its height whatever the order
				is.
			*/
		virtual bool levelsReversed() const { return false; }
			virtual QVector<QSharedPointer<AbstractPhysicalTerminalInterface>> physicalTerminal() const = 0;
	};

		/// One part of a terminal strip: the terminals from one of them
		/// on, a few of them, so a strip too long for the width asked
		/// for is drawn as several drawings of a part each.
	struct StripSection
	{
		int first{0};	//Index of the first physical terminal of the part
		int count{-1};	//How many terminals it holds, -1 for all of them
	};

	/**
	 * @brief The SectionStrip class
	 * The same terminals as another strip, but only those of one part
	 * of them: what a TerminalStripItem which draws a part of a long
	 * strip hands over to the drawer.
	 */
	class SectionStrip : public AbstractTerminalStripInterface
	{
		public:
			SectionStrip(const QSharedPointer<AbstractTerminalStripInterface> &strip,
						 int first, int count);

			QString installation() const override;
			QString location() const override;
			QString name() const override;
			bool cableAbove(const QString &key) const override;
			ShieldedCables shieldsOf() const override;
			bool levelsReversed() const override;
			QVector<QSharedPointer<AbstractPhysicalTerminalInterface>> physicalTerminal() const override;

		private:
			QSharedPointer<AbstractTerminalStripInterface> m_strip;
			int m_first{0};
			int m_count{-1};
	};

		/// How the terminals of @a strip fall into parts when each is
		/// drawn no wider than @a max_width in the given style: the
		/// break falls after the last whole terminal which fits, and a
		/// terminal wider than @a max_width gets a part of its own. A
		/// strip which fits is one part of all its terminals. The width
		/// of a part is the width of the drawing of it, header and
		/// terminals included, and without the list of its cables,
		/// which is as wide under one terminal as under many. With a
		/// @a max_height, a part drawn higher than it gets fewer
		/// terminals when that helps. Only the @a count terminals from
		/// @a first on, -1 for all that follow it.
	QVector<StripSection> calculateSections(
			const QSharedPointer<AbstractTerminalStripInterface> &strip,
			const QSharedPointer<TerminalStripLayoutPattern> &pattern,
			TerminalStripLayoutPattern::DrawStyle style,
			qreal max_width, qreal max_height = 0,
			int first = 0, int count = -1);

	class TerminalStripDrawer
	{
		public:
			TerminalStripDrawer(QSharedPointer<AbstractTerminalStripInterface> strip = QSharedPointer<AbstractTerminalStripInterface> { nullptr },
								QSharedPointer<TerminalStripLayoutPattern> layout = QSharedPointer<TerminalStripLayoutPattern>());

			void setStrip(QSharedPointer<AbstractTerminalStripInterface> strip);
			void paint(QPainter *painter);
			QRectF boundingRect() const;
				/// boundingRect() without the list of the cables
			QRectF drawingRect() const;
				/// The strip itself -- the header and the terminals --
				/// without the room around it for the wires and the
				/// cables: what the placement of a plan on a folio
				/// counts
			QRectF bodyRect() const;

			void setLayout(QSharedPointer<TerminalStripLayoutPattern> layout);
			bool haveLayout() const;

			void setPreviewDraw(bool draw = true);

			void setDrawStyle(TerminalStripLayoutPattern::DrawStyle style);
			TerminalStripLayoutPattern::DrawStyle drawStyle() const;

			void setMouseHoverPos(const QPointF &pos);
			bool mouseHoverXref() const;
			bool needUpdate();
			hoverTerminal hoveredXref() const;
			hoverTerminal xrefAt(const QPointF &pos) const;
			QVector<XrefRect> xrefRects() const;

        private:
			QStringList cableDetails(qreal width) const;
			void paintCableDetails(QPainter *painter) const;
            qreal height() const;
            qreal width() const;

        private:
            QSharedPointer <AbstractTerminalStripInterface> m_strip;
            QSharedPointer<TerminalStripLayoutPattern> m_pattern;
            bool m_preview_draw { false };
			TerminalStripLayoutPattern::DrawStyle m_draw_style { TerminalStripLayoutPattern::DrawStyle::Schematic };
			QPointF m_mouse_hover_pos;
			QRectF m_united_xref_text_rect;
			bool m_last_mouse_pos_in_xrefs_rect{false};
			hoverTerminal m_hovered_xref;
			QVector<XrefRect> m_xref_rects;
    };
}

#endif // TERMINALSTRIPDRAWER_H
