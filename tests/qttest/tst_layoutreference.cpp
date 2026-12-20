// SPDX-License-Identifier: GPL-2.0-or-later
#include "qetapptest.h"
#include "ElementsCollection/elementslocation.h"
#include "editor/ui/elementpropertieseditorwidget.h"
#include "factory/elementpicturefactory.h"
#include "properties/elementdata.h"
#include "qetapp.h"

#include <QCheckBox>
#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QSvgRenderer>

/**
	The picture of a device for a cabinet layout, carried by its symbol
	(ElementData::m_layout_reference, saved as <layoutReference> in the
	.elmt), and its picker in the symbol editor. Part 1 of the cabinet
	layout view of pull request #1400.
*/
class tst_layoutreference : public QObject
{
	Q_OBJECT

		//@p ref written into a symbol definition, the definition saved to
		//text and read back
	static ElementData roundTrip(const ElementData::ReferenceData &ref, bool *parsed = nullptr)
	{
		QDomDocument document;
		QDomElement definition = document.createElement(QStringLiteral("definition"));
		definition.setAttribute(QStringLiteral("type"), QStringLiteral("element"));
		document.appendChild(definition);
		definition.appendChild(ElementData::referenceDataToXml(
								   document, ref, QStringLiteral("layoutReference")));

		QDomDocument reread;
		const bool ok = bool(reread.setContent(document.toString()));
		if (parsed)
			*parsed = ok;
		ElementData data;
		data.fromXml(reread.documentElement());
		return data;
	}

	static ElementData::ReferenceData svgReference(const QByteArray &svg)
	{
		ElementData::ReferenceData ref;
		ref.source = QStringLiteral("direct");
		ref.format = QStringLiteral("svg");
		ref.data = svg;
		return ref;
	}

		//A symbol of one line in the user's collection
	static ElementsLocation customSymbol()
	{
		const QString dir = QETApp::customElementsDirN();
		QDir().mkpath(dir);
		QFile file(dir + QStringLiteral("/tst_layout.elmt"));
		if (!file.open(QIODevice::WriteOnly))
			return ElementsLocation();
		file.write(R"(<definition type="element" version="0.100" link_type="simple"
 width="40" height="20" hotspot_x="20" hotspot_y="10">
 <names><name lang="en">Layout test</name></names>
 <elementInformations/>
 <informations/>
 <description>
  <line x1="-15" y1="0" x2="15" y2="0" antialias="false" end1="none" end2="none"
   length1="1.5" length2="1.5" style="line-style:normal;line-weight:normal;filling:none;color:black"/>
 </description>
</definition>
)");
		file.close();
		return ElementsLocation(QStringLiteral("custom://tst_layout.elmt"));
	}

private slots:
	void svgIsKeptReadable()
	{
		const QByteArray svg = R"(<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"><rect width="10" height="10"/></svg>)";
		const ElementData data = roundTrip(svgReference(svg));
		QCOMPARE(data.m_layout_reference, svgReference(svg));

		QDomDocument document;
		const QDomElement element = ElementData::referenceDataToXml(
					document, svgReference(svg), QStringLiteral("layoutReference"));
		QVERIFY(element.firstChild().isCDATASection());
		QVERIFY(!element.hasAttribute(QStringLiteral("encoding")));
	}

		//Review of #1400, 1: a <style> block of Inkscape or Illustrator
		//holds "]]>", which ended the CDATA section and broke the .elmt
	void svgWithCdataEndStillParses()
	{
		const QByteArray svg = R"(<svg xmlns="http://www.w3.org/2000/svg"><style><![CDATA[ rect { fill: red } ]]></style><rect width="5" height="5"/></svg>)";
		bool parsed = false;
		const ElementData data = roundTrip(svgReference(svg), &parsed);
		QVERIFY(parsed);
		QCOMPARE(data.m_layout_reference, svgReference(svg));
	}

	void pngAndReferenceRoundTrip()
	{
		ElementData::ReferenceData png;
		png.source = QStringLiteral("direct");
		png.format = QStringLiteral("png");
		png.data = QByteArray("\x89PNG\r\n\x1a\n\0\0binary", 16);
		QCOMPARE(roundTrip(png).m_layout_reference, png);

		ElementData::ReferenceData symbol;
		symbol.source = QStringLiteral("reference");
		symbol.reference = QStringLiteral("common://10_electric/some.elmt");
		QCOMPARE(roundTrip(symbol).m_layout_reference, symbol);

		QVERIFY(roundTrip(ElementData::ReferenceData()).m_layout_reference.isEmpty());
	}

		//A symbol saved without a picture reads as none, and an unknown
		//source is ignored
	void missingOrUnknownIsNone()
	{
		QDomDocument document;
		document.setContent(QStringLiteral(
			"<definition type=\"element\"><layoutReference source=\"bogus\" format=\"svg\">x</layoutReference></definition>"));
		ElementData data;
		data.fromXml(document.documentElement());
		QVERIFY(data.m_layout_reference.isEmpty());
	}

		//Review of #1400, 2: choosing only a picture is a change of the
		//symbol's properties
	void pictureCountsAsChange()
	{
		ElementData a;
		ElementData b;
		QVERIFY(a == b);
		b.m_layout_reference = svgReference("<svg/>");
		QVERIFY(!(a == b));
	}

	void symbolConvertsToSvg()
	{
		const ElementsLocation location = customSymbol();
		QVERIFY(location.exist());
		const QByteArray svg = ElementPictureFactory::instance()->getSvg(location);
		QVERIFY(!svg.isEmpty());
		QSvgRenderer renderer(svg);
		QVERIFY(renderer.isValid());
			//Drawn at 96 DPI: the 30 px line is not scaled to 22.5. Being
			//one straight line, it has no height of its own.
		QVERIFY(renderer.viewBoxF().width() >= 29);
		QVERIFY(renderer.viewBoxF().height() >= 1);
	}

		//Review of #1400, 3: opening the dialog re-ran "Convert to SVG",
		//and erased the stored picture when the symbol was gone
	void openingTheDialogChangesNothing()
	{
		ElementData data;
		data.m_layout_reference.source = QStringLiteral("reference");
		data.m_layout_reference.reference = QStringLiteral("custom://no_such_symbol.elmt");
		data.m_layout_reference.format = QStringLiteral("svg");
		data.m_layout_reference.data = R"(<svg xmlns="http://www.w3.org/2000/svg" width="4" height="4"/>)";

		ElementPropertiesEditorWidget dialog(data);
		QCOMPARE(dialog.editedData().m_layout_reference, data.m_layout_reference);
		auto *convert = dialog.findChild<QCheckBox *>(QStringLiteral("m_layout_reference_convert_cb"));
		QVERIFY(convert);
		QVERIFY(convert->isChecked());
	}

	void convertAndUndoConvert()
	{
		const ElementsLocation location = customSymbol();
		QVERIFY(location.exist());
		ElementData data;
		data.m_layout_reference.source = QStringLiteral("reference");
		data.m_layout_reference.reference = location.toString();

		ElementPropertiesEditorWidget dialog(data);
		auto *convert = dialog.findChild<QCheckBox *>(QStringLiteral("m_layout_reference_convert_cb"));
		QVERIFY(convert);
		QVERIFY(!convert->isChecked());

		convert->click();
		QVERIFY(convert->isChecked());
		const ElementData::ReferenceData converted = dialog.editedData().m_layout_reference;
		QCOMPARE(converted.format, QStringLiteral("svg"));
		QVERIFY(!converted.data.isEmpty());
		QCOMPARE(converted.reference, location.toString());

		convert->click();
		QVERIFY(!convert->isChecked());
		QCOMPARE(dialog.editedData().m_layout_reference, data.m_layout_reference);
	}
};

QET_APP_TEST_MAIN(tst_layoutreference)
#include "tst_layoutreference.moc"
