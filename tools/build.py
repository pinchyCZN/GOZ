#!/usr/bin/env python3
"""OURS. Build, run and stop the emulator and the port. CLAUDE.md rule 11.

    py -3.10 tools/build.py build gear|port|all [--release] [--rebuild]
                                  [--warnings]
    py -3.10 tools/build.py run   gear|port [--release] [--stale-ok] [--min]
                                  [-- ARG ...]
    py -3.10 tools/build.py stop  gear|port
    py -3.10 tools/build.py test  [--debug] [-- ARG ...]
    py -3.10 tools/build.py web
    py -3.10 tools/build.py status

gear is Gearlynx_src/platforms/windows/Gearlynx.sln, x64; its Debug
build defines GOZ_DEBUG_HOOK. port is goz_pc/goz_pc.sln, x86 (the SDL2
libs in goz_pc/SDL are x86 only). Debug is the default for both,
because the probes and the agent pipe live only there. A build prints
errors only; upstream's dependencies warn by the hundred and would bury
them. --warnings shows everything.

RUN REFUSES A STALE EXE - one older than any of its sources - unless
--stale-ok. Probing a build that does not contain the change under
test is the failure this exists to stop.

run starts the program detached and returns. Its stdout and stderr go
to %TEMP%/goz_tools/<target>.log and its pid to <target>.pid, which is
all stop will ever kill: never a process this tool did not start.
--min opens its window minimized without taking the focus, so an agent's
launch does not land on top of what the user is typing in; it touches
only the process it starts. Gearlynx raises its window at startup, and
SDL activates a raised window unless SDL_WINDOW_ACTIVATE_WHEN_RAISED is
0 in the environment, so --min sets it. Landmine: do not also set
SDL_WINDOW_ACTIVATE_WHEN_SHOWN=0 - SDL then shows the window with a
no-activate flag, Windows ignores the minimized start for it, and the
window opens normal and on top.

test is goz_test, the headless game core in the same solution
(goz_pc/goz_test/goz_test.c says what it runs). The test verb builds
it, Release unless --debug (Debug is ~10x slower), then runs it in the
foreground with ARG and returns its exit code. Each target builds only
its own project.

gear with no ARG opens goz_pc/gates.lnx. port runs with goz_pc/ as its
working directory, where it finds gates.lnx; an ARG is a boot dump, or
"cold".

The runtime DLL is copied next to an exe that lacks it after a build -
an output-directory step, not a project change (rule 2).

web is the emscripten build of the port, for a browser: WEB_SOURCES,
compiled one by one into goz_pc/Web/obj, then linked with the browser
host goz_pc/host_web.c into goz_pc/Web/goz.js and goz.wasm beside a
copy of the page goz_pc/host_web.html as index.html. emcc is $EMCC, else emcc on PATH (emcc.bat on
Windows, which shutil.which finds), else
%EMSDK%/upstream/emscripten/emcc.bat. SDL2 is emscripten's own port
(-sUSE_SDL=2); the first build fetches it into emsdk's cache. The ROM is
not packaged: the page hands the player's file to the port. Serve the
folder (py -3.10 -m http.server); a file:// page cannot load the wasm.
WEB_QUIET turns off warnings that mean the same under clang as under
MSVC, the Ghidra idioms of the transcription (char subscripts, & inside
|, MSVC pragmas, unused locals); what is left is a real portability
finding.
"""
import argparse
import glob
import os
import shutil
import subprocess
import sys
import time

import goz_scope

ROOT = goz_scope.ROOT
STATE = os.path.join(os.environ.get('TEMP', ROOT), 'goz_tools')

TARGETS = {
    'gear': {
        'sln': 'Gearlynx_src/platforms/windows/Gearlynx.sln',
        'project': None,
        'platform': 'x64',
        'exe': 'Gearlynx_src/platforms/windows/%s/Gearlynx.exe',
        'outdir': {'Debug': 'debug', 'Release': 'release'},
        'dll': 'Gearlynx_src/platforms/windows/dependencies/SDL3/lib/x64/SDL3.dll',
        'sources': ('Gearlynx_src/src', 'Gearlynx_src/platforms/shared/desktop',
                    'Gearlynx_src/platforms/windows/Gearlynx.vcxproj',
                    'goz_pc/goz_report.c', 'goz_pc/goz_report.h'),
        'cwd': None,
        'default_args': ['goz_pc/gates.lnx'],
    },
    'port': {
        'sln': 'goz_pc/goz_pc.sln',
        'project': 'goz_pc',
        'platform': 'x86',
        'exe': 'goz_pc/%s/goz_pc.exe',
        'outdir': {'Debug': 'Debug', 'Release': 'Release'},
        'dll': 'goz_pc/SDL/lib/x86/SDL2.dll',
        'sources': ('goz_pc', 'goz_pc/goz_pc.vcxproj'),
        'skip': ('goz_test',),
        'cwd': 'goz_pc',
        'default_args': [],
    },
    'test': {
        'sln': 'goz_pc/goz_pc.sln',
        'project': 'goz_test',
        'platform': 'x86',
        'exe': 'goz_pc/%s/goz_test.exe',
        'outdir': {'Debug': 'Debug', 'Release': 'Release'},
        'dll': 'goz_pc/SDL/lib/x86/SDL2.dll',
        'sources': ('goz_pc',),
        'cwd': None,
        'default_args': [],
    },
}

SRC_EXT = ('.c', '.h', '.cpp', '.inl', '.vcxproj')

WEB_SOURCES = ('goz.c', 'goz_tick.c', 'audio.c', 'goz_map.c', 'video.c',
               'goz_keys.c')
WEB_HOST = 'host_web.c'
WEB_PAGE = 'host_web.html'
WEB_OUT = 'goz_pc/Web'
WEB_QUIET = ('-Wno-char-subscripts', '-Wno-bitwise-op-parentheses',
             '-Wno-unknown-pragmas', '-Wno-unused-function',
             '-Wno-unused-but-set-variable', '-Wno-unused-but-set-global')
WEB_LINK = ('-sENVIRONMENT=web', '-sEXIT_RUNTIME=0',
            '-sEXPORTED_FUNCTIONS=_main,_web_load_rom,_web_set_playfield',
            '-sEXPORTED_RUNTIME_METHODS=FS,ccall')


def p(rel):
    return os.path.join(ROOT, rel)


def msbuild():
    """MSBuild.exe, found through vswhere, newest install first."""
    vswhere = os.path.join(os.environ.get('ProgramFiles(x86)', ''),
                           'Microsoft Visual Studio', 'Installer',
                           'vswhere.exe')
    roots = []
    if os.path.isfile(vswhere):
        out = subprocess.run([vswhere, '-all', '-products', '*', '-property',
                              'installationPath'], capture_output=True,
                             text=True).stdout
        roots = [l.strip() for l in out.splitlines() if l.strip()]
    for r in roots:
        for sub in ('MSBuild/Current/Bin/MSBuild.exe',
                    'MSBuild/15.0/Bin/MSBuild.exe'):
            exe = os.path.join(r, sub)
            if os.path.isfile(exe):
                return exe
    sys.exit('build.py: no MSBuild.exe found through vswhere')


def config(a):
    return 'Release' if a.release else 'Debug'


def exe_path(t, cfg):
    d = TARGETS[t]
    return p(d['exe'] % d['outdir'][cfg])


def newest_source(t):
    best, name = 0.0, None
    for s in TARGETS[t]['sources']:
        full = p(s)
        if os.path.isfile(full):
            cands = [full]
        else:
            cands = []
            for dirpath, dirnames, names in os.walk(full):
                dirnames[:] = [x for x in dirnames
                               if x not in goz_scope.SKIP_DIRS
                               and x not in TARGETS[t].get('skip', ())]
                cands += [os.path.join(dirpath, n) for n in names
                          if n.endswith(SRC_EXT)]
        for c in cands:
            m = os.path.getmtime(c)
            if m > best:
                best, name = m, c
    return best, name


def stale(t, cfg):
    """None if the exe is current, else why not."""
    exe = exe_path(t, cfg)
    if not os.path.isfile(exe):
        return 'no exe at %s' % os.path.relpath(exe, ROOT)
    m, name = newest_source(t)
    if m > os.path.getmtime(exe):
        return '%s is newer than the exe' % os.path.relpath(name, ROOT)
    return None


def build(t, cfg, rebuild, warnings=False):
    d = TARGETS[t]
    cmd = [msbuild(), p(d['sln']), '/nologo', '/m', '/v:minimal',
           '/p:Configuration=%s' % cfg, '/p:Platform=%s' % d['platform']]
    if d['project']:
        cmd.append('/t:%s%s' % (d['project'], ':Rebuild' if rebuild else ''))
    elif rebuild:
        cmd.append('/t:Rebuild')
    if not warnings:
        cmd.append('/clp:ErrorsOnly;Summary')
    print('build %s %s' % (t, cfg), flush=True)
    t0 = time.time()
    r = subprocess.run(cmd, cwd=os.path.dirname(p(d['sln'])))
    if r.returncode:
        print('build %s %s FAILED (exit %d)' % (t, cfg, r.returncode))
        return r.returncode
    exe = exe_path(t, cfg)
    dll = os.path.join(os.path.dirname(exe), os.path.basename(d['dll']))
    if not os.path.isfile(dll) and os.path.isfile(p(d['dll'])):
        shutil.copy2(p(d['dll']), dll)
        print('copied %s' % os.path.relpath(dll, ROOT))
    print('build %s %s ok in %.0fs -> %s'
          % (t, cfg, time.time() - t0, os.path.relpath(exe, ROOT)))
    return 0


def pid_file(t):
    return os.path.join(STATE, t + '.pid')


def alive(pid, exe):
    """Is pid running, and is it exe? Checked by image name."""
    out = subprocess.run(['tasklist', '/FI', 'PID eq %d' % pid, '/FO', 'CSV',
                          '/NH'], capture_output=True, text=True).stdout
    return os.path.basename(exe).lower() in out.lower()


def read_pid(t):
    try:
        with open(pid_file(t)) as fh:
            pid, exe = fh.read().split('\n', 1)
        return int(pid), exe.strip()
    except (OSError, ValueError):
        return None, None


def minimized():
    """STARTUPINFO for a window that opens minimized and takes no focus."""
    si = subprocess.STARTUPINFO()
    si.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    si.wShowWindow = 7   # SW_SHOWMINNOACTIVE
    return si


def run(t, cfg, args, stale_ok, mini=False):
    why = stale(t, cfg)
    if why and not stale_ok:
        sys.exit('run %s: REFUSED, stale - %s. Build it, or --stale-ok.'
                 % (t, why))
    pid, exe = read_pid(t)
    if pid and alive(pid, exe):
        sys.exit('run %s: already running as pid %d - stop it first'
                 % (t, pid))
    d = TARGETS[t]
    exe = exe_path(t, cfg)
    argv = [exe] + [p(a) if os.path.exists(p(a)) else a
                    for a in (args or d['default_args'])]
    os.makedirs(STATE, exist_ok=True)
    log = open(os.path.join(STATE, t + '.log'), 'w')
    flags = 0x00000008 | 0x00000200   # DETACHED_PROCESS | NEW_PROCESS_GROUP
    env = None
    if mini:
        env = dict(os.environ, SDL_WINDOW_ACTIVATE_WHEN_RAISED='0')
    proc = subprocess.Popen(argv, cwd=p(d['cwd']) if d['cwd'] else
                            os.path.dirname(exe), stdout=log,
                            stderr=subprocess.STDOUT, creationflags=flags,
                            startupinfo=minimized() if mini else None, env=env)
    with open(pid_file(t), 'w') as fh:
        fh.write('%d\n%s\n' % (proc.pid, exe))
    print('run %s %s pid %d%s' % (t, cfg, proc.pid,
                                  '  (STALE: %s)' % why if why else ''))
    print('log %s' % os.path.join(STATE, t + '.log'))
    return 0


def stop(t):
    pid, exe = read_pid(t)
    if not pid:
        print('stop %s: nothing started by this tool' % t)
        return 0
    if not alive(pid, exe):
        print('stop %s: pid %d has already exited' % (t, pid))
    else:
        subprocess.run(['taskkill', '/PID', str(pid), '/F'],
                       capture_output=True)
        print('stop %s: killed pid %d' % (t, pid))
    os.remove(pid_file(t))
    return 0


def test(cfg, args):
    rc = build('test', cfg, False)
    if rc:
        return rc
    sys.stdout.flush()
    return subprocess.run([exe_path('test', cfg)] + args).returncode


def emcc():
    """emcc: $EMCC, PATH, then emsdk's own copy."""
    exe = os.environ.get('EMCC') or shutil.which('emcc')
    if not exe and os.environ.get('EMSDK'):
        exe = os.path.join(os.environ['EMSDK'], 'upstream', 'emscripten',
                           'emcc.bat')
    if not exe or not os.path.isfile(exe):
        sys.exit('build.py: no emcc - install emsdk and run emsdk_env, or set EMCC')
    return exe


def web():
    cc = emcc()
    src = p('goz_pc')
    obj = p(os.path.join(WEB_OUT, 'obj'))
    os.makedirs(obj, exist_ok=True)
    flags = ['-O2', '-sUSE_SDL=2', '-Wall'] + list(WEB_QUIET)
    print('build web (%s)' % cc, flush=True)
    t0 = time.time()
    objs = []
    for s in WEB_SOURCES:
        o = os.path.join(obj, os.path.splitext(s)[0] + '.o')
        r = subprocess.run([cc, '-c', s] + flags + ['-o', o], cwd=src)
        if r.returncode:
            print('build web FAILED compiling %s' % s)
            return r.returncode
        objs.append(o)
    if not os.path.isfile(os.path.join(src, WEB_HOST)):
        print('build web: compiled %d sources in %.0fs; no %s yet, not linked'
              % (len(objs), time.time() - t0, WEB_HOST))
        return 0
    out = p(os.path.join(WEB_OUT, 'goz.js'))
    r = subprocess.run([cc, WEB_HOST] + objs + flags + list(WEB_LINK)
                       + ['-o', out], cwd=src)
    if r.returncode:
        print('build web FAILED linking')
        return r.returncode
    page = os.path.join(src, WEB_PAGE)
    if os.path.isfile(page):
        shutil.copy2(page, p(os.path.join(WEB_OUT, 'index.html')))
    else:
        print('build web: no %s yet, no index.html' % WEB_PAGE)
    print('build web ok in %.0fs -> %s (serve it: py -3.10 -m http.server)'
          % (time.time() - t0, WEB_OUT))
    return 0


def status():
    for t in TARGETS:
        for cfg in ('Debug', 'Release'):
            exe = exe_path(t, cfg)
            if os.path.isfile(exe):
                when = time.strftime('%Y-%m-%d %H:%M',
                                     time.localtime(os.path.getmtime(exe)))
            else:
                when = '-'
            print('%-5s %-8s %-17s %s' % (t, cfg, when,
                                          stale(t, cfg) or 'current'))
        pid, exe = read_pid(t)
        if pid:
            print('%-5s running  pid %d %s' % (
                t, pid, '' if alive(pid, exe) else '(exited)'))
    return 0


def main():
    argv = sys.argv[1:]
    extra = []
    if '--' in argv:
        i = argv.index('--')
        argv, extra = argv[:i], argv[i + 1:]
    ap = argparse.ArgumentParser()
    ap.add_argument('verb', choices=('build', 'run', 'stop', 'status', 'test',
                                     'web'))
    ap.add_argument('target', nargs='?', choices=('gear', 'port', 'test', 'all'))
    ap.add_argument('--release', action='store_true')
    ap.add_argument('--rebuild', action='store_true')
    ap.add_argument('--stale-ok', action='store_true')
    ap.add_argument('--warnings', action='store_true')
    ap.add_argument('--debug', action='store_true')
    ap.add_argument('--min', action='store_true')
    a = ap.parse_args(argv)
    if a.verb == 'status':
        return status()
    if a.verb == 'web':
        return web()
    if a.verb == 'test':
        return test('Debug' if a.debug else 'Release', extra)
    if not a.target:
        ap.error('%s needs a target' % a.verb)
    targets = list(TARGETS) if a.target == 'all' else [a.target]
    if a.verb == 'build':
        return max(build(t, config(a), a.rebuild, a.warnings) for t in targets)
    if a.target in ('all', 'test'):
        ap.error('%s takes gear or port' % a.verb)
    if a.verb == 'run':
        return run(a.target, config(a), extra, a.stale_ok, a.min)
    return stop(a.target)


if __name__ == '__main__':
    sys.exit(main())
