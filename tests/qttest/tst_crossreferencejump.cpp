// SPDX-License-Identifier: GPL-2.0-or-later
#include "diagram.h"
#include "qetapptest.h"
#include "qetgraphicsitem/crossrefitem.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetproject.h"

#include <QGraphicsSceneMouseEvent>
#include <QGraphicsTextItem>
#include <QSignalSpy>
#include <QtTest>

/**
	The cross-references are links: a double click on one goes to the
	symbol it names, on whichever folio that is. Every one of an example
	project is clicked: a contact's reference, the contacts listed at a
	coil, and the folio reports.
*/
class tst_crossreferencejump : public QObject
{
	Q_OBJECT

	QETProject *m_project = nullptr;

	QList<Element *> symbols(int kinds) const
	{
		QList<Element *> found;
		for (Diagram *folio : m_project->folios())
			for (Element *element : folio->elements())
				if ((element->linkType() & kinds) && !element->linkedElements().isEmpty())
					found << element;
		return found;
	}

		/// @return the symbol a double click at @p pos of @p item goes to:
		/// selected and on the folio asked for, else nullptr
	static Element *reached(QGraphicsItem *item, const QPointF &pos, Element *expected)
	{
		auto *folio = qobject_cast<Diagram *>(item->scene());
		Diagram *target = expected->diagram();
		if (!folio || !target) return nullptr;
		folio->clearSelection();
		target->clearSelection();
		QSignalSpy shown(target, &Diagram::showDiagram);
		QGraphicsSceneMouseEvent event(QEvent::GraphicsSceneMouseDoubleClick);
		event.setButton(Qt::LeftButton);
		event.setButtons(Qt::LeftButton);
		event.setPos(pos);
		event.setScenePos(item->mapToScene(pos));
		folio->sendEvent(item, &event);
		return shown.size() == 1 && expected->isSelected() ? expected : nullptr;
	}

private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
		m_project = new QETProject(QStringLiteral(QET_EXAMPLES_DIR "/industrial.qet"), this);
		QCOMPARE(m_project->state(), QETProject::Ok);
		m_project->loadFolios();
	}

	void aContactGoesToItsCoil()
	{
		int clicked = 0, away = 0;
		for (Element *contact : symbols(Element::Slave)) {
			Element *coil = contact->linkedElements().first();
				//The reference is written under the label
			QList<QGraphicsTextItem *> references;
			for (DynamicElementTextItem *text : contact->dynamicTextItems())
				for (QGraphicsItem *child : text->childItems())
					if (auto *reference = dynamic_cast<QGraphicsTextItem *>(child))
						if (!reference->toPlainText().isEmpty()) references << reference;
			for (QGraphicsTextItem *reference : std::as_const(references)) {
				QCOMPARE(reached(reference, reference->boundingRect().center(), coil), coil);
				++clicked;
				away += coil->diagram() != contact->diagram();
			}
		}
		QVERIFY(clicked > 0);
		QVERIFY2(away > 0, "no contact is on another folio than its coil");
	}

	void aCoilGoesToEachContact()
	{
		int clicked = 0, away = 0;
		for (Element *coil : symbols(Element::Master)) {
				//First the lists: a jump selects, and that makes and
				//deletes handles among the items
			QList<CrossRefItem *> lists;
			for (QGraphicsItem *item : coil->diagram()->items())
				if (auto *list = dynamic_cast<CrossRefItem *>(item)) lists << list;
			for (CrossRefItem *list : std::as_const(lists)) {
				const auto cells = list->hoveredContactsMap();
				for (auto it = cells.cbegin() ; it != cells.cend() ; ++it) {
					if (!coil->linkedElements().contains(it.key())) continue;
					QCOMPARE(reached(list, it.value().center(), it.key()), it.key());
					++clicked;
					away += it.key()->diagram() != coil->diagram();
				}
			}
		}
		QVERIFY(clicked > 0);
		QVERIFY2(away > 0, "no contact is on another folio than its coil");
	}

	void aFolioReportGoesToItsOtherEnd()
	{
		int clicked = 0, away = 0;
		for (Element *report : symbols(Element::AllReport)) {
			Element *other = report->linkedElements().first();
			QCOMPARE(reached(report, report->boundingRect().center(), other), other);
			++clicked;
			away += other->diagram() != report->diagram();
		}
		QVERIFY(clicked > 0);
		QVERIFY2(away > 0, "no report goes to another folio");
	}
};

QET_APP_TEST_MAIN(tst_crossreferencejump)
#include "tst_crossreferencejump.moc"
