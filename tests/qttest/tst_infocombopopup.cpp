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
#include "SearchAndReplace/ui/replaceadvanceddialog.h"
#include "editor/elementscene.h"
#include "editor/graphicspart/partdynamictextfield.h"
#include "editor/ui/dynamictextfieldeditor.h"
#include "editor/ui/qetelementeditor.h"
#include "qetgraphicsitem/dynamicelementtextitem.h"
#include "ui/compositetexteditdialog.h"
#include "utils/qetutils.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QScreen>
#include <QStyle>
#include <QStyleFactory>

#include <memory>

/**
	The list of information a text can show is longer than a screen
	(issue #2061). Fusion, Breeze and GTK open a combo box list over the
	box and ignore maxVisibleItems, and on Linux the top of the list could
	open off the screen with its first entries out of reach. The combo
	boxes that show it now open a plain list under the box, 20 rows high
	(QETUtils::fitLongComboList()).
*/
class tst_infocombopopup : public QObject
{
	Q_OBJECT

		/// Open the list of @p combo and check it is a plain list of at
		/// most 20 rows, under the box and on the screen.
	static void checkPopup(QComboBox *combo)
	{
		QVERIFY(combo);
		QVERIFY(combo->isEnabled());
		QVERIFY2(combo->count() > 40,
				 qPrintable(QStringLiteral("only %1 entries: the list no "
										   "longer needs scrolling")
							.arg(combo->count())));

		QStyleOptionComboBox option;
		option.initFrom(combo);
		option.editable = combo->isEditable();
		QVERIFY2(!combo->style()->styleHint(QStyle::SH_ComboBox_Popup,
											 &option, combo),
				 "the list opens over the box");

			//The case of the report: the current entry is near the end
		combo->setCurrentIndex(combo->count() - 1);
		combo->showPopup();
		QAbstractItemView *view = combo->view();
		QWidget *popup = view->window();
		QTRY_VERIFY(popup->isVisible());

		const int row = view->sizeHintForRow(0);
		QVERIFY(row > 0);
		QVERIFY2(popup->height() <= 22 * row,
				 qPrintable(QStringLiteral("list %1 px high, %2 rows of %3 px")
							.arg(popup->height())
							.arg(combo->count()).arg(row)));

		const QRect screen = combo->screen()->availableGeometry();
		const int box_bottom = combo->mapToGlobal(QPoint(0, combo->height())).y();
		QVERIFY2(screen.contains(popup->geometry()),
				 qPrintable(QStringLiteral("list at y %1 to %2, screen %3 to %4")
							.arg(popup->geometry().top())
							.arg(popup->geometry().bottom())
							.arg(screen.top()).arg(screen.bottom())));
		QVERIFY2(popup->geometry().top() >= box_bottom - 1,
				 qPrintable(QStringLiteral("list starts at y %1, over the box "
										   "that ends at y %2")
							.arg(popup->geometry().top()).arg(box_bottom)));

		combo->hidePopup();
		QCOMPARE(combo->maxVisibleItems(), 20);
	}

private slots:
	void initTestCase()
	{
#ifdef Q_OS_MACOS
		QSKIP("macOS keeps its native combo box list");
#endif
			//A style that opens a combo box list over the box, as Breeze
			//and GTK do on the reporter's Linux
		QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
	}

	void fitLongComboList()
	{
		QWidget window;
		auto *combo = new QComboBox(&window);
		for (int i = 0 ; i < 70 ; ++i)
			combo->addItem(QString::number(i));
		QETUtils::fitLongComboList(combo);
		window.show();
		QVERIFY(QTest::qWaitForWindowExposed(&window));

		checkPopup(combo);
	}

	void symbolEditorTextField()
	{
		QETElementEditor window;
		auto *field = new PartDynamicTextField(&window);
		field->setTextFrom(DynamicElementTextItem::ElementInfo);
		window.elementScene()->addItems({field});
		auto editor = std::make_unique<DynamicTextFieldEditor>(&window);
		QVERIFY(editor->setParts({field}));
		editor->show();
		QVERIFY(QTest::qWaitForWindowExposed(editor.get()));

		checkPopup(editor->findChild<QComboBox *>(
					   QStringLiteral("m_elmt_info_cb")));
	}

	void compositeTextDialog()
	{
		CompositeTextEditDialog dialog(QString(), false);
		dialog.show();
		QVERIFY(QTest::qWaitForWindowExposed(&dialog));

		checkPopup(dialog.findChild<QComboBox *>(QStringLiteral("m_info_cb")));
	}

	void advancedReplaceDialog()
	{
		advancedReplaceStruct element;
		element.who = 1;
		replaceAdvancedDialog dialog(element);
		dialog.show();
		QVERIFY(QTest::qWaitForWindowExposed(&dialog));

		checkPopup(dialog.findChild<QComboBox *>(QStringLiteral("m_what_cb")));
	}
};

QET_APP_TEST_MAIN(tst_infocombopopup)
#include "tst_infocombopopup.moc"
