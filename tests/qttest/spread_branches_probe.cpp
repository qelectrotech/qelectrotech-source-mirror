// SPDX-License-Identifier: GPL-2.0-or-later
// "Straighten branches" and "Spread branches evenly" on a sheet with four
// crooked branches fuse - contactor - motor whose fuses share a supply,
// linked against the application's objects.
//
// Straightening puts the terminals of each branch in line under its fuse.
// Spreading is driven with the mouse: a horizontal line keeps the branches
// and their labels inside it, a click uses the whole sheet, a line that is
// too short and Escape move nothing. Each is one undo step. Nothing is
// put on a text in the way, texts that touch go along together, and
// branches in two rows are spread row by row.
#include <QApplication>
#include <QFontDatabase>
#include <QGraphicsSceneMouseEvent>
#include <QKeyEvent>
#include <QSettings>
#include <QTemporaryDir>
#include <algorithm>
#include <cstdio>
#include <stdexcept>

#include "../../sources/diagram.h"
#include "../../sources/diagramevent/diagrameventspreadbranches.h"
#include "../../sources/qetgraphicsitem/conductor.h"
#include "../../sources/qetgraphicsitem/element.h"
#include "../../sources/qetgraphicsitem/independenttextitem.h"
#include "../../sources/qetgraphicsitem/terminal.h"
#include "../../sources/qetmessagebox.h"
#include "../../sources/qetproject.h"
#include "../../sources/undocommand/branchlayoutcommand.h"

static void check(bool value, const char *message)
{
	if (!value) throw std::runtime_error(message);
}

static void mouse(Diagram *scene, QEvent::Type type, const QPointF &point, Qt::MouseButton button = Qt::LeftButton)
{
	QGraphicsSceneMouseEvent event(type);
	event.setButton(type == QEvent::GraphicsSceneMouseMove ? Qt::NoButton : button);
	event.setButtons(type == QEvent::GraphicsSceneMouseRelease ? Qt::NoButton : Qt::MouseButtons(button));
	event.setScenePos(point);
	QApplication::sendEvent(scene, &event);
}

static void drawLine(Diagram *scene, const QPointF &from, const QPointF &to)
{
	mouse(scene, QEvent::GraphicsSceneMousePress, from);
	for (int i = 1 ; i <= 20 ; ++i)
		mouse(scene, QEvent::GraphicsSceneMouseMove, from + (to - from) * i / 20);
	mouse(scene, QEvent::GraphicsSceneMouseRelease, to);
}

static void key(Diagram *scene, int k)
{
	QKeyEvent event(QEvent::KeyPress, k, Qt::NoModifier);
	QApplication::sendEvent(scene, &event);
}

static void select(Diagram *scene)
{
	for (Element *element : scene->elements())
		element->setSelected(true);
}

static void start(Diagram *scene)
{
	select(scene);
	const SelectionBranches branches(scene);
	check(branches.count() == 4, "four branches are found");
	scene->setEventInterface(new DiagramEventSpreadBranches(scene, branches));
	check(scene->eventInterfaceIsRunning(), "the tool waits for the mouse");
}

static QList<QPointF> positions(Diagram *scene)
{
	QList<QPointF> result;
	for (Element *element : scene->elements())
		result << element->pos();
	return result;
}

/// What each branch covers, from left to right
static QList<QRectF> footprints(Diagram *scene)
{
	select(scene);
	const SelectionBranches branches(scene);
	QList<QRectF> result;
	for (int i = 0 ; i < branches.count() ; ++i)
		result << branches.footprint(i);
	return result;
}

static QList<qreal> fuses(Diagram *scene)
{
	QList<qreal> result;
	qreal top = 1e9;
	for (Element *element : scene->elements())
		top = qMin(top, element->pos().y());
	for (Element *element : scene->elements())
		if (element->pos().y() < top + 50)
			result << element->pos().x();
	std::sort(result.begin(), result.end());
	return result;
}

static void checkEven(const QList<qreal> &x)
{
	for (int i = 2 ; i < x.size() ; ++i)
		check(qAbs((x.at(i) - x.at(i - 1)) - (x.at(1) - x.at(0))) < 0.01, "the distances are equal");
}

int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	std::freopen(argv[2], "w", stdout);

	QTemporaryDir settings;
	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
	QCoreApplication::setOrganizationName("QETSpreadBranchesRegression");
	QETProject::setBackupEnabled(false);
	QET::QetMessageBox::setNonInteractive(true);
	QFontDatabase::addApplicationFont(":/fonts/LiberationSans-Regular.ttf");

	try
	{
		QETProject project(QString::fromLocal8Bit(argv[1]));
		check(project.state() == QETProject::Ok, "fixture opens");
		project.buildFolios(project.diagrams());
		Diagram *scene = project.diagrams().first();
		QUndoStack &undo = scene->undoStack();

			// A supply from fuse to fuse does not make one branch of them
		Terminal *previous = nullptr;
		int supplies = 0;
		for (qreal x : fuses(scene))
			for (Element *element : scene->elements())
				if (element->pos().x() == x && element->pos().y() < 200)
					for (Terminal *terminal : element->terminals())
						if (terminal->orientation() == Qet::North && terminal->dockConductor().x() == x) {
							if (previous) {
								scene->addItem(new Conductor(previous, terminal));
								++supplies;
							}
							previous = terminal;
						}
		check(supplies == 3, "the fuses share a supply");
		const QList<QPointF> original = positions(scene);

			// Straighten
		select(scene);
		QUndoCommand *straighten = SelectionBranches(scene).straighten();
		check(straighten, "crooked branches are straightened");
		undo.push(straighten);
		for (Conductor *conductor : scene->conductors())
			if (conductor->terminal1->orientation() != conductor->terminal2->orientation())
				check(qAbs(conductor->terminal1->dockConductor().x()
						   - conductor->terminal2->dockConductor().x()) < 0.01,
					  "the wires down the sheet are straight");
		select(scene);
		check(!SelectionBranches(scene).straighten(), "straight branches are left alone");
		const QList<QPointF> straight = positions(scene);
		undo.undo();
		check(positions(scene) == original, "one undo puts all symbols back");
		undo.redo();

			// Along a line, drawn a little crooked and from right to left
		const QRectF sheet = scene->border_and_titleblock.insideBorderRect();
		start(scene);
		drawLine(scene, QPointF(sheet.left() + 703, 62), QPointF(sheet.left() + 98, 55));
		check(!scene->eventInterfaceIsRunning(), "the tool is done after the line");
		check(scene->selectedItems().size() >= 12, "the symbols are selected again");
		const QList<QRectF> inside = footprints(scene);
		check(inside.first().left() >= sheet.left() + 98 - 0.01
			  && inside.last().right() <= sheet.left() + 703 + 0.01,
			  "branches and their labels are within the line");
		checkEven(fuses(scene));
		for (int i = 0 ; i < straight.size() ; ++i)
			check(qAbs(positions(scene).at(i).y() - straight.at(i).y()) < 0.01, "nothing moves up or down");
		undo.undo();
		check(positions(scene) == straight, "spreading is one undo step");

			// Too short: nothing moves, the tool waits for another line
		const int steps = undo.index();
		start(scene);
		drawLine(scene, QPointF(sheet.left() + 100, 60), QPointF(sheet.left() + 200, 60));
		check(positions(scene) == straight && undo.index() == steps, "a line too short moves nothing");
		check(scene->eventInterfaceIsRunning(), "another line can be drawn");
		key(scene, Qt::Key_Escape);
		check(!scene->eventInterfaceIsRunning(), "Escape ends the tool");
		check(positions(scene) == straight && undo.index() == steps, "Escape moves nothing");

			// A click, then Enter: the whole sheet
		start(scene);
		mouse(scene, QEvent::GraphicsSceneMousePress, QPointF(300, 60));
		mouse(scene, QEvent::GraphicsSceneMouseRelease, QPointF(301, 61));
		check(!scene->eventInterfaceIsRunning(), "the tool is done after the click");
		const QList<QPointF> clicked = positions(scene);
		check(clicked != straight, "a click spreads the branches");
		checkEven(fuses(scene));
		check(fuses(scene).last() - fuses(scene).first() > sheet.width() * 0.6, "over the whole sheet");
		undo.undo();
		start(scene);
		key(scene, Qt::Key_Return);
		check(positions(scene) == clicked, "Enter does the same as a click");
		undo.undo();

			// Undo while the tool is waiting ends it
		start(scene);
		undo.undo();
		check(!scene->eventInterfaceIsRunning(), "undoing meanwhile ends the tool");
		check(positions(scene) == original, "and undoes");
		undo.redo();

			// Moving a contactor that would come to lie on another symbol,
			// or bend a wire that is straight, leaves its branch alone
		undo.undo();
		check(positions(scene) == original, "crooked again");
		Conductor *crooked = nullptr;
		for (Conductor *conductor : scene->conductors())
			if (conductor->terminal1->orientation() != conductor->terminal2->orientation()
				&& qAbs(conductor->terminal1->dockConductor().x() - conductor->terminal2->dockConductor().x()) > 1
				&& (!crooked || conductor->terminal1->dockConductor().manhattanLength()
								< crooked->terminal1->dockConductor().manhattanLength()))
				crooked = conductor;
		check(crooked, "a crooked wire");
		Terminal *upper = crooked->terminal1, *lower = crooked->terminal2;
		if (upper->dockConductor().y() > lower->dockConductor().y()) std::swap(upper, lower);
		Element *fuse = upper->parentElement(), *contactor = lower->parentElement();
		const QPointF contactor_was = contactor->pos();
		auto *note = new IndependentTextItem("In the way");
		scene->addItem(note);
			//Beside it, on the way to the fuse's terminal
		check(upper->dockConductor().x() < lower->dockConductor().x(), "it has to go to the left");
		note->setPos(contactor->sceneBoundingRect().left() - note->sceneBoundingRect().width(), contactor->pos().y());
		int left = 0;
		select(scene);
		QUndoCommand *others = SelectionBranches(scene).straighten(&left);
		check(others && left == 1, "one branch is left as it is");
		undo.push(others);
		check(contactor->pos() == contactor_was, "its contactor does not cover the text");
		undo.undo();
		scene->removeItem(note);
		delete note;

		auto *beside = new Element(contactor->location());
		scene->addItem(beside);
		beside->setPos(contactor->pos() + QPointF(0, -300));
		Terminal *from = nullptr, *to = nullptr;
		for (Terminal *terminal : beside->terminals())
			if (terminal->orientation() == Qet::South && !from) from = terminal;
		for (Terminal *terminal : contactor->terminals())
			if (from && terminal->orientation() == Qet::North
				&& qAbs(terminal->dockConductor().x() - from->dockConductor().x()) < 0.1) to = terminal;
		check(from && to, "a contactor right above");
		auto *straight_wire = new Conductor(from, to);
		scene->addItem(straight_wire);
		scene->clearSelection();
		fuse->setSelected(true);
		contactor->setSelected(true);
		check(!SelectionBranches(scene).straighten(&left) && left == 1, "a straight wire stays straight");
		scene->removeItem(straight_wire);
		delete straight_wire;
		scene->removeItem(beside);
		delete beside;
		undo.redo();

			// Something in the way: spread over the sheet, a symbol would
			// come to lie on a text, so nothing moves and the tool waits
		{
			const QList<QPointF> here = positions(scene);
			start(scene);
			key(scene, Qt::Key_Return);
			Element *goes = nullptr;
			qreal far = 0, at = 0;
			QHash<Element *, qreal> spread_x;
			for (Element *element : scene->elements())
				spread_x.insert(element, element->pos().x());
			undo.undo();
			check(positions(scene) == here, "undone");
			for (Element *element : scene->elements())
				if (qAbs(spread_x.value(element) - element->pos().x()) > far) {
					goes = element;
					far = qAbs(spread_x.value(element) - element->pos().x());
					at = spread_x.value(element) - element->pos().x();
				}
			check(goes && far > 20, "a symbol that moves far");
			const QPointF was = goes->pos();
			auto *note = new IndependentTextItem("In the way");
			scene->addItem(note);
			note->setPos(goes->sceneBoundingRect().center() + QPointF(at, 0));
			const int steps_before = undo.index();
			start(scene);
			key(scene, Qt::Key_Return);
			check(goes->pos() == was && undo.index() == steps_before, "nothing is put on a text in the way");
			check(scene->eventInterfaceIsRunning(), "a line can be drawn instead");
			key(scene, Qt::Key_Escape);
			scene->removeItem(note);
			delete note;
		}

			// A wire from one branch up to the next: they are wired across
			// the sheet, and spreading would pull the wire apart
		{
			select(scene);
			const SelectionBranches branches(scene);
			Terminal *from = nullptr, *to = nullptr;
			for (QGraphicsObject *item : branches.items(0))
				if (auto *element = qgraphicsitem_cast<Element *>(item))
					for (Terminal *terminal : element->terminals())
						if (terminal->orientation() == Qet::South
								&& (!from || terminal->dockConductor().y() > from->dockConductor().y()))
							from = terminal;
			for (QGraphicsObject *item : branches.items(1))
				if (auto *element = qgraphicsitem_cast<Element *>(item))
					for (Terminal *terminal : element->terminals())
						if (terminal->orientation() == Qet::North
								&& (!to || terminal->dockConductor().y() < to->dockConductor().y()))
							to = terminal;
			check(from && to && to->dockConductor().y() < from->dockConductor().y(), "a wire going up");
			auto *across = new Conductor(from, to);
			scene->addItem(across);
			const QList<QPointF> here = positions(scene);
			const int steps_before = undo.index();
			start(scene);
			key(scene, Qt::Key_Return);
			check(positions(scene) == here && undo.index() == steps_before, "branches wired across are not spread");
			key(scene, Qt::Key_Escape);
			scene->removeItem(across);
			delete across;
		}

			// Two texts that touch, one at a branch: both go with it, even
			// if the other is nearer the next branch across the sheet
		{
				//Spread over the sheet first, for room between them
			const int steps_before = undo.index();
			start(scene);
			key(scene, Qt::Key_Return);
			check(undo.index() == steps_before + 1, "spread for room");
			const QList<QRectF> branch_at = footprints(scene);
			auto *a = new IndependentTextItem("AAAAAA");
			auto *b = new IndependentTextItem("B");
			scene->addItem(a);
			scene->addItem(b);
				//Half over the first branch, half beside it
			a->setPos(branch_at.at(0).right() - a->sceneBoundingRect().width() / 2, branch_at.at(0).center().y());
			const qreal reach = a->sceneBoundingRect().right() - branch_at.at(0).right();
				//The other reaches nearer to the second branch than to the first
			const qreal room = branch_at.at(1).left() - a->sceneBoundingRect().right() - 4;
			check(reach > 15 && room > 30, "room between the branches");
			QString text = QStringLiteral("B");
			while (b->sceneBoundingRect().width() < room - 6) {
				text += QLatin1Char('B');
				b->setPlainText(text);
			}
			b->setPos(a->sceneBoundingRect().right() - 0.5 - (b->sceneBoundingRect().left() - b->pos().x()),
					  a->pos().y());
			check(branch_at.at(1).left() - b->sceneBoundingRect().right() < reach
				  && b->sceneBoundingRect().right() < branch_at.at(1).left(),
				  "the second text is nearer the second branch");
			select(scene);
			a->setSelected(true);
			b->setSelected(true);
			const SelectionBranches with_texts(scene);
			bool together = false;
			for (int i = 0 ; i < with_texts.count() ; ++i)
				together = together || (with_texts.items(i).contains(a) && with_texts.items(i).contains(b));
			check(together, "texts that touch go with the same branch");
			scene->removeItem(a);
			scene->removeItem(b);
			delete a;
			delete b;
			undo.undo();
		}

			// Two rows: a copy of the branches below them is spread in a
			// row of its own, column under column
		{
			const QList<Element *> originals = scene->elements();
			const QList<Conductor *> wires = scene->conductors();
			QHash<Element *, Element *> copy;
			for (Element *element : originals) {
				auto *twin = new Element(element->location());
				scene->addItem(twin);
				twin->setPos(element->pos() + QPointF(0, 600));
				copy.insert(element, twin);
			}
			QList<Conductor *> twin_wires;
			for (Conductor *wire : wires) {
				Element *a = wire->terminal1->parentElement(), *b = wire->terminal2->parentElement();
				auto *twin = new Conductor(copy.value(a)->terminals().at(a->terminals().indexOf(wire->terminal1)),
										   copy.value(b)->terminals().at(b->terminals().indexOf(wire->terminal2)));
				scene->addItem(twin);
				twin_wires << twin;
			}
			scene->clearSelection();
			for (Element *element : scene->elements())
				element->setSelected(true);
			const SelectionBranches two_rows(scene);
			check(two_rows.count() == 8, "eight branches in two rows");
			const QList<qreal> offsets = two_rows.spread(sheet.left(), sheet.right(), true);
			check(!offsets.isEmpty() && !two_rows.covers(offsets), "the rows fit on the sheet");
			QHash<Element *, QPointF> first_row;
			for (Element *element : originals)
				first_row.insert(element, element->pos());
			QUndoCommand *rows = two_rows.spreadCommand(offsets);
			check(rows, "the rows are spread");
			rows->redo();
			for (Element *element : originals)
				check(qAbs(copy.value(element)->pos().x() - element->pos().x()) < 0.01, "each column stays under the one above");
			rows->undo();
			delete rows;
			for (Conductor *wire : twin_wires) {
				scene->removeItem(wire);
				delete wire;
			}
			for (Element *twin : std::as_const(copy)) {
				scene->removeItem(twin);
				delete twin;
			}
			for (Element *element : originals)
				check(element->pos() == first_row.value(element), "the first row is back as it was");
		}

			// A locked symbol keeps its whole branch where it is
		scene->clearSelection();
		Element *locked = scene->elements().first();
		locked->setMovable(false);
		select(scene);
		const SelectionBranches with_locked(scene);
		check(with_locked.count() == 3 && with_locked.lockedCount() == 1, "a locked branch is left out");

		std::puts("PASS: branches are straightened and spread along a line or over the sheet");
	}
	catch (const std::exception &error)
	{
		std::printf("FAIL: %s\n", error.what());
		return 1;
	}
	return 0;
}
