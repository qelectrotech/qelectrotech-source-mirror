// SPDX-License-Identifier: GPL-2.0-or-later
#include "qetapptest.h"
#include "ElementsCollection/elementslocation.h"
#include "editor/ui/elementpropertieseditorwidget.h"
#include "editor/elementscene.h"
#include "factory/elementpicturefactory.h"
#include "properties/elementdata.h"
#include "qetapp.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QPushButton>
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

		//The dialog's OK or Cancel button
	static void press(ElementPropertiesEditorWidget &dialog, QDialogButtonBox::StandardButton which)
	{
		auto *box = dialog.findChild<QDialogButtonBox *>(QStringLiteral("m_buttonBox"));
		QVERIFY(box);
		QVERIFY(box->button(which));
		box->button(which)->click();
	}

		//A symbol in the user's collection: one line, or one line and a
		//text reaching out of the line's box
	static ElementsLocation customSymbol(bool with_text = false)
	{
		const QString dir = QETApp::customElementsDirN();
		QDir().mkpath(dir);
		if (with_text) {
			QFile file(dir + QStringLiteral("/tst_layout_text.elmt"));
			if (!file.open(QIODevice::WriteOnly))
				return ElementsLocation();
			file.write(
				"<definition type=\"element\" version=\"0.100\" link_type=\"simple\"\n"
				" width=\"120\" height=\"40\" hotspot_x=\"20\" hotspot_y=\"20\">\n"
				" <names><name lang=\"en\">Layout text test</name></names>\n"
				" <elementInformations/>\n"
				" <informations/>\n"
				" <description>\n"
				"  <line x1=\"-15\" y1=\"0\" x2=\"15\" y2=\"0\" antialias=\"false\" end1=\"none\" end2=\"none\"\n"
				"   length1=\"1.5\" length2=\"1.5\" style=\"line-style:normal;line-weight:normal;filling:none;color:black\"/>\n"
				"  <text x=\"20\" y=\"5\" size=\"9\" text=\"A long text label\" color=\"#000000\"/>\n"
				" </description>\n"
				"</definition>\n");
			file.close();
			return ElementsLocation(QStringLiteral("custom://tst_layout_text.elmt"));
		}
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
		{
			ElementPropertiesEditorWidget accepted(data);
			accepted.findChild<QCheckBox *>(QStringLiteral("m_layout_reference_convert_cb"))->click();
			press(accepted, QDialogButtonBox::Ok);
			const ElementData::ReferenceData converted = accepted.editedData().m_layout_reference;
			QCOMPARE(converted.format, QStringLiteral("svg"));
			QVERIFY(!converted.data.isEmpty());
			QCOMPARE(converted.reference, location.toString());
		}

		convert->click();
		QVERIFY(!convert->isChecked());
		press(dialog, QDialogButtonBox::Ok);
		QCOMPARE(dialog.editedData().m_layout_reference, data.m_layout_reference);
	}

		//Review of #2257: Cancel kept a new or cleared picture
	void cancelKeepsThePicture()
	{
		ElementData data;
		data.m_layout_reference = svgReference("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"4\" height=\"4\"/>");

		ElementPropertiesEditorWidget cancelled(data);
		auto *clear = cancelled.findChild<QPushButton *>(QStringLiteral("m_layout_reference_clear_pb"));
		QVERIFY(clear);
		clear->click();
		press(cancelled, QDialogButtonBox::Cancel);
		QCOMPARE(cancelled.editedData().m_layout_reference, data.m_layout_reference);

		ElementPropertiesEditorWidget accepted(data);
		accepted.findChild<QPushButton *>(QStringLiteral("m_layout_reference_clear_pb"))->click();
		press(accepted, QDialogButtonBox::Ok);
		QVERIFY(accepted.editedData().m_layout_reference.isEmpty());
	}

		//Review of #2257: an SVG in UTF-16 or gzip-compressed was saved
		//empty; it is kept byte for byte, as base64
	void nonUtf8SvgIsKept()
	{
		const QString text = QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-16\"?><svg xmlns=\"http://www.w3.org/2000/svg\" width=\"4\" height=\"4\"/>");
		QByteArray utf16("\xff\xfe", 2);
		utf16.append(reinterpret_cast<const char *>(text.utf16()), text.size() * 2);
		const QByteArray gzip("\x1f\x8b\x08\0\0\0\0\0\0\x03" "binary\0data", 20);

		for (const QByteArray &svg : {utf16, gzip}) {
			bool parsed = false;
			const ElementData data = roundTrip(svgReference(svg), &parsed);
			QVERIFY(parsed);
			QCOMPARE(data.m_layout_reference, svgReference(svg));
			QDomDocument document;
			const QDomElement element = ElementData::referenceDataToXml(
						document, svgReference(svg), QStringLiteral("layoutReference"));
			QCOMPARE(element.attribute(QStringLiteral("encoding")), QStringLiteral("base64"));
		}
	}

		//Review of #2257: "Convert to SVG" cut texts that reach out of
		//the drawing; the SVG takes the box the symbol declares
	void convertedSvgHoldsTheTexts()
	{
		const ElementsLocation location = customSymbol(true);
		QVERIFY(location.exist());
		ElementPictureFactory::instance()->dropCache(location);
		QSvgRenderer renderer(ElementPictureFactory::instance()->getSvg(location));
		QVERIFY(renderer.isValid());
		QVERIFY(renderer.viewBoxF().width() >= 120);
		QVERIFY(renderer.viewBoxF().height() >= 40);
	}

		//The picture reaches the saved symbol through the editor's scene
	void sceneWritesThePicture()
	{
		const QByteArray svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"4\" height=\"4\"/>";
		ElementData data;
		data.m_layout_reference = svgReference(svg);
		ElementScene scene(nullptr, nullptr);
		scene.setElementData(data);
		const QDomElement root = scene.toXml().documentElement();
		const QDomElement element = root.firstChildElement(QStringLiteral("layoutReference"));
		QVERIFY(!element.isNull());
		QCOMPARE(ElementData::referenceDataFromXml(element), data.m_layout_reference);

		ElementScene empty(nullptr, nullptr);
		empty.setElementData(ElementData());
		QVERIFY(empty.toXml().documentElement()
				.firstChildElement(QStringLiteral("layoutReference")).isNull());
	}
};

QET_APP_TEST_MAIN(tst_layoutreference)
#include "tst_layoutreference.moc"
