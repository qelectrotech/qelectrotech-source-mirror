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
/*
	The mouse wheel zooms the symbol editor in proportion to the wheel
	delta, as on the folio: one notch (120) is a factor of 1 + 120/1000,
	and the small turns of a smooth wheel add up to nearly that instead of
	each being a whole step of a third. Neither editor zooms while the
	middle button pans: some drivers turn that drag into wheel events.
*/
#include "qetapptest.h"

#include <editor/elementscene.h>
#include <editor/elementview.h>

#include <QWheelEvent>

class tst_wheelzoom : public QObject
{
	Q_OBJECT

	private:
		static void wheel(QGraphicsView *view, int delta)
		{
			QWheelEvent event(QPointF(50, 50), view->viewport()->mapToGlobal(QPointF(50, 50)),
							  QPoint(), QPoint(0, delta), Qt::NoButton, Qt::NoModifier,
							  Qt::NoScrollPhase, false);
			QApplication::sendEvent(view->viewport(), &event);
		}

	private slots:
		void initTestCase()
		{
			QSettings().setValue(QStringLiteral("diagramview/gestures"), false);
		}

			//One notch is the folio's factor of 1 + 120/1000
		void elementZoomIsProportional()
		{
			ElementScene scene(nullptr, nullptr);
			ElementView view(&scene);
			const qreal start = view.transform().m11();
			wheel(&view, 120);
			QVERIFY2(qAbs(view.transform().m11() / start - 1.12) < 1e-6,
					 qPrintable(QString::number(view.transform().m11() / start)));
		}

			//A smooth wheel's small turns add up to nearly a notch,
			//not to a whole step each
		void smallTurnsAddUp()
		{
			ElementScene scene(nullptr, nullptr);
			ElementView view(&scene);
			const qreal start = view.transform().m11();
			for (int i = 0; i < 4; ++i) {
				wheel(&view, 30);
			}
			QVERIFY2(qAbs(view.transform().m11() / start - 1.12) < 0.01,
					 qPrintable(QString::number(view.transform().m11() / start)));
		}

			//The wheel does not zoom while the middle button pans:
			//some drivers turn that drag into wheel events. After the
			//pan, the wheel zooms again.
		void noZoomWhileMiddlePanning()
		{
			ElementScene scene(nullptr, nullptr);
			ElementView element_view(&scene);
			DiagramView *diagram_view = QetAppTest::view();
			QVERIFY(diagram_view);
			QList<QGraphicsView *> views{&element_view, diagram_view};
			for (QGraphicsView *view : views) {
				const qreal start = view->transform().m11();
				QTest::mousePress(view->viewport(), Qt::MiddleButton, Qt::NoModifier, QPoint(50, 50));
				wheel(view, 120);
				QVERIFY2(qAbs(view->transform().m11() - start) < 1e-9,
						 qPrintable(QString::number(view->transform().m11())));
				QTest::mouseRelease(view->viewport(), Qt::MiddleButton, Qt::NoModifier, QPoint(50, 50));
				wheel(view, 120);
				QVERIFY2(view->transform().m11() > start,
						 qPrintable(QString::number(view->transform().m11())));
			}
		}
};

QET_APP_TEST_MAIN(tst_wheelzoom)
#include "tst_wheelzoom.moc"
