"""Unpack and decode an EPLAN project archive (.zw1).

The archive is a 7-Zip archive. QElectroTech's import dialog unpacks it itself and passes the folder
(--unpacked); run on its own, the program unpacks it with sieben_z (Python standard library only) into a new
folder arbeit/x, and only when the archive uses a method the standard library cannot read, with an installed
7-Zip (with the same checks). The decoding steps run in this process and hand their results over in memory
(eod_zwischen), not through files.
"""
import contextlib
import io
import os
import runpy
import shutil
import sys

HIER = os.path.dirname(os.path.abspath(__file__))
SCHRITTE = ["parseall.py", "ins130.py", "export.py", "export2.py", "export3.py"]
PROTOKOLL = []            # (step, output) of the last run
ENTPACKT_MIT = ""         # how the archive was unpacked, for the import report
_QUELLE = {}              # working folder -> folder of the unpacked archive


def archivordner(arbeit):
    """The folder the archive of the working folder @p arbeit was unpacked into."""
    return _QUELLE.get(os.path.abspath(arbeit)) or os.path.join(os.path.abspath(arbeit), "x")


def _entpacken(archiv, x, siebenzip=None):
    global ENTPACKT_MIT
    import sieben_z
    try:
        sieben_z.entpacken(archiv, x)
        ENTPACKT_MIT = "7z reader of the import (Python standard library)"
    except sieben_z.SiebenZipNichtUnterstuetzt as grund:
        programm = siebenzip or sieben_z.siebenzip_programm()
        if not programm:
            raise RuntimeError(f"The archive uses a packing method that cannot be read without 7-Zip ({grund}). "
                               "Install 7-Zip (or set SEVENZIP) and import again.") from grund
        shutil.rmtree(x)                       # drop what the first attempt left
        sieben_z.entpacken_mit_7zip(programm, archiv, x)
        ENTPACKT_MIT = f"7-Zip ({programm}), because: {grund}"


def importieren(archiv, arbeit, entpackt=None, siebenzip=None):
    """Decode the archive @p archiv: unpack it to arbeit/x (or use the folder @p entpackt it was unpacked into
    already) and write the evaluations to arbeit/out. -> arbeit/out."""
    global ENTPACKT_MIT
    arbeit = os.path.abspath(arbeit)
    out = os.path.join(arbeit, "out")
    if entpackt:
        x = os.path.abspath(entpackt)
        ENTPACKT_MIT = "QElectroTech, before the import program started"
    else:
        x = os.path.join(arbeit, "x")
        if os.path.exists(x) and os.listdir(x):
            raise RuntimeError("the working folder is not empty")
        _entpacken(archiv, x, siebenzip)
    _QUELLE[arbeit] = x
    if not os.path.isfile(os.path.join(x, "Function.eod")):
        raise RuntimeError("The archive holds no EPLAN project data (Function.eod is missing).")
    os.makedirs(out, exist_ok=True)
    os.environ.update(EOD_BASE=x, EOD_AUTO="1", EOD_EXPORT=out)
    if HIER not in sys.path:
        sys.path.insert(0, HIER)
    # eodlib remembers the archive folder (BASE) when it is first imported; one process reads one archive
    import eodlib
    if eodlib.BASE not in (".", x):
        raise RuntimeError("the decoder is loaded for another archive already")
    eodlib.BASE = x
    PROTOKOLL.clear()
    alt = os.getcwd()
    try:
        os.chdir(arbeit)
        for s in SCHRITTE:
            puffer = io.StringIO()
            with contextlib.redirect_stdout(puffer):
                runpy.run_path(os.path.join(HIER, s), run_name="__eod_schritt__")
            PROTOKOLL.append((s, puffer.getvalue()))
    finally:
        os.chdir(alt)
    return out
