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
#include "qetapptest.h"

#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "container/qetzip.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "qetresult.h"

#include <QFile>
#include <QTemporaryDir>

/**
	A symbol drawn before terminals had uuids, placed since the project was
	opened, has none: its wires are saved with the number each terminal has
	in the symbol's saved list of terminals. A .qetz left those lists out
	of every folio, so such a wire was lost when the project was opened
	again. The lists of the symbols whose terminals are named that way are
	kept now; of every other symbol they are still left out.
*/
class tst_terminalswithoutuuid : public QObject
{
	Q_OBJECT

		/// A 20 x 20 symbol with a connection on its top and on its bottom,
		/// which have uuids or not
	static Element *place(QETProject &project, Diagram *diagram, const QPointF &pos,
						  bool with_uuids = false)
	{
		const QString name = with_uuids ? QStringLiteral("new") : QStringLiteral("old");
		auto *collection = project.embeddedElementCollection();
		if (!collection->exist(QStringLiteral("import/%1.elmt").arg(name))) {
			const QString uuid = QStringLiteral(" uuid=\"{3c5d0a51-2f0e-4d43-8f0e-5a1b2c3d4e0%1}\"");
			QDomDocument document;
			document.setContent(QStringLiteral(
				"<definition type=\"element\" link_type=\"simple\" width=\"20\" height=\"20\" "
				"hotspot_x=\"10\" hotspot_y=\"10\"><names><name lang=\"en\">%1</name></names>"
				"<description><rect x=\"0\" y=\"0\" width=\"20\" height=\"20\" "
				"style=\"line-style:normal;line-weight:normal;filling:none;color:black\"/>"
				"<terminal x=\"10\" y=\"0\" orientation=\"n\"%2/>"
				"<terminal x=\"10\" y=\"20\" orientation=\"s\"%3/>"
				"</description></definition>")
				.arg(name, with_uuids ? uuid.arg(1) : QString(),
					 with_uuids ? uuid.arg(2) : QString()));
			collection->addElementDefinition(QStringLiteral("import"), name,
											 document.documentElement());
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(name), &project),
			nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(pos);
		return element;
	}

	static Terminal *facing(Element *element, Qet::Orientation orientation)
	{
		for (Terminal *terminal : element->terminals())
			if (terminal->orientation() == orientation) return terminal;
		return nullptr;
	}

		/// A wire from the bottom of @p from to the top of @p to
	static bool join(Diagram *diagram, Element *from, Element *to)
	{
		if (!from || !to) return false;
		auto *conductor = new Conductor(facing(from, Qet::South), facing(to, Qet::North));
		if (!conductor->isValid()) return false;
		diagram->addItem(conductor);
		return true;
	}

		/// Three symbols of a kind in a row, a wire from each to the next
	static bool chain(QETProject &project, Diagram *diagram, bool with_uuids = false)
	{
		Element *a = place(project, diagram, QPointF(100, 100), with_uuids);
		Element *b = place(project, diagram, QPointF(200, 200), with_uuids);
		Element *c = place(project, diagram, QPointF(300, 300), with_uuids);
		return join(diagram, a, b) && join(diagram, b, c);
	}

		/// The wires of @p diagram: the symbol, and the place on the folio,
		/// each end is on
	static QStringList wires(Diagram *diagram)
	{
		QStringList list;
		for (Conductor *conductor : diagram->conductors()) {
			QStringList ends;
			for (Terminal *terminal : {conductor->terminal1, conductor->terminal2}) {
				const QPointF dock = terminal->dockConductor();
				ends << QStringLiteral("%1 at %2,%3")
						.arg(terminal->parentElement()->uuid().toString())
						.arg(dock.x()).arg(dock.y());
			}
			ends.sort();
			list << ends.join(QStringLiteral(" - "));
		}
		list.sort();
		return list;
	}

	static QList<QStringList> wires(QETProject &project)
	{
		project.buildFolios(project.diagrams());
		QList<QStringList> list;
		for (Diagram *diagram : project.diagrams()) list << wires(diagram);
		return list;
	}

	static bool save(QETProject &project, const QString &path)
	{
		project.setFilePath(path);
		return project.write().isOk();
	}

		/// The folios of the .qetz @p path, as text, in the order of its uuids
	static QMap<QString, QString> folioParts(const QString &path)
	{
		QMap<QString, QString> parts;
		QList<QetZip::Entry> entries;
		if (QetZip::read(path, &entries))
			for (const QetZip::Entry &entry : std::as_const(entries))
				if (entry.name.startsWith(QLatin1String("folios/")))
					parts.insert(entry.name, QString::fromUtf8(entry.data));
		return parts;
	}

	static int terminalLists(const QString &path)
	{
		int count = 0;
		for (const QString &part : folioParts(path))
			count += int(part.count(QLatin1String("<terminals>")));
		return count;
	}

	private slots:
	void wiresComeBack_data()
	{
		QTest::addColumn<QString>("file");
		QTest::addColumn<int>("folios");
		for (const char *ext : {"qet", "qetz", "qetdb"})
			for (int folios : {1, 3})
				QTest::addRow("%s, %d folios", ext, folios)
					<< QStringLiteral("wires.") + QLatin1String(ext) << folios;
	}
		/// Symbols of one kind, each with the terminals of the others: every
		/// wire is on the same ends after opening, and after saving and
		/// opening once more
	void wiresComeBack()
	{
		QFETCH(QString, file);
		QFETCH(int, folios);
		QTemporaryDir dir;
		const QString path = dir.filePath(file);
		QList<QStringList> drawn;
		{
			QETProject project;
			for (int i = 0; i < folios; ++i)
				QVERIFY(chain(project, project.addNewDiagram()));
			drawn = wires(project);
			QCOMPARE(drawn.size(), folios);
			QCOMPARE(drawn.first().size(), 2);
			QVERIFY(save(project, path));
		}
		for (int i = 0; i < 2; ++i) {
			QETProject project(path);
			QCOMPARE(project.state(), QETProject::Ok);
			QCOMPARE(wires(project), drawn);
			QVERIFY(save(project, path));
		}
	}

		/// A wire between a symbol with uuids and one without
	void oneEndWithoutUuid()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("mixed.qetz"));
		QList<QStringList> drawn;
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			Element *a = place(project, diagram, QPointF(100, 100), true);
			Element *b = place(project, diagram, QPointF(200, 200), false);
			Element *c = place(project, diagram, QPointF(300, 300), true);
			QVERIFY(join(diagram, a, b));
			QVERIFY(join(diagram, b, c));
			drawn = wires(project);
			QVERIFY(save(project, path));
		}
		QCOMPARE(terminalLists(path), 1);
		QETProject project(path);
		QCOMPARE(wires(project), drawn);
	}

		/// A folio not built is saved as it was read: its wires still name
		/// their ends by number, beside those of a folio changed since
	void aFolioNotBuiltKeepsItsWires()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("kept.qetz"));
		QList<QStringList> drawn;
		{
			QETProject project;
			for (int i = 0; i < 3; ++i)
				QVERIFY(chain(project, project.addNewDiagram()));
			drawn = wires(project);
			QVERIFY(save(project, path));
		}
		const QMap<QString, QString> before = folioParts(path);
		QCOMPARE(before.size(), 3);
		{
			QETProject project(path);
				//folios(), as diagrams() builds them all
			const QList<Diagram *> folios = project.folios();
			QCOMPARE(folios.size(), 3);
			Diagram *first = folios.first();
			project.buildFolios({first});
			QVERIFY(!folios.at(1)->isLoaded());
			QVERIFY(!folios.at(2)->isLoaded());
				//A symbol of the same kind and one more wire on it
			Element *last = nullptr;
			for (Element *element : first->elements())
				if (element->pos() == QPointF(300, 300)) last = element;
			QVERIFY(join(first, last, place(project, first, QPointF(400, 400))));
			drawn[0] = wires(first);
			QCOMPARE(drawn.first().size(), 3);
			QVERIFY(save(project, path));
			QVERIFY(!folios.at(1)->isLoaded());
			QVERIFY(!folios.at(2)->isLoaded());
		}
		int unchanged = 0;
		const QMap<QString, QString> after = folioParts(path);
		for (auto it = after.cbegin(); it != after.cend(); ++it)
			unchanged += before.value(it.key()) == it.value();
		QCOMPARE(unchanged, 2);
		QETProject project(path);
		QCOMPARE(wires(project), drawn);
	}

		/// Only what is needed is kept: no list for terminals with uuids,
		/// nor for a symbol with no wire, and none any more once the project
		/// was opened, which gives the terminals uuids
	void otherListsAreLeftOut()
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("lists.qetz"));
		{
			QETProject project;
			QVERIFY(chain(project, project.addNewDiagram(), true));
			QVERIFY(place(project, project.diagrams().first(), QPointF(500, 100), false));
			QVERIFY(save(project, path));
			QCOMPARE(terminalLists(path), 0);
			QVERIFY(chain(project, project.addNewDiagram(), false));
			QVERIFY(save(project, path));
			QCOMPARE(terminalLists(path), 3);
		}
		QETProject project(path);
		project.buildFolios(project.diagrams());
		QVERIFY(save(project, path));
		QCOMPARE(terminalLists(path), 0);
	}
};

QET_APP_TEST_MAIN(tst_terminalswithoutuuid)
#include "tst_terminalswithoutuuid.moc"
