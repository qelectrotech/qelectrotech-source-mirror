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
#ifndef FORMATPAINTER_H
#define FORMATPAINTER_H

#include <QBrush>
#include <QColor>
#include <QFont>
#include <QHash>
#include <QList>
#include <QPen>
#include <QPointF>
#include <QPointer>
#include <QSharedPointer>
#include <QUndoCommand>

#include <cable/cable.h>
#include <qetgraphicsitem/qetshapeitem.h>
#include <TerminalStrip/GraphicsItem/properties/terminalstriplayoutpattern.h>

class CablePart;
class DiagramTextItem;
class TerminalStripItem;

/**
 * @brief Stores the visual formatting captured from a QetShapeItem
 * (pen, brush, rectangle corner radii, ellipse arc closure).
 */
class ShapeFormatPattern
{
	public:
		ShapeFormatPattern() = default;

		static ShapeFormatPattern fromShape(const QetShapeItem *shape);
		static bool hasPattern();
		static const ShapeFormatPattern &currentPattern();
		static void setCurrentPattern(const ShapeFormatPattern &pattern);
		static void clearPattern();

		QPen pen;
		QBrush brush;
		bool hasCornerRadius = false;
		qreal xRadius = 0;
		qreal yRadius = 0;
		bool hasArcClosure = false;
		QetShapeItem::ArcClosure arcClosure = QetShapeItem::NoClosure;

	private:
		static ShapeFormatPattern s_current_pattern;
		static bool s_has_pattern;
};

/**
 * @brief Undo command that applies a ShapeFormatPattern to one or more QetShapeItems.
 * Each shape's geometry and type are preserved unchanged.
 */
class ApplyShapeFormatCommand : public QUndoCommand
{
	public:
		ApplyShapeFormatCommand(const QList<QetShapeItem *> &shapes,
		                        const ShapeFormatPattern &pattern,
		                        QUndoCommand *parent = nullptr);

		void undo() override;
		void redo() override;

	private:
		struct ShapeChange {
			QPointer<QetShapeItem> item;
			QPen oldPen;
			QBrush oldBrush;
			qreal oldXRadius = 0;
			qreal oldYRadius = 0;
			QetShapeItem::ArcClosure oldArcClosure = QetShapeItem::NoClosure;
			bool applyBrush = false;
			bool applyCornerRadius = false;
			bool applyArcClosure = false;
		};
		ShapeFormatPattern m_pattern;
		QList<ShapeChange> m_changes;
};

/**
 * @brief Stores the visual formatting captured from a Cable / CablePart
 * (field visibility flags, per-field fonts & alignments, label & core offsets).
 * Cable content (designation, type, installation, location, length, comment) is never copied.
 */
class CableFormatPattern
{
	public:
		CableFormatPattern() = default;

		static CableFormatPattern fromCable(const Cable *cable);
		static bool hasPattern();
		static const CableFormatPattern &currentPattern();
		static void setCurrentPattern(const CableFormatPattern &pattern);
		static void clearPattern();

		bool show_designation = true;
		bool show_type = true;
		bool show_installation = true;
		bool show_location = true;
		bool show_length = true;
		QHash<QString, CableTextFormat> texts;
		QPointF text_offset;
		QPointF core_offset;

	private:
		static CableFormatPattern s_current_pattern;
		static bool s_has_pattern;
};

/**
 * @brief Undo command that applies a CableFormatPattern to one or more Cables.
 * Content fields of each cable are preserved unchanged.
 */
class ApplyCableFormatCommand : public QUndoCommand
{
	public:
		ApplyCableFormatCommand(const QList<Cable *> &cables,
		                        const CableFormatPattern &pattern,
		                        QUndoCommand *parent = nullptr);

		void undo() override;
		void redo() override;

	private:
		struct CableChange {
			QPointer<Cable> cable;
			CableProperties oldProps;
			CableProperties newProps;
		};
		QList<CableChange> m_changes;
};

/**
 * @brief Stores the visual layout and draw style captured from a TerminalStripItem.
 */
class TerminalStripFormatPattern
{
	public:
		TerminalStripFormatPattern() = default;

		static TerminalStripFormatPattern fromTerminalStripItem(const TerminalStripItem *item);
		static bool hasPattern();
		static const TerminalStripFormatPattern &currentPattern();
		static void setCurrentPattern(const TerminalStripFormatPattern &pattern);
		static void clearPattern();

		bool isValid() const { return !layout.isNull(); }

		QSharedPointer<TerminalStripLayoutPattern> layout;
		TerminalStripLayoutPattern::DrawStyle drawStyle = TerminalStripLayoutPattern::DrawStyle::Schematic;

	private:
		static TerminalStripFormatPattern s_current_pattern;
		static bool s_has_pattern;
};

/**
 * @brief Undo command that applies a TerminalStripFormatPattern to one or more TerminalStripItems.
 */
class ApplyTerminalStripFormatCommand : public QUndoCommand
{
	public:
		ApplyTerminalStripFormatCommand(const QList<TerminalStripItem *> &items,
		                                const TerminalStripFormatPattern &pattern,
		                                QUndoCommand *parent = nullptr);

		void undo() override;
		void redo() override;

	private:
		struct StripChange {
			QPointer<TerminalStripItem> item;
			QSharedPointer<TerminalStripLayoutPattern> oldLayout;
			TerminalStripLayoutPattern::DrawStyle oldStyle = TerminalStripLayoutPattern::DrawStyle::Schematic;
			QSharedPointer<TerminalStripLayoutPattern> newLayout;
			TerminalStripLayoutPattern::DrawStyle newStyle = TerminalStripLayoutPattern::DrawStyle::Schematic;
		};
		QList<StripChange> m_changes;
};

/**
 * @brief Stores the visual formatting captured from a DiagramTextItem
 * (IndependentTextItem or DynamicElementTextItem). Text content is never copied.
 */
class TextFormatPattern
{
	public:
		TextFormatPattern() = default;

		static TextFormatPattern fromText(const DiagramTextItem *text);
		static bool hasPattern();
		static const TextFormatPattern &currentPattern();
		static void setCurrentPattern(const TextFormatPattern &pattern);
		static void clearPattern();

		QFont font;
		QColor color;
		Qt::Alignment alignment = Qt::AlignLeft;
		qreal rotation = 0;
		qreal textWidth = -1;
		bool hasDynamicProperties = false;
		qreal textHeight = -1;
		bool frame = false;
		bool keepVisualRotation = true;
		bool rotationPointCenter = false;

	private:
		static TextFormatPattern s_current_pattern;
		static bool s_has_pattern;
};

/**
 * @brief Undo command that applies a TextFormatPattern to one or more DiagramTextItems.
 * Text content and positions are preserved unchanged.
 */
class ApplyTextFormatCommand : public QUndoCommand
{
	public:
		ApplyTextFormatCommand(const QList<DiagramTextItem *> &texts,
		                       const TextFormatPattern &pattern,
		                       QUndoCommand *parent = nullptr);

		void undo() override;
		void redo() override;

	private:
		struct TextChange {
			QPointer<DiagramTextItem> item;
			QFont oldFont;
			QColor oldColor;
			Qt::Alignment oldAlignment = Qt::AlignLeft;
			qreal oldRotation = 0;
			qreal oldTextWidth = -1;
			bool isDynamic = false;
			qreal oldTextHeight = -1;
			bool oldFrame = false;
			bool oldKeepVisualRotation = true;
			bool oldRotationPointCenter = false;
		};
		TextFormatPattern m_pattern;
		QList<TextChange> m_changes;
};

#endif // FORMATPAINTER_H
