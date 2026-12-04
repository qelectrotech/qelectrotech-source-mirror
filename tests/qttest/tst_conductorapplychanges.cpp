// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>

#include <QDomDocument>
#include <functional>

#include "conductorproperties.h"
#include "qetapp.h"

	// qet.cpp needs it; the application is not linked
QString QETApp::m_interface_language;

// ConductorProperties::applyChanges(): the Selection properties panel
// applies to each wire only the fields the user changed. Every field is
// checked on its own: change that one field, and a wire whose every field
// differs must take that field and keep all the others.
class tst_conductorapplychanges : public QObject
{
	Q_OBJECT

	using Setter = std::function<void(ConductorProperties &, int)>;

		// One setter per field. Variant 1 always differs from 0 and 2, so
		// a field that is not copied leaves the result visibly wrong;
		// two-valued fields reuse variant 0's value for 2.
	static QList<QPair<const char *, Setter>> fields()
	{
		return {
			{"type", [](ConductorProperties &p, int v) {
				p.type = v == 1 ? ConductorProperties::Single : ConductorProperties::Multi; }},
			{"color", [](ConductorProperties &p, int v) {
				p.color = QColor::fromRgb(10 + v, 0, 0); }},
			{"bicolor", [](ConductorProperties &p, int v) {
				p.m_bicolor = v == 1; }},
			{"color_2", [](ConductorProperties &p, int v) {
				p.m_color_2 = QColor::fromRgb(0, 10 + v, 0); }},
			{"dash_size", [](ConductorProperties &p, int v) {
				p.m_dash_size = 2 + v; }},
			{"style", [](ConductorProperties &p, int v) {
				p.style = Qt::PenStyle(Qt::SolidLine + v); }},
			{"text", [](ConductorProperties &p, int v) {
				p.text = QStringLiteral("text%1").arg(v); }},
			{"text_color", [](ConductorProperties &p, int v) {
				p.text_color = QColor::fromRgb(0, 0, 10 + v); }},
			{"formula", [](ConductorProperties &p, int v) {
				p.m_formula = QStringLiteral("formula%1").arg(v); }},
			{"cable", [](ConductorProperties &p, int v) {
				p.m_cable = QStringLiteral("cable%1").arg(v); }},
			{"bus", [](ConductorProperties &p, int v) {
				p.m_bus = QStringLiteral("bus%1").arg(v); }},
			{"function", [](ConductorProperties &p, int v) {
				p.m_function = QStringLiteral("function%1").arg(v); }},
			{"tension_protocol", [](ConductorProperties &p, int v) {
				p.m_tension_protocol = QStringLiteral("24V%1").arg(v); }},
			{"wire_color", [](ConductorProperties &p, int v) {
				p.m_wire_color = QStringLiteral("BU%1").arg(v); }},
			{"wire_section", [](ConductorProperties &p, int v) {
				p.m_wire_section = QStringLiteral("1.%1").arg(v); }},
			{"show_text", [](ConductorProperties &p, int v) {
				p.m_show_text = v == 1; }},
			{"text_size", [](ConductorProperties &p, int v) {
				p.text_size = 7 + v; }},
			{"cond_size", [](ConductorProperties &p, int v) {
				p.cond_size = 1.5 + v; }},
			{"verti_rotate_text", [](ConductorProperties &p, int v) {
				p.verti_rotate_text = 90.0 * v; }},
			{"horiz_rotate_text", [](ConductorProperties &p, int v) {
				p.horiz_rotate_text = 45.0 * v; }},
			{"one_text_per_folio", [](ConductorProperties &p, int v) {
				p.m_one_text_per_folio = v == 1; }},
			{"horizontal_alignment", [](ConductorProperties &p, int v) {
				p.m_horizontal_alignment = v == 0 ? Qt::AlignTop
					: v == 1 ? Qt::AlignBottom : Qt::AlignVCenter; }},
			{"vertical_alignment", [](ConductorProperties &p, int v) {
				p.m_vertical_alignment = v == 0 ? Qt::AlignLeft
					: v == 1 ? Qt::AlignRight : Qt::AlignHCenter; }},
			{"single_line_ground", [](ConductorProperties &p, int v) {
				p.singleLineProperties.hasGround = v == 1; }},
			{"single_line_neutral", [](ConductorProperties &p, int v) {
				p.singleLineProperties.hasNeutral = v == 1; }},
			{"single_line_pen", [](ConductorProperties &p, int v) {
				p.singleLineProperties.is_pen = v == 1; }},
			{"single_line_phases", [](ConductorProperties &p, int v) {
				p.singleLineProperties.setPhasesCount(v + 1); }},
		};
	}

		// Every field set to the given variant
	static ConductorProperties all(int variant)
	{
		ConductorProperties p;
		for (const auto &f : fields())
			f.second(p, variant);
		return p;
	}

	private slots:
		void eachFieldAlone_data()
		{
			QTest::addColumn<int>("index");
			const auto list = fields();
			for (int i = 0; i < list.size(); ++i)
				QTest::newRow(list.at(i).first) << i;
		}

			// The shown wire is all variant 0 and the user changes one
			// field to variant 1. The other wire holds variant 1 in every
			// other field, so copying one of them by mistake (they are
			// variant 0 in the edit) shows, booleans included; and variant
			// 2 in the edited field, so not copying it shows too.
		void eachFieldAlone()
		{
			QFETCH(int, index);
			const Setter set = fields().at(index).second;

			const ConductorProperties before = all(0);
			ConductorProperties after = before;
			set(after, 1);
			QVERIFY(after != before);

			ConductorProperties other = all(1);
			set(other, 2);
			ConductorProperties expected = other;
			set(expected, 1);
			QVERIFY(expected != other);

			other.applyChanges(before, after);
			QVERIFY(other == expected);
		}

			// Nothing edited: nothing copied, whatever the wire holds
		void noEditChangesNothing()
		{
			const ConductorProperties shown = all(0);
			ConductorProperties other = all(1);
			const ConductorProperties kept = other;
			other.applyChanges(shown, shown);
			QVERIFY(other == kept);
		}

			// Every field edited: the wire ends up exactly as edited, so
			// no field of the edit is left out of applyChanges -- the
			// block of a global overwrite excepted, which no edit copies
			// (@see blockIsNeverCopied)
		void everyFieldEdited()
		{
			ConductorProperties other = all(2);
			other.applyChanges(all(0), all(1));
			QVERIFY(other == all(1));
		}

			// A core of a cable takes its section, colour and type from
			// its cable: no edit of the panel writes over those three,
			// the way a potential and the conductor dialog leave a core
			// alone (Conductor::setPropertyToPotential)
		void aCableCoreKeepsItsWireData()
		{
			ConductorProperties shown;
			ConductorProperties edited = shown;
			edited.m_wire_color = QStringLiteral("BU");
			edited.m_wire_section = QStringLiteral("1.5 mm2");
			edited.m_conductor_type = QStringLiteral("H07V-K");
			edited.m_function = QStringLiteral("24V DC");
			edited.m_potential_type = QStringLiteral("N");

			ConductorProperties core;
			core.m_cable_uuid = QUuid::createUuid();
			core.m_cable_slot = 2;
			core.m_wire_color = QStringLiteral("GNYE");
			core.m_wire_section = QStringLiteral("2.5 mm2");
			core.m_conductor_type = QStringLiteral("H05V-K");
			const ConductorProperties own = core;

			core.applyChanges(shown, edited);

			QCOMPARE(core.m_wire_color, own.m_wire_color);
			QCOMPARE(core.m_wire_section, own.m_wire_section);
			QCOMPARE(core.m_conductor_type, own.m_conductor_type);
			QCOMPARE(core.m_cable_uuid, own.m_cable_uuid);
			QCOMPARE(core.m_cable_slot, own.m_cable_slot);
				//every other field of the edit reaches it
			QCOMPARE(core.m_function, edited.m_function);
			QCOMPARE(core.m_potential_type, edited.m_potential_type);
		}

			// Set the function on a wire with its own number and cable
		void functionOnTwoWires()
		{
			ConductorProperties shown;
			shown.text = QStringLiteral("101");
			shown.m_cable = QStringLiteral("W1");
			ConductorProperties edited = shown;
			edited.m_function = QStringLiteral("24V DC");

			ConductorProperties second;
			second.text = QStringLiteral("102");
			second.m_cable = QStringLiteral("W2");
			second.m_function = QStringLiteral("old");
			second.applyChanges(shown, edited);

			QCOMPARE(second.m_function, QStringLiteral("24V DC"));
			QCOMPARE(second.text, QStringLiteral("102"));
			QCOMPARE(second.m_cable, QStringLiteral("W2"));
		}

		// The fields a function separated terminal element lets through:
		// the voltage / protocol and the drawing of the wire cross to the
		// other side of the separation, every other edit stays on its own
		// side (ConductorProperties::applyNodePropertiesChange).
	static bool crossesSeparation(int index)
	{
		static const QList<const char *> fields_that_cross {
			"color", "bicolor", "color_2", "dash_size", "style",
			"tension_protocol", "cond_size"};
		return fields_that_cross.contains(fields().at(index).first);
	}

	void eachFieldAloneAcrossSeparation_data()
	{
		QTest::addColumn<int>("index");
		QTest::addColumn<bool>("crosses");
		const auto list = fields();
		for (int i = 0; i < list.size(); ++i)
			QTest::newRow(list.at(i).first) << i << crossesSeparation(i);
	}

		// As eachFieldAlone(), but the edit crosses a function separation:
		// a field that does not cross leaves the other side exactly as it
		// was, whatever the edit holds.
	void eachFieldAloneAcrossSeparation()
	{
		QFETCH(int, index);
		QFETCH(bool, crosses);
		const Setter set = fields().at(index).second;

		const ConductorProperties before = all(0);
		ConductorProperties after = before;
		set(after, 1);
		QVERIFY(after != before);

		ConductorProperties other = all(1);
		set(other, 2);
		const ConductorProperties kept = other;

		other.applyNodePropertiesChange(before, after);
		if (crosses) {
			ConductorProperties expected = kept;
			set(expected, 1);
			QVERIFY(other == expected);
		} else {
			QVERIFY(other == kept);
		}
	}

		// The dash pattern is one of those fields, taken as a whole
	void dashPatternCrossesTheSeparation()
	{
		ConductorProperties before;
		before.text = QStringLiteral("101");
		ConductorProperties after = before;
		after.m_dash_pattern.enabled = true;
		after.m_dash_pattern.dash = 12.5;
		after.m_dash_pattern.gap = 7.5;

		ConductorProperties other;
		other.text = QStringLiteral("102");
		other.m_function = QStringLiteral("fn");
		const ConductorProperties kept = other;
		other.applyNodePropertiesChange(before, after);

		QVERIFY(other.m_dash_pattern.enabled);
		QCOMPARE(other.m_dash_pattern.dash, 12.5);
		QCOMPARE(other.m_dash_pattern.gap, 7.5);
		QCOMPARE(other.text, QStringLiteral("102"));
		QCOMPARE(other.m_function, QStringLiteral("fn"));
		QVERIFY(other != kept);
	}

		// A new wire takes the fields the wires across a separation agree
		// on, and keeps its own where they disagree; the fields which never
		// cross stay its own whatever they agree on
	void agreedNodePropertiesAreTaken()
	{
		ConductorProperties one = all(1);
		ConductorProperties two = all(1);
		two.color = QColor(9, 9, 9);
		two.text = QStringLiteral("far");

		ConductorProperties target;
		target.m_function = QStringLiteral("own");
		const ConductorProperties kept = target;
		target.applyAgreedNodeProperties({one, two});

		QCOMPARE(target.m_tension_protocol, one.m_tension_protocol);
		QCOMPARE(target.cond_size, one.cond_size);
		QCOMPARE(static_cast<int>(target.style),
			 static_cast<int>(one.style));
		QCOMPARE(target.color, kept.color);
		QCOMPARE(target.text, kept.text);
		QCOMPARE(target.m_function, QStringLiteral("own"));

			// Nothing to take from: nothing changes
		ConductorProperties empty_target = all(2);
		const ConductorProperties empty_kept = empty_target;
		empty_target.applyAgreedNodeProperties({});
		QVERIFY(empty_target == empty_kept);

			// One wire only: every crossing field it agrees with itself
			// on is taken, and the text is not one of them
		ConductorProperties single = all(0);
		single.applyAgreedNodeProperties({one});
		QCOMPARE(single.color, one.color);
		QCOMPARE(single.m_tension_protocol, one.m_tension_protocol);
		QCOMPARE(single.text, QStringLiteral("text0"));
	}

		// The block of a global overwrite belongs to one wire alone: no
		// copy of an edit may take it, or ticking it on one wire would
		// tick it on every wire the edit reaches
	void blockIsNeverCopied()
	{
		ConductorProperties before;
		ConductorProperties after = before;
		after.m_block_global_overwrite = true;
		after.m_function = QStringLiteral("PWR");
			//Two fields which do cross, so the partial copies below have
			//something to copy at all
		after.color = QColor(255, 0, 0);
		after.m_tension_protocol = QStringLiteral("24V");

			//A wire taking the edit keeps its own block
		ConductorProperties other;
		other.m_function = QStringLiteral("old");
		other.applyChanges(before, after);
		QCOMPARE(other.m_function, QStringLiteral("PWR"));
		QCOMPARE(other.m_block_global_overwrite, false);

			//A wire which is blocked keeps its block while the rest of
			//the edit reaches it
		ConductorProperties blocked;
		blocked.m_function = QStringLiteral("old");
		blocked.m_block_global_overwrite = true;
		const ConductorProperties kept = blocked;
		blocked.applyChanges(before, after);
		QCOMPARE(blocked.m_function, QStringLiteral("PWR"));
		QVERIFY(blocked.m_block_global_overwrite);
		QVERIFY(blocked != kept);

			//Neither of the two partial copies crosses a separation or
			//a bridge, and a new wire does not take it either
		ConductorProperties node;
		node.applyNodePropertiesChange(before, after);
		QCOMPARE(node.color, after.color);
		QCOMPARE(node.m_block_global_overwrite, false);

		ConductorProperties bridge;
		bridge.applyTensionProtocolChange(before, after);
		QCOMPARE(bridge.m_tension_protocol, after.m_tension_protocol);
		QCOMPARE(bridge.m_block_global_overwrite, false);

		ConductorProperties agreed;
		agreed.applyAgreedNodeProperties({after});
		QCOMPARE(agreed.color, after.color);
		QCOMPARE(agreed.m_block_global_overwrite, false);
	}

		// The block is saved only when a wire is blocked, so a project
		// made before this existed is written exactly as it was and reads
		// back with every wire unblocked
	void blockIsWrittenOnlyWhenSet()
	{
		QDomDocument document;

			//A wire's second colour has no colour of its own until it
			//is read back, where it comes out black -- settled here so
			//this test is about the block and nothing else
		ConductorProperties plain;
		plain.m_color_2 = QColor(Qt::black);
		QDomElement plain_element = document.createElement(
			QStringLiteral("conductor"));
		plain.toXml(plain_element);
		QVERIFY(!plain_element.hasAttribute(
			QStringLiteral("block_global_overwrite")));

		ConductorProperties blocked = plain;
		blocked.m_block_global_overwrite = true;
		QDomElement blocked_element = document.createElement(
			QStringLiteral("conductor"));
		blocked.toXml(blocked_element);
		QCOMPARE(blocked_element.attribute(
			 QStringLiteral("block_global_overwrite")),
			 QStringLiteral("true"));

		ConductorProperties read_back;
		read_back.fromXml(blocked_element);
		QVERIFY(read_back.m_block_global_overwrite);
		QCOMPARE(read_back.attributes(), blocked.attributes());
		QVERIFY(read_back == blocked);

		ConductorProperties read_old;
		read_old.fromXml(plain_element);
		QVERIFY(!read_old.m_block_global_overwrite);
		QVERIFY(read_old == plain);
	}

		// Ticking the checkbox alone is a change of its own, so the edit
		// reaches the undo stack even when nothing else is edited
	void blockIsPartOfEquality()
	{
		ConductorProperties one, two;
		QVERIFY(one == two);

		two.m_block_global_overwrite = true;
		QVERIFY(two != one);
		QVERIFY(!(one == two));
	}

		// The block marks one wire and never travels: the comparisons
		// that ask whether the wires of a potential hold the same
		// properties must not be answered by it, and what a new wire
		// takes from an existing potential leaves it behind
	void theBlockIsNoValueAndNeverTravels()
	{
		ConductorProperties one;
		one.m_function = QStringLiteral("24V");
		ConductorProperties two = one;
		QVERIFY(one.sameValuesAs(two));

		two.m_block_global_overwrite = true;
			//Different, but the same values
		QVERIFY(two != one);
		QVERIFY(one.sameValuesAs(two));
		QVERIFY(two.sameValuesAs(one));

			//A field they really disagree on still shows
		two.m_function = QStringLiteral("0V");
		QVERIFY(!one.sameValuesAs(two));

		const ConductorProperties inherited = two.withoutBlock();
		QVERIFY(!inherited.m_block_global_overwrite);
		QCOMPARE(inherited.m_function, QStringLiteral("0V"));
		QVERIFY(!one.withoutBlock().m_block_global_overwrite);
	}
};

QTEST_GUILESS_MAIN(tst_conductorapplychanges)
#include "tst_conductorapplychanges.moc"
