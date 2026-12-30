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
#include "numberfolioscommand.h"

#include "../dataBase/projectdatabase.h"
#include "../diagram.h"
#include "../qetproject.h"
#include "numerotationcontextcommands.h"

#include <QSet>

namespace {
	/// How far back, over the number of folios, a number given is looked for:
	/// folios deleted since leave gaps
const int gaps_allowed = 1000;

QString numberOf(const NumerotationContext &context)
{
	return NumerotationContextCommands(context).toRepresentedString();
}

bool same(const NumerotationContext &a, const NumerotationContext &b)
{
	if (a.size() != b.size()) return false;
	for (int i = 0 ; i < a.size() ; ++i)
		if (a[i] != b[i]) return false;
	return true;
}
} // namespace

NumberFoliosCommand::NumberFoliosCommand(QETProject *project, const QString &title) :
	m_project(project),
	m_title(title)
{}

/**
	@brief NumberFoliosCommand::create
	Number @p folios, in this order, with the folio numbering @p title.
	@return nullptr if there is no such numbering or nothing changes
*/
NumberFoliosCommand *NumberFoliosCommand::create(QETProject *project,
												 const QList<Diagram *> &folios,
												 const QString &title)
{
	if (!project || project->isReadOnly()) return nullptr;
	const NumerotationContext next = project->folioAutoNum(title);
	if (next.isEmpty()) return nullptr;

		//The folio field is each folio's own data, read on opening:
		//folios() builds nothing
	QSet<QString> theirs, others;
	for (Diagram *folio : project->folios())
		(folios.contains(folio) ? theirs : others) << folio->border_and_titleblock.folio();
	const auto given = [&theirs, &others](const NumerotationContext &context) {
		const QString number = numberOf(context);
		return theirs.contains(number) || others.contains(number);
	};

	NumerotationContext number = next;
	int before_next = 0;   //how many numbers from number up to next
	if (!given(next) && given(NumerotationContextCommands(next).previous()))
	{
		const int furthest = int(project->folios().size()) + gaps_allowed;
		QSet<QString> looked_for = theirs;
		NumerotationContext earlier = next;
		for (int back = 1 ; back <= furthest && !looked_for.isEmpty() ; ++back) {
			earlier = NumerotationContextCommands(earlier).previous();
			if (looked_for.remove(numberOf(earlier))) {
				number = earlier;
				before_next = back;
			}
		}
	}

	auto *command = new NumberFoliosCommand(project, title);
	bool changed = false;
	const auto step = [&number, &before_next]() {
		number = NumerotationContextCommands(number).next();
		if (before_next) --before_next;
	};
	for (Diagram *folio : folios)
	{
		while (before_next && others.contains(numberOf(number))) step();
		const Change change{folio, folio->border_and_titleblock.folio(), numberOf(number)};
		changed = changed || change.before != change.after;
		command->m_changes << change;
		step();
	}
	command->m_before = next;
	command->m_after = before_next ? next : number;
	if (!changed && same(command->m_before, command->m_after)) {
		delete command;
		return nullptr;
	}
	command->setText(tr("Number sheets with %1").arg(title));
	return command;
}

void NumberFoliosCommand::undo()
{
	apply(false);
}

void NumberFoliosCommand::redo()
{
	apply(true);
}

void NumberFoliosCommand::apply(bool after)
{
	for (const Change &change : std::as_const(m_changes))
		if (change.folio)
			change.folio->border_and_titleblock.setFolio(after ? change.after : change.before);
	m_project->updateDiagramsFolioData();
	m_project->addFolioAutoNum(m_title, after ? m_after : m_before);
		//The texts showing a folio's number read the one just worked out
	for (const Change &change : std::as_const(m_changes))
		if (change.folio)
			emit change.folio->border_and_titleblock.informationChanged();
	m_project->dataBase()->updateDB();
}
