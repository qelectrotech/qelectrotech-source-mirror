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
#include <QtTest>
#include <memory>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPushButton>
#include <QPainter>
#include <QRadioButton>
#include <QScreen>
#include <QStandardItemModel>
#include <QTreeView>
#include <QStyleFactory>
#include <QTabWidget>
#include <QToolBar>
#include <QToolButton>

#include "inkcontrast.h"
#include "ElementsCollection/elementpreviewdelegate.h"
#include "palettegraphicsview.h"
#include "qetpalette.h"

using QET::Palette::contrastRatio;
using QET::Test::grab;
using QET::Test::inkContrast;

/**
	Contrast checks for the palettes QET installs under the Fusion style.

	Two levels. The role tests check the numbers directly: every
	foreground/background pair Fusion draws text with must read at 4.5:1
	(WCAG AA for normal text), 3:1 when disabled. The render tests paint
	real widgets with Fusion on the offscreen platform and measure the ink
	against its background, which is what a user sees and what broke on
	macOS: the combo box text went black on a dark combo as soon as the
	window lost focus, and radio indicators disappeared into the window.
*/
class tst_qetpalette : public QObject
{
	Q_OBJECT

	private slots:
		void textRolesAreReadable_data();
		void textRolesAreReadable();
		void controlsStandOutFromWindow_data();
		void controlsStandOutFromWindow();
		void inactiveEqualsActive_data();
		void inactiveEqualsActive();
		void platformAccentKeptOnlyWhenReadable();
		void forFusionPicksVariantByLightness();
		void styleIsFusionMatchesObjectName();
		void renderedWidgetsAreReadable_data();
		void renderedWidgetsAreReadable();
		void lineArtRuleSeparatesInkFromColor();
		void invertedLightnessKeepsHueAndAlpha();
		void elementPreviewReadsOnBothPalettes();
		void previewDelegateAdaptsLineArtOnly();
		void invertLightnessMapsSheetAndInk();
		void invertedViewReadsOnDarkSheet();
		void invertLightnessSpeed();
		void gridDotColorSoftensInvertedDots();
		void tintLayerKeepsColorsPaleOrNot();
		void pickAndHighlightStandOutInDarkMode();
		void paletteViewFollowsThePalette();
		void paletteViewKeepsSceneUpdatesFlowing();
		void paletteViewDrawsTheRubberBand();
		void paletteViewFollowsTheApplicationUnderAStyleSheet();
		void paletteViewFillsWhatTheSceneLeavesBlank();
		void paletteViewErasesMovedChildren_data();
		void paletteViewErasesMovedChildren();
		void paletteViewErasesChildrenMovedWhilePainting_data();
		void paletteViewErasesChildrenMovedWhilePainting();
		void paletteViewKeepsStackingOrder_data();
		void paletteViewKeepsStackingOrder();
		void styleSheetWidgetsFollowPaletteChange();

	private:
		static void addPaletteRows();
};

namespace {
	const double kTextRatio     = 4.5; ///< WCAG AA, normal text
	const double kDisabledRatio = 3.0; ///< disabled text
	/**
		An unchecked Fusion radio button is a disc filled with Base and
		outlined with Window darkened by 40%: on a dark palette only the
		fill is left to see it by, and 3:1 is out of reach for any Fusion
		dark theme. The dark palette here reaches 1.36 (light: 2.4); the
		macOS platform palette gave 1.06, which is the invisible case.
	*/
	const double kIndicatorRatio = 1.3;

	struct TextPair {
		const char *name;
		QPalette::ColorRole fg;
		QPalette::ColorRole bg;
	};
	const TextPair kTextPairs[] = {
		{"WindowText/Window",         QPalette::WindowText,      QPalette::Window},
		{"Text/Base",                 QPalette::Text,            QPalette::Base},
		{"Text/AlternateBase",        QPalette::Text,            QPalette::AlternateBase},
		{"ButtonText/Button",         QPalette::ButtonText,      QPalette::Button},
		{"ButtonText/Window",         QPalette::ButtonText,      QPalette::Window},
		{"HighlightedText/Highlight", QPalette::HighlightedText, QPalette::Highlight},
		{"ToolTipText/ToolTipBase",   QPalette::ToolTipText,     QPalette::ToolTipBase},
		{"PlaceholderText/Base",      QPalette::PlaceholderText, QPalette::Base},
		{"Link/Base",                 QPalette::Link,            QPalette::Base},
		{"Link/Window",               QPalette::Link,            QPalette::Window},
	};

}

void tst_qetpalette::addPaletteRows()
{
	QTest::addColumn<QPalette>("palette");
	QTest::newRow("light") << QET::Palette::fusionLight();
	QTest::newRow("dark")  << QET::Palette::fusionDark();
}

void tst_qetpalette::textRolesAreReadable_data()
{
	addPaletteRows();
}

void tst_qetpalette::textRolesAreReadable()
{
	QFETCH(QPalette, palette);
	for (const TextPair &pair : kTextPairs)
	{
		const double active = contrastRatio(
			palette.color(QPalette::Active, pair.fg),
			palette.color(QPalette::Active, pair.bg));
		const double disabled = contrastRatio(
			palette.color(QPalette::Disabled, pair.fg),
			palette.color(QPalette::Disabled, pair.bg));
		QVERIFY2(active >= kTextRatio,
		         qPrintable(QString("%1 active: %2 < %3")
		                    .arg(pair.name).arg(active).arg(kTextRatio)));
		QVERIFY2(disabled >= kDisabledRatio,
		         qPrintable(QString("%1 disabled: %2 < %3")
		                    .arg(pair.name).arg(disabled).arg(kDisabledRatio)));
	}
}

void tst_qetpalette::controlsStandOutFromWindow_data()
{
	addPaletteRows();
}

/**
	Fusion fills fields with Base and buttons with Button, and outlines
	both with Window darkened by 40%. The macOS platform palette set Base,
	Button and Window equal, so fields had no edge at all. In a dark
	palette the darkened outline is nearly black on near-black and the
	Button fill has to carry the separation on its own; in a light palette
	the outline does that job, as in Fusion's own standard palette where
	Button equals Window.
*/
void tst_qetpalette::controlsStandOutFromWindow()
{
	QFETCH(QPalette, palette);
	const QColor window = palette.color(QPalette::Active, QPalette::Window);
	const QColor button = palette.color(QPalette::Active, QPalette::Button);
	const QColor base   = palette.color(QPalette::Active, QPalette::Base);
	// White fields on Fusion's standard light grey (239) panel are 1.15:1;
	// the macOS platform palette had them equal.
	QVERIFY2(contrastRatio(window, base) >= 1.1, "Base blends into Window");
	if (QET::Palette::isDark(palette))
		QVERIFY2(contrastRatio(window, button) >= 1.1, "Button blends into Window");
	else
		QVERIFY2(contrastRatio(window, window.darker(140)) >= 1.5, "Fusion's outline blends into Window");
	QVERIFY2(contrastRatio(palette.color(QPalette::Light), palette.color(QPalette::Dark)) >= 1.5,
	         "Light and Dark too close for Fusion's bevels");
	QVERIFY2(palette.color(QPalette::Light).lightness() > palette.color(QPalette::Dark).lightness(),
	         "Light must be lighter than Dark");
}

void tst_qetpalette::inactiveEqualsActive_data()
{
	addPaletteRows();
}

/**
	The macOS platform palette sets Inactive ButtonText to black in dark
	mode, because native inactive buttons are drawn light. Fusion never
	draws them light, so combo box and button text vanished when the
	window lost focus. Our palettes keep every role identical between the
	two groups.
*/
void tst_qetpalette::inactiveEqualsActive()
{
	QFETCH(QPalette, palette);
	for (int role = 0; role < QPalette::NColorRoles; ++role)
	{
		const auto r = static_cast<QPalette::ColorRole>(role);
		QCOMPARE(palette.color(QPalette::Inactive, r),
		         palette.color(QPalette::Active, r));
	}
}

void tst_qetpalette::platformAccentKeptOnlyWhenReadable()
{
	QPalette readable;
	readable.setColor(QPalette::Active, QPalette::Highlight, QColor(74, 100, 66));
	readable.setColor(QPalette::Active, QPalette::HighlightedText, Qt::white);
	QPalette kept = QET::Palette::withPlatformAccent(QET::Palette::fusionDark(), readable);
	QCOMPARE(kept.color(QPalette::Active, QPalette::Highlight), QColor(74, 100, 66));
	QCOMPARE(kept.color(QPalette::Inactive, QPalette::Highlight), QColor(74, 100, 66));
	QCOMPARE(kept.color(QPalette::Active, QPalette::HighlightedText), QColor(Qt::white));

	QPalette faint;
	faint.setColor(QPalette::Active, QPalette::Highlight, QColor(200, 200, 200));
	faint.setColor(QPalette::Active, QPalette::HighlightedText, Qt::white);
	QPalette ours = QET::Palette::fusionDark();
	QPalette rejected = QET::Palette::withPlatformAccent(ours, faint);
	QCOMPARE(rejected.color(QPalette::Active, QPalette::Highlight),
	         ours.color(QPalette::Active, QPalette::Highlight));
}

void tst_qetpalette::forFusionPicksVariantByLightness()
{
	QPalette dark_platform;
	dark_platform.setColor(QPalette::Active, QPalette::Window, QColor(30, 30, 30));
	QVERIFY(QET::Palette::isDark(dark_platform));
	QVERIFY(QET::Palette::isDark(QET::Palette::forFusion(dark_platform)));

	QPalette light_platform;
	light_platform.setColor(QPalette::Active, QPalette::Window, Qt::white);
	QVERIFY(!QET::Palette::isDark(light_platform));
	QVERIFY(!QET::Palette::isDark(QET::Palette::forFusion(light_platform)));
}

void tst_qetpalette::styleIsFusionMatchesObjectName()
{
	QScopedPointer<QStyle> fusion(QStyleFactory::create("Fusion"));
	QVERIFY(!fusion.isNull());
	QVERIFY(QET::Palette::styleIsFusion(fusion.data()));
	QScopedPointer<QStyle> windows(QStyleFactory::create("Windows"));
	if (!windows.isNull())
		QVERIFY(!QET::Palette::styleIsFusion(windows.data()));
	QVERIFY(!QET::Palette::styleIsFusion(nullptr));
}

void tst_qetpalette::renderedWidgetsAreReadable_data()
{
	addPaletteRows();
}

/**
	Paint the widgets that broke on macOS with Fusion and measure the ink.
	The combo box sits in a toolbar exactly like the "Handles" size
	selector in the diagram editor; the radio buttons have no text, like
	the ones in the text alignment dialog.
*/
void tst_qetpalette::renderedWidgetsAreReadable()
{
	QFETCH(QPalette, palette);
	QApplication::setStyle(QStyleFactory::create("Fusion"));
	QApplication::setPalette(palette);

	QMainWindow window;
	QToolBar *toolbar = window.addToolBar("view");
	auto *host = new QWidget;
	auto *host_layout = new QHBoxLayout(host);
	host_layout->addWidget(new QLabel("Handles :"));
	auto *combo = new QComboBox;
	combo->addItems({"x 1", "x 2", "x 3"});
	host_layout->addWidget(combo);
	toolbar->addWidget(host);

	auto *central = new QWidget;
	auto *layout = new QHBoxLayout(central);
	auto *radio_off = new QRadioButton;
	auto *radio_on = new QRadioButton;
	radio_on->setChecked(true);
	auto *check = new QCheckBox("check");
	auto *button = new QPushButton("Button");
	auto *disabled = new QPushButton("Disabled");
	disabled->setEnabled(false);
	auto *edit = new QLineEdit("field");
	for (QWidget *w : {static_cast<QWidget *>(radio_off), static_cast<QWidget *>(radio_on),
	                   static_cast<QWidget *>(check), static_cast<QWidget *>(button),
	                   static_cast<QWidget *>(disabled), static_cast<QWidget *>(edit)})
		layout->addWidget(w);
	window.setCentralWidget(central);
	window.resize(520, 140);
	window.show();
	QVERIFY(QTest::qWaitForWindowExposed(&window));

	// Text area of the combo: skip the frame and the arrow on the right.
	const QImage combo_image = grab(combo, "combo");
	const QRect combo_text = combo->rect().adjusted(6, 4, -22, -4);
	const double combo_contrast = inkContrast(combo_image, combo_text);
	QVERIFY2(combo_contrast >= kTextRatio,
	         qPrintable(QString("combo box text: %1").arg(combo_contrast)));

	// Radio indicators: the whole widget is the indicator, no text. The
	// checked one has a dot to read by, the unchecked one only its disc.
	const double radio_on_contrast = inkContrast(grab(radio_on, "radio-checked"), radio_on->rect());
	QVERIFY2(radio_on_contrast >= kDisabledRatio,
	         qPrintable(QString("radio (checked): %1").arg(radio_on_contrast)));
	const double radio_off_contrast = inkContrast(grab(radio_off, "radio-unchecked"), radio_off->rect());
	QVERIFY2(radio_off_contrast >= kIndicatorRatio,
	         qPrintable(QString("radio (unchecked): %1").arg(radio_off_contrast)));

	const QImage button_image = grab(button, "button");
	const double button_contrast = inkContrast(button_image, button->rect().adjusted(6, 4, -6, -4));
	QVERIFY2(button_contrast >= kTextRatio,
	         qPrintable(QString("push button text: %1").arg(button_contrast)));

	const QImage disabled_image = grab(disabled, "button-disabled");
	const double disabled_contrast = inkContrast(disabled_image, disabled->rect().adjusted(6, 4, -6, -4));
	QVERIFY2(disabled_contrast >= kDisabledRatio,
	         qPrintable(QString("disabled button text: %1").arg(disabled_contrast)));

	const QImage edit_image = grab(edit, "lineedit");
	const double edit_contrast = inkContrast(edit_image, edit->rect().adjusted(4, 3, -4, -3));
	QVERIFY2(edit_contrast >= kTextRatio,
	         qPrintable(QString("line edit text: %1").arg(edit_contrast)));
}

namespace {
	/// A 40 x 40 transparent picture with a 3 px stroke square in color, as
	/// an element preview is drawn for the white sheet.
	QImage strokeSquare(const QColor &color)
	{
		QImage image(40, 40, QImage::Format_ARGB32);
		image.fill(Qt::transparent);
		QPainter painter(&image);
		painter.setPen(QPen(color, 3));
		painter.drawRect(6, 6, 27, 27);
		return image;
	}

	/// The most frequent color of a rendering: its background.
	QRgb dominant(const QImage &image)
	{
		QHash<QRgb, int> histogram;
		for (int y = 0; y < image.height(); ++y)
			for (int x = 0; x < image.width(); ++x)
				++histogram[image.pixel(x, y)];
		QRgb best = 0;
		int count = -1;
		for (auto it = histogram.cbegin(); it != histogram.cend(); ++it)
			if (it.value() > count) { count = it.value(); best = it.key(); }
		return best;
	}
}

void tst_qetpalette::lineArtRuleSeparatesInkFromColor()
{
	QVERIFY(QET::Palette::isLineArt(strokeSquare(Qt::black)));
	QVERIFY(QET::Palette::isLineArt(strokeSquare(QColor(80, 80, 80))));
	QVERIFY(!QET::Palette::isLineArt(strokeSquare(Qt::red)));
	QVERIFY(!QET::Palette::isLineArt(strokeSquare(QColor(30, 96, 176))));
	QVERIFY(!QET::Palette::isLineArt(QImage()));
}

/**
	Black ink becomes the dark palette's light gray, a colored stroke keeps
	its hue, and transparency is untouched.
*/
void tst_qetpalette::invertedLightnessKeepsHueAndAlpha()
{
	const QImage black = QET::Palette::invertedLightness(strokeSquare(Qt::black));
	QCOMPARE(black.pixelColor(6, 20).alpha(), 255);
	QVERIFY2(black.pixelColor(6, 20).lightnessF() > 0.8, "black ink did not become light");
	QCOMPARE(black.pixelColor(20, 20).alpha(), 0);

	const QImage red = QET::Palette::invertedLightness(strokeSquare(Qt::red));
	const QColor stroke = red.pixelColor(6, 20);
	QVERIFY2(qAbs(stroke.hslHueF() - QColor(Qt::red).hslHueF()) < 0.02, "hue changed");
	QVERIFY(stroke.hslSaturationF() > 0.9);
}

/**
	An element preview drawn for the white sheet must read at 3:1 on the
	Base color of both palettes: unchanged on the light one, inverted on
	the dark one.
*/
void tst_qetpalette::elementPreviewReadsOnBothPalettes()
{
	const QPixmap preview = QPixmap::fromImage(strokeSquare(Qt::black));
	for (const QPalette &palette : {QET::Palette::fusionLight(), QET::Palette::fusionDark()})
	{
		const QColor base = palette.color(QPalette::Active, QPalette::Base);
		const QPixmap shown = QET::Palette::forPalette(preview, palette);
		QImage row(shown.size(), QImage::Format_ARGB32);
		row.fill(base);
		QPainter painter(&row);
		painter.drawPixmap(0, 0, shown);
		painter.end();
		const double contrast = QET::Test::inkContrast(row, row.rect());
		QVERIFY2(contrast >= 3.0, qPrintable(QString("preview reads %1:1 on Base %2").arg(contrast).arg(base.name())));
	}
	// A light palette hands the picture back untouched.
	QCOMPARE(QET::Palette::forPalette(preview, QET::Palette::fusionLight()).cacheKey(), preview.cacheKey());
}

/**
	In a tree on the dark palette, the delegate inverts a line-art icon so
	it reads on the row, and leaves a colored icon (a folder) as it is.
*/
void tst_qetpalette::previewDelegateAdaptsLineArtOnly()
{
	QApplication::setStyle(QStyleFactory::create("Fusion"));
	QApplication::setPalette(QET::Palette::fusionDark());

	QStandardItemModel model;
	auto *element = new QStandardItem(QIcon(QPixmap::fromImage(strokeSquare(Qt::black))), "element");
	auto *folder = new QStandardItem(QIcon(QPixmap::fromImage(strokeSquare(QColor(30, 96, 176)))), "folder");
	model.appendRow(element);
	model.appendRow(folder);

	QTreeView view;
	view.setModel(&model);
	view.setIconSize(QSize(40, 40));
	view.setItemDelegate(new ElementPreviewDelegate(&view));
	view.resize(300, 200);
	view.show();
	QVERIFY(QTest::qWaitForWindowExposed(&view));

	const QImage image = view.viewport()->grab().toImage();
	const QRect element_icon(view.visualRect(element->index()).topLeft(), QSize(40, 40));
	const QRect folder_icon(view.visualRect(folder->index()).topLeft(), QSize(40, 40));
	const QColor base = QET::Palette::fusionDark().color(QPalette::Active, QPalette::Base);
	QCOMPARE(QColor(dominant(image)), base);

	const double element_contrast = QET::Test::inkContrast(image, element_icon);
	QVERIFY2(element_contrast >= 3.0, qPrintable(QString("element preview reads %1:1 on the dark row").arg(element_contrast)));

	// The folder icon keeps its blue: some pixel in its slot is still saturated blue.
	bool blue = false;
	for (int y = folder_icon.top(); y <= folder_icon.bottom() && !blue; ++y)
		for (int x = folder_icon.left(); x <= folder_icon.right() && !blue; ++x)
		{
			const QColor c = image.pixelColor(x, y);
			blue = c.hslSaturationF() > 0.5 && c.blue() > c.red() + 60;
		}
	QVERIFY2(blue, "the colored icon lost its color");
}

/**
	The lightness inversion sends white to the sheet color and black to
	the ink color, lands a mid gray between the two, and keeps the hue of
	a colored line. Without sheet and ink it is a plain inversion.
*/
void tst_qetpalette::invertLightnessMapsSheetAndInk()
{
	const QColor sheet(30, 30, 30);
	const QColor ink(220, 220, 220);
	QImage image(4, 1, QImage::Format_ARGB32);
	image.setPixelColor(0, 0, Qt::white);
	image.setPixelColor(1, 0, Qt::black);
	image.setPixelColor(2, 0, QColor(128, 128, 128));
	image.setPixelColor(3, 0, QColor(200, 0, 0));
	QImage plain = image;

	QET::Palette::invertLightness(image, sheet, ink);
	QCOMPARE(image.format(), QImage::Format_RGB32);
	QCOMPARE(image.pixelColor(0, 0), sheet);
	QCOMPARE(image.pixelColor(1, 0), ink);
	const int middle = (sheet.red() + ink.red()) / 2;
	QVERIFY(qAbs(image.pixelColor(2, 0).red() - middle) <= 2);
	const QColor red = image.pixelColor(3, 0);
	QCOMPARE(red.hslHue(), 0);
	QVERIFY2(red.hslSaturationF() > 0.5, qPrintable(red.name()));
	QVERIFY2(red.lightness() > QColor(200, 0, 0).lightness(), qPrintable(red.name()));

	QET::Palette::invertLightness(plain);
	QCOMPARE(plain.pixelColor(0, 0), QColor(Qt::black));
	QCOMPARE(plain.pixelColor(1, 0), QColor(Qt::white));
	QCOMPARE(plain.pixelColor(3, 0), QColor(255, 55, 55));
}

/**
	A view rendered the way DiagramView does it on a dark palette: a part
	of the viewport goes into an image, which is inverted between the
	palette's Base and Text. The white sheet comes out as Base, black
	lines read at text contrast, and a blue box is still blue.
*/
void tst_qetpalette::invertedViewReadsOnDarkSheet()
{
	QGraphicsScene scene(0, 0, 200, 120);
	scene.setBackgroundBrush(Qt::white);
	scene.addLine(10, 60, 190, 60, QPen(Qt::black, 2));
	scene.addRect(20, 20, 40, 20, QPen(Qt::NoPen), QBrush(QColor(30, 96, 176)));

	QGraphicsView view(&scene);
	view.setFrameShape(QFrame::NoFrame);
	view.setAlignment(Qt::AlignLeft | Qt::AlignTop);
	view.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	view.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	view.resize(200, 120);
	view.show();
	QVERIFY(QTest::qWaitForWindowExposed(&view));

	// A part of the viewport that is not at its origin, as a partial
	// repaint after a scroll would be.
	const QRect area(10, 10, 100, 60);
	QImage buffer(area.size(), QImage::Format_RGB32);
	QPainter painter(&buffer);
	view.render(&painter, QRectF(QPointF(0, 0), QSizeF(area.size())), area);
	painter.end();

	const QPalette dark = QET::Palette::fusionDark();
	const QColor base = dark.color(QPalette::Active, QPalette::Base);
	const QColor text = dark.color(QPalette::Active, QPalette::Text);
	QET::Palette::invertLightness(buffer, base, text);

	QHash<QRgb, int> histogram;
	for (int y = 0; y < buffer.height(); ++y)
		for (int x = 0; x < buffer.width(); ++x)
			++histogram[buffer.pixel(x, y)];
	QRgb dominant = 0;
	for (auto it = histogram.cbegin(); it != histogram.cend(); ++it)
		if (it.value() > histogram.value(dominant)) dominant = it.key();
	QCOMPARE(QColor(dominant), base);

	const double contrast = inkContrast(buffer, buffer.rect());
	QVERIFY2(contrast >= QET::Palette::contrastRatio(base, text) - 0.5,
	         qPrintable(QString("ink reads %1:1 on the dark sheet").arg(contrast)));

	// The box at scene (20..60, 20..40) sits at (10..50, 10..30) in the buffer.
	const QColor box = buffer.pixelColor(30, 20);
	QVERIFY2(box.hslSaturationF() > 0.3 && box.blue() > box.red() + 60,
	         qPrintable(QString("the blue box became %1").arg(box.name())));
}

namespace {
	/**
		A PaletteGraphicsView that counts its paints and records the
		paintingInverted() calls it receives.
	*/
	class ProbeView : public PaletteGraphicsView
	{
		public:
			int paints = 0;
			QList<QRect> paint_rects;
			QList<bool> inverted_calls;
			using PaletteGraphicsView::PaletteGraphicsView;
			/// True when a paint since index \a from covered the whole viewport.
			bool fullyRepaintedSince(int from) const
			{
				for (int i = from; i < paint_rects.size(); ++i)
					if (paint_rects.at(i).contains(viewport()->rect()))
						return true;
				return false;
			}
		protected:
			void paintEvent(QPaintEvent *event) override
			{
				++paints;
				paint_rects << event->rect();
				PaletteGraphicsView::paintEvent(event);
			}
			void paintingInverted(bool inverted) override
			{
				inverted_calls << inverted;
			}
	};

	/**
		A parent that, like a Terminal with its help lines, gives its child
		line a new geometry from inside paint(): the line always runs
		across the sheet at the parent's height, whatever the parent's
		position. Where the child is painted is therefore only known once
		the parent has been painted.
	*/
	class PaintTimeHelpLine : public QGraphicsRectItem
	{
		public:
			explicit PaintTimeHelpLine(const QRectF &sheet) :
				QGraphicsRectItem(0, 0, 20, 20),
				m_sheet(sheet),
				m_line(new QGraphicsLineItem(this))
			{
				setPen(Qt::NoPen);
				setBrush(Qt::black);
				m_line->setPen(QPen(Qt::black, 2));
			}
			void paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget) override
			{
				QGraphicsRectItem::paint(painter, option, widget);
				const qreal y = scenePos().y() + 10;
				m_line->setLine(QLineF(m_line->mapFromScene(QPointF(m_sheet.left(), y)),
				                       m_line->mapFromScene(QPointF(m_sheet.right(), y))));
			}
		private:
			QRectF m_sheet;
			QGraphicsLineItem *m_line;
	};

	/**
		A small folio: a white sheet with a black line and a red box.
		Returns the box, which is selectable.
	*/
	QGraphicsRectItem *fillSheet(QGraphicsScene &scene)
	{
		scene.setSceneRect(0, 0, 200, 120);
		scene.setBackgroundBrush(Qt::white);
		scene.addLine(10, 60, 190, 60, QPen(Qt::black, 2));
		QGraphicsRectItem *box = scene.addRect(20, 20, 40, 20, QPen(Qt::NoPen), QBrush(QColor(200, 0, 0)));
		box->setFlag(QGraphicsItem::ItemIsSelectable);
		return box;
	}

	/// The view sized to its scene, without frame or scroll bars.
	void showAsSheet(QGraphicsView &view)
	{
		view.setFrameShape(QFrame::NoFrame);
		view.setAlignment(Qt::AlignLeft | Qt::AlignTop);
		view.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		view.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		view.resize(200, 120);
		view.show();
	}

	/// The most frequent color of an image: the sheet.
	QColor sheetColor(const QImage &image)
	{
		QHash<QRgb, int> histogram;
		for (int y = 0; y < image.height(); ++y)
			for (int x = 0; x < image.width(); ++x)
				++histogram[image.pixel(x, y)];
		QRgb best = 0;
		for (auto it = histogram.cbegin(); it != histogram.cend(); ++it)
			if (it.value() > histogram.value(best)) best = it.key();
		return QColor(best);
	}
}

/**
	Grid dots are black, white on a black sheet, and a third of the way
	from the sheet color to black when the sheet is about to be shown
	inverted, so that they do not come out as bright as the ink.
*/
void tst_qetpalette::gridDotColorSoftensInvertedDots()
{
	QCOMPARE(QET::Palette::gridDotColor(Qt::white, false), QColor(Qt::black));
	QCOMPARE(QET::Palette::gridDotColor(Qt::white, true), QColor(170, 170, 170));
	QCOMPARE(QET::Palette::gridDotColor(Qt::darkGray, true), QColor(85, 85, 85));
	QCOMPARE(QET::Palette::gridDotColor(Qt::black, false), QColor(Qt::white));
	QCOMPARE(QET::Palette::gridDotColor(Qt::black, true), QColor(Qt::white));
	QCOMPARE(QET::Palette::gridDotColor(QColor(0x40, 0x40, 0x40), false), QColor(Qt::white));
}

/**
	On a light palette the view shows the sheet as drawn and never tells
	the scene it inverts. On a dark palette, set while the view is
	showing, the sheet comes out as Base, the black line at text contrast,
	the red box still red, and the scene hears paintingInverted(true)
	before and (false) after. Back on a light palette the sheet is white
	again.
*/
void tst_qetpalette::paletteViewFollowsThePalette()
{
	QApplication::setStyle(QStyleFactory::create("Fusion"));
	QApplication::setPalette(QET::Palette::fusionLight());

	QGraphicsScene scene;
	fillSheet(scene);
	ProbeView view(&scene);
	showAsSheet(view);
	QVERIFY(QTest::qWaitForWindowExposed(&view));

	const QImage light = view.viewport()->grab().toImage();
	QCOMPARE(sheetColor(light), QColor(Qt::white));
	QVERIFY(view.inverted_calls.isEmpty());

	QApplication::setPalette(QET::Palette::fusionDark());
	QTRY_VERIFY(view.invertsLightness());
	const QImage dark = view.viewport()->grab().toImage();
	const QColor base = QET::Palette::fusionDark().color(QPalette::Active, QPalette::Base);
	const QColor text = QET::Palette::fusionDark().color(QPalette::Active, QPalette::Text);
	QCOMPARE(sheetColor(dark), base);
	const double contrast = inkContrast(dark, dark.rect());
	QVERIFY2(contrast >= QET::Palette::contrastRatio(base, text) - 0.5,
	         qPrintable(QString("ink reads %1:1 on the dark sheet").arg(contrast)));
	const QColor box = dark.pixelColor(40, 30);
	QVERIFY2(box.hslHue() == 0 && box.hslSaturationF() > 0.3 && box.red() > box.blue() + 60,
	         qPrintable(QString("the red box became %1").arg(box.name())));
	QVERIFY(!view.inverted_calls.isEmpty());
	QCOMPARE(view.inverted_calls.first(), true);
	QCOMPARE(view.inverted_calls.last(), false);
	QCOMPARE(view.inverted_calls.count(true), view.inverted_calls.count(false));

	QApplication::setPalette(QET::Palette::fusionLight());
	QTRY_VERIFY(!view.invertsLightness());
	QCOMPARE(sheetColor(view.viewport()->grab().toImage()), QColor(Qt::white));
}

/**
	QGraphicsView clears the scene's "update everything" flag only when it
	paints the items straight onto its viewport, and while the flag is set
	every further QGraphicsScene::update() and item update is dropped. On
	a dark palette the view paints through render() instead, so it listens
	to the scene's changed() signal, which makes the scene clear the flag
	before it emits. Three whole-scene updates and a selection must each
	repaint the view, with the scene set after construction as
	DiagramView does it.
*/
void tst_qetpalette::paletteViewKeepsSceneUpdatesFlowing()
{
	QApplication::setStyle(QStyleFactory::create("Fusion"));
	QApplication::setPalette(QET::Palette::fusionDark());

	QGraphicsScene scene;
	QGraphicsRectItem *box = fillSheet(scene);
	ProbeView view;
	view.setScene(&scene);
	showAsSheet(view);
	QVERIFY(QTest::qWaitForWindowExposed(&view));
	QTRY_VERIFY(view.paints >= 1);
	QVERIFY(view.invertsLightness());

	for (int round = 1; round <= 3; ++round)
	{
		const int before = view.paints;
		scene.update();
		QTRY_VERIFY2(view.paints > before, qPrintable(QString("scene update %1 was dropped").arg(round)));
	}

	const int before = view.paints;
	box->setSelected(true);
	QTRY_VERIFY2(view.paints > before, "the selection change was dropped");
}

/**
	render() skips Qt's selection rubber band, so the view draws it after
	the inversion: while a drag on the sheet is in progress, the dragged
	area no longer shows the bare sheet.
*/
void tst_qetpalette::paletteViewDrawsTheRubberBand()
{
	QApplication::setStyle(QStyleFactory::create("Fusion"));
	QApplication::setPalette(QET::Palette::fusionDark());

	QGraphicsScene scene;
	fillSheet(scene);
	ProbeView view(&scene);
	view.setDragMode(QGraphicsView::RubberBandDrag);
	showAsSheet(view);
	QVERIFY(QTest::qWaitForWindowExposed(&view));
	const QColor base = QET::Palette::fusionDark().color(QPalette::Active, QPalette::Base);
	QCOMPARE(view.viewport()->grab().toImage().pixelColor(170, 100), base);

	QTest::mousePress(view.viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(120, 80));
	QTest::mouseMove(view.viewport(), QPoint(190, 115));
	QTRY_VERIFY(!view.rubberBandRect().isNull());
	const QColor inside = view.viewport()->grab().toImage().pixelColor(170, 100);
	QVERIFY2(inside != base, qPrintable(QString("no rubber band drawn, pixel is %1").arg(inside.name())));
	QTest::mouseRelease(view.viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(190, 115));
}

/**
	A style sheet on an ancestor pins the palette of every widget under it
	to the application palette in force when the sheet was applied
	(QStyleSheetStyle keeps its own copy; the folio tab widget carries
	such a sheet). The view's own palette() is therefore stale after a
	live switch, and the view must follow the application palette
	instead: inside a tab widget with a style sheet, switching the
	application to dark and back still changes the sheet. Qt also skips
	the repaint of a widget whose palette did not change, so the view
	has to repaint its whole viewport by itself on each switch, without
	anyone asking for a rendering: otherwise the area around the sheet
	keeps the old colors.
*/
void tst_qetpalette::paletteViewFollowsTheApplicationUnderAStyleSheet()
{
	QApplication::setStyle(QStyleFactory::create("Fusion"));
	QApplication::setPalette(QET::Palette::fusionLight());

	QGraphicsScene scene;
	fillSheet(scene);
	QTabWidget tabs;
	tabs.setStyleSheet("QTabBar::scroller {width: 0px;}");   // as sources/projectview.cpp
	auto *view = new ProbeView(&scene);
	view->setFrameShape(QFrame::NoFrame);
	view->setAlignment(Qt::AlignLeft | Qt::AlignTop);
	tabs.addTab(view, "folio");
	tabs.resize(320, 240);
	tabs.show();
	QVERIFY(QTest::qWaitForWindowExposed(&tabs));
	QCOMPARE(sheetColor(view->viewport()->grab().toImage()), QColor(Qt::white));

	int since = view->paint_rects.size();
	QApplication::setPalette(QET::Palette::fusionDark());
	QTRY_VERIFY(view->invertsLightness());
	QTRY_VERIFY2(view->fullyRepaintedSince(since), "no full repaint after the switch to dark");
	const QColor base = QET::Palette::fusionDark().color(QPalette::Active, QPalette::Base);
	QCOMPARE(sheetColor(view->viewport()->grab().toImage()), base);

	since = view->paint_rects.size();
	QApplication::setPalette(QET::Palette::fusionLight());
	QTRY_VERIFY(!view->invertsLightness());
	QTRY_VERIFY2(view->fullyRepaintedSince(since), "no full repaint after the switch to light");
	QCOMPARE(sheetColor(view->viewport()->grab().toImage()), QColor(Qt::white));
}

/**
	render() paints only what the scene draws. A scene without a
	background brush leaves the rest of the buffer untouched, so the view
	fills it first: on the dark palette the blank area comes out as Base,
	not as whatever the memory held.
*/
void tst_qetpalette::paletteViewFillsWhatTheSceneLeavesBlank()
{
	QApplication::setStyle(QStyleFactory::create("Fusion"));
	QApplication::setPalette(QET::Palette::fusionDark());

	QGraphicsScene scene(0, 0, 200, 120);
	scene.addLine(10, 60, 190, 60, QPen(Qt::black, 2));
	ProbeView view(&scene);
	showAsSheet(view);
	QVERIFY(QTest::qWaitForWindowExposed(&view));

	const QImage image = view.viewport()->grab().toImage();
	const QColor base = QET::Palette::fusionDark().color(QPalette::Active, QPalette::Base);
	QCOMPARE(sheetColor(image), base);
	QCOMPARE(image.pixelColor(100, 20), base);
	QCOMPARE(image.pixelColor(100, 100), base);
}

/**
	Moving an item must erase it where it was, children included, even a
	child far bigger than its parent: a terminal's help lines span the
	whole sheet. QGraphicsView does that on its default update path by
	remembering where each item was last painted. A receiver on
	QGraphicsScene::changed() switches the scene to its Qt 4.4
	compatibility path, which erases only the parent's own old rect and
	leaves the children's trails behind (reported on #954). The check
	reads the window's backing store, not a fresh rendering, and makes
	sure the repaint after the move was a partial one: a full repaint of
	the viewport would hide the bug, not fix it.
*/
void tst_qetpalette::paletteViewErasesMovedChildren_data()
{
	addPaletteRows();
}

void tst_qetpalette::paletteViewErasesMovedChildren()
{
	QFETCH(QPalette, palette);
	QApplication::setStyle(QStyleFactory::create("Fusion"));
	QApplication::setPalette(palette);

	QGraphicsScene scene(0, 0, 200, 120);
	scene.setBackgroundBrush(Qt::white);
	QGraphicsRectItem *parent = scene.addRect(0, 0, 20, 20, QPen(Qt::NoPen), QBrush(Qt::black));
	parent->setPos(20, 20);
	QGraphicsLineItem *line = new QGraphicsLineItem(-10, 10, 170, 10, parent);
	line->setPen(QPen(Qt::black, 2));

	ProbeView view(&scene);
	showAsSheet(view);
	QVERIFY(QTest::qWaitForWindowExposed(&view));
	QTRY_VERIFY(view.paints >= 1);
	QScreen *screen = view.screen();
	const WId window = view.window()->winId();
	const QImage before = screen->grabWindow(window, 0, 0, 200, 120).toImage();
	const QColor sheet = sheetColor(before);
	QVERIFY2(before.pixelColor(120, 30) != sheet, "the child line is not drawn");
	QVERIFY2(before.pixelColor(30, 30) != sheet, "the parent is not drawn");

	const int from = view.paint_rects.size();
	parent->setPos(20, 70);
	QTRY_VERIFY(view.paint_rects.size() > from);
	QVERIFY2(!view.fullyRepaintedSince(from), "the move repainted the whole viewport");

	const QImage after = screen->grabWindow(window, 0, 0, 200, 120).toImage();
	QVERIFY2(after.pixelColor(120, 30) == sheet,
	         qPrintable(QString("the child line left a trail: %1").arg(after.pixelColor(120, 30).name())));
	QVERIFY2(after.pixelColor(30, 30) == sheet,
	         qPrintable(QString("the parent left a trail: %1").arg(after.pixelColor(30, 30).name())));
	QVERIFY2(after.pixelColor(120, 80) != sheet, "the child line is missing at its new place");
	QVERIFY2(after.pixelColor(30, 80) != sheet, "the parent is missing at its new place");
}

/**
	The same, for a child whose geometry is set while its parent is
	painted, as a Terminal does with its help lines: the view must record
	where the child was painted, not where it was before the paint, or
	the next move erases the wrong place. Two moves, because the first
	paint after a move is where the child gets its new geometry.
*/
void tst_qetpalette::paletteViewErasesChildrenMovedWhilePainting_data()
{
	addPaletteRows();
}

void tst_qetpalette::paletteViewErasesChildrenMovedWhilePainting()
{
	QFETCH(QPalette, palette);
	QApplication::setStyle(QStyleFactory::create("Fusion"));
	QApplication::setPalette(palette);

	QGraphicsScene scene(0, 0, 200, 120);
	scene.setBackgroundBrush(Qt::white);
	PaintTimeHelpLine *parent = new PaintTimeHelpLine(scene.sceneRect());
	scene.addItem(parent);
	parent->setPos(20, 20);

	ProbeView view(&scene);
	showAsSheet(view);
	QVERIFY(QTest::qWaitForWindowExposed(&view));
	QTRY_VERIFY(view.paints >= 1);
	QScreen *screen = view.screen();
	const WId window = view.window()->winId();
	const QColor sheet = sheetColor(screen->grabWindow(window, 0, 0, 200, 120).toImage());

	int from = view.paint_rects.size();
	parent->setPos(20, 50);
	QTRY_VERIFY(view.paint_rects.size() > from);
	QTRY_VERIFY2(screen->grabWindow(window, 0, 0, 200, 120).toImage().pixelColor(120, 60) != sheet,
	             "the line did not follow the parent");

	from = view.paint_rects.size();
	parent->setPos(20, 80);
	QTRY_VERIFY(view.paint_rects.size() > from);
	QVERIFY2(!view.fullyRepaintedSince(from), "the move repainted the whole viewport");
	QImage after;
	QTRY_VERIFY2((after = screen->grabWindow(window, 0, 0, 200, 120).toImage()).pixelColor(120, 90) != sheet,
	             "the line is missing at its new place");
	QVERIFY2(after.pixelColor(120, 60) == sheet,
	         qPrintable(QString("the line left a trail: %1").arg(after.pixelColor(120, 60).name())));
	QVERIFY2(after.pixelColor(120, 30) == sheet,
	         qPrintable(QString("the first line was never erased: %1").arg(after.pixelColor(120, 30).name())));
}

namespace {
	/// A view that tints its items, as DiagramView does on a dark sheet
	class TintingView : public PaletteGraphicsView
	{
		public:
			using PaletteGraphicsView::PaletteGraphicsView;
		protected:
			QET::Palette::SheetInk sheetInk() const override
			{
				return {Qt::black, Qt::white, Qt::white, Qt::white, Qt::white, Qt::white};
			}
	};

	enum class Stacking {
		TopLevel, Child, ChildOfTransparentParent, HiddenChild, StacksBehindParent,
		EqualZAfterRemoval
	};

	QGraphicsRectItem *filledRect(const QRectF &rect, const QColor &color,
	                              QGraphicsItem *parent = nullptr)
	{
		QGraphicsRectItem *item = new QGraphicsRectItem(rect, parent);
		item->setPen(Qt::NoPen);
		item->setBrush(color);
		return item;
	}

	/// 'g' or 'b' for a green or blue pixel, '-' for anything else
	char hueAt(const QImage &image, const QPoint &at)
	{
		const QColor c = image.pixelColor(at);
		if (c.green() > c.red() + 40 && c.green() > c.blue() + 40) return 'g';
		if (c.blue() > c.red() + 40 && c.blue() > c.green() + 40) return 'b';
		return '-';
	}

	void showSquare(QGraphicsView &view)
	{
		view.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		view.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		view.resize(300, 300);
		view.show();
	}

	/// Shows \a at in \a view, with the whole scene or zoomed in on it
	void frame(QGraphicsView &view, const QPointF &at, bool whole_scene)
	{
		if (whole_scene)
			view.fitInView(view.scene()->sceneRect().adjusted(-20, -20, 20, 20),
			               Qt::KeepAspectRatio);
		else {
			view.resetTransform();
			view.scale(2, 2);
			view.centerOn(at);
		}
	}
}

/**
	The dark view shows the same item on top as Qt does (#2121). Items
	overlap with the lower one painted last when the list is taken in
	the order the scene keeps it in, which under NoIndex is the order
	the items were added in or, after a removal, their address order.
	With the whole scene in view, QGraphicsView hands drawItems() that
	list unsorted; zoomed in, sorted. Both are checked, on the plain
	inverted path and on the tinted one DiagramView takes, against a
	QGraphicsView showing the same scene.
*/
void tst_qetpalette::paletteViewKeepsStackingOrder_data()
{
	QTest::addColumn<int>("stacking");
	QTest::addColumn<char>("on_top");
	QTest::addColumn<bool>("whole_scene");
	QTest::addColumn<bool>("tinted");

	const struct { const char *name; Stacking stacking; char on_top; } cases[] = {
		{"higher z added first",        Stacking::TopLevel,           'b'},
		{"child of higher z",           Stacking::Child,              'b'},
		{"child of a transparent parent", Stacking::ChildOfTransparentParent, 'b'},
		{"higher z with a hidden child", Stacking::HiddenChild,       'b'},
		{"child stacks behind parent",  Stacking::StacksBehindParent, 'g'},
		{"equal z after a removal",     Stacking::EqualZAfterRemoval, 'g'},
	};
	for (const auto &c : cases)
		for (bool whole_scene : {true, false})
			for (bool tinted : {false, true})
				QTest::addRow("%s, %s, %s", c.name,
				              whole_scene ? "whole scene" : "zoomed in",
				              tinted ? "tinted" : "inverted")
					<< int(c.stacking) << c.on_top << whole_scene << tinted;
}

void tst_qetpalette::paletteViewKeepsStackingOrder()
{
	QFETCH(int, stacking);
	QFETCH(char, on_top);
	QFETCH(bool, whole_scene);
	QFETCH(bool, tinted);
	QApplication::setStyle(QStyleFactory::create("Fusion"));
	QApplication::setPalette(QET::Palette::fusionDark());

	const QColor blue(0, 0, 255), green(0, 200, 0);
	QGraphicsScene scene(0, 0, 400, 400);
	scene.setItemIndexMethod(QGraphicsScene::NoIndex);
	QList<QPointF> probes;
	switch (Stacking(stacking)) {
		case Stacking::TopLevel:
		case Stacking::Child:
		case Stacking::ChildOfTransparentParent:
		case Stacking::HiddenChild: {
			// Blue is added first with the higher z, the green sheet
			// after it with the lower z. A hidden child, such as the
			// number of a wire that does not show it, must not move
			// its parent.
			QGraphicsItem *front;
			if (Stacking(stacking) == Stacking::Child
			    || Stacking(stacking) == Stacking::ChildOfTransparentParent) {
				front = filledRect(QRectF(0, 0, 1, 1), Qt::transparent);
				QGraphicsItem *child = filledRect(QRectF(150, 150, 100, 100), blue, front);
					// Left out of Qt's area query, unlike its child
				if (Stacking(stacking) == Stacking::ChildOfTransparentParent) {
					front->setOpacity(0);
					child->setFlag(QGraphicsItem::ItemIgnoresParentOpacity);
				}
			} else {
				front = filledRect(QRectF(150, 150, 100, 100), blue);
			}
			if (Stacking(stacking) == Stacking::HiddenChild)
				filledRect(QRectF(160, 160, 10, 10), blue, front)
					->setVisible(false);
			front->setZValue(10);
			scene.addItem(front);
			QGraphicsRectItem *back = filledRect(QRectF(20, 20, 360, 360), green);
			back->setZValue(-4);
			scene.addItem(back);
			probes << QPointF(200, 200);
			break;
		}
		case Stacking::StacksBehindParent: {
			// The scene lists the green parent before its blue child,
			// which stacks behind it.
			QGraphicsRectItem *parent = filledRect(QRectF(20, 20, 360, 360), green);
			filledRect(QRectF(150, 150, 100, 100), blue, parent)
				->setFlag(QGraphicsItem::ItemStacksBehindParent);
			scene.addItem(parent);
			probes << QPointF(200, 200);
			break;
		}
		case Stacking::EqualZAfterRemoval: {
			// With equal z the item added last is on top: each green
			// covers its blue. The removal makes the scene sort its
			// list by address, and each green is allocated before its
			// blue, so it usually comes first there.
			QList<QGraphicsRectItem *> greens, blues;
			for (int i = 0; i < 8; ++i) {
				const QRectF cell(20 + (i % 4) * 90, 20 + (i / 4) * 180, 80, 160);
				greens << filledRect(cell, green);
				blues << filledRect(cell.adjusted(10, 10, -10, -10), blue);
				probes << cell.center();
			}
			for (int i = 0; i < 8; ++i) {
				scene.addItem(blues.at(i));
				scene.addItem(greens.at(i));
			}
			delete scene.addRect(0, 0, 1, 1);
				// The case shows the bug only if the list now has a
				// green before its blue: it depends on the allocator
			const QList<QGraphicsItem *> listed = scene.items();
			bool out_of_order = false;
			for (int i = 0; i < 8; ++i)
				out_of_order |= listed.indexOf(greens.at(i))
				                < listed.indexOf(blues.at(i));
			if (whole_scene && !out_of_order)
				QSKIP("The allocator left the scene's list in order");
			break;
		}
	}

	QGraphicsView reference(&scene);
	std::unique_ptr<PaletteGraphicsView> view(
		tinted ? new TintingView(&scene) : new PaletteGraphicsView(&scene));
	showSquare(reference);
	showSquare(*view);
	QVERIFY(QTest::qWaitForWindowExposed(&reference));
	QVERIFY(QTest::qWaitForWindowExposed(view.get()));
	QVERIFY(view->invertsLightness());

	for (const QPointF &at : probes) {
		frame(reference, at, whole_scene);
		frame(*view, at, whole_scene);
		const QPoint pixel = view->mapFromScene(at);
		const char in_reference = hueAt(reference.viewport()->grab().toImage(),
		                                pixel);
		const char shown = hueAt(view->viewport()->grab().toImage(), pixel);
		QCOMPARE(in_reference, on_top);
		QCOMPARE(shown, in_reference);
	}
}

/**
	The inversion runs on every repaint of the folio, so a 4K viewport
	has to cost a few milliseconds. Reported, not asserted: the bound
	depends on the build box.
*/
void tst_qetpalette::invertLightnessSpeed()
{
	QImage image(3840, 2000, QImage::Format_RGB32);
	image.fill(Qt::white);
	QBENCHMARK {
		QET::Palette::invertLightness(image, QColor(30, 30, 30), QColor(220, 220, 220));
	}
}

/**
	A widget with a style sheet keeps the palette QStyleSheetStyle
	resolved when the sheet was applied: after QApplication::setPalette()
	it is still drawn in the old colors, which is what the folio tab bar
	showed after a live light/dark switch. refreshStyleSheets() brings
	it in line. Both directions are checked.
*/
void tst_qetpalette::styleSheetWidgetsFollowPaletteChange()
{
	QApplication::setStyle(QStyleFactory::create("Fusion"));
	QApplication::setPalette(QET::Palette::fusionLight());

	QWidget top;
	auto *layout = new QHBoxLayout(&top);
	auto *tabs = new QTabWidget;
	tabs->addTab(new QWidget, "1");
	tabs->setStyleSheet("QTabBar::scroller {width: 0px;}");   // as sources/projectview.cpp
	auto *button = new QToolButton;
	button->setText("+");
	button->setAutoRaise(true);
	tabs->setCornerWidget(button, Qt::TopRightCorner);
	auto *plain = new QLabel("plain");
	plain->setAutoFillBackground(true);
	layout->addWidget(tabs);
	layout->addWidget(plain);
	top.resize(300, 120);
	top.show();
	QVERIFY(QTest::qWaitForWindowExposed(&top));

	// The most frequent color of a widget's rendering: its background.
	auto background = [](QWidget *w) {
		const QImage image = w->grab().toImage();
		QHash<QRgb, int> histogram;
		for (int y = 0; y < image.height(); ++y)
			for (int x = 0; x < image.width(); ++x)
				++histogram[image.pixel(x, y)];
		QRgb best = 0;
		int count = -1;
		for (auto it = histogram.cbegin(); it != histogram.cend(); ++it)
			if (it.value() > count) { count = it.value(); best = it.key(); }
		return best;
	};
	auto window = [](const QPalette &p) { return p.color(QPalette::Active, QPalette::Window).rgb(); };

	for (const QPalette &palette : {QET::Palette::fusionDark(), QET::Palette::fusionLight()})
	{
		QApplication::setPalette(palette);
		QTest::qWait(50);
		QCOMPARE(background(plain), window(palette));
		// Qt leaves the style-sheet widget behind; this is the defect.
		QVERIFY2(background(button) != window(palette), "Qt now updates style-sheet widgets itself; refreshStyleSheets() is redundant");

		QET::Palette::refreshStyleSheets();
		QTest::qWait(50);
		QCOMPARE(background(button), window(palette));
	}
}

/**
	@brief tst_qetpalette::tintLayerKeepsColorsPaleOrNot
	tintLayer() redraws gray in the ink and leaves colors alone -- also
	pale ones, whose channels lie close together near white (a light blue
	fill), which a spread measured against the alpha alone took for gray.
*/
void tst_qetpalette::tintLayerKeepsColorsPaleOrNot()
{
	const QColor sheet(Qt::black), ink(Qt::white);
	auto tinted = [&](const QColor &c) {
		QImage image(1, 1, QImage::Format_ARGB32_Premultiplied);
		image.setPixelColor(0, 0, c);
		QET::Palette::tintLayer(image, sheet, ink);
		return image.pixelColor(0, 0);
	};
	QCOMPARE(tinted(Qt::black), ink);
	QCOMPARE(tinted(Qt::white), sheet);
	QCOMPARE(tinted(QColor(128, 128, 128)).red(), 127);
		//An antialiased gray edge near white is still gray
	QVERIFY(tinted(QColor(250, 251, 252)).red() < 10);
		//Colors stay, pale or full
	QCOMPARE(tinted(QColor(220, 240, 255)), QColor(220, 240, 255));
	QCOMPARE(tinted(QColor(255, 230, 230)), QColor(255, 230, 230));
	QCOMPARE(tinted(QColor(255, 0, 0)), QColor(255, 0, 0));
	QCOMPARE(tinted(QColor(69, 137, 255)), QColor(69, 137, 255));
}

/**
	@brief tst_qetpalette::pickAndHighlightStandOutInDarkMode
	Red conductors in the dark mode: a pick is magenta there and a
	highlight green; elsewhere red and blue, as before.
*/
void tst_qetpalette::pickAndHighlightStandOutInDarkMode()
{
	const auto dark_mode = QET::Palette::sheetInk(Qt::black, true);
	const auto one_ink = QET::Palette::sheetInk(Qt::black, false);
	QCOMPARE(QET::Palette::pickedColor({}), QColor(Qt::red));
	QCOMPARE(QET::Palette::pickedColor(one_ink), QColor(Qt::red));
	QCOMPARE(QET::Palette::pickedColor(dark_mode), QColor(255, 0, 255));
	QCOMPARE(QET::Palette::highlightColor({}), QColor(69, 137, 255));
	QCOMPARE(QET::Palette::highlightColor(dark_mode), QColor(0, 210, 0));
		//Both are bright, so they differ in hue rather than in lightness
	const int apart = qAbs(QET::Palette::pickedColor(dark_mode).hsvHue() - dark_mode.wires.hsvHue());
	QVERIFY(qMin(apart, 360 - apart) >= 45);
}

int main(int argc, char **argv)
{
	// Widgets are painted for real, on Qt's offscreen platform so the test
	// runs the same on a build box and on a desktop.
	if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
		qputenv("QT_QPA_PLATFORM", "offscreen");
	QApplication app(argc, argv);
	tst_qetpalette test;
	QTEST_SET_MAIN_SOURCE_PATH
	return QTest::qExec(&test, argc, argv);
}

#include "tst_qetpalette.moc"
