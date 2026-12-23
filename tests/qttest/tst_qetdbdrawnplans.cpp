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
#include "qetapptest.h"

#include "TerminalStrip/GraphicsItem/terminalstripitem.h"
#include "TerminalStrip/terminalstrip.h"
#include "diagram.h"
#include "diagramcommands.h"
#include "diagramcontent.h"
#include "qetgraphicsitem/dimensionitem.h"
#include "qetproject.h"
#include "qetresult.h"

#include <QTemporaryDir>
#include <QUndoStack>
#include <QtTest>

/**
 * The plans of terminal strips and the dimension lines of a folio are kept
 * when a project is saved as .qetdb: it was saved without them, and they
 * were gone when it was opened again.
 * The fixture was saved before a plan had a uuid. Its first folio holds
 * two dimension lines, its second one two plans of the same strip.
 */
class tst_qetdbdrawnplans : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

	template <typename T>
	static QList<T *> all(QETProject &project)
	{
		project.loadFolios();
		QList<T *> found;
		for (Diagram *folio : project.diagrams())
			for (QGraphicsItem *item : folio->items(Qt::AscendingOrder))
				if (auto *wanted = dynamic_cast<T *>(item))
					found << wanted;
		return found;
	}

		/// What is saved of the plans and dimension lines, in their order
	static QStringList saved(QETProject &project)
	{
		QStringList lines;
		for (TerminalStripItem *plan : all<TerminalStripItem>(project))
			lines << QStringLiteral("plan %1 %2 %3,%4 style %5 part %6,%7")
					 .arg(plan->uuid().toString(),
						  plan->terminalStrip() ? plan->terminalStrip()->name() : QStringLiteral("-"))
					 .arg(plan->x()).arg(plan->y()).arg(plan->drawStyleIndex())
					 .arg(plan->sectionFirst()).arg(plan->sectionCount());
		for (DimensionItem *dimension : all<DimensionItem>(project)) {
			const QPointF a = dimension->pos() + dimension->p1();
			const QPointF b = dimension->pos() + dimension->p2();
			lines << QStringLiteral("dimension %1 %2,%3 %4,%5 '%6'")
					 .arg(dimension->uuid().toString())
					 .arg(a.x()).arg(a.y()).arg(b.x()).arg(b.y())
					 .arg(dimension->customText());
		}
		return lines;
	}

		/// A copy of the fixture, saved as a .qetdb
	QString asDatabase(const QString &name, bool folios_built)
	{
		QETProject project(QStringLiteral(QET_FIXTURES_DIR "/plans_and_dimensions.qet"));
		if (folios_built)
			project.loadFolios();
		const QString path = m_dir.filePath(name);
		project.setFilePath(path);
		return project.write().isOk() ? path : QString();
	}

private slots:
	void initTestCase()
	{
		QVERIFY(m_dir.isValid());
	}

	void theyAreKept_data()
	{
		QTest::addColumn<bool>("folios_built");
		QTest::newRow("folios never opened") << false;
		QTest::newRow("every folio opened") << true;
	}

	void theyAreKept()
	{
		QFETCH(bool, folios_built);
		QETProject before(QStringLiteral(QET_FIXTURES_DIR "/plans_and_dimensions.qet"));
		const QStringList wanted = saved(before);
		QCOMPARE(wanted.size(), 4);

		const QString path = asDatabase(QStringLiteral("kept%1.qetdb").arg(folios_built), folios_built);
		QVERIFY(!path.isEmpty());
		QETProject after(path);
		QCOMPARE(after.state(), QETProject::Ok);
		QCOMPARE(saved(after), wanted);
	}

	void theyAreKeptAsEdited()
	{
		const QString path = asDatabase(QStringLiteral("edited.qetdb"), true);
		QStringList wanted;
		{
			QETProject project(path);
			const auto plans = all<TerminalStripItem>(project);
			const auto dimensions = all<DimensionItem>(project);
			QCOMPARE(plans.size(), 2);
			QCOMPARE(dimensions.size(), 2);
			plans.at(0)->setPos(200, 300);
			plans.at(0)->setSection(1, 2);
			plans.at(1)->setDrawStyleIndex(0);
			dimensions.at(0)->setPos(15, 25);
			dimensions.at(0)->setCustomText(QStringLiteral("about 20"));
			dimensions.at(1)->diagram()->removeItem(dimensions.at(1));
			wanted = saved(project);
			QCOMPARE(wanted.size(), 3);
			QVERIFY(project.write().isOk());
		}
		QETProject again(path);
		QCOMPARE(saved(again), wanted);
	}

	void aRemovedPlanStaysAway()
	{
		const QString path = asDatabase(QStringLiteral("removed.qetdb"), true);
		QStringList wanted;
		{
			QETProject project(path);
			auto *plan = all<TerminalStripItem>(project).at(0);
			plan->diagram()->removeItem(plan);
			wanted = saved(project);
			QCOMPARE(wanted.size(), 3);
			QVERIFY(project.write().isOk());
			delete plan;
		}
		QETProject again(path);
		QCOMPARE(saved(again), wanted);
	}

		/// A copy kept the uuid of its source: only one of them had a place
		/// in the database
	void aPastedOneIsKeptToo()
	{
		const QString path = asDatabase(QStringLiteral("pasted.qetdb"), true);
		QStringList wanted;
		{
			QETProject project(path);
			project.loadFolios();
			for (DimensionItem *dimension : all<DimensionItem>(project))
				dimension->setSelected(true);
			for (TerminalStripItem *plan : all<TerminalStripItem>(project))
				plan->setSelected(true);
			for (Diagram *folio : project.diagrams()) {
				QDomDocument copied = folio->toXml(false);
				DiagramContent content;
				folio->fromXml(copied, QPointF(400, 400), false, &content);
				project.undoStack()->push(new PasteDiagramCommand(folio, content));
			}

			wanted = saved(project);
			QCOMPARE(wanted.size(), 8);
			QSet<QUuid> uuids;
			for (TerminalStripItem *plan : all<TerminalStripItem>(project))
				uuids << plan->uuid();
			for (DimensionItem *dimension : all<DimensionItem>(project))
				uuids << dimension->uuid();
			QCOMPARE(uuids.size(), 8);
			QVERIFY(project.write().isOk());
		}
		QETProject again(path);
		QCOMPARE(saved(again), wanted);
	}

		/// A saved folio leaves out the plan of a strip which is gone
	void thePlanOfADeletedStripIsLeftOut()
	{
		const QString path = asDatabase(QStringLiteral("strip.qetdb"), true);
		{
			QETProject project(path);
			project.loadFolios();
			QVERIFY(project.write().isOk());
			TerminalStrip *strip = project.terminalStrip().constFirst();
			QVERIFY(project.removeTerminalStrip(strip));
			delete strip;
			QVERIFY(project.write().isOk());
		}
		QETProject again(path);
		QCOMPARE(all<TerminalStripItem>(again).size(), 0);
		QCOMPARE(all<DimensionItem>(again).size(), 2);
	}
};

QET_APP_TEST_MAIN(tst_qetdbdrawnplans)
#include "tst_qetdbdrawnplans.moc"
