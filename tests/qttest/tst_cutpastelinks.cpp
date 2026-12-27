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
#include "cutpaste.h"
#include "diagram.h"
#include "diagramevent/diagrameventaddpaste.h"
#include "diagramview.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "factory/elementfactory.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetinformation.h"
#include "qetproject.h"
#include "undocommand/deleteqgraphicsitemcommand.h"
#include "undocommand/linkelementcommand.h"

#include <QClipboard>
#include <QDomDocument>
#include <QSettings>
#include <QTest>
#include <QUndoStack>

/**
	Cut then paste in the same project moves a coil, a contact or a folio
	report: the label and the links are kept (discussion #1174). Only with
	the preference on, only for the first paste of the cut, and only while
	the cut is not undone.
*/
class tst_cutpastelinks : public QObject
{
	Q_OBJECT

	DiagramView *m_view = nullptr;	///< of m_first
	Diagram *m_first = nullptr;
	Diagram *m_second = nullptr;
	int m_start = 0;	///< Adding the folios is on the undo stack too

	static Element *symbol(Diagram *diagram, const QString &type,
						   const QString &label, const QPointF &pos)
	{
		QETProject *project = diagram->project();
		auto *collection = project->embeddedElementCollection();
		if (!collection->exist(QStringLiteral("import/%1.elmt").arg(type))) {
			QDomDocument definition;
			definition.setContent(QStringLiteral(
				R"(<definition type="element" link_type="%1" uuid="%2" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Test</name></names>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" uuid="%3"/><terminal x="0" y="20" orientation="s" uuid="%4"/>
</description></definition>)")
				.arg(type, QUuid::createUuid().toString(),
					 QUuid::createUuid().toString(), QUuid::createUuid().toString()));
			if (!collection->addElementDefinition(QStringLiteral("import"), type,
												  definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
				ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(type), project),
				nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(pos);
		if (!label.isEmpty()) {
			DiagramContext dc = element->elementInformations();
			dc.addValue(QETInformation::ELMT_LABEL, label);
			element->setElementInformations(dc);
		}
		return element;
	}

	static void link(Element *a, Element *b, int group = -1)
	{
		auto *command = new LinkElementCommand(a);
		command->setLink(b);
		command->setGroupIndex(group);
		a->diagram()->undoStack().push(command);
	}

	static QString label(Element *e)
	{ return e->elementInformations().value(QETInformation::ELMT_LABEL).toString(); }

	void cut(const QList<Element *> &elements)
	{
		m_first->clearSelection();
		for (Element *e : elements) e->setSelected(true);
		m_view->cut();
	}

		/// Paste on @p diagram as Ctrl+V and a click do; the symbols pasted
	static QList<Element *> paste(Diagram *diagram)
	{
		const QList<Element *> before = diagram->elements();
		return drop(diagram, carry(diagram), before);
	}

		/// Ctrl+V: what is pasted follows the cursor, not dropped yet
	static DiagramEventAddPaste *carry(Diagram *diagram)
	{
		auto *event = new DiagramEventAddPaste(diagram, QPointF(300, 300),
											   DiagramEventAddPaste::UnderCursor);
		diagram->setEventInterface(event);
		return event;
	}

		/// The click that drops it; the symbols which were not @p before
	static QList<Element *> drop(Diagram *diagram, DiagramEventAddPaste *event,
								 const QList<Element *> &before)
	{
		QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
		event->keyPressEvent(&enter);
		QList<Element *> pasted;
		for (Element *e : diagram->elements())
			if (!before.contains(e)) pasted << e;
		return pasted;
	}

private slots:
	void initTestCase()
	{
		m_view = QetAppTest::view();
		QVERIFY(m_view);
		m_first = m_view->diagram();
		m_second = m_first->project()->addNewDiagram();
		QVERIFY(m_second);
		m_start = m_first->undoStack().index();
	}

	void init()
	{
		CutPaste::setKeepsLinks(true);
	}

	void cleanup()
	{
		QSettings().remove(QStringLiteral("diagramcommands/cut-paste-keeps-links"));
		QUndoStack &stack = m_first->undoStack();
		stack.setIndex(m_start);
			//Not deleted: the folio's item manager owns those a command had
		for (Diagram *diagram : {m_first, m_second})
			for (Element *e : diagram->elements())
				diagram->removeItem(e);
	}

	void aCoilKeepsItsContacts()
	{
		Element *coil = symbol(m_first, "master", "K1", {100, 100});
		Element *one = symbol(m_second, "slave", {}, {100, 100});
		Element *two = symbol(m_second, "slave", {}, {200, 100});
		QVERIFY(coil && one && two);
		link(one, coil, 0);
		link(two, coil, 1);

		cut({coil});
		QVERIFY(one->isFree() && two->isFree());
		const QList<Element *> pasted = paste(m_second);
		QCOMPARE(pasted.size(), 1);
		Element *moved = pasted.first();
		QVERIFY(moved->uuid() != coil->uuid());
		QCOMPARE(label(moved), QStringLiteral("K1"));
		QCOMPARE(moved->linkedElements(), (QList<Element *>{one, two}));
		QCOMPARE(moved->groupIndexForElement(one), 0);
		QCOMPARE(moved->groupIndexForElement(two), 1);

		QUndoStack &stack = m_first->undoStack();
		stack.undo();
		QVERIFY(one->isFree() && two->isFree());
		stack.redo();
		QCOMPARE(moved->linkedElements(), (QList<Element *>{one, two}));
		QCOMPARE(label(moved), QStringLiteral("K1"));
		stack.undo();
		stack.undo();
		QCOMPARE(coil->linkedElements().size(), 2);
		QVERIFY(one->linkedElements().contains(coil));
		QCOMPARE(label(coil), QStringLiteral("K1"));
	}

	void aContactKeepsItsCoil()
	{
		Element *coil = symbol(m_first, "master", "K1", {100, 100});
		Element *stays = symbol(m_first, "slave", {}, {200, 100});
		Element *contact = symbol(m_first, "slave", {}, {300, 100});
		link(stays, coil);
		link(contact, coil, 1);

		cut({contact});
		const QList<Element *> pasted = paste(m_second);
		QCOMPARE(pasted.size(), 1);
		QCOMPARE(pasted.first()->linkedElements(), QList<Element *>{coil});
		QCOMPARE(coil->linkedElements(), (QList<Element *>{stays, pasted.first()}));
		QCOMPARE(coil->groupIndexForElement(pasted.first()), 1);
	}

	void aReportKeepsItsOtherEnd_data()
	{
		QTest::addColumn<QString>("cut_type");
		QTest::addColumn<QString>("other_type");
		QTest::newRow("next") << "next_report" << "previous_report";
		QTest::newRow("previous") << "previous_report" << "next_report";
	}

	void aReportKeepsItsOtherEnd()
	{
		QFETCH(QString, cut_type);
		QFETCH(QString, other_type);
		Element *going = symbol(m_first, cut_type, {}, {100, 100});
		Element *coming = symbol(m_second, other_type, {}, {100, 100});
		link(going, coming);

		cut({going});
		QVERIFY(coming->isFree());
		const QList<Element *> pasted = paste(m_second);
		QCOMPARE(pasted.size(), 1);
		QCOMPARE(coming->linkedElements(), pasted);
	}

		/// A coil and one contact cut together, another contact left behind
	void whatIsCutTogetherStaysTogether()
	{
		Element *coil = symbol(m_first, "master", "K1", {100, 100});
		Element *along = symbol(m_first, "slave", {}, {200, 100});
		Element *left = symbol(m_second, "slave", {}, {100, 100});
		link(along, coil);
		link(left, coil);

		cut({coil, along});
		const QList<Element *> pasted = paste(m_second);
		QCOMPARE(pasted.size(), 2);
		const int at = pasted.first()->linkType() == Element::Master ? 0 : 1;
		Element *moved = pasted.at(at);
		QCOMPARE(moved->linkedElements().size(), 2);
		QVERIFY(moved->linkedElements().contains(left));
		QVERIFY(moved->linkedElements().contains(pasted.at(1 - at)));
	}

	void aWireKeepsItsNumber()
	{
		Element *one = symbol(m_first, "master", "K1", {100, 100});
		Element *two = symbol(m_first, "master", "K2", {200, 100});
		auto *wire = new Conductor(one->terminals().first(), two->terminals().first());
		m_first->addItem(wire);
		ConductorProperties properties = wire->properties();
		properties.text = QStringLiteral("17");
		wire->setProperties(properties);

		cut({one, two});
		const QList<Element *> pasted = paste(m_second);
		QCOMPARE(pasted.size(), 2);
		QCOMPARE(pasted.first()->conductors().size(), 1);
		QCOMPARE(pasted.first()->conductors().first()->properties().text,
				 QStringLiteral("17"));
	}

	void theSecondPasteIsACopy()
	{
		Element *coil = symbol(m_first, "master", "K1", {100, 100});
		Element *contact = symbol(m_second, "slave", {}, {100, 100});
		link(contact, coil);

		cut({coil});
		const QList<Element *> moved = paste(m_second);
		const QList<Element *> copy = paste(m_second);
		QCOMPARE(copy.size(), 1);
		QVERIFY(copy.first()->isFree());
		QCOMPARE(label(copy.first()), QString());
		QCOMPARE(contact->linkedElements(), moved);

			//Both pastes undone, the cut can be pasted as a move again
		m_first->undoStack().undo();
		m_first->undoStack().undo();
		const QList<Element *> again = paste(m_second);
		QCOMPARE(contact->linkedElements(), again);
	}

	void anUndoneCutIsPastedAsACopy()
	{
		Element *coil = symbol(m_first, "master", "K1", {100, 100});
		Element *contact = symbol(m_second, "slave", {}, {100, 100});
		link(contact, coil);

		cut({coil});
		m_first->undoStack().undo();
		const QList<Element *> copy = paste(m_second);
		QCOMPARE(copy.size(), 1);
		QVERIFY(copy.first()->isFree());
		QCOMPARE(label(copy.first()), QString());
		QCOMPARE(contact->linkedElements(), QList<Element *>{coil});
	}

		/// The same, undone while the paste follows the cursor
	void aCutUndoneBeforeTheDropIsPastedAsACopy()
	{
		Element *coil = symbol(m_first, "master", "K1", {100, 100});
		Element *contact = symbol(m_second, "slave", {}, {100, 100});
		link(contact, coil);

		cut({coil});
		const QList<Element *> before = m_second->elements();
		auto *event = carry(m_second);
		m_first->undoStack().undo();
		const QList<Element *> copy = drop(m_second, event, before);
		QCOMPARE(copy.size(), 1);
		QVERIFY(copy.first()->isFree());
		QCOMPARE(label(copy.first()), QString());
		QCOMPARE(label(coil), QStringLiteral("K1"));
		QCOMPARE(contact->linkedElements(), QList<Element *>{coil});
	}

		/// Cut with the preference on, pasted with it off
	void thePreferenceTurnedOffSinceIsFollowed()
	{
		Element *coil = symbol(m_first, "master", "K1", {100, 100});
		Element *contact = symbol(m_second, "slave", {}, {100, 100});
		link(contact, coil);

		cut({coil});
		CutPaste::setKeepsLinks(false);
		const QList<Element *> copy = paste(m_second);
		QCOMPARE(copy.size(), 1);
		QVERIFY(copy.first()->isFree());
		QCOMPARE(label(copy.first()), QString());
		QVERIFY(contact->isFree());
	}

		/// The contact was given to another coil between the cut and the paste
	void aPartnerLinkedSinceIsLeftAlone()
	{
		Element *coil = symbol(m_first, "master", "K1", {100, 100});
		Element *other = symbol(m_first, "master", "K2", {200, 100});
		Element *contact = symbol(m_second, "slave", {}, {100, 100});
		link(contact, coil);

		cut({coil});
		link(contact, other);
		const QList<Element *> pasted = paste(m_second);
		QCOMPARE(pasted.size(), 1);
		QVERIFY(pasted.first()->isFree());
		QCOMPARE(label(pasted.first()), QStringLiteral("K1"));
		QCOMPARE(contact->linkedElements(), QList<Element *>{other});
	}

		/// A contact whose coil was deleted since: what it had from the
		/// coil goes, as on any paste of a contact
	void aContactWithoutItsCoilStartsClean()
	{
		Element *coil = symbol(m_first, "master", "K1", {100, 100});
		Element *contact = symbol(m_first, "slave", {}, {200, 100});
		link(contact, coil);
		DiagramContext dc = contact->elementInformations();
		dc.addValue(QETInformation::ELMT_PLC_ADDRESS, QStringLiteral("I0.1"));
		contact->setElementInformations(dc);

		cut({contact});
		DiagramContent coil_content;
		coil_content.m_elements << coil;
		m_first->undoStack().push(new DeleteQGraphicsItemCommand(m_first, coil_content));
		const QList<Element *> pasted = paste(m_second);
		QCOMPARE(pasted.size(), 1);
		QVERIFY(pasted.first()->isFree());
		QCOMPARE(pasted.first()->elementInformations()
						 .value(QETInformation::ELMT_PLC_ADDRESS).toString(), QString());
	}

	void copyAndPasteStillCopies()
	{
		Element *coil = symbol(m_first, "master", "K1", {100, 100});
		Element *contact = symbol(m_second, "slave", {}, {100, 100});
		link(contact, coil);
		m_first->clearSelection();
		coil->setSelected(true);
		m_view->copy();
		const QList<Element *> copy = paste(m_second);
		QVERIFY(copy.first()->isFree());
		QCOMPARE(label(copy.first()), QString());
	}

	void nothingChangesWithThePreferenceOff()
	{
		CutPaste::setKeepsLinks(false);
		Element *coil = symbol(m_first, "master", "K1", {100, 100});
		Element *contact = symbol(m_second, "slave", {}, {100, 100});
		link(contact, coil);

		cut({coil});
		QDomDocument clipboard;
		QVERIFY(bool(clipboard.setContent(QApplication::clipboard()->text())));
		QVERIFY(!clipboard.documentElement().hasAttribute(QStringLiteral("cut")));
		const QList<Element *> pasted = paste(m_second);
		QVERIFY(pasted.first()->isFree());
		QCOMPARE(label(pasted.first()), QString());
		QVERIFY(contact->isFree());
	}
};

QET_APP_TEST_MAIN(tst_cutpastelinks)
#include "tst_cutpastelinks.moc"
