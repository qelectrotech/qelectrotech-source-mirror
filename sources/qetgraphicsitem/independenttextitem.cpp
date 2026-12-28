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
#include "independenttextitem.h"
#include "../drawinglayers/drawinglayers.h"
#include <shownkinds.h>

#include <diagram.h>
#include <diagramcommands.h>
#include <lastusedstyle.h>
#include <qet.h>
#include <qetapp.h>
#include <qetproject.h>
#include <textanchor.h>
#include <utils/qetutils.h>

#include <QDomElement>
#include <QGraphicsSceneMouseEvent>
#include <QScopedPointer>
#include <QSettings>
#include <QTextBlock>
#include <QtCore/qnumeric.h>

/**
	Constructeur
	@param parent_diagram Le schema auquel est rattache le champ de texte
*/
IndependentTextItem::IndependentTextItem() :
	DiagramTextItem(nullptr)
{
	ShownKinds::tag(this, ShownKinds::FreeTexts);
	setLayer(QStringLiteral("50"));
	wrapAtWords();
		//Start from the font last applied to a text item this session,
		//falling back to the app-wide Preferences default otherwise.
	setFont(LastUsedStyle::hasTextFont() ? LastUsedStyle::textFont()
					      : QETApp::indiTextsItemFont());
	QSettings settings;
	setRotation(settings.value("diagrameditor/independent_text_rotation", 0).toInt());
}

/**
	@brief IndependentTextItem::IndependentTextItem
	Constructeur
	@param text Le texte affiche par le champ de texte
*/
IndependentTextItem::IndependentTextItem(const QString &text) :
	DiagramTextItem(text, nullptr)
{
	ShownKinds::tag(this, ShownKinds::FreeTexts);
	setLayer(QStringLiteral("50"));
	wrapAtWords();
}

/**
	@brief IndependentTextItem::wrapAtWords
	A text with a width wraps between words only: a word longer than the
	width goes past it rather than being cut, as for the texts of symbols.
*/
void IndependentTextItem::wrapAtWords()
{
	QTextOption option = document()->defaultTextOption();
	option.setWrapMode(QTextOption::WordWrap);
	document()->setDefaultTextOption(option);
}

/// Destructeur
IndependentTextItem::~IndependentTextItem()
{
}

/**
	Permet de lire le texte a mettre dans le champ a partir d'un element XML.
	Cette methode se base sur la position du champ pour assigner ou non la
	valeur a ce champ.
	@param e L'element XML representant le champ de texte
*/
void IndependentTextItem::fromXml(const QDomElement &e) {
	DrawingLayers::readAttribute(this, e);
	m_fits_width = false;
	const QUuid uuid(e.attribute(QStringLiteral("uuid")));
	if (!uuid.isNull() && uuid != m_uuid) setUuid(uuid);
		//"nan" and "inf" parse as numbers; a non-finite position or
		//rotation is kept at 0, as for conductors and element texts
	const qreal x = e.attribute("x").toDouble();
	const qreal y = e.attribute("y").toDouble();
	setPos(qIsFinite(x) ? x : 0, qIsFinite(y) ? y : 0);
	setHtml(e.attribute("text"));
	const qreal rotation = e.attribute("rotation").toDouble();
	setRotation(qIsFinite(rotation) ? rotation : 0);
	if (e.hasAttribute("font"))
	{
		QFont font;
		QETUtils::fontFromString(font, e.attribute("font"));
		setFont(font);
	}
		//Optional: absent for a text with the automatic width, the only
		//kind older versions know (they show such a text unwrapped).
		//Read after the text, setHtml() sets a width of its own.
	const qreal width = e.attribute(QStringLiteral("text_width"), QStringLiteral("-1")).toDouble();
		//A width fitted to the words, not chosen: as it was when saved, so
		//that the text stays in place, until the font or the words change
	if (e.attribute(QStringLiteral("text_width_fit")) == QLatin1String("true")
		&& qIsFinite(width) && width > 0)
	{
		setTextWidth(-1);
		document()->setTextWidth(width);
		m_fits_width = true;
	}
	else
		setTextWidth(width);
	setDestination(QUuid(e.attribute(QStringLiteral("destination"))));
}

/**
	@param document Le document XML a utiliser
	@return L'element XML representant ce champ de texte
*/
QDomElement IndependentTextItem::toXml(QDomDocument &document) const
{
	QDomElement result = document.createElement("input");
	result.setAttribute("uuid", m_uuid.toString());
	result.setAttribute("x", QString("%1").arg(pos().x()));
	result.setAttribute("y", QString("%1").arg(pos().y()));
	result.setAttribute("text", toHtml());
	result.setAttribute("rotation", QString::number(QET::correctAngle(rotation())));
	result.setAttribute("font", QETUtils::fontToString(font()));
	DrawingLayers::writeAttribute(this, result);
		//Only when set, so a text with the automatic width is saved as before
	if (m_text_width > 0)
		result.setAttribute("text_width", QString::number(m_text_width));
		//The fitted width too: measured on loading, before the font is set,
		//it could be another one. Older versions take it for a chosen one.
	else if (m_fits_width && lineAlignment() != Qt::AlignLeft)
	{
		result.setAttribute("text_width", QString::number(this->document()->textWidth()));
		result.setAttribute(QStringLiteral("text_width_fit"), QStringLiteral("true"));
	}
		//Likewise: only a text which leads to a folio
	if (!m_destination.isNull())
		result.setAttribute(QStringLiteral("destination"), m_destination.toString());
	
	return(result);
}

QString IndependentTextItem::layer() const
{
	return DrawingLayers::layerOf(this);
}

void IndependentTextItem::setLayer(const QString &l)
{
	if (DrawingLayers::layerOf(this) == l) return;
	DrawingLayers::setLayerOf(this, l);
	if (diagram() && diagram()->project()) {
		DrawingLayers::apply(this, diagram()->project()->drawingLayers());
	}
	emit layerChanged();
}

/**
	@brief IndependentTextItem::setTextWidth
	Set the width of this text (-1 = automatic width): the text wraps to
	it, its top-left corner stays in place.
	@param width
*/
void IndependentTextItem::setTextWidth(qreal width)
{
	if (!qIsFinite(width) || width <= 0)
		width = -1;
	if (qFuzzyCompare(width, m_text_width))
		return;

	qreal document_width = width;
		//The automatic width of a text with centred or right-aligned
		//lines, as setHtml() gives it
	if (width < 0 && m_non_left_alignment)
		document_width = alignedWidth();

	document()->setTextWidth(document_width);
	m_text_width = width;
	emit textWidthChanged(width);
}

/**
	@brief IndependentTextItem::alignedWidth
	@return the automatic width of a text with centred or right-aligned lines
*/
qreal IndependentTextItem::alignedWidth() const
{
	QScopedPointer<QTextDocument> natural(document()->clone());
	natural->setTextWidth(-1);
	return natural->idealWidth() + 40.0;
}

/**
	@brief IndependentTextItem::setFitsWidth
	See fitsWidth(). The width is fitted at once, the top-left corner of the
	text stays in place.
	@param fits
*/
void IndependentTextItem::setFitsWidth(bool fits)
{
	m_fits_width = fits;
	if (fits && m_text_width <= 0 && lineAlignment() != Qt::AlignLeft)
		document()->setTextWidth(alignedWidth());
}

/**
	@brief IndependentTextItem::lineAlignment
	@return the alignment all the lines of this text share when they are
	centred or right-aligned, else left
*/
Qt::Alignment IndependentTextItem::lineAlignment() const
{
	const auto of = [](const QTextBlock &block) {
		const Qt::Alignment a = block.blockFormat().alignment();
		if (a & Qt::AlignHCenter) return Qt::AlignHCenter;
		return a & Qt::AlignRight ? Qt::AlignRight : Qt::AlignLeft;
	};
	const Qt::AlignmentFlag first = of(document()->begin());
	for (QTextBlock b = document()->begin() ; b.isValid() ; b = b.next())
		if (of(b) != first) return Qt::AlignLeft;
	return first;
}

Qt::Alignment IndependentTextItem::keptLineAlignment() const
{
	return m_fits_width ? lineAlignment() : Qt::Alignment(Qt::AlignLeft);
}

/**
	@brief IndependentTextItem::refitWidth
	Fit the width of a text which has fitsWidth(), around its middle or its
	right edge. Does nothing for the others.
	@param before : bounding rect of this text before its font or its words
	changed
*/
void IndependentTextItem::refitWidth(const QRectF &before)
{
	if (!m_fits_width || m_text_width > 0)
		return;
	const Qt::Alignment alignment = lineAlignment();
	if (alignment == Qt::AlignLeft) {
			//Every line aligned left again: the fitted width goes, as it is
			//no longer saved, and the text takes the automatic width. Lines
			//aligned differently keep the width setHtml() gave them.
		bool all_left = true;
		for (QTextBlock b = document()->begin() ; b.isValid() ; b = b.next()) {
			const Qt::Alignment a = b.blockFormat().alignment();
			if (a & (Qt::AlignHCenter | Qt::AlignRight | Qt::AlignJustify))
				all_left = false;
		}
		if (all_left)
			document()->setTextWidth(-1);
		return;
	}

	const Qt::Alignment at = alignment | Qt::AlignTop;
	const QPointF anchor = mapToParent(TextAnchor::localPoint(before, at));
	document()->setTextWidth(alignedWidth());
	setPos(TextAnchor::itemPosFor(this, at, anchor));
}

/**
	@brief IndependentTextItem::textResizeHandlesWanted
	@return true when this text is selected and not being typed in: the
	corner handles then change its width.
*/
bool IndependentTextItem::textResizeHandlesWanted() const
{
	return isSelected() && !isEditing();
}

void IndependentTextItem::focusOutEvent(QFocusEvent *event)
{
	DiagramTextItem::focusOutEvent(event);
	if (diagram() && (m_previous_html_text != this->toHtml())) {
		diagram()->undoStack().push(new ChangeDiagramTextCommand(this, m_previous_html_text, this->toHtml()));
	}
}

/**
	@brief IndependentTextItem::setDestination
	Set the folio this text leads to (null: none).
	@param folio uuid of the folio
*/
void IndependentTextItem::setDestination(const QUuid &folio)
{
	if (folio == m_destination)
		return;
	m_destination = folio;
	emit destinationChanged();
}

/**
	@brief IndependentTextItem::mousePressEvent
	Ctrl-click on a text which has a destination shows that folio. Other
	clicks, and a text without a destination, behave as before.
	@param event
*/
void IndependentTextItem::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
	if (event->button() == Qt::LeftButton
		&& (event->modifiers() & Qt::ControlModifier)
		&& !m_destination.isNull()
		&& diagram() && diagram()->project())
	{
		const auto folios = diagram()->project()->diagrams();
		for (Diagram *folio : folios) {
			if (folio->uuid() == m_destination) {
				folio->showMe();
				event->accept();
				return;
			}
		}
	}
	DiagramTextItem::mousePressEvent(event);
}
