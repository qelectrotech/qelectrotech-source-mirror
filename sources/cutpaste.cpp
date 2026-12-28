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
// SPDX-License-Identifier: GPL-2.0-or-later
#include "cutpaste.h"

#include "elementprovider.h"
#include "qet.h"
#include "qetgraphicsitem/element.h"
#include "qetproject.h"

#include <QDomDocument>
#include <QSettings>

namespace {
const QString settings_key =
		QStringLiteral("diagramcommands/cut-paste-keeps-links");
const QString mark_attribute = QStringLiteral("cut");
}

bool CutPaste::keepsLinks()
{
	return QSettings().value(settings_key, false).toBool();
}

void CutPaste::setKeepsLinks(bool keeps)
{
	QSettings().setValue(settings_key, keeps);
}

/**
	@brief CutPaste::mark
	Write on @p fragment, what a cut puts on the clipboard, that it comes
	from the cut @p cut. Before the symbols leave @p project: which contact
	of its coil a contact is, only the coil knows, so it is written too.
*/
void CutPaste::mark(QDomDocument &fragment, const QUuid &cut,
					QETProject *project)
{
	QDomElement root = fragment.documentElement();
	root.setAttribute(mark_attribute, cut.toString());

		//What is cut is on a folio already built. Asked of the project, the
		//provider would build every folio first (lazy folios)
	const ElementProvider provider(project->builtFolios());
	const QList<QDomElement> elements = QET::findInDomElement(
			root, QStringLiteral("elements"), QStringLiteral("element"));
	for (const QDomElement &xml : elements)
	{
		QList<QDomElement> links = QET::findInDomElement(
				xml, QStringLiteral("links_uuids"), QStringLiteral("link_uuid"));
		if (links.isEmpty()) {
			continue;
		}
		const QList<Element *> found = provider.fromUuids(
				{QUuid(xml.attribute(QStringLiteral("uuid")))});
		if (found.isEmpty() || found.first()->linkType() != Element::Slave) {
			continue;
		}
		const QList<Element *> masters = found.first()->linkedElements();
		for (QDomElement &link : links) {
			const QUuid uuid(link.attribute(QStringLiteral("uuid")));
			for (Element *master : masters) {
				const int group = master->groupIndexForElement(found.first());
				if (master->uuid() == uuid && group >= 0) {
					link.setAttribute(QStringLiteral("group_index"), group);
				}
			}
		}
	}
}

/**
	@brief CutPaste::isMove
	To be asked before the fragment is read into a folio: its symbols have
	the uuids of the symbols cut until they are pasted.
	@return true if pasting @p fragment in @p project moves what was cut:
	it is the last cut of this project, not pasted yet, and none of its
	symbols stayed where it was (a terminal that cannot be deleted does).
	Never with the preference off, even if it was on when cutting.
*/
bool CutPaste::isMove(QETProject *project, const QDomDocument &fragment)
{
	const QDomElement root = fragment.documentElement();
	const QUuid cut(root.attribute(mark_attribute));
	if (!keepsLinks() || !project || cut.isNull()
		|| cut != project->pendingCut()) {
		return false;
	}

	QList<QUuid> uuids;
	const QList<QDomElement> elements = QET::findInDomElement(
			root, QStringLiteral("elements"), QStringLiteral("element"));
	for (const QDomElement &element : elements) {
		uuids << QUuid(element.attribute(QStringLiteral("uuid")));
	}
		//The folio they were cut from is built: no need to build the others
	return ElementProvider(project->builtFolios()).fromUuids(uuids).isEmpty();
}
