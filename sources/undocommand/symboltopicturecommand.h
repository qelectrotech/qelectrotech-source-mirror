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
#ifndef SYMBOLTOPICTURECOMMAND_H
#define SYMBOLTOPICTURECOMMAND_H

#include <QList>
#include <QPixmap>
#include <QUndoCommand>

class Diagram;
class Element;
class QGraphicsItem;

/**
	@brief The SymbolToPictureCommand class
	Replaces symbols without terminals (panel layouts) by pictures of
	themselves, drawn as they are on the folio, at the same place and size
	and in the same group. A picture is saved as QElectroTech 0.100 reads
	it, so it looks the same there; it is no longer a part in the lists.
*/
class SymbolToPictureCommand : public QUndoCommand
{
	public:
		SymbolToPictureCommand(const QList<Element *> &elements,
				       Diagram *diagram,
				       QUndoCommand *parent = nullptr);

		bool isValid() const {return childCount() > 0;}

		static QList<Element *> convertible(const QList<QGraphicsItem *> &items);
		static bool canConvert(Diagram *diagram);
		static QPixmap picture(Element *element, QRectF *scene_rect = nullptr);

			/// Picture pixels per folio pixel at most, and the longest side
			/// of a picture
		static constexpr qreal max_pixels_per_px = 4;
		static constexpr int max_side = 3000;
};

#endif // SYMBOLTOPICTURECOMMAND_H
