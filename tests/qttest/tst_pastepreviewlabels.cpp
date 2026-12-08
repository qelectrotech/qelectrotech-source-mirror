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
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "diagramevent/diagrameventaddpaste.h"
#include "diagramview.h"
#include "factory/elementfactory.h"
#include "qetapptest.h"
#include "qetgraphicsitem/element.h"
#include "qetinformation.h"
#include "qetproject.h"
#include "ElementsCollection/xmlelementcollection.h"

#include <QKeyEvent>
#include <QSettings>
#include <QTest>
#include <QUndoStack>

/**
	Issue #2122: a copy carried under the cursor showed the label of the
	symbol it was copied from, and lost it on the click that dropped it.
	The erase-label-on-copy preference now takes it away while the copy
	is carried about, so what is seen is what lands.
*/
class tst_pastepreviewlabels : public QObject
{
	Q_OBJECT

  private slots:
	void cleanup();
	void testErasedWhileCarried();
	void testKeptWhenPreferenceKeeps();
	void testCancelKeepsSource();
	void testErasedWhenCut();

  private:
	static Element *symbol(Diagram *diagram);
	static Element *startPaste(Diagram *diagram, Element *source,
							   DiagramEventAddPaste **paste);
	static QString info(Element *e, const QString &key)
	{ return e->elementInformations().value(key).toString(); }
	static QString stored(Element *e, const QString &key)
	{
		return e->diagram()->project()->dataBase()
				->elementInformation(e->uuid()).value(key).toString();
	}
};

void tst_pastepreviewlabels::cleanup()
{
	QSettings().remove(QStringLiteral("diagramcommands/erase-label-on-copy"));
}

/// A symbol with a label, a formula, a comment, a location and a function
Element *tst_pastepreviewlabels::symbol(Diagram *diagram)
{
	auto *collection = diagram->project()->embeddedElementCollection();
	const QString name = QStringLiteral("test_2122");
	if (!collection->exist(QStringLiteral("import/%1.elmt").arg(name))) {
		QDomDocument definition;
		definition.setContent(
			QString(R"(<definition type="element" link_type="simple" uuid="%1" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Test</name></names>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" uuid="%2"/><terminal x="0" y="20" orientation="s" uuid="%3"/>
</description></definition>)")
				.arg(QUuid::createUuid().toString(), QUuid::createUuid().toString(),
					 QUuid::createUuid().toString()));
		if (!collection->addElementDefinition(QStringLiteral("import"), name,
											  definition.documentElement()))
			return nullptr;
	}
	int state = 0;
	Element *element = ElementFactory::Instance()->createElement(
		ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(name),
						 diagram->project()),
		nullptr, &state);
	if (state || !element) return nullptr;
	diagram->addItem(element);
	element->setPos(100, 100);
	DiagramContext dc = element->elementInformations();
	dc.addValue(QETInformation::ELMT_LABEL, QStringLiteral("Q(A-MTS)"));
	dc.addValue(QETInformation::ELMT_FORMULA, QStringLiteral("Q(A-MTS)"));
	dc.addValue(QETInformation::ELMT_COMMENT, QStringLiteral("Cancel relay"));
	dc.addValue(QETInformation::ELMT_LOCATION, QStringLiteral("Cabinet 1"));
	dc.addValue(QETInformation::ELMT_FUNCTION, QStringLiteral("Hold"));
	element->setElementInformations(dc);
	return element;
}

/// Copies @p source and starts carrying the copy under the cursor
Element *tst_pastepreviewlabels::startPaste(Diagram *diagram, Element *source,
											DiagramEventAddPaste **paste)
{
	diagram->clearSelection();
	source->setSelected(true);
	QetAppTest::view()->copy();
	*paste = new DiagramEventAddPaste(diagram, QPointF(300, 300),
									  DiagramEventAddPaste::UnderCursor);
	diagram->setEventInterface(*paste);
	for (QGraphicsItem *item : diagram->selectedItems()) {
		if (auto *e = qgraphicsitem_cast<Element *>(item); e && e != source)
			return e;
	}
	return nullptr;
}

void tst_pastepreviewlabels::testErasedWhileCarried()
{
	Diagram *diagram = QetAppTest::diagram();
	QVERIFY(diagram);
	QSettings().setValue(QStringLiteral("diagramcommands/erase-label-on-copy"), true);

	Element *source = symbol(diagram);
	QVERIFY(source);
	DiagramEventAddPaste *paste = nullptr;
	Element *copy = startPaste(diagram, source, &paste);
	QVERIFY(copy);

		//Carried: gone already
	QCOMPARE(info(copy, QETInformation::ELMT_LABEL), QString());
	QCOMPARE(info(copy, QETInformation::ELMT_COMMENT), QString());
	QCOMPARE(info(copy, QETInformation::ELMT_LOCATION), QString());
	QCOMPARE(info(copy, QETInformation::ELMT_FORMULA), QString());
	QCOMPARE(info(copy, QETInformation::ELMT_FUNCTION), QStringLiteral("Hold"));
	QCOMPARE(copy->uuid(), source->uuid());
	QCOMPARE(info(source, QETInformation::ELMT_LABEL), QStringLiteral("Q(A-MTS)"));
		//The project's store keeps the label of the symbol copied, whose
		//uuid the copy still has
	QCOMPARE(stored(source, QETInformation::ELMT_LABEL), QStringLiteral("Q(A-MTS)"));
	QCOMPARE(stored(source, QETInformation::ELMT_COMMENT), QStringLiteral("Cancel relay"));

	QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
	paste->keyPressEvent(&enter);
	QCoreApplication::processEvents();
	QVERIFY(!diagram->eventInterfaceIsRunning());

		//Dropped: as before
	QCOMPARE(info(copy, QETInformation::ELMT_LABEL), QString());
	QCOMPARE(info(copy, QETInformation::ELMT_COMMENT), QString());
	QCOMPARE(info(copy, QETInformation::ELMT_LOCATION), QString());
	QCOMPARE(info(copy, QETInformation::ELMT_FORMULA), QString());
	QCOMPARE(info(copy, QETInformation::ELMT_FUNCTION), QStringLiteral("Hold"));

		//The symbol copied keeps everything
	QVERIFY(copy->uuid() != source->uuid());
	QCOMPARE(info(source, QETInformation::ELMT_LABEL), QStringLiteral("Q(A-MTS)"));
	QCOMPARE(info(source, QETInformation::ELMT_COMMENT), QStringLiteral("Cancel relay"));
	QCOMPARE(stored(source, QETInformation::ELMT_LABEL), QStringLiteral("Q(A-MTS)"));
	QCOMPARE(stored(copy, QETInformation::ELMT_LABEL), QString());
}

void tst_pastepreviewlabels::testCancelKeepsSource()
{
	Diagram *diagram = QetAppTest::diagram();
	QVERIFY(diagram);
	QSettings().setValue(QStringLiteral("diagramcommands/erase-label-on-copy"), true);

	Element *source = symbol(diagram);
	QVERIFY(source);
	DiagramEventAddPaste *paste = nullptr;
	QVERIFY(startPaste(diagram, source, &paste));

	QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
	paste->keyPressEvent(&escape);
	QCoreApplication::processEvents();
	QVERIFY(!diagram->eventInterfaceIsRunning());

	QCOMPARE(info(source, QETInformation::ELMT_LABEL), QStringLiteral("Q(A-MTS)"));
	QCOMPARE(stored(source, QETInformation::ELMT_LABEL), QStringLiteral("Q(A-MTS)"));
	QCOMPARE(stored(source, QETInformation::ELMT_COMMENT), QStringLiteral("Cancel relay"));
}

void tst_pastepreviewlabels::testErasedWhenCut()
{
	Diagram *diagram = QetAppTest::diagram();
	QVERIFY(diagram);
	QSettings().setValue(QStringLiteral("diagramcommands/erase-label-on-copy"), true);

	Element *source = symbol(diagram);
	QVERIFY(source);
	const QUuid uuid = source->uuid();
	diagram->clearSelection();
	source->setSelected(true);
	QetAppTest::view()->cut();
	QCoreApplication::processEvents();
	QVERIFY(!source->scene());

		//The copy is now the only symbol placed with that uuid: the
		//project's store still holds what it was copied with
	auto *paste = new DiagramEventAddPaste(diagram, QPointF(300, 300),
										   DiagramEventAddPaste::UnderCursor);
	diagram->setEventInterface(paste);
	Element *copy = nullptr;
	for (QGraphicsItem *item : diagram->selectedItems()) {
		if (auto *e = qgraphicsitem_cast<Element *>(item)) copy = e;
	}
	QVERIFY(copy);
	QCOMPARE(copy->uuid(), uuid);
	QCOMPARE(info(copy, QETInformation::ELMT_LABEL), QString());
	QCOMPARE(info(copy, QETInformation::ELMT_COMMENT), QString());
	QCOMPARE(info(copy, QETInformation::ELMT_FUNCTION), QStringLiteral("Hold"));

	QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
	paste->keyPressEvent(&enter);
	QCoreApplication::processEvents();
	QVERIFY(!diagram->eventInterfaceIsRunning());
	QCOMPARE(info(copy, QETInformation::ELMT_LABEL), QString());
	QCOMPARE(info(copy, QETInformation::ELMT_COMMENT), QString());

		//Undoing the paste and the cut gives the symbol cut its label back
	diagram->undoStack().undo();
	diagram->undoStack().undo();
	QCoreApplication::processEvents();
	QVERIFY(source->scene());
	QCOMPARE(info(source, QETInformation::ELMT_LABEL), QStringLiteral("Q(A-MTS)"));
	QCOMPARE(info(source, QETInformation::ELMT_COMMENT), QStringLiteral("Cancel relay"));
	QCOMPARE(stored(source, QETInformation::ELMT_LABEL), QStringLiteral("Q(A-MTS)"));
}

void tst_pastepreviewlabels::testKeptWhenPreferenceKeeps()
{
	Diagram *diagram = QetAppTest::diagram();
	QVERIFY(diagram);
	QSettings().setValue(QStringLiteral("diagramcommands/erase-label-on-copy"), false);

	Element *source = symbol(diagram);
	QVERIFY(source);
	DiagramEventAddPaste *paste = nullptr;
	Element *copy = startPaste(diagram, source, &paste);
	QVERIFY(copy);

	QCOMPARE(info(copy, QETInformation::ELMT_LABEL), QStringLiteral("Q(A-MTS)"));
	QCOMPARE(info(copy, QETInformation::ELMT_COMMENT), QStringLiteral("Cancel relay"));

	QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
	paste->keyPressEvent(&enter);
	QCoreApplication::processEvents();

	QCOMPARE(info(copy, QETInformation::ELMT_LABEL), QStringLiteral("Q(A-MTS)"));
	QCOMPARE(info(copy, QETInformation::ELMT_COMMENT), QStringLiteral("Cancel relay"));
	QCOMPARE(info(copy, QETInformation::ELMT_LOCATION), QStringLiteral("Cabinet 1"));
}

QET_APP_TEST_MAIN(tst_pastepreviewlabels)
#include "tst_pastepreviewlabels.moc"
