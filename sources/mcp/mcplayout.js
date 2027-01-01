/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/

// The MCP tool qet_layout_check: how well a folio's drawing reads, and the
// moves that mend it. It works on what the "script" of "layout" in
// misc/qet-mcp/tools.json read from a project, without QElectroTech, so that
// every rule can be tried with made-up geometry. The rules, and the numbers
// they go by, are in the same place: the Python server has them too.
//
// A box is [left, top, right, bottom], a point [x, y].

function qetMcpLayout(layout)
{
	var RULES = layout.rules, N = layout.numbers, GRID = N.grid, EPS = 1e-6;

	// As Python rounds: a tie goes to the even digit
	function round(v, digits)
	{
		var p = Math.pow(10, digits || 0), x = v * p, f = Math.floor(x);
		if (x - f === 0.5 && x / p === v) return (f % 2 === 0 ? f : f + 1) / p;
		return Number(v.toFixed(digits || 0));
	}
	// The same order in, the same order out, whatever the engine does
	function sortBy(list, key)
	{
		return list
				.map(function(v, i) {
					return {v : v, k : key(v).concat(i)};
				})
				.sort(function(a, b) {
					for (var i = 0; i < a.k.length; i++) {
						if (a.k[i] < b.k[i]) return -1;
						if (a.k[i] > b.k[i]) return 1;
					}
					return 0;
				})
				.map(function(e) {
					return e.v;
				});
	}
	function number(v)
	{
		if (typeof v === 'string' && v.trim() !== '') v = Number(v);
		return typeof v === 'number' && isFinite(v) ? v : null;
	}
	function numbers(list)
	{
		var out = list.map(number);
		return out.indexOf(null) < 0 ? out : null;
	}
	function at(map, key, make)
	{
		if (!map.has(key)) map.set(key, make);
		return map.get(key);
	}
	function pairOf(a, b)
	{
		return a < b ? a + '|' + b : b + '|' + a;
	}
	// Joins things into groups
	function Groups()
	{
		var parent = new Map();
		this.root = function(k) {
			while (at(parent, k, k) !== k) {
				parent.set(k, at(parent, parent.get(k), parent.get(k)));
				k = parent.get(k);
			}
			return k;
		};
		this.join = function(a, b) {
			parent.set(this.root(a), this.root(b));
		};
	}

	// ----------------------------------------------------------- geometry

	function boxOf(g)
	{
		return g ? numbers([ g.left, g.top, g.right, g.bottom ]) : null;
	}
	function contains(a, b)
	{
		return a[0] <= b[0] && a[1] <= b[1] && a[2] >= b[2] && a[3] >= b[3] &&
			   !(a[0] === b[0] && a[1] === b[1] && a[2] === b[2] &&
					   a[3] === b[3]);
	}
	function overlaps(a, b, margin)
	{
		return Math.min(a[2], b[2]) - Math.max(a[0], b[0]) > margin &&
			   Math.min(a[3], b[3]) - Math.max(a[1], b[1]) > margin;
	}
	// Does p-q, along an axis, run through the inside of the box?
	function runsThrough(p, q, box, margin)
	{
		if (margin === undefined) margin = 1;
		var l = box[0] + margin, t = box[1] + margin, r = box[2] - margin,
			b = box[3] - margin;
		if (l >= r || t >= b) return false;
		if (Math.abs(p[1] - q[1]) < EPS)
			return t < p[1] && p[1] < b &&
				   Math.min(Math.max(p[0], q[0]), r) -
								   Math.max(Math.min(p[0], q[0]), l) >
						   EPS;
		if (Math.abs(p[0] - q[0]) < EPS)
			return l < p[0] && p[0] < r &&
				   Math.min(Math.max(p[1], q[1]), b) -
								   Math.max(Math.min(p[1], q[1]), t) >
						   EPS;
		return false;
	}
	function centre(b)
	{
		return [ (b[0] + b[2]) / 2, (b[1] + b[3]) / 2 ];
	}
	function grown(b, by)
	{
		return [ b[0] - by, b[1] - by, b[2] + by, b[3] + by ];
	}
	function shifted(b, d)
	{
		return [ b[0] + d[0], b[1] + d[1], b[2] + d[0], b[3] + d[1] ];
	}
	// A margin wider than half of it would leave a thin text ("-", "I")
	// nothing to be touched in
	function thinnest(b)
	{
		return Math.min(b[2] - b[0], b[3] - b[1]);
	}
	// The reach that asks a line to run that deep inside the box, or through
	// its middle when it is thinner than twice that
	function crossReach(box, depth)
	{
		return -Math.min(depth, 0.49 * thinnest(box));
	}
	// Do the lines close round the point, in all four directions?
	function enclosed(p, lines)
	{
		var hit = {};
		lines.forEach(function(l) {
			var x1 = l[0][0], y1 = l[0][1], x2 = l[1][0], y2 = l[1][1];
			if ((y1 - p[1]) * (y2 - p[1]) <= 0 && y1 !== y2)
				hit[x1 + (p[1] - y1) * (x2 - x1) / (y2 - y1) < p[0] ? 'w'
																	: 'e'] = 1;
			if ((x1 - p[0]) * (x2 - p[0]) <= 0 && x1 !== x2)
				hit[y1 + (p[0] - x1) * (y2 - y1) / (x2 - x1) < p[1] ? 'n'
																	: 's'] = 1;
		});
		return Object.keys(hit).length === 4;
	}
	// Does the line p-q, at any angle, come within reach of the box? It is
	// clipped to the box grown by that (Liang-Barsky); a reach below 0 asks
	// for it to run that far inside.
	function touches(p, q, box, reach)
	{
		var b = grown(box, reach), dx = q[0] - p[0], dy = q[1] - p[1], lo = 0,
			hi = 1;
		var sides = [
			[ -dx, p[0] - b[0] ], [ dx, b[2] - p[0] ], [ -dy, p[1] - b[1] ],
			[ dy, b[3] - p[1] ]
		];
		for (var i = 0; i < 4; i++) {
			var d = sides[i][0], gap = sides[i][1];
			if (Math.abs(d) < 1e-12) {
				if (gap < 0) return false;
				continue;
			}
			if (d < 0) lo = Math.max(lo, gap / d);
			else
				hi = Math.min(hi, gap / d);
			if (lo > hi) return false;
		}
		return true;
	}
	// Do a horizontal and a vertical line cross, inside both?
	function crosses(a, b, c, d)
	{
		var h, v;
		if (Math.abs(a[1] - b[1]) < EPS && Math.abs(c[0] - d[0]) < EPS) {
			h = [ a, b ];
			v = [ c, d ];
		} else if (Math.abs(a[0] - b[0]) < EPS && Math.abs(c[1] - d[1]) < EPS) {
			h = [ c, d ];
			v = [ a, b ];
		} else {
			return false;
		}
		var x = v[0][0], y = h[0][1];
		return Math.min(h[0][0], h[1][0]) + EPS < x &&
			   x < Math.max(h[0][0], h[1][0]) - EPS &&
			   Math.min(v[0][1], v[1][1]) + EPS < y &&
			   y < Math.max(v[0][1], v[1][1]) - EPS;
	}
	function segments(points)
	{
		return points.slice(1).map(function(q, i) {
			return [ points[i], q ];
		});
	}
	// Without the steps of no length and the corners that are none
	function simplified(points)
	{
		var out = [];
		points.forEach(function(p) {
			var n = out.length, b = out[n - 1], a = out[n - 2];
			if (n && Math.abs(p[0] - b[0]) < EPS && Math.abs(p[1] - b[1]) < EPS)
				return;
			if (n > 1 && ((Math.abs(a[0] - b[0]) < EPS &&
								  Math.abs(b[0] - p[0]) < EPS) ||
								 (Math.abs(a[1] - b[1]) < EPS &&
										 Math.abs(b[1] - p[1]) < EPS)))
				out[n - 1] = p;
			else
				out.push(p);
		});
		return out;
	}
	// Which way a terminal sends its wire, or null if not along an axis
	function facing(dock, next)
	{
		var dx = next[0] - dock[0], dy = next[1] - dock[1];
		if (Math.abs(dx) < EPS && Math.abs(dy) > EPS)
			return [ 0, dy > 0 ? 1 : -1 ];
		if (Math.abs(dy) < EPS && Math.abs(dx) > EPS)
			return [ dx > 0 ? 1 : -1, 0 ];
		return null;
	}
	// How far to the nearest grid line
	function toGrid(v)
	{
		return round(v / GRID) * GRID - v;
	}
	// The gap between two lines that run side by side for long enough
	function parallelGap(s, t)
	{
		for (var i = 0; i < 2; i++) {
			var o = 1 - i;
			if (Math.abs(s[0][o] - s[1][o]) < EPS &&
					Math.abs(t[0][o] - t[1][o]) < EPS) {
				var lo = Math.max(
						Math.min(s[0][i], s[1][i]), Math.min(t[0][i], t[1][i]));
				var hi = Math.min(
						Math.max(s[0][i], s[1][i]), Math.max(t[0][i], t[1][i]));
				if (hi - lo >= N.parallel_run)
					return Math.abs(s[0][o] - t[0][o]);
			}
		}
		return null;
	}
	function gapBetween(a, b)
	{
		return Math.hypot(Math.max(a[0] - b[2], b[0] - a[2], 0),
				Math.max(a[1] - b[3], b[1] - a[3], 0));
	}
	// Which sides of "of" the centre of the box is past, in this order
	function sidesOf(box, of)
	{
		var c = centre(box);
		return (c[0] - of[2] > EPS ? 'e' : '') +
			   (of[1] - c[1] > EPS ? 'n' : '') +
			   (c[1] - of[3] > EPS ? 's' : '') +
			   (of[0] - c[0] > EPS ? 'w' : '');
	}

	// -------------------------------------------------- what is on a folio

	// A symbol text: its box, and "ink", what of it is drawn
	function textsOf(list)
	{
		var out = [];
		(list || []).forEach(function(t) {
			var g = t.box || {}, box = boxOf(g);
			if (!box) return;
			var ink = boxOf(g.ink);
			if (!ink && !t.measured) { // its box, less the text item's margin
				var pad = N.symbol_text_pad;
				ink = [
					box[0] + pad[0], box[1] + pad[1], box[2] - pad[2],
					box[3] - pad[3]
				];
				if (ink[2] <= ink[0] || ink[3] <= ink[1]) ink = null;
			}
			out.push({
				index : t.index,
				source : t.source || '',
				info : t.info || '',
				box : box,
				ink : ink,
				measured : !!boxOf(g.ink),
				slanted : !!g.slanted
			});
		});
		return out;
	}
	function isLabel(t)
	{
		return t.source === 'info' && t.info === 'label';
	}

	// Where a symbol is drawn, as near as can be told: round its terminals.
	// The box it declares is often much bigger, with room for texts.
	function bodyOf(s)
	{
		var xs = [], ys = [];
		for (var i = 0; i < s.terminals.length; i++) {
			var p = numbers([ s.terminals[i].x, s.terminals[i].y ]);
			if (!p) return null;
			xs.push(p[0]);
			ys.push(p[1]);
		}
		if (!xs.length) return null;
		var pad = N.symbol_body_pad, b = s.box;
		var box = [
			Math.max(b[0], Math.min.apply(null, xs) - pad),
			Math.max(b[1], Math.min.apply(null, ys) - pad),
			Math.min(b[2], Math.max.apply(null, xs) + pad),
			Math.min(b[3], Math.max.apply(null, ys) + pad)
		];
		return box[2] > box[0] && box[3] > box[1] ? box : null;
	}

	// The folio's drawing area: inside its headers, above the title block. A
	// hidden header leaves its room to it (BorderTitleBlock::insideBorderRect)
	function drawingArea(b)
	{
		var v = b && numbers([
			b.columns, b['column-width'], b.rows, b['row-height']
		]);
		if (!v) return null;
		var rows = b['display-rows'] === 'true',
			columns = b['display-columns'] === 'true';
		var left = N.border_margin + (rows ? N.border_header : 0);
		var top = N.border_margin + (columns ? N.border_header : 0);
		return [
			left, top, left + v[0] * v[1] + (rows ? 0 : N.border_header),
			top + v[2] * v[3] + (columns ? 0 : N.border_header)
		];
	}

	// Which edge of the area the box comes near; "" when it is clear
	function pastMargin(box, area, margin)
	{
		if (box[0] < area[0] || box[1] < area[1] || box[2] > area[2] ||
				box[3] > area[3])
			return 'outside';
		if (box[0] - area[0] < margin) return 'w';
		if (box[1] - area[1] < margin) return 'n';
		if (area[2] - box[2] < margin) return 'e';
		if (area[3] - box[3] < margin) return 's';
		return '';
	}

	// A free text's lines as boxes, guessed: only its corner can be read
	function textLines(t, size)
	{
		var k = size / 9, pad = N.text_pad, out = [];
		String(t.text || '').split('\n').forEach(function(line, i) {
			line = line.replace(/\s+$/, '');
			if (!line.trim()) return;
			var length = Array.from(line).length;
			var lead = length - Array.from(line.replace(/^\s+/, '')).length;
			var top = t.y + pad + i * N.text_line_h * k;
			out.push([
				t.x + pad + lead * N.text_char_w * k, top,
				t.x + pad + length * N.text_char_w * k, top + N.text_glyph_h * k
			]);
		});
		return out;
	}

	// A shape's box without the pen and handle margin it is reported with,
	// and the lines along an axis that it draws. One turned at an angle has a
	// box that is not its outline.
	function shapeParts(shape, turned, kind)
	{
		var box = boxOf(shape), pad = N.shape_pad;
		if (!box || box[2] < box[0] || box[3] < box[1])
			return {box : null, lines : []};
		var c = centre(box), wide = box[2] - box[0] >= 2 * pad,
			high = box[3] - box[1] >= 2 * pad;
		var l = wide ? box[0] + pad : c[0], r = wide ? box[2] - pad : c[0];
		var t = high ? box[1] + pad : c[1], b = high ? box[3] - pad : c[1];
		// The type as saved; the name the folio gives is in the user's language
		var name = String(kind || shape.name || '').toLowerCase();
		var rectangle = kind ? name === 'rectangle' : name.indexOf('rect') >= 0;
		var line = kind ? name === 'line'
						: name.indexOf('line') >= 0 && name.indexOf('poly') < 0;
		if (!turned && rectangle)
			return {
				box : [ l, t, r, b ],
				lines : [
					[ [ l, t ], [ r, t ] ], [ [ r, t ], [ r, b ] ],
					[ [ l, b ], [ r, b ] ], [ [ l, t ], [ l, b ] ]
				]
			};
		// A straight line's box is as wide across as its pen
		if (!turned && line && r - l <= N.shape_line_pen)
			return {
				box : [ c[0], t, c[0], b ],
				lines : [ [ [ c[0], t ], [ c[0], b ] ] ]
			};
		if (!turned && line && b - t <= N.shape_line_pen)
			return {
				box : [ l, c[1], r, c[1] ],
				lines : [ [ [ l, c[1] ], [ r, c[1] ] ] ]
			};
		return {box : [ l, t, r, b ], lines : []};
	}

	// ------------------------------------------------------- one folio

	// The fixes are planned together, one move a symbol, because they meet:
	// two jogs can ask one symbol to move two ways, and a snap to the grid can
	// bend a straight wire. Straight wires come first and hold their symbols
	// on their axis; jogs then move a symbol not held yet; snaps to the grid
	// come last. So all of "fixes" go together, and one finding's fix after
	// another does not.
	function folio(data, max_shift)
	{
		var index = data.folio, findings = [];
		var symbols = new Map(), wires = [], unread = [],
			wire_count = new Map();
		var joined = new Set(); // pairs of symbols with a wire between them
		var dirty = {wires : new Set(), symbols : new Set(), items : new Set()};
		var move = new Map(); // symbol -> [dx, dy], the one planned move
		var held = new Set(); // symbol + axis, decided by a wire

		function add(rule, fields)
		{
			var f = Object.assign({
				rule : rule,
				severity : RULES[rule].severity,
				folio : index + 1,
				note : RULES[rule].note
			},
					fields);
			findings.push(f);
			return f;
		}
		function moved(u)
		{
			return move.get(u) || [ 0, 0 ];
		}

		(data.elements || []).forEach(function(e) {
			var box = boxOf(e.g);
			if (!box) return;
			symbols.set(e.uuid, {
				uuid : e.uuid,
				name : e.name || '',
				label : e.label || '',
				// No terminals: a label holder or a drawing aid, put on
				// top of other symbols on purpose
				annotation : e.terminals === 0,
				x : e.g.x || 0,
				y : e.g.y || 0,
				xy : [ e.g.x || 0, e.g.y || 0 ],
				rotation : e.g.rotation || 0,
				box : box,
				docks : [],
				labelbox : boxOf(e.labelbox),
				texts : textsOf(e.texts),
				linktype : e.linktype || '',
				terminals : e.tpos || [],
				outline : (e.outline || []).map(function(l) {
					return [ [ l[0], l[1] ], [ l[2], l[3] ] ];
				})
			});
		});
		(data.conductors || []).forEach(function(w) {
			var raw = w.ends || [];
			var ends = raw.map(function(e) {
				return e.indexOf(' terminal ') >= 0 ? e.split(' terminal ')[0]
													: '';
			});
			if (ends.length === 2 && ends[0] && ends[1])
				joined.add(pairOf(ends[0], ends[1]));
			ends.forEach(function(e) {
				if (e) wire_count.set(e, (wire_count.get(e) || 0) + 1);
			});
			if (!w.path || !w.path.length) {
				unread.push(w.uuid || '');
				return;
			}
			var points = w.path.map(function(p) {
				return [ p.x, p.y ];
			});
			ends = ends.concat([ '', '' ]).slice(0, 2);
			if (symbols.has(ends[0]))
				symbols.get(ends[0]).docks.push(points[0]);
			if (symbols.has(ends[1]))
				symbols.get(ends[1]).docks.push(points[points.length - 1]);
			points = simplified(points);
			wires.push({
				uuid : w.uuid || '',
				ends : ends,
				points : points,
				lines : segments(points),
				bends : Math.max(0, points.length - 2),
				num : w.num,
				shown : w.shown,
				terminals : raw.filter(function(e) {
					return e && e !== '?';
				}),
				box : boxOf(w.tbox),
				slanted : !!(w.tbox && w.tbox.slanted)
			});
		});
		var all = Array.from(symbols.values());
		var solid = all.filter(function(s) {
			return !s.annotation;
		});
		var sheet = {
			data : data,
			index : index,
			all : all,
			symbols : symbols,
			solid : solid,
			wires : wires,
			add : add,
			dirty : dirty,
			move : move,
			moved : moved,
			held : held,
			wire_count : wire_count,
			blocked : blocked
		};

		// Would the whole planned move put this symbol on another, or across a
		// wire it is not on, where it was not before?
		function blocked(u, total)
		{
			var me = symbols.get(u);
			if (me.annotation) return false;
			var old = me.box, now = shifted(old, total);
			return solid.some(function(o) {
				if (o === me) return false;
				var b = shifted(o.box, moved(o.uuid));
				if (contains(b, old) || contains(old, b) || contains(b, now) ||
						contains(now, b))
					return false;
				return overlaps(now, b, GRID) && !overlaps(old, o.box, GRID);
			}) || wires.some(function(w) {
				return w.ends.indexOf(u) < 0 && w.lines.some(function(l) {
					return runsThrough(l[0], l[1], now) &&
						   !runsThrough(l[0], l[1], old);
				});
			});
		}
		function moveOp(u)
		{
			var d = move.get(u);
			if (!d || (Math.abs(d[0]) <= EPS && Math.abs(d[1]) <= EPS))
				return null;
			return {
				op : 'move_element',
				folio : index,
				element : u,
				dx : round(d[0], 3),
				dy : round(d[1], 3)
			};
		}
		sheet.moveOp = moveOp;
		function reroute(w)
		{
			return {op : 'route_conductor', folio : index, conductor : w.uuid};
		}

		var length = {vertical : 0, horizontal : 0};
		wires.forEach(function(w) {
			w.lines.forEach(function(l) {
				length[Math.abs(l[0][0] - l[1][0]) < EPS ? 'vertical'
														 : 'horizontal'] +=
						Math.abs(l[0][0] - l[1][0]) +
						Math.abs(l[0][1] - l[1][1]);
			});
		});

		// Wires whose terminals face each other: straight ones first, to hold
		// their symbols, then jogs, the smallest first
		var in_line = [];
		function extraBends(w, needed)
		{
			add('extra_bends', {
				conductor : w.uuid,
				bends : w.bends,
				needed : needed,
				fix : reroute(w)
			});
			dirty.wires.add(w.uuid);
		}
		wires.forEach(function(w) {
			var p = w.points, n = p.length;
			if (n < 2) return;
			var a = p[0], b = p[n - 1], fa = facing(a, p[1]),
				fb = facing(b, p[n - 2]), i;
			if (!fa || !fb) return;
			if (fa[0] === 0 && fb[0] === 0) i = 0;
			else if (fa[1] === 0 && fb[1] === 0)
				i = 1;
			else { // an L at best
				if (w.bends > 1) extraBends(w, 1);
				return;
			}
			var o = 1 - i;
			var faces = fa[o] === (b[o] > a[o] ? 1 : -1) && fb[o] === -fa[o];
			var off = Math.abs(b[i] - a[i]);
			var straight = faces && off < EPS;
			var jog = faces && off >= EPS && off <= max_shift && w.bends > 0;
			if (straight || jog)
				in_line.push(
						{w : w, i : i, a : a, b : b, off : off, jog : jog});
			if (!jog && w.bends > (straight ? 0 : 2))
				extraBends(w, straight ? 0 : 2);
		});

		// Symbols that straight wires put in line, along an axis
		var rows = new Groups(), AXIS = [ 'x', 'y' ];
		sortBy(in_line, function(l) {
			return [ l.jog ? 1 : 0, l.off ];
		}).forEach(function(l) {
			var w = l.w, i = l.i, ea = w.ends[0], eb = w.ends[1];
			// As it will be after the moves planned so far
			var left = (l.b[i] + moved(eb)[i]) - (l.a[i] + moved(ea)[i]),
				mover = null;
			if (Math.abs(left) > EPS) {
				// The end that lands on the grid, then the one with fewer
				// other wires; if equal the second, so the first anchors a
				// chain
				var free = [ ea, eb ].filter(function(e) {
					return symbols.has(e) && !held.has(e + AXIS[i]);
				});
				sortBy(free, function(e) {
					var to = symbols.get(e).xy[i] + moved(e)[i] +
							 (e === eb ? -left : left);
					return [
						Math.abs(toGrid(to)) < EPS ? 0 : 1,
						wire_count.get(e) || 0, e !== eb ? 1 : 0
					];
				}).some(function(e) {
					var total = moved(e).slice();
					total[i] += e === eb ? -left : left;
					if (blocked(e, total)) return false;
					mover = e;
					move.set(e, total);
					return true;
				});
			}
			[ea, eb].forEach(function(e) {
				if (symbols.has(e)) held.add(e + AXIS[i]);
			});
			if ((Math.abs(left) < EPS || mover !== null) && symbols.has(ea) &&
					symbols.has(eb))
				rows.join(ea + AXIS[i], eb + AXIS[i]);
			if (!l.jog) return;
			var f = add('avoidable_bend', {
				conductor : w.uuid,
				offset : round(l.off, 3),
				bends : w.bends
			});
			f.mover = mover;
			if (Math.abs(left) > EPS && mover === null) f.conflict = true;
			dirty.wires.add(w.uuid);
		});

		// Off the grid: the symbol's origin, which is what QElectroTech snaps.
		// One lined up with others moves only with all of them, and only when
		// they are off by the same: snapped alone it would bend the wires.
		var groups = new Map();
		held.forEach(function(k) {
			at(groups, rows.root(k), new Set()).add(k.slice(0, -1));
		});
		function offGrid(u, i)
		{
			return toGrid(symbols.get(u).xy[i] + moved(u)[i]);
		}
		var step = new Map();
		all.forEach(function(s) {
			step.set(s.uuid, [ 0, 1 ].map(function(i) {
				return held.has(s.uuid + AXIS[i]) ? 0 : offGrid(s.uuid, i);
			}));
		});
		groups.forEach(function(members, root) {
			var i = AXIS.indexOf(root.slice(-1)), offs = new Set();
			members.forEach(function(u) {
				offs.add(round(offGrid(u, i), 6));
			});
			if (offs.size === 1)
				members.forEach(function(u) {
					step.get(u)[i] = Array.from(offs)[0];
				});
		});
		function total(u)
		{
			return [
				moved(u)[0] + step.get(u)[0], moved(u)[1] + step.get(u)[1]
			];
		}
		function steps(u)
		{
			return Math.abs(step.get(u)[0]) > EPS ||
				   Math.abs(step.get(u)[1]) > EPS;
		}
		// One that cannot move holds its whole group back
		all.filter(function(s) {
			   return steps(s.uuid);
		   }).forEach(function(s) {
			if (!blocked(s.uuid, total(s.uuid))) return;
			s.blocked = true;
			for (var i = 0; i < 2; i++)
				if (held.has(s.uuid + AXIS[i]) &&
						Math.abs(step.get(s.uuid)[i]) > EPS)
					groups.get(rows.root(s.uuid + AXIS[i]))
							.forEach(function(v) {
								step.get(v)[i] = 0;
							});
		});
		var snapped = all.filter(function(s) {
			if (!steps(s.uuid)) return s.blocked;
			s.blocked = blocked(s.uuid, total(s.uuid));
			if (!s.blocked) move.set(s.uuid, total(s.uuid));
			return true;
		});
		findings.forEach(function(f) {
			if (f.rule !== 'avoidable_bend') return;
			f.fix = moveOp(f.mover);
			delete f.mover;
		});
		snapped.forEach(function(s) {
			var f = add('off_grid', {
				element : s.uuid,
				label : s.label,
				name : s.name,
				x : s.x,
				y : s.y,
				fix : s.blocked ? null : moveOp(s.uuid)
			});
			if (s.blocked) f.conflict = true;
			dirty.symbols.add(s.uuid);
		});

		// A symbol drawn around either end's own is a frame, not in the way
		// (ConductorRouter does the same)
		wires.forEach(function(w) {
			var own = w.ends.filter(function(e) {
								return symbols.has(e);
							}).map(function(e) {
				return symbols.get(e).box;
			});
			solid.forEach(function(s) {
				if (w.ends.indexOf(s.uuid) >= 0 || own.some(function(o) {
						return contains(s.box, o);
					}) ||
						!w.lines.some(function(l) {
							return runsThrough(l[0], l[1], s.box);
						}))
					return;
				add('wire_through_symbol', {
					conductor : w.uuid,
					element : s.uuid,
					label : s.label,
					name : s.name,
					fix : reroute(w)
				});
				dirty.wires.add(w.uuid);
			});
		});

		// A symbol's box is rounded up to the grid, so two drawn side by side
		// can share up to one step of it
		solid.forEach(function(s, n) {
			solid.slice(n + 1).forEach(function(t) {
				if (contains(s.box, t.box) || contains(t.box, s.box) ||
						!overlaps(s.box, t.box, GRID))
					return;
				add('overlapping_symbols', pair(s, t));
				dirty.symbols.add(s.uuid).add(t.uuid);
			});
		});

		var crossings = crossingRules(sheet);
		branchRules(sheet);
		// Pairs another rule speaks for already
		findings.forEach(function(f) {
			if (f.rule === 'misaligned_branch')
				joined.add(pairOf(f.elements[0], f.elements[1]));
		});
		neighbourRules(sheet, joined);
		textPlaceRules(sheet);
		var items = sheetRules(sheet);

		// The neighbours can have changed a planned move: a finding's fix is
		// always its symbol's move from "fixes"
		findings.forEach(function(f) {
			if (!f.fix || f.fix.op !== 'move_element') return;
			f.fix = moveOp(f.fix.element);
			if (!f.fix) f.conflict = true;
		});
		return {
			folio : index,
			symbols : symbols.size,
			wires : wires.length,
			unread : unread,
			findings : findings,
			length : length,
			crossings : crossings,
			items : items,
			dirty_wires : dirty.wires.size,
			dirty_symbols : dirty.symbols.size,
			dirty_items : dirty.items.size,
			straight :
					wires.filter(function(w) {
							 return w.bends === 0;
						 }).length,
			fixes : Array.from(move.keys()).map(moveOp).filter(Boolean)
		};
	}

	function pair(s, t)
	{
		return {
			elements : [ s.uuid, t.uuid ],
			labels : [ s.label, t.label ],
			names : [ s.name, t.name ]
		};
	}

	// Wires that cross, and those of them that leave one symbol
	function crossingRules(sheet)
	{
		var wires = sheet.wires, count = 0, tangles = new Groups(),
			ends = new Map();
		wires.forEach(function(w, i) {
			wires.slice(i + 1).forEach(function(v) {
				var n = 0;
				w.lines.forEach(function(a) {
					v.lines.forEach(function(b) {
						if (crosses(a[0], a[1], b[0], b[1])) n++;
					});
				});
				if (!n) return;
				count += n;
				sheet.add('crossing',
						{conductors : [ w.uuid, v.uuid ], count : n});
				var shared = w.ends.filter(function(e) {
					return e && v.ends.indexOf(e) >= 0;
				});
				if (!shared.length || !w.uuid || !v.uuid) return;
				tangles.join(w.uuid, v.uuid);
				shared.forEach(function(e) {
					at(ends, w.uuid, new Set()).add(e);
					at(ends, v.uuid, new Set()).add(e);
				});
			});
		});
		var groups = new Map();
		ends.forEach(function(_, u) {
			at(groups, tangles.root(u), []).push(u);
		});
		groups.forEach(function(members) {
			members.sort();
			var at_symbols = new Set();
			members.forEach(function(u) {
				ends.get(u).forEach(function(e) {
					at_symbols.add(e);
				});
			});
			var f = sheet.add('crossing_at_symbol', {
				conductors : members,
				elements : Array.from(at_symbols).sort()
			});
			// More than one operation takes: no fix, rather than part of one
			if (members.length <= N.route_group)
				f.fix = {
					op : 'route_conductors',
					folio : sheet.index,
					conductors : members
				};
		});
		return count;
	}

	// Labels over wires, junctions with four ways, side branches out of line
	function branchRules(sheet)
	{
		function hits(l, box)
		{
			var a = l[0], b = l[1];
			var x1 = box[0] + 1, y1 = box[1] + 1, x2 = box[2] - 1,
				y2 = box[3] - 1;
			if (x1 >= x2 || y1 >= y2) return false;
			if (Math.abs(a[1] - b[1]) < EPS)
				return y1 <= a[1] && a[1] <= y2 && Math.min(a[0], b[0]) <= x2 &&
					   Math.max(a[0], b[0]) >= x1;
			if (Math.abs(a[0] - b[0]) < EPS)
				return x1 <= a[0] && a[0] <= x2 && Math.min(a[1], b[1]) <= y2 &&
					   Math.max(a[1], b[1]) >= y1;
			return false;
		}
		sheet.all.forEach(function(s) {
			if (!s.labelbox) return;
			var hit = sheet.wires.filter(function(w) {
				return w.lines.some(function(l) {
					return hits(l, s.labelbox);
				});
			});
			if (!hit.length) return;
			sheet.add('label_on_wire', {
				element : s.uuid,
				label : s.label,
				name : s.name,
				conductors : hit.map(function(w) {
					return w.uuid;
				})
			});
			sheet.dirty.symbols.add(s.uuid);
		});

		var ways = new Map();
		function leaves(w, p, q)
		{
			var dx = q[0] - p[0], dy = q[1] - p[1];
			if (Math.abs(dx) < EPS && Math.abs(dy) < EPS) return;
			var x = round(p[0]), y = round(p[1]);
			var point = at(ways, x + ',' + y,
					{at : [ x, y ], ways : new Set(), wires : new Set()});
			point.ways.add(Math.abs(dx) >= Math.abs(dy) ? (dx > 0 ? 'e' : 'w')
														: (dy > 0 ? 's' : 'n'));
			point.wires.add(w.uuid);
		}
		sheet.wires.forEach(function(w) {
			w.lines.forEach(function(l) {
				leaves(w, l[0], l[1]);
				leaves(w, l[1], l[0]);
			});
		});
		sortBy(Array.from(ways.values()), function(p) {
			return p.at;
		}).forEach(function(p) {
			if (p.ways.size === 4 && p.wires.size >= 2)
				sheet.add('four_way_junction',
						{at : p.at, conductors : Array.from(p.wires).sort()});
		});

		var wired = new Set();
		sheet.wires.forEach(function(w) {
			if (w.ends[0] && w.ends[1]) wired.add(pairOf(w.ends[0], w.ends[1]));
		});
		// Fed only by wires that jog sideways; one joined to a neighbour by a
		// straight vertical wire is in a column
		var side = new Set(), column = new Set();
		sheet.wires.forEach(function(w) {
			var xs = new Set(w.points.map(function(p) {
				return round(p[0], 3);
			})),
				to = null;
			if (xs.size === 1) to = column;
			else if (w.lines.some(function(l) {
						 return Math.abs(l[0][1] - l[1][1]) < EPS &&
								Math.abs(l[0][0] - l[1][0]) > EPS;
					 }))
				to = side;
			if (to)
				w.ends.forEach(function(e) {
					if (e) to.add(e);
				});
		});
		var branch = sheet.solid.filter(function(s) {
			return side.has(s.uuid) && !column.has(s.uuid) && s.docks.length;
		});
		branch.forEach(function(s, n) {
			branch.slice(n + 1).forEach(function(t) {
				if ((s.box[1] < t.box[3] && t.box[1] < s.box[3]) // side by side
						||
						wired.has(pairOf(s.uuid, t.uuid))) // avoidable_bend's
					return;
				var dx = Infinity;
				s.docks.forEach(function(p) {
					t.docks.forEach(function(q) {
						dx = Math.min(dx, Math.abs(p[0] - q[0]));
					});
				});
				if (dx > 0.5 && dx <= 80)
					sheet.add('misaligned_branch',
							Object.assign(pair(s, t), {dx : round(dx, 1)}));
			});
		});
	}

	// Two of the same symbol next door to each other and out of line by less
	// than a grid step; a step or more is a choice. In line already by the
	// planned moves: the finding points at that one. Otherwise the move that
	// does it joins the plan, unless it takes a symbol off the grid, onto
	// another or across a wire. A pair in line as drawn that the plan would
	// split is mended without a word, or reported as "after_fixes".
	function neighbourRules(sheet, reported)
	{
		var solid = sheet.solid, move = sheet.move, moved = sheet.moved,
			held = sheet.held;
		function mid(s, planned)
		{
			return centre(planned ? shifted(s.box, moved(s.uuid)) : s.box);
		}
		solid.forEach(function(s, n) {
			solid.slice(n + 1).forEach(function(t) {
				if (s.name !== t.name) return;
				var turn = (((s.rotation - t.rotation) % 360) + 360) % 360;
				var sb = s.box, tb = t.box, w = sb[2] - sb[0],
					h = sb[3] - sb[1];
				if (Math.min(turn, 360 - turn) > EPS ||
						reported.has(pairOf(s.uuid, t.uuid)) ||
						Math.abs(w - (tb[2] - tb[0])) > 0.5 ||
						Math.abs(h - (tb[3] - tb[1])) > 0.5)
					return;
				var reach = Math.max(w, h), a = mid(s), b = mid(t), i, half;
				var gap_x = Math.max(sb[0], tb[0]) - Math.min(sb[2], tb[2]);
				var gap_y = Math.max(sb[1], tb[1]) - Math.min(sb[3], tb[3]);
				if (gap_x >= -GRID && gap_x <= reach &&
						Math.abs(b[1] - a[1]) < GRID) {
					i = 1;
					half = h / 2;
				} else if (gap_y >= -GRID && gap_y <= reach &&
						   Math.abs(b[0] - a[0]) < GRID) {
					i = 0;
					half = w / 2;
				} else {
					return;
				}
				var axis = i ? 'y' : 'x', o = 1 - i,
					offset = Math.abs(b[i] - a[i]);
				function planned()
				{
					return Math.abs(mid(t, true)[i] - mid(s, true)[i]);
				}
				var split = planned() >= 0.5;
				if (offset <= 0.5 && !split) return;
				// A third one between them is the one to compare with
				var lo = Math.min(a[o], b[o]), hi = Math.max(a[o], b[o]);
				if (solid.some(function(u) {
						if (u === s || u === t || u.name !== s.name)
							return false;
						var m = mid(u);
						return lo < m[o] && m[o] < hi &&
							   Math.abs(m[i] - a[i]) <= half;
					}))
					return;

				var fields = {axis : axis, offset : round(offset, 1)},
					mover = null;
				if (!split) {
					mover = [ t, s ].filter(function(u) {
						return Math.abs(moved(u.uuid)[i]) > EPS;
					})[0] || null;
				} else {
					sortBy([ [ s, t ], [ t, s ] ], function(p) {
						return [
							Math.abs(toGrid(p[0].xy[i] + moved(p[0].uuid)[i])) <
											EPS
									? 1
									: 0,
							sheet.wire_count.get(p[0].uuid) || 0,
							p[0] === s ? 1 : 0
						];
					}).some(function(p) {
						var u = p[0], anchor = p[1];
						if (held.has(u.uuid + axis)) return false;
						var before = moved(u.uuid), total = before.slice();
						total[i] += mid(anchor, true)[i] - mid(u, true)[i];
						// Not off the grid, except back to where it is drawn
						if (Math.abs(toGrid(u.xy[i] + before[i])) < EPS &&
								Math.abs(toGrid(u.xy[i] + total[i])) >= EPS &&
								Math.abs(total[i]) > EPS)
							return false;
						if (sheet.blocked(u.uuid, total)) return false;
						mover = u;
						move.set(u.uuid, total);
						held.add(u.uuid + axis).add(anchor.uuid + axis);
						return true;
					});
				}
				if (offset <= 0.5) {
					if (mover) return;
					fields.offset = round(planned(), 1);
					fields.after_fixes = true;
				}
				if (!mover) fields.conflict = true;
				// Its move is read again at the end: here, which symbol's it is
				sheet.add('neighbours_out_of_line', Object.assign({
					elements : [ s.uuid, t.uuid ],
					labels : [ s.label, t.label ],
					name : s.name,
					fix : mover ? {op : 'move_element', element : mover.uuid}
								: null
				},
															fields));
				if (!fields.after_fixes)
					sheet.dirty.symbols.add((mover || t).uuid);
			});
		});
	}

	// Texts far from their symbol, or on another side of it than its label.
	// Neither lowers the score: some drawings do it on purpose.
	function textPlaceRules(sheet)
	{
		sheet.solid.forEach(function(s) {
			// A label far off says nothing about where the others belong
			var label = s.texts.filter(function(t) {
				return isLabel(t) && gapBetween(t.box, s.box) <= N.text_gap;
			})[0];
			var label_sides = label ? sidesOf(label.box, s.box) : '';
			s.texts.forEach(function(t) {
				var what = {
					element : s.uuid,
					label : s.label,
					name : s.name,
					text : t.index,
					source : t.source
				};
				if (t.info) what.info = t.info;
				var gap = gapBetween(t.box, s.box);
				if (gap > N.text_gap) {
					sheet.add('text_far_from_symbol',
							Object.assign({gap : round(gap, 1)}, what));
					return;
				}
				// Near a corner it is past two sides: one of them is enough
				var sides = sidesOf(t.box, s.box);
				if (label_sides && sides &&
						!sides.split('').some(function(side) {
							return label_sides.indexOf(side) >= 0;
						}))
					sheet.add('text_apart_from_label',
							Object.assign(
									{side : sides, label_side : label_sides},
									what));
			});
		});
	}

	// What a drawing office would send back that the rules for wires and
	// symbols do not see. Returns how many free texts and shapes there are:
	// they count in the score once a folio has any.
	function sheetRules(sheet)
	{
		var data = sheet.data, file = data.file || {}, symbols = sheet.symbols;
		var wires = sheet.wires, add = sheet.add, dirty = sheet.dirty;
		// A free text turned, or wrapped to a width, is left out: how it is
		// drawn cannot be told. The file says which, by their places.
		var sizes = new Map((file.texts || []).map(function(t) {
			return [ round(t[0], 1) + ',' + round(t[1], 1), t[2] ];
		}));
		var free = new Map(), shapes = new Map();
		(data.texts || []).forEach(function(t) {
			var size = sizes.get(round(t.x, 1) + ',' + round(t.y, 1));
			if (size !== undefined)
				free.set(t.uuid || 'text' + t.index,
						{text : t, lines : textLines(t, size)});
		});
		(data.shapes || []).forEach(function(s) {
			shapes.set(s.uuid || 'shape' + s.index,
					shapeParts(s, (file.turned || []).indexOf(s.uuid) >= 0,
							(file.types || {})[s.uuid]));
		});
		var cables = (data.cable_texts || []).map(function(t) {
			return {
				cable : String(t.cable || ''),
				what : String(t.what || ''),
				box : boxOf(t)
			};
		});

		var area = drawingArea(data.border);
		if (area) marginRule(area);
		function marginRule(area)
		{
			function check(box, what, ids)
			{
				var edge = pastMargin(box, area, N.margin);
				if (edge)
					add('margin',
							Object.assign({what : what, edge : edge}, ids));
				return !!edge;
			}
			sheet.all.forEach(function(s) {
				// One finding a symbol is enough
				var body = bodyOf(s), ids = {element : s.uuid, label : s.label};
				if (!body && !s.texts.length) {
					// A pictogram: only the box it declares can tell, and
					// only when it is past the edge
					if (!pastMargin(s.box, area, 0)) return;
					add('margin',
							Object.assign(
									{what : 'symbol', edge : 'outside'}, ids));
					dirty.symbols.add(s.uuid);
				} else if ((body && check(body, 'symbol', ids)) ||
						   s.texts.some(function(t) {
							   return t.ink &&
									  check(t.ink, 'symbol text',
											  Object.assign(
													  {text : t.index}, ids));
						   })) {
					dirty.symbols.add(s.uuid);
				}
			});
			wires.forEach(function(w) {
				var xs = w.points.map(function(p) {
					return p[0];
				});
				var ys = w.points.map(function(p) {
					return p[1];
				});
				if (check(
							[
								Math.min.apply(null, xs),
								Math.min.apply(null, ys),
								Math.max.apply(null, xs),
								Math.max.apply(null, ys)
							],
							'wire', {conductor : w.uuid}) ||
						(w.box && check(w.box, 'wire text',
										  {conductor : w.uuid})))
					dirty.wires.add(w.uuid);
			});
			cables.forEach(function(c) {
				if (c.box)
					check(c.box, 'cable text',
							{cable : c.cable, text_what : c.what});
			});
			free.forEach(function(f, key) {
				if (f.lines.length && check(around(f.lines), 'free text', {
						text : f.text.index,
						content : Array.from(String(f.text.text || ''))
								.slice(0, 60)
								.join('')
					}))
					dirty.items.add(key);
			});
			shapes.forEach(function(s, key) {
				if (s.box && check(s.box, 'shape', {shape : key}))
					dirty.items.add(key);
			});
		}

		overlapRule(sheet, free, shapes, cables);
		var potential = potentials(wires);

		// Two wires of one potential a few pixels apart are a rail drawn
		// twice. Different ones are often packed close on purpose, so there
		// only a gap that prints as one line counts.
		wires.forEach(function(w, i) {
			wires.slice(i + 1).forEach(function(v) {
				var same = potential.get(w.uuid) === potential.get(v.uuid),
					least = Infinity;
				var lo = same ? N.parallel[0] : 0,
					hi = same ? N.parallel[1] : N.parallel_other;
				w.lines.forEach(function(a) {
					v.lines.forEach(function(b) {
						var gap = parallelGap(a, b);
						if (gap !== null && gap >= lo && gap <= hi)
							least = Math.min(least, gap);
					});
				});
				if (least === Infinity) return;
				add('parallel_wires', {
					conductors : [ w.uuid, v.uuid ],
					distance : round(least, 1),
					same_potential : same
				});
				dirty.wires.add(w.uuid).add(v.uuid);
			});
		});

		// Two terminals that face away from each other: how far apart?
		var spans = [];
		sheet.all.forEach(function(s) {
			var t = s.terminals;
			if (t.length !== 2 || !String(s.label).trim() ||
					[ 'terminal', 'next_report', 'previous_report' ].indexOf(
							s.linktype) >= 0 ||
					[ 'ns', 'sn', 'ew', 'we' ].indexOf(
							t[0].facing + t[1].facing) < 0)
				return;
			spans.push({
				s : s,
				span : Math.hypot(t[0].x - t[1].x, t[0].y - t[1].y)
			});
		});
		if (spans.length >= 3) {
			var sorted = spans.map(function(v) {
								  return v.span;
							  }).sort(function(a, b) {
				return a - b;
			}),
				m = sorted.length >> 1;
			var usual = sorted.length % 2 ? sorted[m]
										  : (sorted[m - 1] + sorted[m]) / 2;
			spans.forEach(function(v) {
				if (usual > 0 && v.span > 0 &&
						Math.max(v.span / usual, usual / v.span) >=
								N.scale_ratio - 1e-9)
					add('symbol_scale', {
						element : v.s.uuid,
						label : v.s.label,
						name : v.s.name,
						span : round(v.span, 1),
						usual : round(usual, 1)
					});
			});
		}

		// What does the device do? Texts typed into a symbol are its terminal
		// markings; those in a text group cannot be seen, so it is not judged.
		sheet.solid.forEach(function(s) {
			if (!String(s.label).trim() ||
					(file.grouped || []).indexOf(s.uuid) >= 0 ||
					[
						'slave', 'terminal', 'next_report', 'previous_report'
					].indexOf(s.linktype) >= 0 ||
					s.texts.some(function(t) {
						return t.ink &&
							   ((t.source === 'info' && t.info !== 'label') ||
									   t.source.indexOf('composite') === 0);
					}))
				return;
			add('missing_function',
					{element : s.uuid, label : s.label, name : s.name});
			dirty.symbols.add(s.uuid);
		});

		wires.forEach(function(w) {
			if (w.num === '_' && w.shown === 'true')
				add('wire_number_placeholder', {conductor : w.uuid});
		});
		return free.size + shapes.size;
	}

	function around(boxes)
	{
		return boxes.reduce(function(a, b) {
			return [
				Math.min(a[0], b[0]), Math.min(a[1], b[1]),
				Math.max(a[2], b[2]), Math.max(a[3], b[3])
			];
		});
	}

	// Wires that share a terminal. Through a terminal block there are two, as
	// it is drawn.
	function potentials(wires)
	{
		var groups = new Groups(), out = new Map();
		wires.forEach(function(w) {
			w.terminals.forEach(function(t) {
				groups.join('w' + w.uuid, 't' + t);
			});
		});
		wires.forEach(function(w) {
			out.set(w.uuid, groups.root('w' + w.uuid));
		});
		return out;
	}

	// A text over another, over a symbol, a wire, or a line of a shape
	function overlapRule(sheet, free, shapes, cables)
	{
		var wires = sheet.wires, dirty = sheet.dirty, reported = new Set();
		var texts = [], SLACK = N.slack;
		// "measured": QElectroTech said where the writing is; else a guess
		sheet.all.forEach(function(s) {
			s.texts.forEach(function(t) {
				if (t.ink && !t.slanted)
					texts.push({
						kind : 'symbol',
						owner : s.uuid,
						n : t.index,
						box : t.ink,
						label : isLabel(t),
						measured : t.measured,
						who : {element : s.uuid, text : t.index}
					});
			});
		});
		free.forEach(function(f, key) {
			f.lines.forEach(function(box) {
				texts.push({
					kind : 'text',
					owner : key,
					n : f.text.index,
					box : box,
					who : {free_text : f.text.index}
				});
			});
		});
		wires.forEach(function(w) {
			if (w.box && !w.slanted)
				texts.push({
					kind : 'wire',
					owner : w.uuid,
					n : 0,
					box : w.box,
					measured : true,
					wire : w,
					who : {conductor : w.uuid}
				});
		});
		cables.forEach(function(c, n) {
			if (c.box)
				texts.push({
					kind : 'cable',
					owner : c.cable,
					n : n,
					box : c.box,
					measured : true,
					who : {cable : c.cable, what : c.what}
				});
		});

		// a over b, another text, or over "other"
		function report(a, b, other, fields)
		{
			var key = pairOf(
					a.owner + '#' + a.n, b ? b.owner + '#' + b.n : other);
			if (reported.has(key)) return;
			reported.add(key);
			sheet.add('text_overlap',
					Object.assign(b ? {text_a : a.who, text_b : b.who}
									: {text_a : a.who},
							fields));
			[a, b].forEach(function(x) {
				if (!x) return;
				if (x.kind === 'symbol') dirty.symbols.add(x.owner);
				if (x.kind === 'wire') dirty.wires.add(x.owner);
				if (x.kind === 'text') dirty.items.add(x.owner);
			});
			// A cable's text is nothing the score counts: what it lies on is
			if (a.kind === 'cable' && !b) {
				if (fields.element) dirty.symbols.add(fields.element);
				else if (fields.shape)
					dirty.items.add(fields.shape);
			}
		}

		// A symbol drawn around others is a frame: texts inside it are not on it
		var bodies = new Map(), frames = new Set();
		sheet.solid.forEach(function(s) {
			bodies.set(s.uuid, bodyOf(s));
		});
		bodies.forEach(function(b, u) {
			bodies.forEach(function(o, v) {
				if (b && o && u !== v && contains(b, o)) frames.add(u);
			});
		});
		var targets = sheet.solid.filter(function(s) {
			return !frames.has(s.uuid);
		});
		targets.forEach(function(s) {
			s.reach = s.outline.length ? around(s.outline.map(function(l) {
				return [
					Math.min(l[0][0], l[1][0]), Math.min(l[0][1], l[1][1]),
					Math.max(l[0][0], l[1][0]), Math.max(l[0][1], l[1][1])
				];
			}))
									   : null;
		});
		var potential = potentials(wires);

		texts.forEach(function(a, i) {
			var thin = Math.min(1, 0.49 * thinnest(a.box));
			// A measured one may not even touch a line; a guess must be
			// crossed by more than its error
			var reach = a.measured ? N.line_reach : crossReach(a.box, SLACK);
			texts.slice(i + 1).forEach(function(b) {
				if ((a.owner === b.owner && a.n === b.n) ||
						!overlaps(a.box, b.box,
								Math.min(SLACK,
										0.49 * Math.min(thinnest(a.box),
													   thinnest(b.box)))))
					return;
				// Two wires of one potential on a shared stretch write one
				// number in one place
				if (a.kind === 'wire' && b.kind === 'wire' &&
						potential.get(a.owner) === potential.get(b.owner) &&
						String(a.wire.num || '') === String(b.wire.num || '') &&
						a.box.every(function(v, k) {
							return Math.abs(v - b.box[k]) <= SLACK;
						}))
					return;
				report(a, b, '', {over : 'text'});
			});
			targets.forEach(function(s) {
				var own = a.kind === 'symbol' && a.owner === s.uuid,
					body = bodies.get(s.uuid);
				var what = {element : s.uuid, label : s.label};
				function near(r)
				{
					return s.outline.some(function(l) {
						return touches(l[0], l[1], a.box, r);
					});
				}
				// A wire's or a cable's text stands next to the terminal,
				// inside the body: there only the drawn lines can tell
				var beside =
						(a.kind === 'wire' || a.kind === 'cable') && s.reach;
				if (!own && !beside && body && overlaps(a.box, body, thin))
					report(a, null, s.uuid,
							Object.assign({over : 'symbol'}, what));
				// Written inside its own drawing (a number in its box) it may
				// touch the lines round it, and not be run through
				else if (s.reach &&
						 overlaps(grown(a.box, N.line_reach), s.reach, -1e-9) &&
						 (near(own ? crossReach(a.box, N.line_cross) : reach) ||
								 (own && !enclosed(centre(a.box), s.outline) &&
										 near(reach))))
					report(a, null, s.uuid,
							Object.assign({over : 'symbol line'}, what));
			});
			// Labels are label_on_wire's, and a cable's texts lie across its
			// wires. A wire's own text, and the wires at the same terminal, may
			// graze each other; through the middle strikes it out.
			if (!a.label && a.kind !== 'cable')
				wires.some(function(w) {
					var near = a.wire &&
							   (w === a.wire || w.terminals.some(function(t) {
								   return a.wire.terminals.indexOf(t) >= 0;
							   }));
					var margin = near ? 0.25 * thinnest(a.box) : thin;
					if (!w.lines.some(function(l) {
							return runsThrough(l[0], l[1], a.box, margin);
						}))
						return false;
					report(a, null, w.uuid,
							{over : 'wire', conductor : w.uuid});
					return true;
				});
			// QElectroTech put a wire's text there; a free text in a table
			// cell is that close to its rule on purpose
			shapes.forEach(function(shape, key) {
				if (shape.lines.some(function(l) {
						return a.kind === 'wire' || a.kind === 'cable'
									   ? touches(l[0], l[1], a.box,
												 N.line_reach)
									   : runsThrough(l[0], l[1], a.box, thin);
					}))
					report(a, null, key, {over : 'shape line', shape : key});
			});
		});
	}

	// ----------------------------------------------------------- the answer

	function answer(folios, style, limit)
	{
		function sum(f)
		{
			return folios.reduce(function(n, x) {
				return n + f(x);
			}, 0);
		}
		function joinedLists(key)
		{
			return folios.reduce(function(all, f) {
				return all.concat(f[key]);
			}, []);
		}
		var symbols = sum(function(f) {
			return f.symbols;
		});
		var wires = sum(function(f) {
			return f.wires;
		});
		var items = sum(function(f) {
			return f.items;
		});
		var vertical = sum(function(f) {
			return f.length.vertical;
		});
		var horizontal = sum(function(f) {
			return f.length.horizontal;
		});
		var total = vertical + horizontal,
			order = {error : 0, warning : 1, info : 2};
		var findings = sortBy(joinedLists('findings'), function(x) {
			return [ order[x.severity], x.folio, x.rule ];
		});
		function count(rule)
		{
			return findings
					.filter(function(x) {
						return x.rule === rule;
					})
					.length;
		}
		function clean(all, key)
		{
			return all - sum(function(f) {
				return f[key];
			});
		}
		var wire_part = wires ? clean(wires, 'dirty_wires') / wires : 1;
		var symbol_part =
				symbols ? clean(symbols, 'dirty_symbols') / symbols : 1;
		// Notes, frames and tables count once there are any
		var score =
				items ? 100 * (0.5 * wire_part + 0.3 * symbol_part +
									  0.2 * clean(items, 'dirty_items') / items)
					  : 100 * (0.6 * wire_part + 0.4 * symbol_part);
		var split = findings.filter(function(x) {
			return x.after_fixes;
		});
		var unread = joinedLists('unread');
		var out = {
			ok : true,
			style : style !== 'auto'        ? style
					: horizontal > vertical ? 'nfpa'
											: 'iec',
			score : round(score),
			summary : {
				score_exact : round(score, 3),
				warnings :
						findings.filter(function(x) {
									return x.severity === 'warning';
								})
								.length,
				rows_split_by_fixes : split.length,
				folios : folios.length,
				symbols : symbols,
				wires : wires,
				unread_wires : unread.length,
				straight_wires : sum(function(f) {
					return f.straight;
				}),
				avoidable_bends : count('avoidable_bend'),
				extra_bends : count('extra_bends'),
				wires_through_symbols : count('wire_through_symbol'),
				overlaps : count('overlapping_symbols'),
				off_grid : count('off_grid'),
				crossings : sum(function(f) {
					return f.crossings;
				}),
				crossings_at_symbols : count('crossing_at_symbol'),
				labels_on_wires : count('label_on_wire'),
				four_way_junctions : count('four_way_junction'),
				misaligned_branches : count('misaligned_branch'),
				neighbours_out_of_line : count('neighbours_out_of_line'),
				texts_far_from_symbols : count('text_far_from_symbol'),
				texts_apart_from_labels : count('text_apart_from_label'),
				free_items : items,
				margin : count('margin'),
				text_overlaps : count('text_overlap'),
				parallel_wires : count('parallel_wires'),
				symbol_scale : count('symbol_scale'),
				missing_functions : count('missing_function'),
				wire_number_placeholders : count('wire_number_placeholder'),
				flow : {
					vertical : total ? round(vertical / total, 3) : 0,
					horizontal : total ? round(horizontal / total, 3) : 0
				}
			},
			findings : findings.slice(0, limit),
			fixes : joinedLists('fixes'),
			// For the server, which takes it out: every such row, shown or not
			split_rows : split.map(function(x) {
				return [ x.folio, x.elements ];
			})
		};
		if (findings.length > limit) out.truncated = findings.length - limit;
		if (unread.length) {
			out.unread_wires = unread.slice(0, limit);
			out.note =
					unread.length +
					' wire(s) could not be read. They are left out of the ' +
							'score.';
		}
		return out;
	}

	return {folio : folio, answer : answer};
}
