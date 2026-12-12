# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech.
#
# QElectroTech is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 2 of the License, or
# (at your option) any later version.
#
# QElectroTech is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with QElectroTech.  If not, see <http://www.gnu.org/licenses/>.
"""Tests of the match of a title block cell's string with a template's
value (titleblock._shortest(), _longest()): the same values as the
regular expressions it replaced, on every value of the shipped templates
and on made-up ones, and in a time that does not blow up."""

import os
import random
import re
import sys
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

import titleblock as TB  # noqa: E402

FOLDER = os.path.normpath(os.path.join(HERE, "..", "..", "..", "titleblocks"))


def old_match(value, text):
    """The match before the linear one: (.*?) for each variable, then
    (.*); (shortest values, longest values), or None."""
    parts, last = [], 0
    for m in TB.VARIABLE.finditer(value):
        parts.append(re.escape(value[last:m.start()]))
        parts.append("(.*?)")
        last = m.end()
    parts.append(re.escape(value[last:]))
    regex = "".join(parts)
    lazy = re.fullmatch(regex, text)
    if not lazy:
        return None
    greedy = re.fullmatch(regex.replace("(.*?)", "(.*)"), text)
    return lazy.groups(), greedy.groups() if greedy else None


def new_match(value, text):
    fixed, _ = TB._pieces(value)
    shortest = TB._shortest(fixed, text)
    if shortest is None:
        return None
    return shortest, TB._longest(fixed, text)


FIXED = ["", "-", "/", " / ", ":", "\n", "a\nb", "--", "-/", "x"]
LETTERS = "-/: \nab x"


def made_up_values(rng, count):
    """Values of 0 to 6 variables between fixed texts that also occur in
    the variables' values and hold line breaks."""
    out = []
    for _ in range(count):
        n = rng.randint(0, 6)
        value = rng.choice(FIXED)
        for i in range(n):
            value += "%{v" + str(i) + "}" + rng.choice(FIXED)
        out.append(value)
    return out


def texts_for(rng, value, count):
    """Strings for @p value: half made from it (values from the letters of
    its fixed texts, so they often read two ways), half at random."""
    fixed, names = TB._pieces(value)
    alphabet = "".join(sorted(set("".join(fixed)) | set(LETTERS))) or LETTERS
    out = []
    for i in range(count):
        if i % 2 == 0:
            text = fixed[0]
            for part in fixed[1:]:
                text += "".join(rng.choice(alphabet) for _ in range(rng.randint(0, 5))) + part
        else:
            text = "".join(rng.choice(alphabet) for _ in range(rng.randint(0, 40)))
        out.append(text[:40] if i % 2 else text)
    return out


class EquivalenceTest(unittest.TestCase):
    """Every case gives what the regular expressions gave."""

    def compare(self, values, rng, per_value):
        cases = matched = ambiguous = 0
        for value in values:
            for text in texts_for(rng, value, per_value) + [""]:
                old, new = old_match(value, text), new_match(value, text)
                self.assertEqual(old, new, (value, text))
                cases += 1
                matched += old is not None
                ambiguous += old is not None and old[0] != old[1]
        return cases, matched, ambiguous

    @unittest.skipUnless(os.path.isdir(FOLDER), "no titleblocks/ beside tools/")
    def test_shipped_values(self):
        values = sorted({v.strip() for t in TB.templates(FOLDER) for c in t.cells
                         for v in (c.values or [""])})
        cases, matched, ambiguous = self.compare(values, random.Random(2157), 200)
        self.assertGreater(matched, 1000)
        self.assertGreater(cases, 30000)

    def test_made_up_values(self):
        rng = random.Random(2157)
        values = made_up_values(rng, 600)
        cases, matched, ambiguous = self.compare(values, rng, 200)
        self.assertGreater(ambiguous, 1000)
        self.assertGreater(cases, 100000)


class TimeTest(unittest.TestCase):
    """Strings no cell has, which made the regular expressions backtrack."""

    def setUp(self):
        self.start = time.time()

    def tearDown(self):
        self.assertLess(time.time() - self.start, 1, "took too long")

    def test_ten_variables_and_a_megabyte(self):
        value = "-".join("%{v" + str(i) + "}" for i in range(10)) + "."
        self.assertIsNone(new_match(value, "-" * 1000000))
        self.assertEqual(len(new_match(value, "-" * 1000000 + ".")[0]), 10)

    def test_slashes_ending_in_a_line_break(self):
        for value in ("%{folio-id}/%{folio-total}", "%{folio-id} / %{folio-total}",
                      "FOLIO\n%{folio-id}/%{folio-total}"):
            self.assertIsNone(new_match(value, "/" * 1000000 + "\n"))


if __name__ == "__main__":
    unittest.main()
