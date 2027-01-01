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
#ifndef TERMINALELEMENT_H
#define TERMINALELEMENT_H


#include "element.h"
#include <TerminalStrip/terminalstrip.h>

#include <QPointer>

class QETProject;
class QGraphicsLineItem;
class QGraphicsSimpleTextItem;
class RealTerminal;
/**
	@brief The TerminalElement class
*/
class TerminalElement : public Element
{
		Q_OBJECT
	public:
		TerminalElement(const ElementsLocation &,
				QGraphicsItem * = nullptr, int * = nullptr);
		~TerminalElement() override;
		void initLink(QETProject *project) override;

		QSharedPointer<RealTerminal> realTerminal() const;
		void setParentTerminalStrip(TerminalStrip *strip);
		TerminalStrip *parentTerminalStrip() const;
			/// Its texts that show its strip (%{terminal_strip}...) follow
			/// it: called when this terminal joins or leaves a strip
		void terminalStripChanged();
			/// The other symbols on the folios of the project joined to
			/// the same terminal block (issue #2136)
		QList<TerminalElement *> otherDrawings() const;
			/// Where they are drawn: "12-C4, 14-F2"
		QString otherDrawingsText() const;

			/// The label of its terminal strip, shown beside this terminal
			/// when it is the strip's first on its folio (TerminalStripLabels);
			/// empty hides it
		void setStripLabel(const QString &text,
						   const QColor &color = Qt::black);
		QString stripLabel() const;
		QGraphicsSimpleTextItem *stripLabelItem() const { return m_strip_label; }

			/// A bridge of the terminal strip editor to the next terminal of
			/// the row, as a line in this terminal's coordinates, drawn
			/// behind it (TerminalStripLabels); a null line takes it away
		void setBridgeLine(const QLineF &line);
		QLineF bridgeLine() const;
			/// The row of a terminal strip runs through this height of the
			/// symbol: its kind information "row_y", else its origin
		qreal rowY() const;

	protected:
		QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

	private:
		void placeStripLabel();
		void watchOtherDrawings();
		void updateOtherDrawings();

		QSharedPointer<RealTerminal> m_real_terminal;
		QGraphicsSimpleTextItem *m_strip_label = nullptr;
		QGraphicsLineItem *m_bridge_line = nullptr;
		QPointer<TerminalStrip> m_watched_strip;
		QMetaObject::Connection m_watched_strip_connection;
			/// The folios the other drawings are on, and what is followed
			/// there
		QList<QPointer<Diagram>> m_watched_folios;
		QList<QMetaObject::Connection> m_folio_connections;
			/// Name, installation and location of the strip, and the other
			/// drawings of the block, as the texts show them now
		QStringList m_shown_strip_values{QString(), QString(), QString(), QString()};
};

#endif // TERMINALELEMENT_H
