#!/usr/bin/env python3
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
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with QElectroTech. If not, see <http://www.gnu.org/licenses/>.

"""Serves the WebAssembly build of QElectroTech on http://localhost:8000.

A multithread WebAssembly program needs SharedArrayBuffer, which browsers
give only to pages sent with the Cross-Origin-Opener-Policy and
Cross-Origin-Embedder-Policy headers below. Serves the folder this script
is in; give another folder as the first argument.
"""

import functools
import http.server
import sys
from pathlib import Path


class Handler(http.server.SimpleHTTPRequestHandler):
	extensions_map = {
		**http.server.SimpleHTTPRequestHandler.extensions_map,
		".wasm": "application/wasm",
		".js": "text/javascript",
	}

	def end_headers(self):
		self.send_header("Cross-Origin-Opener-Policy", "same-origin")
		self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
		self.send_header("Cache-Control", "no-store")
		super().end_headers()


def main():
	folder = Path(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).parent)
	handler = functools.partial(Handler, directory=str(folder.resolve()))
	server = http.server.ThreadingHTTPServer(("localhost", 8000), handler)
	print(f"Serving {folder.resolve()} on http://localhost:8000/qelectrotech.html")
	try:
		server.serve_forever()
	except KeyboardInterrupt:
		pass


if __name__ == "__main__":
	main()
