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
#include "diagram.h"
#include "diagramevent/diagrameventaddelement.h"
#include "factory/elementfactory.h"
#include "projectcheck.h"
#include "projectcheck/checksettings.h"
#include "projectcheck/designationside.h"
#include "qetapp.h"
#include "qetapptest.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/elementtextitemgroup.h"
#include "qetproject.h"
#include "qetresult.h"
#include "shownkinds.h"
#include "ui/configpage/projectconfigpages.h"

#include <QCheckBox>
#include <QDomDocument>
#include <QGraphicsSceneMouseEvent>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QUuid>
#include <QUndoCommand>
#include <QtTest>

/**
	IEC 61082-1, 7.1.6.1: the designation of a symbol stands to its left on
	a vertical line and above it on a horizontal one, never on its right.
	A check (Designation side, off until switched on) lists the symbols
	whose designation is on the wrong side; a project setting (off by
	default) puts the designation of a symbol placed on the right side.
*/
class tst_designationside : public QObject
{
	Q_OBJECT

	using Kind = ProjectCheck::Kind;

		/// A vertical symbol (terminals north and south) with its label
		/// field at @p label_x, or one with terminals on three sides
	static bool define(QETProject &project, const QString &name, qreal label_x,
					   bool mixed = false, const QString &link_type = QStringLiteral("simple"))
	{
		auto *collection = project.embeddedElementCollection();
		if (collection->exist(QStringLiteral("import/%1.elmt").arg(name))) return true;
		QDomDocument definition;
		definition.setContent(QString(R"(<definition type="element" link_type="%5" uuid="%1" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Test symbol</name></names>
<elementInformations><elementInformation name="label" show="1">K1</elementInformation></elementInformations>
<description><dynamic_text x="%4" y="-6" z="1" text_from="ElementInfo" uuid="%2"><text></text><info_name>label</info_name></dynamic_text>
<rect x="-5" y="-10" width="10" height="20"/>
<terminal x="0" y="-20" orientation="n" uuid="%3"/><terminal x="0" y="20" orientation="s" uuid="%6"/>%7
</description></definition>)")
			.arg(QUuid::createUuid().toString(), QUuid::createUuid().toString(),
				 QUuid::createUuid().toString(), QString::number(label_x), link_type,
				 QUuid::createUuid().toString(),
				 mixed ? QStringLiteral(R"(<terminal x="10" y="0" orientation="e" uuid="%1"/>)")
							.arg(QUuid::createUuid().toString())
					   : QString()));
		return collection->addElementDefinition(QStringLiteral("import"), name,
												definition.documentElement());
	}

	static Element *place(Diagram *diagram, const QString &name, const QPointF &at, qreal rotation = 0)
	{
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(name), diagram->project()),
			nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		element->setPos(at);
		element->setRotation(rotation);
		return element;
	}

	static bool wrong(const Element *element)
	{
		return DesignationSide::misplaced(element) != DesignationSide::Line::None;
	}

		/// moveToSide() into an undo step of its own, kept in @p undo
	static bool move(Element *element, QUndoCommand &undo)
	{
		return DesignationSide::moveToSide(element, &undo);
	}

	static DynamicElementTextItem *labelOf(Element *element)
	{
		const auto texts = DesignationSide::designationTexts(element);
		return texts.size() == 1 ? texts.first() : nullptr;
	}

	static QRectF textRect(DynamicElementTextItem *text)
	{
		return text->mapRectToScene(text->writtenRect());
	}

	static QRectF symbolRect(Element *element)
	{
		return element->mapRectToScene(element->drawingRect());
	}

		/// Drop @p name on @p diagram at @p at, as from the collection
	static Element *drop(Diagram *diagram, const QString &name, const QPointF &at)
	{
		ElementsLocation location(QStringLiteral("embed://import/%1.elmt").arg(name),
								  diagram->project());
		diagram->setEventInterface(new DiagramEventAddElement(location, diagram, at));
		auto *placing = qobject_cast<DiagramEventAddElement *>(diagram->eventInterface());
		if (!placing || !placing->isRunning()) return nullptr;
		const QList<Element *> before = diagram->elements();
		QGraphicsSceneMouseEvent release(QEvent::GraphicsSceneMouseRelease);
		release.setButton(Qt::LeftButton);
		release.setScenePos(at);
		placing->mouseReleaseEvent(&release);
		Element *dropped = nullptr;
		for (Element *element : diagram->elements())
			if (!before.contains(element)) dropped = element;
		diagram->clearEventInterface();
		return dropped;
	}

private slots:

	void initTestCase()
	{
		QETApp::instance();
	}

	void theLineComesFromTheTerminals()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		QVERIFY(define(project, QStringLiteral("right"), 8));
		QVERIFY(define(project, QStringLiteral("mixed"), 8, true));
		Element *upright = place(diagram, QStringLiteral("right"), {200, 200});
		Element *turned = place(diagram, QStringLiteral("right"), {400, 200}, 90);
		Element *mixed = place(diagram, QStringLiteral("mixed"), {600, 200});
		QVERIFY(upright && turned && mixed);
		QCOMPARE(DesignationSide::lineOf(upright), DesignationSide::Line::Vertical);
		QCOMPARE(DesignationSide::lineOf(turned), DesignationSide::Line::Horizontal);
		QCOMPARE(DesignationSide::lineOf(mixed), DesignationSide::Line::None);
		QVERIFY(!wrong(mixed));
		QUndoCommand undo;
		QVERIFY(!move(mixed, undo));
	}

	void rightOfAVerticalSymbolIsMisplaced()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		QVERIFY(define(project, QStringLiteral("right"), 8));
		QVERIFY(define(project, QStringLiteral("left"), -30));
		Element *right = place(diagram, QStringLiteral("right"), {200, 200});
		Element *left = place(diagram, QStringLiteral("left"), {400, 200});
		QVERIFY(right && left);
		QVERIFY(labelOf(right) && labelOf(left));
		QVERIFY(wrong(right));
		QVERIFY(!wrong(left));
	}

	void movedToTheLeftOfAVerticalSymbol()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		QVERIFY(define(project, QStringLiteral("right"), 8));
		Element *element = place(diagram, QStringLiteral("right"), {200, 200});
		QVERIFY(element);
		DynamicElementTextItem *label = labelOf(element);
		QVERIFY(label);
		const QPointF from = label->pos();
		QUndoCommand undo;
		QVERIFY(move(element, undo));
		QVERIFY(undo.childCount() > 0);
		const QRectF symbol = symbolRect(element);
		const QRectF text = textRect(label);
		QVERIFY2(text.right() < symbol.left(), qPrintable(QStringLiteral("%1 %2").arg(text.right()).arg(symbol.left())));
		QVERIFY(qAbs(text.center().y() - symbol.center().y()) < 5);
		QVERIFY(!wrong(element));
		QVERIFY(label->alignment() & Qt::AlignRight);

			// Undone: back where the symbol file put it, and redone
		const QPointF to = label->pos();
		undo.undo();
		QCOMPARE(label->pos(), from);
		QVERIFY(wrong(element));
		undo.redo();
		QCOMPARE(label->pos(), to);

			// A longer label grows to the left, away from the symbol
		const qreal edge = text.right();
		DiagramContext info = element->elementInformations();
		info.addValue(QStringLiteral("label"), QStringLiteral("K1234567"));
		element->setElementInformations(info);
		QVERIFY(label->toPlainText().contains(QLatin1String("K1234567")));
		QVERIFY(qAbs(textRect(label).right() - edge) < 2);
		QVERIFY(!wrong(element));

			// Already on the left: nothing more moves
		const QPointF at = label->pos();
		QUndoCommand again;
		QVERIFY(!move(element, again));
		QCOMPARE(label->pos(), at);
	}

	void movedAboveAHorizontalSymbol()
	{
		for (bool upright : {true, false}) {
			QETProject project;
			project.setUprightSymbolTexts(upright);
			Diagram *diagram = project.addNewDiagram();
			QVERIFY(define(project, QStringLiteral("right"), 8));
				// Turned a quarter clockwise: the right of the symbol
				// file is below it on the folio
			Element *element = place(diagram, QStringLiteral("right"), {300, 300}, 90);
			QVERIFY(element);
			DynamicElementTextItem *label = labelOf(element);
			QVERIFY(label);
			QVERIFY(wrong(element));
			QUndoCommand undo;
			QVERIFY(move(element, undo));
			const QRectF symbol = symbolRect(element);
			const QRectF text = textRect(label);
			QVERIFY2(text.bottom() < symbol.top(), qPrintable(QStringLiteral("upright %1: %2 %3")
				.arg(upright).arg(text.bottom()).arg(symbol.top())));
			QVERIFY(qAbs(text.center().x() - symbol.center().x()) < 5);
			QVERIFY(!wrong(element));
		}
	}

		/// Above a vertical symbol, a little right of its middle, is not
		/// "to the right": only a designation starting past the middle is
	void aboveAVerticalSymbolIsNotReported()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		QVERIFY(define(project, QStringLiteral("right"), 8));
		Element *element = place(diagram, QStringLiteral("right"), {200, 200});
		QVERIFY(element);
		DynamicElementTextItem *label = labelOf(element);
		QVERIFY(label);
		const QRectF symbol = symbolRect(element);
		const QRectF text = textRect(label);
		label->setPos(label->pos() + label->parentItem()->mapFromScene(
			QPointF(symbol.center().x() - text.center().x() + 1,
					symbol.top() - 4 - text.bottom()))
			- label->parentItem()->mapFromScene(QPointF(0, 0)));
		QVERIFY(textRect(label).bottom() < symbol.top());
		QVERIFY(!wrong(element));
	}

		/// A text hidden only by View > Show is still the designation
	void aTextHiddenByTheViewCounts()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		QVERIFY(define(project, QStringLiteral("right"), 8));
		Element *element = place(diagram, QStringLiteral("right"), {200, 200});
		QVERIFY(element);
		ShownKinds::setShown(ShownKinds::SymbolTexts, false);
		const auto shown = qScopeGuard([]() {ShownKinds::setShown(ShownKinds::SymbolTexts, true);});
		ShownKinds::apply(diagram, ShownKinds::SymbolTexts);
		QVERIFY(labelOf(element));
		QVERIFY(wrong(element));
	}

		/// A designation written with %{structure_id} only: the finding
		/// names the symbol by it
	void aFindingNamesADesignationWithoutLabel()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		auto *collection = project.embeddedElementCollection();
		QDomDocument definition;
		definition.setContent(QString(R"(<definition type="element" link_type="simple" uuid="%1" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Composite symbol</name></names>
<description><dynamic_text x="8" y="-6" z="1" text_from="CompositeText" uuid="%2"><text></text><composite_text>Q%{structure_id}</composite_text></dynamic_text>
<rect x="-5" y="-10" width="10" height="20"/>
<terminal x="0" y="-20" orientation="n" uuid="%3"/><terminal x="0" y="20" orientation="s" uuid="%4"/>
</description></definition>)")
			.arg(QUuid::createUuid().toString(), QUuid::createUuid().toString(),
				 QUuid::createUuid().toString(), QUuid::createUuid().toString()));
		QVERIFY(collection->addElementDefinition(QStringLiteral("import"),
				QStringLiteral("composite"), definition.documentElement()));
		Element *element = place(diagram, QStringLiteral("composite"), {200, 200});
		QVERIFY(element);
		QVERIFY(element->actualLabel().isEmpty());
		QVERIFY(labelOf(element));
		QVERIFY(wrong(element));
		CheckSettings::setRuleEnabled(&project, Kind::DesignationSide, true);
		const auto result = ProjectCheck::run(&project, Kind::DesignationSide);
		QCOMPARE(result.findings.size(), 1);
		QVERIFY2(result.findings.first().text.startsWith(QLatin1Char('Q')),
				 qPrintable(result.findings.first().text));
	}

	void aFolioReportHasNoDesignation()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		QVERIFY(define(project, QStringLiteral("report"), 8, false, QStringLiteral("next_report")));
		Element *report = place(diagram, QStringLiteral("report"), {200, 200});
		QVERIFY(report);
		QVERIFY(DesignationSide::designationTexts(report).isEmpty());
		QVERIFY(!wrong(report));
	}

		/// Off by default: a symbol placed keeps its designation where its
		/// file puts it, and the project saves as before
	void placingIsAsBeforeByDefault()
	{
		QETProject project;
		QVERIFY(!project.designationLeftOrAbove());
		Diagram *diagram = project.addNewDiagram();
		QVERIFY(define(project, QStringLiteral("right"), 8));
		QETApp::registerProject(&project);
		const auto registered = qScopeGuard([&project]() {QETApp::unregisterProject(&project);});
		Element *dropped = drop(diagram, QStringLiteral("right"), {200, 200});
		QVERIFY(dropped);
		QVERIFY(wrong(dropped));
		QVERIFY(!project.toXml().toString().contains(QLatin1String("designation_side")));
	}

	void placingMovesItWhenAsked()
	{
		QETProject project;
		project.setDesignationLeftOrAbove(true);
		Diagram *diagram = project.addNewDiagram();
		QVERIFY(define(project, QStringLiteral("right"), 8));
		QETApp::registerProject(&project);
		const auto registered = qScopeGuard([&project]() {QETApp::unregisterProject(&project);});
		Element *dropped = drop(diagram, QStringLiteral("right"), {200, 200});
		QVERIFY(dropped);
		DynamicElementTextItem *label = labelOf(dropped);
		QVERIFY(label);
		QVERIFY(!wrong(dropped));
		QVERIFY(textRect(label).right() < symbolRect(dropped).left());

			// One undo takes the symbol away; redo brings it back, its
			// designation on the left
		const QPointF at = label->pos();
		diagram->undoStack().undo();
		QVERIFY(!diagram->elements().contains(dropped));
		diagram->undoStack().redo();
		QVERIFY(diagram->elements().contains(dropped));
		QCOMPARE(label->pos(), at);
	}

		/// A drag drops a symbol at every step: each gets its
		/// designation on the left
	void aDragPlacesEachOnTheLeft()
	{
		QETProject project;
		project.setDesignationLeftOrAbove(true);
			// A drag drops copies when the folio connects as it goes
		project.setLiveAutoConnect(true);
		Diagram *diagram = project.addNewDiagram();
		QVERIFY(define(project, QStringLiteral("right"), 8));
		QETApp::registerProject(&project);
		const auto registered = qScopeGuard([&project]() {QETApp::unregisterProject(&project);});
		ElementsLocation location(QStringLiteral("embed://import/right.elmt"), &project);
		diagram->setEventInterface(new DiagramEventAddElement(location, diagram, {150, 300}));
		auto *placing = qobject_cast<DiagramEventAddElement *>(diagram->eventInterface());
		QVERIFY(placing && placing->isRunning());
		const auto mouse = [placing](QEvent::Type type, const QPointF &at, Qt::MouseButtons buttons) {
			QGraphicsSceneMouseEvent event(type);
			event.setButton(Qt::LeftButton);
			event.setButtons(buttons);
			event.setScenePos(at);
			if (type == QEvent::GraphicsSceneMousePress) placing->mousePressEvent(&event);
			else if (type == QEvent::GraphicsSceneMouseMove) placing->mouseMoveEvent(&event);
			else placing->mouseReleaseEvent(&event);
		};
			// Three symbols in a row: the drag below them crosses the
			// lines their terminals start, and drops a copy on each
		QList<Element *> row;
		for (int x : {200, 300, 400})
			row << place(diagram, QStringLiteral("right"), QPointF(x, 100));
		const QPointF from(150, 300), to(450, 300);
		mouse(QEvent::GraphicsSceneMouseMove, from, Qt::NoButton);
		mouse(QEvent::GraphicsSceneMousePress, from, Qt::LeftButton);
		for (int i = 1 ; i <= 10 ; ++i)
			mouse(QEvent::GraphicsSceneMouseMove, from + (to - from) * i / 10, Qt::LeftButton);
		mouse(QEvent::GraphicsSceneMouseRelease, to, Qt::NoButton);
		diagram->clearEventInterface();
		QList<Element *> dropped;
		for (Element *element : diagram->elements())
			if (!row.contains(element)) dropped << element;
		QVERIFY2(dropped.size() > 1, qPrintable(QString::number(dropped.size())));
		for (Element *element : std::as_const(dropped)) {
			QVERIFY(labelOf(element));
			QVERIFY(!wrong(element));
			QVERIFY(textRect(labelOf(element)).right() < symbolRect(element).left());
		}
	}

		/// A designation in a text group counts, and moves with its group
	void aGroupedDesignationCounts()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		QVERIFY(define(project, QStringLiteral("right"), 8));
		Element *element = place(diagram, QStringLiteral("right"), {200, 200});
		QVERIFY(element);
		DynamicElementTextItem *label = labelOf(element);
		QVERIFY(label);
		ElementTextItemGroup *group = element->addTextGroup(QStringLiteral("group"));
		QVERIFY(element->addTextToGroup(label, group));
		QVERIFY(label->parentGroup());
		QCOMPARE(DesignationSide::designationTexts(element).size(), 1);
		QVERIFY(wrong(element));
		QUndoCommand undo;
		QVERIFY(move(element, undo));
		QVERIFY(!wrong(element));
	}

		/// A label above a vertical symbol, starting at its centre line,
		/// is above it, not on its right
	void aboveFromTheCentreLineIsNotReported()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		QVERIFY(define(project, QStringLiteral("right"), 8));
		Element *element = place(diagram, QStringLiteral("right"), {200, 200});
		QVERIFY(element);
		DynamicElementTextItem *label = labelOf(element);
		QVERIFY(label);
		const QRectF symbol = symbolRect(element);
		const QRectF text = textRect(label);
		label->setPos(label->pos() + label->parentItem()->mapFromScene(
			QPointF(symbol.center().x() + 1 - text.left(), symbol.top() - 4 - text.bottom()))
			- label->parentItem()->mapFromScene(QPointF(0, 0)));
		QVERIFY(textRect(label).left() > symbol.center().x());
		QVERIFY(!wrong(element));
	}

	void theSettingIsSaved_data()
	{
		QTest::addColumn<QString>("file");
		for (const char *ext : {"qet", "qetz", "qetdb"})
			QTest::newRow(ext) << QStringLiteral("side.") + QLatin1String(ext);
	}
	void theSettingIsSaved()
	{
		QFETCH(QString, file);
		QTemporaryDir dir;
		const QString path = dir.filePath(file);
		{
			QETProject project;
			project.addNewDiagram();
			project.setDesignationLeftOrAbove(true);
			QVERIFY(project.toXml().toString().contains(QLatin1String("designation_side")));
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		QETProject again(path);
		QVERIFY(again.designationLeftOrAbove());
		again.setDesignationLeftOrAbove(false);
		QVERIFY(!again.toXml().toString().contains(QLatin1String("designation_side")));
	}

	void theProjectPageHasTheTick()
	{
		QETProject project;
		project.addNewDiagram();
		ProjectMainConfigPage page(&project);
		auto *box = page.findChild<QCheckBox *>(QStringLiteral("designationLeftOrAbove"));
		QVERIFY(box);
		QVERIFY(!box->isChecked());
		box->setChecked(true);
		page.applyProjectConf();
		QVERIFY(project.designationLeftOrAbove());
	}

		/// The check: off until switched on, then lists each symbol whose
		/// designation is on the wrong side, and no other
	void theCheckIsOffUntilSwitchedOn()
	{
		QETProject project;
		Diagram *diagram = project.addNewDiagram();
		QVERIFY(ProjectCheck::kinds().contains(Kind::DesignationSide));
		QVERIFY(ProjectCheck::offByDefault(Kind::DesignationSide));
		QVERIFY(!CheckSettings::ruleEnabled(&project, Kind::DesignationSide));
		project.setScale(QETProject::Scale::Mm);
		QVERIFY(!CheckSettings::ruleEnabled(&project, Kind::DesignationSide));
		QVERIFY(!project.projectProperties().contains(QStringLiteral("check_rules_on")));

		CheckSettings::setRuleEnabled(&project, Kind::DesignationSide, true);
		QVERIFY(CheckSettings::ruleEnabled(&project, Kind::DesignationSide));
		QVERIFY(project.projectProperties().value(QStringLiteral("check_rules_on"))
				.toString().contains(ProjectCheck::id(Kind::DesignationSide)));

		QVERIFY(define(project, QStringLiteral("right"), 8));
		QVERIFY(define(project, QStringLiteral("left"), -30));
		Element *right = place(diagram, QStringLiteral("right"), {200, 200});
		Element *left = place(diagram, QStringLiteral("left"), {400, 200});
		Element *turned = place(diagram, QStringLiteral("right"), {600, 200}, 90);
		QVERIFY(right && left && turned);
		const auto result = ProjectCheck::run(&project, Kind::DesignationSide);
		QCOMPARE(result.findings.size(), 2);
		QList<QGraphicsObject *> items;
		for (const auto &finding : result.findings) {
			QCOMPARE(finding.places.size(), 1);
			items << finding.places.first().item.data();
		}
		QVERIFY(items.contains(right));
		QVERIFY(items.contains(turned));
		QVERIFY(result.findings.first().text.contains(QLatin1String("K1")));
	}
};

QET_APP_TEST_MAIN(tst_designationside)
#include "tst_designationside.moc"
