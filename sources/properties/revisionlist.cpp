// SPDX-License-Identifier: GPL-2.0-or-later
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
#include "revisionlist.h"

namespace {
	const QString revision_attributes[] = {
		QStringLiteral("revision"), QStringLiteral("date"),
		QStringLiteral("description"), QStringLiteral("author"),
		QStringLiteral("approver")};
}

bool Revision::operator==(const Revision &other) const
{
	return revision == other.revision && date == other.date
			&& description == other.description && author == other.author
			&& approver == other.approver && folios == other.folios
			&& state == other.state && items == other.items;
}

/**
	@brief Revision::setChanged
	Mark @p folio as changed by this revision, or not
*/
void Revision::setChanged(const QString &folio, bool changed)
{
	if (changed && !folios.contains(folio))
		folios << folio;
	else if (!changed)
		folios.removeAll(folio);
}

/**
	@brief RevisionList::toXml
	@return <revisions>, one <revision> each, every field an attribute
	written only when not empty
*/
QDomElement RevisionList::toXml(QDomDocument &document) const
{
	QDomElement list = document.createElement(QStringLiteral("revisions"));
	for (const Revision &r : m_revisions) {
		QDomElement e = document.createElement(QStringLiteral("revision"));
		const QString values[] = {r.revision, r.date, r.description, r.author, r.approver};
		for (int i = 0 ; i < 5 ; ++i)
			if (!values[i].isEmpty())
				e.setAttribute(revision_attributes[i], values[i]);
			//The folios it changed: one attribute, uuids separated by a
			//space, so an older QElectroTech keeps reading the rest
		if (!r.folios.isEmpty())
			e.setAttribute(QStringLiteral("folios"), r.folios.join(QLatin1Char(' ')));
		if (!r.items.isEmpty())
			e.setAttribute(QStringLiteral("items"), r.items.join(QLatin1Char(' ')));
		if (r.state != Revision::State::None)
			e.setAttribute(QStringLiteral("state"), r.state == Revision::State::Open
						   ? QStringLiteral("open") : QStringLiteral("closed"));
		list.appendChild(e);
	}
	return list;
}

/**
	@brief RevisionList::fromXml
	@param element : a <revisions> element, possibly null
	@return its revisions, in order; none for a null element
*/
RevisionList RevisionList::fromXml(const QDomElement &element)
{
	RevisionList list;
	for (QDomElement e = element.firstChildElement(QStringLiteral("revision")) ; !e.isNull()
		 ; e = e.nextSiblingElement(QStringLiteral("revision"))) {
		Revision r;
		r.revision = e.attribute(QStringLiteral("revision"));
		r.date = e.attribute(QStringLiteral("date"));
		r.description = e.attribute(QStringLiteral("description"));
		r.author = e.attribute(QStringLiteral("author"));
		r.approver = e.attribute(QStringLiteral("approver"));
		r.folios = e.attribute(QStringLiteral("folios")).split(QLatin1Char(' '), Qt::SkipEmptyParts);
		r.items = e.attribute(QStringLiteral("items")).split(QLatin1Char(' '), Qt::SkipEmptyParts);
		const QString state = e.attribute(QStringLiteral("state"));
		r.state = state == QLatin1String("open") ? Revision::State::Open
				: state == QLatin1String("closed") ? Revision::State::Closed
				: Revision::State::None;
		list.m_revisions << r;
	}
	return list;
}

int RevisionList::openIndex() const
{
	for (int i = 0 ; i < m_revisions.size() ; ++i)
		if (m_revisions.at(i).state == Revision::State::Open)
			return i;
	return -1;
}
