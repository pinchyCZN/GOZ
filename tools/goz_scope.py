"""OURS. What counts as our code, for every check in tools/. CLAUDE.md rules 7-10.

    import goz_scope       (the checks run as py -3.10 tools/X.py, so
                            tools/ is already on sys.path)

GOZ is two repositories. N:/DEV/GOZ holds the port, the tools and the
notes. Gearlynx_src/ is the emulator fork, its own git repository, and
is gitignored here. Most of Gearlynx_src is upstream code we only
patch; a check that walked all of it would police somebody else's
prose. So each check asks this module, and they all agree.

Indentation splits the same way (rule 8): the port and any file we
create fresh in Gearlynx_src use TABS; upstream Gearlynx, and our older
files written in its style, keep upstream's four spaces so merges stay
clean.
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
GEAR = 'Gearlynx_src'

CODE_EXT = ('.c', '.h', '.cpp')

# Never ours, wherever they sit.
SKIP_DIRS = {'.git', '.vs', '__pycache__', 'Debug', 'Release', 'debug',
             'release', 'x64', 'SDL', 'dependencies', 'build', 'Web'}

# The port. Every C file here is ours and tab-indented.
PORT_DIRS = ('goz_pc',)

# Gearlynx files we wrote in upstream's 4-space style.
GEAR_OURS_SPACES = (
    'Gearlynx_src/src/goz_debug.cpp',
    'Gearlynx_src/src/goz_debug.h',
    'Gearlynx_src/src/goz_debug_template.cpp',
    'Gearlynx_src/platforms/shared/desktop/gui_debug_goz_level.cpp',
    'Gearlynx_src/platforms/shared/desktop/gui_debug_goz_level.h',
)

# Gearlynx directories we create fresh. Tab-indented, wholly ours.
GEAR_OURS_TABS = (
    'Gearlynx_src/platforms/shared/desktop/goz_agent',
    'Gearlynx_src/src/goz_agent_hook.h',
)

# Documents: ASCII-only (rule 7), journal-checked (rule 9).
DOC_FILES = ('README.md', 'game_notes.txt', 'port_plan.txt')
DOC_DIRS = ('docs',)


def rel(path):
    """Repo-relative path with forward slashes."""
    p = os.path.relpath(os.path.join(ROOT, path), ROOT)
    return p.replace(os.sep, '/')


def walk(base, ext):
    """Every file under base (repo-relative) ending in ext, sorted."""
    full = os.path.join(ROOT, base)
    if os.path.isfile(full):
        return [rel(base)] if base.endswith(ext) else []
    out = []
    for dirpath, dirnames, names in os.walk(full):
        dirnames[:] = sorted(d for d in dirnames if d not in SKIP_DIRS)
        for n in sorted(names):
            if n.endswith(ext):
                out.append(rel(os.path.join(dirpath, n)))
    return out


def tab_files():
    """C files that must be tab-indented."""
    out = []
    for d in PORT_DIRS + GEAR_OURS_TABS:
        out += walk(d, CODE_EXT)
    return out


def code_files():
    """Every C file of ours, whatever its indentation."""
    out = tab_files()
    for f in GEAR_OURS_SPACES:
        out += walk(f, CODE_EXT)
    return out


def doc_files():
    """Every document of ours."""
    out = [f for f in DOC_FILES if os.path.isfile(os.path.join(ROOT, f))]
    for d in DOC_DIRS:
        out += walk(d, ('.txt', '.md'))
    return out


def is_gear(path):
    return path.replace('\\', '/').startswith(GEAR + '/')
