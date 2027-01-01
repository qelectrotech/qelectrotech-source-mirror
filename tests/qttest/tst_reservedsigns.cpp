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
	QetSettings::refuseReservedSigns(): an ID typed with a space or a sign
	that separates the parts of a full ID is refused. Without the setting it
	is taken, as before.
*/
#include "qetapptest.h"

#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "diagram.h"
#include "factory/elementfactory.h"
#include "qetgraphicsitem/element.h"
#include "qetinformation.h"
#include "qetproject.h"
#include "reservedsigns.h"
#include "ui/elementinfopartwidget.h"
#include "ui/elementinfowidget.h"
#include "ui/macrolabelsdialog.h"
#include "ui/placelabelpartdialog.h"
#include "utils/qetsettings.h"

#include <QDomDocument>
#include <QLineEdit>
#include <QMessageBox>
#include <QTableWidget>
#include <QTimer>
#include <QUuid>

class tst_reservedsigns : public QObject
{
	Q_OBJECT

	QScopedPointer<QETProject> m_owned;
	QETProject *m_project = nullptr;
	Diagram *m_folio = nullptr;

	Element *symbol(Diagram *folio, const QString &link, const QString &label, const QPointF &at)
	{
		auto *collection = m_project->embeddedElementCollection();
		const QString name = QStringLiteral("copied_") + link;
		if (!collection->exist(QStringLiteral("import/%1.elmt").arg(name))) {
			QDomDocument definition;
			definition.setContent(QStringLiteral(
R"(<definition type="element" link_type="%1" width="20" height="40" hotspot_x="10" hotspot_y="20">
<uuid uuid="%2"/><names><name lang="en">Copied</name></names>
<description><line x1="0" y1="-10" x2="0" y2="10"/>
<terminal x="0" y="-20" orientation="n" uuid="%3"/><terminal x="0" y="20" orientation="s" uuid="%4"/>
</description></definition>)")
				.arg(link, QUuid::createUuid().toString(), QUuid::createUuid().toString(),
					 QUuid::createUuid().toString()));
			if (!collection->addElementDefinition(QStringLiteral("import"), name, definition.documentElement()))
				return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
				ElementsLocation(QStringLiteral("embed://import/%1.elmt").arg(name), m_project),
				nullptr, &state);
		if (state || !element) return nullptr;
		folio->addItem(element);
		element->setPos(at);
		DiagramContext info = element->elementInformations();
		info.addValue(QStringLiteral("label"), label);
		info.addValue(QStringLiteral("comment"), QStringLiteral("about ") + label);
		element->setElementInformations(info);
		return element;
	}

		/// Runs @p accept; the messages shown meanwhile are closed
	static QStringList messages(const std::function<void ()> &accept)
	{
		QStringList texts;
		QTimer closer;
		connect(&closer, &QTimer::timeout, &closer, [&texts]() {
			if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
				texts << box->text();
				box->reject();
			}
		});
		closer.start(20);
		accept();
		return texts;
	}

	private slots:
		void initTestCase() {QETProject::setBackupEnabled(false);}
		void init()
		{
			m_owned.reset(new QETProject);
			m_project = m_owned.data();
			m_folio = m_project->addNewDiagram();
			QetSettings::setRefuseReservedSigns(true);
		}
		void cleanup()
		{
			QetSettings::setRefuseReservedSigns(false);
			m_folio = nullptr;
			m_owned.reset();
		}

		void theSigns_data()
		{
			QTest::addColumn<QString>("id");
			QTest::addColumn<bool>("terminal");
			QTest::addColumn<QString>("sign");
			for (const char *sign : {"#", "=", "+", "-", "^", "/", ":", "~", ".", "@", " "})
				QTest::newRow(sign) << QStringLiteral("K1%1A").arg(QLatin1String(sign)) << false << QString::fromLatin1(sign);
			QTest::newRow("K1") << "K1" << false << "";
			QTest::newRow("sign before it") << "-K1" << false << "";
			QTest::newRow("letters of any language") << QStringLiteral("K\u00c4_1") << false << "";
			QTest::newRow("terminal") << "X1:3" << true << "";
			QTest::newRow("terminal, signed") << "-X1:PE" << true << "";
			QTest::newRow("terminal with two") << "X1:3:1" << true << ":";
			QTest::newRow("terminal, plus") << "X1:+3" << true << "+";
			QTest::newRow("empty") << "" << false << "";
		}

		void theSigns()
		{
			QFETCH(QString, id);
			QFETCH(bool, terminal);
			QFETCH(QString, sign);
			QCOMPARE(ReservedSigns::in(id, terminal), sign);
			QCOMPARE(ReservedSigns::refusal(id, terminal).isEmpty(), sign.isEmpty());
			QetSettings::setRefuseReservedSigns(false);
			QVERIFY(ReservedSigns::refusal(id, terminal).isEmpty());
		}

		void refusedWhilePlacing()
		{
			Element *relay = symbol(m_folio, "simple", QString(), {100, 100});
			PlaceLabelPartDialog dialog(relay);
			dialog.setLabel("K1+A");
			QStringList said = messages([&dialog]() {dialog.accept();});
			QCOMPARE(said.size(), 1);
			QVERIFY2(said.first().contains("K1+A"), qPrintable(said.first()));
			QCOMPARE(dialog.result(), int(QDialog::Rejected));
			QCOMPARE(dialog.label(), QStringLiteral("K1+A"));
			dialog.setLabel("K1");
			QVERIFY(messages([&dialog]() {dialog.accept();}).isEmpty());
			QCOMPARE(dialog.result(), int(QDialog::Accepted));

			Element *terminal = symbol(m_folio, "terminal", QString(), {200, 100});
			PlaceLabelPartDialog strip(terminal);
			strip.setLabel("X1:4");
			QVERIFY(messages([&strip]() {strip.accept();}).isEmpty());
			QCOMPARE(strip.result(), int(QDialog::Accepted));

			QetSettings::setRefuseReservedSigns(false);
			PlaceLabelPartDialog free(relay);
			free.setLabel("K1+A");
			QVERIFY(messages([&free]() {free.accept();}).isEmpty());
			QCOMPARE(free.result(), int(QDialog::Accepted));
		}

			/// The label a macro holds is taken as it is
		void refusedInTheMacroWindow()
		{
			MacroLabels::Field field;
			field.kind = MacroLabels::Field::Label;
			field.saved = field.value = QStringLiteral("K1.1");
			MacroLabelsDialog dialog({field});
			auto *table = dialog.findChild<QTableWidget *>(QStringLiteral("macroLabels"));
			QVERIFY(table);
			table->item(0, 2)->setText("K1/2");
			QCOMPARE(messages([&dialog]() {dialog.accept();}).size(), 1);
			QCOMPARE(dialog.result(), int(QDialog::Rejected));
			QVERIFY(messages([&dialog]() {dialog.acceptAll();}).isEmpty());
			QCOMPARE(dialog.result(), int(QDialog::Accepted));
		}

			/// A terminal by its symbol, not by a colon; a contact names the
			/// device of another place
		void kindsInTheMacroWindow()
		{
			QDomDocument macro;
			macro.setContent(QStringLiteral(
				"<qetmak><collection>"
				"<element path='import/t.elmt'><definition link_type='terminal'/></element>"
				"<element path='import/c.elmt'><definition link_type='slave'/></element>"
				"<element path='import/k.elmt'><definition link_type='simple'/></element></collection>"
				"<diagram_content><diagram><elements>"
				"<element type='embed://import/t.elmt'><elementInformations><elementInformation name='label'>?</elementInformation></elementInformations></element>"
				"<element type='embed://import/c.elmt'><elementInformations><elementInformation name='label'>+CP1-K1</elementInformation></elementInformations></element>"
				"<element type='embed://import/k.elmt'><elementInformations><elementInformation name='label'>K7</elementInformation></elementInformations></element>"
				"</elements></diagram></diagram_content></qetmak>"));
			const auto fields = MacroLabels::fields(macro.documentElement());
			QCOMPARE(fields.size(), 3);
			MacroLabelsDialog dialog(fields);
			auto *table = dialog.findChild<QTableWidget *>(QStringLiteral("macroLabels"));
			QVERIFY(table);
			table->item(2, 2)->setText("K7:1");
			QCOMPARE(messages([&dialog]() {dialog.accept();}).size(), 1);
			table->item(2, 2)->setText("K8");
			table->item(0, 2)->setText("X1:3");
			table->item(1, 2)->setText("+CP1-K2");
			QVERIFY(messages([&dialog]() {dialog.accept();}).isEmpty());
			QCOMPARE(dialog.result(), int(QDialog::Accepted));
		}

			/// The common label of a button and its lamp is an ID as well
		void notTakenForSeveral()
		{
			const QList<Element *> both {symbol(m_folio, "simple", "S1", {100, 100}),
										 symbol(m_folio, "simple", "S1", {200, 100})};
			ElementInfoWidget widget(both);
			ElementInfoPartWidget *part = nullptr;
			for (auto *candidate : widget.findChildren<ElementInfoPartWidget *>())
				if (candidate->key() == QETInformation::ELMT_LABEL) part = candidate;
			QVERIFY(part && part->hasAcceptableInput());
			part->setText("S1+A");
			QVERIFY(!part->hasAcceptableInput());
			part->setText("S2");
			QVERIFY(part->hasAcceptableInput());
		}

			/// The properties do not take it; one the project has already stays
		void notTakenInTheProperties()
		{
			Element *relay = symbol(m_folio, "simple", "K1", {100, 100});
			Element *old = symbol(m_folio, "simple", "P+", {200, 100});
			for (Element *element : {relay, old}) {
				ElementInfoWidget widget(element);
				ElementInfoPartWidget *part = nullptr, *comment = nullptr;
				for (auto *candidate : widget.findChildren<ElementInfoPartWidget *>()) {
					if (candidate->key() == QETInformation::ELMT_LABEL) part = candidate;
					if (candidate->key() == QETInformation::ELMT_COMMENT) comment = candidate;
				}
				QVERIFY(part && comment);
				QVERIFY(part->hasAcceptableInput());
				const QString before = part->text();
				comment->setText("changed");
				part->setText(QStringLiteral("K 2"));
				QVERIFY(!part->hasAcceptableInput());
				widget.apply();
				QCOMPARE(element->actualLabel(), before);
				QCOMPARE(element->elementInformations().value("comment").toString(), QStringLiteral("changed"));
				part->setText("K2");
				widget.apply();
				QCOMPARE(element->actualLabel(), QStringLiteral("K2"));
			}
		}
};

QET_APP_TEST_MAIN(tst_reservedsigns)
#include "tst_reservedsigns.moc"
