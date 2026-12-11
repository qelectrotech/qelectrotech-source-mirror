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
#include "ElementsCollection/xmlelementcollection.h"
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "drawinglayers/drawinglayers.h"
#include "dxfexport.h"
#include "print/projectprintwindow.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductortextitem.h"
#include "qetgraphicsitem/crossrefitem.h"
#include "qetgraphicsitem/diagramimageitem.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/independenttextitem.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "qetgraphicsitem/structureboxitem.h"
#include "qetmessagebox.h"
#include "qetproject.h"
#include "qetresult.h"
#include "shownkinds.h"
#include "ui/dynamicelementtextmodel.h"
#include "ui/imagepropertieswidget.h"
#include "ui/layersdialog.h"
#include "undocommand/drawinglayerscommand.h"

#include <QComboBox>
#include <QFile>
#include <QHash>
#include <QListWidget>
#include <QPrinter>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QToolButton>
#include <QUndoStack>
#include <QtTest>

/**
	Layers of a folio's free drawing: kept with the project, hiding what is
	on them, a project without any saving as before.
*/
class tst_drawinglayers : public QObject
{
	Q_OBJECT
	QTemporaryDir m_dir;

	static DrawingLayers::Set twoLayers(bool first = true, bool second = true)
	{
		DrawingLayers::Set set;
		set.layers.append({QStringLiteral("Quote"), first});
		set.layers.append({QStringLiteral("Mounting"), second});
		set.groups = {
			{QStringLiteral("For the customer"), {QStringLiteral("Quote")}}};
		return set;
	}

	static QetShapeItem* line(Diagram* folio, const QString& layer)
	{
		auto* shape = new QetShapeItem(
			QPointF(10, 10),
			QPointF(100, 10),
			QetShapeItem::Line);
		folio->addItem(shape);
		DrawingLayers::setLayerOf(shape, layer);
		return shape;
	}

	static IndependentTextItem* text(Diagram* folio, const QString& layer)
	{
		auto* item = new IndependentTextItem(QStringLiteral("NOTE"));
		folio->addItem(item);
		DrawingLayers::setLayerOf(item, layer);
		return item;
	}

  private slots:
	void initTestCase()
	{
		QVERIFY(m_dir.isValid());
		QETProject::setBackupEnabled(false);
		QET::QetMessageBox::setNonInteractive(true);
	}

	void setsReadBackAndGroupsShow()
	{
		QDomDocument			 doc;
		const DrawingLayers::Set read =
			DrawingLayers::Set::fromXml(twoLayers(true, false).toXml(doc));
		QVERIFY(read == twoLayers(true, false));
		QVERIFY(read.isVisible(QStringLiteral("Quote")));
		QVERIFY(! read.isVisible(QStringLiteral("Mounting")));
		QVERIFY(read.isVisible(
			QStringLiteral("Unknown"))); // a layer the project does not know
		const auto shown = twoLayers(false, true).showing(read.groups.first());
		QVERIFY(shown.isVisible(QStringLiteral("Quote")));
		QVERIFY(! shown.isVisible(QStringLiteral("Mounting")));
	}

	void onlyFreeDrawingIsOnALayer()
	{
		QETProject project;
		Diagram*   folio = project.addNewDiagram();
		QVERIFY(DrawingLayers::canBeOnLayer(line(folio, QString())));
		QVERIFY(DrawingLayers::canBeOnLayer(text(folio, QString())));
		// A structure box is a shape too, of a type of its own
		auto* box = new StructureBoxItem(QPointF(0, 0), QPointF(100, 100));
		folio->addItem(box);
		QVERIFY(DrawingLayers::canBeOnLayer(box));
		QGraphicsRectItem other;
		QVERIFY(! DrawingLayers::canBeOnLayer(&other));
	}

	void hidingALayerHidesWhatIsOnIt()
	{
		QETProject project;
		Diagram*   folio = project.addNewDiagram();
		project.setDrawingLayers(twoLayers());
		auto* quote		= line(folio, QStringLiteral("Quote"));
		auto* mounting	= text(folio, QStringLiteral("Mounting"));
		auto* free_item = line(folio, QString());
		project.setDrawingLayers(twoLayers(false, true));
		QVERIFY(! quote->isVisible());
		QVERIFY(mounting->isVisible());
		QVERIFY(free_item->isVisible());
		QVERIFY(DrawingLayers::isHidden(quote));
		QVERIFY(! DrawingLayers::isHidden(free_item));
		project.setDrawingLayers(twoLayers());
		QVERIFY(quote->isVisible());
	}

	void layersAndViewShowEachOnlyVeto()
	{
		QETProject project;
		Diagram*   folio = project.addNewDiagram();
		project.setDrawingLayers(twoLayers());
		auto* shape = line(folio, QStringLiteral("Quote"));
		// Off by its layer: showing its kind again does not bring it back
		project.setDrawingLayers(twoLayers(false, true));
		ShownKinds::setShown(ShownKinds::Shapes, false);
		ShownKinds::apply(folio, ShownKinds::Shapes);
		ShownKinds::setShown(ShownKinds::Shapes, true);
		ShownKinds::apply(folio, ShownKinds::Shapes);
		QVERIFY(! shape->isVisible());
		project.setDrawingLayers(twoLayers());
		QVERIFY(shape->isVisible());
	}

	void keptWithTheProject_data()
	{
		QTest::addColumn<QString>("file");
		QTest::newRow("qet") << QStringLiteral("layers.qet");
		QTest::newRow("qetdb") << QStringLiteral("layers.qetdb");
	}

	void keptWithTheProject()
	{
		QFETCH(QString, file);
		const QString path = m_dir.filePath(file);
		{
			QETProject project;
			Diagram*   folio = project.addNewDiagram();
			project.setDrawingLayers(twoLayers(false, true));
			line(folio, QStringLiteral("Quote"));
			text(folio, QStringLiteral("Mounting"));
			line(folio, QString());
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		QETProject again(path);
		QVERIFY(again.drawingLayers() == twoLayers(false, true));
		again.loadFolios();
		int hidden = 0, on_quote = 0, on_mounting = 0, none = 0;
		for (QGraphicsItem* item : again.diagrams().first()->items())
		{
			if (! DrawingLayers::canBeOnLayer(item)) continue;
			const QString layer = DrawingLayers::layerOf(item);
			on_quote += layer == QLatin1String("Quote");
			on_mounting += layer == QLatin1String("Mounting");
			none += layer.isEmpty();
			hidden += ! item->isVisible();
		}
		QCOMPARE(on_quote, 1);
		QCOMPARE(on_mounting, 1);
		QCOMPARE(none, 1);
		QCOMPARE(hidden, 1);
	}

	void aProjectWithoutLayersSavesAsBefore()
	{
		QETProject project;
		Diagram*   folio = project.addNewDiagram();
		line(folio, QString());
		const QString path = m_dir.filePath(QStringLiteral("none.qet"));
		project.setFilePath(path);
		QVERIFY(project.write().isOk());
		QFile f(path);
		QVERIFY(f.open(QIODevice::ReadOnly));
		const QByteArray saved = f.readAll();
		QVERIFY(! saved.contains("<layers"));
		QVERIFY(! saved.contains("layer="));
	}

	void dialogManagesLayers()
	{
		QETProject	 project;
		Diagram*	 folio = project.addNewDiagram();
		auto*		 shape = line(folio, QString());
		LayersDialog dialog(&project);
		auto*		 table =
			dialog.findChild<QTableWidget*>(QStringLiteral("layersTable"));
		QVERIFY(table);
		QVERIFY(dialog.addLayer(QStringLiteral("Quote")));
		QVERIFY(! dialog.addLayer(QStringLiteral("Quote")));
		QCOMPARE(table->rowCount(), 9);
		QCOMPARE(table->item(8, 0)->text(), QStringLiteral("Quote"));
		shape->setSelected(true);
		QCOMPARE(dialog.putSelectionOnLayer(QStringLiteral("Quote"), folio), 1);
		QCOMPARE(DrawingLayers::layerOf(shape), QStringLiteral("Quote"));
		// Unticking in the table hides what is on it
		table->item(8, 3)->setCheckState(Qt::Unchecked);
		QVERIFY(! project.drawingLayers().isVisible(QStringLiteral("Quote")));
		QVERIFY(! shape->isVisible());
		table->item(8, 3)->setCheckState(Qt::Checked);
		QVERIFY(shape->isVisible());
		// A rename follows on the items and in the groups
		QVERIFY(dialog.addGroup(QStringLiteral("Customer")));
		dialog.setGroupLayers(
			QStringLiteral("Customer"),
			{QStringLiteral("Quote")});
		QVERIFY(dialog.renameLayer(
			QStringLiteral("Quote"),
			QStringLiteral("Offer")));
		QCOMPARE(DrawingLayers::layerOf(shape), QStringLiteral("Offer"));
		QCOMPARE(
			project.drawingLayers().groups.first().layers,
			QStringList({QStringLiteral("Offer")}));
		// Undo through the stack comes back to the dialog
		project.undoStack()->undo();
		QCOMPARE(DrawingLayers::layerOf(shape), QStringLiteral("Quote"));
		QCOMPARE(table->item(8, 0)->text(), QStringLiteral("Quote"));
		project.undoStack()->redo();
		// Removing a layer keeps what was on it, on no layer
		dialog.removeLayer(QStringLiteral("Offer"));
		QVERIFY(project.drawingLayers().userLayers().isEmpty());
		QCOMPARE(project.drawingLayers().fixedLayers().size(), 8);
		QCOMPARE(DrawingLayers::layerOf(shape), QString());
		QVERIFY(shape->isVisible());
		QVERIFY(project.drawingLayers().groups.first().layers.isEmpty());
	}

	void showingAGroup()
	{
		QETProject project;
		Diagram*   folio = project.addNewDiagram();
		project.setDrawingLayers(twoLayers());
		auto*		 quote	  = line(folio, QStringLiteral("Quote"));
		auto*		 mounting = line(folio, QStringLiteral("Mounting"));
		LayersDialog dialog(&project);
		dialog.showGroup(QStringLiteral("For the customer"));
		QVERIFY(quote->isVisible());
		QVERIFY(! mounting->isVisible());
		project.undoStack()->undo();
		QVERIFY(mounting->isVisible());
	}

	void aGroupIsChosenForOnePrint()
	{
		QETProject project;
		Diagram*   folio = project.addNewDiagram();
		project.setDrawingLayers(twoLayers());
		auto* quote	   = line(folio, QStringLiteral("Quote"));
		auto* mounting = line(folio, QStringLiteral("Mounting"));
		{
			ProjectPrintWindow window(&project, new QPrinter());
			auto*			   choice = window.findChild<QComboBox*>(
				QStringLiteral("m_layer_group_cb"));
			QVERIFY(choice);
			QCOMPARE(choice->count(), 2);
			choice->setCurrentIndex(1);
			QVERIFY(quote->isVisible());
			QVERIFY(! mounting->isVisible());
			// For this print only: the project is as it was
			QVERIFY(
				project.drawingLayers().isVisible(QStringLiteral("Mounting")));
		}
		QVERIFY(mounting->isVisible());
	}

	void withoutGroupsThePrintWindowHasNoChoice()
	{
		QETProject project;
		project.addNewDiagram();
		ProjectPrintWindow window(&project, new QPrinter());
		QVERIFY(
			! window.findChild<QComboBox*>(QStringLiteral("m_layer_group_cb")));
	}

	void undoGivesBackLayersAndItems()
	{
		QETProject project;
		Diagram*   folio = project.addNewDiagram();
		project.setDrawingLayers(twoLayers());
		auto*							 shape = line(folio, QString());
		QHash<QGraphicsObject*, QString> items;
		items.insert(shape, QStringLiteral("Quote"));
		DrawingLayersCommand command(&project, twoLayers(false, true), items);
		command.redo();
		QCOMPARE(DrawingLayers::layerOf(shape), QStringLiteral("Quote"));
		QVERIFY(! shape->isVisible());
		command.undo();
		QCOMPARE(DrawingLayers::layerOf(shape), QString());
		QVERIFY(shape->isVisible());
		QVERIFY(project.drawingLayers() == twoLayers());
	}

	void fixedLayersCannotBeRemovedOrRenamed()
	{
		QETProject	  project;
		Diagram*	  folio = project.addNewDiagram();
		auto*		  shape = line(folio, QString());
		LayersDialog  dialog(&project);
		const QString wire_name =
			DrawingLayers::fixedKindName(DrawingLayers::FixedKind::WireNumbers);

		QVERIFY(DrawingLayers::isFixed(wire_name));
		QVERIFY(! dialog.addLayer(wire_name));
		QVERIFY(! dialog.renameLayer(wire_name, QStringLiteral("CustomWires")));
		dialog.removeLayer(wire_name);
		QVERIFY(project.drawingLayers().contains(wire_name));
		QCOMPARE(dialog.putSelectionOnLayer(wire_name, folio), 0);
		QCOMPARE(DrawingLayers::layerOf(shape), QString());
	}

	void fixedLayersControlBorderAndShownKinds()
	{
		QETProject project;
		Diagram*   folio = project.addNewDiagram();
		QVERIFY(folio->useBorder());

		auto* cond_text = new ConductorTextItem(QStringLiteral("W1"));
		folio->addItem(cond_text);
		QVERIFY(cond_text->isVisible());

		auto* sym_text = new QGraphicsTextItem(QStringLiteral("K1"));
		ShownKinds::tag(sym_text, ShownKinds::SymbolTexts);
		folio->addItem(sym_text);
		QVERIFY(sym_text->isVisible());

		auto* xref = new QGraphicsTextItem(QStringLiteral("/2.3"));
		ShownKinds::tag(xref, ShownKinds::CrossReferences);
		folio->addItem(xref);
		QVERIFY(xref->isVisible());

		// Turn off wire numbers
		DrawingLayers::Set set = project.drawingLayers();
		const QString	   wire_name =
			DrawingLayers::fixedKindName(DrawingLayers::FixedKind::WireNumbers);
		for (auto& layer : set.layers)
		{
			if (layer.name == wire_name) layer.visible = false;
		}
		project.setDrawingLayers(set);
		QVERIFY(! cond_text->isVisible());
		QVERIFY(DrawingLayers::isHidden(cond_text));
		QVERIFY(sym_text->isVisible());
		QVERIFY(xref->isVisible());
		QVERIFY(folio->useBorder());

		// Turn off frame and title block
		const QString frame_name = DrawingLayers::fixedKindName(
			DrawingLayers::FixedKind::FrameAndTitleBlock);
		for (auto& layer : set.layers)
		{
			if (layer.name == frame_name) layer.visible = false;
		}
		project.setDrawingLayers(set);
		QVERIFY(! folio->useBorder());

		// Turn off symbol texts
		const QString sym_name =
			DrawingLayers::fixedKindName(DrawingLayers::FixedKind::SymbolTexts);
		for (auto& layer : set.layers)
		{
			if (layer.name == sym_name) layer.visible = false;
		}
		project.setDrawingLayers(set);
		QVERIFY(! sym_text->isVisible());
		QVERIFY(DrawingLayers::isHidden(sym_text));

		// Turn off cross-references
		const QString xref_name = DrawingLayers::fixedKindName(
			DrawingLayers::FixedKind::CrossReferences);
		for (auto& layer : set.layers)
		{
			if (layer.name == xref_name) layer.visible = false;
		}
		project.setDrawingLayers(set);
		QVERIFY(! xref->isVisible());
		QVERIFY(DrawingLayers::isHidden(xref));

		// Turn them back on
		for (auto& layer : set.layers) layer.visible = true;
		project.setDrawingLayers(set);
		QVERIFY(cond_text->isVisible());
		QVERIFY(! DrawingLayers::isHidden(cond_text));
		QVERIFY(sym_text->isVisible());
		QVERIFY(! DrawingLayers::isHidden(sym_text));
		QVERIFY(xref->isVisible());
		QVERIFY(! DrawingLayers::isHidden(xref));
		QVERIFY(folio->useBorder());
	}

	void fixedLayersInGroupsAndPrinting()
	{
		QETProject project;
		Diagram*   folio	 = project.addNewDiagram();
		auto*	   cond_text = new ConductorTextItem(QStringLiteral("W2"));
		folio->addItem(cond_text);

		DrawingLayers::Set	 set = project.drawingLayers();
		DrawingLayers::Group group;
		group.name = QStringLiteral("No Wire Numbers");
		// Include frame and title block but NOT wire numbers
		group.layers << DrawingLayers::fixedKindName(
			DrawingLayers::FixedKind::FrameAndTitleBlock);
		set.groups.append(group);
		project.setDrawingLayers(set);

		QVERIFY(cond_text->isVisible());
		QVERIFY(folio->useBorder());

		{
			ProjectPrintWindow window(&project, new QPrinter());
			auto*			   choice = window.findChild<QComboBox*>(
				QStringLiteral("m_layer_group_cb"));
			QVERIFY(choice);
			choice->setCurrentIndex(1); // Select "No Wire Numbers"
			QVERIFY(! cond_text->isVisible());
			QVERIFY(folio->useBorder());
			// Project itself is not permanently changed
			QVERIFY(project.drawingLayers().isVisible(
				DrawingLayers::FixedKind::WireNumbers));
		}
		// When print window closes, project layers are restored
		QVERIFY(cond_text->isVisible());
	}

	void layerDescriptionPrintableAndLocked()
	{
		QETProject project;
		Diagram*   folio = project.addNewDiagram();
		auto*	   shape = line(folio, QStringLiteral("Background"));

		DrawingLayers::Set	 set = project.drawingLayers();
		DrawingLayers::Layer bg;
		bg.name		   = QStringLiteral("Background");
		bg.description = QStringLiteral("DXF background floor plan");
		bg.visible	   = true;
		bg.printable   = false;
		bg.locked	   = true;
		set.layers.append(bg);
		project.setDrawingLayers(set);

		QVERIFY(project.drawingLayers().contains(QStringLiteral("Background")));
		QCOMPARE(
			project.drawingLayers().description(QStringLiteral("Background")),
			QStringLiteral("DXF background floor plan"));
		QVERIFY(
			project.drawingLayers().isVisible(QStringLiteral("Background")));
		QVERIFY(! project.drawingLayers().isPrintable(
			QStringLiteral("Background")));
		QVERIFY(project.drawingLayers().isLocked(QStringLiteral("Background")));

		// On screen: visible, but not selectable or movable because it is
		// locked
		QVERIFY(shape->isVisible());
		QVERIFY(! (shape->flags() & QGraphicsItem::ItemIsMovable));
		QVERIFY(! (shape->flags() & QGraphicsItem::ItemIsSelectable));

		// forPrinting: automatically hidden because printable == false
		const DrawingLayers::Set print_set =
			project.drawingLayers().forPrinting();
		QVERIFY(! print_set.isVisible(QStringLiteral("Background")));

		// Unlock layer
		LayersDialog dialog(&project);
		dialog.setLayerLocked(QStringLiteral("Background"), false);
		QVERIFY(
			! project.drawingLayers().isLocked(QStringLiteral("Background")));
		QVERIFY(shape->flags() & QGraphicsItem::ItemIsMovable);
		QVERIFY(shape->flags() & QGraphicsItem::ItemIsSelectable);

		// XML round trip preserves description, printable, and locked
		dialog.setLayerLocked(QStringLiteral("Background"), true);
		QDomDocument			 doc;
		const DrawingLayers::Set read =
			DrawingLayers::Set::fromXml(project.drawingLayers().toXml(doc));
		QCOMPARE(
			read.description(QStringLiteral("Background")),
			QStringLiteral("DXF background floor plan"));
		QVERIFY(! read.isPrintable(QStringLiteral("Background")));
		QVERIFY(read.isLocked(QStringLiteral("Background")));
	}

	void filterLayersInDialog()
	{
		QETProject	 project;
		LayersDialog dialog(&project);
		auto*		 table =
			dialog.findChild<QTableWidget*>(QStringLiteral("layersTable"));
		QVERIFY(table);

		dialog.addLayer(
			QStringLiteral("Mechanics"),
			QStringLiteral("3D layout"));
		dialog.addLayer(QStringLiteral("Electronics"), QStringLiteral("PCBs"));

		// 8 fixed layers + 2 added = 10 rows
		QCOMPARE(table->rowCount(), 10);

		// Filter by "mechanic" -> only Mechanics should be visible
		dialog.filterLayers(QStringLiteral("mechanic"));
		for (int row = 0; row < table->rowCount(); ++row)
		{
			const QString name = table->item(row, 0)->text();
			if (name == QLatin1String("Mechanics"))
			{
				QVERIFY(! table->isRowHidden(row));
			}
			else
			{
				QVERIFY(table->isRowHidden(row));
			}
		}

		// Filter by description "PCBs" -> only Electronics should be visible
		dialog.filterLayers(QStringLiteral("PCBs"));
		for (int row = 0; row < table->rowCount(); ++row)
		{
			const QString name = table->item(row, 0)->text();
			if (name == QLatin1String("Electronics"))
			{
				QVERIFY(! table->isRowHidden(row));
			}
			else
			{
				QVERIFY(table->isRowHidden(row));
			}
		}

		// Clear filter -> all rows visible
		dialog.filterLayers(QString());
		for (int row = 0; row < table->rowCount(); ++row)
		{
			QVERIFY(! table->isRowHidden(row));
		}
	}

	void importAndExportCsvAndXml()
	{
		// 1. Export Set to CSV
		DrawingLayers::Set orig;
		orig.layers.append(
			{QStringLiteral("Notes"),
			 QStringLiteral("Customer notes"),
			 true,
			 false,
			 true});
		const QString csv = DrawingLayers::exportToCsv(orig);
		QVERIFY(csv.contains(
			QStringLiteral("Name,Description,Visible,Printable,Locked")));
		QVERIFY(csv.contains(
			QStringLiteral("Notes,Customer notes,true,false,true")));

		// 2. Import standard CSV
		DrawingLayers::Set imported_csv_set;
		int				   count = 0;
		QVERIFY(DrawingLayers::importFromCsv(imported_csv_set, csv, &count));
		QCOMPARE(count, 9); // 8 fixed system layers + 1 user layer
		QVERIFY(imported_csv_set.contains(QStringLiteral("Notes")));
		QCOMPARE(
			imported_csv_set.description(QStringLiteral("Notes")),
			QStringLiteral("Customer notes"));
		QVERIFY(imported_csv_set.isVisible(QStringLiteral("Notes")));
		QVERIFY(! imported_csv_set.isPrintable(QStringLiteral("Notes")));
		QVERIFY(imported_csv_set.isLocked(QStringLiteral("Notes")));

		// 3. Import TSV table with German headers and CAD bracket booleans ([v]
		// / [ ])
		const QString tsv_data = QStringLiteral(
			"Ebene\tBeschreibung\tSichtbar\tDrucken\tGesperrt\n"
			"100_Grafik\tAllgemeine Grafik\t[v]\t[v]\t[ ]\n"
			"109_Kommentar\tInterne Notizen\t[v]\t[ ]\t[v]\n");
		DrawingLayers::Set tsv_set;
		QVERIFY(DrawingLayers::importFromCsv(tsv_set, tsv_data, &count));
		QCOMPARE(count, 2);
		QVERIFY(tsv_set.contains(QStringLiteral("100_Grafik")));
		QCOMPARE(
			tsv_set.description(QStringLiteral("100_Grafik")),
			QStringLiteral("Allgemeine Grafik"));
		QVERIFY(tsv_set.isVisible(QStringLiteral("100_Grafik")));
		QVERIFY(tsv_set.isPrintable(QStringLiteral("100_Grafik")));
		QVERIFY(! tsv_set.isLocked(QStringLiteral("100_Grafik")));

		QVERIFY(tsv_set.contains(QStringLiteral("109_Kommentar")));
		QCOMPARE(
			tsv_set.description(QStringLiteral("109_Kommentar")),
			QStringLiteral("Interne Notizen"));
		QVERIFY(tsv_set.isVisible(QStringLiteral("109_Kommentar")));
		QVERIFY(! tsv_set.isPrintable(QStringLiteral("109_Kommentar")));
		QVERIFY(tsv_set.isLocked(QStringLiteral("109_Kommentar")));

		// 4. XML export and import round-trip
		const QByteArray xml_bytes = DrawingLayers::exportToXml(tsv_set);
		QVERIFY(! xml_bytes.isEmpty());
		DrawingLayers::Set xml_set;
		QVERIFY(DrawingLayers::importFromXml(xml_set, xml_bytes, &count));
		QCOMPARE(count, 10); // 8 fixed layers + 2 user layers
		QVERIFY(xml_set.contains(QStringLiteral("100_Grafik")));
		QVERIFY(xml_set.contains(QStringLiteral("109_Kommentar")));
		QCOMPARE(
			xml_set.description(QStringLiteral("109_Kommentar")),
			QStringLiteral("Interne Notizen"));
		QVERIFY(! xml_set.isPrintable(QStringLiteral("109_Kommentar")));
		QVERIFY(xml_set.isLocked(QStringLiteral("109_Kommentar")));

		// 5. LayersDialog export and import with UndoStack
		QETProject project1;
		project1.setDrawingLayers(tsv_set);
		LayersDialog  dlg1(&project1);
		const QString export_file =
			m_dir.filePath(QStringLiteral("test_layers.csv"));
		QVERIFY(dlg1.exportLayers(export_file));
		QVERIFY(QFile::exists(export_file));

		QETProject	 project2;
		LayersDialog dlg2(&project2);
		QVERIFY(dlg2.importLayers(export_file));
		QVERIFY(
			project2.drawingLayers().contains(QStringLiteral("100_Grafik")));
		QVERIFY(
			project2.drawingLayers().contains(QStringLiteral("109_Kommentar")));

		// Verify undo reverts the import
		QVERIFY(project2.undoStack()->canUndo());
		project2.undoStack()->undo();
		QVERIFY(
			! project2.drawingLayers().contains(QStringLiteral("100_Grafik")));
		QVERIFY(! project2.drawingLayers().contains(
			QStringLiteral("109_Kommentar")));
	}

	void standardPresetsAndDynamicElementTextLayers()
	{
		// 1. Standard presets loading
		DrawingLayers::Set preset_set;
		DrawingLayers::loadStandardPresets(preset_set);
		QCOMPARE(
			preset_set.layers.size(),
			19); // 8 fixed system layers + 11 preset layers

		const QStringList expected_layers = {
			QStringLiteral("100"),
			QStringLiteral("101"),
			QStringLiteral("102"),
			QStringLiteral("107"),
			QStringLiteral("108"),
			QStringLiteral("109"),
			QStringLiteral("201"),
			QStringLiteral("307"),
			QStringLiteral("400"),
			QStringLiteral("405"),
			QStringLiteral("420")};
		for (const QString& name : expected_layers)
		{
			QVERIFY(preset_set.contains(name));
		}

		QCOMPARE(
			preset_set.description(QStringLiteral("201")),
			QObject::tr("Graphics.Folio border"));
		QCOMPARE(
			preset_set.description(QStringLiteral("400")),
			QObject::tr("Element texts.Device tags (BMK)"));
		QVERIFY(preset_set.isVisible(QStringLiteral("109")));
		QVERIFY(! preset_set.isPrintable(QStringLiteral("109")));

		// 2. Preset group "Without device tags"
		QCOMPARE(preset_set.groups.size(), 1);
		QCOMPARE(
			preset_set.groups.first().name,
			QObject::tr("Without device tags"));

		const DrawingLayers::Set without_bmk =
			preset_set.showing(preset_set.groups.first());
		QVERIFY(! without_bmk.isVisible(QStringLiteral("400")));
		QVERIFY(! without_bmk.isVisible(
			DrawingLayers::fixedKindName(
				DrawingLayers::FixedKind::SymbolTexts)));
		QVERIFY(without_bmk.isVisible(QStringLiteral("100")));
		QVERIFY(without_bmk.isVisible(QStringLiteral("201")));
		QVERIFY(without_bmk.isVisible(QStringLiteral("405")));
		QVERIFY(without_bmk.isVisible(
			DrawingLayers::fixedKindName(
				DrawingLayers::FixedKind::WireNumbers)));

		// 3. DynamicElementTextItem layer assignment and XML round-trip
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		QCOMPARE(project.state(), QETProject::Ok);
		Element* e = nullptr;
		for (Diagram* d : project.diagrams())
		{
			for (Element* el : d->elements())
			{
				if (el)
				{
					e = el;
					break;
				}
			}
			if (e) break;
		}
		QVERIFY(e);
		Diagram* folio = e->diagram();
		auto*	 deti  = new DynamicElementTextItem(e);
		e->addDynamicTextItem(deti);

		QVERIFY(DrawingLayers::canBeOnLayer(deti));
		QVERIFY(deti->layer().isEmpty());

		deti->setLayer(QStringLiteral("400"));
		QCOMPARE(deti->layer(), QStringLiteral("400"));
		QCOMPARE(DrawingLayers::layerOf(deti), QStringLiteral("400"));

		QDomDocument	  doc;
		const QDomElement deti_xml = deti->toXml(doc);
		QCOMPARE(
			deti_xml.attribute(QStringLiteral("layer")),
			QStringLiteral("400"));

		auto* restored_deti = new DynamicElementTextItem(e);
		restored_deti->fromXml(deti_xml);
		QCOMPARE(restored_deti->layer(), QStringLiteral("400"));
		delete restored_deti;

		// 4. Folio visibility applying
		DrawingLayers::applyTo(folio, preset_set);
		QVERIFY(deti->isVisible());

		DrawingLayers::applyTo(folio, without_bmk);
		QVERIFY(! deti->isVisible());

		// Verify DynamicElementTextModel creates layer entry
		DynamicElementTextModel model(e);
		QUndoCommand*			model_undo = model.undoForEditedText(deti);
		delete model_undo;

		// 5. Load standard layers in LayersDialog with undo/redo
		QETProject	 project_dlg;
		LayersDialog dlg(&project_dlg);
		dlg.loadStandardLayers();

		QVERIFY(project_dlg.drawingLayers().contains(QStringLiteral("100")));
		QVERIFY(project_dlg.drawingLayers().contains(QStringLiteral("400")));
		QCOMPARE(project_dlg.drawingLayers().groups.size(), 1);

		QVERIFY(project_dlg.undoStack()->canUndo());
		project_dlg.undoStack()->undo();
		QVERIFY(! project_dlg.drawingLayers().contains(QStringLiteral("100")));
		QVERIFY(! project_dlg.drawingLayers().contains(QStringLiteral("400")));
		QCOMPARE(project_dlg.drawingLayers().groups.size(), 0);

		project_dlg.undoStack()->redo();
		QVERIFY(project_dlg.drawingLayers().contains(QStringLiteral("100")));
		QVERIFY(project_dlg.drawingLayers().contains(QStringLiteral("400")));
	}

	void layerColorOverrideAndRestoration()
	{
		QETProject project;
		Diagram*   folio = project.addNewDiagram();
		auto*	   shape = line(folio, QStringLiteral("Mechanical"));
		shape->setPen(QPen(Qt::blue));
		QCOMPARE(shape->pen().color(), QColor(Qt::blue));

		auto* iti = text(folio, QStringLiteral("Mechanical"));
		iti->setColor(Qt::black);
		QCOMPARE(iti->color(), QColor(Qt::black));

		DrawingLayers::Set	 set = project.drawingLayers();
		DrawingLayers::Layer l(QStringLiteral("Mechanical"));
		set.layers.append(l);
		project.setDrawingLayers(set);

		// Layer has no color: original colors preserved
		QCOMPARE(shape->pen().color(), QColor(Qt::blue));
		QCOMPARE(iti->color(), QColor(Qt::black));

		// Set layer color to red
		set.setColor(QStringLiteral("Mechanical"), QColor(Qt::red));
		project.setDrawingLayers(set);
		QCOMPARE(shape->pen().color(), QColor(Qt::red));
		QCOMPARE(iti->color(), QColor(Qt::red));

		// Clear layer color: original colors restored
		set.setColor(QStringLiteral("Mechanical"), QColor());
		project.setDrawingLayers(set);
		QCOMPARE(shape->pen().color(), QColor(Qt::blue));
		QCOMPARE(iti->color(), QColor(Qt::black));
	}

	void fixedLayerNamesAndTableColumns()
	{
		QCOMPARE(
			DrawingLayers::fixedKindName(
				DrawingLayers::FixedKind::FrameAndTitleBlock),
			QStringLiteral("10"));
		QCOMPARE(
			DrawingLayers::fixedKindName(DrawingLayers::FixedKind::WireNumbers),
			QStringLiteral("20"));
		QCOMPARE(
			DrawingLayers::fixedKindName(DrawingLayers::FixedKind::SymbolTexts),
			QStringLiteral("30"));
		QCOMPARE(
			DrawingLayers::fixedKindName(
				DrawingLayers::FixedKind::CrossReferences),
			QStringLiteral("40"));
		QCOMPARE(
			DrawingLayers::fixedKindName(DrawingLayers::FixedKind::Graphics),
			QStringLiteral("50"));
		QCOMPARE(
			DrawingLayers::fixedKindName(DrawingLayers::FixedKind::Pictures),
			QStringLiteral("60"));
		QCOMPARE(
			DrawingLayers::fixedKindName(
				DrawingLayers::FixedKind::InstallationSymbols),
			QStringLiteral("70"));
		QCOMPARE(
			DrawingLayers::fixedKindName(DrawingLayers::FixedKind::Building),
			QStringLiteral("80"));

		QETProject	 project;
		LayersDialog dlg(&project);
		auto*		 table = dlg.findChild<QTableWidget*>("layersTable");
		QVERIFY(table);
		QCOMPARE(table->columnCount(), 6);
		QCOMPARE(table->item(0, 0)->text(), QStringLiteral("10"));
		QCOMPARE(table->item(1, 0)->text(), QStringLiteral("20"));
		QCOMPARE(table->item(2, 0)->text(), QStringLiteral("30"));
		QCOMPARE(table->item(3, 0)->text(), QStringLiteral("40"));
		QCOMPARE(table->item(4, 0)->text(), QStringLiteral("50"));
		QCOMPARE(table->item(5, 0)->text(), QStringLiteral("60"));
		QCOMPARE(table->item(6, 0)->text(), QStringLiteral("70"));
		QCOMPARE(table->item(7, 0)->text(), QStringLiteral("80"));

		// New IndependentTextItem and QetShapeItem default to layer 50,
		// DiagramImageItem defaults to layer 60
		IndependentTextItem new_text;
		QCOMPARE(new_text.layer(), QStringLiteral("50"));

		QetShapeItem new_shape(
			QPointF(0, 0),
			QPointF(10, 10),
			QetShapeItem::Line);
		QCOMPARE(new_shape.layer(), QStringLiteral("50"));

		DiagramImageItem new_image;
		QCOMPARE(new_image.layer(), QStringLiteral("60"));

		Diagram* folio = project.addNewDiagram();
		folio->addItem(&new_image);
		ImagePropertiesWidget img_widget(&new_image);
		auto* layer_combo = img_widget.findChild<QComboBox*>("m_layer_cb");
		QVERIFY(layer_combo);
		QCOMPARE(layer_combo->currentData().toString(), QStringLiteral("60"));
		img_widget.setLiveEdit(true);
		const int idx50 = layer_combo->findData(QStringLiteral("50"));
		QVERIFY(idx50 >= 0);
		layer_combo->setCurrentIndex(idx50);
		QCOMPARE(new_image.layer(), QStringLiteral("50"));
		project.undoStack()->undo();
		QCOMPARE(new_image.layer(), QStringLiteral("60"));

		// Locked layer prevents text editing and movement
		IndependentTextItem locked_text;
		folio->addItem(&locked_text);
		QCOMPARE(locked_text.layer(), QStringLiteral("50"));
		QVERIFY(! DrawingLayers::isLocked(&locked_text));

		DrawingLayers::Set locked_set = project.drawingLayers();
		for (auto& l : locked_set.layers)
		{
			if (l.name == QStringLiteral("50"))
			{
				l.locked = true;
				break;
			}
		}
		project.setDrawingLayers(locked_set);
		QVERIFY(DrawingLayers::isLocked(&locked_text));
		QCOMPARE(
			DrawingLayers::lockedLayerOf(&locked_text),
			QStringLiteral("50"));
		QVERIFY(! (locked_text.flags() & QGraphicsItem::ItemIsMovable));
		QVERIFY(! (locked_text.flags() & QGraphicsItem::ItemIsSelectable));

		// Simulated focusOut does not restore movability on locked item
		QFocusEvent focus_out(QEvent::FocusOut);
		QApplication::sendEvent(&locked_text, &focus_out);
		QVERIFY(! (locked_text.flags() & QGraphicsItem::ItemIsMovable));

		// DXF export includes drawing layers and applies layer to exported entities
		{
			QTemporaryDir tmp_dir;
			const QString  dxf_path = tmp_dir.filePath(QStringLiteral("test_export.dxf"));
			ExportProperties props;
			props.dxf_blocks = false;
			props.dxf_attributes = false;
			props.draw_border = true;

			// Add a custom shape with layer "50"
			QetShapeItem shape(QPointF(10, 10), QPointF(50, 50), QetShapeItem::Rectangle);
			DrawingLayers::setLayerOf(&shape, QStringLiteral("50"));
			folio->addItem(&shape);

			DxfExport::write(folio, 1000, 1000, dxf_path, props);
			QFile dxf_file(dxf_path);
			QVERIFY(dxf_file.open(QIODevice::ReadOnly));
			const QString dxf_content = QString::fromUtf8(dxf_file.readAll());

			// Verify DXF layer table contains DrawingLayer names
			DrawingLayers::Layer l50;
			l50.name = QStringLiteral("50");
			l50.description = QStringLiteral("Graphics");
			const QString layer50_dxf_name = DrawingLayers::dxfLayerName(l50);
			QVERIFY(dxf_content.contains(layer50_dxf_name));

			DrawingLayers::Layer l10;
			l10.name = QStringLiteral("10");
			l10.description = QStringLiteral("Frame and title block");
			const QString layer10_dxf_name = DrawingLayers::dxfLayerName(l10);
			QVERIFY(dxf_content.contains(layer10_dxf_name));
		}

		// LayersDialog displays assigned elements for the currently selected layer
		{
			QETProject nav_project;
			Diagram*   nav_folio = nav_project.addNewDiagram();

			auto* note = new IndependentTextItem(QStringLiteral("Note on 50"));
			nav_folio->addItem(note);
			QCOMPARE(note->layer(), QStringLiteral("50"));

			auto* pic = new DiagramImageItem();
			nav_folio->addItem(pic);
			QCOMPARE(pic->layer(), QStringLiteral("60"));

			LayersDialog nav_dialog(&nav_project);
			QVERIFY(nav_dialog.addLayer(QStringLiteral("CustomNotes")));
			auto* custom_line = new QetShapeItem(
				QPointF(0, 0),
				QPointF(40, 0),
				QetShapeItem::Line);
			nav_folio->addItem(custom_line);
			DrawingLayers::setLayerOf(custom_line, QStringLiteral("CustomNotes"));
			nav_dialog.refresh();

			auto* layers_table =
				nav_dialog.findChild<QTableWidget*>(QStringLiteral("layersTable"));
			auto* items_table =
				nav_dialog.findChild<QTableWidget*>(QStringLiteral("layerItemsTable"));
			QVERIFY(layers_table);
			QVERIFY(items_table);

			auto selectLayerRow = [&](const QString& layer_name) {
				for (int r = 0; r < layers_table->rowCount(); ++r)
				{
					if (layers_table->item(r, 0)->text() == layer_name)
					{
						layers_table->selectRow(r);
						return true;
					}
				}
				return false;
			};

			QVERIFY(selectLayerRow(QStringLiteral("10")));
			QCOMPARE(items_table->rowCount(), 1);

			QVERIFY(selectLayerRow(QStringLiteral("50")));
			QCOMPARE(items_table->rowCount(), 1);
			QCOMPARE(items_table->item(0, 2)->text(), QStringLiteral("Note on 50"));

			QVERIFY(selectLayerRow(QStringLiteral("60")));
			QCOMPARE(items_table->rowCount(), 1);

			QVERIFY(selectLayerRow(QStringLiteral("CustomNotes")));
			QCOMPARE(items_table->rowCount(), 1);

			// Layer groups section is collapsed by default and toggles open
			auto* groups_toggle = nav_dialog.findChild<QToolButton*>(
				QStringLiteral("layerGroupsToggle"));
			auto* groups_content = nav_dialog.findChild<QWidget*>(
				QStringLiteral("layerGroupsContent"));
			QVERIFY(groups_toggle);
			QVERIFY(groups_content);
			QVERIFY(! groups_toggle->isChecked());
			QVERIFY(groups_content->isHidden());
			groups_toggle->setChecked(true);
			QVERIFY(! groups_content->isHidden());
		}

		// Symbol (Element) default_layer from .elmt definition, auto-creation,
		// visibility, locking, and listing in LayersDialog
		{
			QDomDocument elmt_doc;
			QVERIFY(elmt_doc.setContent(QStringLiteral(
				"<definition type=\"element\" width=\"20\" height=\"20\" "
				"hotspot_x=\"10\" hotspot_y=\"10\" link_type=\"simple\" "
				"default_layer=\"EDV\">"
				"<names><name lang=\"en\">Network Socket</name></names>"
				"<description><rect x=\"-5\" y=\"-5\" width=\"10\" height=\"10\"/></description>"
				"</definition>")));

			ElementData parsed_data;
			QVERIFY(parsed_data.fromXml(elmt_doc.documentElement()));
			QCOMPARE(parsed_data.m_default_layer, QStringLiteral("EDV"));

			QETProject el_project;
			Diagram*   el_folio = el_project.addNewDiagram();
			QVERIFY(el_project.embeddedElementCollection()->addElementDefinition(
				QStringLiteral("import"),
				QStringLiteral("edv_socket.elmt"),
				elmt_doc.documentElement()));
			int build_state = 0;
			ElementsLocation loc(
				QStringLiteral("embed://import/edv_socket.elmt"),
				&el_project);
			auto* sym = new Element(loc, nullptr, &build_state);
			QCOMPARE(build_state, 0);
			QCOMPARE(sym->layer(), QStringLiteral("EDV"));
			QVERIFY(DrawingLayers::canBeOnLayer(sym));

			el_folio->addItem(sym);
			QVERIFY(el_project.drawingLayers().contains(QStringLiteral("EDV")));
			QVERIFY(sym->isVisible());

			// DXF export puts the symbol on its assigned DrawingLayer ("EDV")
			// and declares all 8 fixed layers + custom layers in the LAYER table
			{
				const QString sym_dxf_path =
					m_dir.filePath(QStringLiteral("symbol_layers.dxf"));
				ExportProperties dxf_props;
				dxf_props.dxf_blocks = true;
				dxf_props.dxf_attributes = false;
				DxfExport::write(el_folio, 1000, 1000, sym_dxf_path, dxf_props);
				QFile f(sym_dxf_path);
				QVERIFY(f.open(QIODevice::ReadOnly));
				const QString dxf = QString::fromUtf8(f.readAll());
				QVERIFY(dxf.contains(QStringLiteral("70 - Installation symbols")));
				QVERIFY(dxf.contains(QStringLiteral("80 - Building")));
				QVERIFY(dxf.contains(QStringLiteral("INSERT\r\n8\r\nEDV\r\n")));
			}

			// Hide and lock the EDV layer
			DrawingLayers::Set edv_set = el_project.drawingLayers();
			for (auto& l : edv_set.layers)
			{
				if (l.name == QStringLiteral("EDV"))
				{
					l.visible = false;
					l.locked  = true;
				}
			}
			el_project.setDrawingLayers(edv_set);
			QVERIFY(! sym->isVisible());
			QVERIFY(DrawingLayers::isLocked(sym));
			QCOMPARE(DrawingLayers::lockedLayerOf(sym), QStringLiteral("EDV"));

			// LayersDialog shows the symbol under layer EDV
			LayersDialog el_dialog(&el_project);
			auto* layers_tbl =
				el_dialog.findChild<QTableWidget*>(QStringLiteral("layersTable"));
			auto* items_tbl =
				el_dialog.findChild<QTableWidget*>(QStringLiteral("layerItemsTable"));
			QVERIFY(layers_tbl);
			QVERIFY(items_tbl);
			bool selected_edv = false;
			for (int r = 0; r < layers_tbl->rowCount(); ++r)
			{
				if (layers_tbl->item(r, 0)->text() == QStringLiteral("EDV"))
				{
					layers_tbl->selectRow(r);
					selected_edv = true;
					break;
				}
			}
			QVERIFY(selected_edv);
			QCOMPARE(items_tbl->rowCount(), 1);

			// MissingLayerPolicy XML round-trip & policy behavior
			{
				DrawingLayers::Set policy_set;
				policy_set.missing_layer_policy =
					DrawingLayers::MissingLayerPolicy::UseExisting;
				policy_set.missing_layer_fallback = QStringLiteral("70");
				QDomDocument pdoc;
				const DrawingLayers::Set roundtrip =
					DrawingLayers::Set::fromXml(policy_set.toXml(pdoc));
				QCOMPARE(
					roundtrip.missing_layer_policy,
					DrawingLayers::MissingLayerPolicy::UseExisting);
				QCOMPARE(
					roundtrip.missing_layer_fallback,
					QStringLiteral("70"));

				QETProject pol_proj;
				pol_proj.setDrawingLayers(policy_set);
				QCOMPARE(
					LayersDialog::resolveMissingLayer(
						&pol_proj,
						QStringLiteral("110")),
					QStringLiteral("70"));
				QVERIFY(! pol_proj.drawingLayers().contains(
					QStringLiteral("110")));

				policy_set.missing_layer_policy =
					DrawingLayers::MissingLayerPolicy::NoLayer;
				pol_proj.setDrawingLayers(policy_set);
				QCOMPARE(
					LayersDialog::resolveMissingLayer(
						&pol_proj,
						QStringLiteral("110")),
					QString());
			}

			// Regression: hiding a layer while a shape with resize handles is
			// selected must not crash on deleted QetGraphicsHandlerItem pointers
			{
				QETProject sel_proj;
				Diagram*   sel_folio = sel_proj.addNewDiagram();
				auto*	   rect		 = new QetShapeItem(
					QPointF(10, 10),
					QPointF(80, 60),
					QetShapeItem::Rectangle);
				sel_folio->addItem(rect);
				rect->setSelected(true);
				QVERIFY(rect->isSelected());

				DrawingLayers::Set hidden_50 = sel_proj.drawingLayers();
				for (auto& l : hidden_50.layers)
				{
					if (l.name == QStringLiteral("50")) l.visible = false;
				}
				sel_proj.setDrawingLayers(hidden_50);
				QVERIFY(! rect->isVisible());
			}

			// Multi-select, Select all, and batch Delete in layerItemsTable
			{
				QETProject del_proj;
				Diagram*   del_folio = del_proj.addNewDiagram();
				auto*	   t1 = new IndependentTextItem(QStringLiteral("T1"));
				auto*	   t2 = new IndependentTextItem(QStringLiteral("T2"));
				del_folio->addItem(t1);
				del_folio->addItem(t2);

				LayersDialog del_dlg(&del_proj);
				auto* l_tbl = del_dlg.findChild<QTableWidget*>(
					QStringLiteral("layersTable"));
				auto* i_tbl = del_dlg.findChild<QTableWidget*>(
					QStringLiteral("layerItemsTable"));
				auto* sel_all_btn = del_dlg.findChild<QPushButton*>(
					QStringLiteral("layerItemsSelectAll"));
				auto* del_btn = del_dlg.findChild<QPushButton*>(
					QStringLiteral("layerItemsDelete"));
				QVERIFY(l_tbl && i_tbl && sel_all_btn && del_btn);

				for (int r = 0; r < l_tbl->rowCount(); ++r)
				{
					if (l_tbl->item(r, 0)->text() == QStringLiteral("50"))
					{
						l_tbl->selectRow(r);
						break;
					}
				}
				QCOMPARE(i_tbl->rowCount(), 2);
				sel_all_btn->click();
				QCOMPARE(i_tbl->selectionModel()->selectedRows().size(), 2);
				del_btn->click();
				QCOMPARE(i_tbl->rowCount(), 0);
				del_proj.undoStack()->undo();
				QCOMPARE(i_tbl->rowCount(), 2);
			}
		}
	}

	void layerColorNotSavedToItemXml()
	{
		QETProject project;
		Diagram*   folio = project.addNewDiagram();

		auto* rect = new QetShapeItem(
			QPointF(0, 0),
			QPointF(50, 50),
			QetShapeItem::Rectangle);
		QPen black_pen(Qt::black);
		rect->setPen(black_pen);
		DrawingLayers::setLayerOf(rect, QStringLiteral("RedLayer"));
		folio->addItem(rect);

		DrawingLayers::Set set = project.drawingLayers();
		set.layers.append({QStringLiteral("RedLayer"),
						   QStringLiteral("Red"),
						   true,
						   true,
						   false,
						   DrawingLayers::FixedKind::None,
						   QColor(Qt::red)});
		project.setDrawingLayers(set);

		// Screen display uses layer color
		QCOMPARE(rect->pen().color(), QColor(Qt::red));

		// Saved XML must keep the item's own color (#000000), not the layer color
		QDomDocument doc;
		const QDomElement xml = rect->toXml(doc);
		const QDomElement pen_el = xml.firstChildElement(QStringLiteral("pen"));
		QVERIFY(! pen_el.isNull());
		QCOMPARE(pen_el.attribute(QStringLiteral("color")), QStringLiteral("#000000"));

		// Clearing layer color restores original black
		set.setColor(QStringLiteral("RedLayer"), QColor());
		project.setDrawingLayers(set);
		QCOMPARE(rect->pen().color(), QColor(Qt::black));
	}

	void noLayerPersistsOnSymbolWithDefaultLayer()
	{
		QDomDocument elmt_doc;
		QVERIFY(elmt_doc.setContent(QStringLiteral(
			"<definition type=\"element\" width=\"20\" height=\"20\" "
			"hotspot_x=\"10\" hotspot_y=\"10\" link_type=\"simple\" "
			"default_layer=\"EDV\">"
			"<names><name lang=\"en\">Network Socket</name></names>"
			"<description><rect x=\"-5\" y=\"-5\" width=\"10\" height=\"10\"/></description>"
			"</definition>")));

		QETProject project;
		Diagram*   folio = project.addNewDiagram();
		QVERIFY(project.embeddedElementCollection()->addElementDefinition(
			QStringLiteral("import"),
			QStringLiteral("net_sock_nolayer.elmt"),
			elmt_doc.documentElement()));

		const ElementsLocation loc(
			QStringLiteral("embed://import/net_sock_nolayer.elmt"),
			&project);
		int		 state = 0;
		auto*	 elmt  = new Element(loc, nullptr, &state);
		QCOMPARE(state, 0);
		QCOMPARE(DrawingLayers::layerOf(elmt), QStringLiteral("EDV"));

		DrawingLayers::Set set = project.drawingLayers();
		set.missing_layer_policy = DrawingLayers::MissingLayerPolicy::AutoCreate;
		project.setDrawingLayers(set);
		folio->addItem(elmt);

		// Explicitly clear layer to "No layer"
		elmt->setLayer(QString());
		QCOMPARE(DrawingLayers::layerOf(elmt), QString());

		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("nolayer_symbol.qet"));
		project.setFilePath(path);
		QVERIFY(project.write().isOk());

		QETProject reloaded(path);
		reloaded.loadFolios();
		QCOMPARE(reloaded.diagrams().size(), 1);
		const QList<Element*> reloaded_elements = reloaded.diagrams().first()->elements();
		QCOMPARE(reloaded_elements.size(), 1);
		QCOMPARE(DrawingLayers::layerOf(reloaded_elements.first()), QString());
	}

	void crossReferencesStayNonMovableAfterApplyTo()
	{
		QETProject project;
		Diagram*   folio = project.addNewDiagram();

		auto* xref_stub = new QGraphicsTextItem(QStringLiteral("/1.A1"));
		xref_stub->setFlag(QGraphicsItem::ItemIsMovable, false);
		xref_stub->setFlag(QGraphicsItem::ItemIsSelectable, false);
		ShownKinds::tag(xref_stub, ShownKinds::CrossReferences);
		folio->addItem(xref_stub);

		DrawingLayers::Set set = project.drawingLayers();
		DrawingLayers::applyTo(folio, set);
		QVERIFY(! (xref_stub->flags() & QGraphicsItem::ItemIsMovable));
		QVERIFY(! (xref_stub->flags() & QGraphicsItem::ItemIsSelectable));

		// Lock and unlock CrossReferences layer: flags must stay false
		for (auto& l : set.layers)
		{
			if (l.fixed_kind == DrawingLayers::FixedKind::CrossReferences)
				l.locked = true;
		}
		DrawingLayers::applyTo(folio, set);
		QVERIFY(! (xref_stub->flags() & QGraphicsItem::ItemIsMovable));
		QVERIFY(! (xref_stub->flags() & QGraphicsItem::ItemIsSelectable));

		for (auto& l : set.layers)
		{
			if (l.fixed_kind == DrawingLayers::FixedKind::CrossReferences)
				l.locked = false;
		}
		DrawingLayers::applyTo(folio, set);
		QVERIFY(! (xref_stub->flags() & QGraphicsItem::ItemIsMovable));
		QVERIFY(! (xref_stub->flags() & QGraphicsItem::ItemIsSelectable));
	}

	void dxfExportWithoutLayersKeepsClassicLayerNames()
	{
		QETProject project;
		Diagram*   folio = project.addNewDiagram();
		QVERIFY(project.drawingLayers().isEmpty());

		auto* line = new QetShapeItem(
			QPointF(10, 10),
			QPointF(90, 90),
			QetShapeItem::Line);
		DrawingLayers::setLayerOf(line, QString());
		folio->addItem(line);

		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString dxf_path = dir.filePath(QStringLiteral("classic.dxf"));
		ExportProperties props;
		props.draw_border = true;
		const QSize sz = DxfExport::folioSize(folio, props);
		DxfExport::write(folio, sz.width(), sz.height(), dxf_path, props);

		QFile f(dxf_path);
		QVERIFY(f.open(QIODevice::ReadOnly));
		const QString content = QString::fromUtf8(f.readAll());
		QVERIFY(content.contains(QStringLiteral("QET_BORDER")));
		QVERIFY(content.contains(QStringLiteral("QET_TITLEBLOCK")));
		QVERIFY(content.contains(QStringLiteral("QET_SHAPES")));
		QVERIFY(! content.contains(QStringLiteral("10 - Frame and title block")));
		QVERIFY(! content.contains(QStringLiteral("50 - Graphics")));
	}

	void customStandardLayersDialogAndSetting()
	{
		const bool prev_custom = DrawingLayers::hasCustomStandardPresetLayers();
		const QList<DrawingLayers::Layer> prev_layers =
			DrawingLayers::standardPresetSet().layers;
		const bool prev_auto =
			DrawingLayers::autoAddStandardLayersToNewProjects();
		auto restore = qScopeGuard([=]() {
			if (prev_custom)
				DrawingLayers::saveStandardPresetLayers(prev_layers);
			else
				DrawingLayers::resetStandardPresetLayers();
			DrawingLayers::setAutoAddStandardLayersToNewProjects(prev_auto);
		});

		DrawingLayers::resetStandardPresetLayers();
		QVERIFY(! DrawingLayers::hasCustomStandardPresetLayers());
		QCOMPARE(
			DrawingLayers::standardPresetLayers(),
			DrawingLayers::builtInStandardPresetLayers());

		StandardLayersDialog dlg;
		QCOMPARE(dlg.windowTitle(), QStringLiteral("Define standard layers"));
		// Built-in fixed layers (10..80) are shown and cannot be renamed/removed
		auto* table = dlg.findChild<QTableWidget*>(
			QStringLiteral("standardLayersTable"));
		QVERIFY(table);
		QCOMPARE(
			table->rowCount(),
			DrawingLayers::builtInStandardPresetSet().layers.size());
		QVERIFY(! dlg.renameLayer(QStringLiteral("60"), QStringLiteral("61")));
		dlg.removeLayer(QStringLiteral("60"));
		QCOMPARE(
			table->rowCount(),
			DrawingLayers::builtInStandardPresetSet().layers.size());

		// Customize fixed layer 60 (Pictures): set printable = false, locked = true
		bool found_60 = false;
		for (int r = 0; r < table->rowCount(); ++r)
		{
			if (table->item(r, 0)->data(Qt::UserRole).toString()
				== QStringLiteral("60"))
			{
				QCOMPARE(table->item(r, 0)->text(), QStringLiteral("60 *"));
				table->item(r, 4)->setCheckState(Qt::Unchecked);
				table->item(r, 5)->setCheckState(Qt::Checked);
				found_60 = true;
				break;
			}
		}
		QVERIFY(found_60);
		QVERIFY(dlg.findChild<QLabel*>(
			QStringLiteral("standardLayersFootnote")));

		QVERIFY(dlg.addLayer(
			QStringLiteral("900"),
			QStringLiteral("Cabinet mounting")));
		QVERIFY(dlg.renameLayer(QStringLiteral("900"), QStringLiteral("901")));
		dlg.removeLayer(QStringLiteral("100"));
		dlg.save();

		QVERIFY(DrawingLayers::hasCustomStandardPresetLayers());
		DrawingLayers::Set set;
		DrawingLayers::loadStandardPresets(set);
		QVERIFY(set.contains(QStringLiteral("901")));
		QCOMPARE(
			set.description(QStringLiteral("901")),
			QStringLiteral("Cabinet mounting"));
		QVERIFY(! set.contains(QStringLiteral("100")));
		QVERIFY(! set.isPrintable(DrawingLayers::FixedKind::Pictures));
		QVERIFY(set.isLocked(DrawingLayers::FixedKind::Pictures));

		dlg.resetToDefaults();
		dlg.save();
		QVERIFY(! DrawingLayers::hasCustomStandardPresetLayers());
		QCOMPARE(
			DrawingLayers::standardPresetLayers(),
			DrawingLayers::builtInStandardPresetLayers());

		DrawingLayers::setAutoAddStandardLayersToNewProjects(true);
		QVERIFY(DrawingLayers::autoAddStandardLayersToNewProjects());
		DrawingLayers::setAutoAddStandardLayersToNewProjects(false);
		QVERIFY(! DrawingLayers::autoAddStandardLayersToNewProjects());
	}
};

QET_APP_TEST_MAIN(tst_drawinglayers)
#include "tst_drawinglayers.moc"
