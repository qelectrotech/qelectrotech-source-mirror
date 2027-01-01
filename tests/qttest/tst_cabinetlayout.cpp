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
#include "QPropertyUndoCommand/qpropertyundocommand.h"
#include "diagram.h"
#include "diagramcommands.h"
#include "diagramcontent.h"
#include "diagramview.h"
#include "createdxf.h"
#include "drawinglayers/drawinglayers.h"
#include "dxfexport.h"
#include "exportproperties.h"
#include "dataBase/projectdatabase.h"
#include "elementsmover.h"
#include "qetgraphicsitem/cabinetlayoutreferenceitem.h"
#include "qetgraphicsitem/element.h"
#include "qetproject.h"
#include "ui/cabinetlayoutdockwidget.h"
#include "ui/cabinetlayoutreferencepropertieswidget.h"
#include "undocommand/addgraphicsobjectcommand.h"
#include "undocommand/deleteqgraphicsitemcommand.h"
#include "undocommand/removediagramcommand.h"

#include <QDomDocument>
#include <QFile>
#include <QLineEdit>
#include <QTemporaryDir>
#include <QMimeData>
#include <QSignalSpy>
#include <QSortFilterProxyModel>
#include <QTreeView>
#include <memory>
#include <QtTest>

/**
	The boxes of a cabinet layout (part 2 of pull request #1400): a box
	stands for a device of the schematic at the size of the device, on a
	folio that is a cabinet layout. Several of these are the points of
	the review of #1400, adapted from the tests written for it.
*/
class tst_cabinetlayout : public QObject
{
	Q_OBJECT

	QETProject *m_project = nullptr;
	Diagram *m_layout = nullptr;
	Element *m_device = nullptr;

	static void setSize(Element *element, const QString &width,
						const QString &height, const QString &depth)
	{
		DiagramContext info = element->elementInformations();
		info.addValue(QStringLiteral("width"), width);
		info.addValue(QStringLiteral("height"), height);
		info.addValue(QStringLiteral("depth"), depth);
		element->setElementInformations(info);
	}

	CabinetLayoutReferenceItem *place(Element *element, bool side)
	{
		auto *box = new CabinetLayoutReferenceItem(element->uuid(), side);
		m_layout->addItem(box);
		box->linkToSource(m_project);
		return box;
	}

	void remove(CabinetLayoutReferenceItem *box)
	{
		m_layout->removeItem(box);
		delete box;
	}

		//The row of @p uuid in the dock's list, an invalid index if the
		//device is not listed
	static QModelIndex rowOf(const CabinetLayoutDeviceModel &model, const QUuid &uuid)
	{
		for (int f = 0 ; f < model.rowCount() ; ++f) {
			const QModelIndex folio = model.index(f, 0);
			for (int r = 0 ; r < model.rowCount(folio) ; ++r) {
				const QModelIndex row = model.index(r, 0, folio);
				if (row.data(CabinetLayoutDeviceModel::UuidRole).toUuid() == uuid)
					return row;
			}
		}
		return QModelIndex();
	}

	CabinetLayoutDeviceModel *listFor(Diagram *active)
	{
		m_project->dataBase()->updateDB();
		auto *model = new CabinetLayoutDeviceModel(this);
		model->setProject(m_project);
		model->setActiveFolio(active);
		model->reload();
		return model;
	}

	static QMimeData *dragOf(const QUuid &uuid)
	{
		auto *data = new QMimeData();
		data->setData(CabinetLayoutDeviceModel::MimeType, uuid.toString().toLatin1());
		return data;
	}

	QList<CabinetLayoutReferenceItem *> boxes() const
	{
		QList<CabinetLayoutReferenceItem *> list;
		for (QGraphicsItem *qgi : m_layout->items())
			if (qgi->type() == CabinetLayoutReferenceItem::Type)
				list << static_cast<CabinetLayoutReferenceItem *>(qgi);
		return list;
	}

private slots:
	void init()
	{
		m_project = new QETProject(QFINDTESTDATA("fixtures/every_feature.qet"));
		QCOMPARE(m_project->state(), QETProject::Ok);
		for (Diagram *folio : m_project->diagrams()) {
			for (Element *element : folio->elements())
				if (element->linkType() == Element::Simple) {
					m_device = element;
					break;
				}
			if (m_device) break;
		}
		QVERIFY(m_device);
		m_layout = m_project->addNewDiagram();
		m_layout->setCabinetLayoutEnabled(true);
			//1:1, at 2 px a mm (a project drawn in px)
		m_layout->setCabinetLayoutScale(1.0);
		setSize(m_device, QStringLiteral("45"), QStringLiteral("90"), QStringLiteral("70"));
	}

	void cleanup()
	{
		delete m_project;
		m_project = nullptr;
		m_layout = nullptr;
		m_device = nullptr;
	}

	void frontViewHasWidthAndHeight()
	{
		auto *box = place(m_device, false);
		QVERIFY(!box->isOrphaned());
		QCOMPARE(box->boxRect().size(), QSizeF(90, 180));
		QCOMPARE(box->label(), m_device->actualLabel());
	}

		//Review of #1400: the side view needs the depth and height only
	void sideViewNeedsOnlyDepthAndHeight()
	{
		setSize(m_device, QString(), QStringLiteral("90"), QStringLiteral("70"));
		QVERIFY(!CabinetLayoutReferenceItem::hasSize(m_device, false));
		QVERIFY(CabinetLayoutReferenceItem::hasSize(m_device, true));
		auto *box = place(m_device, true);
		QCOMPARE(box->boxRect().size(), QSizeF(140, 180));
	}

	void followsTheDevice()
	{
		auto *box = place(m_device, false);
		QSignalSpy changed(box, &CabinetLayoutReferenceItem::changed);
		setSize(m_device, QStringLiteral("60"), QStringLiteral("90"), QStringLiteral("70"));
		QCOMPARE(box->boxRect().width(), 120.0);
		QVERIFY(changed.count() >= 1);
	}

		//Review of #1400: the line style and an empty fill are saved
	void lineAndFillSurviveSave()
	{
		auto *box = place(m_device, false);
		QPen pen = box->pen();
		pen.setStyle(Qt::DashDotLine);
		pen.setColor(QColor(10, 20, 30));
		box->setPen(pen);
		box->setBrush(Qt::NoBrush);
		box->setTextRotation(90);
		box->setDisplayedInfoKey(QStringLiteral("comment"));
		box->setRotation(270);

		QDomDocument document;
		const QDomElement xml = box->toXml(document);
		CabinetLayoutReferenceItem back;
		QVERIFY(back.fromXml(xml));
		QCOMPARE(back.uuid(), box->uuid());
		QCOMPARE(back.sourceElementUuid(), m_device->uuid());
		QCOMPARE(back.isSideView(), false);
		QCOMPARE(int(back.pen().style()), int(Qt::DashDotLine));
		QCOMPARE(back.pen().color(), QColor(10, 20, 30));
		QCOMPARE(int(back.brush().style()), int(Qt::NoBrush));
		QCOMPARE(back.textRotation(), 90.0);
		QCOMPARE(back.displayedInfoKey(), QStringLiteral("comment"));
		QCOMPARE(back.rotation(), 270.0);
		QCOMPARE(back.realWidthMm(), 45.0);
	}

		//Review of #1400: a box keeps its fill when its device is gone,
		//its picture does not turn it black
	void orphanKeepsItsFill()
	{
		auto *box = place(m_device, false);
		QDomDocument document;
		const QDomElement xml = box->toXml(document);
		CabinetLayoutReferenceItem orphan;
		QVERIFY(orphan.fromXml(xml));
		QVERIFY(orphan.isOrphaned());
		QCOMPARE(orphan.brush(), box->brush());
		QVERIFY(orphan.brush().color().alpha() < 255);
	}

		//Review of #1400: deleting the device makes the box an orphan,
		//undoing it links the box again
	void deletingTheDeviceOrphansTheBox()
	{
		auto *box = place(m_device, false);
		Diagram *folio = m_device->diagram();
		folio->clearSelection();
		m_device->setSelected(true);
		folio->undoStack().push(new DeleteQGraphicsItemCommand(folio, DiagramContent(folio)));
		QVERIFY(!m_device->scene());
		QVERIFY(box->isOrphaned());
		folio->undoStack().undo();
		QVERIFY(m_device->scene());
		QVERIFY(!box->isOrphaned());
	}

		//Review of #1400: changing the scale resizes the boxes
	void scaleChangeResizesTheBoxes()
	{
		auto *box = place(m_device, false);
		QCOMPARE(box->boxRect().width(), 90.0);
		m_layout->setCabinetLayoutScale(5.0);
		QCOMPARE(box->boxRect().width(), 18.0);
	}

		//The folio settings: one undo step that marks the project modified
	void folioSettingsUndo()
	{
		auto *box = place(m_device, false);
		m_layout->undoStack().clear();
		m_layout->undoStack().push(new QPropertyUndoCommand(
									   m_layout, "cabinetLayoutScale", 1.0, 10.0));
		QCOMPARE(m_layout->cabinetLayoutScale(), 10.0);
		QCOMPARE(box->boxRect().width(), 9.0);
		QVERIFY(!m_project->undoStack()->isClean());
		m_layout->undoStack().undo();
		QCOMPARE(m_layout->cabinetLayoutScale(), 1.0);
		QCOMPARE(box->boxRect().width(), 90.0);
	}

	void folioSettingsAreSaved()
	{
		m_layout->setCabinetLayoutScale(20.0);
		m_layout->setCabinetLayoutView(Diagram::CabinetLayoutSide);
		auto *box = place(m_device, true);
		box->setPos(QPointF(100, 200));
		QDomDocument document = m_layout->toXml();

		Diagram *other = m_project->addNewDiagram();
		QDomElement root = document.documentElement();
		QVERIFY(other->fromXml(root, QPointF(), true));
		QVERIFY(other->cabinetLayoutEnabled());
		QCOMPARE(other->cabinetLayoutScale(), 20.0);
		QCOMPARE(other->cabinetLayoutView(), Diagram::CabinetLayoutSide);
		int found = 0;
		for (QGraphicsItem *qgi : other->items())
			if (auto *back = qgraphicsitem_cast<CabinetLayoutReferenceItem *>(qgi)) {
				++found;
				QCOMPARE(back->pos(), QPointF(100, 200));
				QVERIFY(back->isSideView());
			}
		QCOMPARE(found, 1);
	}

	void plainFolioSavesNoLayoutSettings()
	{
		Diagram *folio = m_device->diagram();
		QVERIFY(!folio->cabinetLayoutEnabled());
		const QDomElement root = folio->toXml().documentElement();
		QVERIFY(!root.hasAttribute(QStringLiteral("cabinetLayout")));
		QVERIFY(root.firstChildElement(QStringLiteral("layout_boxes")).isNull());
	}

		//Review of #1400: a pasted box is part of what was pasted (so
		//undo takes it away), is linked, and a device has one box a view
	void pasteDoesNotDuplicateABox()
	{
		auto *box = place(m_device, false);
		m_layout->clearSelection();
		box->setSelected(true);
		QDomDocument copy = m_layout->toXml(false, true);
		QDomElement root = copy.documentElement();

		DiagramContent pasted;
		m_layout->fromXml(root, QPointF(400, 400), false, &pasted);
		QCOMPARE(pasted.m_layout_boxes.size(), 0);
		QCOMPARE(boxes().size(), 1);

			//The box gone, the paste brings it back, linked
		remove(box);
		DiagramContent pasted_again;
		m_layout->fromXml(root, QPointF(400, 400), false, &pasted_again);
		QCOMPARE(pasted_again.m_layout_boxes.size(), 1);
		CabinetLayoutReferenceItem *back = *pasted_again.m_layout_boxes.cbegin();
		QVERIFY(!back->isOrphaned());
		QCOMPARE(boxes().size(), 1);
	}

		//Review of #1400: boxes move together with the selection, in one
		//undo step
	void movingBoxesIsOneUndoStep()
	{
		auto *front = place(m_device, false);
		auto *side = place(m_device, true);
		front->setPos(QPointF(100, 100));
		side->setPos(QPointF(300, 100));
		m_layout->clearSelection();
		front->setSelected(true);
		side->setSelected(true);
		const int steps = m_layout->undoStack().count();

		m_layout->elementsMover().beginMovement(m_layout, front);
			//The box under the mouse is moved by the scene itself
		front->setPos(QPointF(150, 100));
		m_layout->elementsMover().continueMovement(QPointF(50, 0));
		m_layout->elementsMover().endMovement();
		QCOMPARE(front->pos(), QPointF(150, 100));
		QCOMPARE(side->pos(), QPointF(350, 100));
		QCOMPARE(m_layout->undoStack().count(), steps + 1);

		m_layout->undoStack().undo();
		QCOMPARE(front->pos(), QPointF(100, 100));
		QCOMPARE(side->pos(), QPointF(300, 100));
	}

	void oneBoxAView()
	{
		auto *front = place(m_device, false);
		QVERIFY(CabinetLayoutReferenceItem::existsReferenceFor(m_project, m_device->uuid(), false));
		QVERIFY(!CabinetLayoutReferenceItem::existsReferenceFor(m_project, m_device->uuid(), true));
		QVERIFY(!CabinetLayoutReferenceItem::existsReferenceFor(m_project, m_device->uuid(), false, front));
	}

	void addingIsUndoable()
	{
		auto *box = new CabinetLayoutReferenceItem(m_device->uuid(), false);
		m_layout->undoStack().push(new AddGraphicsObjectCommand(box, m_layout, QPointF(10, 10)));
		QCOMPARE(boxes().size(), 1);
		m_layout->undoStack().undo();
		QCOMPARE(boxes().size(), 0);
		m_layout->undoStack().redo();
		QCOMPARE(boxes().size(), 1);
	}

		//Review of #1400: the panel applies on OK only, unless live edit
		//is on, and one change is one undo step
	void propertiesPanelUndo()
	{
		auto *box = place(m_device, false);
		CabinetLayoutReferencePropertiesWidget panel(box);
		QUndoCommand *nothing = panel.associatedUndo();
		QVERIFY(!nothing);

		QPen pen = box->pen();
		pen.setStyle(Qt::DotLine);
		box->setPen(pen);
			//The panel follows the box
		QVERIFY(!panel.associatedUndo());

		const int steps = m_layout->undoStack().count();
		panel.setLiveEdit(true);
		box->setBrush(Qt::NoBrush);
		QCOMPARE(m_layout->undoStack().count(), steps);
		panel.setLiveEdit(false);
	}

		//Review of #2337: the panel follows a rotation, so its next
		//change does not turn the box back; a rotation stays in [0, 360[
	void panelKeepsTheRotation()
	{
		auto *box = place(m_device, false);
		CabinetLayoutReferencePropertiesWidget panel(box);
		box->setRotation(box->rotation() + 90);
		QVERIFY(!panel.associatedUndo());
		for (int i = 0 ; i < 4 ; ++i)
			box->setRotation(box->rotation() + 90);
		QCOMPARE(box->rotation(), 90.0);
		box->setRotation(-90);
		QCOMPARE(box->rotation(), 270.0);
		QVERIFY(!panel.associatedUndo());
	}

		//Review of #2337: deleting the sheet of the device makes the box
		//an orphan, undoing it links it again
	void deletingTheDeviceSheetOrphansTheBox()
	{
		auto *box = place(m_device, false);
		Diagram *folio = m_device->diagram();
		m_project->undoStack()->push(new RemoveDiagramCommand(m_project, folio));
		QVERIFY(box->isOrphaned());
		m_project->undoStack()->undo();
		QVERIFY(!box->isOrphaned());
	}

		//Review of #2337: the label of a small box is inside its bounding
		//rectangle, so moving it leaves nothing behind
	void labelIsInsideTheBoundingRect()
	{
		m_layout->setCabinetLayoutScale(10.0);
		setSize(m_device, QStringLiteral("18"), QStringLiteral("90"), QStringLiteral("70"));
		DiagramContext info = m_device->elementInformations();
		info.addValue(QStringLiteral("comment"), QStringLiteral("A rather long comment"));
		m_device->setElementInformations(info);
		auto *box = place(m_device, false);
		box->setDisplayedInfoKey(QStringLiteral("comment"));
		QVERIFY(box->boxRect().width() < 5);
		const qreal text = QFontMetricsF(box->font()).horizontalAdvance(
							   QStringLiteral("A rather long comment"));
		QVERIFY(box->boundingRect().width() >= text);
		box->setTextRotation(90);
		QVERIFY(box->boundingRect().height() >= text);
	}

		//Review of #2337: a device cut and pasted keeps its box, and undoing
		//the paste gives the box back to the device it stood for
	void cutAndPasteKeepsTheBox()
	{
		auto *box = place(m_device, false);
		Diagram *folio = m_device->diagram();
		const QUuid former = m_device->uuid();
		folio->clearSelection();
		m_device->setSelected(true);
		QDomDocument copy = folio->toXml(false, true);
		folio->undoStack().push(new DeleteQGraphicsItemCommand(folio, DiagramContent(folio)));
		QVERIFY(box->isOrphaned());

		QDomElement root = copy.documentElement();
		DiagramContent pasted;
		folio->fromXml(root, QPointF(200, 200), false, &pasted);
		QCOMPARE(pasted.m_elements.size(), 1);
		auto *paste = new PasteDiagramCommand(folio, pasted);
		paste->setMove(true);
		folio->undoStack().push(paste);
		Element *moved = pasted.m_elements.first();
		QVERIFY(moved->uuid() != former);
		QCOMPARE(box->sourceElementUuid(), moved->uuid());
		QVERIFY(!box->isOrphaned());

		folio->undoStack().undo();
		QCOMPARE(box->sourceElementUuid(), former);
		folio->undoStack().undo();
		QVERIFY(!box->isOrphaned());
	}

		//A plain copy and paste leaves the box to the device copied
	void copyAndPasteLeavesTheBox()
	{
		auto *box = place(m_device, false);
		Diagram *folio = m_device->diagram();
		folio->clearSelection();
		m_device->setSelected(true);
		QDomDocument copy = folio->toXml(false, true);
		QDomElement root = copy.documentElement();
		DiagramContent pasted;
		folio->fromXml(root, QPointF(200, 200), false, &pasted);
		folio->undoStack().push(new PasteDiagramCommand(folio, pasted));
		QCOMPARE(box->sourceElementUuid(), m_device->uuid());
		QVERIFY(!box->isOrphaned());
	}

		//Wiki review of #2337: a size with a decimal comma (imported or
		//older data) gives the box its size, and the device can be dropped
	void decimalCommaSizeIsRead()
	{
		setSize(m_device, QStringLiteral("17,6"), QStringLiteral(" 90 "), QStringLiteral("70,5"));
		QVERIFY(CabinetLayoutReferenceItem::hasSize(m_device, false));
		QVERIFY(CabinetLayoutReferenceItem::hasSize(m_device, true));
		auto *box = place(m_device, false);
		QCOMPARE(box->boxRect().size(), QSizeF(35.2, 180));
	}

		//Wiki review of #2337: the DXF export draws the boxes, as the SVG
		//export does
	void dxfExportDrawsTheBoxes()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const auto exportLayout = [&](const QString &name) {
			ExportProperties properties;
			properties.dxf_blocks = false;
			properties.dxf_attributes = false;
			const QSize folio = DxfExport::folioSize(m_layout, properties);
			const QString path = dir.filePath(name);
			DxfExport::write(m_layout, folio.width(), folio.height(), path, properties);
			QFile file(path);
			return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
		};
		const QByteArray without = exportLayout(QStringLiteral("without.dxf"));
		QVERIFY(!without.isEmpty());
		place(m_device, false);
		const QByteArray with = exportLayout(QStringLiteral("with.dxf"));
		QVERIFY(with.size() > without.size());
		const QString label = m_device->actualLabel();
		if (!label.isEmpty())
			QVERIFY(with.contains(label.toUtf8()));
	}

		//The picture of a device in the DXF: shapes that are only filled are
		//outlined, an open path stays open, a shape filled and stroked is
		//written once, and all take the colour of the layer
	void dxfExportDrawsThePicture()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("picture.dxf"));
			//The entities added by the box holding @p shapes: each POLYLINE
			//as its number of points, and the colours used
		const auto exported = [&](const QByteArray &shapes, QList<int> &points, QSet<QString> &colours) {
			ElementData data = m_device->elementData();
			data.m_layout_reference.source = QStringLiteral("direct");
			data.m_layout_reference.format = QStringLiteral("svg");
			data.m_layout_reference.data = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 45 90\">"
					+ shapes + "</svg>";
			m_device->setElementData(data);
			auto *box = place(m_device, false);
			QVERIFY(box->hasLayoutPicture());
			DrawingLayers::setLayerOf(box, QStringLiteral("Boxes"));
			ExportProperties properties;
			properties.dxf_blocks = false;
			properties.dxf_attributes = false;
			DxfExport::write(m_layout, 1000, 1000, path, properties);
			remove(box);
			QFile file(path);
			QVERIFY(file.open(QIODevice::ReadOnly));
			const QStringList lines = QString::fromUtf8(file.readAll()).split(QStringLiteral("\r\n"));
			points.clear();
			colours.clear();
			QString entity, layer;
			for (int i = 0 ; i + 1 < lines.size() ; i += 2) {
				const QString code = lines.at(i).trimmed();
				if (code == QLatin1String("0")) {
					entity = lines.at(i + 1);
					layer.clear();
				} else if (code == QLatin1String("8")) {
					layer = lines.at(i + 1);
					if (layer != QLatin1String("Boxes")) continue;
					if (entity == QLatin1String("POLYLINE")) points << 0;
					else if (entity == QLatin1String("VERTEX") && !points.isEmpty()) ++points.last();
				} else if (code == QLatin1String("62") && layer == QLatin1String("Boxes")) {
					colours << lines.at(i + 1).trimmed();
				}
			}
		};
		QList<int> points;
		QSet<QString> colours;
			//The box itself is the first POLYLINE, of 5 points
		exported("<rect x='5' y='5' width='20' height='50' fill='#00ff00'/>", points, colours);
		QCOMPARE(points, QList<int>({5, 5}));
		exported("<path d='M5 5 L30 5 L30 50' fill='none' stroke='black'/>", points, colours);
		QCOMPARE(points, QList<int>({5, 3}));
		exported("<rect x='5' y='5' width='20' height='50' fill='#00ff00' stroke='black'/>", points, colours);
		QCOMPARE(points, QList<int>({5, 5}));

		DrawingLayers::Set set;
		set.layers.append({QStringLiteral("Boxes"), true});
		set.layers.last().color = Qt::red;
		m_project->setDrawingLayers(set);
		exported("<rect x='5' y='5' width='20' height='50' fill='#00ff00'/>", points, colours);
		QCOMPARE(colours, QSet<QString>({QString::number(Createdxf::dxfColor(QColor(Qt::red)))}));
	}

		//Part 3: the dock lists the devices with a size, a placed one grey
	void dockListsTheDevicesWithASize()
	{
		CabinetLayoutDeviceModel *model = listFor(m_layout);
		const QModelIndex row = rowOf(*model, m_device->uuid());
		QVERIFY(row.isValid());
		QVERIFY(row.data(CabinetLayoutDeviceModel::PlaceableRole).toBool());
		QVERIFY(model->flags(row) & Qt::ItemIsDragEnabled);
		QVERIFY(row.data().toString().startsWith(m_device->actualLabel()));
		std::unique_ptr<QMimeData> data(model->mimeData({row}));
		QVERIFY(data);
		QCOMPARE(CabinetLayoutDeviceModel::device(data.get()), m_device->uuid());

			//Without a size it is not listed
		setSize(m_device, QString(), QString(), QString());
		model = listFor(m_layout);
		QVERIFY(!rowOf(*model, m_device->uuid()).isValid());
	}

	void dockGreysAPlacedDevice()
	{
		m_layout->undoStack().push(new AddGraphicsObjectCommand(
			new CabinetLayoutReferenceItem(m_device->uuid(), false), m_layout, QPointF(0, 0)));
		CabinetLayoutDeviceModel *model = listFor(m_layout);
		QModelIndex row = rowOf(*model, m_device->uuid());
		QVERIFY(row.isValid());
		QVERIFY(!row.data(CabinetLayoutDeviceModel::PlaceableRole).toBool());
		QVERIFY(!(model->flags(row) & Qt::ItemIsDragEnabled));
		QVERIFY(!model->mimeData({row}));

			//Free again in side view
		m_layout->setCabinetLayoutView(Diagram::CabinetLayoutSide);
		model = listFor(m_layout);
		row = rowOf(*model, m_device->uuid());
		QVERIFY(row.data(CabinetLayoutDeviceModel::PlaceableRole).toBool());
	}

	void dockGreysADeviceWithoutTheViewsSize()
	{
		setSize(m_device, QString(), QStringLiteral("90"), QStringLiteral("70"));
		CabinetLayoutDeviceModel *model = listFor(m_layout);
		QVERIFY(!rowOf(*model, m_device->uuid()).data(CabinetLayoutDeviceModel::PlaceableRole).toBool());
		m_layout->setCabinetLayoutView(Diagram::CabinetLayoutSide);
		model = listFor(m_layout);
		QVERIFY(rowOf(*model, m_device->uuid()).data(CabinetLayoutDeviceModel::PlaceableRole).toBool());
	}

		//Review of #2361: a reload keeps the folios the user collapsed and
		//the selected device; a filter opens every folio until cleared
	void dockKeepsCollapsedFoliosAndSelection()
	{
		m_project->dataBase()->updateDB();
		CabinetLayoutDockWidget dock;
		dock.show();
		dock.setProject(m_project);
		dock.setActiveFolio(m_layout);
		auto *tree = dock.findChild<QTreeView *>();
		QVERIFY(tree);
		QTRY_VERIFY(tree->model()->rowCount() > 0);

		const auto deviceRow = [tree, this]() {
			const QModelIndexList found = tree->model()->match(tree->model()->index(0, 0),
				CabinetLayoutDeviceModel::UuidRole, m_device->uuid(), 1,
				Qt::MatchExactly | Qt::MatchRecursive);
			return found.isEmpty() ? QModelIndex() : found.first();
		};
		QModelIndex device = deviceRow();
		QVERIFY(device.isValid());
		tree->setCurrentIndex(device);
			//As a user would: on the laid out list
		tree->doItemsLayout();
		tree->collapse(device.parent());
		QVERIFY(!tree->isExpanded(device.parent()));

			//Another reload, as after a device is placed
		QSignalSpy reloaded(dock.model(), &QAbstractItemModel::rowsInserted);
		dock.setActiveFolio(m_device->diagram());
		QTRY_VERIFY(!reloaded.isEmpty());
		QApplication::processEvents();
		device = deviceRow();
		QVERIFY(device.isValid());
		QVERIFY(!tree->isExpanded(device.parent()));
		QCOMPARE(tree->currentIndex(), device);

			//The other folios stay open
		for (int row = 0 ; row < tree->model()->rowCount() ; ++row) {
			const QModelIndex folio = tree->model()->index(row, 0);
			if (folio != device.parent()) QVERIFY(tree->isExpanded(folio));
		}

		auto *filter = dock.findChild<QLineEdit *>();
		QVERIFY(filter);
		filter->setText(device.data().toString());
		device = deviceRow();
		QVERIFY(tree->isExpanded(device.parent()));
		filter->clear();
		device = deviceRow();
		QVERIFY(!tree->isExpanded(device.parent()));
	}

		//A drop on a cabinet layout folio starts the placement of the box;
		//a click puts it down, as one undo step
	void dropPlacesTheBox()
	{
		DiagramView view(m_layout);
		view.resize(800, 600);
		QApplication::processEvents();
		std::unique_ptr<QMimeData> data(dragOf(m_device->uuid()));
		const QPoint at = view.viewport()->rect().center();

		QDragEnterEvent enter(at, Qt::CopyAction, data.get(), Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(view.viewport(), &enter);
		QVERIFY(enter.isAccepted());
		QDropEvent drop(at, Qt::CopyAction, data.get(), Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(view.viewport(), &drop);
		QVERIFY(m_layout->eventInterfaceIsRunning());
		QCOMPARE(boxes().size(), 1);

		const int steps = m_layout->undoStack().count();
		QTest::mouseClick(view.viewport(), Qt::LeftButton, Qt::NoModifier, at);
		QVERIFY(!m_layout->eventInterfaceIsRunning());
		QCOMPARE(m_layout->undoStack().count(), steps + 1);
		QCOMPARE(boxes().size(), 1);
		QVERIFY(!boxes().first()->isOrphaned());

			//A second drop of the same device does nothing
		QDropEvent again(at, Qt::CopyAction, data.get(), Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(view.viewport(), &again);
		QVERIFY(!m_layout->eventInterfaceIsRunning());
		QCOMPARE(boxes().size(), 1);

		m_layout->undoStack().undo();
		QCOMPARE(boxes().size(), 0);
	}

	void plainFolioRefusesTheDrop()
	{
		Diagram *plain = m_device->diagram();
		DiagramView view(plain);
		view.resize(800, 600);
		std::unique_ptr<QMimeData> data(dragOf(m_device->uuid()));
		const QPoint at = view.viewport()->rect().center();
		QDragEnterEvent enter(at, Qt::CopyAction, data.get(), Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(view.viewport(), &enter);
		QVERIFY(!enter.isAccepted());
		QDropEvent drop(at, Qt::CopyAction, data.get(), Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(view.viewport(), &drop);
		QVERIFY(!plain->eventInterfaceIsRunning());
	}
};

QTEST_MAIN(tst_cabinetlayout)
#include "tst_cabinetlayout.moc"
