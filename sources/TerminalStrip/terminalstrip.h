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
#ifndef TERMINALSTRIP_H
#define TERMINALSTRIP_H

#include <QObject>
#include <QPointer>
#include <QColor>

#include "terminalstripdata.h"
#include <properties/elementdata.h>
#include <TerminalStrip/GraphicsItem/terminalstripdrawer.h>

class Element;
class RealTerminal;
class QETProject;
class PhysicalTerminal;
class TerminalStripIndex;
class TerminalElement;
class TerminalStrip;
class TerminalStripBridge;

/**
 * @brief The TerminalStrip class
 * This class hold all the datas and configurations
 * of a terminal strip (but the not the visual aspect).
 * A terminal strip have some informations (name comment etc...)
 * and is composed by one or several PhysicalTerminal.
 */
class TerminalStrip : public QObject
{
	friend class TerminalStripModel;
	friend class RealTerminalData;
	friend class EditBridgeMembersCommand;
	friend class CreateStripBridgeCommand;

	Q_OBJECT

	public:
	signals:
		void orderChanged(); //Emitted when the order of the physical terminal is changed
		void bridgeChanged();
		void bridgeColorChanged(QSharedPointer<TerminalStripBridge> bridge);
			//Emitted when the data of the strip (name...) or of one of its
			//terminals (width, color, type...) is changed : what is drawn changes
		void dataChanged();
			//Emitted when a symbol of a terminal drawn by several joined
			//symbols is somewhere else now, or its folio has another number
		void drawingPlacesChanged();
	public:

		TerminalStrip(QETProject *project);

		TerminalStrip(const QString &installation,
					  const QString &location,
					  const QString &name,
					  QETProject *project);

		void setInstallation(const QString &installation);
		QString installation() const {return m_data.m_installation;}
		void setLocation(const QString &location);
		QString location() const {return m_data.m_location;}
		void setName(const QString &name);
		QString name() const {return m_data.m_name;}
		void setComment(const QString &comment);
		QString comment() const {return m_data.m_comment;}
		void setDescription(const QString &description);
		QString description() const {return m_data.m_description;}
		void setKind(TerminalStripData::Kind kind);
		TerminalStripData::Kind kind() const {return m_data.m_kind;}
			///Device type of a connector (the name of a type of the project), empty = none
		void setDeviceType(const QString &name);
		QString deviceType() const {return m_data.m_device_type;}
		bool isConnector() const {return m_data.m_kind != TerminalStripData::Kind::Terminals;}
			///Manufacturer of the terminals proposed by the editor, empty = all
		QString manufacturer() const {return m_data.m_manufacturer;}
		QUuid uuid() const {return m_data.m_uuid;}
		QETProject *project() const;

		TerminalStripData data() const;
		bool cableAbove(const QString &key) const { return m_data.cableAbove(key); }
			///Which cables of the project have a shield drawn, and of
			///those which go to the earth because their shield lands on
			///no terminal at all: a shield landing on a terminal of this
			///strip or of another one is drawn as that terminal's
			///shield, never as earth
		TerminalStripDrawer::ShieldedCables shieldsOf() const;
		void setData(const TerminalStripData &data);
		void terminalDataChanged();

		bool addTerminal (QSharedPointer<RealTerminal> real_t);
		void addTerminals (QVector<QSharedPointer<RealTerminal>> real_t_vector);
			///Like addTerminals(), but each terminal goes in at @a pos
			///rather than at the end: the terminals before it keep their place
		void insertRealTerminals(int pos, QVector<QSharedPointer<RealTerminal>> real_t_vector);
		void addAndGroupTerminals (const QVector<QVector<QSharedPointer<RealTerminal>>> &real_t_vector);
		bool removeTerminal (QSharedPointer<RealTerminal> real_t);
			///Take @p real_t out of this strip because its symbol is
			///deleted: a level drawn on other folios stays, drawn by its
			///next drawing (issue #2136)
		bool removeDeletedTerminal (QSharedPointer<RealTerminal> real_t);
		void removeTerminals (QVector<QSharedPointer<RealTerminal>> real_t_vector);
		bool addTerminal    (Element *terminal);
		bool removeTerminal (Element *terminal);
		bool addTerminal   (QSharedPointer<PhysicalTerminal> phy_t);
		void addTerminals (QVector<QSharedPointer<PhysicalTerminal>> phy_t_vector);
		bool removeTerminal (QSharedPointer<PhysicalTerminal> phy_t);
		void removeTerminals (QVector<QSharedPointer<PhysicalTerminal>> phy_t_vector);
		QVector<QSharedPointer<PhysicalTerminal>> insertSpareTerminals(int pos, const QVector<QSharedPointer<RealTerminal>> &spare_terminals);
		void insertTerminals(int pos, const QVector<QSharedPointer<PhysicalTerminal>> &phy_t_vector);

		int pos(const QSharedPointer<PhysicalTerminal> &terminal) const;
		int physicalTerminalCount() const;
		QSharedPointer<PhysicalTerminal> physicalTerminal(int index) const;
		QSharedPointer<PhysicalTerminal> physicalTerminal(const QUuid &uuid) const;
		QVector<QSharedPointer<PhysicalTerminal>> physicalTerminal() const;
		QSharedPointer<RealTerminal> realTerminalForUuid(const QUuid &uuid) const;
		QVector<QSharedPointer<RealTerminal>> realTerminals() const;

		bool setOrderTo(const QVector<QSharedPointer<PhysicalTerminal>> &sorted_vector);
		bool groupTerminals(const QSharedPointer<PhysicalTerminal> &receiver_terminal, const QVector<QSharedPointer<RealTerminal>> &added_terminals);
		void unGroupTerminals(const QVector<QSharedPointer<RealTerminal>> &terminals_to_ungroup);
		bool setLevel(const QSharedPointer<RealTerminal> &real_terminal, int level);

			///Join @p drawings to the level of @p head: each becomes one
			///more drawing of that terminal, on its own folio, and leaves
			///its own place in the strip (issue #2136)
		bool canJoinTerminals(
				const QSharedPointer<RealTerminal> &head,
				const QVector<QSharedPointer<RealTerminal>> &drawings) const;
		bool joinTerminals(
				const QSharedPointer<RealTerminal> &head,
				const QVector<QSharedPointer<RealTerminal>> &drawings);
			///Each joined drawing of @p drawings becomes a terminal of its
			///own again, placed after its block
		bool unjoinTerminals(
				const QVector<QSharedPointer<RealTerminal>> &drawings);

			///The joins "Join terminals with the same label" proposes:
			///for every label two or more terminals of this strip share,
			///the first of them in the strip and the others that may join
			///it (@sa canJoinTerminals). Labels never join anything by
			///themselves (issue #2136).
		QVector<QPair<QSharedPointer<RealTerminal>,
				QVector<QSharedPointer<RealTerminal>>>> sameLabelJoins() const;

			///Where every terminal of the strip is: its blocks in order,
			///the levels and joined drawings of each. What an undo of a
			///join puts back.
		struct Layout
		{
			QVector<QSharedPointer<PhysicalTerminal>> order;
			QVector<QVector<QSharedPointer<RealTerminal>>> levels;
			QVector<QVector<QPair<QSharedPointer<RealTerminal>,
					QSharedPointer<RealTerminal>>>> joined;
		};
		Layout layout() const;
			///The layout of this strip with its terminals in @p blocks
		Layout layoutOf(const QVector<QVector<QSharedPointer<RealTerminal>>> &blocks) const;
		bool hasJoinedDrawings() const;
		void restoreLayout(const Layout &layout);

		bool isBridgeable(const QVector<QSharedPointer<RealTerminal>> &real_terminals) const;
		bool isBridgeable(QSharedPointer<TerminalStripBridge> bridge, const QVector<QSharedPointer<RealTerminal>> &real_terminals) const;
		bool setBridge(const QVector<QSharedPointer<RealTerminal>> &real_terminals);
			///Take @p bridge out of this strip and put it back: what the
			///deletion of a terminal needs when the bridge it leaves has
			///too few terminals left to be a bridge any more
		void removeBridge(const QSharedPointer<TerminalStripBridge> &bridge);
		void restoreBridge(const QSharedPointer<TerminalStripBridge> &bridge);
		QSet<int> reservedBridgeTracks(int first, int last) const;
		QList<int> availableBridgeTracks(const QVector<QSharedPointer<RealTerminal>> &members,
				const QSharedPointer<TerminalStripBridge> &ignore = {}) const;
		bool canSetBridgeMembers(const QSharedPointer<TerminalStripBridge> &bar,
								 const QVector<QSharedPointer<RealTerminal>> &members) const;
		bool setBridge(const QSharedPointer<TerminalStripBridge> &bridge, const QVector<QSharedPointer<RealTerminal>> &real_terminals);
		void unBridge(const QVector<QSharedPointer<RealTerminal>> &real_terminals);
		bool canUnBridge(const QVector <QSharedPointer<RealTerminal>> &real_terminals) const;

			/**
				A bridge the drawing brought here: the bridges drawn on the
				plan become bridges of this strip when its terminals are
				sorted, and what the drawing says, those bridges say. They
				are read-only here -- only the bridges he set by hand are
				his to change.
			*/
		struct DrawingBridge
		{
				///The drawn bridge it comes from
			QUuid source;
			QVector<QSharedPointer<RealTerminal>> real_terminals;
			QColor color;
				///Which of the four grooves its bar sits in
			int track = 1;
		};
		QList<DrawingBridge> automaticBridges() const;
		void setAutomaticBridges(const QList<DrawingBridge> &bridges);
			/// Every bridge of this strip -- the ones set here by hand
			/// and the ones the drawing brought in
		QVector<QSharedPointer<TerminalStripBridge>> bridges() const {return m_bridge;}
			/// Replace every bridge of this strip with @p bridges
		void setBridges(const QVector<QSharedPointer<TerminalStripBridge>> &bridges);

			/**
				Every bridge this terminal sits in: a terminal may lie
				under several bars at once -- they run side by side in the
				grooves of the rail -- and asking for "the" bridge of a
				terminal only ever gave back one of them, so the others
				were never drawn at all.
			*/
		QVector<QSharedPointer<TerminalStripBridge>> bridgesOf(
				const QSharedPointer<RealTerminal> &real_terminal) const;

	private:
		QSharedPointer<TerminalStripBridge> createIndependentBridge(
				const QVector<QSharedPointer<RealTerminal>> &members, int track, const QColor &color);
		void restoreIndependentBridge(const QSharedPointer<TerminalStripBridge> &bar);
		void removeIndependentBridge(const QSharedPointer<TerminalStripBridge> &bar);
		void setBridgeMembers(const QSharedPointer<TerminalStripBridge> &bar,
							  const QVector<QSharedPointer<RealTerminal>> &members);
			///The first groove (1 to 4) no bar of a bridge lying across
			///the same terminals already sits in
		int freeTrackFor(const QVector<QSharedPointer<RealTerminal>> &real_terminals) const;

	public:
		QSharedPointer<TerminalStripBridge> isBridged(const QSharedPointer<RealTerminal> real_terminal) const;
			///True when at least one bridge joins terminals of this strip :
			///the bridge cells of the terminal strip editor are the only thing
			///drawn from them (see TerminalStripModel::bridgePixmapFor)
		bool hasBridges() const { return !m_bridge.isEmpty(); }
		QSharedPointer<TerminalStripBridge> bridgeFor (const QVector<QSharedPointer<RealTerminal>> &terminal_vector) const;

		QSharedPointer<RealTerminal> previousTerminalInLevel(const QSharedPointer<RealTerminal> &real_terminal) const;
		QSharedPointer<RealTerminal> nextTerminalInLevel(const QSharedPointer<RealTerminal> &real_terminal) const;
		QSharedPointer<RealTerminal> previousRealTerminal(const QSharedPointer<RealTerminal> &real_terminal) const;
		QSharedPointer<RealTerminal> nextRealTerminal(const QSharedPointer<RealTerminal> &real_terminal) const;

		static QString xmlTagName() {return QStringLiteral("terminal_strip");}
		QDomElement toXml(QDomDocument &parent_document);
		bool fromXml(QDomElement &xml_element);

	private:
		TerminalStripData m_data;
		QPointer<QETProject> m_project;
		QVector<QSharedPointer<PhysicalTerminal>> m_physical_terminals;
		QVector<QSharedPointer<TerminalStripBridge>> m_bridge;
};

#endif // TERMINALSTRIP_H
