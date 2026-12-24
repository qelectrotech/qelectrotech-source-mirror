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
/*
	The label of a symbol is kept twice: as the formula it is made from,
	and as the string that formula gave. Only the formula's copy follows a
	renumbered sheet, so the stored one -- which is what the file and
	every reader which is not the drawing take -- stayed the label the
	sheet had then, while the drawing already showed the new one.
*/
#include "ElementsCollection/elementslocation.h"
#include "ElementsCollection/xmlelementcollection.h"
#include "autoNum/elementautonumschemecommand.h"
#include "autoNum/numerotationcontext.h"
#include "factory/elementfactory.h"
#include "qetapptest.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "qetgraphicsitem/element.h"
#include "qetgraphicsitem/terminal.h"
#include "qetinformation.h"
#include "qetmessagebox.h"
#include "qetproject.h"

#include <QDomDocument>

class tst_storedlabel : public QObject
{
	Q_OBJECT

	// The label of @p element as its information holds it: the copy the
	// file (Element::toXml()) and every reader which is not the drawing
	// take.
	static QString storedLabel(const Element *element)
	{
		return element->elementInformations()
				.value(QETInformation::ELMT_LABEL).toString();
	}

	// The label of @p element as the file writes it: the
	// <elementInformation name="label"> of its <elementInformations>
	static QString savedLabel(Element *element)
	{
		QDomDocument document;
		QHash<Terminal *, int> ids;
		const QDomElement xml = element->toXml(document, ids);
		const QDomElement informations = xml.firstChildElement(
					QStringLiteral("elementInformations"));
		for (QDomElement info = informations.firstChildElement() ;
			 !info.isNull() ; info = info.nextSiblingElement()) {
			if (info.attribute(QStringLiteral("name"))
					== QETInformation::ELMT_LABEL) {
				return info.text();
			}
		}
		return QString();
	}

	// The label of @p element as its label field draws it
	static QString shownLabel(Element *element)
	{
		for (DynamicElementTextItem *text : element->dynamicTextItems())
			if (text->textFrom() == DynamicElementTextItem::ElementInfo
				&& text->infoName() == QLatin1String("label"))
				return text->toPlainText();
		return QString();
	}

	static void settle()
	{
		QApplication::processEvents();
		QApplication::processEvents();
	}

	static QString definitionXml()
	{
		return QStringLiteral(
			R"(<definition type="element" link_type="simple" uuid="%1"
width="40" height="60" hotspot_x="20" hotspot_y="30">
<names><name lang="en">control</name></names>
<kindInformations>
<kindInformation name="type">coil</kindInformation>
</kindInformations>
<description>
<line x1="-20" y1="-30" x2="20" y2="-30"/>
<dynamic_text x="0" y="-46" z="7" text_width="-1" Halignment="AlignLeft"
Valignment="AlignTop" frame="false" rotation="0" keep_visual_rotation="false"
text_from="ElementInfo" uuid="%2" font="Liberation Sans,9,-1,5,50,0,0,0,0,0,Regular">
<info_name>label</info_name>
</dynamic_text>
<terminal x="0" y="30" orientation="s" uuid="%3"/>
</description>
</definition>)")
				.arg(QUuid::createUuid().toString(),
					 QUuid::createUuid().toString(),
					 QUuid::createUuid().toString());
	}

	// A symbol of a project of its own, whose label field draws its
	// information's label
	static Element *symbol(Diagram *diagram)
	{
		QDomDocument definition;
		if (!definition.setContent(definitionXml())) {
			return nullptr;
		}
		if (!diagram->project()->embeddedElementCollection()
				->addElementDefinition(QStringLiteral("import"),
									   QStringLiteral("ctrl"),
									   definition.documentElement())) {
			return nullptr;
		}
		int state = 0;
		Element *element = ElementFactory::Instance()->createElement(
					ElementsLocation(QStringLiteral("embed://import/ctrl.elmt"),
									 diagram->project()),
					nullptr, &state);
		if (state || !element) {
			return nullptr;
		}
		diagram->addItem(element);
		element->setPos(120, 240);
		return element;
	}

	// A numbering scheme whose label carries the page number, given to
	// @p element: it reads "-K1" on the first sheet of @p project
	static bool numberFirstSheet(QETProject &project, Element *element)
	{
		NumerotationContext nc;
		nc.addValue(QStringLiteral("string"), QStringLiteral("-K"));
		nc.addValue(QStringLiteral("idfolio"));
		auto *create = ElementAutoNumSchemeCommand::create(
					&project, QStringLiteral("page numbering"), nc);
		if (!create) {
			return false;
		}
		project.undoStack()->push(create);
		auto *assign = ElementAutoNumSchemeCommand::assign(
					&project, QStringLiteral("page numbering"), {element},
					false);
		if (!assign) {
			return false;
		}
		project.undoStack()->push(assign);
		settle();
		return true;
	}

	// A sheet put before the others moves every sheet after it one number
	// up; returns the sheet added
	static Diagram *sheetBefore(QETProject &project)
	{
		Diagram *added = project.addNewDiagram(0);
		if (added) {
			settle();
		}
		return added;
	}

private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
		QET::QetMessageBox::setNonInteractive(true);
	}

	// The drawing shows the new label as soon as the sheet is renumbered,
	// and so must what the file and the lists read
	void informationFollowsTheRenumberedSheet()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(folio);
		Element *element = symbol(folio);
		QVERIFY(element);
		QVERIFY(numberFirstSheet(project, element));

		QCOMPARE(element->actualLabel(), QStringLiteral("-K1"));
		QCOMPARE(storedLabel(element), QStringLiteral("-K1"));
		QCOMPARE(savedLabel(element), QStringLiteral("-K1"));

		QVERIFY(sheetBefore(project));
		QCOMPARE(project.folioIndex(folio), 1);

		QCOMPARE(element->actualLabel(), QStringLiteral("-K2"));
		QCOMPARE(shownLabel(element), QStringLiteral("-K2"));

		QCOMPARE(storedLabel(element), QStringLiteral("-K2"));
		QCOMPARE(savedLabel(element), QStringLiteral("-K2"));
		QCOMPARE(element->elementData().m_informations
				 .value(QETInformation::ELMT_LABEL).toString(),
				 QStringLiteral("-K2"));
	}

	// A frozen label keeps what its information stores: freezing is what
	// stops setupFormulaConnection() from watching the sheet
	// (@sa DynamicElementTextItem::setupFormulaConnection()), so the
	// information must not start following it either
	void frozenLabelKeepsWhatItStores()
	{
		QETProject project;
		Diagram *folio = project.addNewDiagram();
		QVERIFY(folio);
		Element *element = symbol(folio);
		QVERIFY(element);

		element->freezeLabel(true);
		DiagramContext information = element->elementInformations();
		information.addValue(QETInformation::ELMT_FORMULA,
							 QStringLiteral("%id"));
		element->setElementInformations(information);
		settle();
		QCOMPARE(element->actualLabel(), QStringLiteral("1"));
		QCOMPARE(storedLabel(element), QStringLiteral("1"));

		QVERIFY(sheetBefore(project));
		QCOMPARE(project.folioIndex(folio), 1);

		QCOMPARE(element->actualLabel(), QStringLiteral("2"));
		QCOMPARE(storedLabel(element), QStringLiteral("1"));
	}
};

QET_APP_TEST_MAIN(tst_storedlabel)
#include "tst_storedlabel.moc"
