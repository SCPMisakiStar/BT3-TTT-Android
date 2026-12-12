package com.scpmisakistar.dragonlr;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.util.Log;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.Toast;
import android.app.AlertDialog;
import android.os.ParcelFileDescriptor;
import android.system.Os;
import android.system.OsConstants;
import com.chaquo.python.PyObject;
import com.chaquo.python.Python;
import com.chaquo.python.android.AndroidPlatform;
import java.util.Map;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import android.widget.FrameLayout;
import android.widget.TextView;

public final class MainActivity extends Activity {
    static { System.loadLibrary("dragonlr_android"); }

    private SurfaceView surfaceView;
    private TextView rendererStatus;
    private LinearLayout importPanel;
    private final ExecutorService importExecutor = Executors.newSingleThreadExecutor();
    private static final int REQUEST_GAME_FOLDER = 1001;
    private static final int REQUEST_ASSETS_FOLDER = 1002;
    private static final int REQUEST_ISO = 1003;
    private static final int REQUEST_SAVE_LOG = 1004;
    private static final long NEEDED_FREE_BYTES = 4L << 30;   // ISO is read in place; ~2 GB of assets + game + working space
    private volatile boolean importing;
    private android.os.PowerManager.WakeLock importWakeLock;

    /** Called from the embedded Python (tools/android_import.py). */
    public interface ImportProgress { void onProgress(String stage, int index, int count, double fraction, String text); }
    private final Handler handler = new Handler(Looper.getMainLooper());
    private boolean surfaceReady;
    private int gamepadButtons;
    private int gamepadAxisButtons;
    private int gamepadX = 128;
    private int gamepadY = 128;

    private static native boolean nativeRuntimeAvailable();
    private static native void nativeStartLog(String path);
    private static native void nativeSetAppDataDir(String path);
    private static native void nativeSetSurface(android.view.Surface surface);
    private static native void nativeSetTouchState(int buttons, int stickX, int stickY);
    private static native void nativeSetGamepadState(int buttons, int stickX, int stickY);
    private static native void nativeStartEngine();
    private static native void nativeStopEngine();
    private static native String nativeGetRendererInfo();

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        AppLog.init(this);
        nativeStartLog(AppLog.path());
        AppLog.log("lifecycle", "onCreate");
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        nativeSetAppDataDir(getFilesDir().getAbsolutePath());
        copyBundledSupportAssets();
        FrameLayout root = new FrameLayout(this);

        surfaceView = new SurfaceView(this);
        surfaceView.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override public void surfaceCreated(SurfaceHolder holder) {
                logDataState();
                AppLog.log("surface", "created, game data present=" + hasRequiredGameData() + ", runtime=" + nativeRuntimeAvailable());
                nativeSetSurface(holder.getSurface());
                nativeStartEngine();
                surfaceReady = true;
                refreshRendererInfo();
            }
            @Override public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
                nativeSetSurface(holder.getSurface());
                refreshRendererInfo();
            }
            @Override public void surfaceDestroyed(SurfaceHolder holder) {
                AppLog.log("surface", "destroyed");
                surfaceReady = false;
                nativeStopEngine();
                nativeSetSurface(null);
            }
        });
        root.addView(surfaceView, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        root.addView(new TouchControlsView(this), new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        rendererStatus = new TextView(this);
        rendererStatus.setText("DragonLR · iniciando EGL/OpenGL ES 3.0…");
        rendererStatus.setTextColor(Color.WHITE);
        rendererStatus.setTextSize(13);
        rendererStatus.setTypeface(Typeface.MONOSPACE);
        rendererStatus.setPadding(dp(12), dp(10), dp(12), dp(10));
        rendererStatus.setBackgroundColor(0xB0202633);
        FrameLayout.LayoutParams status = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.TOP | Gravity.START);
        status.setMargins(dp(12), dp(12), dp(12), 0);
        root.addView(rendererStatus, status);

        importPanel = new LinearLayout(this);
        importPanel.setOrientation(LinearLayout.HORIZONTAL);
        Button importGame = new Button(this);
        importGame.setText("Importar game/");
        importGame.setOnClickListener(view -> chooseImportFolder(REQUEST_GAME_FOLDER));
        Button importAssets = new Button(this);
        importAssets.setText("Importar assets/");
        importAssets.setOnClickListener(view -> chooseImportFolder(REQUEST_ASSETS_FOLDER));
        Button importIso = new Button(this);
        importIso.setText("Importar ISO");
        importIso.setOnClickListener(view -> chooseIso());
        Button deleteData = new Button(this);
        deleteData.setText("Borrar datos");
        deleteData.setOnClickListener(view -> confirmDeleteData());
        Button saveLog = new Button(this);
        saveLog.setText("Guardar log");
        saveLog.setOnClickListener(view -> saveLogCopy());
        importPanel.addView(saveLog);
        importPanel.addView(importIso);
        importPanel.addView(importGame);   // advanced: folders already prepared elsewhere
        importPanel.addView(importAssets);
        importPanel.addView(deleteData);
        FrameLayout.LayoutParams importParams = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        root.addView(importPanel, importParams);

        setContentView(root);
        updateImportPanelVisibility();
    }

    private void copyBundledSupportAssets() {
        File appRoot = new File(getFilesDir(), "DragonLR");
        long stamp = 0;
        try { stamp = getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime; } catch (Exception ignored) { }
        File marker = new File(appRoot, ".support-assets-" + stamp);
        if (marker.exists()) return;
        try {
            if (!appRoot.exists() && !appRoot.mkdirs())
                throw new IOException("No se pudo crear el directorio privado de DragonLR");
            // code folders are replaced on every app update (never user data: game/, assets/, mods stay untouched)
            for (String dir : new String[]{"tools", "recompiler", "patchers"}) deleteRecursively(new File(appRoot, dir));
            copyAssetTree("importer", appRoot, true);
            copyAssetTree("games/ttt", new File(appRoot, "games/ttt"), true);
            File[] old = appRoot.listFiles((d, n) -> n.startsWith(".support-assets-"));
            if (old != null) for (File f : old) f.delete();
            if (!marker.createNewFile() && !marker.exists())
                throw new IOException("No se pudo crear el marcador de recursos");
        } catch (IOException error) {
            Log.e("DragonLR", "No se pudieron copiar los recursos de soporte", error);
        }
    }

    private void copyAssetTree(String assetPath, File destination) throws IOException { copyAssetTree(assetPath, destination, false); }

    private void copyAssetTree(String assetPath, File destination, boolean overwrite) throws IOException {
        String[] children = getAssets().list(assetPath);
        if (children != null && children.length > 0) {
            if (!destination.exists() && !destination.mkdirs())
                throw new IOException("No se pudo crear " + destination);
            for (String child : children)
                copyAssetTree(assetPath + "/" + child, new File(destination, child), overwrite);
            return;
        }

        if (destination.exists() && !overwrite) return;
        File parent = destination.getParentFile();
        if (parent != null && !parent.exists() && !parent.mkdirs())
            throw new IOException("No se pudo crear " + parent);
        try (InputStream input = getAssets().open(assetPath);
             FileOutputStream output = new FileOutputStream(destination)) {
            byte[] buffer = new byte[8192];
            int count;
            while ((count = input.read(buffer)) != -1) output.write(buffer, 0, count);
        }
    }

    private void updateImportPanelVisibility() {
        if (importPanel != null)
            importPanel.setVisibility(nativeRuntimeAvailable() && !hasRequiredGameData()
                    ? View.VISIBLE : View.GONE);
    }

    private void logDataState() {
        File root = new File(getFilesDir(), "DragonLR");
        for (String rel : new String[]{"game/EBOOT.OLD", "game/EBOOT.OLD.60", "game/.import_ok", "assets/Packfile", "assets/.port_assets_ok", "private/EBOOT.elf", "games/ttt/recomp.txt"}) {
            File f = new File(root, rel);
            AppLog.log("data", rel + ": " + (f.isDirectory() ? "dir" : f.isFile() ? f.length() + " bytes" : "MISSING"));
        }
        File ov = new File(root, "game/overlays");
        String[] names = ov.list();
        AppLog.log("data", "game/overlays: " + (names == null ? "MISSING" : names.length + " files"));
    }

    private boolean hasRequiredGameData() {
        File root = new File(getFilesDir(), "DragonLR");
        if (new File(root, ".import-in-progress").exists()) return false;   // an interrupted ISO import leaves partial assets
        return new File(root, "game/EBOOT.OLD").isFile() &&
                new File(root, "assets/Packfile").isDirectory();
    }

    // ---- Import straight from the user's own ISO (local only: nothing leaves the device) ----
    private void saveLogCopy() {
        AppLog.log("log", "user asked to save a copy");
        Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("text/plain");
        intent.putExtra(Intent.EXTRA_TITLE, new File(AppLog.path()).getName());
        startActivityForResult(intent, REQUEST_SAVE_LOG);
    }

    private void chooseIso() {
        if (importing) return;
        nativeStopEngine();
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        startActivityForResult(intent, REQUEST_ISO);
    }

    private void startIsoImport(Uri isoUri) {
        File appRoot = new File(getFilesDir(), "DragonLR");
        if (appRoot.getUsableSpace() < NEEDED_FREE_BYTES) {
            showImportError("Espacio insuficiente",
                    String.format("Hacen falta unos %d GB libres y hay %.1f GB.", NEEDED_FREE_BYTES >> 30, appRoot.getUsableSpace() / 1073741824.0));
            return;
        }
        importing = true;
        try {
            android.os.PowerManager pm = (android.os.PowerManager) getSystemService(Context.POWER_SERVICE);
            importWakeLock = pm.newWakeLock(android.os.PowerManager.PARTIAL_WAKE_LOCK, "dragonlr:import");
            importWakeLock.acquire(3 * 60 * 60 * 1000L);
        } catch (Exception e) { AppLog.log("import", "wake lock: " + e); }
        AppLog.log("import", "start, ISO " + isoUri + ", free " + (appRoot.getUsableSpace() >> 20) + " MB");
        File marker = new File(appRoot, ".import-in-progress");
        try { marker.createNewFile(); } catch (IOException ignored) { }
        rendererStatus.setText("Preparando la importación…");
        importExecutor.execute(() -> {
            ParcelFileDescriptor pfd = null;
            File copy = null;
            try {
                pfd = getContentResolver().openFileDescriptor(isoUri, "r");
                if (pfd == null) throw new IOException("No se pudo abrir la ISO seleccionada");
                String isoPath = "/proc/self/fd/" + pfd.getFd();
                try { Os.lseek(pfd.getFileDescriptor(), 0, OsConstants.SEEK_END); Os.lseek(pfd.getFileDescriptor(), 0, OsConstants.SEEK_SET); }
                catch (Exception notSeekable) {   // cloud/streamed provider: a private temporary copy is needed
                    copy = new File(getCacheDir(), "import.iso");
                    copyDocumentFile(isoUri, copy);
                    isoPath = copy.getAbsolutePath();
                }
                File eboot = new File(appRoot, "private/EBOOT.elf");
                String ebootPath = "";
                try {   // private builds carry the decrypted EBOOT of the owner's game as an asset
                    copyAssetTree("private/EBOOT.elf", eboot, true);
                    if (eboot.isFile()) ebootPath = eboot.getAbsolutePath();
                } catch (IOException none) { /* public builds have none */ }

                if (!Python.isStarted()) Python.start(new AndroidPlatform(this));
                final ImportProgress cb = (stage, index, count, fraction, text) -> { AppLog.log("import/" + stage, (fraction >= 0 ? Math.round(fraction * 100) + "% " : "") + text); runOnUiThread(() -> {
                    String pct = fraction >= 0 ? String.format(" %d%%", Math.round(fraction * 100)) : "";
                    rendererStatus.setText(String.format("Importando (%d/%d) %s%s\n%s", index, count, stage, pct, text == null ? "" : text));
                }); };
                PyObject entry = Python.getInstance().getModule("dragonlr_entry");
                Map<PyObject, PyObject> result = entry.callAttr("run", isoPath, appRoot.getAbsolutePath(), ebootPath, cb).asMap();
                boolean ok = false; String message = "", stage = "";
                for (Map.Entry<PyObject, PyObject> e : result.entrySet()) {
                    String k = e.getKey().toString();
                    if (k.equals("ok")) ok = e.getValue().toBoolean();
                    else if (k.equals("message")) message = e.getValue().toString();
                    else if (k.equals("stage")) stage = e.getValue().toString();
                    else AppLog.log("import/result", k + " = " + e.getValue());
                }
                final boolean fok = ok; final String fmsg = message, fstage = stage;
                runOnUiThread(() -> finishIsoImport(fok, fstage, fmsg, marker));
            } catch (Throwable error) {
                Log.e("DragonLR", "Error importando la ISO", error);
                AppLog.error("import", "exception", error);
                runOnUiThread(() -> finishIsoImport(false, "app", String.valueOf(error.getMessage() != null ? error.getMessage() : error), marker));
            } finally {
                if (pfd != null) try { pfd.close(); } catch (IOException ignored) { }
                if (copy != null) copy.delete();
            }
        });
    }

    private void finishIsoImport(boolean ok, String stage, String message, File marker) {
        importing = false;
        if (importWakeLock != null && importWakeLock.isHeld()) importWakeLock.release();
        AppLog.log("import", (ok ? "OK" : "FAILED at " + stage + ": " + message));
        if (ok) marker.delete();
        updateImportPanelVisibility();
        if (ok) {
            rendererStatus.setText("Datos listos. Iniciando DragonLR…");
            if (surfaceReady) nativeStartEngine();
            refreshRendererInfo();
        } else {
            rendererStatus.setText("La importación falló en «" + stage + "». Se puede reintentar: se reanuda desde cero sin tocar tu ISO.");
            showImportError("Error al importar (" + stage + ")", message);
            if (surfaceReady) nativeStartEngine();
        }
    }

    private void showImportError(String title, String message) {
        new AlertDialog.Builder(this).setTitle(title).setMessage(message).setPositiveButton("Cerrar", null).show();
        if (surfaceReady) nativeStartEngine();
    }

    private void confirmDeleteData() {
        new AlertDialog.Builder(this).setTitle("Borrar datos importados")
                .setMessage("Se borran game/ y assets/ preparados (no tu ISO). Las modificaciones guardadas fuera de assets/ se conservan.")
                .setPositiveButton("Borrar", (d, w) -> importExecutor.execute(() -> {
                    File root = new File(getFilesDir(), "DragonLR");
                    deleteRecursively(new File(root, "game"));
                    deleteRecursively(new File(root, "assets"));
                    deleteRecursively(new File(root, "private"));
                    runOnUiThread(() -> { updateImportPanelVisibility(); rendererStatus.setText("Datos borrados."); });
                })).setNegativeButton("Cancelar", null).show();
    }

    private void chooseImportFolder(int requestCode) {
        nativeStopEngine();
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION |
                Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        startActivityForResult(intent, requestCode);
    }

    @Override protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQUEST_SAVE_LOG) {
            if (resultCode == RESULT_OK && data != null && data.getData() != null) {
                try (InputStream in = new java.io.FileInputStream(AppLog.file());
                     java.io.OutputStream out = getContentResolver().openOutputStream(data.getData())) {
                    byte[] buf = new byte[16384]; int n;
                    while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
                    Toast.makeText(this, "Log guardado", Toast.LENGTH_SHORT).show();
                } catch (Exception e) { Toast.makeText(this, "No se pudo guardar el log: " + e.getMessage(), Toast.LENGTH_LONG).show(); }
            }
            return;
        }
        if (requestCode == REQUEST_ISO) {
            if (resultCode == RESULT_OK && data != null && data.getData() != null) startIsoImport(data.getData());
            else if (surfaceReady) nativeStartEngine();
            return;
        }
        if (requestCode != REQUEST_GAME_FOLDER && requestCode != REQUEST_ASSETS_FOLDER) return;
        if (resultCode != RESULT_OK || data == null || data.getData() == null) {
            if (surfaceReady) nativeStartEngine();
            return;
        }

        Uri treeUri = data.getData();
        try {
            getContentResolver().takePersistableUriPermission(
                    treeUri, data.getFlags() & Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException ignored) {
            // Some document providers grant a temporary read permission only.
        }

        final boolean importingGame = requestCode == REQUEST_GAME_FOLDER;
        final File appRoot = new File(getFilesDir(), "DragonLR");
        final File destination = new File(appRoot, importingGame ? "game" : "assets");
        rendererStatus.setText(importingGame
                ? "Copiando game/ al almacenamiento privado…"
                : "Copiando assets/ al almacenamiento privado…");

        importExecutor.execute(() -> {
            try {
                importDocumentTree(treeUri, destination);
                runOnUiThread(() -> {
                    updateImportPanelVisibility();
                    if (hasRequiredGameData()) {
                        rendererStatus.setText("Datos listos. Iniciando DragonLR…");
                        if (surfaceReady) nativeStartEngine();
                        refreshRendererInfo();
                    } else {
                        rendererStatus.setText("Carpeta importada. Falta importar la otra carpeta.");
                        if (surfaceReady) nativeStartEngine();
                    }
                });
            } catch (IOException error) {
                Log.e("DragonLR", "Error importando datos del juego", error);
                runOnUiThread(() -> {
                    rendererStatus.setText("No se pudo importar la carpeta seleccionada.");
                    Toast.makeText(this, error.getMessage(), Toast.LENGTH_LONG).show();
                    if (surfaceReady) nativeStartEngine();
                });
            }
        });
    }

    private void importDocumentTree(Uri treeUri, File destination) throws IOException {
        File parent = destination.getParentFile();
        if (parent == null) throw new IOException("Destino de importación no válido");
        if (!parent.exists() && !parent.mkdirs()) throw new IOException("No se pudo crear " + parent);
        File temporary = new File(parent, destination.getName() + ".importing");
        deleteRecursively(temporary);
        if (!temporary.mkdirs()) throw new IOException("No se pudo crear " + temporary);

        String rootDocumentId = DocumentsContract.getTreeDocumentId(treeUri);
        copyDocumentChildren(treeUri, rootDocumentId, temporary);
        deleteRecursively(destination);
        if (!temporary.renameTo(destination))
            throw new IOException("No se pudo finalizar la importación de " + destination.getName());
    }

    private void copyDocumentChildren(Uri treeUri, String parentId, File destination) throws IOException {
        Uri childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(treeUri, parentId);
        String[] columns = {
                DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_MIME_TYPE
        };
        try (Cursor cursor = getContentResolver().query(childrenUri, columns, null, null, null)) {
            if (cursor == null) throw new IOException("El proveedor no pudo listar la carpeta");
            while (cursor.moveToNext()) {
                String documentId = cursor.getString(0);
                String name = cursor.getString(1);
                String mime = cursor.getString(2);
                if (name == null || name.isEmpty() || !new File(name).getName().equals(name) ||
                        name.equals(".") || name.equals("..")) continue;

                File child = new File(destination, name);
                if (DocumentsContract.Document.MIME_TYPE_DIR.equals(mime)) {
                    if (!child.mkdirs() && !child.isDirectory())
                        throw new IOException("No se pudo crear " + child);
                    copyDocumentChildren(treeUri, documentId, child);
                } else {
                    Uri documentUri = DocumentsContract.buildDocumentUriUsingTree(treeUri, documentId);
                    copyDocumentFile(documentUri, child);
                }
            }
        }
    }

    private void copyDocumentFile(Uri source, File destination) throws IOException {
        try (InputStream input = getContentResolver().openInputStream(source);
             FileOutputStream output = new FileOutputStream(destination)) {
            if (input == null) throw new IOException("No se pudo abrir " + source);
            byte[] buffer = new byte[64 * 1024];
            int count;
            while ((count = input.read(buffer)) != -1) output.write(buffer, 0, count);
        }
    }

    private void deleteRecursively(File file) {
        if (file.isDirectory()) {
            File[] children = file.listFiles();
            if (children != null) for (File child : children) deleteRecursively(child);
        }
        if (file.exists()) file.delete();
    }

    private void refreshRendererInfo() {
        handler.postDelayed(() -> {
            if (surfaceReady && rendererStatus != null) {
                if (!nativeRuntimeAvailable()) {
                    rendererStatus.setText("DragonLR: esta APK es solo una compilación de pruebas.\n" +
                            "No incluye el runtime nativo de TTT; importar archivos del juego no lo activa.");
                } else if (!hasRequiredGameData()) {
                    rendererStatus.setText("Runtime nativo incluido. Importa las carpetas game/ y assets/ preparadas.");
                } else {
                    rendererStatus.setText(nativeGetRendererInfo());
                }
                updateImportPanelVisibility();
            }
        }, 500);
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.isFromSource(InputDevice.SOURCE_GAMEPAD) ||
                event.isFromSource(InputDevice.SOURCE_JOYSTICK) ||
                event.isFromSource(InputDevice.SOURCE_DPAD)) {
            int mask = gamepadButtonMask(event.getKeyCode());
            if (mask != 0) {
                if (event.getAction() == KeyEvent.ACTION_DOWN) gamepadButtons |= mask;
                else if (event.getAction() == KeyEvent.ACTION_UP) gamepadButtons &= ~mask;
                else return super.dispatchKeyEvent(event);
                sendGamepadState();
                return true;
            }
        }
        return super.dispatchKeyEvent(event);
    }

    @Override public boolean onGenericMotionEvent(MotionEvent event) {
        if (event.isFromSource(InputDevice.SOURCE_JOYSTICK) &&
                event.getAction() == MotionEvent.ACTION_MOVE) {
            float x = event.getAxisValue(MotionEvent.AXIS_X);
            float y = event.getAxisValue(MotionEvent.AXIS_Y);
            float hatX = event.getAxisValue(MotionEvent.AXIS_HAT_X);
            float hatY = event.getAxisValue(MotionEvent.AXIS_HAT_Y);
            float leftTrigger = Math.max(event.getAxisValue(MotionEvent.AXIS_LTRIGGER),
                    event.getAxisValue(MotionEvent.AXIS_BRAKE));
            float rightTrigger = Math.max(event.getAxisValue(MotionEvent.AXIS_RTRIGGER),
                    event.getAxisValue(MotionEvent.AXIS_GAS));
            gamepadX = axisToByte(x);
            gamepadY = axisToByte(y);
            gamepadAxisButtons = 0;
            if (hatX < -0.5f) gamepadAxisButtons |= 0x0080;
            if (hatX > 0.5f) gamepadAxisButtons |= 0x0020;
            if (hatY < -0.5f) gamepadAxisButtons |= 0x0010;
            if (hatY > 0.5f) gamepadAxisButtons |= 0x0040;
            if (leftTrigger > 0.5f) gamepadAxisButtons |= 0x0100;
            if (rightTrigger > 0.5f) gamepadAxisButtons |= 0x0200;
            sendGamepadState();
            return true;
        }
        return super.onGenericMotionEvent(event);
    }

    private int gamepadButtonMask(int keyCode) {
        switch (keyCode) {
            case KeyEvent.KEYCODE_BUTTON_A: return 0x4000;
            case KeyEvent.KEYCODE_BUTTON_B: return 0x2000;
            case KeyEvent.KEYCODE_BUTTON_X: return 0x8000;
            case KeyEvent.KEYCODE_BUTTON_Y: return 0x1000;
            case KeyEvent.KEYCODE_BUTTON_L1:
            case KeyEvent.KEYCODE_BUTTON_L2: return 0x0100;
            case KeyEvent.KEYCODE_BUTTON_R1:
            case KeyEvent.KEYCODE_BUTTON_R2: return 0x0200;
            case KeyEvent.KEYCODE_BUTTON_START: return 0x0008;
            case KeyEvent.KEYCODE_BUTTON_SELECT: return 0x0001;
            case KeyEvent.KEYCODE_DPAD_UP: return 0x0010;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return 0x0020;
            case KeyEvent.KEYCODE_DPAD_DOWN: return 0x0040;
            case KeyEvent.KEYCODE_DPAD_LEFT: return 0x0080;
            default: return 0;
        }
    }

    private int axisToByte(float value) {
        float clamped = Math.max(-1.0f, Math.min(1.0f, value));
        return Math.max(0, Math.min(255, 128 + Math.round(clamped * 127.0f)));
    }

    private void sendGamepadState() {
        nativeSetGamepadState(gamepadButtons | gamepadAxisButtons, gamepadX, gamepadY);
    }

    @Override protected void onPause() {
        AppLog.log("lifecycle", "onPause");
        gamepadButtons = 0;
        gamepadAxisButtons = 0;
        gamepadX = 128;
        gamepadY = 128;
        sendGamepadState();
        nativeSetTouchState(0, 128, 128);
        super.onPause();
    }

    @Override protected void onDestroy() {
        AppLog.log("lifecycle", "onDestroy");
        nativeStopEngine();
        importExecutor.shutdownNow();
        super.onDestroy();
    }

    private int dp(float value) {
        return (int)(value * getResources().getDisplayMetrics().density + 0.5f);
    }

    private static final class TouchControlsView extends View {
        private static final int SELECT=0x0001, START=0x0008, UP=0x0010, RIGHT=0x0020,
                DOWN=0x0040, LEFT=0x0080, L=0x0100, R=0x0200,
                TRIANGLE=0x1000, CIRCLE=0x2000, CROSS=0x4000, SQUARE=0x8000;
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);

        TouchControlsView(Context context) { super(context); }

        @Override protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            float r = Math.min(getWidth(), getHeight()) * 0.055f;
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(0x55FFFFFF);
            circle(canvas,getWidth()*0.19f,getHeight()*0.72f,r*1.35f);
            circle(canvas,getWidth()*0.81f,getHeight()*0.69f,r*1.35f);
            circle(canvas,getWidth()*0.72f,getHeight()*0.59f,r);
            circle(canvas,getWidth()*0.90f,getHeight()*0.59f,r);
            circle(canvas,getWidth()*0.81f,getHeight()*0.49f,r);
            circle(canvas,getWidth()*0.81f,getHeight()*0.79f,r);
            paint.setColor(0xAAFFFFFF);
            paint.setTextSize(r*0.65f);
            paint.setTextAlign(Paint.Align.CENTER);
            canvas.drawText("△",getWidth()*0.81f,getHeight()*0.49f+r*0.22f,paint);
            canvas.drawText("○",getWidth()*0.90f,getHeight()*0.59f+r*0.22f,paint);
            canvas.drawText("×",getWidth()*0.81f,getHeight()*0.79f+r*0.22f,paint);
            canvas.drawText("□",getWidth()*0.72f,getHeight()*0.59f+r*0.22f,paint);
            canvas.drawText("SELECT",getWidth()*0.40f,getHeight()*0.91f,paint);
            canvas.drawText("START",getWidth()*0.60f,getHeight()*0.91f,paint);
        }

        private void circle(Canvas c,float x,float y,float r){c.drawCircle(x,y,r,paint);}

        @Override public boolean onTouchEvent(MotionEvent event) {
            int action=event.getActionMasked();
            if(action==MotionEvent.ACTION_CANCEL||action==MotionEvent.ACTION_UP){
                nativeSetTouchState(0,128,128);
                invalidate();
                return true;
            }
            int buttons=0, sx=128, sy=128;
            int skip=action==MotionEvent.ACTION_POINTER_UP?event.getActionIndex():-1;
            for(int i=0;i<event.getPointerCount();i++){
                if(i==skip) continue;
                float x=event.getX(i)/Math.max(1,getWidth());
                float y=event.getY(i)/Math.max(1,getHeight());
                if(x<0.40f&&y>0.48f){
                    float dx=x-0.19f,dy=y-0.72f;
                    if(Math.abs(dx)>Math.abs(dy)){
                        if(dx< -0.035f){buttons|=LEFT;sx=0;}
                        else if(dx>0.035f){buttons|=RIGHT;sx=255;}
                    }else{
                        if(dy< -0.035f){buttons|=UP;sy=0;}
                        else if(dy>0.035f){buttons|=DOWN;sy=255;}
                    }
                }
                if(x>0.60f&&y>0.40f){
                    float[][] centers={{0.81f,0.49f},{0.90f,0.59f},{0.81f,0.79f},{0.72f,0.59f}};
                    int[] masks={TRIANGLE,CIRCLE,CROSS,SQUARE};
                    float best=0.095f*0.095f; int selected=0;
                    for(int k=0;k<centers.length;k++){
                        float dx=x-centers[k][0],dy=y-centers[k][1],d=dx*dx+dy*dy;
                        if(d<best){best=d;selected=masks[k];}
                    }
                    buttons|=selected;
                }
                if(y>0.84f&&x>0.32f&&x<0.50f)buttons|=SELECT;
                if(y>0.84f&&x>=0.50f&&x<0.68f)buttons|=START;
                if(y<0.22f&&x<0.28f)buttons|=L;
                if(y<0.22f&&x>0.72f)buttons|=R;
            }
            nativeSetTouchState(buttons,sx,sy);
            invalidate();
            return true;
        }
    }
}
