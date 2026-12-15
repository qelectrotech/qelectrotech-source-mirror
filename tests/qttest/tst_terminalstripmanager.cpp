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
	The terminal block manager: the independent terminals open their
	table from their own entry, one without a label says what it is, the
	tree keeps what was folded over a reload and folds or unfolds at once,
	the table of the independent terminals sorts by a column, and OK
	applies and closes.
*/
#include "qetapptest.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminalelement.h"
#include "qetproject.h"
#include "qetresult.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/terminalstripbridge.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/ui/terminalstripeditor.h"
#include "TerminalStrip/ui/terminalstripmodel.h"
#include "TerminalStrip/ui/freeterminaleditor.h"
#include "TerminalStrip/ui/terminalstripeditorwindow.h"
#include "TerminalStrip/ui/terminalstriptreedockwidget.h"

#include "cable/cable.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/GraphicsItem/terminalstripdrawer.h"
#include "TerminalStrip/ui/terminalstripeditor.h"
#include "TerminalStrip/ui/terminalstripmodel.h"
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QDialogButtonBox>
#include <kcolorcombo.h>
#include <QComboBox>
#include <QListWidget>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QUndoStack>
#include <QHeaderView>
#include <QStackedWidget>
#include <QTableView>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>

class tst_terminalstripmanager : public QObject
{
	Q_OBJECT

	private:
		Diagram *m_diagram = nullptr;
		TerminalStripEditorWindow *m_window = nullptr;
		QTreeWidget *m_tree = nullptr;

		Element *place(const QString &label, const QPointF &pos)
		{
			int state = 0;
			Element *element = ElementFactory::Instance()->createElement(
				ElementsLocation(QStringLiteral("embed://import/clamp.elmt"), m_diagram->project()),
				nullptr, &state);
			if (state || !element)
				return nullptr;
			m_diagram->addItem(element);
			element->setPos(pos);
			if (!label.isEmpty()) {
				DiagramContext info = element->elementInformations();
				info.addValue(QStringLiteral("label"), label);
				element->setElementInformations(info);
			}
			return element;
		}

		QTreeWidgetItem *find(const QString &text) const
		{
			const auto found = m_tree->findItems(text, Qt::MatchStartsWith | Qt::MatchRecursive);
			return found.isEmpty() ? nullptr : found.first();
		}

		// Compare every bar, including its identity, track and colour.
		static QMap<QUuid, QStringList> snapshot(QETProject &project)
		{
			QMap<QUuid, QStringList> result;
			for (auto *s : project.terminalStrip()) {
				QDomDocument doc;
				const auto xml = s->toXml(doc);
				const auto tag = TerminalStripBridge::xmlTagName();
				for (auto b = xml.firstChildElement(tag); !b.isNull();
						b = b.nextSiblingElement(tag)) {
					QStringList state{s->uuid().toString(), b.attribute("color"),
						b.attribute("track", "1"), b.attribute("automatic"),
						b.attribute("source"), b.attribute("fixed_track")};
					for (auto t = b.firstChildElement().firstChildElement();
							!t.isNull(); t = t.nextSiblingElement())
						state << t.attribute("uuid");
					result.insert(QUuid(b.attribute("uuid")), state);
				}
			}
			return result;
		}

		static void removeFifthFromGround()
		{
			auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
			QVERIFY(dialog);
			// An assertion failure must also let the modal event loop exit.
			QTimer::singleShot(5000, dialog, &QDialog::reject);
			auto *choice = dialog->findChild<QComboBox *>();
			auto *list = dialog->findChild<QListWidget *>();
			auto *box = dialog->findChild<QDialogButtonBox *>();
			QVERIFY(choice && list && box);
			QCOMPARE(choice->count(), 2);
			const int shorting = choice->findText("X2:1", Qt::MatchContains);
			const int ground = choice->findText("X2:5", Qt::MatchContains);
			QVERIFY(shorting >= 0 && ground >= 0 && shorting != ground);
			choice->setCurrentIndex(shorting);
			const auto items = list->findItems("X2:5", Qt::MatchExactly);
			QCOMPARE(items.size(), 1);
			auto *item = items.first();
			QCOMPARE(item->checkState(), Qt::Unchecked);
			choice->setCurrentIndex(ground);
			QCOMPARE(item->checkState(), Qt::Checked);
			const auto fourth = list->findItems("X2:4", Qt::MatchExactly);
			QCOMPARE(fourth.size(), 1);
			list->setCurrentItem(item);
			QTest::keyClick(list, Qt::Key_Space);
			QCOMPARE(item->checkState(), Qt::Unchecked);
			list->setCurrentItem(fourth.first());
			QTest::keyClick(list, Qt::Key_Space);
			QVERIFY(!box->button(QDialogButtonBox::Ok)->isEnabled());
			QTest::keyClick(list, Qt::Key_Space);
			list->setCurrentItem(item);
			QVERIFY(box->button(QDialogButtonBox::Ok)->isEnabled());
			QTest::mouseClick(box->button(QDialogButtonBox::Ok), Qt::LeftButton);
		}

	private slots:
		void initTestCase()
		{
			m_diagram = QetAppTest::diagram();
			QVERIFY(m_diagram);
			QDomDocument definition;
			definition.setContent(QStringLiteral(
				R"(<definition type="element" link_type="terminal" width="10" height="20" hotspot_x="0" hotspot_y="0">
<names><name lang="en">clamp</name></names><kindInformations><kindInformation name="type">terminal</kindInformation></kindInformations>
<description><rect x="0" y="0" width="10" height="20" style="line-style:normal;line-weight:normal;filling:none;color:black"/>
<terminal x="5" y="0" orientation="n"/><terminal x="5" y="20" orientation="s"/></description></definition>)"));
			QVERIFY(m_diagram->project()->embeddedElementCollection()->addElementDefinition(
				QStringLiteral("import"), QStringLiteral("clamp"), definition.documentElement()));
				//A T-junction: of the terminal kind, but no terminal block
			QDomDocument tee;
			tee.setContent(QStringLiteral(
				R"(<definition type="element" link_type="terminal" width="10" height="20" hotspot_x="0" hotspot_y="10">
<names><name lang="en">tee</name></names><description>
<line x1="0" y1="-10" x2="0" y2="10" style="line-style:normal;line-weight:normal;filling:none;color:black"/>
<terminal x="0" y="-10" orientation="n"/><terminal x="0" y="10" orientation="s"/><terminal x="10" y="0" orientation="e"/></description></definition>)"));
			QVERIFY(m_diagram->project()->embeddedElementCollection()->addElementDefinition(
				QStringLiteral("import"), QStringLiteral("tee"), tee.documentElement()));
			int state = 0;
			Element *junction = ElementFactory::Instance()->createElement(
				ElementsLocation(QStringLiteral("embed://import/tee.elmt"), m_diagram->project()), nullptr, &state);
			QVERIFY(!state && junction);
			m_diagram->addItem(junction);
			junction->setPos(300, 300);
			QVERIFY(place(QStringLiteral("X1:10"), QPointF(100, 100)));
			QVERIFY(place(QStringLiteral("X1:2"), QPointF(120, 100)));
			QVERIFY(place(QString(), QPointF(140, 100)));
			Element *strip_terminal = place(QStringLiteral("X2:1"), QPointF(200, 100));
			QVERIFY(strip_terminal);
			auto *strip = new TerminalStrip(QStringLiteral("="), QStringLiteral("UV1"),
											QStringLiteral("X2"), m_diagram->project());
			m_diagram->project()->addTerminalStrip(strip);
			QVERIFY(strip->addTerminal(static_cast<TerminalElement *>(strip_terminal)));

			m_window = TerminalStripEditorWindow::instance(m_diagram->project(), nullptr);
			QVERIFY(m_window);
			m_window->show();
			m_tree = m_window->findChild<QTreeWidget *>();
			QVERIFY(m_tree);
		}

		void unlabelledSaysWhatItIs()
		{
			QVERIFY(find(QStringLiteral("(no label) clamp, folio 1")));
		}

			//Corners and T-junctions join wires only: not listed
		void noJunctions()
		{
			QVERIFY(!find(QStringLiteral("(no label) tee")));
		}

		void foldButtonsAboveTree()
		{
			auto *dock = m_window->findChild<TerminalStripTreeDockWidget *>();
			int buttons = 0;
			for (auto *b : dock->findChildren<QToolButton *>())
				if (b->accessibleName() == QStringLiteral("Expand all")
					|| b->accessibleName() == QStringLiteral("Collapse all"))
					++buttons;
			QCOMPARE(buttons, 2);
		}

		void independentTerminalsOpenTheirTable()
		{
			QTreeWidgetItem *free_ = m_tree->topLevelItem(1);
			QVERIFY(free_);
			m_tree->setCurrentItem(free_);
			auto *stack = m_window->findChild<QStackedWidget *>();
			QVERIFY(stack);
			QVERIFY(qobject_cast<FreeTerminalEditor *>(stack->currentWidget()));
		}

		void freeTableSorts()
		{
			auto *editor = m_window->findChild<FreeTerminalEditor *>();
			auto *table = editor->findChild<QTableView *>();
			QVERIFY(table && table->isSortingEnabled());
			table->sortByColumn(0, Qt::AscendingOrder);
			QStringList labels;
			for (int row = 0; row < table->model()->rowCount(); ++row)
				labels << table->model()->index(row, 0).data().toString();
			const int two = labels.indexOf(QStringLiteral("X1:2"));
			const int ten = labels.indexOf(QStringLiteral("X1:10"));
			QVERIFY(two >= 0 && ten >= 0);
			QVERIFY2(two < ten, qPrintable(labels.join(QStringLiteral(", "))));
			table->sortByColumn(0, Qt::DescendingOrder);
			QVERIFY(table->model()->index(0, 0).data().toString() != QStringLiteral("X1:2"));
		}

		void foldingKeptOverReload()
		{
			QTreeWidgetItem *strip = find(QStringLiteral("X2"));
			QVERIFY(strip);
			strip->setExpanded(false);
			auto *dock = m_window->findChild<TerminalStripTreeDockWidget *>();
			dock->reload();
			strip = find(QStringLiteral("X2"));
			QVERIFY(strip && !strip->isExpanded());
			QVERIFY(strip->parent()->isExpanded());

			dock->expandAll();
			QVERIFY(find(QStringLiteral("X2"))->isExpanded());
			dock->collapseAll();
			QVERIFY(!find(QStringLiteral("X2"))->isExpanded());
			QVERIFY(m_tree->topLevelItem(0)->isExpanded());
		}

		void linkCableShield()
		{
			auto *project = m_diagram->project();
			auto *strip = project->newTerminalStrip({}, {}, QStringLiteral("Screen example"));
			auto *element = place(QStringLiteral("Screen point"), QPointF(400, 100));
			QVERIFY(element && strip->addTerminal(static_cast<TerminalElement *>(element)));
			auto terminal = strip->realTerminals().first();
			auto *other = project->newCable();
			auto *chosen = project->newCable();
			other->setDesignation(QStringLiteral("Sample"));
			chosen->setDesignation(other->designation());
			chosen->setCoreCount(3);
			TerminalStripEditor editor(project);
			editor.setCurrentStrip(strip);
			auto *table = editor.findChild<QTableView *>("m_table_widget");
			QVERIFY(table);
			auto *model = table->model();
			const auto cable = model->index(0, TerminalStripModel::Cable);
			const auto shield = model->index(0, TerminalStripModel::Shield);
			auto *delegate = table->itemDelegateForIndex(cable);
			QScopedPointer<QWidget> plain(delegate->createEditor(table, {}, cable));
			QVERIFY(qobject_cast<QLineEdit *>(plain.data()));
			QVERIFY(model->setData(cable, chosen->designation(), Qt::EditRole));
			QVERIFY(model->setData(shield, Qt::Checked, Qt::CheckStateRole));
			QScopedPointer<QWidget> field(delegate->createEditor(table, {}, cable));
			auto *combo = qobject_cast<QComboBox *>(field.data());
			QVERIFY(combo && combo->isEditable());
			delegate->setEditorData(combo, cable);
			QCOMPARE(combo->currentText(), chosen->designation());
			delegate->setModelData(combo, model, cable);
			QVERIFY(cable.data(TerminalStripModel::ShieldCableRole).toUuid().isNull());
			const int selected = combo->findData(chosen->uuid());
			const int otherRow = combo->findData(other->uuid());
			QVERIFY(selected > 0 && otherRow > 0);
			QVERIFY(combo->itemText(selected) != combo->itemText(otherRow));
			combo->setCurrentIndex(selected);
			delegate->setModelData(combo, model, cable);
			QVERIFY(terminal->shieldCableUuid().isNull());
			QCOMPARE(table->model()->index(0, TerminalStripModel::Cable).data().toString(), chosen->designation());
			editor.apply();
			QCOMPARE(terminal->shieldCableUuid(), chosen->uuid());
			QCOMPARE(terminal->cableConnections().size(), 1);
			QCOMPARE(terminal->cableConnections().first().slot, -1);
			QCOMPARE(chosen->usedCores().size(), 0);
			project->undoStack()->undo();
			QVERIFY(!terminal->isShield());
			project->undoStack()->redo();
			QCOMPARE(terminal->shieldCableUuid(), chosen->uuid());
			chosen->setDesignation(QStringLiteral("Sample renamed"));
			QCOMPARE(terminal->cable(), chosen->designation());
			QVERIFY(terminal->cableWire().isEmpty());
			QTRY_COMPARE(model->index(0, TerminalStripModel::Cable).data().toString(), chosen->designation());

			QTemporaryDir directory;
			QFile file(directory.filePath(QStringLiteral("screen.qet")));
			QVERIFY(file.open(QIODevice::WriteOnly));
			QVERIFY(file.write(project->toXml().toByteArray()) > 0);
			file.close();
			QETProject reopened(file.fileName());
			QCOMPARE(reopened.state(), QETProject::Ok);
			TerminalStrip *restored = nullptr;
			for (auto *candidate : reopened.terminalStrip())
				if (candidate->uuid() == strip->uuid()) restored = candidate;
			QVERIFY(restored && !restored->realTerminals().isEmpty());
			auto back = restored->realTerminals().first();
			QCOMPARE(back->shieldCableUuid(), chosen->uuid());
			QCOMPARE(back->cable(), chosen->designation());
			QCOMPARE(back->cableConnections().first().uuid, chosen->uuid());

			editor.reload();
			const auto linkedCell = model->index(0, TerminalStripModel::Cable);
			QVERIFY(linkedCell.flags().testFlag(Qt::ItemIsEditable));
			QScopedPointer<QWidget> edit(delegate->createEditor(table, {}, linkedCell));
			combo = qobject_cast<QComboBox *>(edit.data());
			QVERIFY(combo);
			delegate->setEditorData(combo, linkedCell);
			QCOMPARE(combo->currentData().toUuid(), chosen->uuid());
			combo->lineEdit()->selectAll();
			QTest::keyClicks(combo->lineEdit(), "Free text");
			delegate->setModelData(combo, model, linkedCell);
			editor.apply();
			QVERIFY(terminal->isShield() && terminal->shieldCableUuid().isNull());
			QCOMPARE(terminal->cable(), QStringLiteral("Free text"));
			project->undoStack()->undo();
			QCOMPARE(terminal->shieldCableUuid(), chosen->uuid());
			editor.reload();
			QVERIFY(model->setData(model->index(0, TerminalStripModel::Shield), Qt::Unchecked, Qt::CheckStateRole));
			editor.apply();
			QVERIFY(terminal->shieldCableUuid().isNull());
			QVERIFY(!terminal->isShield());
			QCOMPARE(chosen->coreCount(), 3);
			QVERIFY(chosen->usedCores().isEmpty());
		}

		void okClosesTheWindow()
		{
			auto *box = m_window->findChild<QDialogButtonBox *>();
			QVERIFY(box);
			m_tree->setCurrentItem(find(QStringLiteral("X2")));
			QVERIFY(box->isVisible());
			QAbstractButton *ok = box->button(QDialogButtonBox::Ok);
			QVERIFY(ok && box->button(QDialogButtonBox::Apply));
			ok->click();
			QVERIFY(!m_window->isVisible());
		}

		void bridgeMembershipRules()
		{
			QTemporaryDir dir;
			const auto file = dir.filePath("tracks.qet");
			QVERIFY(QFile::copy(QFINDTESTDATA("fixtures/overlapping_strip_bridges.qet"), file));
			QETProject project(file);
			QCOMPARE(project.state(), QETProject::Ok);
			const auto strips = project.terminalStrip();
			QCOMPARE(strips.size(), 1);
			auto *strip = strips.first();
			const auto contacts = strip->realTerminals();
			QCOMPARE(contacts.size(), 5);
			const auto bars = strip->bridgesOf(contacts.at(1));
			QCOMPARE(bars.size(), 2);
			auto bar = bars.first(), other = bars.last();
			if (bar->track() != 1) bar.swap(other);
			const auto members = bar->realTerminals();
			QVERIFY(strip->canSetBridgeMembers(bar, members));
			QVERIFY(!strip->canSetBridgeMembers(bar, {contacts.first()}));
			QVERIFY(!strip->canSetBridgeMembers(bar, {contacts.first(), contacts.first()}));
			other->setTrack(bar->track());
			QVERIFY(!strip->canSetBridgeMembers(bar, members));
			other->setTrack(2);
			bar->setAutomatic(true);
			QVERIFY(!strip->canSetBridgeMembers(bar, members));
		}

		void firstBridgeInManager_data()
		{
			QTest::addColumn<int>("track");
			for (int track = 1; track <= 4; ++track)
				QTest::newRow(qPrintable(QString::number(track))) << track;
		}

		void firstBridgeInManager()
		{
			QFETCH(int, track);
			QETProject project;
			auto *strip = project.newTerminalStrip({}, {}, QStringLiteral("X2"));
			QVERIFY(strip);
			TerminalStripEditorWindow manager(&project);
			manager.setCurrentStrip(strip);
			manager.show();
			strip->addAndGroupTerminals({{RealTerminal::createSpare({})},
					{RealTerminal::createSpare({})}, {RealTerminal::createSpare({})}});
			auto *table = manager.findChild<QTableView *>("m_table_widget");
			auto *create = manager.findChild<QPushButton *>("m_create_bridge_pb");
			QVERIFY(table && create && table->model());
			QCOMPARE(table->model()->rowCount(), 3);
			table->setCurrentIndex(table->model()->index(0, TerminalStripModel::Label));
			QVERIFY(create->isEnabled());
			const QColor orange(255, 165, 0);
			QString selectedTrack;
			QTimer::singleShot(0, &manager, [&] {
				auto *dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget());
				QVERIFY(dlg);
				QTimer::singleShot(5000, dlg, &QDialog::reject);
				auto *choice = dlg->findChild<QComboBox *>("bridgeTrack");
				auto *color = dlg->findChild<KColorCombo *>("bridgeColor");
				auto *members = dlg->findChild<QListWidget *>();
				auto *buttons = dlg->findChild<QDialogButtonBox *>();
				QVERIFY(choice && color && members && buttons);
				QCOMPARE(members->count(), 3);
				members->item(2)->setCheckState(Qt::Checked);
				QCOMPARE(choice->count(), 4);
				choice->setCurrentIndex(choice->findData(track));
				selectedTrack = choice->currentText();
				QCOMPARE(selectedTrack, QString::number(track));
				color->setColor(orange);
				QTest::mouseClick(buttons->button(QDialogButtonBox::Ok), Qt::LeftButton);
			});
			QTest::mouseClick(create, Qt::LeftButton);
			QVERIFY(strip->hasBridges());
			const int column = TerminalStripModel::Level0 + track - 1;
			auto paintedColor = [&](int row) {
				const auto cell = table->model()->index(row, column);
				const auto image = table->viewport()->grab(table->visualRect(cell)).toImage();
				return image.pixelColor(image.width() / 2, image.height() / 2);
			};
			for (int row = 0; row < 3; ++row)
				QCOMPARE(paintedColor(row), orange);
			QCOMPARE(table->model()->headerData(column, Qt::Horizontal).toString(), selectedTrack);
			project.undoStack()->undo();
			QVERIFY(paintedColor(0) != orange);
			project.undoStack()->redo();
			QCOMPARE(paintedColor(0), orange);
		}

		void createBridgeOnOccupiedTerminal()
		{
			QTemporaryDir dir;
			const auto file = dir.filePath("working.qet");
			QVERIFY(QFile::copy(QFINDTESTDATA("fixtures/single_strip_bridge.qet"), file));
			QETProject project(file);
			QCOMPARE(project.state(), QETProject::Ok);
			TerminalStrip *strip = nullptr;
			for (auto *s : project.terminalStrip())
				if (s->name() == QStringLiteral("X2")) strip = s;
			QVERIFY(strip);
			QMap<QString, QSharedPointer<RealTerminal>> terminals;
			for (const auto &t : strip->realTerminals()) terminals.insert(t->label(), t);
			const auto anchor = terminals.value("X2:2");
			QVERIFY(anchor);
			const auto original = snapshot(project);
			const auto shorting = strip->bridgesOf(anchor);
			QCOMPARE(shorting.size(), 1);
			QCOMPARE(shorting.first()->track(), 2);

			TerminalStripEditorWindow manager(&project);
			manager.setCurrentStrip(strip);
			manager.show();
			auto *editor = manager.findChild<TerminalStripEditor *>();
			QVERIFY(editor);
			auto *table = editor->findChild<QTableView *>("m_table_widget");
			auto *create = editor->findChild<QPushButton *>("m_create_bridge_pb");
			QVERIFY(table && create && create->isVisible());
			const auto index = table->model()->match(table->model()->index(0, TerminalStripModel::Label),
					Qt::DisplayRole, QStringLiteral("X2:2"), 1, Qt::MatchExactly);
			QCOMPARE(index.size(), 1);
			table->setCurrentIndex(index.first());
			QVERIFY(create->isEnabled());
			auto fill = [] {
				auto *dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget());
				QVERIFY(dlg);
				QTimer::singleShot(5000, dlg, &QDialog::reject);
				auto *track = dlg->findChild<QComboBox *>("bridgeTrack");
				auto *color = dlg->findChild<KColorCombo *>("bridgeColor");
				auto *list = dlg->findChild<QListWidget *>();
				auto *buttons = dlg->findChild<QDialogButtonBox *>();
				QVERIFY(track && color && list && buttons);
				auto *ok = buttons->button(QDialogButtonBox::Ok);
				QVERIFY(!ok->isEnabled());
				QCOMPARE(track->findData(2), -1);
				const auto anchor = list->findItems("X2:2", Qt::MatchExactly);
				QCOMPARE(anchor.size(), 1);
				QCOMPARE(anchor.first()->checkState(), Qt::Checked);
				QVERIFY(!(anchor.first()->flags() & Qt::ItemIsUserCheckable));
				color->setColor(QColor(255, 165, 0));
				QCOMPARE(color->color(), QColor(255, 165, 0));
				for (const auto label : {"X2:4", "X2:5"}) {
					const auto matches = list->findItems(label, Qt::MatchExactly);
					QCOMPARE(matches.size(), 1);
					list->setCurrentItem(matches.first());
					QTest::keyClick(list, Qt::Key_Space);
				}
				QCOMPARE(track->findData(2), -1);
				const int free = track->findData(1);
				QVERIFY(free >= 0);
				track->setCurrentIndex(free);
				QVERIFY(ok->isEnabled());
				QTest::mouseClick(ok, Qt::LeftButton);
			};
			const int row = index.first().row();
			auto cellColor = [&](int column) {
				const auto cell = table->model()->index(row, column);
				const auto image = cell.data(Qt::DecorationRole).value<QPixmap>().toImage();
				return image.isNull() ? QColor() : image.pixelColor(image.width()/2, image.height()/2);
			};
			QCOMPARE(cellColor(TerminalStripModel::Level1), QColor(Qt::red));
			const int before = project.undoStack()->index();
			QTimer::singleShot(0, editor, fill);
			QTest::mouseClick(create, Qt::LeftButton);
			QCOMPARE(project.undoStack()->index(), before + 1);
			QCOMPARE(cellColor(TerminalStripModel::Level0), QColor(255, 165, 0));
			QCOMPARE(cellColor(TerminalStripModel::Level1), QColor(Qt::red));
			const auto both = strip->bridgesOf(anchor);
			QCOMPARE(both.size(), 2);
			const auto ground = both.first() == shorting.first() ? both.last() : both.first();
			QCOMPARE(ground->track(), 1);
			QCOMPARE(ground->color(), QColor(255, 165, 0));
			QVERIFY(!ground->automatic());
			const QList<QSharedPointer<RealTerminal>> members{anchor, terminals.value("X2:4"), terminals.value("X2:5")};
			QCOMPARE(ground->realTerminals(), members);
			const auto created = snapshot(project);
			QCOMPARE(created.value(ground->uuid()).at(5), QStringLiteral("1"));
			auto without = created;
			QCOMPARE(without.remove(ground->uuid()), 1);
			QCOMPARE(without, original);
			auto saveAndReopen = [&](const QString &name, const auto &expected) {
				QVERIFY(project.write().isOk());
				const auto saved = dir.filePath(name);
				QVERIFY(QFile::copy(file, saved));
				QETProject reopened(saved);
				QCOMPARE(reopened.state(), QETProject::Ok);
				QCOMPARE(snapshot(reopened), expected);
			};
			project.undoStack()->undo();
			QCOMPARE(snapshot(project), original);
			QVERIFY(!cellColor(TerminalStripModel::Level0).isValid());
			QCOMPARE(cellColor(TerminalStripModel::Level1), QColor(Qt::red));
			saveAndReopen("undone.qet", original);
			project.undoStack()->redo();
			QCOMPARE(snapshot(project), created);
			saveAndReopen("both.qet", created);
		}

		void editOneOfTwoBridges()
		{
			const QString fixture = QFINDTESTDATA("fixtures/overlapping_strip_bridges.qet");
			QTemporaryDir dir;
			QVERIFY(dir.isValid());
			const QString working = dir.filePath("working.qet");
			QVERIFY(QFile::copy(fixture, working));
			QETProject project(working);
			QCOMPARE(project.state(), QETProject::Ok);
			TerminalStrip *strip = nullptr;
			for (auto *s : project.terminalStrip())
				if (s->name() == QStringLiteral("X2")) strip = s;
			QVERIFY(strip);
			QSharedPointer<RealTerminal> shared, fifth;
			for (const auto &t : strip->realTerminals()) {
				if (t->label() == QStringLiteral("X2:2")) shared = t;
				if (t->label() == QStringLiteral("X2:5")) fifth = t;
			}
			QVERIFY(shared && fifth);
			const auto bars = strip->bridgesOf(shared);
			QCOMPARE(bars.size(), 2);
			auto earth = bars.first(), other = bars.last();
			if (earth->track() != 1) earth.swap(other);
			auto labels = [](const auto &bar) {
				QStringList result;
				for (const auto &t : bar->realTerminals()) result << t->label();
				result.sort();
				return result;
			};
			QCOMPARE(labels(earth), QStringList({"X2:2", "X2:4", "X2:5"}));
			QCOMPARE(labels(other), QStringList({"X2:1", "X2:2"}));
			QCOMPARE(earth->color().name(), QStringLiteral("#ffa500"));
			QCOMPARE(other->color().name(), QStringLiteral("#ff0000"));
			QCOMPARE(other->track(), 2);

			const auto original = snapshot(project);
			auto edited = original;
			QCOMPARE(edited[earth->uuid()].removeAll(fifth->elementUuid().toString()), 1);
			auto checkSaved = [&](const QString &name, const auto &expected) {
				QVERIFY(project.write().isOk());
				const auto path = dir.filePath(name);
				QVERIFY(QFile::copy(working, path));
				QETProject reopened(path);
				QCOMPARE(reopened.state(), QETProject::Ok);
				QCOMPARE(snapshot(reopened), expected);
			};

			TerminalStripEditorWindow manager(&project);
			manager.setCurrentStrip(strip);
			manager.show();
			auto *editor = manager.findChild<TerminalStripEditor *>();
			QVERIFY(editor && editor->isVisible());
			auto *table = editor->findChild<QTableView *>("m_table_widget");
			auto *edit = editor->findChild<QPushButton *>("m_edit_bridge_pb");
			QVERIFY(table && edit && edit->isVisible());
			const auto index = table->model()->match(
				table->model()->index(0, TerminalStripModel::Label),
				Qt::DisplayRole, QStringLiteral("X2:2"), 1, Qt::MatchExactly);
			QCOMPARE(index.size(), 1);
			table->setCurrentIndex(index.first());
			QVERIFY(edit->isEnabled());
			const int before = project.undoStack()->index();
			QTimer::singleShot(0, editor, &removeFifthFromGround);
			QTest::mouseClick(edit, Qt::LeftButton);
			QCOMPARE(project.undoStack()->index(), before + 1);
			QCOMPARE(snapshot(project), edited);
			checkSaved("edited.qet", edited);
			project.undoStack()->undo();
			QCOMPARE(snapshot(project), original);
			checkSaved("restored.qet", original);
			project.undoStack()->redo();
			QCOMPARE(snapshot(project), edited);
		}
};

QET_APP_TEST_MAIN(tst_terminalstripmanager)
#include "tst_terminalstripmanager.moc"
