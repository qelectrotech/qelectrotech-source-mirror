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
#ifndef CONDUCTOR_PROPERTIES_H
#define CONDUCTOR_PROPERTIES_H

#include "conductordashpattern.h"
#include "properties/terminaldata.h"
#include "qet.h"
#include <QColor>
#include <QSettings>
#include <QUuid>

class QPainter;

/**
	@brief The SingleLineProperties class
	This class represents the properties of a singleline conductor.
*/
class SingleLineProperties {
	public:
	SingleLineProperties();
	virtual ~SingleLineProperties();

	void setPhasesCount(int);
	unsigned short int phasesCount();
	bool isPen() const;
	void draw(QPainter *, QET::ConductorSegmentType, const QRectF &);
	void toXml(QDomElement &) const;
	QList<QPair<QString, QString>> attributes() const;
	void fromXml(QDomElement &);
	void toSettings(QSettings &, const QString & = QString()) const;
	void fromSettings(QSettings &, const QString & = QString());

	/// Whether the singleline conductor should display the ground symbol
	bool hasGround;
	/// Whether the singleline conductor should display the neutral symbol
	bool hasNeutral;
	/// Protective Earth Neutral: visually merge neutral and ground
	bool is_pen;

	int operator==(const SingleLineProperties &) const;
	int operator!=(const SingleLineProperties &) const;

	private:
	unsigned short int phases;
	void drawGround (QPainter *, QET::ConductorSegmentType, QPointF, qreal);
	void drawNeutral(QPainter *, QPointF, qreal);
	void drawPen(QPainter *, QET::ConductorSegmentType, QPointF, qreal);
};

/**
	@brief The ConductorProperties class
	This class represents the functional properties of a particular conductor,
	i.e. properties other than path and terminals.
*/
class ConductorProperties
{
	public:
		ConductorProperties();
		virtual ~ConductorProperties();

			/**
				@brief The ConductorType enum Represents
				the kind of a particular conductor:
				Single: singleline symbols, no text input
				Multi: text input, no symbol
			*/
		enum ConductorType { Single, Multi };


		//Attributes
		ConductorType type;

			/// The medium the conductor carries, with the same words as its
			/// terminals (TerminalData::Medium): electrical, as every
			/// conductor was, or a pipe, a signal. Written only when it is
			/// not electrical. Conductor::setProperties() keeps the medium a
			/// conductor has: other properties applied to it never turn a
			/// wire into a pipe or back.
		TerminalData::Medium m_medium = TerminalData::Electrical;

		QColor
		color,
		m_color_2,
		text_color;

		QString
		text,
		m_function,
		m_tension_protocol,
		m_wire_color,
		m_wire_section,
		m_formula,
		m_bus,
		m_cable,
			/// Name of the project potential type (L, N, PE...) this
			/// conductor's potential has, empty when it has none. Drawn
			/// from the project's PotentialTypes when that is turned on.
		m_potential_type;

			/// The kind of wire this conductor is made of (H05V-K,
			/// H07V-K ...), free text, empty when none is set
		QString m_conductor_type;

			/// The cable of the project this conductor is a core of, null
			/// when it belongs to no cable. The text shown in m_cable is
			/// generated from the cable and never typed in: this reference
			/// plus the slot below is all it takes to work it out again.
		QUuid m_cable_uuid;
			/// Which core of that cable this conductor shows, -1 when none
		int m_cable_slot = -1;
			/// m_wire_section is the cross-section that cable gives its
			/// cores, not one the user gave this wire: it goes again with
			/// the reference, or when the cable has none any more
		bool m_section_from_cable = false;
			/// While m_section_from_cable is set: the section this wire
			/// held of its own when its cable gave it one, which it shows
			/// again when the cable's goes. Empty when it held none
		QString m_section_under_cable;
		void dropCableSection();
		void keepCableOf(const ConductorProperties &wire);

		int
		text_size,
		m_dash_size = 1;

		double
		cond_size,
		verti_rotate_text,
		horiz_rotate_text;

		bool
		m_show_text,
		m_one_text_per_folio,
		m_bicolor = false;

			/// A slanted stroke across the conductor with its colour
			/// and section beside it (ConductorDefinitionMark), and where
			/// it stands, as a share of the conductor's length from its
			/// start (0 to 1), so it keeps its place when the conductor
			/// gets longer or shorter; -1 is the middle of its longest
			/// stretch
		bool m_definition_mark = false;
		qreal m_definition_mark_at = -1;
			/// The stroke stands in for the conductor's own text
		bool m_definition_mark_hides_text = false;
			/// The conductor's text is also written at each end, along
			/// the wire (ConductorEndLabels)
		bool m_end_labels = false;

			/// True when an edit made on the whole potential must leave
			/// this conductor alone (@see ConductorPropertiesDialog).
			/// It is a property of this conductor only and no edit copies
			/// it over: applyChanges(), applyNodePropertiesChange() and
			/// applyTensionProtocolChange() all leave it as it is, so
			/// the block never spreads to the other conductors of the
			/// potential. False for every conductor not marked so, which
			/// is how a project made before this existed reads back.
		bool m_block_global_overwrite = false;

		Qt::Alignment
		m_horizontal_alignment = Qt::AlignBottom,
		m_vertical_alignment = Qt::AlignRight;

		Qt::PenStyle style;
			/// Lengths of the dashes, used only when enabled
		ConductorDashPattern m_dash_pattern;

		SingleLineProperties singleLineProperties;

		// methods
		void toXml(QDomElement &) const;
		QList<QPair<QString, QString>> attributes() const;
		void fromXml(QDomElement &);
		void toSettings(QSettings &, const QString & = QString()) const;
		void fromSettings(QSettings &, const QString & = QString());
		static QString typeToString(ConductorType);
		void applyForEqualAttributes(QList<ConductorProperties> list);
		bool followDrawingStandard(bool iec);
		void applyChanges(const ConductorProperties &before,
				  const ConductorProperties &after);
		void applyTensionProtocolChange(const ConductorProperties &before,
					      const ConductorProperties &after);
		void applyNodePropertiesChange(const ConductorProperties &before,
					      const ConductorProperties &after);
		void applyAgreedNodeProperties(const QList<ConductorProperties> &list);
			/**
				Copy into this the fields a node lets through as they
				stand in @p from -- the voltage / protocol and the
				drawing of the wire (@see applyNodePropertiesChange),
				whatever they are. Where those fields say nothing of
				the change that was made, applyNodePropertiesChange()
				leaves them out; this takes them all, so that one
				drawing is given to a set of wires however they stood
				before (@see BridgeManager::writeInformation).
			*/
		void copyNodeProperties(const ConductorProperties &from);

			/**
				@brief sameValuesAs
				Whether @p other holds every field this does, the block
				of a global overwrite excepted. The comparisons that ask
				whether the wires of a potential all hold the same
				properties must not be answered by that block, which
				marks one wire and never travels
				(@see m_block_global_overwrite).
				@param other : the properties to compare with
			*/
		bool sameValuesAs(const ConductorProperties &other) const;

			/**
				@brief withoutBlock
				@return these properties without the block of a global
				overwrite: what a conductor being created takes from an
				existing potential, so the new conductor is never born
				blocking (@see m_block_global_overwrite)
			*/
		ConductorProperties withoutBlock() const;

		static ConductorProperties defaultProperties();
		static ConductorProperties defaultsFor(TerminalData::Medium medium,
						       const ConductorProperties &electrical);
		ConductorProperties withElectricalFieldsOf(const ConductorProperties &own) const;

		// operators
		bool operator==(const ConductorProperties &) const;
		bool operator!=(const ConductorProperties &) const;

	private:
		void readStyle(const QString &);
		QString writeStyle() const;
};

Q_DECLARE_METATYPE(ConductorProperties)

#endif
