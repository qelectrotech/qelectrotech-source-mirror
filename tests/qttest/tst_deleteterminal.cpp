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
#include "qetapptest.h"

#include "TerminalStrip/physicalterminal.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/terminalstripbridge.h"
#include "diagram.h"
#include "diagramcontent.h"
#include "factory/elementfactory.h"
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminalelement.h"
#include "qetproject.h"
#include "TerminalStrip/UndoCommand/groupterminalscommand.h"
#include "undocommand/deleteqgraphicsitemcommand.h"

#include <QDomDocument>
#include <QtTest>

/**
	Deleting the symbol of a terminal which a bridge of its terminal
	block joins: the bridge loses it -- the count of the bridge goes
	down -- and one bridge left with a single terminal is no bridge any
	more. The undo brings both back the way they were. A terminal held
	by a level of a multi-level terminal is left to the terminal strip
	editor, as it always was.
*/
class tst_deleteterminal : public QObject
{
	Q_OBJECT

	/// A terminal symbol of its own on @p diagram, named @p label
	static Element *terminal(Diagram *diagram, const QString &label)
	{
		auto *collection = diagram->project()->embeddedElementCollection();
		if (!collection->exist(QStringLiteral("import/terminal.elmt"))) {
			QDomDocument definition;
			if (!definition.setContent(QString(
					R"(<definition type="element" link_type="terminal" uuid="%1" width="20" height="40" hotspot_x="10" hotspot_y="20">
<names><name lang="en">Test terminal</name></names>
<kindInformations><kindInformation name="type">generic</kindInformation><kindInformation name="function">generic</kindInformation></kindInformations>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" uuid="%2"/><terminal x="0" y="20" orientation="s" uuid="%3"/>
</description></definition>)")
					.arg(QUuid::createUuid().toString(), QUuid::createUuid().toString(),
						 QUuid::createUuid().toString())))
				return nullptr;
			if (!collection->addElementDefinition(QStringLiteral("import"), QStringLiteral("terminal"),
												  definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
			ElementsLocation(QStringLiteral("embed://import/terminal.elmt"), diagram->project()),
			nullptr, &state);
		if (state || !element) return nullptr;
		diagram->addItem(element);
		static int position_ = 0;
		element->setPos(100 + 80 * position_++, 150);
		auto info = element->elementInformations();
		info.addValue(QStringLiteral("label"), label);
		info.remove(QStringLiteral("formula"));
		element->setElementInformations(info);
		return element;
	}

	/// The strip @p name with the @p count terminal symbols of @p
	/// diagram in it, named "X1:1" and on
	static TerminalStrip *stripWith(Diagram *diagram, const QString &name, int count)
	{
		auto *strip_ = diagram->project()->newTerminalStrip(QString(), QString(), name);
		for (int i = 0 ; i < count ; ++i) {
			Element *symbol_ = terminal(diagram, name + QStringLiteral(":%1").arg(i + 1));
			if (!symbol_ || !strip_->addTerminal(symbol_)) {
				return nullptr;
			}
		}
		return strip_;
	}

	/// The bridges of @p strip as "label / label" of each member, one
	/// line per bridge, sorted
	static QStringList bridgeLabels(TerminalStrip *strip)
	{
		QStringList named_;
		QSet<QUuid> seen_;
		for (const auto &real_ : strip->realTerminals()) {
			const auto bridge_ = strip->isBridged(real_);
			if (bridge_ && !seen_.contains(bridge_->uuid())) {
				seen_.insert(bridge_->uuid());
				QStringList members_;
				for (const auto &member_ : bridge_->realTerminals()) {
					members_ << (member_ ? member_->label() : QStringLiteral("?"));
				}
				named_ << members_.join(QStringLiteral(" / "));
			}
		}
		named_.sort();
		return named_;
	}

	/// Delete the symbol of @p element and say whether the command
	/// kept the bridges of its strip the way the test expects
	static void deleteSymbol(Diagram *diagram, Element *element)
	{
		diagram->clearSelection();
		element->setSelected(true);
		DiagramContent content(diagram, true);
		diagram->undoStack().push(new DeleteQGraphicsItemCommand(diagram, content));
	}

  private slots:
	void initTestCase() { QETProject::setBackupEnabled(false); }

		//A terminal a bridge joins can be deleted: the bridge loses it
		//and the undo brings both back
	void aBridgedTerminalCanBeDeleted()
	{
		QETProject project;
		Diagram *diagram_ = project.addNewDiagram();
		auto *strip_ = stripWith(diagram_, QStringLiteral("X1"), 3);
		QVERIFY(strip_);

		const auto physicals_ = strip_->physicalTerminal();
		QCOMPARE(physicals_.size(), 3);
		QVector<QSharedPointer<RealTerminal>> over_;
		for (const auto &physical_ : physicals_) {
			over_ << physical_->realTerminals().constFirst();
		}
		QVERIFY(strip_->setBridge(over_));
		QCOMPARE(bridgeLabels(strip_), QStringList{QStringLiteral("X1:1 / X1:2 / X1:3")});

		Element *middle_ = nullptr;
		for (Element *element_ : diagram_->elements()) {
			if (element_->elementInformations().value(QStringLiteral("label")).toString()
				== QStringLiteral("X1:2")) {
				middle_ = element_;
			}
		}
		QVERIFY(middle_);
		deleteSymbol(diagram_, middle_);

			//The terminal leaves the block, and the count of the
			//bridge goes down
		QCOMPARE(strip_->realTerminals().count(), 2);
		QCOMPARE(bridgeLabels(strip_), QStringList{QStringLiteral("X1:1 / X1:3")});

		diagram_->undoStack().undo();
		QCOMPARE(strip_->realTerminals().count(), 3);
		QCOMPARE(bridgeLabels(strip_), QStringList{QStringLiteral("X1:1 / X1:2 / X1:3")});
	}

		//A bridge left with a single terminal is no bridge any more
	void aBridgeLeftWithOneTerminalGoes()
	{
		QETProject project;
		Diagram *diagram_ = project.addNewDiagram();
		auto *strip_ = stripWith(diagram_, QStringLiteral("X1"), 2);
		QVERIFY(strip_);

		const auto physicals_ = strip_->physicalTerminal();
		QVector<QSharedPointer<RealTerminal>> over_;
		for (const auto &physical_ : physicals_) {
			over_ << physical_->realTerminals().constFirst();
		}
		QVERIFY(strip_->setBridge(over_));

		Element *first_ = nullptr;
		for (Element *element_ : diagram_->elements()) {
			if (element_->elementInformations().value(QStringLiteral("label")).toString()
				== QStringLiteral("X1:1")) {
				first_ = element_;
			}
		}
		QVERIFY(first_);
		deleteSymbol(diagram_, first_);
		QVERIFY(!strip_->hasBridges());
		QCOMPARE(strip_->realTerminals().count(), 1);

		diagram_->undoStack().undo();
		QCOMPARE(strip_->realTerminals().count(), 2);
		QCOMPARE(bridgeLabels(strip_), QStringList{QStringLiteral("X1:1 / X1:2")});
	}

		//A terminal without a bridge leaves its terminal block too,
		//and the undo puts it back in its place
	void aTerminalLeavesItsBlockWhenDeleted()
	{
		QETProject project;
		Diagram *diagram_ = project.addNewDiagram();
		auto *strip_ = stripWith(diagram_, QStringLiteral("X1"), 3);
		QVERIFY(strip_);
		QCOMPARE(strip_->realTerminals().count(), 3);

		Element *middle_ = nullptr;
		for (Element *element_ : diagram_->elements()) {
			if (element_->elementInformations().value(QStringLiteral("label")).toString()
				== QStringLiteral("X1:2")) {
				middle_ = element_;
			}
		}
		QVERIFY(middle_);
		deleteSymbol(diagram_, middle_);
		QCOMPARE(strip_->realTerminals().count(), 2);

		diagram_->undoStack().undo();
		QCOMPARE(strip_->realTerminals().count(), 3);
		const auto physicals_ = strip_->physicalTerminal();
		QCOMPARE(physicals_.size(), 3);
		QCOMPARE(physicals_.at(1)->realTerminals().constFirst()->label(), QStringLiteral("X1:2"));
	}

		//A level of a multi-level terminal leaves its block when its
		//symbol is deleted -- the other levels stay, in their place
	void aLevelLeavesTheBlockWhenItsSymbolIsDeleted()
	{
		QETProject project;
		Diagram *diagram_ = project.addNewDiagram();
		auto *strip_ = stripWith(diagram_, QStringLiteral("X1"), 3);
		QVERIFY(strip_);

		const auto physicals_ = strip_->physicalTerminal();
		QCOMPARE(physicals_.size(), 3);
		const auto receiver_ = physicals_.constFirst();
		QVector<QSharedPointer<RealTerminal>> to_group_;
		to_group_ << physicals_.at(1)->realTerminals().constFirst()
				  << physicals_.at(2)->realTerminals().constFirst();
		diagram_->undoStack().push(new GroupTerminalsCommand(strip_, receiver_, to_group_));
		QCOMPARE(strip_->physicalTerminalCount(), 1);
		const auto block_ = strip_->physicalTerminal().constFirst();
		QCOMPARE(block_->realTerminalCount(), 3);

		Element *middle_ = nullptr;
		for (Element *element_ : diagram_->elements()) {
			if (element_->elementInformations().value(QStringLiteral("label")).toString()
				== QStringLiteral("X1:2")) {
				middle_ = element_;
			}
		}
		QVERIFY(middle_);
		deleteSymbol(diagram_, middle_);

			//The level goes, the block keeps the other two
		QCOMPARE(strip_->realTerminals().count(), 2);
		QCOMPARE(block_->realTerminalCount(), 2);

		diagram_->undoStack().undo();
		QCOMPARE(block_->realTerminalCount(), 3);
		QStringList levels_;
		for (const auto &level_ : block_->realTerminals()) {
			levels_ << (level_ ? level_->label() : QStringLiteral("?"));
		}
		QCOMPARE(levels_, QStringList({QStringLiteral("X1:1"), QStringLiteral("X1:2"),
									   QStringLiteral("X1:3")}));
	}

		//Every level of a terminal at once: the block leaves the strip
		//and the undo brings it back with all of its levels
	void allLevelsOfATerminalCanBeDeleted()
	{
		QETProject project;
		Diagram *diagram_ = project.addNewDiagram();
		auto *strip_ = stripWith(diagram_, QStringLiteral("X1"), 3);
		QVERIFY(strip_);

		const auto physicals_ = strip_->physicalTerminal();
		QCOMPARE(physicals_.size(), 3);
		const auto receiver_ = physicals_.constFirst();
		QVector<QSharedPointer<RealTerminal>> to_group_;
		to_group_ << physicals_.at(1)->realTerminals().constFirst()
				  << physicals_.at(2)->realTerminals().constFirst();
		diagram_->undoStack().push(new GroupTerminalsCommand(strip_, receiver_, to_group_));
		QCOMPARE(strip_->physicalTerminalCount(), 1);
		const auto block_ = strip_->physicalTerminal().constFirst();

		QList<Element *> symbols_;
		for (Element *element_ : diagram_->elements()) {
			const auto label_ = element_->elementInformations().value(QStringLiteral("label")).toString();
			if (label_.startsWith(QStringLiteral("X1:"))) {
				symbols_ << element_;
			}
		}
		QCOMPARE(symbols_.size(), 3);
		diagram_->clearSelection();
		for (Element *symbol_ : symbols_) {
			symbol_->setSelected(true);
		}
		DiagramContent content(diagram_, true);
		diagram_->undoStack().push(new DeleteQGraphicsItemCommand(diagram_, content));

		QCOMPARE(strip_->physicalTerminalCount(), 0);

		diagram_->undoStack().undo();
		QCOMPARE(strip_->physicalTerminalCount(), 1);
		QCOMPARE(block_->realTerminalCount(), 3);
	}

		//A terminal held by a level of a multi-level terminal is left
		//to the terminal strip editor, as it always was
	void aMultiLevelTerminalStillHoldsTheDeletionBack()
	{
		QETProject project;
		Diagram *diagram_ = project.addNewDiagram();
		auto *strip_ = stripWith(diagram_, QStringLiteral("X1"), 0);
		QVERIFY(strip_);

		Element *one_ = terminal(diagram_, QStringLiteral("X1:1"));
		Element *two_ = terminal(diagram_, QStringLiteral("X1:2"));
		QVERIFY(one_ && two_);
		auto *one_terminal_ = qobject_cast<TerminalElement *>(one_);
		auto *two_terminal_ = qobject_cast<TerminalElement *>(two_);
		QVERIFY(one_terminal_ && two_terminal_);
		strip_->addAndGroupTerminals({{one_terminal_->realTerminal(),
									   two_terminal_->realTerminal()}});
		QCOMPARE(strip_->physicalTerminalCount(), 1);

		one_->setSelected(true);
		DiagramContent content(diagram_, true);
		QVERIFY(DeleteQGraphicsItemCommand::hasMultiLevelTerminal(content));
		QVERIFY(DeleteQGraphicsItemCommand::hasNonDeletableTerminal(content));
	}
};

QET_APP_TEST_MAIN(tst_deleteterminal)
#include "tst_deleteterminal.moc"
