/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/

// The operations of the MCP tool qet_edit, run inside QElectroTech on the
// project "qet". What each operation calls and takes is the table the Python
// server uses, in misc/qet-mcp/tools.json ("edit").
//
// All operations are checked before the first one runs: a mistake in the last
// one must not leave the others done.

function qetMcpEdit(table, operations, output)
{
	var UUID =
			/^\{?[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}\}?$/i;
	var lists = table.lists, limits = table.limits;
	var made = {};   // "$name" -> what its operation returned
	var folios = {}; // "$name" -> uuid of a folio an operation made
	var kinds = {};  // "$name" -> "folio", "box" or "item"
	var notes = [];  // of the operation running

	function Refused(text)
	{
		this.refused = text;
	}
	function refuse(index, text)
	{
		throw new Refused('operation ' + index + ': ' + text);
	}
	function show(v)
	{
		return v === undefined ? 'nothing' : JSON.stringify(v);
	}
	function note(text)
	{
		notes.push(text);
	}
	function isNumber(v)
	{
		return typeof v === 'number' && isFinite(v);
	}
	function isWhole(v)
	{
		return isNumber(v) && Math.floor(v) === v;
	}
	function isObject(v)
	{
		return v !== null && typeof v === 'object' && !Array.isArray(v);
	}
	function isUuid(v)
	{
		return typeof v === 'string' && UUID.test(v);
	}
	function has(o, k)
	{
		return Object.prototype.hasOwnProperty.call(o, k);
	}

	// ------------------------------------------------------ run-time helpers

	// A conductor named by uuid, as one of its ends, which is how the
	// conductor calls take it: an end whose terminal carries no other, so
	// that the call cannot pick the wrong one.
	function conductorEnd(folio, uuid)
	{
		var ends = qet.conductorEnds(folio, uuid);
		if (!ends || ends.length !== 2) {
			note('no conductor ' + uuid + ' on folio ' + folio);
			return null;
		}
		var lines = qet.conductors(folio);
		for (var k = 0; k < 2; k++) {
			if (ends[k] === '?') continue;
			var n = 0;
			for (var j = 0; j < lines.length; j++) {
				var p = lines[j].split(' : ')[0].split(' -- ');
				if (p[0] === ends[k] || p[1] === ends[k]) n++;
			}
			if (n === 1) {
				var m = ends[k].split(' terminal ');
				return {element : m[0], terminal : parseInt(m[1], 10)};
			}
		}
		note('conductor ' + uuid + ' shares both of its terminals with other ' +
				'conductors; the conductor calls address one by a terminal ' +
						'carrying ' +
				'only it');
		return null;
	}

	// The one conductor on a terminal, for the call that changes one wire
	function wireOn(folio, element, terminal)
	{
		var end = '{' + String(element).replace(/[{}]/g, '').toLowerCase() +
				  '} terminal ' + terminal;
		var on = qet.conductorUuids(folio).filter(function(uuid) {
			var ends = qet.conductorEnds(folio, uuid);
			return ends[0] === end || ends[1] === end;
		});
		if (on.length === 1) return on[0];
		note(end + ' carries ' + on.length +
				' conductors, so it names none; give ' +
				'"conductor", its uuid');
		return '';
	}

	// The index of a terminal named by uuid, on its own element
	function terminal(key, folio, element, uuid)
	{
		var t = qet.terminalIndex(folio, element, uuid);
		if (t < 0)
			note(key + ': no terminal ' + uuid + ' on element ' + element +
					' (or two of its terminals carry it)');
		return t;
	}

	function anyTerminal(folio, element, t)
	{
		return typeof t === 'string' ? qet.terminalIndex(folio, element, t) : t;
	}

	var helpers = {};

	helpers.qetMcpAlign = function(folio, elements, edge, to) {
		var reference = qet.elementGeometry(folio, to || elements[0]);
		if (reference.left === undefined) {
			note('no element ' + (to || elements[0]));
			return false;
		}
		var across = edge === 'left' || edge === 'center' || edge === 'right';
		function at(g)
		{
			if (edge === 'center') return (g.left + g.right) / 2;
			if (edge === 'middle') return (g.top + g.bottom) / 2;
			return g[edge];
		}
		var moved = 0;
		for (var i = 0; i < elements.length; i++) {
			if (elements[i] === to) continue;
			var g = qet.elementGeometry(folio, elements[i]);
			if (g.left === undefined) {
				note('no element ' + elements[i]);
				return false;
			}
			var d = at(reference) - at(g);
			if (Math.abs(d) < 1e-9) continue;
			if (!qet.moveElement(
						folio, elements[i], across ? d : 0, across ? 0 : d))
				return false;
			moved++;
		}
		return moved;
	};

	helpers.qetMcpDistribute = function(folio, elements, axis, pitch) {
		var k = axis === 'horizontal' ? 'x' : 'y', places = [];
		for (var i = 0; i < elements.length; i++) {
			var g = qet.elementGeometry(folio, elements[i]);
			if (g.left === undefined) {
				note('no element ' + elements[i]);
				return false;
			}
			places.push({e : elements[i], v : g[k]});
		}
		places.sort(function(a, b) {
			return a.v - b.v;
		});
		var n = places.length, first = places[0].v;
		var step = pitch > 0 ? pitch : (places[n - 1].v - first) / (n - 1);
		var moved = 0;
		for (var j = 1; j < n; j++) {
			var t = first + j * step;
			// An even split rounds to the grid, so symbols on it stay on it
			if (pitch <= 0 && j < n - 1)
				t = first + Math.round((t - first) / 10) * 10;
			var d = t - places[j].v;
			if (Math.abs(d) < 1e-9) continue;
			if (!qet.moveElement(folio, places[j].e, k === 'x' ? d : 0,
						k === 'y' ? d : 0))
				return false;
			moved++;
		}
		return moved;
	};

	helpers.qetMcpPlace = function(
			folio, path, term, near, near_term, side, gap, angle) {
		var step = {
			below : [ 0, 1 ],
			above : [ 0, -1 ],
			right : [ 1, 0 ],
			left : [ -1, 0 ]
		};
		var facing = {s : 'below', n : 'above', e : 'right', w : 'left'};
		var back = {below : 'n', above : 's', right : 'w', left : 'e'};
		var g = qet.elementGeometry(folio, near);
		if (g.left === undefined) {
			note('no element ' + near);
			return '';
		}
		var to = qet.terminalPosition(
				folio, near, anyTerminal(folio, near, near_term));
		if (to.x === undefined) {
			note('next_to_terminal ' + near_term + ' is not a terminal of ' +
					near);
			return '';
		}
		var el = qet.addElement(folio, path, g.x, g.y);
		if (!el) return '';
		// Turned first, so the terminal is measured where it ends up
		if (angle && !qet.rotateElement(folio, el, angle)) {
			qet.deleteElement(folio, el);
			return '';
		}
		var mine =
				qet.terminalPosition(folio, el, anyTerminal(folio, el, term));
		if (mine.x === undefined) {
			qet.deleteElement(folio, el);
			note('terminal ' + term + ' is not a terminal of ' + path);
			return '';
		}
		side = side || facing[to.facing];
		var s = step[side];
		if (!qet.moveElement(folio, el, to.x + s[0] * gap - mine.x,
					to.y + s[1] * gap - mine.y))
			return '';
		if (mine.facing !== back[side])
			note('terminal ' + term + ' of the new symbol faces ' +
					mine.facing + ', not ' + back[side] +
					': the wire to it will bend. Rotate the symbol ' +
							'(rotate_element) ' +
					'or name another terminal');
		return el;
	};

	helpers.qetMcpAlignTerminal = function(folio, el, term, to, to_term) {
		var a = qet.terminalPosition(
				folio, to, anyTerminal(folio, to, to_term));
		var b = qet.terminalPosition(folio, el, anyTerminal(folio, el, term));
		if (a.x === undefined || b.x === undefined) {
			note('terminal not found: ' +
					(a.x === undefined ? to + ' ' + to_term : el + ' ' + term));
			return false;
		}
		var along = a.facing === 'n' || a.facing === 's';
		return qet.moveElement(
				folio, el, along ? a.x - b.x : 0, along ? 0 : a.y - b.y);
	};

	// The folio's drawing area, inside its column and row headers
	function drawingArea(folio)
	{
		function border(p)
		{
			return qet.folioBorder(folio, p);
		}
		if (border('columns') === '') return null;
		var edge = 5, head = 20; // Diagram::margin, the headers' size
		return [
			edge + (border('display-rows') === 'true' ? head : 0),
			edge + (border('display-columns') === 'true' ? head : 0),
			edge + head + border('columns') * border('column-width'),
			edge + head + border('rows') * border('row-height')
		];
	}

	// The size a text will have: put on the folio, read back, undone. It goes
	// on empty and is filled in after, as texts() garbles the uuid of a text
	// that holds a "%1".
	function textSize(folio, text)
	{
		var i = qet.addText(folio, '', 0, 0);
		if (i < 0) return null;
		var uuid = qet.texts(folio)[i].split(' ').pop(), r = [];
		if (qet.setTextContent(folio, i, text)) {
			r = qet.query(
					"SELECT width, height FROM drawing_item_view WHERE uuid = '" +
					uuid + "'");
			qet.undo();
		}
		qet.undo();
		return r.length === 1 ? r[0] : null;
	}

	// Each column as wide as its widest text, up to the next grid step
	function fitColumns(plan, size)
	{
		var f = plan.fit, wide = [], xs = [ f.x ];
		for (var c = 0; c < f.columns; c++) wide.push(f.grid);
		plan.texts.forEach(function(t) {
			var c = t.box[0];
			wide[c] = Math.max(
					wide[c], Math.ceil(size(t).width / f.grid) * f.grid);
		});
		wide.forEach(function(w) {
			xs.push(xs[xs.length - 1] + w);
		});
		function place(b)
		{
			b[0] = xs[b[0]];
			b[2] = xs[b[2]];
		}
		place(plan.box);
		plan.shapes.forEach(function(p) {
			place(p.at);
		});
		plan.texts.forEach(function(t) {
			place(t.box);
		});
	}

	// Draws a plan, or nothing: every text is measured and found to fit
	// before the first shape is added
	helpers.qetMcpDraw = function(folio, plan) {
		var area = drawingArea(folio), box = plan.box, sizes = {}, at = [];
		function size(t)
		{
			return sizes['t' + t.text];
		}
		if (!area) {
			note('no folio ' + folio);
			return false;
		}
		for (var q = 0; q < plan.texts.length; q++) {
			var u = plan.texts[q];
			if (!size(u) && !(sizes['t' + u.text] = textSize(folio, u.text))) {
				note('could not measure ' + u.name);
				return false;
			}
		}
		if (plan.fit) fitColumns(plan, size);
		if (box[0] < area[0] || box[1] < area[1] || box[2] > area[2] ||
				box[3] > area[3]) {
			note(plan.name + ' (' + box.join(', ') +
					') is outside the drawing area (' + area.join(', ') +
					'); both are left, top, right, bottom');
			return false;
		}
		for (var i = 0; i < plan.texts.length; i++) {
			var t = plan.texts[i], b = t.box, s = size(t);
			if (s.width > b[2] - b[0] || s.height > b[3] - b[1]) {
				note(t.name + ' (' + JSON.stringify(t.text) + ') needs ' +
						Math.ceil(s.width) + ' x ' + Math.ceil(s.height) +
						' px and has ' + (b[2] - b[0]) + ' x ' + (b[3] - b[1]) +
						'; nothing was drawn');
				return false;
			}
			at.push([
				t.right ? b[2] - s.width : b[0],
				t.middle ? (b[1] + b[3] - s.height) / 2 : b[1]
			]);
		}
		for (var j = 0; j < plan.shapes.length; j++) {
			var p = plan.shapes[j], a = p.at;
			var n = qet.addShape(folio, p.shape, a[0], a[1], a[2], a[3]);
			if (n < 0) return false;
			for (var k in p.set)
				if (!qet.setShapeProperty(folio, n, k, p.set[k])) return false;
		}
		for (var m = 0; m < plan.texts.length; m++)
			if (qet.addText(folio, plan.texts[m].text, at[m][0], at[m][1]) < 0)
				return false;
		return {left : box[0], top : box[1], right : box[2], bottom : box[3]};
	};

	// -------------------------------------- what an operation that draws does

	var plans = {};

	function finite(i, op, key)
	{
		if (!isNumber(op[key]))
			refuse(i, '"' + key + '" must be a number, got ' + show(op[key]));
		return op[key];
	}

	// A dash-dot rectangle with the designation, and the description under it,
	// inside its top-right corner. A text's box is where it must stay.
	plans.add_location_frame = function(i, op) {
		var left = finite(i, op, 'left'), top = finite(i, op, 'top');
		var right = finite(i, op, 'right'), bottom = finite(i, op, 'bottom');
		if (left >= right || top >= bottom)
			refuse(i,
					'the frame needs left < right and top < bottom, got left ' +
							left + ', top ' + top + ', right ' + right +
							', bottom ' + bottom);
		var lines = [ 'designation', 'description' ].filter(function(key) {
			if (typeof op[key] !== 'string' || op[key].indexOf('\n') >= 0)
				refuse(i, '"' + key + '" must be one line of text, got ' +
								  show(op[key]));
			return op[key].trim() !== '';
		});
		if (!op.designation.trim())
			refuse(i,
					'"designation" is empty; give the location\'s name, ' +
							'e.g. "+CB"');
		var gap = limits.frame_text_gap, high = limits.frame_text_height;
		var pitch = limits.frame_line_pitch;
		var least = 2 * gap + high + (lines.length - 1) * pitch;
		if (bottom - top < least)
			refuse(i, 'the frame is ' + (bottom - top) + ' px high; its ' +
							  lines.join(' and ') + ' need ' + least);
		return {
			name : 'the frame',
			box : [ left, top, right, bottom ],
			shapes : [ {
				shape : 'rectangle',
				at : [ left, top, right, bottom ],
				set : {'line-style' : 'dashdot'}
			} ],
			texts : lines.map(function(key, n) {
				var y = top + gap + n * pitch;
				return {
					name : 'the ' + key,
					text : op[key],
					right : true,
					middle : false,
					box : [ left + gap, y, right - gap, y + high ]
				};
			})
		};
	};

	// One line per rule, one text per cell that has something in it. Without
	// column_widths the plan counts column lines across (0 is the left one),
	// and fitColumns() puts them where the measured texts need them.
	plans.add_text_table = function(i, op) {
		var x = finite(i, op, 'x'), y = finite(i, op, 'y'),
			height = finite(i, op, 'row_height');
		var rows = op.rows, widths = op.column_widths;
		if (!Array.isArray(rows) || !rows.length || !rows.every(function(r) {
				return Array.isArray(r) && r.length;
			}))
			refuse(i,
					'"rows" must be a non-empty list of rows, each a ' +
							'non-empty list of ' +
							'strings, got ' + show(rows));
		var columns = rows[0].length;
		rows.forEach(function(row, r) {
			if (row.length !== columns)
				refuse(i,
						'row ' + r + ' has ' + row.length +
								' cell(s) and row 0 has ' + columns +
								'; give every row the same number ("" for ' +
										'an empty cell)');
			row.forEach(function(cell, c) {
				if (typeof cell !== 'string')
					refuse(i, 'row ' + r + ', column ' + c +
									  ' must be a string, got ' + show(cell));
			});
		});
		if (rows.length * columns > limits.table_cells)
			refuse(i, 'a table takes at most ' + limits.table_cells +
							  ' cells (got ' + rows.length * columns +
							  '); split it');
		if (typeof op.header !== 'boolean')
			refuse(i, '"header" must be true or false, got ' + show(op.header));
		if (height <= 0) refuse(i, '"row_height" must be > 0, got ' + height);
		var fit = widths === null || widths === undefined;
		if (!fit && !(Array.isArray(widths) && widths.length === columns &&
							widths.every(function(w) {
								return isNumber(w) && w > 0;
							})))
			refuse(i, '"column_widths" must be a list of ' + columns +
							  ' number(s) > 0, one per column, got ' +
							  show(widths));
		var xs = [ fit ? 0 : x ], ys = [ y ];
		for (var c = 0; c < columns; c++)
			xs.push(fit ? c + 1 : xs[c] + widths[c]);
		for (var r = 0; r < rows.length; r++) ys.push(y + (r + 1) * height);
		var last_x = xs[columns], last_y = ys[rows.length];
		var shapes = ys.map(function(v, r) {
						   // The header is set apart by a heavier rule under it
						   return {
							   shape : 'line',
							   at : [ xs[0], v, last_x, v ],
							   set : op.header && r === 1 ? {width : '2'} : {}
						   };
					   }).concat(xs.map(function(h) {
			return {shape : 'line', at : [ h, ys[0], h, last_y ], set : {}};
		}));
		// A text's box may pass a rule, its writing not
		var over = limits.text_margin - limits.cell_text_clear, texts = [];
		rows.forEach(function(row, r) {
			row.forEach(function(cell, c) {
				if (cell.trim())
					texts.push({
						name : 'row ' + r + ', column ' + c,
						text : cell,
						right : false,
						middle : true,
						box : [
							xs[c], ys[r] - over, xs[c + 1], ys[r + 1] + over
						]
					});
			});
		});
		var plan = {
			name : 'the table',
			box : [ xs[0], ys[0], last_x, last_y ],
			shapes : shapes,
			texts : texts
		};
		if (fit) plan.fit = {x : x, columns : columns, grid : limits.grid};
		return plan;
	};

	// ---------------------------------------- arguments: checked, then found

	// Each returns a function that gives the argument when its turn comes:
	// an index can have shifted by then. "before" holds those already found.
	function reference(i, kind, value)
	{
		var indexed = /^\$([A-Za-z0-9_]+)\[(\d+)\]$/.exec(value);
		var name = indexed ? indexed[1] : value.slice(1);
		if (!has(kinds, name))
			refuse(i,
					'refers to ' + show(value) +
							', which no earlier operation defined (set "id": ' +
							show(name) + ' on the op that creates it)');
		if (kinds[name] === 'box')
			refuse(i,
					show(value) +
							' names a frame or table, whose result is its ' +
									'box, not an item; ' +
							'name its shapes and texts by uuid (the diff of ' +
									'this run lists them)');
		if (indexed)
			return function() {
				return made[name][Number(indexed[2])];
			};
		if (kind === 'folio' && kinds[name] === 'folio')
			return function() {
				return folios[name] ? qet.folioIndex(folios[name]) : made[name];
			};
		return function() {
			return made[name];
		};
	}

	function argument(i, key, kind, value)
	{
		function wrong(what)
		{
			refuse(i, '"' + key + '" must be ' + what + ', got ' + show(value));
		}
		function always()
		{
			return value;
		}
		function indexOr(what, find)
		{
			if (isUuid(value)) return find;
			if (!isWhole(value))
				wrong(what + ' index, its uuid, or a "$name" reference');
			return always;
		}
		if (kind === 'elmts') {
			if (!Array.isArray(value) || !value.length ||
					!value.every(function(v) {
						return typeof v === 'string';
					}))
				wrong('a non-empty list of elements (uuids or "$id" ' +
						'references)');
			var each = value.map(function(v) {
				return argument(i, key, 'elmt', v);
			});
			return function(before) {
				return each.map(function(e) {
					return e(before);
				});
			};
		}
		if (typeof value === 'string' && value[0] === '$')
			return reference(i, kind, value);
		switch (kind) {
		case 'num':
			if (!isNumber(value)) wrong('a number');
			return always;
		case 'bool':
			if (typeof value !== 'boolean') wrong('true or false');
			return always;
		case 'list':
			if (!Array.isArray(value) || !value.every(function(v) {
					return typeof v === 'string';
				}))
				wrong('a list of strings');
			return always;
		case 'indices':
			if (!Array.isArray(value) || !value.length || !value.every(isWhole))
				wrong('a non-empty list of integer indices');
			return always;
		case 'points':
		case 'nodes':
			checkPoints(i, key, kind, value);
			return always;
		case 'json': // checked with the operation
			return always;
		case 'folio':
			if (value === '')
				refuse(i,
						'"' + key +
								'" is empty -- a folio saved without a uuid ' +
										'has none in the ' +
								'file until the project is saved once; give ' +
										'its index instead');
			return indexOr('a folio', function() {
				return qet.folioIndex(value);
			});
		case 'table':
			return indexOr('a table', function(b) {
				return qet.tableIndex(b[0], value);
			});
		case 'text':
			return indexOr('a text', function(b) {
				return qet.textIndex(b[0], value);
			});
		case 'shape':
			return indexOr('a shape', function(b) {
				return qet.shapeIndex(b[0], value);
			});
		case 'image':
			return indexOr('an image', function(b) {
				return qet.imageIndex(b[0], value);
			});
		case 'element_text': // unique only within its element
			return indexOr('a text field', function(b) {
				return qet.elementTextIndex(b[0], b[1], value);
			});
		case 'term': // of the element before it
			return indexOr('a terminal', function(b) {
				return terminal(key, b[0], b[b.length - 1], value);
			});
		case 'anyterm': // of an element the helper finds or makes
			if (!isUuid(value) && !(isWhole(value) && value >= 0))
				wrong('a terminal index or its uuid');
			return always;
		}
		var text = value === null || value === undefined ? ''
				   : typeof value === 'object'           ? JSON.stringify(value)
				   : value === true                      ? 'True'
				   : value === false                     ? 'False'
														 : String(value);
		return function() {
			return text;
		};
	}

	function checkPoints(i, key, kind, value)
	{
		function isPoint(p)
		{
			return isObject(p) && isNumber(p.x) && isNumber(p.y);
		}
		if (!Array.isArray(value) || value.length < 2)
			refuse(i, '"' + key + '" must be a list of at least 2 ' + kind +
							  ', got ' + show(value));
		value.forEach(function(p) {
			if (!isPoint(p))
				refuse(i,
						'"' + key +
								'" entries must be {"x": num, "y": num, ' +
										'...}, got ' +
								show(p));
			if (kind === 'points') return;
			if (has(p, 'kind') &&
					[ 'corner', 'smooth', 'symmetric' ].indexOf(p.kind) < 0)
				refuse(i, '"' + key + '" entry kind ' + show(p.kind) +
								  ' must be corner, smooth or symmetric');
			['inHandle', 'outHandle'].forEach(function(handle) {
				if (has(p, handle) && !isPoint(p[handle]))
					refuse(i, '"' + key + '" entry "' + handle +
									  '" must be {"x": num, "y": num}');
			});
		});
	}

	// ------------------------------------------------- operations: checked

	function oneOf(i, what, value, list)
	{
		if (list.indexOf(value) < 0)
			refuse(i, 'unknown ' + what + ' ' + show(value) +
							  '; expected one of ' + list.join(', '));
	}

	function checkCustomFields(i, op)
	{
		if (has(op, 'property') || has(op, 'value'))
			refuse(i,
					'(set_folio) give either "custom" or "property" + ' +
							'"value", not both');
		if (!isObject(op.custom) || !Object.keys(op.custom).length)
			refuse(i,
					'"custom" must be a non-empty object of name -> value, ' +
							'got ' +
							show(op.custom));
		Object.keys(op.custom).forEach(function(key) {
			var value = op.custom[key];
			if (!/^[a-z0-9_-]+$/.test(key))
				refuse(i,
						'custom field name ' + show(key) +
								' must be lowercase letters, digits, - and _');
			if (value !== null &&
					lists.standard_folio_variables.indexOf(key) >= 0)
				refuse(i,
						show(key) +
								' is a field of every title block, not a ' +
										'custom one' +
								(lists.folio_properties.indexOf(key) >= 0
												? '; set it as "property": ' +
														  show(key)
												: ''));
			if (value !== null && typeof value !== 'string' &&
					typeof value !== 'number')
				refuse(i, 'custom field ' + show(key) +
								  ' must be a string, a number, or null to ' +
								  'remove it, got ' + show(value));
		});
	}

	function atLeast(i, op, count, more)
	{
		if (!Array.isArray(op.elements) || op.elements.length < count)
			refuse(i, op.op + ' needs at least ' + count + ' elements' +
							  (more || ''));
	}

	// Checks one operation and returns what runs it
	function prepare(i, op)
	{
		if (!isObject(op)) refuse(i, 'is not an object: ' + show(op));
		var name = op.op;
		if (typeof name !== 'string' || !has(table.ops, name))
			refuse(i, 'unknown op ' + show(name) + '; expected one of ' +
							  Object.keys(table.ops).sort().join(', '));
		var method = table.ops[name][0], spec = table.ops[name][1];
		var defaults = table.defaults[name] || {}, after = null,
			one_wire = false;
		op = Object.assign({}, defaults, op);

		switch (name) {
		case 'set_conductor':
			oneOf(i, 'conductor property', op.property,
					lists.conductor_properties);
			if (!has(op, 'scope')) op.scope = 'potential';
			oneOf(i, 'scope', op.scope, lists.conductor_scopes);
			one_wire = op.scope === 'wire';
			break;
		case 'add_text':
			if (Object.keys(table.text_format).some(function(k) {
					return has(op, k);
				})) {
				op = Object.assign({}, table.text_format, op);
				oneOf(i, 'align', op.align, lists.text_aligns);
				if (isNumber(op.size) && !(op.size >= 0 && op.size <= 1000))
					refuse(i,
							'"size" must be from 0 (the usual size) to 1000 ' +
									'points, got ' +
									op.size);
				method = 'addFormattedText';
				spec = spec.concat([
					[ 'size', 'num' ], [ 'bold', 'bool' ], [ 'align', 'str' ]
				]);
			}
			break;
		case 'set_folio':
			if (has(op, 'custom')) {
				checkCustomFields(i, op);
				method = 'setFolioCustomProperties';
				spec = [ [ 'folio', 'folio' ], [ 'custom', 'json' ] ];
			} else {
				oneOf(i, 'folio property', op.property, lists.folio_properties);
			}
			break;
		case 'set_title_block_template':
			if (typeof op.xml !== 'string')
				refuse(i,
						'(set_title_block_template) "xml" must be the ' +
								'template\'s XML as a ' +
								'string, got ' + show(op.xml));
			if (!has(op, 'folio')) spec = spec.slice(0, 1);
			break;
		case 'add_conductor':
			if (!has(op, 'route')) op.route = 'default';
			oneOf(i, 'route', op.route, lists.route_modes);
			if (op.route === 'avoid')
				after = function(v, args) {
					// The wire exists either way: no failure of the op
					if (v === true && qet.routeConductorBetween.apply(
											  qet, args) !== 'routed')
						note('no route around the symbols was found; the ' +
								'conductor keeps the default path');
				};
			break;
		case 'route_conductor':
			after = function(v) {
				if (v === 'no-route')
					note('no route around the symbols was found; the ' +
							'conductor keeps its path');
			};
			break;
		case 'route_conductors':
			if (!Array.isArray(op.conductors) || !op.conductors.length ||
					!op.conductors.every(isUuid))
				refuse(i,
						'"conductors" must be a non-empty list of conductor ' +
								'uuids ' +
								'(qet_conductors), got ' + show(op.conductors));
			if (op.conductors.length > limits.route_group)
				refuse(i, 'route_conductors takes at most ' +
								  limits.route_group + ' wires (got ' +
								  op.conductors.length +
								  '); route the rest in another op');
			after = function(v) {
				if (v === 'no-route')
					note('no order of the wires could be routed around the ' +
							'symbols; the wires keep ' +
							'their paths');
			};
			break;
		case 'set_conductor_path':
			after = function(v) {
				if (v === 'kept')
					note('the corners do not make horizontal and vertical ' +
							'segments; the conductor ' +
							'keeps its path');
			};
			break;
		case 'add_autonum':
		case 'remove_autonum':
		case 'rename_autonum':
			oneOf(i, 'kind', op.kind, lists.autonum_kinds);
			break;
		case 'search_and_replace':
			oneOf(i, 'kind', op.kind, lists.search_replace_kinds);
			if (op.kind === 'conductor')
				oneOf(i, 'conductor field', op.field,
						lists.conductor_properties);
			if (op.kind === 'element_info' && !op.field)
				refuse(i,
						'element_info needs a non-empty "field" ' +
								'(information key)');
			break;
		case 'set_conductor_default':
			oneOf(i, 'conductor default', op.property,
					lists.conductor_default_properties);
			break;
		case 'set_folio_border':
			oneOf(i, 'folio border property', op.property,
					lists.folio_border_properties);
			if (op.property === 'preset') {
				oneOf(i, 'folio preset', String(op.value).toLowerCase(),
						lists.folio_presets);
				after = function(v, args) {
					if (!v) return;
					// The frame and title block as a PDF export measures them:
					// plus its one-pixel line, at 96 pixels an inch, in points
					function b(p)
					{
						return qet.folioBorder(args[0], p);
					}
					function points(p)
					{
						return Math.ceil(Number(b(p)) + 1) * 0.75;
					}
					note(b('columns') + ' columns of ' + b('column-width') +
							', ' + b('rows') + ' rows of ' + b('row-height') +
							'; frame ' + points('width') + ' x ' +
							points('height') + ' pt');
				};
			}
			break;
		case 'add_element_text':
			oneOf(i, 'source', op.source, lists.element_text_sources);
			break;
		case 'set_element_text':
			oneOf(i, 'element-text property', op.property,
					lists.element_text_properties);
			break;
		case 'set_shape':
			oneOf(i, 'shape property', op.property, lists.shape_properties);
			break;
		case 'add_shape':
			oneOf(i, 'shape', op.shape, lists.shapes);
			break;
		case 'align_elements':
			oneOf(i, 'edge', op.edge, lists.align_edges);
			atLeast(i, op, 2);
			break;
		case 'distribute_elements':
			oneOf(i, 'axis', op.axis, lists.distribute_axes);
			if (isNumber(op.pitch) && op.pitch < 0)
				refuse(i, 'pitch must be >= 0 (0: spread evenly)');
			if (op.pitch > 0) atLeast(i, op, 2);
			else
				atLeast(i, op, 3, ' (or 2 with a "pitch")');
			break;
		case 'place_element':
			oneOf(i, 'side', op.side, lists.place_sides);
			if (isNumber(op.gap) && op.gap <= 0) refuse(i, 'gap must be > 0');
			break;
		}

		// "conductor": its uuid, in place of an element and a terminal, which
		// can carry several
		var wire = null;
		if (lists.conductor_uuid_ops.indexOf(name) >= 0 &&
				has(op, 'conductor')) {
			if (has(op, 'element') || has(op, 'terminal'))
				refuse(i,
						'(' + name +
								') give either "conductor" (its uuid) or ' +
										'"element" + ' +
								'"terminal", not both');
			if (op.conductor === '')
				refuse(i,
						'"conductor" is empty -- a conductor from a project ' +
								'saved before ' +
								'conductors carried a uuid has none in the ' +
										'file; name it by "element" + ' +
								'"terminal" instead');
			if (!isUuid(op.conductor))
				refuse(i, '"conductor" must be a conductor uuid, got ' +
								  show(op.conductor));
			wire = op.conductor;
			op.element = '';
			op.terminal = 0;
		}

		var plan = has(plans, name) ? plans[name](i, op) : null;
		var find = (plan ? spec.slice(0, 1) : spec).map(function(s) {
			if (!has(op, s[0]))
				refuse(i, '(' + name + ') is missing "' + s[0] + '"');
			return argument(i, s[0], s[1], op[s[0]]);
		});

		var id = op.id === undefined ? null : op.id;
		if (id !== null) {
			if (typeof id !== 'string' || !id || id[0] === '$')
				refuse(i,
						'"id" must be a non-empty name without a leading $, ' +
								'got ' +
								show(id));
			if (has(kinds, id))
				refuse(i, '"id" ' + show(id) + ' is already used');
			kinds[id] = plan                                        ? 'box'
						: lists.folio_making_ops.indexOf(name) >= 0 ? 'folio'
																	: 'item';
		}

		function run()
		{
			var args = [];
			find.forEach(function(f) {
				args.push(f(args));
			});
			// -1 is the project's own defaults: a folio that is not there
			// must not mean those
			if (name === 'set_conductor_default' && args[0] === -1 &&
					typeof op.folio === 'string')
				args[0] = -2;
			if (plan) args.push(plan);
			if (one_wire) {
				args.splice(1, 2, wire || wireOn(args[0], args[1], args[2]));
				return qet.setSingleConductorPropertyByUuid.apply(qet, args);
			}
			if (wire) {
				var end = conductorEnd(args[0], wire);
				if (!end) return false;
				args[1] = end.element;
				args[2] = end.terminal;
			}
			var result = method === null ? qet.addFolio()
						 : has(helpers, method)
								 ? helpers[method].apply(null, args)
								 : qet[method].apply(qet, args);
			if (after) after(result, args);
			return result;
		}
		return {name : name, id : id, run : run};
	}

	// ------------------------------------------------------------- all of it

	var steps;
	try {
		steps = operations.map(function(op, i) {
			return prepare(i, op);
		});
	} catch (e) {
		if (e instanceof Refused) return {refused : e.refused};
		throw e;
	}

	// What the calls return when they did nothing. By length, as QJSEngine
	// hands over an empty list that Array.isArray() does not know.
	function isFailure(v)
	{
		return v === false || v === '' || v === -1 ||
			   (typeof v === 'object' && v !== null &&
					   (v.length === 0 ||
							   (v.length === undefined &&
									   Object.keys(v).length === 0)));
	}

	var done = [], stop = false;
	// The rest would fail for the same reason and hide it
	for (var i = 0; i < steps.length && !stop; i++) {
		var step = steps[i], v;
		notes = [];
		try {
			v = step.run();
		} catch (e) { // saved all the same, to show how far it got
			v = false;
			note(String(e));
		}
		if (step.id !== null) {
			made[step.id] = v;
			if (kinds[step.id] === 'folio')
				folios[step.id] = v >= 0 ? qet.folioUuid(v) : '';
		}
		stop = isFailure(v);
		var record = {
			index : i,
			op : step.name,
			id : step.id,
			result : v,
			succeeded : !stop && v !== null && v !== undefined
		};
		if (notes.length) record.note = notes.join('; ');
		done.push(record);
	}
	return {
		missing_methods : [],
		operations : done,
		saved : qet.save(output),
		stopped_early : stop
	};
}
