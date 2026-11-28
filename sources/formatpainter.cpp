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
#include "formatpainter.h"

#include <QObject>
#include <QSet>

#include <qetgraphicsitem/diagramtextitem.h>
#include <qetgraphicsitem/dynamicelementtextitem.h>
#include <qetgraphicsitem/independenttextitem.h>
#include <TerminalStrip/GraphicsItem/terminalstripitem.h>

// ============================================================================
// ShapeFormatPattern & ApplyShapeFormatCommand
// ============================================================================

ShapeFormatPattern ShapeFormatPattern::s_current_pattern;
bool ShapeFormatPattern::s_has_pattern = false;

ShapeFormatPattern ShapeFormatPattern::fromShape(const QetShapeItem *shape)
{
	ShapeFormatPattern p;
	if (!shape) return p;

	p.pen = shape->pen();
	p.brush = shape->brush();
	if (shape->shapeType() == QetShapeItem::Rectangle) {
		p.hasCornerRadius = true;
		p.xRadius = shape->XRadius();
		p.yRadius = shape->YRadius();
	}
	if (shape->shapeType() == QetShapeItem::Ellipse) {
		p.hasArcClosure = true;
		p.arcClosure = shape->arcClosure();
	}
	return p;
}

bool ShapeFormatPattern::hasPattern()
{
	return s_has_pattern;
}

const ShapeFormatPattern &ShapeFormatPattern::currentPattern()
{
	return s_current_pattern;
}

void ShapeFormatPattern::setCurrentPattern(const ShapeFormatPattern &pattern)
{
	s_current_pattern = pattern;
	s_has_pattern = true;
}

void ShapeFormatPattern::clearPattern()
{
	s_current_pattern = ShapeFormatPattern();
	s_has_pattern = false;
}

ApplyShapeFormatCommand::ApplyShapeFormatCommand(const QList<QetShapeItem *> &shapes,
                                                 const ShapeFormatPattern &pattern,
                                                 QUndoCommand *parent) :
	QUndoCommand(QObject::tr("Apply shape format"), parent),
	m_pattern(pattern)
{
	QSet<QetShapeItem *> seen;
	for (QetShapeItem *shape : shapes) {
		if (!shape || seen.contains(shape)) continue;
		seen.insert(shape);
		ShapeChange ch;
		ch.item = shape;
		ch.oldPen = shape->pen();
		ch.oldBrush = shape->brush();
		ch.oldXRadius = shape->XRadius();
		ch.oldYRadius = shape->YRadius();
		ch.oldArcClosure = shape->arcClosure();
		ch.applyBrush = (shape->shapeType() != QetShapeItem::Line);
		ch.applyCornerRadius = (pattern.hasCornerRadius && shape->shapeType() == QetShapeItem::Rectangle);
		ch.applyArcClosure = (pattern.hasArcClosure && shape->shapeType() == QetShapeItem::Ellipse);
		m_changes.append(ch);
	}
}

void ApplyShapeFormatCommand::undo()
{
	for (const ShapeChange &ch : m_changes) {
		if (!ch.item) continue;
		ch.item->setPen(ch.oldPen);
		if (ch.applyBrush) {
			ch.item->setBrush(ch.oldBrush);
		}
		if (ch.applyCornerRadius) {
			ch.item->setXRadius(ch.oldXRadius);
			ch.item->setYRadius(ch.oldYRadius);
		}
		if (ch.applyArcClosure) {
			ch.item->setArcClosure(ch.oldArcClosure);
		}
	}
}

void ApplyShapeFormatCommand::redo()
{
	for (const ShapeChange &ch : m_changes) {
		if (!ch.item) continue;
		ch.item->setPen(m_pattern.pen);
		if (ch.applyBrush) {
			ch.item->setBrush(m_pattern.brush);
		}
		if (ch.applyCornerRadius) {
			ch.item->setXRadius(m_pattern.xRadius);
			ch.item->setYRadius(m_pattern.yRadius);
		}
		if (ch.applyArcClosure) {
			ch.item->setArcClosure(m_pattern.arcClosure);
		}
	}
}

// ============================================================================
// CableFormatPattern & ApplyCableFormatCommand
// ============================================================================

CableFormatPattern CableFormatPattern::s_current_pattern;
bool CableFormatPattern::s_has_pattern = false;

CableFormatPattern CableFormatPattern::fromCable(const Cable *cable)
{
	CableFormatPattern p;
	if (!cable) return p;

	const CableProperties props = cable->properties();
	p.show_designation = props.show_designation;
	p.show_type = props.show_type;
	p.show_installation = props.show_installation;
	p.show_location = props.show_location;
	p.show_length = props.show_length;
	p.texts = props.texts;
	p.text_offset = props.text_offset;
	p.core_offset = props.core_offset;
	return p;
}

bool CableFormatPattern::hasPattern()
{
	return s_has_pattern;
}

const CableFormatPattern &CableFormatPattern::currentPattern()
{
	return s_current_pattern;
}

void CableFormatPattern::setCurrentPattern(const CableFormatPattern &pattern)
{
	s_current_pattern = pattern;
	s_has_pattern = true;
}

void CableFormatPattern::clearPattern()
{
	s_current_pattern = CableFormatPattern();
	s_has_pattern = false;
}

ApplyCableFormatCommand::ApplyCableFormatCommand(const QList<Cable *> &cables,
                                                 const CableFormatPattern &pattern,
                                                 QUndoCommand *parent) :
	QUndoCommand(QObject::tr("Apply cable format"), parent)
{
	QSet<Cable *> seen;
	for (Cable *cable : cables) {
		if (!cable || seen.contains(cable)) continue;
		seen.insert(cable);

		CableChange ch;
		ch.cable = cable;
		ch.oldProps = cable->properties();
		ch.newProps = ch.oldProps;
		ch.newProps.show_designation = pattern.show_designation;
		ch.newProps.show_type = pattern.show_type;
		ch.newProps.show_installation = pattern.show_installation;
		ch.newProps.show_location = pattern.show_location;
		ch.newProps.show_length = pattern.show_length;
		ch.newProps.texts = pattern.texts;
		ch.newProps.text_offset = pattern.text_offset;
		ch.newProps.core_offset = pattern.core_offset;
		m_changes.append(ch);
	}
}

void ApplyCableFormatCommand::undo()
{
	for (const CableChange &ch : m_changes) {
		if (!ch.cable) continue;
		ch.cable->setProperties(ch.oldProps);
	}
}

void ApplyCableFormatCommand::redo()
{
	for (const CableChange &ch : m_changes) {
		if (!ch.cable) continue;
		ch.cable->setProperties(ch.newProps);
	}
}

// ============================================================================
// TerminalStripFormatPattern & ApplyTerminalStripFormatCommand
// ============================================================================

TerminalStripFormatPattern TerminalStripFormatPattern::s_current_pattern;
bool TerminalStripFormatPattern::s_has_pattern = false;

TerminalStripFormatPattern TerminalStripFormatPattern::fromTerminalStripItem(const TerminalStripItem *item)
{
	TerminalStripFormatPattern p;
	if (!item) return p;

	if (const auto srcLayout = item->layout()) {
		p.layout = QSharedPointer<TerminalStripLayoutPattern>::create(*srcLayout);
	}
	p.drawStyle = item->drawStyle();
	return p;
}

bool TerminalStripFormatPattern::hasPattern()
{
	return s_has_pattern && s_current_pattern.isValid();
}

const TerminalStripFormatPattern &TerminalStripFormatPattern::currentPattern()
{
	return s_current_pattern;
}

void TerminalStripFormatPattern::setCurrentPattern(const TerminalStripFormatPattern &pattern)
{
	s_current_pattern = pattern;
	s_has_pattern = pattern.isValid();
}

void TerminalStripFormatPattern::clearPattern()
{
	s_current_pattern = TerminalStripFormatPattern();
	s_has_pattern = false;
}

ApplyTerminalStripFormatCommand::ApplyTerminalStripFormatCommand(
	const QList<TerminalStripItem *> &items,
	const TerminalStripFormatPattern &pattern,
	QUndoCommand *parent) :
	QUndoCommand(QObject::tr("Apply terminal strip format"), parent)
{
	QSet<TerminalStripItem *> seen;
	for (TerminalStripItem *item : items) {
		if (!item || seen.contains(item)) continue;
		seen.insert(item);
		StripChange ch;
		ch.item = item;
		if (const auto curLayout = item->layout()) {
			ch.oldLayout = QSharedPointer<TerminalStripLayoutPattern>::create(*curLayout);
		}
		ch.oldStyle = item->drawStyle();
		if (pattern.layout) {
			ch.newLayout = QSharedPointer<TerminalStripLayoutPattern>::create(*pattern.layout);
		}
		ch.newStyle = pattern.drawStyle;
		m_changes.append(ch);
	}
}

void ApplyTerminalStripFormatCommand::undo()
{
	for (const StripChange &ch : m_changes) {
		if (!ch.item) continue;
		if (ch.oldLayout) {
			ch.item->setLayout(QSharedPointer<TerminalStripLayoutPattern>::create(*ch.oldLayout));
		}
		ch.item->setDrawStyle(ch.oldStyle);
	}
}

void ApplyTerminalStripFormatCommand::redo()
{
	for (const StripChange &ch : m_changes) {
		if (!ch.item) continue;
		if (ch.newLayout) {
			ch.item->setLayout(QSharedPointer<TerminalStripLayoutPattern>::create(*ch.newLayout));
		}
		ch.item->setDrawStyle(ch.newStyle);
	}
}

// ============================================================================
// TextFormatPattern & ApplyTextFormatCommand
// ============================================================================

TextFormatPattern TextFormatPattern::s_current_pattern;
bool TextFormatPattern::s_has_pattern = false;

TextFormatPattern TextFormatPattern::fromText(const DiagramTextItem *text)
{
	TextFormatPattern p;
	if (!text) return p;

	p.font = text->font();
	p.color = text->color();
	p.alignment = text->alignment();
	p.rotation = text->rotation();

	if (const auto *deti = qgraphicsitem_cast<const DynamicElementTextItem *>(text)) {
		p.textWidth = deti->textWidth();
		p.hasDynamicProperties = true;
		p.textHeight = deti->textHeight();
		p.frame = deti->frame();
		p.keepVisualRotation = deti->keepVisualRotation();
		p.rotationPointCenter = deti->rotationPointCenter();
	} else if (const auto *iti = qgraphicsitem_cast<const IndependentTextItem *>(text)) {
		p.textWidth = iti->textWidth();
	}
	return p;
}

bool TextFormatPattern::hasPattern()
{
	return s_has_pattern;
}

const TextFormatPattern &TextFormatPattern::currentPattern()
{
	return s_current_pattern;
}

void TextFormatPattern::setCurrentPattern(const TextFormatPattern &pattern)
{
	s_current_pattern = pattern;
	s_has_pattern = true;
}

void TextFormatPattern::clearPattern()
{
	s_current_pattern = TextFormatPattern();
	s_has_pattern = false;
}

ApplyTextFormatCommand::ApplyTextFormatCommand(const QList<DiagramTextItem *> &texts,
                                               const TextFormatPattern &pattern,
                                               QUndoCommand *parent) :
	QUndoCommand(QObject::tr("Apply text format"), parent),
	m_pattern(pattern)
{
	QSet<DiagramTextItem *> seen;
	for (DiagramTextItem *text : texts) {
		if (!text || seen.contains(text)) continue;
		seen.insert(text);

		TextChange ch;
		ch.item = text;
		ch.oldFont = text->font();
		ch.oldColor = text->color();
		ch.oldAlignment = text->alignment();
		ch.oldRotation = text->rotation();
		if (auto *deti = qgraphicsitem_cast<DynamicElementTextItem *>(text)) {
			ch.isDynamic = true;
			ch.oldTextWidth = deti->textWidth();
			ch.oldTextHeight = deti->textHeight();
			ch.oldFrame = deti->frame();
			ch.oldKeepVisualRotation = deti->keepVisualRotation();
			ch.oldRotationPointCenter = deti->rotationPointCenter();
		} else if (auto *iti = qgraphicsitem_cast<IndependentTextItem *>(text)) {
			ch.oldTextWidth = iti->textWidth();
		}
		m_changes.append(ch);
	}
}

void ApplyTextFormatCommand::undo()
{
	for (const TextChange &ch : m_changes) {
		if (!ch.item) continue;
		ch.item->setFont(ch.oldFont);
		ch.item->setColor(ch.oldColor);
		ch.item->setAlignment(ch.oldAlignment);
		ch.item->setRotation(ch.oldRotation);
		if (auto *deti = qgraphicsitem_cast<DynamicElementTextItem *>(ch.item.data())) {
			deti->setTextWidth(ch.oldTextWidth);
			deti->setTextHeight(ch.oldTextHeight);
			deti->setFrame(ch.oldFrame);
			deti->setKeepVisualRotation(ch.oldKeepVisualRotation);
			deti->setRotationPointCenter(ch.oldRotationPointCenter);
		} else if (auto *iti = qgraphicsitem_cast<IndependentTextItem *>(ch.item.data())) {
			iti->setTextWidth(ch.oldTextWidth);
		}
		ch.item->update();
	}
}

void ApplyTextFormatCommand::redo()
{
	for (const TextChange &ch : m_changes) {
		if (!ch.item) continue;
		ch.item->setFont(m_pattern.font);
		ch.item->setColor(m_pattern.color);
		ch.item->setAlignment(m_pattern.alignment);
		ch.item->setRotation(m_pattern.rotation);
		if (auto *deti = qgraphicsitem_cast<DynamicElementTextItem *>(ch.item.data())) {
			deti->setTextWidth(m_pattern.textWidth);
			if (m_pattern.hasDynamicProperties) {
				deti->setTextHeight(m_pattern.textHeight);
				deti->setFrame(m_pattern.frame);
				deti->setKeepVisualRotation(m_pattern.keepVisualRotation);
				deti->setRotationPointCenter(m_pattern.rotationPointCenter);
			}
		} else if (auto *iti = qgraphicsitem_cast<IndependentTextItem *>(ch.item.data())) {
			iti->setTextWidth(m_pattern.textWidth);
		}
		ch.item->update();
	}
}
