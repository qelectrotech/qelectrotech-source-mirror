// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>

#include <QDomDocument>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QUndoStack>

#include "QPropertyUndoCommand/qpropertyundocommand.h"
#include "dataBase/projectdatabase.h"
#include "diagramcommands.h"
#include "formatpainter.h"
#include "qetapp.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/independenttextitem.h"
#include "qetproject.h"
#include "scripting/qetscriptapi.h"
#include "SearchAndReplace/searchandreplaceworker.h"
#include "titleblock/templatescollection.h"
#include "titleblocktemplate.h"
#include "qetgraphicsitem/qetshapeitem.h"
#include "undocommand/scalegroupcommand.h"
#include "ui/inditextpropertieswidget.h"

#include <QLineEdit>

namespace {
	//A template of one cell and a logo. @p field is the variable it shows
QString templateXml(const QString &name, const QString &field = QStringLiteral("drawingno"),
					const QString &svg = QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"10\" height=\"10\">"
														"<rect width=\"10\" height=\"10\"/></svg>"))
{
	return QStringLiteral(
		"<titleblocktemplate name=\"%1\"><information>Example Ltd</information>"
		"<logos><logo name=\"logo\" type=\"svg\" storage=\"xml\">%3</logo></logos>"
		"<grid rows=\"25;25;\" cols=\"t50%;r100%;\">"
		"<logo row=\"0\" col=\"0\" name=\"l\" resource=\"logo\"/>"
		"<field row=\"0\" col=\"1\" name=\"n\"><value><translation lang=\"en\">%{%2}</translation></value></field>"
		"</grid></titleblocktemplate>").arg(name, field, svg);
}

	//The text of the folio's title block template in use
QString usedTemplate(Diagram *folio)
{
	return folio->border_and_titleblock.titleBlockTemplateName();
}
}

// What a script needs to finish a drawing without editing the file by hand:
// one wire of a potential, a text with a font of its own, a title block
// template from its XML, and the custom fields such a template shows. Each
// is one undo step, and the saved file holds it.
class tst_scripttexttitleblock : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

	QString fixture() const { return QFINDTESTDATA("fixtures/qet_bug_repro_resaved.qet"); }
		//Contacts in a row, wired from one to the next: one potential
	QString potentialFixture() const { return QFINDTESTDATA("fixtures/junction_dot_shared_potential.qet"); }

	//A wire of the first folio with others at its potential
	Conductor *sharedWire(QETProject &project) const
	{
		Diagram *folio = project.folios().first();
		project.buildFolioToShow(folio);
		for (Conductor *c : folio->conductors())
			if (!c->relatedPotentialConductors(true).isEmpty())
				return c;
		return nullptr;
	}

	IndependentTextItem *textOf(Diagram *folio, const QString &text) const
	{
		for (QGraphicsItem *item : folio->items())
			if (auto *t = qgraphicsitem_cast<IndependentTextItem *>(item))
				if (t->toPlainText() == text)
					return t;
		return nullptr;
	}

	private slots:

	void initTestCase()
	{
		QVERIFY(m_dir.isValid());
		QVERIFY(QFile::exists(fixture()));
		QVERIFY(QFile::exists(potentialFixture()));
	}

	/// One wire changes; the others at its potential do not, unlike with
	/// setConductorPropertyByUuid().
	void oneWireOfAPotential()
	{
		QETProject project(potentialFixture());
		QCOMPARE(project.state(), QETProject::Ok);
		Conductor *wire = sharedWire(project);
		QVERIFY(wire);
		const QSet<Conductor *> others = wire->relatedPotentialConductors(true);
		QHash<Conductor *, ConductorProperties> before;
		for (Conductor *c : others) before.insert(c, c->properties());
		const ConductorProperties own = wire->properties();
		const QString uuid = wire->uuid().toString();

		QetScriptApi api(&project);
		const int steps = project.undoStack()->count();
		const QList<std::pair<QString, QString>> changes {
			{QStringLiteral("num"), QStringLiteral("ONE")},
			{QStringLiteral("displaytext"), own.m_show_text ? QStringLiteral("false") : QStringLiteral("true")},
			{QStringLiteral("color"), QStringLiteral("#0000ff")}};
		for (const auto &change : changes) {
			QVERIFY(api.setSingleConductorPropertyByUuid(0, uuid, change.first, change.second));
			QCOMPARE(api.conductorPropertyByUuid(0, uuid, change.first), change.second);
		}
		for (Conductor *c : others)
			QVERIFY(c->properties() == before.value(c));

			//One step each, though they follow one another on one wire
		QCOMPARE(project.undoStack()->count(), steps + 3);
		QVERIFY(api.undo());
		QCOMPARE(api.conductorPropertyByUuid(0, uuid, QStringLiteral("num")), QStringLiteral("ONE"));
		QVERIFY(wire->properties().color == own.color);
		QCOMPARE(wire->properties().m_show_text, !own.m_show_text);
		QVERIFY(api.undo());
		QCOMPARE(wire->properties().m_show_text, own.m_show_text);
		QVERIFY(api.undo());
		QVERIFY(wire->properties() == own);

			//The call for the potential still reaches them all
		QVERIFY(api.setConductorPropertyByUuid(0, uuid, QStringLiteral("num"), QStringLiteral("ALL")));
		for (Conductor *c : others)
			QCOMPARE(c->properties().text, QStringLiteral("ALL"));
	}

	void oneWireRefusals()
	{
		QETProject project(potentialFixture());
		Conductor *wire = sharedWire(project);
		QVERIFY(wire);
		const QString uuid = wire->uuid().toString();
		QetScriptApi api(&project);
		QStringList log;
		api.setLive(&log);
		const int steps = project.undoStack()->count();
		const QString num = QStringLiteral("num"), x = QStringLiteral("x");
		QVERIFY(!api.setSingleConductorPropertyByUuid(0, uuid, QStringLiteral("voltage"), x));
		QVERIFY(!api.setSingleConductorPropertyByUuid(0, uuid, QStringLiteral("color"), QStringLiteral("no colour")));
		QVERIFY(!api.setSingleConductorPropertyByUuid(0, QUuid::createUuid().toString(), num, x));
		QVERIFY(!api.setSingleConductorPropertyByUuid(99, uuid, num, x));
		QCOMPARE(project.undoStack()->count(), steps);

			//A number the formula would write over at once
		QVERIFY(api.setSingleConductorPropertyByUuid(0, uuid, QStringLiteral("formula"), QStringLiteral("F1")));
		QCOMPARE(api.conductorPropertyByUuid(0, uuid, num), QStringLiteral("F1"));
		log.clear();
		QVERIFY(!api.setSingleConductorPropertyByUuid(0, uuid, num, x));
		QVERIFY2(log.join(QString()).contains(QStringLiteral("formula")), qPrintable(log.join(QString())));
	}

	void textFormat_data()
	{
		QTest::addColumn<QString>("align");
		QTest::addColumn<double>("at");		//the part of the width left of x
		QTest::newRow("left") << QStringLiteral("left") << 0.0;
		QTest::newRow("center") << QStringLiteral("center") << 0.5;
		QTest::newRow("right") << QStringLiteral("right") << 1.0;
	}

	/// Size, bold and alignment are there, and the same after a reload: also
	/// for a line so long that its bold is wider than the room an aligned
	/// text gets when its width is measured without the bold.
	void textFormat()
	{
		QFETCH(QString, align);
		QFETCH(double, at);
		QETProject project(fixture());
		QetScriptApi api(&project);
		const int steps = project.undoStack()->count();
		const QString words = QStringLiteral(
			"Example Ltd, pumping station control panel, general arrangement of the "
			"motor circuits and of the field wiring\nsecond");
		const int index = api.addFormattedText(0, words, 300, 200, 14.5, true, align);
		QVERIFY(index >= 0);
		QCOMPARE(project.undoStack()->count(), steps + 1);
		QCOMPARE(api.textContent(0, index), words);

		const QString path = m_dir.filePath(align + QStringLiteral(".qet"));
		QVERIFY(api.save(path));
		QETProject reloaded(path);
		QCOMPARE(reloaded.state(), QETProject::Ok);
		reloaded.buildFolioToShow(reloaded.folios().first());

		for (QETProject *p : {&project, &reloaded}) {
			IndependentTextItem *text = textOf(p->folios().first(), words);
			QVERIFY(text);
			QCOMPARE(text->font().pointSizeF(), 14.5);
			QVERIFY(text->font().bold());
			const QRectF box = text->sceneBoundingRect();
			QVERIFY2(qAbs(box.left() + at * box.width() - 300) < 0.6,
					 qPrintable(QStringLiteral("%1 + %2").arg(box.left()).arg(box.width())));
			QCOMPARE(text->pos().y(), 200.0);
			for (QTextBlock b = text->document()->begin() ; b.isValid() ; b = b.next()) {
				QCOMPARE(b.layout()->lineCount(), 1);
				const Qt::Alignment a = b.blockFormat().alignment();
				QCOMPARE(bool(a & Qt::AlignHCenter), at == 0.5);
				QCOMPARE(bool(a & Qt::AlignRight), at == 1.0);
			}
		}

		QVERIFY(api.undo());
		QVERIFY(!textOf(project.folios().first(), words));
	}

	void alignedTextRewritten_data() { textFormat_data(); }

	/// New words in a text keep its alignment and the point it is aligned
	/// on, on one line each, as made here and as read from a file; undo
	/// gives back the text as it was.
	void alignedTextRewritten()
	{
		QFETCH(QString, align);
		QFETCH(double, at);
		QETProject project(fixture());
		QetScriptApi api(&project);
		const QString first = QStringLiteral("Pump");
		QVERIFY(api.addFormattedText(0, first, 300, 200, 14.5, true, align) >= 0);
		const QString path = m_dir.filePath(align + QStringLiteral("_rewritten.qet"));
		QVERIFY(api.save(path));
		QETProject reloaded(path);
		reloaded.buildFolioToShow(reloaded.folios().first());

		for (QETProject *p : {&project, &reloaded}) {
			QetScriptApi script(p);
			IndependentTextItem *text = textOf(p->folios().first(), first);
			QVERIFY(text);
			const auto xml = [text]() {
				QDomDocument document;
				document.appendChild(text->toXml(document));
				return document.toString();
			};
			const QString before = xml();
			const int steps = p->undoStack()->count();
			for (const QString &words : {
					QStringLiteral("Pumping station control panel, general arrangement\nsecond"),
					QStringLiteral("P")}) {
				const int index = script.textIndex(0, text->uuid().toString());
				QVERIFY(index >= 0);
				QVERIFY(script.setTextContent(0, index, words));
				QCOMPARE(p->undoStack()->count(), steps + 1);
				QCOMPARE(text->toPlainText(), words);
				QVERIFY(text->font().bold());
				const auto check = [&]() {
					const QRectF box = text->sceneBoundingRect();
					QVERIFY2(qAbs(box.left() + at * box.width() - 300) < 0.6,
							 qPrintable(QStringLiteral("%1 + %2").arg(box.left()).arg(box.width())));
					for (QTextBlock b = text->document()->begin() ; b.isValid() ; b = b.next()) {
						QCOMPARE(b.layout()->lineCount(), 1);
						const Qt::Alignment a = b.blockFormat().alignment();
						QCOMPARE(bool(a & Qt::AlignHCenter), at == 0.5);
						QCOMPARE(bool(a & Qt::AlignRight), at == 1.0);
					}
				};
				check();
				if (QTest::currentTestFailed()) return;
				const QString after = xml();
				QVERIFY(script.undo());
				QCOMPARE(xml(), before);
				QVERIFY(script.redo());
				QCOMPARE(xml(), after);
				check();
				if (QTest::currentTestFailed()) return;
				QVERIFY(script.undo());
			}
		}
	}

	/// Search and replace (plain and by pattern) keeps a centred or
	/// right-aligned text so, with its middle or right edge in place, and
	/// undo brings the text back as it was.
	void alignedTextSearchReplaced_data()
	{
		QTest::addColumn<QString>("align");
		QTest::addColumn<double>("at");
		QTest::addColumn<bool>("advanced");
		QTest::addColumn<bool>("window");
		for (bool window : {false, true})
			for (bool advanced : {false, true}) {
				const QString kind = QString(window ? "window" : "script")
						+ (advanced ? ", pattern" : "");
				QTest::newRow(qPrintable(QStringLiteral("center, ") + kind))
						<< QStringLiteral("center") << 0.5 << advanced << window;
				QTest::newRow(qPrintable(QStringLiteral("right, ") + kind))
						<< QStringLiteral("right") << 1.0 << advanced << window;
			}
	}

	void alignedTextSearchReplaced()
	{
		QFETCH(QString, align);
		QFETCH(double, at);
		QFETCH(bool, advanced);
		QFETCH(bool, window);
		QETProject project(fixture());
		QetScriptApi api(&project);
		IndependentTextItem *text = nullptr;
		if (window) {
				//Aligned in the text editor: a width of its own, automatic
			QVERIFY(api.addText(0, QStringLiteral("old"), 300, 200) >= 0);
			text = textOf(project.folios().first(), QStringLiteral("old"));
			QVERIFY(text);
			text->setHtml(QStringLiteral("<p align=\"%1\">Pump</p>").arg(align));
			const QRectF box = text->sceneBoundingRect();
			text->setPos(text->pos() + QPointF(300 - (box.left() + at * box.width()), 0));
		} else {
			QVERIFY(api.addFormattedText(0, QStringLiteral("Pump"), 300, 200, 14.5, false, align) >= 0);
			text = textOf(project.folios().first(), QStringLiteral("Pump"));
			QVERIFY(text);
		}
		const auto xml = [text]() {
			QDomDocument document;
			document.appendChild(text->toXml(document));
			return document.toString();
		};
		const QString before = xml();
		const QString words = QStringLiteral("Pumping station control panel");
		SearchAndReplaceWorker worker;
		if (advanced) {
			worker.m_advanced_struct.who = 3;
			worker.m_advanced_struct.search = QStringLiteral("^Pump$");
			worker.m_advanced_struct.replace = words;
			worker.replaceAdvanced({}, {}, {text}, {});
		} else {
			worker.m_indi_text = words;
			worker.replaceIndiText(text);
		}
		QCOMPARE(text->toPlainText(), words);
		const QRectF box = text->sceneBoundingRect();
		QVERIFY2(qAbs(box.left() + at * box.width() - 300) < 0.6,
				 qPrintable(QStringLiteral("%1 + %2").arg(box.left()).arg(box.width())));
		QCOMPARE(text->lineAlignment(), at == 0.5 ? Qt::Alignment(Qt::AlignHCenter)
												  : Qt::Alignment(Qt::AlignRight));
		QCOMPARE(text->document()->begin().layout()->lineCount(), 1);
			//A text of the window is saved as before, without a width
		QCOMPARE(xml().contains(QStringLiteral("text_width_fit")), !window);
		QCOMPARE(text->fitsWidth(), !window);
			//Where it is once the project is opened again
		const QString path = m_dir.filePath(QStringLiteral("replaced_%1_%2_%3.qet")
											.arg(align).arg(advanced).arg(window));
		QVERIFY(api.save(path));
		{
			QETProject reloaded(path);
			reloaded.buildFolioToShow(reloaded.folios().first());
			IndependentTextItem *read = textOf(reloaded.folios().first(), words);
			QVERIFY(read);
			const QRectF again = read->sceneBoundingRect();
			QVERIFY2(qAbs(again.left() + at * again.width() - 300) < 0.6,
					 qPrintable(QStringLiteral("%1 + %2").arg(again.left()).arg(again.width())));
		}
		project.undoStack()->undo();
		QCOMPARE(xml(), before);
	}

	/// Words typed one key at a time in the live properties panel: the text
	/// stays aligned, and the keys make one undo step back to the old words.
	void alignedTextTypedIsOneStep()
	{
		QETProject project(fixture());
		QetScriptApi api(&project);
		QVERIFY(api.addFormattedText(0, QStringLiteral("Pump"), 300, 200, 0, false,
									 QStringLiteral("center")) >= 0);
		IndependentTextItem *text = textOf(project.folios().first(), QStringLiteral("Pump"));
		QVERIFY(text);
		const QString before = text->toHtml();
		const int steps = project.undoStack()->count();
		for (const QString &words : {QStringLiteral("Pump 1"), QStringLiteral("Pump 12"),
									 QStringLiteral("Pump 123")}) {
			auto *typed = new SetAlignedTextCommand(text, words);
			typed->setMergeable(true);
			project.undoStack()->push(typed);
		}
		QCOMPARE(project.undoStack()->count(), steps + 1);
		QCOMPARE(text->toPlainText(), QStringLiteral("Pump 123"));
		QCOMPARE(text->lineAlignment(), Qt::Alignment(Qt::AlignHCenter));
		project.undoStack()->undo();
		QCOMPARE(text->toHtml(), before);
			//Not merged unless asked: each script call is its own step
		project.undoStack()->push(new SetAlignedTextCommand(text, QStringLiteral("A"), true));
		project.undoStack()->push(new SetAlignedTextCommand(text, QStringLiteral("B"), true));
		QCOMPARE(project.undoStack()->count(), steps + 2);
	}

	/// Typing in the middle of a centred text in the docked panel: the text
	/// moves at each key (it stays centred), and the cursor stays where the
	/// keys go.
	void alignedTextTypedInThePanel_data()
	{
		QTest::addColumn<bool>("window");
		QTest::newRow("script") << false;
		QTest::newRow("window") << true;
	}

	void alignedTextTypedInThePanel()
	{
		QFETCH(bool, window);
		QETProject project(fixture());
		QetScriptApi api(&project);
		IndependentTextItem *text = nullptr;
		if (window) {
			QVERIFY(api.addText(0, QStringLiteral("old"), 300, 200) >= 0);
			text = textOf(project.folios().first(), QStringLiteral("old"));
			QVERIFY(text);
			text->setHtml(QStringLiteral("<p align=\"center\">Pomp</p>"));
				//Centred in the editor is HTML, which the panel does not
				//edit; Search and replace leaves it plain, still centred
			SearchAndReplaceWorker worker;
			worker.m_indi_text = QStringLiteral("Pump");
			worker.replaceIndiText(text);
			QVERIFY(!text->isHtml());
			QVERIFY(!text->fitsWidth());
		} else {
			QVERIFY(api.addFormattedText(0, QStringLiteral("Pump"), 300, 200, 0, false,
										 QStringLiteral("center")) >= 0);
			text = textOf(project.folios().first(), QStringLiteral("Pump"));
		}
		QVERIFY(text);
		const QRectF box = text->sceneBoundingRect();
		const qreal middle = box.left() + box.width() / 2;
		IndiTextPropertiesWidget panel(text);
		panel.setLiveEdit(true);
		auto *edit = panel.findChild<QLineEdit *>(QStringLiteral("m_line_edit"));
		QVERIFY(edit);
		const int steps = project.undoStack()->count();
		edit->setCursorPosition(2);
		QTest::keyClicks(edit, QStringLiteral("xy"));
		QCOMPARE(text->toPlainText(), QStringLiteral("Puxymp"));
		QCOMPARE(edit->cursorPosition(), 4);
		QCOMPARE(text->lineAlignment(), Qt::Alignment(Qt::AlignHCenter));
		const QRectF now = text->sceneBoundingRect();
		QVERIFY(qAbs(now.left() + now.width() / 2 - middle) < 0.6);
		QCOMPARE(project.undoStack()->count(), steps + 1);
	}

	/// A text fitted to its words, aligned left again in the window, takes
	/// the automatic width: the fitted one is no longer saved.
	void fittedTextAlignedLeftAgain()
	{
		QETProject project(fixture());
		QetScriptApi api(&project);
		QVERIFY(api.addFormattedText(0, QStringLiteral("Pump"), 300, 200, 0, false,
									 QStringLiteral("right")) >= 0);
		IndependentTextItem *text = textOf(project.folios().first(), QStringLiteral("Pump"));
		QVERIFY(text);
		QVERIFY(text->document()->textWidth() > 0);
		text->setHtml(QStringLiteral("<p align=\"left\">Pumping station control panel</p>"));
		QCOMPARE(text->lineAlignment(), Qt::Alignment(Qt::AlignLeft));
		QCOMPARE(text->document()->textWidth(), -1.0);
		QCOMPARE(text->document()->begin().layout()->lineCount(), 1);
			//Lines aligned differently: lineAlignment() says left, but the
			//centred line keeps a width to be centred in
		text->setHtml(QStringLiteral("<p align=\"left\">Pumping station</p>"
									 "<p align=\"center\">control panel</p>"));
		QCOMPARE(text->lineAlignment(), Qt::Alignment(Qt::AlignLeft));
		QVERIFY(text->document()->textWidth() > 0);
	}

	/// A script's centred or right-aligned text scaled with its group: its
	/// middle or its right edge is scaled as a point of the group, and undo
	/// puts it back where it was.
	void fittedTextScaledWithItsGroup_data()
	{
		QTest::addColumn<QString>("align");
		QTest::addColumn<double>("at");
		QTest::newRow("center") << QStringLiteral("center") << 0.5;
		QTest::newRow("right") << QStringLiteral("right") << 1.0;
	}

	void fittedTextScaledWithItsGroup()
	{
		QFETCH(QString, align);
		QFETCH(double, at);
		QETProject project(fixture());
		QetScriptApi api(&project);
		QVERIFY(api.addFormattedText(0, QStringLiteral("Pump"), 300, 200, 0, false, align) >= 0);
		QVERIFY(api.addShape(0, QStringLiteral("rectangle"), 100, 100, 200, 160) >= 0);
		Diagram *folio = project.folios().first();
		IndependentTextItem *text = textOf(folio, QStringLiteral("Pump"));
		QVERIFY(text && text->fitsWidth());
		QList<QGraphicsItem *> items;
		for (QGraphicsItem *item : folio->items())
			if (item->type() == IndependentTextItem::Type || item->type() == QetShapeItem::Type)
				items << item;
		QCOMPARE(items.size(), 2);
		QRectF box;
		for (QGraphicsItem *item : items) box |= item->sceneBoundingRect();
		const QPointF origin = Diagram::snapToGrid(box.topLeft());
		const QRectF before = text->sceneBoundingRect();
		const qreal edge = before.left() + before.width() * at;
		const qreal expected = origin.x() + (edge - origin.x()) * 2;
		folio->undoStack().push(new ScaleGroupCommand(items, 2, folio));
		const QRectF after = text->sceneBoundingRect();
		QVERIFY2(qAbs(after.left() + after.width() * at - expected) < 0.6,
				 qPrintable(QStringLiteral("%1 against %2")
					.arg(after.left() + after.width() * at).arg(expected)));
		QVERIFY(qAbs(after.top() - (origin.y() + (before.top() - origin.y()) * 2)) < 0.6);
		folio->undoStack().undo();
		QCOMPARE(text->sceneBoundingRect(), before);
	}

	/// A script's fitted text whose lines were then aligned differently in
	/// the text editor, rewritten by a script: the words take the automatic
	/// width, from the same top-left corner, as a left-aligned text does,
	/// and undo gives the lines back as they were.
	void fittedTextOfMixedLinesRewritten()
	{
		QETProject project(fixture());
		QetScriptApi api(&project);
		const int index = api.addFormattedText(0, QStringLiteral("Pump"), 300, 200, 0, false,
											   QStringLiteral("center"));
		QVERIFY(index >= 0);
		IndependentTextItem *text = textOf(project.folios().first(), QStringLiteral("Pump"));
		QVERIFY(text);
		text->setHtml(QStringLiteral("<p align=\"center\">Pump</p>"
									 "<p align=\"right\">P1</p>"));
		QVERIFY(text->fitsWidth());
		QCOMPARE(text->lineAlignment(), Qt::Alignment(Qt::AlignLeft));
		const QString html = text->toHtml();
		const QRectF box = text->sceneBoundingRect();
		QVERIFY(api.setTextContent(0, index, QStringLiteral("Pumping station control panel")));
		QCOMPARE(text->document()->textWidth(), -1.0);
		QCOMPARE(text->document()->begin().layout()->lineCount(), 1);
		QCOMPARE(text->sceneBoundingRect().topLeft(), box.topLeft());
		QDomDocument doc;
		const QDomElement e = text->toXml(doc);
		QVERIFY(!e.hasAttribute(QStringLiteral("text_width")));
		QVERIFY(!e.hasAttribute(QStringLiteral("text_width_fit")));
		QVERIFY(api.undo());
		QCOMPARE(text->toHtml(), html);
		QCOMPARE(text->sceneBoundingRect(), box);
	}

	/// The same for a text right-aligned in the text editor, whose width is
	/// automatic: it stays automatic.
	void alignedTextOfAutomaticWidth()
	{
		QETProject project(fixture());
		QetScriptApi api(&project);
		const int index = api.addText(0, QStringLiteral("old"), 300, 200);
		IndependentTextItem *text = textOf(project.folios().first(), QStringLiteral("old"));
		QVERIFY(text);
		text->setHtml(QStringLiteral("<p align=\"right\">Pump</p>"));
		const QString html = text->toHtml();
		const QRectF box = text->sceneBoundingRect();
		QVERIFY(api.setTextContent(0, index, QStringLiteral("Pumping station control panel")));
		QCOMPARE(text->textWidth(), -1.0);
		QVERIFY(qAbs(text->sceneBoundingRect().right() - box.right()) < 0.6);
		QVERIFY(text->sceneBoundingRect().width() > box.width());
		QCOMPARE(text->document()->begin().layout()->lineCount(), 1);
		QVERIFY(text->document()->begin().blockFormat().alignment() & Qt::AlignRight);
		QVERIFY(api.undo());
		QCOMPARE(text->toHtml(), html);
		QCOMPARE(text->sceneBoundingRect(), box);
	}

	/// A text right-aligned in the text editor in a font of its own, rewritten
	/// by a script, is where it was once the project is opened again.
	void alignedTextOfAutomaticWidthReloaded_data()
	{
		QTest::addColumn<QString>("align");
		QTest::addColumn<double>("at");
		QTest::addColumn<QString>("family");
		QTest::addColumn<QString>("style");
			//A font chosen by the name of its style, which the text's HTML
			//does not hold: its width is not known before the font is set
		const QString own = QETApp::indiTextsItemFont().family();
		const QString dejavu = QStringLiteral("DejaVu Sans");
		QTest::newRow("center") << QStringLiteral("center") << 0.5 << own << QString();
		QTest::newRow("right") << QStringLiteral("right") << 1.0 << own << QString();
		QTest::newRow("center, style") << QStringLiteral("center") << 0.5 << own << QStringLiteral("Bold");
		QTest::newRow("right, style") << QStringLiteral("right") << 1.0 << own << QStringLiteral("Bold");
		QTest::newRow("right, condensed") << QStringLiteral("right") << 1.0 << dejavu << QStringLiteral("Condensed");
	}

	void alignedTextOfAutomaticWidthReloaded()
	{
		QFETCH(QString, align);
		QFETCH(double, at);
		QFETCH(QString, family);
		QFETCH(QString, style);
		QETProject project(fixture());
		QetScriptApi api(&project);
		const int index = api.addText(0, QStringLiteral("old"), 300, 200);
		IndependentTextItem *text = textOf(project.folios().first(), QStringLiteral("old"));
		QVERIFY(text);
		QFont font(family);
		font.setPointSizeF(20);
		font.setStyleName(style);
		text->setFont(font);
		text->setHtml(QStringLiteral("<p align=\"%1\">Pump</p>").arg(align));
		const auto anchor = [at](IndependentTextItem *t) {
			const QRectF box = t->sceneBoundingRect();
			return box.left() + at * box.width();
		};
		const double x = anchor(text);
		const QString words = QStringLiteral("Pumping station control panel, general "
											 "arrangement of the motor circuits");
		QVERIFY(api.setTextContent(0, index, words));
		QVERIFY(qAbs(anchor(text) - x) < 0.6);

		const QString path = m_dir.filePath(align + QStringLiteral("_automatic.qet"));
		QVERIFY(api.save(path));
		QETProject reloaded(path);
		reloaded.buildFolioToShow(reloaded.folios().first());
		IndependentTextItem *read = textOf(reloaded.folios().first(), words);
		QVERIFY(read);
		QVERIFY2(qAbs(anchor(read) - x) < 0.6,
				 qPrintable(QStringLiteral("%1, was %2").arg(anchor(read)).arg(x)));
		QCOMPARE(read->document()->begin().layout()->lineCount(), 1);
	}

	void alignedTextRefits_data()
	{
		QTest::addColumn<QString>("align");
		QTest::addColumn<double>("at");
		QTest::newRow("center") << QStringLiteral("center") << 0.5;
		QTest::newRow("right") << QStringLiteral("right") << 1.0;
	}


	/// Nobody chose the width of an aligned text made by a script: a larger
	/// font or more words in the window make it wider, around the same point,
	/// also after a reload. Undo gives back the text as it was.
	void alignedTextRefits()
	{
		QFETCH(QString, align);
		QFETCH(double, at);
		QETProject project(fixture());
		QetScriptApi api(&project);
		const QString first = QStringLiteral("General arrangement of the pump station");
		QVERIFY(api.addFormattedText(0, first, 300, 200, 10, false, align) >= 0);
		const QString path = m_dir.filePath(align + QStringLiteral("_refit.qet"));
		QVERIFY(api.save(path));
		QETProject reloaded(path);
		reloaded.buildFolioToShow(reloaded.folios().first());

		for (QETProject *p : {&project, &reloaded}) {
			IndependentTextItem *text = textOf(p->folios().first(), first);
			QVERIFY(text);
			const auto check = [&]() {
				const QRectF box = text->sceneBoundingRect();
				QVERIFY2(qAbs(box.left() + at * box.width() - 300) < 0.6,
						 qPrintable(QStringLiteral("%1 + %2").arg(box.left()).arg(box.width())));
				QCOMPARE(text->document()->begin().layout()->lineCount(), 1);
				const Qt::Alignment a = text->document()->begin().blockFormat().alignment();
				QCOMPARE(bool(a & Qt::AlignHCenter), at == 0.5);
				QCOMPARE(bool(a & Qt::AlignRight), at == 1.0);
			};
			QCOMPARE(text->textWidth(), -1.0);
			check();
			if (QTest::currentTestFailed()) return;
			const QRectF box = text->sceneBoundingRect();

			QFont font = text->font();
			font.setPointSizeF(24);
			p->undoStack()->push(new QPropertyUndoCommand(text, "font", text->font(), font));
			check();
			if (QTest::currentTestFailed()) return;
			const QString longer = first + QStringLiteral(" and of its control panel");
			p->undoStack()->push(new QPropertyUndoCommand(text, "plainText", first, longer));
			check();
			if (QTest::currentTestFailed()) return;

				//typed in the window: the command holds the text as HTML
			const QString before = text->toHtml();
			QString after = before;
			after.replace(QStringLiteral("General"), QStringLiteral("Second general"));
			p->undoStack()->push(new ChangeDiagramTextCommand(text, before, after));
			check();
			if (QTest::currentTestFailed()) return;

			QetScriptApi script(p);
			const int index = script.textIndex(0, text->uuid().toString());
			QVERIFY(script.setTextContent(0, index, longer + longer));
			check();
			if (QTest::currentTestFailed()) return;

			for (int i = 0 ; i < 4 ; ++i) {
				QVERIFY(script.undo());
				check();
				if (QTest::currentTestFailed()) return;
			}
			QCOMPARE(text->toPlainText(), first);
			const QRectF now = text->sceneBoundingRect();
			QVERIFY(qAbs(now.left() - box.left()) < 0.6 && qAbs(now.width() - box.width()) < 0.6);
		}
	}

	/// The look of another text put on it, with a width, and taken back.
	void alignedTextFormatPainted()
	{
		QETProject project(fixture());
		QetScriptApi api(&project);
		QVERIFY(api.addFormattedText(0, QStringLiteral("Pump"), 300, 200, 10, false, QStringLiteral("right")) >= 0);
		IndependentTextItem *text = textOf(project.folios().first(), QStringLiteral("Pump"));
		QVERIFY(text);
		const QRectF box = text->sceneBoundingRect();
		IndependentTextItem other(QStringLiteral("other"));
		QFont font = other.font();
		font.setPointSizeF(30);
		other.setFont(font);
		other.setTextWidth(90);
		other.setRotation(90);
		project.undoStack()->push(new ApplyTextFormatCommand({text}, TextFormatPattern::fromText(&other)));
		QCOMPARE(text->textWidth(), 90.0);
		QVERIFY(api.undo());
		QCOMPARE(text->textWidth(), -1.0);
		QCOMPARE(text->sceneBoundingRect(), box);
	}

	/// A text right-aligned in the text editor and never touched by a script is
	/// saved as before, without a width.
	void alignedTextOfTheEditorSavedAsBefore()
	{
		IndependentTextItem text;
		text.setHtml(QStringLiteral("<p align=\"right\">Pump</p>"));
		QDomDocument document;
		const QDomElement xml = text.toXml(document);
		QVERIFY(!xml.hasAttribute(QStringLiteral("text_width")));
		QVERIFY(!xml.hasAttribute(QStringLiteral("text_width_fit")));
	}

	/// A width the user gave an aligned text is theirs: new words wrap in it.
	void alignedTextKeepsAWidthOfTheUser()
	{
		QETProject project(fixture());
		QetScriptApi api(&project);
		const int index = api.addFormattedText(0, QStringLiteral("Pump"), 300, 200, 0, false, QStringLiteral("right"));
		IndependentTextItem *text = textOf(project.folios().first(), QStringLiteral("Pump"));
		QVERIFY(text);
		text->setTextWidth(150);
		const QPointF pos = text->pos();
		QVERIFY(api.setTextContent(0, index, QStringLiteral("Pumping station control panel, general arrangement")));
		QCOMPARE(text->textWidth(), 150.0);
		QCOMPARE(text->pos(), pos);
		QVERIFY(text->document()->begin().layout()->lineCount() > 1);
		QVERIFY(text->document()->begin().blockFormat().alignment() & Qt::AlignRight);
	}

	void alignedTextBackToAutomaticWidth_data() { textFormat_data(); }

	/// The automatic width asked for in the window (a double click on a
	/// resize handle) keeps the lines aligned, as in a text read from a file.
	void alignedTextBackToAutomaticWidth()
	{
		QFETCH(QString, align);
		QFETCH(double, at);
		QETProject project(fixture());
		QetScriptApi api(&project);
		const QString words = QStringLiteral("a\nlonger line");
		QVERIFY(api.addFormattedText(0, words, 300, 200, 0, false, align) >= 0);
		IndependentTextItem *text = textOf(project.folios().first(), words);
		QVERIFY(text);
		text->setTextWidth(200);
		text->setTextWidth(-1);
		QCOMPARE(text->textWidth(), -1.0);
		const double width = text->document()->textWidth();
		QCOMPARE(width > 0, at > 0);
		if (at > 0) {
			const QTextLine line = text->document()->begin().layout()->lineAt(0);
			const double room = width - 2 * text->document()->documentMargin()
					- line.naturalTextWidth();
			QVERIFY(room > 0);
			QVERIFY2(qAbs(line.naturalTextRect().left() - at * room) < 0.6,
					 qPrintable(QString::number(line.naturalTextRect().left())));
		}
	}

	/// With nothing asked for, the text addText() makes.
	void plainFormatIsAddText()
	{
		QETProject project(fixture());
		QetScriptApi api(&project);
		QVERIFY(api.addText(0, QStringLiteral("old"), 10, 20) >= 0);
		QVERIFY(api.addFormattedText(0, QStringLiteral("new"), 10, 20, 0, false, QStringLiteral("left")) >= 0);
		IndependentTextItem *a = textOf(project.folios().first(), QStringLiteral("old"));
		IndependentTextItem *b = textOf(project.folios().first(), QStringLiteral("new"));
		QVERIFY(a && b);
		QCOMPARE(b->font(), a->font());
		QCOMPARE(b->pos(), a->pos());

		const int steps = project.undoStack()->count();
		for (double size : {-1.0, 1001.0, qQNaN()})
			QCOMPARE(api.addFormattedText(0, QStringLiteral("x"), 0, 0, size, false, QStringLiteral("left")), -1);
		QCOMPARE(api.addFormattedText(0, QStringLiteral("x"), 0, 0, 9, false, QStringLiteral("middle")), -1);
		QCOMPARE(api.addFormattedText(99, QStringLiteral("x"), 0, 0, 9, false, QStringLiteral("left")), -1);
		QCOMPARE(project.undoStack()->count(), steps);
	}

	/// A template from its XML, on a folio, in one undo step.
	void templateFromXml()
	{
		QETProject project(fixture());
		QetScriptApi api(&project);
		Diagram *folio = project.folios().first();
		auto *collection = project.embeddedTitleBlockTemplatesCollection();
		const QString name = QStringLiteral("example");
		const QString earlier = usedTemplate(folio);
		QVERIFY(earlier != name);
		const int steps = project.undoStack()->count();

		QCOMPARE(api.setTitleBlockTemplateXml(templateXml(name), 0), name);
		QCOMPARE(project.undoStack()->count(), steps + 1);
		QCOMPARE(usedTemplate(folio), name);
		QVERIFY(collection->getTemplate(name)->logos().contains(QStringLiteral("logo")));

		const QString path = m_dir.filePath(QStringLiteral("template.qet"));
		QVERIFY(api.save(path));
		QETProject reloaded(path);
		QCOMPARE(usedTemplate(reloaded.folios().first()), name);
		TitleBlockTemplate *read = reloaded.embeddedTitleBlockTemplatesCollection()->getTemplate(name);
		QVERIFY(read);
		QVERIFY(read->vectorLogo(QStringLiteral("logo")));

		QVERIFY(api.undo());
		QCOMPARE(usedTemplate(folio), earlier);
		QVERIFY(!collection->templates().contains(name));
		QVERIFY(api.redo());
		QCOMPARE(usedTemplate(folio), name);
		QVERIFY(collection->templates().contains(name));
	}

	/// The same name again replaces the template; undo brings the first back.
	/// A folio given it by setFolioProperty() has it again after a redo.
	void templateReplaced()
	{
		QETProject project(fixture());
		QetScriptApi api(&project);
		Diagram *folio = project.folios().first();
		auto *collection = project.embeddedTitleBlockTemplatesCollection();
		const QString name = QStringLiteral("example");
		QCOMPARE(api.setTitleBlockTemplateXml(templateXml(name)), name);
		QVERIFY(usedTemplate(folio) != name);
		QVERIFY(api.setFolioProperty(0, QStringLiteral("template"), name));
		const auto shows = [&](const QString &field) {
			return collection->getTemplate(name)->listOfVariables().contains(field);
		};
		QVERIFY(shows(QStringLiteral("drawingno")));
		QCOMPARE(api.setTitleBlockTemplateXml(templateXml(name, QStringLiteral("checked"))), name);
		QVERIFY(shows(QStringLiteral("checked")) && !shows(QStringLiteral("drawingno")));
		QVERIFY(api.undo());
		QVERIFY(shows(QStringLiteral("drawingno")) && !shows(QStringLiteral("checked")));
		QCOMPARE(usedTemplate(folio), name);

		QVERIFY(api.undo());
		QVERIFY(usedTemplate(folio) != name);
		QVERIFY(api.redo());
		QCOMPARE(usedTemplate(folio), name);
	}

	void templateRefusals()
	{
		QETProject project(fixture());
		QetScriptApi api(&project);
		const int steps = project.undoStack()->count();
		const QStringList before = project.embeddedTitleBlockTemplatesCollection()->templates();
		const QString name = QStringLiteral("example");
		QStringList bad {
			QString(), QStringLiteral("not xml"), QStringLiteral("<element name=\"a\"/>"),
			templateXml(QString()), templateXml(QStringLiteral("default")),
			QStringLiteral("<titleblocktemplate name=\"a\"/>"),
			templateXml(name, QStringLiteral("a"), QStringLiteral("no picture")),
				//the unreadable logo in a second <logos>
			templateXml(name).replace(QStringLiteral("</logos>"), QStringLiteral(
				"</logos><logos><logo name=\"two\" type=\"svg\" storage=\"xml\">no picture</logo></logos>"))};
		for (const QString &xml : std::as_const(bad))
			QVERIFY2(api.setTitleBlockTemplateXml(xml, 0).isEmpty(), qPrintable(xml));
		QVERIFY(api.setTitleBlockTemplateXml(templateXml(name), 99).isEmpty());
			//what folioIndex() answers for a folio that is not there
		const int missing = api.folioIndex(QUuid::createUuid().toString());
		QVERIFY(api.setTitleBlockTemplateXml(templateXml(name), missing).isEmpty());
		QCOMPARE(project.undoStack()->count(), steps);
		QCOMPARE(project.embeddedTitleBlockTemplatesCollection()->templates(), before);
	}

	/// Custom fields: in the title block, the file and the project database.
	void customFields()
	{
		QETProject project(fixture());
		QetScriptApi api(&project);
		Diagram *folio = project.folios().first();
		const QVariantMap original = api.folioCustomProperties(0);
		const QString checked = QStringLiteral("checked"), drawing = QStringLiteral("drawingno");
		const int steps = project.undoStack()->count();
		QVERIFY(api.setFolioCustomProperties(0, {{checked, QStringLiteral("AB")}, {drawing, QStringLiteral("E-001")}}));
		QCOMPARE(project.undoStack()->count(), steps + 1);
		QCOMPARE(folio->border_and_titleblock.titleblockInformation().value(drawing).toString(), QStringLiteral("E-001"));
		const QVariantList rows = api.query(QStringLiteral(
			"SELECT value FROM folio_titleblock WHERE name = 'custom:drawingno' AND value = 'E-001'"));
		QVERIFY2(api.queryError().isEmpty(), qPrintable(api.queryError()));
		QCOMPARE(rows.count(), 1);

		const QString path = m_dir.filePath(QStringLiteral("custom.qet"));
		QVERIFY(api.save(path));
		QETProject reloaded(path);
		QetScriptApi again(&reloaded);
		QCOMPARE(again.folioCustomProperties(0).value(checked).toString(), QStringLiteral("AB"));

			//a field not named is kept, null (as JavaScript's arrives) removes one
		QVERIFY(api.setFolioCustomProperties(0, {{checked, QVariant::fromValue(nullptr)},
												 {QStringLiteral("rev1"), QStringLiteral("A")}}));
		QVariantMap now = original;
		now.insert(drawing, QStringLiteral("E-001"));
		now.insert(QStringLiteral("rev1"), QStringLiteral("A"));
		QCOMPARE(api.folioCustomProperties(0), now);

		QVERIFY(api.undo());
		QVERIFY(api.undo());
		QCOMPARE(api.folioCustomProperties(0), original);
	}

	void customFieldRefusals()
	{
		QETProject project(fixture());
		QetScriptApi api(&project);
		const QVariantMap original = api.folioCustomProperties(0);
		const int steps = project.undoStack()->count();
		for (const QString &bad : {QStringLiteral("title"), QStringLiteral("folio-id"),
								   QStringLiteral("Drawing No"), QString()}) {
			QVERIFY2(!api.setFolioCustomProperties(0, {{QStringLiteral("aaa"), QStringLiteral("1")},
													   {bad, QStringLiteral("2")}}), qPrintable(bad));
		}
			//an object or a list is no text to show
		for (const QVariant &bad : {QVariant(QVariantMap{{QStringLiteral("by"), QStringLiteral("AB")}}),
									QVariant(QVariantList{QStringLiteral("AB")})}) {
			QVERIFY2(!api.setFolioCustomProperties(0, {{QStringLiteral("aaa"), QStringLiteral("1")},
													   {QStringLiteral("bbb"), bad}}), bad.typeName());
		}
		QVERIFY(!api.setFolioCustomProperties(99, {{QStringLiteral("aaa"), QStringLiteral("1")}}));
		QCOMPARE(api.folioCustomProperties(0), original);
		QCOMPARE(project.undoStack()->count(), steps);
	}
};

QET_APP_TEST_MAIN(tst_scripttexttitleblock)
#include "tst_scripttexttitleblock.moc"
