"""Elements of the collections: collection path -> file, terminals with
position, name and uuid.

A sheet places a symbol by one of its terminals ("terminal 3 of this symbol
lies at x/y"), so that wires run without a bend. Conductors are attached to
the terminal's uuid, which is unique even when two terminals share a name.

The collections are found through the environment, as the import dialog of
QElectroTech sets it:
  QET_COMMON_ELEMENTS_DIR   common://   (the collection shipped with QET)
  QET_CUSTOM_ELEMENTS_DIR   custom://   (the user collection)
  QET_COMPANY_ELEMENTS_DIR  company://  (the company collection, optional)

project_only() points custom:// at a folder of the run instead: the
elements an importer writes then live only in the project QElectroTech
makes (it embeds every element it places), not in the user collection.
"""
import contextlib
import functools
import os
import re
import shutil
import tempfile
import time
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))


def _default_common():
    """The collection of the source tree (tools/qet_sheet -> elements) or of
    an installation (<data>/import/qet_sheet -> <data>/elements)."""
    path = os.path.normpath(os.path.join(HERE, "..", "..", "elements"))
    return path if os.path.isdir(path) else ""


COMMON = os.environ.get("QET_COMMON_ELEMENTS_DIR") or _default_common()
CUSTOM = os.environ.get("QET_CUSTOM_ELEMENTS_DIR", "")
COMPANY = os.environ.get("QET_COMPANY_ELEMENTS_DIR", "")
USER = CUSTOM                     # the user collection, also while project_only() redirects custom://


def file(path):
    """The file of a collection path (common://, custom://, company://)."""
    for scheme, root in (("common://", COMMON), ("custom://", CUSTOM), ("company://", COMPANY)):
        if path.startswith(scheme):
            if not root:
                raise FileNotFoundError(f"{path}: the {scheme[:-3]} collection is not set "
                                        f"(QET_{scheme[:-3].upper()}_ELEMENTS_DIR)")
            found = os.path.join(root, path[len(scheme):])
            if scheme == "custom://" and not os.path.exists(found):
                _copy_from_user(path[len(scheme):], found)
            return found
    return path


def _copy_from_user(rel, target):
    """An element of the user collection that a run with project_only()
    places (a mapping may name one): copied into the folder of the run, so
    that QElectroTech finds it there and embeds it."""
    if not USER or os.path.normcase(os.path.abspath(USER)) == os.path.normcase(os.path.abspath(CUSTOM)):
        return
    source = os.path.join(USER, rel)
    if os.path.isfile(source):
        os.makedirs(os.path.dirname(target), exist_ok=True)
        shutil.copyfile(source, target)


def _remove_stale_folders(work_folder, max_age=24 * 3600):
    """Folders of an earlier run that was killed before it could clean up
    (the Cancel of the import dialog): removed when they are old enough
    not to belong to a run in progress."""
    now = time.time()
    try:
        names = os.listdir(work_folder)
    except OSError:
        return
    for name in names:
        path = os.path.join(work_folder, name)
        try:
            if (name.startswith("_import_elements_") and os.path.isdir(path)
                    and now - os.path.getmtime(path) > max_age):
                shutil.rmtree(path, ignore_errors=True)
        except OSError:
            pass


@contextlib.contextmanager
def project_only(work_folder):
    """Within the block, custom:// is a new folder below @p work_folder:
    the elements the import writes (and the user elements it places) go
    there, QElectroTech embeds them into the project it makes, and the
    folder is removed afterwards. The user collection is left as it was."""
    global CUSTOM
    os.makedirs(work_folder, exist_ok=True)
    _remove_stale_folders(work_folder)
    folder = tempfile.mkdtemp(prefix="_import_elements_", dir=work_folder)
    saved, saved_env = CUSTOM, os.environ.get("QET_CUSTOM_ELEMENTS_DIR")
    CUSTOM = os.path.abspath(folder)
    os.environ["QET_CUSTOM_ELEMENTS_DIR"] = CUSTOM
    symbol.cache_clear()
    try:
        yield CUSTOM
    finally:
        CUSTOM = saved
        if saved_env is None:
            os.environ.pop("QET_CUSTOM_ELEMENTS_DIR", None)
        else:
            os.environ["QET_CUSTOM_ELEMENTS_DIR"] = saved_env
        symbol.cache_clear()
        shutil.rmtree(folder, ignore_errors=True)


class Terminal:
    __slots__ = ("name", "x", "y", "orientation", "uuid", "index")

    def __init__(self, name, x, y, orientation, uuid, index):
        self.name, self.x, self.y = name, x, y
        self.orientation, self.uuid, self.index = orientation, uuid, index


class Symbol:
    def __init__(self, path):
        self.path = path
        root = ET.parse(file(path)).getroot()
        self.link_type = root.get("link_type") or "simple"
        # centre of the symbol relative to its insertion point
        self.center_x = float(root.get("width", 0)) / 2 - float(root.get("hotspot_x", 0))
        raw = [(t.get("name") or "", float(t.get("x")), float(t.get("y")), t.get("orientation"),
                t.get("uuid"))
               for t in root.iter("terminal") if t.get("x") is not None]
        # QET's index order: top to bottom, then left to right
        raw.sort(key=lambda t: (round(t[2], 1), round(t[1], 1)))
        self.terminals = [Terminal(n, x, y, o, u, i) for i, (n, x, y, o, u) in enumerate(raw)]
        # index of the texts in file order (as QET's set_element_text counts
        # them): user fields and the label
        dyn = list(root.iter("dynamic_text"))
        self.field_index = [i for i, t in enumerate(dyn) if t.get("text_from") == "UserText"]
        self.field_default = [(t.findtext("text") or "") for t in dyn
                              if t.get("text_from") == "UserText"]
        self.fields = len(self.field_index)
        self.label_index = next((i for i, t in enumerate(dyn) if t.get("text_from") == "ElementInfo"
                                 and (t.findtext("info_name") or "") == "label"), 0)
        # where the label stands (x, y, font size, alignment), to move it out
        # of the way of a wire (Sheet.place)
        lab = dyn[self.label_index] if dyn and self.label_index < len(dyn) else None
        if lab is not None and lab.get("text_from") == "ElementInfo":
            size = re.search(r",([\d.]+),", lab.get("font") or "")
            self.label_position = (float(lab.get("x", 0)), float(lab.get("y", 0)),
                                   float(size.group(1)) if size else 9.0,
                                   lab.get("Halignment") or "AlignLeft")
        else:
            self.label_position = None

    def terminal(self, which):
        """which: a name ('A1', '3'), an index (int) or ('name', n) for the
        n-th terminal of that name."""
        if isinstance(which, int):
            return self.terminals[which]
        if isinstance(which, tuple):
            name, n = which
            return [t for t in self.terminals if t.name == name][n]
        found = [t for t in self.terminals if t.name == which]
        if not found:
            raise KeyError(f"{self.path}: no terminal {which!r} "
                           f"(has {[t.name for t in self.terminals]})")
        return found[0]


@functools.lru_cache(maxsize=None)
def symbol(path):
    return Symbol(path)


C = "common://10_electric/10_allpole/"
COIL = C + "310_relays_contactors_contacts/01_coils/bobine3.elmt"          # A1 top, A2 bottom, master
NO_CONTACT = (C + "310_relays_contactors_contacts/02_contacts_cross_referencing/"
              "01_auxiliary_contacts/con_simple.elmt")                    # slave
NC_CONTACT = (C + "310_relays_contactors_contacts/02_contacts_cross_referencing/"
              "01_auxiliary_contacts/con_simple_nf.elmt")                 # slave
TERMINAL = C + "130_terminals_terminal_strips/borne_continuite2.elmt"       # top/bottom
CIRCUIT_BREAKER_3P = (C + "200_fuses_protective_gears/12_magneto_thermal_circuit_breakers/"
                      "dis_mag_term_3f-2.elmt")
RCBO = C + "200_fuses_protective_gears/50_residual_current_circuit_breaker/int_diff5.elmt"
MOTOR_AC = C + "391_consumers_actuators/10_engines/moteur_mono.elmt"
MOTOR_DC = C + "391_consumers_actuators/10_engines/moteur_dc.elmt"
NTC = C + "395_electronics_semiconductors/01_resistors/ntc.elmt"
COMING = C + "100_folio_referencing/01coming_arrow.elmt"                    # terminal on the right
GOING = C + "100_folio_referencing/02going_arrow.elmt"                      # terminal on the left
