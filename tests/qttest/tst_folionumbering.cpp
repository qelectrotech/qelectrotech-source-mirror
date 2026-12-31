// SPDX-License-Identifier: GPL-2.0-or-later
#include "autoNum/numerotationcontext.h"
#include "autoNum/ui/folioautonumbering.h"
#include "autoNum/ui/selectautonumw.h"
#include "diagram.h"
#include "projectview.h"
#include "qetapptest.h"
#include "qetgraphicsitem/ViewItem/projectdbmodel.h"
#include "qetproject.h"
#include "titleblockproperties.h"
#include "ui/configpage/projectconfigpages.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalSpy>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#include <QUndoStack>

/**
	The folios are numbered from the "Sheet Auto Numbering" page of the
	project properties: the title blocks, the tabs and a summary all show the
	numbers at once, applying the numbering again gives the same ones, and one
	undo takes them back.
*/
class tst_folionumbering : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;
	int m_opened = 0;
	QETProject *m_project = nullptr;

	static NumerotationContext rule(int value)
	{
		NumerotationContext context;
		context.addValue(QStringLiteral("string"), QStringLiteral("PID-"), 1);
		context.addValue(QStringLiteral("unit"), value, 1);
		return context;
	}

	QString nextValue() const
	{
		return m_project->folioAutoNum(QStringLiteral("Rule")).itemAt(1).at(1);
	}

	QStringList numbers() const
	{
		QStringList list;
		for (Diagram *d : m_project->folios())
			list << d->border_and_titleblock.finalfolio();
		return list;
	}

	QStringList summary() const
	{
		ProjectDBModel model(m_project);
		model.setQuery(QStringLiteral("SELECT folio, title FROM project_summary_view ORDER BY pos"));
		QStringList list;
		for (int row = 0 ; row < model.rowCount() ; ++row)
			list << model.data(model.index(row, 0), Qt::DisplayRole).toString();
		return list;
	}

	QStringList tabs() const
	{
		QStringList list;
		for (QTabWidget *tab : QetAppTest::editor()->currentProjectView()->findChildren<QTabWidget *>()) {
			if (tab->count() != m_project->folios().size()) continue;
			for (int i = 0 ; i < tab->count() ; ++i)
				list << tab->tabText(i).section(QStringLiteral(" - "), 0, 0);
			break;
		}
		return list;
	}

		/// Apply "Rule" to the folios @p from to @p to, as the page does
	bool apply(int from, int to)
	{
		ProjectAutoNumConfigPage page(m_project);
		auto *w = page.findChild<FolioAutonumberingW *>();
		w->findChild<QRadioButton *>("m_autonumber_tabs_rb")->click();
		w->findChild<QComboBox *>("m_autonums_cb")->setCurrentText(QStringLiteral("Rule"));
		w->findChild<QComboBox *>("m_from_cb")->setCurrentIndex(from + 1);
		w->findChild<QComboBox *>("m_to_cb")->setCurrentIndex(to - from - 1);
		QPushButton *button = w->findChild<QDialogButtonBox *>("buttonBox")->button(QDialogButtonBox::Apply);
		if (!button->isEnabled()) return false;
		button->click();
		return true;
	}

		/// Type @p text in the folio field of the folio @p index
	void setFolio(int index, const QString &text)
	{
		BorderTitleBlock &block = m_project->folios().at(index)->border_and_titleblock;
		TitleBlockProperties properties = block.exportTitleBlock();
		properties.folio = text;
		block.importTitleBlock(properties);
		QCOMPARE(numbers().at(index), text);
	}

private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
		QVERIFY(m_dir.isValid());
			//The tabs show the folio field rather than the position
		QSettings().setValue(QStringLiteral("genericpanel/folio"), true);
	}

	void init()
	{
		const QString path = m_dir.filePath(QStringLiteral("project%1.qet").arg(++m_opened));
		{
			QETProject project;
			for (int i = 0 ; i < 4 ; ++i) {
				BorderTitleBlock &block = project.addNewDiagram()->border_and_titleblock;
				TitleBlockProperties properties = block.exportTitleBlock();
				properties.title = QStringLiteral("Sheet %1").arg(i);
				properties.folio = QStringLiteral("%id/%total");
				block.importTitleBlock(properties);
			}
			project.addFolioAutoNum(QStringLiteral("Rule"), rule(1));
			project.setFilePath(path);
			QVERIFY(project.write().isOk());
		}
		QVERIFY(QetAppTest::editor()->openAndAddProject(path, false));
		QetAppTest::editor()->show();
		QCoreApplication::processEvents();
		m_project = QetAppTest::editor()->currentProjectView()->project();
		QCOMPARE(numbers(), QStringList({"1/4", "2/4", "3/4", "4/4"}));
	}

	void cleanup()
	{
		m_project->undoStack()->setClean();
		m_project->setModified(false);
		QetAppTest::editor()->closeProject(m_project);
		m_project = nullptr;
		QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		QCoreApplication::processEvents();
	}

	void theNumbersShowEverywhere()
	{
		QVERIFY(!m_project->projectWasModified());
		QVERIFY(apply(0, 2));
		const QStringList wanted({"PID-1", "PID-2", "PID-3", "4/4"});
		QCOMPARE(numbers(), wanted);
		QCOMPARE(summary(), wanted);
		QCOMPARE(tabs(), wanted);
		QVERIFY(m_project->projectWasModified());
	}

		/// Numbering a folio does not need its drawing. Without the page,
		/// which builds every folio when it is made.
	void numberingBuildsNoFolio()
	{
		const int unbuilt = m_project->unloadedFolioCount();
		QVERIFY(unbuilt > 0);
		m_project->autoFolioNumberingSelectedFolios(0, 3, QStringLiteral("Rule"));
		const QStringList wanted({"PID-1", "PID-2", "PID-3", "PID-4"});
		QCOMPARE(numbers(), wanted);
		QCOMPARE(summary(), wanted);
		QCOMPARE(tabs(), wanted);
		QCOMPARE(m_project->unloadedFolioCount(), unbuilt);
		m_project->undoStack()->undo();
		QCOMPARE(summary(), QStringList({"1/4", "2/4", "3/4", "4/4"}));
		QCOMPARE(m_project->unloadedFolioCount(), unbuilt);
	}

	void oneUndoTakesThemBack()
	{
		const QStringList before = numbers();
		QVERIFY(apply(0, 3));
		QCOMPARE(m_project->undoStack()->count(), 1);
		m_project->undoStack()->undo();
		QCOMPARE(numbers(), before);
		QCOMPARE(summary(), before);
		QCOMPARE(tabs(), before);
		QCOMPARE(nextValue(), QStringLiteral("1"));
		QVERIFY(!m_project->projectWasModified());
		m_project->undoStack()->redo();
		QCOMPARE(numbers(), QStringList({"PID-1", "PID-2", "PID-3", "PID-4"}));
		QCOMPARE(tabs(), numbers());
		QCOMPARE(nextValue(), QStringLiteral("5"));
	}

	void applyingAgainGivesTheSameNumbers()
	{
		QVERIFY(apply(0, 2));
		const QStringList wanted = numbers();
		QVERIFY(apply(0, 2));
		QCOMPARE(numbers(), wanted);
		QCOMPARE(nextValue(), QStringLiteral("4"));
			//Nothing changed: nothing to undo
		QCOMPARE(m_project->undoStack()->count(), 1);

			//A part of them, then one more
		QVERIFY(apply(1, 2));
		QCOMPARE(numbers(), wanted);
		QVERIFY(apply(2, 3));
		QCOMPARE(numbers(), QStringList({"PID-1", "PID-2", "PID-3", "PID-4"}));
		QVERIFY(apply(0, 1));
		QCOMPARE(nextValue(), QStringLiteral("5"));
	}

	void aNumberHeldByAnotherFolioIsNotGivenTwice()
	{
			//Folios 1 to 3 have PID-1 to PID-3, the first one has none
		QVERIFY(apply(1, 3));
		QCOMPARE(numbers(), QStringList({"1/4", "PID-1", "PID-2", "PID-3"}));
		QVERIFY(apply(0, 2));
		QCOMPARE(numbers(), QStringList({"PID-1", "PID-2", "PID-4", "PID-3"}));
		QCOMPARE(nextValue(), QStringLiteral("5"));
		QVERIFY(apply(0, 3));
		QCOMPARE(numbers(), QStringList({"PID-1", "PID-2", "PID-3", "PID-4"}));
		QCOMPARE(nextValue(), QStringLiteral("5"));
	}

	void aNumberTypedInTheRuleIsKept_data()
	{
		QTest::addColumn<int>("value");
		QTest::newRow("further on") << 10;
		QTest::newRow("back on one given") << 2;
		QTest::newRow("back to the start") << 1;
	}

	void aNumberTypedInTheRuleIsKept()
	{
		QFETCH(int, value);
		QVERIFY(apply(0, 3));
		m_project->addFolioAutoNum(QStringLiteral("Rule"), rule(value));
		QVERIFY(apply(0, 3));
		QStringList wanted;
		for (int i = 0 ; i < 4 ; ++i) wanted << QStringLiteral("PID-%1").arg(value + i);
		QCOMPARE(numbers(), wanted);
		QCOMPARE(nextValue(), QString::number(value + 4));
	}

		/// Going back to 1 for a part of the folios: the numbering goes on
		/// after the numbers the other ones have
	void goingBackForAPartOfTheFolios()
	{
		const QStringList wanted({"PID-1", "PID-2", "PID-3", "PID-4"});
		QVERIFY(apply(0, 3));
		m_project->addFolioAutoNum(QStringLiteral("Rule"), rule(1));
		for (int again = 0 ; again < 3 ; ++again) {
			QVERIFY(apply(0, 1));
			QCOMPARE(numbers(), wanted);
			QCOMPARE(nextValue(), QStringLiteral("5"));
		}
	}

		/// Starting over for other folios, one series for each part of a
		/// project, is obeyed, and applying it again changes nothing
	void aSecondSeriesCanStartOver()
	{
		QVERIFY(apply(0, 1));
		m_project->addFolioAutoNum(QStringLiteral("Rule"), rule(1));
		for (int again = 0 ; again < 2 ; ++again) {
			QVERIFY(apply(2, 3));
			QCOMPARE(numbers(), QStringList({"PID-1", "PID-2", "PID-1", "PID-2"}));
			QCOMPARE(nextValue(), QStringLiteral("3"));
		}
	}

		/// As above, on a number the first series has gone past
	void aShorterSecondSeriesCanStartOver()
	{
		QVERIFY(apply(0, 2));
		m_project->addFolioAutoNum(QStringLiteral("Rule"), rule(1));
		for (int again = 0 ; again < 2 ; ++again) {
			m_project->autoFolioNumberingSelectedFolios(3, 3, QStringLiteral("Rule"));
			QCOMPARE(numbers(), QStringList({"PID-1", "PID-2", "PID-3", "PID-1"}));
			QCOMPARE(nextValue(), QStringLiteral("4"));
			QCOMPARE(m_project->undoStack()->count(), 2);
		}
	}

		/// "a" is the first letter: there is none before it
	void aSecondSeriesOfLettersCanStartOver()
	{
		NumerotationContext letters;
		letters.addValue(QStringLiteral("alpha"), QStringLiteral("a"), 1);
		m_project->addFolioAutoNum(QStringLiteral("Rule"), letters);
		QVERIFY(apply(0, 1));
		QCOMPARE(numbers(), QStringList({"a", "b", "3/4", "4/4"}));
		m_project->addFolioAutoNum(QStringLiteral("Rule"), letters);
		for (int again = 0 ; again < 2 ; ++again) {
			QVERIFY(apply(2, 3));
			QCOMPARE(numbers(), QStringList({"a", "b", "a", "b"}));
		}
	}

		/// The gap a deleted folio leaves is closed, once and for all
	void theGapOfADeletedFolioIsClosed()
	{
		QVERIFY(apply(0, 3));
		m_project->removeDiagram(m_project->folios().at(1));
		QCOMPARE(numbers(), QStringList({"PID-1", "PID-3", "PID-4"}));
		for (int again = 0 ; again < 3 ; ++again) {
			QVERIFY(apply(0, 2));
			QCOMPARE(numbers(), QStringList({"PID-1", "PID-2", "PID-3"}));
			QCOMPARE(nextValue(), QStringLiteral("4"));
		}
	}

	void aNumberSetByHandIsNotGivenTwice_data()
	{
		QTest::addColumn<QString>("by_hand");
		QTest::addColumn<QStringList>("wanted");
		QTest::addColumn<QString>("next");
		QTest::newRow("among those to give") << "PID-2" << QStringList({"PID-1", "PID-3", "PID-4", "PID-2"}) << "5";
		QTest::newRow("the one to give next") << "PID-4" << QStringList({"PID-1", "PID-2", "PID-3", "PID-4"}) << "5";
		QTest::newRow("further on") << "PID-9" << QStringList({"PID-1", "PID-2", "PID-3", "PID-9"}) << "4";
	}

	void aNumberSetByHandIsNotGivenTwice()
	{
		QFETCH(QString, by_hand);
		QFETCH(QStringList, wanted);
		QFETCH(QString, next);
		setFolio(3, by_hand);
		for (int again = 0 ; again < 3 ; ++again) {
			QVERIFY(apply(0, 2));
			QCOMPARE(numbers(), wanted);
			QCOMPARE(nextValue(), next);
		}
	}

		/// Set by hand once the numbering has reached it
	void aNumberSetByHandLaterDoesNotMoveTheOthers()
	{
		QVERIFY(apply(0, 2));
		setFolio(3, QStringLiteral("PID-4"));
		for (int again = 0 ; again < 2 ; ++again) {
			QVERIFY(apply(0, 2));
			QCOMPARE(numbers(), QStringList({"PID-1", "PID-2", "PID-3", "PID-4"}));
			QCOMPARE(nextValue(), QStringLiteral("5"));
		}
	}

		/// A rule which only has a text gives one number: no other to look for
	void aRuleWithOneNumberEnds()
	{
		NumerotationContext text;
		text.addValue(QStringLiteral("string"), QStringLiteral("X"), 1);
		m_project->addFolioAutoNum(QStringLiteral("Rule"), text);
		setFolio(3, QStringLiteral("X"));
		QVERIFY(apply(0, 1));
		QCOMPARE(numbers(), QStringList({"X", "X", "3/4", "X"}));
	}

		/// Taking a part away or moving one is an edit as any other: applying
		/// the numbering to the folios does not lose it
	void aPartTakenAwayOrMovedIsAnEdit_data()
	{
		QTest::addColumn<QString>("button");
		QTest::newRow("taken away") << "Delete this variable";
		QTest::newRow("moved") << "Move this variable down";
	}

	void aPartTakenAwayOrMovedIsAnEdit()
	{
		QFETCH(QString, button);
		SelectAutonumW editor(2);
		editor.setContext(rule(1));
		QVERIFY(!editor.isModified());
		QSignalSpy edited(&editor, &SelectAutonumW::contextEdited);
		for (QToolButton *b : editor.findChildren<QToolButton *>())
			if (b->toolTip() == button && b->isEnabled()) {
				b->click();
				break;
			}
		QVERIFY(edited.count() > 0);
		QVERIFY(editor.isModified());
	}

	void withoutARuleNothingIsNumbered()
	{
		const QStringList before = numbers();
		m_project->autoFolioNumberingSelectedFolios(0, 3, QString());
		QCOMPARE(numbers(), before);
		QCOMPARE(m_project->undoStack()->count(), 0);
	}

	void aNewRuleCanBeAppliedAtOnce()
	{
		ProjectAutoNumConfigPage page(m_project);
		auto *list = page.findChild<FolioAutonumberingW *>()->findChild<QComboBox *>("m_autonums_cb");
		QCOMPARE(list->count(), 1);
		QTimer::singleShot(0, this, [] {
			if (auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
				dialog->setTextValue(QStringLiteral("Another"));
				dialog->accept();
			}
		});
		QVERIFY(QMetaObject::invokeMethod(&page, "newContextFolio"));
		QCOMPARE(m_project->folioAutoNum().size(), 2);
		QCOMPARE(list->count(), 2);
		QVERIFY(list->findText(QStringLiteral("Another")) >= 0);
			//It is the one being set up
		QCOMPARE(list->currentText(), QStringLiteral("Another"));
	}

		/// The rule set up in the "Sheets" tab is the one offered to number
		/// the folios with, whatever comes first in the list
	void theRuleSetUpIsTheOneApplied()
	{
		NumerotationContext first;
		first.addValue(QStringLiteral("unit"), 1, 1);
		m_project->addFolioAutoNum(QStringLiteral("A first one"), first);
		ProjectAutoNumConfigPage page(m_project);
		auto *w = page.findChild<FolioAutonumberingW *>();
		auto *list = w->findChild<QComboBox *>("m_autonums_cb");
		SelectAutonumW *rules = nullptr;
		for (SelectAutonumW *editor : page.findChildren<SelectAutonumW *>())
			if (editor->contextComboBox()->findText(QStringLiteral("Rule")) >= 0) rules = editor;
		QVERIFY(rules);
		QCOMPARE(list->currentText(), QStringLiteral("A first one"));

			//Chosen, then edited: 10 is the next number
		rules->contextComboBox()->setCurrentText(QStringLiteral("Rule"));
		emit rules->contextComboBox()->textActivated(QStringLiteral("Rule"));
		QCOMPARE(list->currentText(), QStringLiteral("Rule"));
		const auto fields = rules->findChildren<QLineEdit *>("value_field");
		QCOMPARE(fields.size(), 2);
		QLineEdit *value = fields.at(0)->text() == QLatin1String("1") ? fields.at(0) : fields.at(1);
		value->selectAll();
		QTest::keyClicks(value, QStringLiteral("10"));
		rules->findChild<QDialogButtonBox *>("buttonBox")->button(QDialogButtonBox::Apply)->click();
		QCOMPARE(nextValue(), QStringLiteral("10"));
		QCOMPARE(list->currentText(), QStringLiteral("Rule"));

		const auto number = [w] {
			w->findChild<QRadioButton *>("m_autonumber_tabs_rb")->click();
			w->findChild<QComboBox *>("m_from_cb")->setCurrentIndex(2);
			w->findChild<QComboBox *>("m_to_cb")->setCurrentIndex(1);
			w->findChild<QDialogButtonBox *>("buttonBox")->button(QDialogButtonBox::Apply)->click();
		};
		number();
		QCOMPARE(numbers(), QStringList({"1/4", "PID-10", "PID-11", "PID-12"}));

			//Another one chosen by hand is obeyed, and stays chosen
		list->setCurrentText(QStringLiteral("A first one"));
		number();
		QCOMPARE(numbers(), QStringList({"1/4", "1", "2", "3"}));
		QCOMPARE(list->currentText(), QStringLiteral("A first one"));
		QCOMPARE(rules->contextComboBox()->currentText(), QStringLiteral("Rule"));
	}

	void eachColumnHasItsTitle()
	{
		SelectAutonumW editor(2);
			//Longer than the narrow field it is over, as in some languages
		editor.findChild<QLabel *>("increase_label")->setText(QStringLiteral("A rather long title"));
		editor.setContext(rule(1));
		editor.show();
		for (int width : {900, 600, 1200}) {
			editor.resize(width, 400);
			QCoreApplication::processEvents();
			const auto place = [&editor](const char *name) {
				auto *widget = editor.findChild<QWidget *>(QLatin1String(name));
				return widget ? QRect(widget->mapTo(&editor, QPoint()), widget->size()) : QRect();
			};
			for (const auto &column : {std::pair{"type_label", "type_cb"},
									   std::pair{"value_label", "value_field"},
									   std::pair{"increase_label", "increase_spinBox"},
									   std::pair{"modulus_label", "modulus_spinBox"},
									   std::pair{"format_label", "format_le"}}) {
				const QRect title = place(column.first), field = place(column.second);
				QVERIFY2(title.isValid(), column.first);
				QCOMPARE(title.left(), field.left());
				QCOMPARE(title.width(), field.width());
					//Wide enough for the title to be read
				QVERIFY(title.width() >= editor.findChild<QLabel *>(QLatin1String(column.first))->sizeHint().width());
				QVERIFY(title.bottom() < field.top());
			}
		}
	}
};

QET_APP_TEST_MAIN(tst_folionumbering)
#include "tst_folionumbering.moc"
