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
#include "conductorproperties.h"
#include "diagram.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/conductortextitem.h"
#include "qetproject.h"

#include <QtTest>

/**
	A wire whose text is switched off stays without text when the folio
	shows one text per potential: the text of the potential's longest
	wire was shown whatever its properties said.
*/
class tst_conductorhiddentext : public QObject
{
	Q_OBJECT

	QETProject *m_project = nullptr;
	QList<Conductor *> m_potential;

		//Gives every wire of the potential the text 101, shown or not
	void setShown(bool shown)
	{
		for (Conductor *wire : std::as_const(m_potential)) {
			ConductorProperties properties = wire->properties();
			properties.text = QStringLiteral("101");
			properties.type = ConductorProperties::Multi;
			properties.m_show_text = shown;
			wire->setProperties(properties);
		}
		for (Conductor *wire : std::as_const(m_potential))
			wire->calculateTextItemPosition();
	}

	int visibleTexts() const
	{
		int visible = 0;
		for (Conductor *wire : std::as_const(m_potential))
			visible += wire->textItem()->isVisible();
		return visible;
	}

private slots:
	void init()
	{
		m_project = new QETProject(QFINDTESTDATA("fixtures/every_feature.qet"));
		QCOMPARE(m_project->state(), QETProject::Ok);
			//A potential of several wires, all on one folio
		for (Diagram *folio : m_project->diagrams()) {
			for (Conductor *wire : folio->conductors()) {
				const QSet<Conductor *> others = wire->relatedPotentialConductors(false);
				if (others.isEmpty()) continue;
				bool one_folio = true;
				for (Conductor *other : others)
					one_folio &= other->diagram() == folio;
				if (!one_folio) continue;
				m_potential = QList<Conductor *>(others.cbegin(), others.cend()) << wire;
				folio->defaultConductorProperties.m_one_text_per_folio = true;
				break;
			}
			if (!m_potential.isEmpty()) break;
		}
		QVERIFY(m_potential.size() >= 2);
	}

	void cleanup()
	{
		delete m_project;
		m_project = nullptr;
		m_potential.clear();
	}

	void oneTextIsShownWhenTextsAreOn()
	{
		setShown(true);
		QCOMPARE(visibleTexts(), 1);
	}

	void noTextIsShownWhenTextsAreOff()
	{
		setShown(false);
		QCOMPARE(visibleTexts(), 0);
	}

	void switchingTextsOnAgainShowsOne()
	{
		setShown(false);
		setShown(true);
		QCOMPARE(visibleTexts(), 1);
	}
};

QTEST_MAIN(tst_conductorhiddentext)
#include "tst_conductorhiddentext.moc"
