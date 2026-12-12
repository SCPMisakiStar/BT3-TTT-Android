# Entry point called from Java (MainActivity). The importer itself lives in tools/android_import.py, unpacked to <files>/DragonLR/tools.
import importlib.util
import os


def run(iso_path, root, eboot_path, callback):
    spec = importlib.util.spec_from_file_location('android_import', os.path.join(root, 'tools', 'android_import.py'))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    result = mod.run(iso_path, root, lambda s, i, n, f, t: callback.onProgress(s, i, n, f, t), eboot_path or '')
    return {k: ('' if v is None else str(v)) if k != 'ok' else bool(v) for k, v in result.items()}
