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
	The dialog that picks a symbol from the collections (Replace the
	symbols, opening one in the element editor, a device type's symbol)
	has a search field, as the collections panel has: what does not match
	is hidden, the first symbol found is picked, so Enter opens it.
*/
#include "qetapptest.h"
#include "ElementsCollection/elementcollectionitem.h"
#include "ElementsCollection/elementscollectionmodel.h"
#include "elementdialog.h"
#include "qetapp.h"

#include <QLineEdit>
#include <QSignalSpy>
#include <QTreeView>
#include <QtTest>

class tst_ElementDialogSearch : public QObject
{
	Q_OBJECT

	private:
		QString m_collection;
		QString file(const QString &relative) const { return QDir(m_collection).filePath(relative); }

		void write(const QString &relative, const QString &name)
		{
			QDir().mkpath(QFileInfo(file(relative)).path());
			QFile out(file(relative));
			QVERIFY(out.open(QIODevice::WriteOnly));
			out.write(QStringLiteral(
				R"(<definition type="element" link_type="simple" width="20" height="20" hotspot_x="10" hotspot_y="10">)"
				R"(<names><name lang="en">%1</name></names>)"
				R"(<description><line x1="-5" y1="0" x2="5" y2="0" style="line-style:normal;line-weight:normal;filling:none;color:black"/>)"
				R"(<terminal x="0" y="-10" orientation="n"/></description></definition>)")
					.arg(name).toUtf8());
		}

		void writeFolder(const QString &relative, const QString &name)
		{
			QDir().mkpath(file(relative));
			QFile out(file(relative + QStringLiteral("/qet_directory")));
			QVERIFY(out.open(QIODevice::WriteOnly));
			out.write(QStringLiteral(R"(<qet-directory><names><name lang="en">%1</name></names></qet-directory>)")
					   .arg(name).toUtf8());
		}

		static QModelIndex find(QAbstractItemModel *model, const QString &name,
					const QModelIndex &parent = QModelIndex())
		{
			for (int row = 0 ; row < model->rowCount(parent) ; ++row) {
				const QModelIndex index = model->index(row, 0, parent);
				if (index.data(Qt::DisplayRole).toString() == name)
					return index;
				const QModelIndex below = find(model, name, index);
				if (below.isValid())
					return below;
			}
			return {};
		}

		static bool shown(QTreeView *view, const QModelIndex &index)
		{
			for (QModelIndex i = index ; i.isValid() ; i = i.parent())
				if (view->isRowHidden(i.row(), i.parent()))
					return false;
			return true;
		}

		struct Open
		{
			ElementDialog dialog;
			QLineEdit *field = nullptr;
			QTreeView *view = nullptr;
			ElementsCollectionModel *model = nullptr;
		};

		static void open(Open &o)
		{
			o.field = o.dialog.findChild<QLineEdit *>();
			o.view = o.dialog.findChild<QTreeView *>();
			o.model = o.dialog.findChild<ElementsCollectionModel *>();
			QVERIFY(o.field && o.view && o.model);
		}

		static void waitLoaded(ElementsCollectionModel *model)
		{
			QSignalSpy loaded(model, &ElementsCollectionModel::loadingFinished);
			QVERIFY(loaded.wait(QetTestTimeout));
		}

		static constexpr int QetTestTimeout = 20000;

	private slots:
		void initTestCase()
		{
				//The user collection: it lives in the test's own folder
			m_collection = QETApp::customElementsDir();
			QVERIFY(!m_collection.isEmpty());
			writeFolder(QStringLiteral("installation"), QStringLiteral("Installation"));
			write(QStringLiteral("installation/splice_5.elmt"), QStringLiteral("Splicing connector 5 way"));
			writeFolder(QStringLiteral("motors"), QStringLiteral("Motors"));
			write(QStringLiteral("motors/motor.elmt"), QStringLiteral("Three phase motor"));
		}

		void hidesWhatDoesNotMatchAndPicksTheFirst()
		{
			Open o;
			open(o);
			waitLoaded(o.model);
			const QModelIndex splice = find(o.model, QStringLiteral("Splicing connector 5 way"));
			const QModelIndex motor = find(o.model, QStringLiteral("Three phase motor"));
			QVERIFY(splice.isValid() && motor.isValid());

			QTest::keyClicks(o.field, QStringLiteral("splic"));
			QTRY_VERIFY(!shown(o.view, motor));
			QVERIFY(shown(o.view, splice));
			QVERIFY(o.view->isExpanded(splice.parent()));
			QCOMPARE(o.dialog.location().collectionPath(), QStringLiteral("custom://installation/splice_5.elmt"));
		}

		void twoLettersChangeNothing()
		{
			Open o;
			open(o);
			waitLoaded(o.model);
			const QModelIndex motor = find(o.model, QStringLiteral("Three phase motor"));
			QTest::keyClicks(o.field, QStringLiteral("sp"));
			QTest::qWait(500);
			QVERIFY(shown(o.view, motor));
			QVERIFY(o.dialog.location().isNull());
		}

		void plusFindsBoth()
		{
			Open o;
			open(o);
			waitLoaded(o.model);
			QTest::keyClicks(o.field, QStringLiteral("splic+motor"));
			QTest::qWait(500);
			QVERIFY(shown(o.view, find(o.model, QStringLiteral("Splicing connector 5 way"))));
			QVERIFY(shown(o.view, find(o.model, QStringLiteral("Three phase motor"))));
		}

		void anEmptyFieldShowsAllAgain()
		{
			Open o;
			open(o);
			waitLoaded(o.model);
			const QModelIndex motor = find(o.model, QStringLiteral("Three phase motor"));
			QTest::keyClicks(o.field, QStringLiteral("splic"));
			QTRY_VERIFY(!shown(o.view, motor));
			o.field->selectAll();
			QTest::keyClick(o.field, Qt::Key_Backspace);
			QTRY_VERIFY(shown(o.view, motor));
		}

		void typedWhileLoadingSearchesWhenLoaded()
		{
			Open o;
			open(o);
			QSignalSpy loaded(o.model, &ElementsCollectionModel::loadingFinished);
			QTest::keyClicks(o.field, QStringLiteral("motor"));
			QVERIFY(loaded.count() || loaded.wait(QetTestTimeout));
			QTRY_COMPARE(o.dialog.location().collectionPath(), QStringLiteral("custom://motors/motor.elmt"));
			QVERIFY(!shown(o.view, find(o.model, QStringLiteral("Splicing connector 5 way"))));
		}

		void enterOpensWhatWasPicked()
		{
			Open o;
			open(o);
			waitLoaded(o.model);
			QTest::keyClicks(o.field, QStringLiteral("motor"));
			QTRY_VERIFY(!o.dialog.location().isNull());
			QSignalSpy accepted(&o.dialog, &QDialog::accepted);
			o.dialog.show();
			o.field->setFocus();
			QTest::keyClick(o.field, Qt::Key_Return);
			QCOMPARE(accepted.count(), 1);
		}
};

QET_APP_TEST_MAIN(tst_ElementDialogSearch)
#include "tst_elementdialogsearch.moc"
