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
	The label of the cross-references of the terminal plans: a setting of
	the project, with the variables of a sheet reference. Without one they
	are written as they always were.
*/
#include "qetapptest.h"

#include "TerminalStrip/GraphicsItem/terminalstripitem.h"
#include "TerminalStrip/GraphicsItem/trueterminalstrip.h"
#include "TerminalStrip/realterminal.h"
#include "TerminalStrip/terminalstrip.h"
#include "TerminalStrip/ui/ConfigPage/terminalstripprojectconfigpage.h"
#include "TerminalStrip/ui/terminalstripmodel.h"
#include "autoNum/assignvariables.h"
#include "diagram.h"
#include "project/projectpropertieshandler.h"
#include "qetgraphicsitem/element.h"
#include "qetproject.h"
#include "utils/qetsettings.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QDomDocument>
#include <QLineEdit>
#include <QPaintEngine>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QStyleOptionGraphicsItem>
#include <QTimer>
#include <QToolButton>

namespace
{
		//A painter which draws nothing and keeps the texts it is given
	class Recorder : public QPaintEngine
	{
		public:
			Recorder() : QPaintEngine(QPaintEngine::AllFeatures) {}
			bool begin(QPaintDevice *) override {return true;}
			bool end() override {return true;}
			void updateState(const QPaintEngineState &) override {}
			void drawPixmap(const QRectF &, const QPixmap &, const QRectF &) override {}
			void drawPolygon(const QPointF *, int, PolygonDrawMode) override {}
			Type type() const override {return User;}
			void drawTextItem(const QPointF &, const QTextItem &item) override {
				texts << item.text().trimmed();
			}
			QStringList texts;
	};

	class Recording : public QPaintDevice
	{
		public:
			QPaintEngine *paintEngine() const override {return &m_engine;}
			mutable Recorder m_engine;
		protected:
			int metric(PaintDeviceMetric metric) const override
			{
				switch (metric) {
					case PdmWidth: case PdmHeight: return 2000;
					case PdmDepth: return 32;
					case PdmDevicePixelRatio: return 1;
					case PdmDpiX: case PdmDpiY:
					case PdmPhysicalDpiX: case PdmPhysicalDpiY: return 96;
					default: return QPaintDevice::metric(metric);
				}
			}
	};
}

class tst_terminalplanxref : public QObject
{
	Q_OBJECT

	QETProject *m_project = nullptr;

	TerminalStripLayoutsHandler &handler() const {
		return m_project->projectPropertiesHandler().terminalStripLayoutHandler();
	}
	void setLabel(const QString &label) const
	{
		handler().defaultLayout()->m_xref_label = label;
		emit handler().changed();
	}
		//A terminal of the first strip which a symbol draws
	QSharedPointer<RealTerminal> terminal() const
	{
		for (const auto &real : m_project->terminalStrip().first()->realTerminals())
			if (real->isElement() && real->element()->diagram()) return real;
		return {};
	}
	static QString cell(const Element *element)
	{
		return element->diagram()->convertPosition(element->scenePos()).toString();
	}
		//The texts of the plan of the first strip, placed on @p folio
	QStringList drawnOn(Diagram *folio) const
	{
		auto *item = new TerminalStripItem(m_project->terminalStrip().first());
		folio->addItem(item);
		Recording device;
		QPainter painter(&device);
		QStyleOptionGraphicsItem option;
		item->paint(&painter, &option, nullptr);
		painter.end();
		delete item;
		return device.m_engine.texts;
	}

private slots:
	void init()
	{
		const QString fixture = QFINDTESTDATA("fixtures/every_feature.qet");
		QVERIFY(!fixture.isEmpty());
		m_project = new QETProject(fixture);
		QCOMPARE(m_project->state(), QETProject::Ok);
		QVERIFY(terminal());
			//One line for each reference, so its text is found whole
		QetSettings::setStripReferencesOnOneLine(true);
	}

	void cleanup()
	{
		QetSettings::setStripReferencesOnOneLine(false);
		delete m_project;
		m_project = nullptr;
	}

	void withoutALabelAsBefore()
	{
		const auto real = terminal();
		const QString before = autonum::AssignVariables::genericXref(real->element());
		QVERIFY(!before.isEmpty());
		QVERIFY(handler().defaultLayout()->m_xref_label.isEmpty());
		QCOMPARE(real->Xref(), before);
		QVERIFY(drawnOn(real->element()->diagram()).contains(before));

			//Nor does the project file say anything of it
		QDomDocument document;
		auto root = document.createElement(QStringLiteral("project"));
		handler().toXml(root);
		document.appendChild(root);
		QVERIFY(!document.toString().contains(QStringLiteral("xref_label")));
	}

		//The label shown for the usual form writes that very form
	void theUsualLabel()
	{
		const auto real = terminal();
		const QVariant kept = QSettings().value(QStringLiteral("genericpanel/folio"));
		for (const bool by_number : {true, false}) {
			QSettings().setValue(QStringLiteral("genericpanel/folio"), by_number);
			setLabel(QString());
			const QString before = real->Xref();
			setLabel(autonum::AssignVariables::genericXrefLabel());
			QCOMPARE(real->Xref(), before);
		}
		if (kept.isValid()) QSettings().setValue(QStringLiteral("genericpanel/folio"), kept);
		else QSettings().remove(QStringLiteral("genericpanel/folio"));
	}

	void theLabelIsSavedAndLoaded()
	{
		const QString label = QStringLiteral("/%sf.%l%c <&\">");
		setLabel(label);
		QDomDocument document;
		document.setContent(m_project->toXml().toString());

		TerminalStripLayoutsHandler loaded;
		loaded.fromXml(document.documentElement());
		QCOMPARE(loaded.defaultLayout()->m_xref_label, label);

			//A file without a label leaves none behind
		auto layout = document.documentElement()
				.firstChildElement(TerminalStripLayoutPattern::xmlTagName());
		QVERIFY(!layout.isNull());
		layout.removeAttribute(QStringLiteral("xref_label"));
		loaded.fromXml(document.documentElement());
		QVERIFY(loaded.defaultLayout()->m_xref_label.isEmpty());
	}

	void everyVariable()
	{
		const auto real = terminal();
		Diagram *folio = real->element()->diagram();
		auto properties = folio->border_and_titleblock.exportTitleBlock();
		properties.folio = QStringLiteral("F7");
		properties.plant = QStringLiteral("P1");
		properties.locmach = QStringLiteral("L2");
		properties.title = QStringLiteral("Feed %c");
		folio->border_and_titleblock.importTitleBlock(properties);

		auto position = folio->convertPosition(real->element()->scenePos());
		setLabel(QStringLiteral("%f;%F;%sf;%sF;%M;%LM;%l;%c;%T"));
		const QString index = QString::number(folio->folioIndex() + 1);
		const QString row = position.letter();
		QCOMPARE(real->Xref(),
				 QStringList({index, QStringLiteral("F7"), index, QStringLiteral("F7"),
							  QStringLiteral("P1"), QStringLiteral("L2"), row,
							  position.toString().mid(row.size()),
							  QStringLiteral("Feed %c")}).join(QLatin1Char(';')));
	}

		//%sf is left out on the plan which is on the folio of the terminal,
		//and only there: a dialog is on no folio
	void theSameFolioIsLeftOut()
	{
		const auto real = terminal();
		Diagram *own = real->element()->diagram();
		Diagram *other = m_project->addNewDiagram();
		QVERIFY(other && other != own);
		setLabel(QStringLiteral("/%sf.%l%c"));
		const QString here = QStringLiteral("/.") + cell(real->element());
		const QString there = QStringLiteral("/%1.%2").arg(own->folioIndex() + 1)
							  .arg(cell(real->element()));

		QCOMPARE(real->Xref(), there);
		QCOMPARE(real->Xref(own), here);
		QVERIFY(drawnOn(own).contains(here));
		QVERIFY(!drawnOn(own).contains(there));
		QVERIFY(drawnOn(other).contains(there));
	}

		//The place written beside the symbol of a terminal is no part of
		//the plans
	void theSymbolsKeepTheirText()
	{
		const auto real = terminal();
		const QString before = real->drawingPlace();
		setLabel(QStringLiteral("/%f.%l%c"));
		QCOMPARE(real->drawingPlace(), before);
		QVERIFY(real->Xref() != before);
	}

	void theEditorFollowsTheLabel()
	{
		TerminalStripModel model(m_project->terminalStrip().first());
		int row = -1;
		int column = -1;
		for (int i = 0 ; i < model.columnCount() ; ++i)
			if (TerminalStripModel::columnTypeForIndex(model.index(0, i))
					== TerminalStripModel::XRef) column = i;
		QVERIFY(column >= 0);
		const auto real = terminal();
		for (int i = 0 ; i < model.rowCount() ; ++i)
			if (model.modelRealTerminalDataForIndex(model.index(i, column))
					.real_terminal.toStrongRef() == real) row = i;
		QVERIFY(row >= 0);
		QVERIFY(model.index(row, column).data().toString().startsWith(
					autonum::AssignVariables::genericXref(real->element())));

		QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
		QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
		setLabel(QStringLiteral("/%sf.%l%c"));
		QCOMPARE(changed.size(), 1);
		QCOMPARE(reset.size(), 0);
		QVERIFY(model.index(row, column).data().toString().startsWith(real->Xref()));
		QVERIFY(real->Xref().startsWith(QLatin1Char('/')));
	}

		//The button of the project's page: OK sets the label, Cancel does not
	void theButtonAsksForTheLabel()
	{
		TerminalStripProjectConfigPage page(m_project);
		auto *button = page.findChild<QToolButton *>(QStringLiteral("m_xref_label_pb"));
		QVERIFY(button);
		QSignalSpy changed(&handler(), &TerminalStripLayoutsHandler::changed);

		QString shown;
		const auto answer = [&](const QString &text, QDialogButtonBox::StandardButton with) {
			bool asked = false;
			QTimer::singleShot(0, &page, [&] {
				auto *dialog = page.findChild<QDialog *>(QStringLiteral("m_xref_label_dialog"));
				if (!dialog) return;
				asked = true;
				auto *edit = dialog->findChild<QLineEdit *>();
				shown = edit->text();
				edit->setText(text);
				dialog->findChild<QDialogButtonBox *>()->button(with)->click();
			});
			button->click();
			return asked;
		};
		m_project->setModified(false);
		const auto label = [this] {return handler().defaultLayout()->m_xref_label;};

		const QString usual = autonum::AssignVariables::genericXrefLabel();
		QVERIFY(answer(QStringLiteral("%F/%l%c"), QDialogButtonBox::Cancel));
		QVERIFY(label().isEmpty());
			//The form in use is shown, and OK leaves the project as it is
		QCOMPARE(shown, usual);
		QVERIFY(answer(usual, QDialogButtonBox::Ok));
		QVERIFY(label().isEmpty());
		QCOMPARE(changed.size(), 0);
		QVERIFY(!m_project->projectOptionsWereModified());

		QVERIFY(answer(QStringLiteral("%F/%l%c"), QDialogButtonBox::Ok));
		QCOMPARE(label(), QStringLiteral("%F/%l%c"));
		QCOMPARE(changed.size(), 1);
		QVERIFY(m_project->projectOptionsWereModified());

			//It shows what is set, and empty is the usual form again
		QVERIFY(answer(QString(), QDialogButtonBox::Ok));
		QCOMPARE(shown, QStringLiteral("%F/%l%c"));
		QVERIFY(label().isEmpty());
	}
};

QET_APP_TEST_MAIN(tst_terminalplanxref)
#include "tst_terminalplanxref.moc"
