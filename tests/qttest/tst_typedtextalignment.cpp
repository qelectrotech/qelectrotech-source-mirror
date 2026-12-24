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
#include "factory/elementfactory.h"
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "qetapp.h"
#include "qetapptest.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/element.h"
#include "QetGraphicsItemModeler/qetgraphicshandleritem.h"
#include "qetproject.h"

#include <QDomDocument>
#include <QGraphicsSceneMouseEvent>
#include <QKeyEvent>
#include <QUndoStack>
#include <QtTest>

/**
	A text of a symbol typed in on the folio keeps its alignment point, as
	one changed in the properties does, while it is typed and after an undo
	(issue #2275).
*/
class tst_typedtextalignment : public QObject
{
	Q_OBJECT

	static DynamicElementTextItem *textOn(Diagram *diagram,
										  Qt::Alignment alignment,
										  qreal rotation, qreal width)
	{
		auto *collection = diagram->project()->embeddedElementCollection();
		QDomDocument definition;
		definition.setContent(QStringLiteral(
			R"(<definition type="element" link_type="simple" width="20" height="20" hotspot_x="10" hotspot_y="10">
<names><name lang="en">lamp</name></names>
<description><line x1="-5" y1="0" x2="5" y2="0"/></description></definition>)"));
		if (!collection->addElementDefinition(QStringLiteral("import"),
											  QStringLiteral("lamp"),
											  definition.documentElement()))
			return nullptr;
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/lamp.elmt"),
							 diagram->project()), nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(200, 200);
		auto *text = new DynamicElementTextItem(element);
		element->addDynamicTextItem(text);
		text->setTextFrom(DynamicElementTextItem::UserText);
		text->setText(QStringLiteral("Robota long"));
		text->setTextWidth(width);
		text->setAlignment(alignment);
		text->setRotation(rotation);
		text->setPos(-30, -40);
		return text;
	}

		/// Where the alignment point of the text stands on its symbol
	static QPointF anchor(DynamicElementTextItem *text)
	{
		const QRectF r = text->boundingRect();
		const Qt::Alignment a = text->alignment();
		const qreal x = a & Qt::AlignRight ? r.right()
						: a & Qt::AlignHCenter ? r.center().x() : 0;
		const qreal y = a & Qt::AlignBottom ? r.bottom()
						: a & Qt::AlignVCenter ? r.center().y() : 0;
		return text->mapToParent(QPointF(x, y));
	}

	static bool same(const QPointF &a, const QPointF &b)
	{
		return QLineF(a, b).length() < 0.01;
	}

	static void type(Diagram *diagram, int key, const QString &text = QString(),
					 Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		QKeyEvent press(QEvent::KeyPress, key, modifiers, text);
		QCoreApplication::sendEvent(diagram, &press);
	}

		/// As a double click does, on the folio of the active window
	static void edit(Diagram *diagram, DynamicElementTextItem *text)
	{
		QEvent activate(QEvent::WindowActivate);
		QCoreApplication::sendEvent(diagram, &activate);
		diagram->setFocus();
		text->setFlag(QGraphicsItem::ItemIsFocusable);
		text->setTextInteractionFlags(Qt::TextEditorInteraction);
		text->setFocus(Qt::MouseFocusReason);
	}

		/// The left width handle of the only selected text
	static QetGraphicsHandlerItem *leftHandle(Diagram *diagram)
	{
		QetGraphicsHandlerItem *left = nullptr;
		for (QGraphicsItem *item : diagram->items()) {
			auto *handle = dynamic_cast<QetGraphicsHandlerItem *>(item);
			if (handle && (!left || handle->scenePos().x() < left->scenePos().x()))
				left = handle;
		}
		return left;
	}

	static void mouse(Diagram *diagram, QGraphicsItem *on, QEvent::Type type,
					  const QPointF &at)
	{
		QGraphicsSceneMouseEvent event(type);
		event.setScenePos(at);
		event.setButton(Qt::LeftButton);
		event.setButtons(Qt::LeftButton);
		diagram->sendEvent(on, &event);
	}

private slots:
	void initTestCase() { QETApp::instance(); }

	void typedOnTheFolio_data()
	{
		QTest::addColumn<int>("alignment");
		QTest::addColumn<qreal>("rotation");
		QTest::addColumn<qreal>("width");

		QTest::newRow("top left") << int(Qt::AlignTop | Qt::AlignLeft) << 0.0 << -1.0;
		QTest::newRow("top centre") << int(Qt::AlignTop | Qt::AlignHCenter) << 0.0 << -1.0;
		QTest::newRow("top right") << int(Qt::AlignTop | Qt::AlignRight) << 0.0 << -1.0;
		QTest::newRow("bottom centre") << int(Qt::AlignBottom | Qt::AlignHCenter) << 0.0 << -1.0;
		QTest::newRow("middle right, turned") << int(Qt::AlignVCenter | Qt::AlignRight) << 90.0 << -1.0;
		QTest::newRow("centre, own width") << int(Qt::AlignVCenter | Qt::AlignHCenter) << 0.0 << 120.0;
	}

	void typedOnTheFolio()
	{
		QFETCH(int, alignment);
		QFETCH(qreal, rotation);
		QFETCH(qreal, width);

		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		DynamicElementTextItem *text = textOn(diagram, Qt::Alignment(alignment),
											  rotation, width);
		QVERIFY(text);
		const QPointF point = anchor(text);
		const QPointF pos = text->pos();

		edit(diagram, text);
		QVERIFY(text->hasFocus());

		type(diagram, Qt::Key_A, QString(), Qt::ControlModifier);
		for (const QChar c : QStringLiteral("via")) {
			type(diagram, c.toUpper().unicode(), QString(c));
			QVERIFY2(same(anchor(text), point), qPrintable(text->toPlainText()));
		}
		type(diagram, Qt::Key_Return, QStringLiteral("\r"));
		type(diagram, Qt::Key_B, QStringLiteral("b"));
		QVERIFY(same(anchor(text), point));

		text->clearFocus();
		QCOMPARE(text->text(), QStringLiteral("via\nb"));
		QVERIFY(same(anchor(text), point));

		project.undoStack()->undo();
		QCOMPARE(text->text(), QStringLiteral("Robota long"));
		QVERIFY(same(text->pos(), pos));
		project.undoStack()->redo();
		QCOMPARE(text->text(), QStringLiteral("via\nb"));
		QVERIFY(same(anchor(text), point));
	}

		/// Made wider with a handle while it is typed in, the text stays
		/// where the handle left it at the next key
	void aHandleDraggedWhileTyping()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		DynamicElementTextItem *text = textOn(
			diagram, Qt::AlignTop | Qt::AlignRight, 0, -1);
		QVERIFY(text);
		const QPointF point = anchor(text);
		text->setSelected(true);
		edit(diagram, text);
		QVERIFY(text->hasFocus());

		QetGraphicsHandlerItem *handle = leftHandle(diagram);
		QVERIFY(handle);
		const qreal width = text->boundingRect().width();
		const QPointF from = handle->scenePos();
		const QPointF to = from - QPointF(50, 0);
		mouse(diagram, handle, QEvent::GraphicsSceneMousePress, from);
		mouse(diagram, handle, QEvent::GraphicsSceneMouseMove, to);
		mouse(diagram, handle, QEvent::GraphicsSceneMouseRelease, to);
		QVERIFY(text->boundingRect().width() > width + 40);
		QVERIFY(same(anchor(text), point));
		QVERIFY(text->hasFocus());

		type(diagram, Qt::Key_X, QStringLiteral("x"));
		QVERIFY(same(anchor(text), point));
	}

		/// The same when the drag is undone in the toolbar, which leaves
		/// the cursor in the text
	void aDragUndoneWhileTyping()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		DynamicElementTextItem *text = textOn(
			diagram, Qt::AlignTop | Qt::AlignRight, 0, -1);
		QVERIFY(text);
		const QPointF point = anchor(text);
		text->setSelected(true);
		edit(diagram, text);
		QetGraphicsHandlerItem *handle = leftHandle(diagram);
		QVERIFY(handle);
		const QPointF from = handle->scenePos();
		const QPointF to = from - QPointF(50, 0);
		mouse(diagram, handle, QEvent::GraphicsSceneMousePress, from);
		mouse(diagram, handle, QEvent::GraphicsSceneMouseMove, to);
		mouse(diagram, handle, QEvent::GraphicsSceneMouseRelease, to);
		const qreal dragged = text->boundingRect().width();
		diagram->undoStack().undo();
		QVERIFY(text->boundingRect().width() < dragged - 40);
		QVERIFY(text->hasFocus());
		QVERIFY(same(anchor(text), point));

		type(diagram, Qt::Key_X, QStringLiteral("x"));
		QVERIFY(same(anchor(text), point));
		diagram->undoStack().redo();
		type(diagram, Qt::Key_Y, QStringLiteral("y"));
		QVERIFY(same(anchor(text), point));
	}
};

QET_APP_TEST_MAIN(tst_typedtextalignment)
#include "tst_typedtextalignment.moc"
