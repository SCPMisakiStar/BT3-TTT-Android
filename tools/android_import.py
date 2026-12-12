#!/usr/bin/env python3
# On-device data preparation for the Android app (runs inside the embedded Python of the APK; also runnable on a PC for testing).
#   run(iso_path, root, progress)  ->  dict(ok, stage, message)
# It reads the user's own ISO (never copies it anywhere but the app's private storage as game/ and assets/), validates it, extracts
# EBOOT + overlays, applies the same patchers as tools/build_from_iso.py and extracts the assets with tools/port_assets.py.
# `root` is the app's private DragonLR folder; the sources (tools, recompiler, patchers, games) must already be inside it.
# The scripts of tools/ are launched as separate processes on a PC; on Android there is no python executable, so here every
# "python script" subprocess is run in-process with runpy (same argv, cwd and exit code semantics).
# NOT done here: translating the game to C++ (needs a compiler the phone does not have) - the runtime must execute game/EBOOT.OLD.
import io, os, runpy, shutil, subprocess, sys, threading, traceback, warnings

warnings.simplefilter('ignore', ResourceWarning)   # the tools leave files to the garbage collector; hundreds of warnings drown the log

STAGES = ['iso', 'juego', 'parches', 'assets']


class ImportError_(Exception):
    def __init__(self, key, text):
        Exception.__init__(self, '%s: %s' % (key, text))
        self.key, self.text = key, text


class _Tee(io.TextIOBase):
    """stdout replacement: forwards each line to the progress callback and keeps it for the Popen shim."""
    def __init__(self, cb, keep=None):
        self.cb, self.keep, self.buf = cb, keep, ''

    def write(self, s):
        self.buf += s
        while '\n' in self.buf:
            line, self.buf = self.buf.split('\n', 1)
            self.line(line)
        return len(s)

    def line(self, line):
        if self.keep is not None:
            self.keep.append(line)
        self.cb(line)

    def flush(self):
        pass


def _run_script(cmd, cwd, cb, keep=None):
    """Runs `<python> script args...` in-process. Returns the exit code."""
    script, args = cmd[1], [str(a) for a in cmd[2:]]
    old = (sys.argv, sys.stdout, sys.stderr, os.getcwd(), list(sys.path))
    tee = _Tee(cb, keep)
    code = 0
    try:
        os.chdir(cwd or os.getcwd())
        sys.argv = [script] + args
        sys.stdout = sys.stderr = tee
        sys.path.insert(0, os.path.dirname(os.path.abspath(script)))
        try:
            runpy.run_path(script, run_name='__main__')
        except SystemExit as e:
            c = e.code
            code = 0 if c is None else (c if isinstance(c, int) else (print(c) or 1))
        except BaseException:
            traceback.print_exc()
            code = 1
    finally:
        if tee.buf:
            tee.line(tee.buf)
        sys.argv, sys.stdout, sys.stderr = old[0], old[1], old[2]
        os.chdir(old[3])
        sys.path[:] = old[4]
        # the scripts' modules must be re-imported fresh next time they are run as scripts; helpers stay cached
    return code


def _is_py(cmd):
    return len(cmd) >= 2 and isinstance(cmd[1], str) and cmd[1].endswith('.py') and (cmd[0] == sys.executable or 'python' in os.path.basename(str(cmd[0])) or not cmd[0])


def install_shims(cb):
    real_call, real_popen = subprocess.call, subprocess.Popen

    def call(cmd, *a, **k):
        if _is_py(cmd):
            return _run_script(cmd, k.get('cwd'), cb)
        return real_call(cmd, *a, **k)

    class Popen(object):
        def __init__(self, cmd, *a, **k):
            if not _is_py(cmd):
                raise OSError('this command is not available on Android: %s' % ' '.join(map(str, cmd[:3])))
            lines = []
            self.returncode = _run_script(cmd, k.get('cwd'), lambda l: None, lines)
            self.stdout = iter([l + '\n' for l in lines])

        def wait(self):
            return self.returncode

    subprocess.call, subprocess.Popen = call, Popen
    return real_call, real_popen


def remove_shims(saved):
    subprocess.call, subprocess.Popen = saved


def check_iso(path):
    """Cheap validation before the long steps: readable, ISO 9660, right game. Returns the disc id."""
    try:
        f = open(path, 'rb')
    except OSError as e:
        raise ImportError_('iso_lectura', 'no se puede leer el archivo (%s)' % e)
    with f:
        f.seek(0, 2)
        size = f.tell()
        if size < 16 * 2048 + 2048:
            raise ImportError_('iso_formato', 'el archivo es demasiado pequeno para ser una ISO de PSP (%d bytes)' % size)
        f.seek(0)
        if f.read(4) == b'CISO':
            raise ImportError_('iso_cso', 'es un archivo CSO comprimido; hace falta la ISO sin comprimir')
        f.seek(16 * 2048)
        if f.read(8)[1:6] != b'CD001':
            raise ImportError_('iso_formato', 'el archivo no es una ISO de PSP (no es ISO 9660)')
    return size


def run(iso, root, progress=None, eboot=''):
    """progress(stage_name, step_index, step_count, fraction, text). Returns a dict; never raises."""
    def emit(stage, frac, text):
        if progress:
            try:
                progress(stage, STAGES.index(stage) + 1 if stage in STAGES else 0, len(STAGES), float(frac), text)
            except Exception:
                pass

    state = {'stage': 'iso', 'last': '', 'tail': []}
    errors = []

    def on_line(line):
        state['last'] = line or state['last']
        if line.strip():
            state['tail'] = (state['tail'] + [line.strip()[:160]])[-6:]
        if line.startswith('@error'):
            errors.append(line[7:])
            return
        if line.startswith('@paso'):
            p = line.split()
            key = p[3] if len(p) > 3 else ''
            if key in STAGES:
                state['stage'] = key
            emit(state['stage'], 0.0, line)
        elif line.startswith('@avance'):
            p = line.split()
            try:
                emit(state['stage'], int(p[1]) / max(1, int(p[2])), line)
            except Exception:
                pass
        elif line.startswith('== '):
            emit('assets', 0.0, line)
        else:
            emit(state['stage'], -1.0, line[:200])

    saved = install_shims(on_line)
    try:
        emit('iso', 0.0, 'Comprobando la ISO')
        check_iso(iso)
        root = os.path.abspath(root)
        tools = os.path.join(root, 'tools')
        for need in ('tools/build_from_iso.py', 'tools/port_assets.py', 'recompiler/mips.py', 'patchers/patch_boot.py'):
            if not os.path.isfile(os.path.join(root, need)):
                raise ImportError_('fuentes', 'faltan archivos internos de la app (%s); reinstala la app' % need)
        # game + patches (steps 1-3 of build_from_iso), then assets (step 6); "traducir/compilar" make no sense without a compiler
        state['stage'] = 'iso'
        rc = _run_script([sys.executable, os.path.join(tools, 'build_from_iso.py'), '--iso', iso, '--root', root, '--until', 'parches', '--force'] + (['--eboot', eboot] if eboot else []), root, on_line)
        if rc or errors:
            raise ImportError_(*(errors[-1].split(' ', 1) if errors else ['generacion', state['last'] or 'fallo sin mensaje']))
        for need in ('game/EBOOT.OLD',):
            p = os.path.join(root, need)
            if not os.path.isfile(p) or os.path.getsize(p) < 1000000:
                raise ImportError_('verificacion', 'no se produjo %s' % need)
        state['stage'] = 'assets'
        assets_dir = os.path.join(root, 'assets')
        if os.path.isdir(assets_dir) and not os.path.isfile(os.path.join(assets_dir, '.port_assets_ok')):
            emit('assets', 0.0, 'Hay assets de un intento interrumpido: se rehacen')
            shutil.rmtree(assets_dir)
        emit('assets', 0.0, 'Extrayendo assets (puede tardar bastante)')
        rc = _run_script([sys.executable, os.path.join(tools, 'port_assets.py'), '--colors', 'all', '--iso', iso], root, on_line)
        if rc or errors:
            raise ImportError_(*((errors[-1].split(' ', 1) if errors else ['assets', 'fallo sin mensaje']) [:1] + [((errors[-1].split(' ', 1)[1:] or [''])[0] if errors else '') + '\n' + '\n'.join(state['tail'])]))
        if not os.path.isdir(os.path.join(root, 'assets', 'Packfile')):
            raise ImportError_('verificacion', 'no se produjo assets/Packfile')
        open(os.path.join(root, 'game', '.import_ok'), 'w').write('1')
        emit('assets', 1.0, 'Listo')
        return {'ok': True, 'stage': 'assets', 'message': 'Datos preparados'}
    except ImportError_ as e:
        return {'ok': False, 'stage': state['stage'], 'message': e.text, 'key': e.key}
    except MemoryError:
        return {'ok': False, 'stage': state['stage'], 'message': 'memoria insuficiente', 'key': 'memoria'}
    except BaseException as e:
        return {'ok': False, 'stage': state['stage'], 'message': '%s: %s' % (type(e).__name__, e), 'key': 'excepcion',
                'trace': traceback.format_exc()[-1500:]}
    finally:
        remove_shims(saved)


if __name__ == '__main__':
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument('--iso', required=True)
    ap.add_argument('--root', required=True)
    a = ap.parse_args()
    r = run(a.iso, a.root, lambda s, i, n, f, t: print('[%s %d/%d %.2f] %s' % (s, i, n, f, t)))
    print(r)
    sys.exit(0 if r['ok'] else 1)
