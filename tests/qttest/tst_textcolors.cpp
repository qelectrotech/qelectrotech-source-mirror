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
#include "TerminalStrip/terminalstrip.h"
#include "cable/cable.h"
#include "cable/cablepart.h"
#include "diagram.h"
#include "qetapptest.h"
#include "qetgraphicsitem/terminalelement.h"
#include "qetproject.h"
#include "qetresult.h"
#include "ui/configpage/projectconfigpages.h"
#include "undocommand/changetextcolorscommand.h"

#ifdef BUILD_WITHOUT_KF
#	include <ui/nokde/kcolorbutton.h>
#else
#	include <KColorButton>
#endif

#include <QGraphicsSimpleTextItem>
#include <QPainter>
#include <QTemporaryDir>
#include <QUndoStack>
#include <QtTest>

/**
	The colors a project gives the texts of its cables and the labels of
	its terminal strips (issue #2313): black unless chosen, and then a
	project saves and draws as before.
*/
class tst_textcolors : public QObject
{
	Q_OBJECT

	QScopedPointer<QETProject> m_project;
	CablePart *m_part = nullptr;
	TerminalElement *m_first = nullptr;

	static TextColors four()
	{
		TextColors colors;
		colors.cable_designation = Qt::red;
		colors.cable_texts = Qt::green;
		colors.cable_cores = Qt::blue;
		colors.strip_label = Qt::magenta;
		return colors;
	}

		/// How many pixels of the cable, drawn alone, are of @p color
	int pixels(const QColor &color) const
	{
		const QRectF area = m_part->boundingRect();
		QImage image((area.size() * 4).toSize(), QImage::Format_RGB32);
		image.fill(Qt::white);
		QPainter painter(&image);
		painter.scale(4, 4);
		painter.translate(-area.topLeft());
		QStyleOptionGraphicsItem option;
		m_part->paint(&painter, &option, nullptr);
		painter.end();
		int found = 0;
		for (int y = 0; y < image.height(); ++y)
			for (int x = 0; x < image.width(); ++x)
				found += image.pixelColor(x, y).rgb() == color.rgb();
		return found;
	}

	QColor stripColor() const
	{
		return m_first->stripLabelItem()->brush().color();
	}

private slots:
	void init()
	{
		m_project.reset(new QETProject(
				QFINDTESTDATA("fixtures/strip_labels.qet")));
		QCOMPARE(m_project->state(), QETProject::Ok);
		m_project->buildFolios(m_project->diagrams());
		Diagram *folio = m_project->diagrams().first();

		auto *strip = new TerminalStrip(QStringLiteral("="), QStringLiteral("UV1"),
										QStringLiteral("X1"), m_project.data());
		m_project->addTerminalStrip(strip);
		m_first = nullptr;
		for (Element *element : folio->elements())
			if (auto *terminal = qobject_cast<TerminalElement *>(element); terminal && !m_first)
				m_first = terminal;
		QVERIFY(m_first);
		strip->addTerminal(m_first);
		m_project->setTerminalStripLabelsShown(true);
		QVERIFY(m_first->stripLabelItem());

		Cable *cable = m_project->newCable();
		CableProperties properties = cable->properties();
		properties.designation = QStringLiteral("-WWWW");
		properties.type = QStringLiteral("HHHHHH");
		cable->setProperties(properties);
		cable->setCoreCount(1);
		cable->setCoreColors({QStringLiteral("BN")});
		CablePartData line;
		line.uuid = QUuid::createUuid();
		line.diagram = folio->uuid();
		line.p1 = QPointF(300, 600);
		line.p2 = QPointF(400, 600);
		cable->addPart(line);
		m_part = new CablePart(line);
		m_part->setCable(cable);
		folio->addItem(m_part);
		CableCore core;
		core.core = 0;
		core.part = line.uuid;
		core.position = QPointF(350, 600);
		cable->setCores({core});
	}

		/// As before: black, and nothing in the file
	void blackUnlessChosen()
	{
		QVERIFY(m_project->textColors() == TextColors());
		QVERIFY(!m_project->toXml().toString().contains(QLatin1String("text_colors")));
		QVERIFY(pixels(Qt::black) > 0);
		QCOMPARE(stripColor(), QColor(Qt::black));
		QVERIFY(!TextColors::chosen(Qt::black).isValid());
	}

	void eachTextHasItsColor()
	{
		const int black = pixels(Qt::black);
		m_project->setTextColors(four());
		QVERIFY(pixels(Qt::red) > 0);
		QVERIFY(pixels(Qt::green) > 0);
		QVERIFY(pixels(Qt::blue) > 0);
		QCOMPARE(stripColor(), QColor(Qt::magenta));
			//The line and the slash of the core stay black
		QVERIFY(pixels(Qt::black) > 0);
		QVERIFY(pixels(Qt::black) < black);

			//One chosen leaves the others black
		TextColors one;
		one.cable_designation = Qt::red;
		m_project->setTextColors(one);
		QVERIFY(pixels(Qt::red) > 0);
		QCOMPARE(pixels(Qt::green), 0);
		QCOMPARE(pixels(Qt::blue), 0);
		QCOMPARE(stripColor(), QColor(Qt::black));
	}

		/// A picked cable is drawn whole in the color of what is picked
	void aPickedCableShowsIt()
	{
		m_project->setTextColors(four());
		m_part->setSelected(true);
		QCOMPARE(pixels(Qt::green), 0);
		QCOMPARE(pixels(Qt::black), 0);
	}

	void savedInEveryFormat()
	{
		QTemporaryDir dir;
		m_project->setTextColors(four());
		for (const QString &name : {QStringLiteral("a.qet"), QStringLiteral("a.qetz"),
									QStringLiteral("a.qetdb")}) {
			m_project->setFilePath(dir.filePath(name));
			QVERIFY2(m_project->write().isOk(), qPrintable(name));
			QETProject reopened(m_project->filePath());
			QVERIFY2(reopened.textColors() == four(), qPrintable(name));
			QCOMPARE(reopened.toXml().toString().count(QLatin1String("<text_colors")), 1);
				//Taken back, they are gone from the file too
			reopened.setTextColors(TextColors());
			QVERIFY2(reopened.write().isOk(), qPrintable(name));
			QETProject again(reopened.filePath());
			QVERIFY2(again.textColors() == TextColors(), qPrintable(name));
			QVERIFY(!again.toXml().toString().contains(QLatin1String("text_colors")));
		}
	}

	void thePageSetsThemInOneUndoStep()
	{
		ProjectMainConfigPage page(m_project.data());
		auto pick = [&page](const char *name, const QColor &color) {
			auto *button = page.findChild<KColorButton *>(QLatin1String(name));
			QVERIFY2(button, name);
			QCOMPARE(button->color(), QColor(Qt::black));
			button->setColor(color);
		};
		const int steps = m_project->undoStack()->count();
		page.applyProjectConf();
		QCOMPARE(m_project->undoStack()->count(), steps);

		pick("cableDesignationColor", Qt::red);
		pick("cableTextsColor", Qt::green);
		pick("cableCoresColor", Qt::blue);
		pick("stripLabelColor", Qt::magenta);
		page.applyProjectConf();
		QVERIFY(m_project->textColors() == four());
		QCOMPARE(m_project->undoStack()->count(), steps + 1);
		QCOMPARE(stripColor(), QColor(Qt::magenta));

		m_project->undoStack()->undo();
		QVERIFY(m_project->textColors() == TextColors());
		QCOMPARE(stripColor(), QColor(Qt::black));
		m_project->undoStack()->redo();
		QVERIFY(m_project->textColors() == four());
	}
};

QET_APP_TEST_MAIN(tst_textcolors)
#include "tst_textcolors.moc"
