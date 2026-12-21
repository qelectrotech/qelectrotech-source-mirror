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
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "autoNum/ui/selectautonumw.h"
#include "bridge/bridge.h"
#include "bridge/bridgepart.h"
#include "cable/cable.h"
#include "cable/cablemanager.h"
#include "cable/cablepart.h"
#include "conductorproperties.h"
#include "copyfragment.h"
#include "diagram.h"
#include "diagramcommands.h"
#include "diagramcontent.h"
#include "diagramview.h"
#include "diagramevent/diagrameventaddmacro.h"
#include "factory/elementfactory.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/conductordefinitionmark.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include <utils/qetsettings.h>

#include <QDomDocument>
#include <QGraphicsSceneMouseEvent>
#include <QtTest>

/**
	Copying a drawing with a cable on it gives the copy a cable of its
	own, on the wires which came with the copy. The cable which was
	copied keeps every one of its cores.
*/
class tst_cablecopy : public QObject
{
	Q_OBJECT

	DiagramView *m_view = nullptr;
	Diagram *m_diagram = nullptr;

		/// A symbol with one terminal at the top and one at the bottom
	Element *symbol(Diagram *folio, const QPointF &pos)
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/twoends.elmt"),
							 folio->project()),
			nullptr, &state);
		if (state || !element) return nullptr;
		folio->addItem(element);
		element->setPos(pos);
		return element;
	}

	static Terminal *terminalAt(Element *element, bool bottom)
	{
		const QList<Terminal *> terminals = element->terminals();
		Terminal *found = terminals.value(0);
		for (Terminal *t : terminals)
			if ((t->scenePos().y() > found->scenePos().y()) == bottom && t != found)
				found = t;
		return found;
	}

	static int wiredCores(const Cable *cable)
	{
		int wired = 0;
		for (const CableCore &core : cable->usedCores())
			if (!core.conductor.isNull()) ++wired;
		return wired;
	}

		/// Two symbols wired together on @p folio, with a cable line
		/// across both wires: what every test here copies. One line per
		/// entry of @p sections, so a cable drawn in several sections
		/// can be made too -- wire @a i runs across the section whose
		/// x span holds it.
	struct Drawing
	{
		QList<Conductor *> wires;
		QList<CablePart *> lines;
		Cable *cable = nullptr;
	};

	Drawing drawCable(Diagram *folio, const QList<QLineF> &sections)
	{
		Drawing drawing;
		QList<qreal> at_x;
		for (const qreal x : {100.0, 140.0}) {
			Element *top = symbol(folio, QPointF(x, 100));
			Element *bottom = symbol(folio, QPointF(x, 300));
			if (!top || !bottom) return drawing;
			auto *wire = new Conductor(terminalAt(top, true), terminalAt(bottom, false));
			folio->addItem(wire);
			drawing.wires << wire;
			at_x << x;
		}

		Cable *cable = folio->project()->newCable();
		cable->setDesignation(QStringLiteral("-W1"));
		cable->setCoreCount(drawing.wires.size());
		for (const QLineF &section : sections) {
			CablePartData line;
			line.uuid = QUuid::createUuid();
			line.diagram = folio->uuid();
			line.p1 = section.p1();
			line.p2 = section.p2();
			cable->addPart(line);
			auto *part = new CablePart(line);
			part->setCable(cable);
			folio->addItem(part);
			drawing.lines << part;
		}

		for (int i = 0 ; i < drawing.wires.size() ; ++i) {
			const qreal x = at_x.at(i);
			CablePart *on = nullptr;
			for (CablePart *part : std::as_const(drawing.lines)) {
				const qreal from = qMin(part->firstPoint().x(), part->secondPoint().x());
				const qreal to = qMax(part->firstPoint().x(), part->secondPoint().x());
				if (from <= x && x <= to) {
					on = part;
					break;
				}
			}
			if (!on) continue;

			CableCore core;
			core.core = i;
			core.part = on->partUuid();
			core.conductor = drawing.wires.at(i)->uuid();
			core.position = QPointF(x, 200);
			cable->setCore(core);
		}
		CableManager::refreshLabels(folio->project());
		drawing.cable = cable;
		return drawing;
	}

	static int cableLinesOn(Diagram *folio)
	{
		int count = 0;
		for (QGraphicsItem *item : folio->items())
			if (item->type() == CablePart::Type) ++count;
		return count;
	}

		/// The cable @p project holds which is not in @p before
	static Cable *cableAddedSince(QETProject *project,
								  const QVector<Cable *> &before)
	{
		const QVector<Cable *> now = project->cables();
		for (Cable *cable : now)
			if (!before.contains(cable)) return cable;
		return nullptr;
	}

  private slots:
	void initTestCase()
	{
		m_view = QetAppTest::view();
		QVERIFY(m_view);
		m_diagram = m_view->diagram();
		QDomDocument definition;
		definition.setContent(QStringLiteral(
			R"(<definition type="element" link_type="simple" uuid="{5c1e0d2e-6c55-4f0e-9d7e-1b0b8f3c2a11}" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Two ends</name></names>
<description><line x1="0" y1="-10" x2="0" y2="10" style="line-style:normal;line-weight:normal;filling:none;color:black"/>
<terminal x="0" y="-20" orientation="n" uuid="{8a0f6b55-2a0e-4b4e-8c7f-0d9b3c1e5f21}"/><terminal x="0" y="20" orientation="s" uuid="{4b7d2c19-9e3a-4f61-a2c5-6e8f0a1b3d42}"/>
</description></definition>)"));
		QVERIFY(m_diagram->project()->embeddedElementCollection()->addElementDefinition(
			QStringLiteral("import"), QStringLiteral("twoends"), definition.documentElement()));
	}

		//No dialog asking for the labels of the template being placed
	void init() {QetSettings::setAskLabelsPlacingMacro(false);}

		//Two wires carried by one two-core cable, everything copied and
		//pasted: the cable copied from still has both of its cores
	void theCopiedCableKeepsItsCores()
	{
		QETProject *project = m_diagram->project();
		const Drawing drawing = drawCable(m_diagram, {QLineF(80, 200, 160, 200)});
		const QList<Conductor *> wires = drawing.wires;
		Cable *cable = drawing.cable;
		QVERIFY(cable);
		QVERIFY(wires.size() == 2);
		QCOMPARE(wiredCores(cable), 2);

		for (QGraphicsItem *item : m_diagram->items())
			if (item->flags() & QGraphicsItem::ItemIsSelectable)
				item->setSelected(true);
		m_view->copy();
		m_view->paste(QPointF(100, 500));

		Cable *copy = nullptr;
		for (Cable *other : project->cables())
			if (other != cable) copy = other;
		QVERIFY2(copy, "the paste made no cable");
		QCOMPARE(wiredCores(copy), 2);
		QCOMPARE(wiredCores(cable), 2);
		for (Conductor *wire : std::as_const(wires))
			QCOMPARE(wire->properties().m_cable_uuid, cable->uuid());

			//Taking the paste back and doing it again changes nothing
			//for the cable it was copied from
		project->undoStack()->undo();
		QCOMPARE(wiredCores(cable), 2);
		project->undoStack()->redo();
		QCOMPARE(wiredCores(cable), 2);
		QCOMPARE(wiredCores(copy), 2);
	}

		//The selection as a copy writes it carries the cable, and putting
		//it down gives the copy a cable of its own on the wires which
		//came with it -- all of it one step of the undo stack
	void selectionFragmentCarriesTheCable()
	{
		QETProject *project = m_diagram->project();
		Diagram *source = project->addNewDiagram();
		QVERIFY(source);
		const Drawing drawing = drawCable(source, {QLineF(80, 200, 160, 200)});
		QVERIFY(drawing.cable);
		QVERIFY(cableLinesOn(source) == 1);

		for (QGraphicsItem *item : source->items())
			if (item->flags() & QGraphicsItem::ItemIsSelectable)
				item->setSelected(true);
		const QDomDocument fragment = source->selectionFragment();
		source->clearSelection();

		const QVector<Cable *> before = project->cables();
		Diagram *target = project->addNewDiagram();
		QVERIFY(target);

		DiagramContent content;
		CopyFragment::Lines lines = CopyFragment::read(
					target, fragment.documentElement(), QPointF(300, 600), content);
		auto *paste = new PasteDiagramCommand(target, content);
		CopyFragment::push(target, lines, content, paste);

		QVERIFY(cableLinesOn(target) == 1);
		Cable *made = cableAddedSince(project, before);
		QVERIFY2(made, "the copy made no cable");
		QVERIFY(made->parts().size() == 1);
		QCOMPARE(wiredCores(made), 2);
			//The cable it was copied from keeps every one of its cores
		QCOMPARE(wiredCores(drawing.cable), 2);

			//One step takes all of it back: the line with the items
		project->undoStack()->undo();
		QVERIFY(cableLinesOn(target) == 0);
		QVERIFY(project->cables().size() == before.size());
		QCOMPARE(wiredCores(drawing.cable), 2);
		project->undoStack()->redo();
		QVERIFY(cableLinesOn(target) == 1);
		QCOMPARE(wiredCores(cableAddedSince(project, before)), 2);
		project->undoStack()->undo();
	}

		//A folio copied as a whole -- "Copy and paste" in the project
		//tree, or an entire plant -- has nothing selected on it, and
		//still takes the cable drawn on it along
	void folioFragmentCarriesTheCable()
	{
		QETProject *project = m_diagram->project();
		Diagram *source = project->addNewDiagram();
		QVERIFY(source);
		const Drawing drawing = drawCable(source, {QLineF(80, 200, 160, 200)});
		QVERIFY(drawing.cable);

		const QVector<Cable *> before = project->cables();
		const QDomDocument fragment = source->folioFragment();
		QVERIFY(!fragment.documentElement().firstChildElement(
					QStringLiteral("cables")).isNull());

		Diagram *target = project->addNewDiagram();
		QVERIFY(target);
		DiagramContent content;
		CopyFragment::Lines lines = CopyFragment::read(
					target, fragment.documentElement(), QPointF(), content);
		CopyFragment::commit(target, lines, content);

		QVERIFY(cableLinesOn(target) == 1);
		Cable *made = cableAddedSince(project, before);
		QVERIFY2(made, "the copy made no cable");
		QVERIFY(made->parts().size() == 1);
		QCOMPARE(wiredCores(made), 2);
		QCOMPARE(wiredCores(drawing.cable), 2);
	}

		//A cable drawn in several sections is one cable: the copy gets
		//one cable with every section of it, not one cable per section
	void twoSectionsOfOneCableStayOneCable()
	{
		QETProject *project = m_diagram->project();
		Diagram *source = project->addNewDiagram();
		QVERIFY(source);
		const Drawing drawing = drawCable(source, {QLineF(80, 200, 120, 200),
												   QLineF(120, 200, 160, 200)});
		QVERIFY(drawing.cable);
		QVERIFY(drawing.lines.size() == 2);
		QVERIFY(cableLinesOn(source) == 2);

		const QVector<Cable *> before = project->cables();
		const QDomDocument fragment = source->folioFragment();

		Diagram *target = project->addNewDiagram();
		QVERIFY(target);
		DiagramContent content;
		CopyFragment::Lines lines = CopyFragment::read(
					target, fragment.documentElement(), QPointF(), content);
		CopyFragment::commit(target, lines, content);

		QVERIFY(cableLinesOn(target) == 2);
		QCOMPARE(project->cables().size(), before.size() + 1);
		Cable *made = cableAddedSince(project, before);
		QVERIFY2(made, "the copy made no cable");
		QVERIFY(made->parts().size() == 2);
		QVERIFY(made->usedCores().size() == 2);
		QCOMPARE(wiredCores(made), 2);
	}

		//A template carrying a cable is placed with its cable: this is
		//what a .qetmak holding a cable used to come out without
	void templatePlacesTheCable()
	{
		QETProject *project = m_diagram->project();
		Diagram *source = project->addNewDiagram();
		QVERIFY(source);
		const Drawing drawing = drawCable(source, {QLineF(80, 200, 160, 200)});
		QVERIFY(drawing.cable);

		for (QGraphicsItem *item : source->items())
			if (item->flags() & QGraphicsItem::ItemIsSelectable)
				item->setSelected(true);
		const QDomDocument fragment = source->selectionFragment();
		source->clearSelection();

			//Wrapped the way DiagramView::createTemplateFromSelection()
			//wraps it, without the symbol definitions: the project which
			//places it already holds them
		QDomDocument macro;
		QDomElement root = macro.createElement(QStringLiteral("qet_macro"));
		macro.appendChild(root);
		root.appendChild(macro.createElement(QStringLiteral("collection")));
		QDomElement content_node = macro.createElement(QStringLiteral("diagram_content"));
		root.appendChild(content_node);
		content_node.appendChild(macro.importNode(fragment.documentElement(), true));

		const QString location = saveMacro(QStringLiteral("cabletemplate"), macro);
		QVERIFY(!location.isEmpty());

		const QVector<Cable *> before = project->cables();
		Diagram *target = project->addNewDiagram();
		QVERIFY(target);

		DiagramEventAddMacro placing{ElementsLocation(location), target,
									 QPointF(50, 50)};
		QGraphicsSceneMouseEvent release(QEvent::GraphicsSceneMouseRelease);
		release.setButton(Qt::LeftButton);
		release.setScenePos(QPointF(400, 400));
		placing.mouseReleaseEvent(&release);

		QVERIFY(cableLinesOn(target) == 1);
		Cable *made = cableAddedSince(project, before);
		QVERIFY2(made, "the template placed no cable");
		QCOMPARE(wiredCores(made), 2);
		QCOMPARE(wiredCores(drawing.cable), 2);
			//This project numbers its cables by no rule, so the plain
			//letter W is all a cable is called here -- the number the
			//cable had where it was drawn does not travel with it
		QCOMPARE(made->designation(), QStringLiteral("W"));
	}

		//A bridge line and the mark a conductor definition shows used to
		//share one graphics item type, so copying a folio took the mark
		//for a bridge line and crashed on it
	void folioFragmentTellsAMarkFromABridgeLine()
	{
		QVERIFY(BridgePart::Type != ConductorDefinitionMark::Type);

		QETProject *project = m_diagram->project();
		Diagram *folio = project->addNewDiagram();
		QVERIFY(folio);
		const Drawing drawing = drawCable(folio, {QLineF(80, 200, 160, 200)});
		QVERIFY(drawing.wires.size() == 2);
			//The mark is a child of its wire, so it is part of everything
			//the folio holds
		auto *mark = new ConductorDefinitionMark(drawing.wires.first());
		QVERIFY(mark);

			//A bridge line on the same folio
		BridgePartData data;
		data.uuid = QUuid::createUuid();
		data.diagram = folio->uuid();
		data.p1 = QPointF(80, 250);
		data.p2 = QPointF(160, 250);
		auto *bridge = new Bridge(project);
		bridge->addPart(data);
		auto *line = new BridgePart(data);
		line->setBridge(bridge);
		folio->addItem(line);

		const QDomDocument fragment = folio->folioFragment();
		const QDomElement block = fragment.documentElement().firstChildElement(
					QStringLiteral("bridge_copies"));
		QVERIFY2(!block.isNull(), "the bridge line did not travel with the folio");
		const QDomElement unit = block.firstChildElement(QStringLiteral("bridge"));
		QVERIFY(!unit.isNull());
		QCOMPARE(unit.childNodes().size(), 1);
	}

		//A project which numbers its cables numbers the cable it is
		//given the way it numbers its own: its own rule decides, neither
		//the plain letter W nor the number the cable had where it was
		//drawn
	void theProjectsOwnRuleNumbersTheCable()
	{
		QETProject *project = m_diagram->project();
		const QString key = QETProject::cableAutoNumRuleName();
		project->addCableAutoNum(key, SelectAutonumW::standardCableRule());
		project->setCurrentCableAutoNum(key);

		Diagram *source = project->addNewDiagram();
		QVERIFY(source);
		const Drawing drawing = drawCable(source, {QLineF(80, 200, 160, 200)});
		QVERIFY(drawing.cable);
		drawing.cable->setDesignation(QStringLiteral("VON-DEM-ANDEREN-PROJEKT"));

		for (QGraphicsItem *item : source->items())
			if (item->flags() & QGraphicsItem::ItemIsSelectable)
				item->setSelected(true);
		const QDomDocument fragment = source->selectionFragment();
		source->clearSelection();

		const QVector<Cable *> before = project->cables();
		Diagram *target = project->addNewDiagram();
		QVERIFY(target);
		DiagramContent content;
		CopyFragment::Lines lines = CopyFragment::read(
					target, fragment.documentElement(), QPointF(300, 600), content);
		CopyFragment::commit(target, lines, content);

		Cable *made = cableAddedSince(project, before);
		QVERIFY2(made, "the copy made no cable");
		QVERIFY2(made->designation() != QLatin1String("W"),
				 "this project has a numbering rule, so W is not it");
		QVERIFY2(made->designation() != QLatin1String("VON-DEM-ANDEREN-PROJEKT"),
				 "the number it was copied with does not number it here");
		QVERIFY2(!made->designation().isEmpty(), "the rule gave no number");

			//Leave the project the way it was found: no rule at all
		project->setCurrentCableAutoNum(QString());
		project->removeCableAutoNum(key);
	}

  private:
		/// Writes @p macro where the elements panel lists templates
	static QString saveMacro(const QString &name, const QDomDocument &macro)
	{
		const QString folder = QETApp::customElementsDir();
		QDir().mkpath(folder);
		const QString path = QDir(folder).filePath(name + QStringLiteral(".qetmak"));
		QFile file(path);
		if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) return QString();
		file.write(macro.toString(4).toUtf8());
		file.close();
		return QStringLiteral("custom://") + name + QStringLiteral(".qetmak");
	}
};

QET_APP_TEST_MAIN(tst_cablecopy)
#include "tst_cablecopy.moc"
