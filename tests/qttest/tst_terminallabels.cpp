// SPDX-License-Identifier: GPL-2.0-or-later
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
//The names of the terminals and how they are drawn belong to the copy of
//the symbol they are set on: three copies of one symbol can read
//differently, the definition keeps its own values, and taking the values
//back shows the definition's again
#include "qetapptest.h"
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "dataBase/projectdatabase.h"
#include "diagram.h"
#include "elementtextpattern.h"
#include "factory/elementfactory.h"
#include "properties/terminallabel.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetproject.h"
#include "ui/elementterminalswidget.h"

#include <QCheckBox>
#include <QDomDocument>
#include <QLineEdit>
#include <QPushButton>
#include <QScopeGuard>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTableWidget>
#include <QUndoStack>

class tst_terminallabels : public QObject
{
	Q_OBJECT

	private:
		/// A symbol with two terminals, X1:1 west and X1:2 east, neither
		/// showing its name. The terminal uuids are the ones the
		/// definition gives: every copy of a symbol carries them, and a
		/// label saved with one copy is keyed on them
		void define(Diagram *diagram, const QString &name)
		{
			QDomDocument definition;
			definition.setContent(QStringLiteral(
				R"(<definition type="element" link_type="simple" width="40" height="40" hotspot_x="20" hotspot_y="20">
<names><name lang="en">%1</name></names>
<description><line x1="-10" y1="0" x2="10" y2="0"/>
<terminal x="-10" y="0" orientation="w" name="X1:1" uuid="00000000-0000-4000-8000-000000000001"/>
<terminal x="10" y="0" orientation="e" name="X1:2" uuid="00000000-0000-4000-8000-000000000002"/></description></definition>)")
				.arg(name));
			QVERIFY(diagram->project()->embeddedElementCollection()->addElementDefinition(
				QStringLiteral("import"), name, definition.documentElement()));
		}

		Element *place(Diagram *diagram, const QString &name)
		{
			int state = 0;
			Element *element = ElementFactory::Instance()->createElement(
				ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(name),
								 diagram->project()),
				nullptr, &state);
			if (state || !element)
				return nullptr;
			diagram->addItem(element);
			return element;
		}

		static Terminal *named(Element *element, const QString &name)
		{
			for (Terminal *t : element->terminals())
				if (t->name() == name)
					return t;
			return nullptr;
		}

		static QLineEdit *nameEdit(ElementTerminalsWidget *tab, int row)
		{
			auto *table = tab->findChild<QTableWidget *>();
			return table ? qobject_cast<QLineEdit *>(table->cellWidget(row, 1)) : nullptr;
		}

		/// The name the lists read for @p terminal of @p element, from
		/// the row the terminal's wire wrote; QString() when there is no
		/// such row
		static QString storedName(QETProject &project, const Element *element,
								  const Terminal *terminal)
		{
			QSqlQuery query(project.dataBase()->database());
			query.prepare(QStringLiteral(
				"SELECT name FROM terminal WHERE uuid = :uuid AND element_uuid = :element"));
			query.bindValue(QStringLiteral(":uuid"), terminal->stableUuid().toString());
			query.bindValue(QStringLiteral(":element"), element->uuid().toString());
			if (!query.exec() || !query.next())
				return QString();
			return query.value(0).toString();
		}

	private slots:
		void initTestCase() {QETProject::setBackupEnabled(false);}

		//A symbol which was given nothing saves nothing: a project opened
		//and saved again keeps every element it had
		void nothingIsSavedWithoutAChange()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			define(diagram, QStringLiteral("untouched"));
			Element *element = place(diagram, QStringLiteral("untouched"));
			QVERIFY(element);
			QCOMPARE(element->terminals().size(), 2);
			QVERIFY(element->terminalLabels().isEmpty());
			for (Terminal *t : element->terminals())
				QVERIFY(!t->labelIsOverridden());

			QDomDocument document;
			QHash<Terminal *, int> table;
			const QDomElement saved = element->toXml(document, table);
			QVERIFY(saved.firstChildElement(QStringLiteral("terminalLabels")).isNull());
		}

		//One copy of a symbol takes a name of its own; the other copy and
		//the definition keep what they had
		void oneCopyKeepsItsOwnName()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			define(diagram, QStringLiteral("twocopies"));
			Element *first = place(diagram, QStringLiteral("twocopies"));
			Element *second = place(diagram, QStringLiteral("twocopies"));
			QVERIFY(first && second);

			Terminal *terminal = named(first, QStringLiteral("X1:1"));
			QVERIFY(terminal);
			TerminalLabel label = terminal->label();
			label.m_name = QStringLiteral("X1:99");
			label.m_show_name = true;
			first->setTerminalLabel(terminal->stableUuid(), label);

			QCOMPARE(terminal->name(), QStringLiteral("X1:99"));
			QVERIFY(terminal->labelIsOverridden());
			QVERIFY(terminal->label().m_show_name);
				//What the definition says is still there to go back to
			QCOMPARE(terminal->baseName(), QStringLiteral("X1:1"));
			QCOMPARE(terminal->definitionLabel().m_name, QStringLiteral("X1:1"));
			QVERIFY(!terminal->definitionLabel().m_show_name);

			Terminal *untouched = named(second, QStringLiteral("X1:1"));
			QVERIFY(untouched);
			QCOMPARE(untouched->name(), QStringLiteral("X1:1"));
			QVERIFY(!untouched->labelIsOverridden());
			QVERIFY(!untouched->label().m_show_name);
		}

		//What one copy was given is saved with it and read back, and the
		//definition behind it is not written over
		void savedAndReadBack()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			define(diagram, QStringLiteral("roundtrip"));
			Element *element = place(diagram, QStringLiteral("roundtrip"));
			QVERIFY(element);

			Terminal *terminal = named(element, QStringLiteral("X1:1"));
			QVERIFY(terminal);
			TerminalLabel label = terminal->label();
			label.m_name = QStringLiteral("X1:42");
			label.m_show_name = true;
			label.m_label_pos = QPointF(2.0, -6.0);
			label.m_label_rotation = 90.0;
			label.m_label_frame = true;
				//A colour keeps its alpha through the round trip
			label.m_label_color = QColor(120, 40, 200, 137);
			element->setTerminalLabel(terminal->stableUuid(), label);

			QDomDocument document;
			QHash<Terminal *, int> table;
			const QDomElement saved = element->toXml(document, table);
			const QDomElement labels = saved.firstChildElement(QStringLiteral("terminalLabels"));
			QVERIFY(!labels.isNull());
			QCOMPARE(int(labels.childNodes().count()), 1);

				//Read back in a project of its own, the way a project is
				//opened: the copy takes what the saved element was given
			QETProject other;
			Diagram *folio = other.addNewDiagram();
			define(folio, QStringLiteral("roundtrip"));
			Element *copy = place(folio, QStringLiteral("roundtrip"));
			QVERIFY(copy);
			QDomElement readable = saved.cloneNode(true).toElement();
			QHash<int, Terminal *> addresses;
			QVERIFY(copy->fromXml(readable, addresses));

			Terminal *copied = named(copy, QStringLiteral("X1:42"));
			QVERIFY(copied);
			QVERIFY(copied->labelIsOverridden());
			QVERIFY(copied->label().m_show_name);
			QCOMPARE(copied->label().m_label_pos, QPointF(2.0, -6.0));
			QCOMPARE(copied->label().m_label_rotation, 90.0);
			QVERIFY(copied->label().m_label_frame);
			QCOMPARE(copied->label().m_name, QStringLiteral("X1:42"));
			QCOMPARE(copied->label().m_label_color, QColor(120, 40, 200, 137));
				//The definition of the symbol still says X1:1
			QCOMPARE(copied->baseName(), QStringLiteral("X1:1"));
			QCOMPARE(copied->definitionLabel().m_name, QStringLiteral("X1:1"));

				//What the project database keeps of this symbol, so a
				//save to .qetdb and back keeps the label too: the values
				//ownValuesXml() writes, and the rows they become
			QDomDocument values;
			const QDomElement own = element->ownValuesXml(values);
			QVERIFY(!own.firstChildElement(QStringLiteral("terminalLabels")).isNull());
			bool in_rows = false;
			for (const projectDataBase::ProjectSetting &row :
				 projectDataBase::elementValueRowsOf(own)) {
				if (row.section.startsWith(QStringLiteral("terminalLabels")))
					in_rows = true;
			}
			QVERIFY(in_rows);
		}

		//The name a copy gives a terminal reaches the row the lists read
		//from, which is written when the terminal's wire is
		void theDatabaseReadsTheNewName()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			define(diagram, QStringLiteral("stored"));
			Element *first = place(diagram, QStringLiteral("stored"));
			Element *second = place(diagram, QStringLiteral("stored"));
			QVERIFY(first && second);
			Terminal *terminal = named(first, QStringLiteral("X1:1"));
			QVERIFY(terminal);
			auto *wire = new Conductor(terminal, named(second, QStringLiteral("X1:2")));
			diagram->addItem(wire);

			QCOMPARE(storedName(project, first, terminal), QStringLiteral("X1:1"));

			TerminalLabel label = terminal->label();
			label.m_name = QStringLiteral("X1:99");
			first->setTerminalLabel(terminal->stableUuid(), label);
			QCOMPARE(storedName(project, first, terminal), QStringLiteral("X1:99"));

			first->removeTerminalLabel(terminal->stableUuid());
			QCOMPARE(storedName(project, first, terminal), QStringLiteral("X1:1"));
		}

		//Taking the values back shows the definition's again, and the
		//saved element holds nothing of the change any more
		void resetTakesTheDefinitionBack()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			define(diagram, QStringLiteral("resetme"));
			Element *element = place(diagram, QStringLiteral("resetme"));
			QVERIFY(element);

			Terminal *terminal = named(element, QStringLiteral("X1:1"));
			QVERIFY(terminal);
			TerminalLabel label = terminal->label();
			label.m_name = QStringLiteral("X1:77");
			label.m_show_name = true;
			element->setTerminalLabel(terminal->stableUuid(), label);
			QVERIFY(terminal->labelIsOverridden());

			element->removeTerminalLabel(terminal->stableUuid());
			QVERIFY(!terminal->labelIsOverridden());
			QCOMPARE(terminal->name(), QStringLiteral("X1:1"));
			QVERIFY(!terminal->label().m_show_name);
			QVERIFY(element->terminalLabels().isEmpty());

			QDomDocument document;
			QHash<Terminal *, int> table;
			const QDomElement saved = element->toXml(document, table);
			QVERIFY(saved.firstChildElement(QStringLiteral("terminalLabels")).isNull());
		}

		//The "Terminals" tab lists every terminal, changes this copy only
		//and puts the change back with one undo step
		void theTabEditsThisCopyOnly()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			define(diagram, QStringLiteral("tabbed"));
			Element *first = place(diagram, QStringLiteral("tabbed"));
			Element *second = place(diagram, QStringLiteral("tabbed"));
			QVERIFY(first && second);

			ElementTerminalsWidget tab(first);
			auto *table = tab.findChild<QTableWidget *>();
			QVERIFY(table);
			QCOMPARE(table->rowCount(), int(first->terminals().size()));
			QCOMPARE(table->columnCount(), 4);

			QLineEdit *edit = nameEdit(&tab, 0);
			QVERIFY(edit);
			edit->setText(QStringLiteral("X1:99"));
			QUndoCommand *undo = tab.associatedUndo();
			QVERIFY(undo);
			diagram->undoStack().push(undo);

			QVERIFY(named(first, QStringLiteral("X1:99")));
			QVERIFY(named(second, QStringLiteral("X1:1")));
			QVERIFY(!tab.associatedUndo());

			QCheckBox *show = qobject_cast<QCheckBox *>(table->cellWidget(0, 0));
			QVERIFY(show);
			show->setChecked(true);
			undo = tab.associatedUndo();
			QVERIFY(undo);
			diagram->undoStack().push(undo);
			QVERIFY(named(first, QStringLiteral("X1:99"))->label().m_show_name);

			QPushButton *reset = qobject_cast<QPushButton *>(table->cellWidget(0, 3));
			QVERIFY(reset);
			reset->click();
			undo = tab.associatedUndo();
			QVERIFY(undo);
			diagram->undoStack().push(undo);
				//The terminal reads its definition's name again
			Terminal *back = named(first, QStringLiteral("X1:1"));
			QVERIFY(back);
			QVERIFY(!back->labelIsOverridden());
			QVERIFY(!back->label().m_show_name);

				//The other copy was never touched
			Terminal *untouched = named(second, QStringLiteral("X1:1"));
			QVERIFY(untouched);
			QVERIFY(!untouched->labelIsOverridden());
		}

		//In the properties panel, where there is no Apply, a name is
		//applied as it is typed and the typing is one undo step
		void thePanelAppliesAsItIsTyped()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			define(diagram, QStringLiteral("lived"));
			Element *element = place(diagram, QStringLiteral("lived"));
			QVERIFY(element);

			ElementTerminalsWidget tab(element);
			tab.setLiveEdit(true);
			QLineEdit *edit = nameEdit(&tab, 0);
			QVERIFY(edit);
				//Adding the folio itself was a step already
			const int before = diagram->undoStack().count();

			edit->setText(QStringLiteral("X1:7"));
			QVERIFY(named(element, QStringLiteral("X1:7")));
			QCOMPARE(diagram->undoStack().count(), before + 1);

			edit->setText(QStringLiteral("X1:77"));
			QCOMPARE(named(element, QStringLiteral("X1:77"))->name(),
					 QStringLiteral("X1:77"));
				//The typing stays one step: the second keystroke merges
				//into the first
			QCOMPARE(diagram->undoStack().count(), before + 1);

				//Another row, right after, is a step of its own: only one
				//burst of typing on one terminal merges
			QLineEdit *other = nameEdit(&tab, 1);
			QVERIFY(other);
			other->setText(QStringLiteral("X2:7"));
			QVERIFY(named(element, QStringLiteral("X2:7")));
			QCOMPARE(diagram->undoStack().count(), before + 2);

				//One undo takes back the other row alone...
			diagram->undoStack().undo();
			QVERIFY(named(element, QStringLiteral("X1:77")));
			QVERIFY(named(element, QStringLiteral("X1:2")));
			QVERIFY(!named(element, QStringLiteral("X1:2"))->labelIsOverridden());

				//...and the next one the typing, back to the definition
			diagram->undoStack().undo();
			QVERIFY(named(element, QStringLiteral("X1:1")));
			QVERIFY(!named(element, QStringLiteral("X1:1"))->labelIsOverridden());
		}

		//An undo from the drawing fills the rows again, and a row the
		//user did not touch cannot put its old value back with the next
		//edit
		void anUndoDoesNotComeBackWithTheNextEdit()
		{
			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			define(diagram, QStringLiteral("undone"));
			Element *element = place(diagram, QStringLiteral("undone"));
			QVERIFY(element);

			ElementTerminalsWidget tab(element);
			tab.setLiveEdit(true);
			QLineEdit *edit = nameEdit(&tab, 0);
			QVERIFY(edit);
			edit->setText(QStringLiteral("X1:99"));
			QVERIFY(named(element, QStringLiteral("X1:99")));

			diagram->undoStack().undo();
			QVERIFY(named(element, QStringLiteral("X1:1")));

				//The row shows what the symbol has again, rather than the
				//name it had before the undo
			QLineEdit *after_undo = nameEdit(&tab, 0);
			QVERIFY(after_undo);
			QCOMPARE(after_undo->text(), QStringLiteral("X1:1"));

				//Ticking the other row changes that row only: the name
				//of the first is not put back
			auto *table = tab.findChild<QTableWidget *>();
			QVERIFY(table);
			QCheckBox *show = qobject_cast<QCheckBox *>(table->cellWidget(1, 0));
			QVERIFY(show);
			show->setChecked(true);

			QVERIFY(named(element, QStringLiteral("X1:1")));
			QVERIFY(!named(element, QStringLiteral("X1:1"))->labelIsOverridden());
			QVERIFY(named(element, QStringLiteral("X1:2"))->label().m_show_name);
		}

		//Format Painter leaves terminal labels untouched by default (setting off),
		//and when opted in transfers styling while preserving each target terminal's
		//name, pairing by index only on copies of the same symbol definition.
		void formatPainterCopiesTerminalLabelsOnlyWhenEnabled()
		{
			const bool prev_setting = ElementTextFormatPattern::copiesTerminalLabels();
			auto restore = qScopeGuard([prev_setting]() {
				ElementTextFormatPattern::setCopiesTerminalLabels(prev_setting);
			});

			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			define(diagram, QStringLiteral("fp_sym"));

			// A different symbol with the same terminal count (2), but reversed orientations (east first, west second)
			{
				QDomDocument def_other;
				QVERIFY(def_other.setContent(QStringLiteral(
					R"(<definition type="element" link_type="simple" width="40" height="40" hotspot_x="20" hotspot_y="20">
<names><name lang="en">fp_other</name></names>
<description><line x1="-10" y1="0" x2="10" y2="0"/>
<terminal x="-10" y="0" orientation="e" name="E1" uuid="00000000-0000-4000-8000-000000000031"/>
<terminal x="10" y="0" orientation="w" name="W1" uuid="00000000-0000-4000-8000-000000000032"/></description></definition>)")));
				QVERIFY(project.embeddedElementCollection()->addElementDefinition(
					QStringLiteral("import"), QStringLiteral("fp_other"), def_other.documentElement()));
			}

			Element *plain_a = place(diagram, QStringLiteral("fp_sym"));
			Element *styled_b = place(diagram, QStringLiteral("fp_sym"));
			Element *other_sym = place(diagram, QStringLiteral("fp_other"));
			QVERIFY(plain_a && styled_b && other_sym);

			// Give styled_b visible red terminal names
			const QFont west_font(QStringLiteral("Sans Serif"), 11, QFont::Bold);
			const QFont east_font(QStringLiteral("Sans Serif"), 9, QFont::Normal, true);
			{
				Terminal *t0 = styled_b->terminals().at(0);
				TerminalLabel l0 = t0->label();
				l0.m_name = QStringLiteral("A1");
				l0.m_show_name = true;
				l0.m_label_font = west_font;
				l0.m_label_color = Qt::red;
				l0.m_label_frame = true;
				l0.m_label_rotation = 90.0;
				l0.m_label_pos = QPointF(-6.0, -4.0);
				styled_b->setTerminalLabel(t0->stableUuid(), l0);

				Terminal *t1 = styled_b->terminals().at(1);
				TerminalLabel l1 = t1->label();
				l1.m_name = QStringLiteral("A2");
				l1.m_show_name = true;
				l1.m_label_font = east_font;
				l1.m_label_color = Qt::darkBlue;
				l1.m_label_pos = QPointF(6.0, 4.0);
				styled_b->setTerminalLabel(t1->stableUuid(), l1);
			}

			// 1) Setting OFF (default): copying from plain_a onto styled_b leaves styled_b's terminal labels alone
			ElementTextFormatPattern::setCopiesTerminalLabels(false);
			QVERIFY(!ElementTextFormatPattern::copiesTerminalLabels());
			{
				const ElementTextFormatPattern pat = ElementTextFormatPattern::fromElement(plain_a);
				QUndoStack stack;
				stack.push(new ApplyElementTextFormatCommand({styled_b}, pat));
				QCOMPARE(styled_b->terminals().at(0)->label().m_show_name, true);
				QCOMPARE(styled_b->terminals().at(0)->label().m_label_color, QColor(Qt::red));
				QCOMPARE(styled_b->terminals().at(0)->label().m_name, QStringLiteral("A1"));
			}

			// 2) Setting ON: copying from styled_b onto plain_a (same symbol) and other_sym (different symbol, same count)
			ElementTextFormatPattern::setCopiesTerminalLabels(true);
			QVERIFY(ElementTextFormatPattern::copiesTerminalLabels());
			{
				const ElementTextFormatPattern pat = ElementTextFormatPattern::fromElement(styled_b);
				QVERIFY(pat.isValid());
				QUndoStack stack;
				stack.push(new ApplyElementTextFormatCommand({plain_a, other_sym}, pat));

				// Same symbol: 1:1 styling applied, original names kept
				const TerminalLabel aw = plain_a->terminals().at(0)->label();
				QCOMPARE(aw.m_name, QStringLiteral("X1:1"));
				QCOMPARE(aw.m_show_name, true);
				QCOMPARE(aw.m_label_font, west_font);
				QCOMPARE(aw.m_label_color, QColor(Qt::red));
				QCOMPARE(aw.m_label_frame, true);
				QCOMPARE(aw.m_label_rotation, 90.0);
				QCOMPARE(aw.m_label_pos, QPointF(-6.0, -4.0));

				const TerminalLabel ae = plain_a->terminals().at(1)->label();
				QCOMPARE(ae.m_name, QStringLiteral("X1:2"));
				QCOMPARE(ae.m_show_name, true);
				QCOMPARE(ae.m_label_font, east_font);
				QCOMPARE(ae.m_label_color, QColor(Qt::darkBlue));
				QCOMPARE(ae.m_label_pos, QPointF(6.0, 4.0));

				// Different symbol with same terminal count: paired by ORIENTATION, not blindly by index!
				Terminal *other_east = named(other_sym, QStringLiteral("E1"));
				Terminal *other_west = named(other_sym, QStringLiteral("W1"));
				QVERIFY(other_east && other_west);
				QCOMPARE(other_east->label().m_label_color, QColor(Qt::darkBlue));
				QCOMPARE(other_east->label().m_label_font, east_font);
				QCOMPARE(other_west->label().m_label_color, QColor(Qt::red));
				QCOMPARE(other_west->label().m_label_font, west_font);

				// Single Undo restores both targets cleanly
				stack.undo();
				QVERIFY(plain_a->terminalLabels().isEmpty());
				QVERIFY(other_sym->terminalLabels().isEmpty());
			}
		}

		// m_label_pos is in symbol-definition coordinates (before rotation/mirror).
		// Comparing definition orientations ensures:
		// 1) A rotated W/E source does NOT copy its (-12, -6) offset onto an unrotated
		//    N/S target even though both terminals point North on the page.
		// 2) A rotated W/E source DOES copy its (-12, -6) offset onto an unrotated copy
		//    of the same W/E symbol, because both terminals face West in the definition.
		void formatPainterRespectsRotationForTerminalLabelPos()
		{
			const bool prev_setting = ElementTextFormatPattern::copiesTerminalLabels();
			auto restore = qScopeGuard([prev_setting]() {
				ElementTextFormatPattern::setCopiesTerminalLabels(prev_setting);
			});
			ElementTextFormatPattern::setCopiesTerminalLabels(true);

			QETProject project;
			Diagram *diagram = project.addNewDiagram();
			define(diagram, QStringLiteral("fp_rot_we"));

			{
				QDomDocument def_ns;
				QVERIFY(def_ns.setContent(QStringLiteral(
					R"(<definition type="element" link_type="simple" width="40" height="40" hotspot_x="20" hotspot_y="20">
<names><name lang="en">fp_rot_ns</name></names>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-10" orientation="n" name="N1" uuid="00000000-0000-4000-8000-000000000041"/>
<terminal x="0" y="10" orientation="s" name="S1" uuid="00000000-0000-4000-8000-000000000042"/></description></definition>)")));
				QVERIFY(project.embeddedElementCollection()->addElementDefinition(
					QStringLiteral("import"), QStringLiteral("fp_rot_ns"), def_ns.documentElement()));
			}

			Element *src_we_rot90 = place(diagram, QStringLiteral("fp_rot_we"));
			Element *dst_we_rot0 = place(diagram, QStringLiteral("fp_rot_we"));
			Element *dst_ns_rot0 = place(diagram, QStringLiteral("fp_rot_ns"));
			QVERIFY(src_we_rot90 && dst_we_rot0 && dst_ns_rot0);

			// Rotate source 90 degrees so its West terminal points North on the page
			src_we_rot90->setRotation(90);
			Terminal *src_t0 = named(src_we_rot90, QStringLiteral("X1:1"));
			QVERIFY(src_t0);
			QCOMPARE(src_t0->definitionOrientation(), Qet::West);
			QCOMPARE(src_t0->orientation(), Qet::North);

			const QPointF custom_pos(-12.0, -6.0);
			TerminalLabel l0 = src_t0->label();
			l0.m_show_name = true;
			l0.m_label_color = Qt::red;
			l0.m_label_pos = custom_pos;
			src_we_rot90->setTerminalLabel(src_t0->stableUuid(), l0);

			const QPointF ns_original_pos = named(dst_ns_rot0, QStringLiteral("N1"))->label().m_label_pos;

			const ElementTextFormatPattern pat = ElementTextFormatPattern::fromElement(src_we_rot90);
			QVERIFY(pat.isValid());
			QUndoStack stack;
			stack.push(new ApplyElementTextFormatCommand({dst_we_rot0, dst_ns_rot0}, pat));

			// Same symbol at different rotation: visibility AND symbol-local position copied
			Terminal *dst_we_t0 = named(dst_we_rot0, QStringLiteral("X1:1"));
			QVERIFY(dst_we_t0);
			QCOMPARE(dst_we_t0->label().m_show_name, true);
			QCOMPARE(dst_we_t0->label().m_label_color, QColor(Qt::red));
			QCOMPARE(dst_we_t0->label().m_label_pos, custom_pos);

			// Different N/S symbol whose N1 matches page orientation (North) but NOT definition orientation (West):
			// visibility & color copied, but symbol-local position must NOT be copied
			Terminal *dst_ns_t0 = named(dst_ns_rot0, QStringLiteral("N1"));
			QVERIFY(dst_ns_t0);
			QCOMPARE(dst_ns_t0->orientation(), Qet::North);
			QCOMPARE(dst_ns_t0->label().m_show_name, true);
			QCOMPARE(dst_ns_t0->label().m_label_color, QColor(Qt::red));
			QCOMPARE(dst_ns_t0->label().m_label_pos, ns_original_pos);
		}
};

QET_APP_TEST_MAIN(tst_terminallabels)
#include "tst_terminallabels.moc"
