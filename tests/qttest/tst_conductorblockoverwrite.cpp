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
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>

#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QFile>
#include <QLineEdit>
#include <QTemporaryDir>

#include <functional>

#include "diagram.h"
#include "qetapptest.h"
#include "qetgraphicsitem/conductor.h"
#include "qetgraphicsitem/conductortextitem.h"
#include "qetproject.h"
#include "ui/conductorpropertiesdialog.h"
#include "ui/conductorpropertieseditorwidget.h"

/**
	Blocking a global overwrite (#conductor): the checkbox of the
	conductor properties dialog marks one wire, so an edit made on the
	whole potential leaves that wire alone, while the other conductors of
	the potential are edited as usual. The block is the wire's own: it is
	saved with it and no edit copies it to another wire.
*/
class tst_conductorblockoverwrite : public QObject
{
	Q_OBJECT

	static Conductor *wire(QETProject &project, bool needs_potential = false)
	{
		Conductor *found = nullptr;
		for (Diagram *diagram : project.diagrams())
			for (Conductor *c : diagram->conductors()) {
				if (needs_potential
					&& c->relatedPotentialConductors().isEmpty())
					continue;
				if (!found) found = c;
			}
		return found;
	}

		// Opens the properties dialog of @p conductor, lets @p what act
		// on it while it is open, and closes it.
		// @return false when no dialog opened at all
	static bool runDialog(Conductor *conductor,
			      const std::function<void (QDialog *)> &what)
	{
		bool opened = false;
		QTimer::singleShot(0, [&opened, what]() {
			auto *dialog = qobject_cast<QDialog *>(
				QApplication::activeModalWidget());
			if (!dialog) return;
			opened = true;
			what(dialog);
		});
		ConductorPropertiesDialog::PropertiesDialog(conductor);
		return opened;
	}

	static QCheckBox *blockBox(QDialog *dialog)
	{
		return dialog->findChild<QCheckBox *>(
			QStringLiteral("m_block_overwrite_cb"));
	}

private slots:
	void initTestCase()
	{
		QETProject::setBackupEnabled(false);
	}

		// The box shows what the wire holds, and pressing OK without
		// changing anything else keeps it that way: no edit may drop
		// the block on the floor
	void blockIsStillSetWhenTheDialogIsReopened()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		Conductor *conductor = wire(project);
		QVERIFY(conductor);

		QVERIFY(runDialog(conductor, [](QDialog *dialog) {
			QCheckBox *box = blockBox(dialog);
			if (!box) return;
			box->setChecked(true);
			dialog->accept();
		}));
		QVERIFY(conductor->properties().m_block_global_overwrite);

		bool ticked = false;
		QVERIFY(runDialog(conductor, [&ticked](QDialog *dialog) {
			QCheckBox *box = blockBox(dialog);
			ticked = box && box->isChecked();
			dialog->accept();
		}));
		QVERIFY(ticked);
		QVERIFY(conductor->properties().m_block_global_overwrite);
	}

		// An edit applied to the whole potential changes every
		// conductor of it but the blocked one, and the block stays
		// where it was set
	void aBlockedWireIsLeftAloneByApplyAll()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		Conductor *edited = wire(project, true);
		QVERIFY(edited);
		const QSet<Conductor *> potential =
			edited->relatedPotentialConductors();
		QVERIFY(!potential.isEmpty());
		Conductor *blocked = *potential.constBegin();
		QVERIFY(blocked != edited);

		ConductorProperties block = blocked->properties();
		block.m_block_global_overwrite = true;
		blocked->setProperties(block);
		const ConductorProperties held = blocked->properties();

		const QString function = edited->properties().m_function;
		QVERIFY(runDialog(edited, [](QDialog *dialog) {
			auto *field = dialog->findChild<QLineEdit *>(
				QStringLiteral("m_function_le"));
			if (!field) return;
			field->setText(QStringLiteral("BLOCKED-TEST"));
			dialog->accept();
		}));

			//The edit really was applied to the potential
		QCOMPARE(edited->properties().m_function,
			 QStringLiteral("BLOCKED-TEST"));

			//The blocked wire is exactly as it was, block included
		QCOMPARE(blocked->properties(), held);
		QVERIFY(blocked->properties().m_block_global_overwrite);

			//And no other conductor of the potential was blocked
			//by the edit either
		for (Conductor *other : potential) {
			QCOMPARE(other->properties().m_block_global_overwrite,
				 other == blocked);
		}
		QVERIFY(edited->properties().m_function != function
			|| potential.size() > 1);
	}

		// A core of a cable shows the section its cable gives. Editing
		// it with "apply to all" gives the others of the potential
		// neither that section nor the cable, and takes none of theirs
	void aCoreKeepsItsCableToItselfWithApplyAll()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		Conductor *core = wire(project, true);
		QVERIFY(core);
		Conductor *other = *core->relatedPotentialConductors().constBegin();
		ConductorProperties own = other->properties();
		own.m_wire_section = QStringLiteral("4");
		own.m_cable_uuid = QUuid();
		own.m_section_from_cable = false;
		other->setProperties(own);
		const QUuid cable = QUuid::createUuid();
		core->setCableReference(QStringLiteral("W1"), cable, 0,
					QStringLiteral("1.5 mm²"));

		QVERIFY(runDialog(core, [](QDialog *dialog) {
			auto *field = dialog->findChild<QLineEdit *>(
				QStringLiteral("m_function_le"));
			if (!field) return;
			field->setText(QStringLiteral("CORE-TEST"));
			dialog->accept();
		}));

		QCOMPARE(other->properties().m_function, QStringLiteral("CORE-TEST"));
		QCOMPARE(other->properties().m_wire_section, QStringLiteral("4"));
		QVERIFY(!other->properties().m_section_from_cable);
		QVERIFY(other->properties().m_cable_uuid.isNull());
		QCOMPARE(core->properties().m_wire_section, QStringLiteral("1.5 mm²"));
		QCOMPARE(core->properties().m_cable_uuid, cable);
	}

		// The Selection properties panel applies an edit of its own the
		// same way: the block of the edited wire survives it
	void theSelectionPanelKeepsTheBlock()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		Conductor *conductor = wire(project);
		QVERIFY(conductor);
		ConductorProperties block = conductor->properties();
		block.m_block_global_overwrite = true;
		conductor->setProperties(block);

		ConductorPropertiesEditorWidget editor({conductor});
		editor.setLiveEdit(true);
		auto *field = editor.findChild<QLineEdit *>(
			QStringLiteral("m_function_le"));
		QVERIFY(field);
		field->setText(QStringLiteral("PANEL-EDIT"));
		editor.apply();

		QCOMPARE(conductor->properties().m_function,
			 QStringLiteral("PANEL-EDIT"));
		QVERIFY(conductor->properties().m_block_global_overwrite);
	}

		// The block is saved with the wire, so a project reopened keeps
		// it; a wire which is not blocked is written as it was
	void theBlockIsSavedWithTheWire()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		Conductor *conductor = wire(project);
		QVERIFY(conductor);

		ConductorProperties plain = conductor->properties();
		plain.m_block_global_overwrite = true;
		conductor->setProperties(plain);

		QDomElement saved;
		const QDomNodeList conductors = project.toXml().documentElement()
			.elementsByTagName(QStringLiteral("conductor"));
		for (int i = 0; i < conductors.size(); ++i) {
			QDomElement element = conductors.at(i).toElement();
			if (element.attribute(QStringLiteral("uuid"))
					== conductor->uuid().toString()) {
				saved = element;
				break;
			}
		}
		QVERIFY(!saved.isNull());
		QCOMPARE(saved.attribute(QStringLiteral("block_global_overwrite")),
			 QStringLiteral("true"));

		ConductorProperties unblocked = conductor->properties();
		unblocked.m_block_global_overwrite = false;
		conductor->setProperties(unblocked);
		QDomElement plain_saved;
		const QDomNodeList again = project.toXml().documentElement()
			.elementsByTagName(QStringLiteral("conductor"));
		for (int i = 0; i < again.size(); ++i) {
			QDomElement element = again.at(i).toElement();
			if (element.attribute(QStringLiteral("uuid"))
					== conductor->uuid().toString()) {
				plain_saved = element;
				break;
			}
		}
		QVERIFY(!plain_saved.isNull());
		QVERIFY(!plain_saved.hasAttribute(
			QStringLiteral("block_global_overwrite")));
	}

		// A blocked wire edited itself takes the edit, and stays blocked:
		// the block stops an edit reaching it from elsewhere, not the
		// edit made on it
		// Ticking the box in the Selection properties panel blocks the
		// wire the panel edits, and only that one
	void thePanelBlocksThePickedWireOnly()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		Conductor *conductor = wire(project, true);
		QVERIFY(conductor);
		const QSet<Conductor *> potential =
			conductor->relatedPotentialConductors();
		QVERIFY(!potential.isEmpty());
		Conductor *other = *potential.constBegin();

		ConductorPropertiesEditorWidget editor({conductor});
		editor.setLiveEdit(true);
		auto *box = editor.findChild<QCheckBox *>(
			QStringLiteral("m_block_overwrite_cb"));
		QVERIFY(box);
		QVERIFY(!box->isChecked());

		box->click();
		QVERIFY(conductor->properties().m_block_global_overwrite);
		QVERIFY(!other->properties().m_block_global_overwrite);

		box->click();
		QVERIFY(!conductor->properties().m_block_global_overwrite);
		QVERIFY(!other->properties().m_block_global_overwrite);
	}

		// Typing a wire number on the folio writes it over the wires of
		// the potential -- but never over one that blocks a global
		// overwrite, which is the label case the block is for
	void aBlockedWireKeepsItsLabel()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		Conductor *edited = wire(project, true);
		QVERIFY(edited);
		const QSet<Conductor *> potential =
			edited->relatedPotentialConductors();
		QVERIFY(!potential.isEmpty());
		Conductor *blocked = *potential.constBegin();

		ConductorProperties block = blocked->properties();
		block.m_block_global_overwrite = true;
		blocked->setProperties(block);
		const QString held = blocked->properties().text;

		edited->textItem()->setPlainText(QStringLiteral("LABEL-TEST"));
		edited->displayedTextChanged();

		QCOMPARE(edited->properties().text, QStringLiteral("LABEL-TEST"));
		QCOMPARE(blocked->properties().text, held);
		QVERIFY(blocked->properties().m_block_global_overwrite);
	}

		// One click on the box of a single selected wire blocks it,
		// the next one unblocks it
	void thePanelBlocksASingleWireOnOneClick()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		Conductor *conductor = wire(project, true);
		QVERIFY(conductor);
		QVERIFY(!conductor->properties().m_block_global_overwrite);

		ConductorPropertiesEditorWidget editor({conductor});
		editor.setLiveEdit(true);
		auto *box = editor.findChild<QCheckBox *>(
			QStringLiteral("m_block_overwrite_cb"));
		QVERIFY(box);
		QCOMPARE(box->checkState(), Qt::Unchecked);

		box->click();
		QVERIFY(conductor->properties().m_block_global_overwrite);
		QCOMPARE(box->checkState(), Qt::Checked);

		box->click();
		QVERIFY(!conductor->properties().m_block_global_overwrite);
		QCOMPARE(box->checkState(), Qt::Unchecked);
	}

		// A selection holding a blocked and an unblocked wire says so
		// with a dash, and an edit of any other field leaves both
		// blocks exactly as they are
	void thePanelLeavesAloneAWireItDoesNotShow()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		Conductor *one = wire(project, true);
		QVERIFY(one);
		const QSet<Conductor *> potential =
			one->relatedPotentialConductors();
		QVERIFY(!potential.isEmpty());
		Conductor *other = *potential.constBegin();
		QVERIFY(other != one);

		ConductorProperties block = one->properties();
		block.m_block_global_overwrite = true;
		one->setProperties(block);
		QVERIFY(one->properties().m_block_global_overwrite);
		QVERIFY(!other->properties().m_block_global_overwrite);

		ConductorPropertiesEditorWidget editor({one, other});
		editor.setLiveEdit(true);
		auto *box = editor.findChild<QCheckBox *>(
			QStringLiteral("m_block_overwrite_cb"));
		QVERIFY(box);
			//The two disagree, so the box shows the dash
		QCOMPARE(box->checkState(), Qt::PartiallyChecked);

		auto *field = editor.findChild<QLineEdit *>(
			QStringLiteral("m_function_le"));
		QVERIFY(field);
		field->setText(QStringLiteral("MIXED-EDIT"));
		editor.apply();

			//The edit reached both wires, and neither block moved
		QCOMPARE(one->properties().m_function, QStringLiteral("MIXED-EDIT"));
		QCOMPARE(other->properties().m_function,
			 QStringLiteral("MIXED-EDIT"));
		QVERIFY(one->properties().m_block_global_overwrite);
		QVERIFY(!other->properties().m_block_global_overwrite);

			//Ticking the box blocks both, unticking it unblocks both
		box->click();
		QVERIFY(one->properties().m_block_global_overwrite);
		QVERIFY(other->properties().m_block_global_overwrite);
		box->click();
		QVERIFY(!one->properties().m_block_global_overwrite);
		QVERIFY(!other->properties().m_block_global_overwrite);
	}

		// Save the project and open it again: the block is still on the
		// same wire, and only on it
	void theBlockSurvivesReopeningTheProject()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		Conductor *conductor = wire(project, true);
		QVERIFY(conductor);
		ConductorProperties block = conductor->properties();
		block.m_block_global_overwrite = true;
		conductor->setProperties(block);
		const QUuid uuid = conductor->uuid();

		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("blocked.qet"));
		QFile file(path);
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write(project.toXml().toByteArray(4));
		file.close();

		QETProject reopened(path);
		Conductor *found = nullptr;
		for (Diagram *diagram : reopened.diagrams())
			for (Conductor *c : diagram->conductors())
				if (c->uuid() == uuid) found = c;
		QVERIFY(found);
		QVERIFY(found->properties().m_block_global_overwrite);
	}

		// A blocked wire edited itself takes the edit, and stays blocked:
		// the block stops an edit reaching it from elsewhere, not the
		// edit made on it
	void aBlockedWireTakesItsOwnEdit()
	{
		QETProject project(QFINDTESTDATA("fixtures/every_feature.qet"));
		Conductor *conductor = wire(project, true);
		QVERIFY(conductor);

		ConductorProperties block = conductor->properties();
		block.m_block_global_overwrite = true;
		conductor->setProperties(block);

		QVERIFY(runDialog(conductor, [](QDialog *dialog) {
			auto *field = dialog->findChild<QLineEdit *>(
				QStringLiteral("m_function_le"));
			if (!field) return;
			field->setText(QStringLiteral("OWN-EDIT"));
			dialog->accept();
		}));

		QCOMPARE(conductor->properties().m_function,
			 QStringLiteral("OWN-EDIT"));
		QVERIFY(conductor->properties().m_block_global_overwrite);
	}
};

QET_APP_TEST_MAIN(tst_conductorblockoverwrite)
#include "tst_conductorblockoverwrite.moc"
