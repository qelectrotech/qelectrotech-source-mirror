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
#include "qetapptest.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/element.h"
#include "diagram.h"
#include "properties/elementdata.h"
#include "qetgraphicsitem/elementtextitemgroup.h"
#include "diagramcontext.h"
#include "qetinformation.h"
#include "qetproject.h"
#include "qetresult.h"
#include "ui/compositetexteditdialog.h"
#include "ui/dynamicelementtextmodel.h"

#include <QComboBox>
#include <QStandardItem>
#include <QTemporaryDir>

/**
	A terminal symbol shows the terminal strip it is assigned to in the
	terminal strip editor (issue #2046): %{terminal_strip},
	%{terminal_strip_installation} and %{terminal_strip_location}, in a
	composite text and as the information of a text. Display only, and it
	follows the strip: renamed, joined, left.
*/
class tst_terminalstriptext : public QObject
{
	Q_OBJECT

	static DynamicElementTextItem *addComposite(Element *e, const QString &text)
	{
		auto *deti = new DynamicElementTextItem(e);
		e->addDynamicTextItem(deti);
		deti->setCompositeText(text);
		deti->setTextFrom(DynamicElementTextItem::CompositeText);
		return deti;
	}

	static DynamicElementTextItem *addInfo(Element *e, const QString &info)
	{
		auto *deti = new DynamicElementTextItem(e);
		e->addDynamicTextItem(deti);
		deti->setInfoName(info);
		deti->setTextFrom(DynamicElementTextItem::ElementInfo);
		return deti;
	}

		/// A placed terminal symbol of @a strip
	static Element *terminalOf(TerminalStrip *strip)
	{
		for (const QSharedPointer<RealTerminal> &real_t : strip->realTerminals()) {
			if (real_t && real_t->element() && real_t->element()->diagram())
				return real_t->element();
		}
		return nullptr;
	}

private slots:
	void textShowsAndFollowsTheStrip()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		QCOMPARE(project.state(), QETProject::Ok);
		QVERIFY(!project.terminalStrip().isEmpty());
		TerminalStrip *strip = project.terminalStrip().first();
		strip->setName(QStringLiteral("100X2"));
		strip->setInstallation(QStringLiteral("PLANT1"));
		strip->setLocation(QStringLiteral("CAB1"));

		Element *e = terminalOf(strip);
		QVERIFY2(e, "a placed terminal symbol in the first strip");

		DynamicElementTextItem *name = addInfo(e, QETInformation::ELMT_TERMINAL_STRIP);
		DynamicElementTextItem *installation = addInfo(e, QETInformation::ELMT_TERMINAL_STRIP_INSTALLATION);
		DynamicElementTextItem *location = addInfo(e, QETInformation::ELMT_TERMINAL_STRIP_LOCATION);
		DynamicElementTextItem *composite = addComposite(
				e, QStringLiteral("=%{terminal_strip_installation}+%{terminal_strip_location}-%{terminal_strip}"));

		QCOMPARE(name->toPlainText(), QStringLiteral("100X2"));
		QCOMPARE(installation->toPlainText(), QStringLiteral("PLANT1"));
		QCOMPARE(location->toPlainText(), QStringLiteral("CAB1"));
		QCOMPARE(composite->toPlainText(), QStringLiteral("=PLANT1+CAB1-100X2"));

			//Renamed in the terminal strip editor
		strip->setName(QStringLiteral("100X3"));
		strip->setLocation(QStringLiteral("CAB2"));
		QCOMPARE(name->toPlainText(), QStringLiteral("100X3"));
		QCOMPARE(location->toPlainText(), QStringLiteral("CAB2"));
		QCOMPARE(composite->toPlainText(), QStringLiteral("=PLANT1+CAB2-100X3"));

			//Display only: the element stores nothing for it
		for (const QString &key : QETInformation::terminalStripInfoKeys())
			QVERIFY(!e->elementInformations().keys().contains(key));

			//Leaves the strip: nothing to show, and the old strip's
			//changes no longer reach it
		QVERIFY(strip->removeTerminal(e));
		QVERIFY(name->toPlainText().isEmpty());
		QCOMPARE(composite->toPlainText(), QStringLiteral("=+-"));

			//Joins another strip: shows that one
		auto *other = new TerminalStrip(QStringLiteral("PLANT2"), QStringLiteral("CAB9"),
										QStringLiteral("XA"), &project);
		QVERIFY(project.addTerminalStrip(other));
		QVERIFY(other->addTerminal(e));
		QCOMPARE(name->toPlainText(), QStringLiteral("XA"));
		QCOMPARE(composite->toPlainText(), QStringLiteral("=PLANT2+CAB9-XA"));
		strip->setName(QStringLiteral("OLD"));
		QCOMPARE(name->toPlainText(), QStringLiteral("XA"));
		other->setName(QStringLiteral("XB"));
		QCOMPARE(name->toPlainText(), QStringLiteral("XB"));
	}

		/// The composite text of a placed symbol is changed, as the text
		/// properties do: the new text is shown with its values at once
	void aChangedCompositeTextShowsTheStrip()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		QCOMPARE(project.state(), QETProject::Ok);
		TerminalStrip *strip = project.terminalStrip().value(0);
		QVERIFY(strip);
		strip->setName(QStringLiteral("100X8"));
		Element *e = terminalOf(strip);
		QVERIFY(e);
		DynamicElementTextItem *composite = addComposite(e, QStringLiteral("old"));
		QCOMPARE(composite->toPlainText(), QStringLiteral("old"));
		composite->setCompositeText(QStringLiteral("-%{terminal_strip}"));
		QCOMPARE(composite->toPlainText(), QStringLiteral("-100X8"));
	}

		/// Saved and opened again: the strips are read before most folios
		/// are built (lazy folios, 3 of the fixture's 4), and the text of a
		/// symbol built later still shows its strip
	void shownAfterReopening()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("strip_text.qet"));
		QString terminal_uuid;
		{
			QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
			QCOMPARE(project.state(), QETProject::Ok);
			TerminalStrip *strip = project.terminalStrip().value(0);
			QVERIFY(strip);
			strip->setName(QStringLiteral("100X7"));
			Element *e = terminalOf(strip);
			QVERIFY(e);
			terminal_uuid = e->uuid().toString();
			addComposite(e, QStringLiteral("-%{terminal_strip}"));
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		QETProject again(path);
		QCOMPARE(again.state(), QETProject::Ok);
		Element *e = nullptr;
		for (Diagram *d : again.diagrams())
			for (Element *x : d->elements())
				if (x->uuid().toString() == terminal_uuid)
					e = x;
		QVERIFY(e);
		bool found = false;
		for (DynamicElementTextItem *deti : e->dynamicTextItems()) {
			if (deti->compositeText() == QStringLiteral("-%{terminal_strip}")) {
				QCOMPARE(deti->toPlainText(), QStringLiteral("-100X7"));
				found = true;
			}
		}
		QVERIFY2(found, "the composite text is saved");
	}

	void groupedTextFollowsTheStrip()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		QCOMPARE(project.state(), QETProject::Ok);
		TerminalStrip *strip = project.terminalStrip().value(0);
		QVERIFY(strip);
		Element *e = terminalOf(strip);
		QVERIFY(e);

		DynamicElementTextItem *name = addInfo(e, QETInformation::ELMT_TERMINAL_STRIP);
		ElementTextItemGroup *group = e->addTextGroup(QStringLiteral("g"));
		e->addTextToGroup(name, group);
		strip->setName(QStringLiteral("XG1"));
		QCOMPARE(name->toPlainText(), QStringLiteral("XG1"));
	}

		/// A symbol that already stores an information of one of these
		/// names (a custom property) keeps showing its own value: old
		/// projects look unchanged
	void storedPropertyWins()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		QCOMPARE(project.state(), QETProject::Ok);
		Element *terminal = terminalOf(project.terminalStrip().value(0));
		QVERIFY(terminal);
		Element *other = nullptr;
		for (Diagram *d : project.diagrams())
			for (Element *e : d->elements())
				if (!other && e->elementData().m_type == ElementData::Simple)
					other = e;
		QVERIFY(other);

		for (Element *e : {terminal, other}) {
			DiagramContext dc = e->elementInformations();
			dc.addValue(QETInformation::ELMT_TERMINAL_STRIP, QStringLiteral("MINE"));
			e->setElementInformations(dc);
			DynamicElementTextItem *info = addInfo(e, QETInformation::ELMT_TERMINAL_STRIP);
			DynamicElementTextItem *composite = addComposite(e, QStringLiteral("<%{terminal_strip}>"));
			QCOMPARE(e->infoForDisplay(QETInformation::ELMT_TERMINAL_STRIP), QStringLiteral("MINE"));
			QCOMPARE(info->toPlainText(), QStringLiteral("MINE"));
			QCOMPARE(composite->toPlainText(), QStringLiteral("<MINE>"));
		}
			//The strip changing does not overwrite it
		project.terminalStrip().value(0)->setName(QStringLiteral("XZ"));
		QCOMPARE(terminal->infoForDisplay(QETInformation::ELMT_TERMINAL_STRIP), QStringLiteral("MINE"));
	}

		/// Any other symbol, and a terminal in no strip, show nothing
	void emptyOutsideAStrip()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		QCOMPARE(project.state(), QETProject::Ok);
		for (Diagram *d : project.diagrams()) {
			for (Element *e : d->elements()) {
				if (e->elementData().m_type == ElementData::Terminal)
					continue;
				for (const QString &key : QETInformation::terminalStripInfoKeys())
					QVERIFY(e->infoForDisplay(key).isEmpty());
				return;
			}
		}
		QFAIL("no non-terminal symbol in the fixture");
	}

	void compositeDialogOffersThem()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		QCOMPARE(project.state(), QETProject::Ok);
		Element *e = terminalOf(project.terminalStrip().value(0));
		QVERIFY(e);
		CompositeTextEditDialog dialog(addComposite(e, QString()));
		auto *combo = dialog.findChild<QComboBox *>(QStringLiteral("m_info_cb"));
		QVERIFY(combo);
		QStringList vars;
		for (int i = 0 ; i < combo->count() ; ++i)
			vars << combo->itemData(i).toString();
		for (const QString &key : QETInformation::terminalStripInfoKeys())
			QVERIFY2(vars.contains(QETInformation::infoToVar(key)), qPrintable(key));
			//Still all the wire ones before them
		QVERIFY(vars.contains(QStringLiteral("%{conductor_text_1}")));
	}

		/// The source list of a text in the selection properties panel
	void selectionPanelOffersThem()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		QCOMPARE(project.state(), QETProject::Ok);
		Element *e = terminalOf(project.terminalStrip().value(0));
		QVERIFY(e);
		DynamicElementTextItem *deti = addInfo(e, QETInformation::ELMT_TERMINAL_STRIP);

		DynamicElementTextModel model(e);
		QStandardItem *row = model.itemFromIndex(model.indexFromText(deti));
		QVERIFY(row);
		QStandardItem *info_cell = nullptr;
		for (int r = 0; r < row->rowCount(); ++r)
			if (QStandardItem *c = row->child(r, 1))
				if (c->data(Qt::UserRole + 1).toInt() == DynamicElementTextModel::infoText)
					info_cell = c;
		QVERIFY(info_cell);
		QCOMPARE(info_cell->data(Qt::DisplayRole).toString(),
				 QETInformation::translatedInfoKey(QETInformation::ELMT_TERMINAL_STRIP));

		QWidget parent;
		DynamicTextItemDelegate delegate;
		std::unique_ptr<QWidget> editor(delegate.createEditor(
					&parent, QStyleOptionViewItem(), info_cell->index()));
		auto *combo = qobject_cast<QComboBox *>(editor.get());
		QVERIFY(combo);
		for (const QString &key : QETInformation::terminalStripInfoKeys()) {
			const int index = combo->findData(key);
			QVERIFY2(index >= 0, qPrintable(key));
			QCOMPARE(combo->itemText(index), QETInformation::translatedInfoKey(key));
		}
	}

	void offeredWithTranslatedNames()
	{
		for (const QString &key : QETInformation::terminalStripInfoKeys()) {
			QVERIFY(!QETInformation::translatedInfoKey(key).isEmpty());
			QVERIFY(QETInformation::usesTerminalStripInfo(QETInformation::infoToVar(key)));
		}
		QVERIFY(!QETInformation::usesTerminalStripInfo(QStringLiteral("%{terminal_number}")));
	}
};

QET_APP_TEST_MAIN(tst_terminalstriptext)
#include "tst_terminalstriptext.moc"
