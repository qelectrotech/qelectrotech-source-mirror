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
	middle button pans: some drivers turn that drag into wheel events. A
	zoom step (Settings > Mouse and input) drives the symbol editor too.
*/
#include "qetapptest.h"

#include <editor/elementscene.h>
#include <editor/elementview.h>

#include <QWheelEvent>

class tst_wheelzoom : public QObject
{
	Q_OBJECT

	private:
		static void wheel(QGraphicsView *view, int delta,
						  Qt::KeyboardModifiers modifiers = Qt::NoModifier)
		{
			QWheelEvent event(QPointF(50, 50), view->viewport()->mapToGlobal(QPointF(50, 50)),
							  QPoint(), QPoint(0, delta), Qt::NoButton, modifiers,
							  Qt::NoScrollPhase, false);
			QApplication::sendEvent(view->viewport(), &event);
		}

		static qreal percent(const QGraphicsView *view)
		{
			return view->transform().m11() * 100;
		}

		static void setPercent(QGraphicsView *view, qreal p)
		{
			view->scale(p / percent(view), p / percent(view));
		}

	private slots:
		void initTestCase()
		{
			QSettings().setValue(QStringLiteral("diagramview/gestures"), false);
			DiagramView::setZoomStep(0);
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

			//A zoom step drives the symbol editor too: one notch is one
			//step of that many percent, the small turns of a smooth
			//wheel add up to one, and Alt is four steps at a time
		void elementZoomSteps()
		{
			ElementScene scene(nullptr, nullptr);
			ElementView view(&scene);
			setPercent(&view, 100);
			DiagramView::setZoomStep(5);
			wheel(&view, 120);
			QVERIFY2(qAbs(percent(&view) - 105) < 1e-6, qPrintable(QString::number(percent(&view))));
			wheel(&view, 60);
			QVERIFY2(qAbs(percent(&view) - 105) < 1e-6, qPrintable(QString::number(percent(&view))));
			wheel(&view, 60);
			QVERIFY2(qAbs(percent(&view) - 110) < 1e-6, qPrintable(QString::number(percent(&view))));
			wheel(&view, -240);
			QVERIFY2(qAbs(percent(&view) - 100) < 1e-6, qPrintable(QString::number(percent(&view))));
			wheel(&view, 120, Qt::AltModifier);
			QVERIFY2(qAbs(percent(&view) - 120) < 1e-6, qPrintable(QString::number(percent(&view))));
			DiagramView::setZoomStep(0);
		}

			//The zoom buttons follow the same setting, and the factor of
			//1.15 with it off, as on the folio
		void elementZoomButtons()
		{
			ElementScene scene(nullptr, nullptr);
			ElementView view(&scene);
			setPercent(&view, 100);
			DiagramView::setZoomStep(5);
			view.zoomIn();
			QVERIFY2(qAbs(percent(&view) - 105) < 1e-6, qPrintable(QString::number(percent(&view))));
			view.zoomOut();
			QVERIFY2(qAbs(percent(&view) - 100) < 1e-6, qPrintable(QString::number(percent(&view))));
			DiagramView::setZoomStep(0);
			view.zoomIn();
			QVERIFY2(qAbs(percent(&view) - 115) < 1e-6, qPrintable(QString::number(percent(&view))));
			setPercent(&view, 100);
			view.zoomOut();
			QVERIFY2(qAbs(percent(&view) - 85) < 1e-6, qPrintable(QString::number(percent(&view))));
		}
};

QET_APP_TEST_MAIN(tst_wheelzoom)
#include "tst_wheelzoom.moc"
