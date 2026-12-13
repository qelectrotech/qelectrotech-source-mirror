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
#include "diagram.h"
#include "itemgroups.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/diagramimageitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/independenttextitem.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "qetproject.h"
#include "qetresult.h"
#include "undocommand/scalegroupcommand.h"
#include "undocommand/symboltopicturecommand.h"

#include <QDomDocument>
#include <QPixmap>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

/**
	Scaling a group of items (ScaleGroupCommand): pictures, shapes and free
	texts take the factor, symbols only move and stay on the grid, nothing
	is written that QElectroTech 0.100 would not read, and undo gives the
	folio back as it was.
*/
class tst_groupscale : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;
	const QUuid m_group = QUuid::createUuid();

		/// a project of one folio: a symbol, a rectangle, a line and a
		/// text in one group
	QString project()
	{
		const QString g = m_group.toString();
		const QString qet = QStringLiteral(
			"<project title=\"t\" version=\"0.100.0\"><properties/>"
			"<diagram title=\"f\" order=\"1\" version=\"0.100.0\" cols=\"17\" rows=\"8\" colsize=\"60\" rowsize=\"80\" height=\"660\">"
			"<elements><element type=\"embed://import/s.elmt\" x=\"100\" y=\"100\" orientation=\"0\" uuid=\"{11111111-1111-1111-1111-111111111111}\" group=\"%1\"><terminals/><inputs/></element>"
			"<element type=\"embed://import/p.elmt\" x=\"400\" y=\"300\" orientation=\"0\" uuid=\"{55555555-5555-5555-5555-555555555555}\" group=\"%1\"><terminals/><inputs/></element></elements>"
			"<shapes>"
			"<shape type=\"Rectangle\" x1=\"200\" y1=\"100\" x2=\"260\" y2=\"140\" rx=\"4\" ry=\"4\" is_movable=\"1\" closed=\"0\" z=\"1\" group=\"%1\" uuid=\"{22222222-2222-2222-2222-222222222222}\"><pen style=\"SolidLine\" color=\"#000000\" widthF=\"1\"/><brush style=\"NoBrush\" color=\"#000000\"/></shape>"
			"<shape type=\"Line\" x1=\"100\" y1=\"300\" x2=\"200\" y2=\"300\" is_movable=\"1\" closed=\"0\" z=\"1\" group=\"%1\" uuid=\"{33333333-3333-3333-3333-333333333333}\"><pen style=\"SolidLine\" color=\"#000000\" widthF=\"1\"/><brush style=\"NoBrush\" color=\"#000000\"/></shape>"
			"</shapes>"
			"<inputs><input x=\"100\" y=\"200\" text=\"Pump\" rotation=\"0\" font=\"Sans Serif,9,-1,5,50,0,0,0,0,0\" group=\"%1\"/></inputs>"
			"<conductors/></diagram>"
			"<collection><category name=\"import\"><names><name lang=\"en\">import</name></names>"
			"<element name=\"s.elmt\"><definition type=\"element\" width=\"40\" height=\"40\" hotspot_x=\"20\" hotspot_y=\"20\" link_type=\"simple\" version=\"0.100.0\">"
			"<names><name lang=\"en\">s</name></names><informations/><description>"
			"<rect x=\"-10\" y=\"-10\" width=\"20\" height=\"20\" antialias=\"false\" style=\"line-style:normal;line-weight:normal;filling:none;color:black\"/>"
			"<terminal x=\"0\" y=\"-10\" orientation=\"n\" name=\"1\" type=\"Generic\" uuid=\"{44444444-4444-4444-4444-444444444444}\"/>"
			"</description></definition></element>"
			"<element name=\"p.elmt\"><definition type=\"element\" width=\"80\" height=\"120\" hotspot_x=\"0\" hotspot_y=\"0\" link_type=\"simple\" version=\"0.100.0\">"
			"<names><name lang=\"en\">p</name></names><informations/><description>"
			"<rect x=\"0\" y=\"0\" width=\"80\" height=\"120\" antialias=\"false\" style=\"line-style:normal;line-weight:normal;filling:none;color:black\"/>"
			"<rect x=\"10\" y=\"10\" width=\"60\" height=\"30\" antialias=\"false\" style=\"line-style:normal;line-weight:normal;filling:black;color:black\"/>"
			"</description></definition></element></category></collection></project>").arg(g);
		const QString path = m_dir.filePath(QStringLiteral("group.qet"));
		QFile f(path);
		if (!f.open(QIODevice::WriteOnly)) return QString();
		f.write(qet.toUtf8());
		return path;
	}

		/// a project of one folio: two symbols with terminals in one
		/// group, joined by a wire shaped by hand (down, across, up)
		/// whose path is given in its <segment> children
	QString wiredProject()
	{
		const QString g = m_group.toString();
		auto placed = [&](const char *uuid, int first_id, int x) {
			return QStringLiteral(
				"<element type=\"embed://import/b.elmt\" x=\"%1\" y=\"200\" orientation=\"0\" uuid=\"%2\" group=\"%3\"><terminals>"
				"<terminal orientation=\"2\" x=\"0\" y=\"10\" id=\"%4\"/>"
				"<terminal orientation=\"0\" x=\"0\" y=\"-10\" id=\"%5\"/>"
				"</terminals><inputs/></element>")
				.arg(x).arg(QLatin1String(uuid), g).arg(first_id).arg(first_id + 1);
		};
		const QString qet = QStringLiteral(
			"<project title=\"t\" version=\"0.100.0\"><properties/>"
			"<diagram title=\"f\" order=\"1\" version=\"0.100.0\" cols=\"17\" rows=\"8\" colsize=\"60\" rowsize=\"80\" height=\"660\">"
			"<elements>%1%2</elements>"
			"<conductors><conductor uuid=\"{66666666-6666-6666-6666-666666666666}\" terminal1=\"0\" terminal2=\"3\" type=\"multi\" num=\"\">"
			"<segment orientation=\"vertical\" length=\"40\"/>"
			"<segment orientation=\"horizontal\" length=\"200\"/>"
			"<segment orientation=\"vertical\" length=\"-60\"/>"
			"</conductor></conductors></diagram>"
			"<collection><category name=\"import\"><names><name lang=\"en\">import</name></names>"
			"<element name=\"b.elmt\"><definition type=\"element\" width=\"30\" height=\"40\" hotspot_x=\"15\" hotspot_y=\"20\" link_type=\"simple\" version=\"0.100.0\">"
			"<names><name lang=\"en\">b</name></names><informations/><description>"
			"<rect x=\"-5\" y=\"-10\" width=\"10\" height=\"20\" antialias=\"false\" style=\"line-style:normal;line-weight:normal;filling:none;color:black\"/>"
			"<terminal x=\"0\" y=\"-10\" orientation=\"n\" name=\"n\" type=\"Generic\"/>"
			"<terminal x=\"0\" y=\"10\" orientation=\"s\" name=\"s\" type=\"Generic\"/>"
			"</description></definition></element></category></collection></project>")
			.arg(placed("{77777777-7777-7777-7777-777777777777}", 0, 100),
			     placed("{88888888-8888-8888-8888-888888888888}", 2, 300));
		const QString path = m_dir.filePath(QStringLiteral("wired.qet"));
		QFile f(path);
		if (!f.open(QIODevice::WriteOnly)) return QString();
		f.write(qet.toUtf8());
		return path;
	}

		/// the scene points of the path of @a conductor
	static QList<QPointF> pathOf(Conductor *conductor)
	{
		QList<QPointF> points;
		const QPainterPath path = conductor->path();
		for (int i = 0 ; i < path.elementCount() ; ++i)
			points << conductor->mapToScene(QPointF(path.elementAt(i)));
		return points;
	}

	static QString xml(Diagram *diagram)
	{
		return diagram->toXml().toString(1);
	}

		/// the symbol with terminals, or the one without (the panel)
	static Element *symbol(Diagram *diagram, bool with_terminals)
	{
		for (QGraphicsItem *item : diagram->items())
			if (item->type() == Element::Type
			    && static_cast<Element *>(item)->terminals().isEmpty() != with_terminals)
				return static_cast<Element *>(item);
		return nullptr;
	}

	template <class T> static T *first(Diagram *diagram)
	{
		for (QGraphicsItem *item : diagram->items())
			if (item->type() == T::Type) return static_cast<T *>(item);
		return nullptr;
	}

	static QetShapeItem *shape(Diagram *diagram, QetShapeItem::ShapeType type)
	{
		for (QGraphicsItem *item : diagram->items())
			if (item->type() == QetShapeItem::Type
			    && static_cast<QetShapeItem *>(item)->shapeType() == type)
				return static_cast<QetShapeItem *>(item);
		return nullptr;
	}

	void selectGroup(Diagram *diagram)
	{
		diagram->clearSelection();
		for (QGraphicsItem *item : diagram->items())
			if (ItemGroups::groupOf(item) == m_group) item->setSelected(true);
	}

	private slots:
		void initTestCase()
		{
			QVERIFY(m_dir.isValid());
		}

		void scaledPoint()
		{
			QCOMPARE(ScaleGroupCommand::scaled(QPointF(30, 50), QPointF(10, 10), 2),
				 QPointF(50, 90));
			QCOMPARE(ScaleGroupCommand::scaled(QPointF(30, 50), QPointF(10, 10), 0.5),
				 QPointF(20, 30));
		}

		void offUnlessTurnedOn()
		{
			QSettings settings;
			const QVariant kept = settings.value(QString::fromLatin1(ScaleGroupCommand::settings_key));
			settings.remove(QString::fromLatin1(ScaleGroupCommand::settings_key));
			QVERIFY(!ScaleGroupCommand::enabledInSettings());
			if (kept.isValid())
				settings.setValue(QString::fromLatin1(ScaleGroupCommand::settings_key), kept);
		}

		void scalesTheGroup()
		{
			const QString path = project();
			QVERIFY(!path.isEmpty());
			QETProject qet(path);
			QVERIFY(!qet.diagrams().isEmpty());
			Diagram *diagram = qet.diagrams().first();

			QPixmap pixmap(40, 20);
			pixmap.fill(QColor(30, 120, 200));
			auto *image = new DiagramImageItem(pixmap);
			diagram->addItem(image);
			image->setPos(300, 100);
			ItemGroups::setGroup(image, m_group);

			Element *symbol = tst_groupscale::symbol(diagram, true);
			Element *panel = tst_groupscale::symbol(diagram, false);
			QVERIFY(panel && !symbol->canBeScaled() && panel->canBeScaled());
			const QPointF panel_pos = panel->pos();
			const QRectF panel_rect = panel->sceneBoundingRect();
			IndependentTextItem *text = first<IndependentTextItem>(diagram);
			QetShapeItem *rect = shape(diagram, QetShapeItem::Rectangle);
			QetShapeItem *line = shape(diagram, QetShapeItem::Line);
			QVERIFY(symbol && text && rect && line);

			selectGroup(diagram);
			QVERIFY(ScaleGroupCommand::canScale(diagram));
			diagram->clearSelection();
			symbol->setSelected(true);  // the group completes the selection
			selectGroup(diagram);

			const QString before = xml(diagram);
			const QString keep = qEnvironmentVariable("QET_KEEP_GROUPSCALE");
			if (!keep.isEmpty()) {
				QVERIFY(qet.write().isOk());
				const QString unscaled = QString(keep).replace(QLatin1String(".qet"), QLatin1String("_before.qet"));
				QFile::remove(unscaled);
				QVERIFY(QFile::copy(path, unscaled));
			}
			const QSizeF symbol_size = symbol->boundingRect().size();
			const QRectF image_before = image->sceneBoundingRect();
			const qreal font_before = text->font().pointSizeF();
			const QLineF line_before(line->mapToScene(line->line().p1()), line->mapToScene(line->line().p2()));

			auto *command = new ScaleGroupCommand(diagram->selectedItems(), 2, diagram);
			QVERIFY(command->isValid());
			diagram->undoStack().push(command);

				// the symbol: same size, on the grid
			QCOMPARE(int(symbol->pos().x()) % 10, 0);
			QCOMPARE(int(symbol->pos().y()) % 10, 0);
			QCOMPARE(symbol->boundingRect().size(), symbol_size);

				// the panel, without terminals: twice the size
			QCOMPARE(panel->symbolScale(), 2.0);
			QVERIFY(qAbs(panel->sceneBoundingRect().width() - 2 * panel_rect.width()) < 1.5);
			QVERIFY(panel->pos() != panel_pos);

				// shapes: twice the size, no transform of their own
			QVERIFY(rect->shapeTransform().isIdentity());
			const QLineF line_after(line->mapToScene(line->line().p1()), line->mapToScene(line->line().p2()));
			QCOMPARE(line_after.length(), 2 * line_before.length());
			QCOMPARE(rect->rect().width(), 120.0);
			QCOMPARE(rect->rect().height(), 80.0);
			QCOMPARE(rect->XRadius(), 8.0);

				// the picture: twice the size
			QCOMPARE(image->scaleFactorX(), 2.0);
			QCOMPARE(image->scaleFactorY(), 2.0);
			QVERIFY(qAbs(image->sceneBoundingRect().width() - 2 * image_before.width()) < 1.5);

				// the text: twice the font
			QCOMPARE(text->font().pointSizeF(), 2 * font_before);

				// nothing QElectroTech 0.100 does not know
			const QString after = xml(diagram);
			QVERIFY(!after.contains(QLatin1String("<transform")));
			QVERIFY(after.contains(QLatin1String("size=\"2\"")));
			QVERIFY(after.contains(QLatin1String("scale=\"2\"")));
			QVERIFY(!before.contains(QLatin1String("scale=")));
			QVERIFY(after != before);

				// undo: the folio as it was
			diagram->undoStack().undo();
			QCOMPARE(xml(diagram), before);
			diagram->undoStack().redo();
			QCOMPARE(xml(diagram), after);

				// saved and opened again: the same folio
			QVERIFY(qet.write().isOk());
			QETProject again(path);
			QVERIFY(!again.diagrams().isEmpty());
			const QString reopened = xml(again.diagrams().first());
			for (const QString &part : {QStringLiteral("size=\"2\""), QStringLiteral("x1=\"")})
				QVERIFY(reopened.contains(part));
			QVERIFY(!reopened.contains(QLatin1String("<transform")));
			QCOMPARE(tst_groupscale::symbol(again.diagrams().first(), false)->symbolScale(), 2.0);
			QCOMPARE(tst_groupscale::symbol(again.diagrams().first(), true)->symbolScale(), 1.0);
				// QET_KEEP_GROUPSCALE: where to keep the saved project, to
				// open it in an earlier version by hand
			if (!keep.isEmpty()) {
				QFile::remove(keep);
				QVERIFY(QFile::copy(path, keep));
			}
		}

		void halfAndBack()
		{
			const QString path = project();
			QETProject qet(path);
			Diagram *diagram = qet.diagrams().first();
			selectGroup(diagram);
			QetShapeItem *rect = shape(diagram, QetShapeItem::Rectangle);
			const QRectF scene_before = rect->mapRectToScene(rect->rect());
			diagram->undoStack().push(new ScaleGroupCommand(diagram->selectedItems(), 0.5, diagram));
			selectGroup(diagram);
			diagram->undoStack().push(new ScaleGroupCommand(diagram->selectedItems(), 2, diagram));
			const QRectF scene_after = rect->mapRectToScene(rect->rect());
			QCOMPARE(scene_after.size(), scene_before.size());
		}

		void panelToPicture()
		{
			const QString path = project();
			QETProject qet(path);
			Diagram *diagram = qet.diagrams().first();
			Element *panel = symbol(diagram, false);
			Element *with_terminals = symbol(diagram, true);
			diagram->clearSelection();
			with_terminals->setSelected(true);
			QVERIFY(SymbolToPictureCommand::convertible(diagram->selectedItems()).isEmpty());
			selectGroup(diagram);
			QVERIFY(SymbolToPictureCommand::canConvert(diagram));
			QCOMPARE(SymbolToPictureCommand::convertible(diagram->selectedItems()),
				 QList<Element *>{panel});

			panel->setSymbolScale(1.5);
			const QRectF rect = panel->sceneBoundingRect();
			const QString before = xml(diagram);
			const int images_before = diagram->items().size();
			diagram->undoStack().push(new SymbolToPictureCommand({panel}, diagram));

			QVERIFY(!symbol(diagram, false));
			QVERIFY(symbol(diagram, true));
			DiagramImageItem *picture = first<DiagramImageItem>(diagram);
			QVERIFY(picture);
			QCOMPARE(ItemGroups::groupOf(picture), m_group);
			const QRectF image_rect = picture->mapRectToScene(picture->imageRect());
			QVERIFY2(qAbs(image_rect.left() - rect.left()) < 1
				 && qAbs(image_rect.top() - rect.top()) < 1
				 && qAbs(image_rect.width() - rect.width()) < 1
				 && qAbs(image_rect.height() - rect.height()) < 1,
				 qPrintable(QStringLiteral("%1,%2 %3x%4 for %5,%6 %7x%8")
					    .arg(image_rect.left()).arg(image_rect.top())
					    .arg(image_rect.width()).arg(image_rect.height())
					    .arg(rect.left()).arg(rect.top())
					    .arg(rect.width()).arg(rect.height())));
			const QString after = xml(diagram);
			QVERIFY(!after.contains(QLatin1String("<transform")));
			QVERIFY(after.contains(QLatin1String("<image")));
			const QString keep = qEnvironmentVariable("QET_KEEP_GROUPSCALE");
			if (!keep.isEmpty()) {
				QVERIFY(qet.write().isOk());
				const QString kept = QString(keep).replace(QLatin1String(".qet"), QLatin1String("_picture.qet"));
				QFile::remove(kept);
				QVERIFY(QFile::copy(path, kept));
			}

			diagram->undoStack().undo();
			QVERIFY(symbol(diagram, false));
			QVERIFY(!first<DiagramImageItem>(diagram));
			QCOMPARE(diagram->items().size(), images_before);
			QCOMPARE(xml(diagram), before);
		}

		void panelPicturePixels()
		{
			const QString path = project();
			QETProject qet(path);
			Diagram *diagram = qet.diagrams().first();
			const QImage image = SymbolToPictureCommand::picture(symbol(diagram, false)).toImage();
			QVERIFY(!image.isNull());
				// the filled box inside, 10..70 x 10..40 of the panel
			const qreal per_px = image.width() / symbol(diagram, false)->sceneBoundingRect().width();
			QCOMPARE(qAlpha(image.pixel(int(40 * per_px), int(25 * per_px))), 255);
				// outside both boxes: transparent
			QCOMPARE(qAlpha(image.pixel(int(40 * per_px), int(80 * per_px))), 0);
		}

		void notForAFootprint()
		{
				// a cabinet footprint takes its size from its article
			const QString path = project();
			QFile f(path);
			QVERIFY(f.open(QIODevice::ReadOnly));
			QString qet = QString::fromUtf8(f.readAll());
			f.close();
			qet.replace(QLatin1String("hotspot_x=\"0\" hotspot_y=\"0\" link_type=\"simple\""),
				    QLatin1String("hotspot_x=\"0\" hotspot_y=\"0\" link_type=\"thumbnail\""));
			QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
			f.write(qet.toUtf8());
			f.close();
			QETProject project(path);
			Diagram *diagram = project.diagrams().first();
			Element *footprint = symbol(diagram, false);
			QVERIFY(footprint);
			QVERIFY(!footprint->canBeScaled());
			selectGroup(diagram);
			QVERIFY(SymbolToPictureCommand::convertible(diagram->selectedItems()).isEmpty());
			diagram->undoStack().push(new ScaleGroupCommand(diagram->selectedItems(), 2, diagram));
			QCOMPARE(footprint->symbolScale(), 1.0);
		}

		/// A wire shaped by hand between two symbols of the group gets
		/// its own path back on undo, and the scaled one again on redo
		void undoGivesTheWireBack()
		{
			const QString path = wiredProject();
			QVERIFY(!path.isEmpty());
			QETProject qet(path);
			QVERIFY(!qet.diagrams().isEmpty());
			Diagram *diagram = qet.diagrams().first();
			Conductor *wire = first<Conductor>(diagram);
			QVERIFY(wire);
			const QList<QPointF> before = pathOf(wire);
			QVERIFY2(before.size() >= 4, "the wire keeps its hand-made path");

			selectGroup(diagram);
			auto *command = new ScaleGroupCommand(diagram->selectedItems(), 2, diagram);
			QVERIFY(command->isValid());
			diagram->undoStack().push(command);
			const QList<QPointF> scaled = pathOf(wire);
			QVERIFY(scaled != before);

			diagram->undoStack().undo();
			QCOMPARE(pathOf(wire), before);
			diagram->undoStack().redo();
			QCOMPARE(pathOf(wire), scaled);
			diagram->undoStack().undo();
			QCOMPARE(pathOf(wire), before);
		}

		/// A scale in the file of a symbol with terminals (a file edited
		/// by hand, or from elsewhere) is not taken: its terminals stay on
		/// the grid, and the project saves as QElectroTech 0.100 wrote it
		void noScaleForASymbolWithTerminals()
		{
			QString path = project();
			QFile f(path);
			QVERIFY(f.open(QIODevice::ReadOnly));
			QString text = QString::fromUtf8(f.readAll());
			f.close();
			const QString uuid = QStringLiteral("uuid=\"{11111111-1111-1111-1111-111111111111}\"");
			const QString panel = QStringLiteral("uuid=\"{55555555-5555-5555-5555-555555555555}\"");
			QVERIFY(text.contains(uuid) && text.contains(panel));
			text.replace(uuid, uuid + QStringLiteral(" scale=\"2\""));
			text.replace(panel, panel + QStringLiteral(" scale=\"2\""));
			QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
			f.write(text.toUtf8());
			f.close();

			QETProject qet(path);
			Diagram *diagram = qet.diagrams().first();
			Element *symbol = tst_groupscale::symbol(diagram, true);
			Element *panel_symbol = tst_groupscale::symbol(diagram, false);
			QVERIFY(symbol && panel_symbol);
			QCOMPARE(symbol->symbolScale(), 1.0);
			QCOMPARE(panel_symbol->symbolScale(), 2.0);
			symbol->setProperty("symbolScale", 3.0);
			QCOMPARE(symbol->symbolScale(), 1.0);
			const QDomElement saved = diagram->toXml().documentElement();
			int scaled_symbols = 0;
			const QDomNodeList elements = saved.elementsByTagName(QStringLiteral("element"));
			for (int i = 0 ; i < elements.size() ; ++i)
				if (elements.at(i).toElement().hasAttribute(QStringLiteral("scale")))
					++scaled_symbols;
			QCOMPARE(scaled_symbols, 1);
		}

		void notForAPlainSelection()
		{
			const QString path = project();
			QETProject qet(path);
			Diagram *diagram = qet.diagrams().first();
			diagram->clearSelection();
			shape(diagram, QetShapeItem::Rectangle)->setSelected(true);
				// one member alone is not the whole group
			bool whole = true;
			for (QGraphicsItem *item : diagram->items())
				if (ItemGroups::groupOf(item) == m_group && !item->isSelected()) whole = false;
			QCOMPARE(ScaleGroupCommand::canScale(diagram), whole);
			QVERIFY(!ScaleGroupCommand({}, 2, diagram).isValid());
			QVERIFY(!ScaleGroupCommand(diagram->selectedItems(), 1, diagram).isValid());
		}
};

QET_APP_TEST_MAIN(tst_groupscale)
#include "tst_groupscale.moc"
