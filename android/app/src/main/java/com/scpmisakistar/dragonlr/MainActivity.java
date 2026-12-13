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
    private static native void nativeSetPaused(boolean paused);
    private static native void nativeOskResult(String text, boolean ok);
    private static MainActivity instance;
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
        instance = this;
        nativeSetAppDataDir(getFilesDir().getAbsolutePath());
        try { Os.setenv("TTT_PRESENTER", getSharedPreferences("dragonlr", MODE_PRIVATE).getString("presenter", "gles"), true); } catch (Exception ignored) { }
        copyBundledSupportAssets();
        FrameLayout root = new FrameLayout(this);

        surfaceView = new SurfaceView(this);
        surfaceView.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override public void surfaceCreated(SurfaceHolder holder) {
                logDataState();
                AppLog.log("surface", "created, game data present=" + hasRequiredGameData() + ", runtime=" + nativeRuntimeAvailable());
                nativeSetSurface(holder.getSurface());
                nativeSetPaused(false);
                nativeStartEngine();   // does nothing when the game is already running (it was only paused)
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
                // the game keeps its state (the runtime cannot be started twice in one process): pause it and let it go on when the Surface returns
                nativeSetPaused(true);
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
        importPanel.addView(deleteData);
        FrameLayout.LayoutParams importParams = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        root.addView(importPanel, importParams);

        // always-visible menu: renderer choice, log, delete data (the panel above is hidden once the game data is ready)
        Button gear = new Button(this);
        gear.setText("\u2699");
        gear.setTextSize(18);
        gear.setAlpha(0.55f);
        gear.setOnClickListener(view -> showMainMenu());
        FrameLayout.LayoutParams gearParams = new FrameLayout.LayoutParams(dp(52), dp(52), Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        gearParams.setMargins(0, dp(6), 0, 0);
        root.addView(gear, gearParams);

        setContentView(root);
        updateImportPanelVisibility();
    }

    // Called from the game thread (JNI) when the game opens its on-screen keyboard (player name). The game waits for nativeOskResult.
    static void showTextDialog(final String title, final String initial, final int cap) {
        final MainActivity a = instance;
        if (a == null) { nativeOskResult(initial, true); return; }
        a.runOnUiThread(() -> {
            final android.widget.EditText input = new android.widget.EditText(a);
            input.setSingleLine(true);
            input.setText(initial);
            input.setSelection(input.getText().length());
            // the game stores one byte per character: plain ASCII only, at most `cap` characters
            android.text.InputFilter ascii = (src, st, en, d, ds, de) -> {
                StringBuilder sb = new StringBuilder();
                for (int i = st; i < en; i++) { char c = src.charAt(i); if (c >= 32 && c < 127) sb.append(c); }
                return sb.length() == en - st ? null : sb.toString();
            };
            input.setFilters(new android.text.InputFilter[] { ascii, new android.text.InputFilter.LengthFilter(Math.max(1, cap)) });
            final boolean[] answered = { false };
            AlertDialog dlg = new AlertDialog.Builder(a).setTitle(title).setView(input).setCancelable(false)
                    .setPositiveButton("Aceptar", (d, w) -> {
                        answered[0] = true;
                        String t = input.getText().toString().trim();
                        nativeOskResult(t.isEmpty() ? initial : t, true);
                    })
                    .setNegativeButton("Cancelar", (d, w) -> { answered[0] = true; nativeOskResult("", false); })
                    .create();
            dlg.setOnDismissListener(d -> { if (!answered[0]) nativeOskResult("", false); });
            dlg.show();
        });
    }

    private void showMainMenu() {
        final android.content.SharedPreferences prefs = getSharedPreferences("dragonlr", MODE_PRIVATE);
        final boolean vulkan = "vulkan".equals(prefs.getString("presenter", "gles"));
        String[] items = {
                "Renderizador: " + (vulkan ? "Vulkan (experimental)" : "OpenGL ES") + "  \u2192 cambiar",
                "Guardar log", "Importar ISO", "Borrar datos", "Cerrar el juego"};
        new AlertDialog.Builder(this).setTitle("DragonLR").setItems(items, (d, which) -> {
            if (which == 0) {
                prefs.edit().putString("presenter", vulkan ? "gles" : "vulkan").apply();
                AppLog.log("settings", "presenter -> " + (vulkan ? "gles" : "vulkan"));
                Toast.makeText(this, "Renderizador cambiado. Se cierra la app: vuelve a abrirla.", Toast.LENGTH_LONG).show();
                finish();
            } else if (which == 1) saveLogCopy();
            else if (which == 2) chooseIso();
            else if (which == 3) confirmDeleteData();
            else finish();
        }).setNegativeButton("Cancelar", null).show();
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
        if (ImportService.running) return;
        nativeStopEngine();
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        startActivityForResult(intent, REQUEST_ISO);
    }

    private void startIsoImport(Uri isoUri) {
        File appRoot = new File(getFilesDir(), "DragonLR");
        if (ImportService.running) return;
        if (appRoot.getUsableSpace() < NEEDED_FREE_BYTES) {
            showImportError("Espacio insuficiente",
                    String.format("Hacen falta unos %d GB libres y hay %.1f GB.", NEEDED_FREE_BYTES >> 30, appRoot.getUsableSpace() / 1073741824.0));
            return;
        }
        try { getContentResolver().takePersistableUriPermission(isoUri, Intent.FLAG_GRANT_READ_URI_PERMISSION); } catch (Exception ignored) { }
        try { new File(appRoot, ".import-in-progress").createNewFile(); } catch (IOException ignored) { }
        AppLog.log("import", "requested, ISO " + isoUri);
        rendererStatus.setText("Preparando la importación…");
        Intent svc = new Intent(this, ImportService.class).setData(isoUri).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        ImportService.finished = false;
        startForegroundService(svc);
        pollImport();
    }

    private void pollImport() {
        handler.removeCallbacks(importPoll);
        handler.postDelayed(importPoll, 400);
    }

    private final Runnable importPoll = new Runnable() {
        @Override public void run() {
            if (ImportService.running) {
                rendererStatus.setText(ImportService.statusLine());
                handler.postDelayed(this, 500);
            } else if (ImportService.finished) {
                ImportService.finished = false;
                finishIsoImport(ImportService.ok, ImportService.stage, ImportService.message);
            }
        }
    };

    private void finishIsoImport(boolean ok, String stage, String message) {
        updateImportPanelVisibility();
        if (ok) {
            rendererStatus.setText("Datos listos. Iniciando DragonLR…");
            if (surfaceReady) { nativeStopEngine(); nativeStartEngine(); }
            refreshRendererInfo();
        } else {
            rendererStatus.setText("La importación falló en «" + stage + "». Pulsa «Importar ISO» para reintentar (tu ISO no se modifica).");
            showImportError("Error al importar (" + stage + ")", message);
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

    @Override protected void onResume() {
        super.onResume();
        if (ImportService.running || ImportService.finished) pollImport();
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
        // The recompiled game cannot be started a second time inside the same process, so leaving the app ends the process
        // (unless the importer is still running in its foreground service).
        if (isFinishing() && !ImportService.running) android.os.Process.killProcess(android.os.Process.myPid());
    }

    private int dp(float value) {
        return (int)(value * getResources().getDisplayMetrics().density + 0.5f);
    }

    // On-screen PSP controls: D-pad above an analog nub on the left (like the console), face buttons on the right, visible L/R.
    // The nub is proportional (not digital) and keeps its finger even when it slides out of the circle; buttons can be slid between.
    private static final class TouchControlsView extends View {
        private static final int SELECT=0x0001, START=0x0008, UP=0x0010, RIGHT=0x0020,
                DOWN=0x0040, LEFT=0x0080, L=0x0100, R=0x0200,
                TRIANGLE=0x1000, CIRCLE=0x2000, CROSS=0x4000, SQUARE=0x8000;
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final android.graphics.RectF rectL = new android.graphics.RectF(), rectR = new android.graphics.RectF(),
                rectSelect = new android.graphics.RectF(), rectStart = new android.graphics.RectF();
        private final android.graphics.Path path = new android.graphics.Path();
        private float s, stickCx, stickCy, stickR, dpadCx, dpadCy, dpadR, faceCx, faceCy, faceD, faceR;
        private int stickPointer = -1;
        private float stickVx, stickVy;
        private int shown, lastSent;

        TouchControlsView(Context context) { super(context); setHapticFeedbackEnabled(true); }

        @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
            s = Math.min(w, h);
            stickCx = 0.25f*s; stickCy = h-0.20f*s; stickR = 0.15f*s;
            dpadCx = 0.25f*s; dpadCy = h-0.58f*s; dpadR = 0.14f*s;
            faceCx = w-0.26f*s; faceCy = h-0.38f*s; faceD = 0.115f*s; faceR = 0.078f*s;
            rectL.set(0.03f*s, 0.03f*s, 0.29f*s, 0.15f*s);
            rectR.set(w-0.29f*s, 0.03f*s, w-0.03f*s, 0.15f*s);
            rectSelect.set(w/2f-0.19f*s, h-0.11f*s, w/2f-0.03f*s, h-0.03f*s);
            rectStart.set(w/2f+0.03f*s, h-0.11f*s, w/2f+0.19f*s, h-0.03f*s);
        }

        private void fill(Canvas c, boolean on, int color) {
            paint.setStyle(Paint.Style.FILL);
            paint.setColor((on ? 0xB0 : 0x48) << 24 | (color & 0xFFFFFF));
        }

        @Override protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            if (s <= 0) return;
            // D-pad: plus shape
            float a = dpadR*0.36f;
            for (int k = 0; k < 4; k++) {
                int m = k==0?UP:k==1?RIGHT:k==2?DOWN:LEFT;
                fill(canvas, (shown & m)!=0, 0xFFFFFF);
                float x0=dpadCx-a, x1=dpadCx+a, y0=dpadCy-a, y1=dpadCy+a;
                if (k==0) y0=dpadCy-dpadR; else if (k==1) x1=dpadCx+dpadR; else if (k==2) y1=dpadCy+dpadR; else x0=dpadCx-dpadR;
                canvas.drawRoundRect(x0, y0, x1, y1, a*0.5f, a*0.5f, paint);
            }
            // analog nub
            fill(canvas, stickPointer>=0, 0xFFFFFF);
            paint.setAlpha(0x30);
            canvas.drawCircle(stickCx, stickCy, stickR, paint);
            fill(canvas, stickPointer>=0, 0xFFFFFF);
            canvas.drawCircle(stickCx+stickVx*stickR*0.8f, stickCy+stickVy*stickR*0.8f, stickR*0.45f, paint);
            // face buttons with PSP symbols
            face(canvas, faceCx, faceCy-faceD, TRIANGLE, 0x4CD964, 0);
            face(canvas, faceCx+faceD, faceCy, CIRCLE, 0xFF5A5A, 1);
            face(canvas, faceCx, faceCy+faceD, CROSS, 0x5AA0FF, 2);
            face(canvas, faceCx-faceD, faceCy, SQUARE, 0xFF8FD0, 3);
            // shoulders and system buttons
            pill(canvas, rectL, (shown&L)!=0, "L");
            pill(canvas, rectR, (shown&R)!=0, "R");
            pill(canvas, rectSelect, (shown&SELECT)!=0, "SELECT");
            pill(canvas, rectStart, (shown&START)!=0, "START");
        }

        private void pill(Canvas c, android.graphics.RectF r, boolean on, String label) {
            fill(c, on, 0xFFFFFF);
            c.drawRoundRect(r, r.height()*0.5f, r.height()*0.5f, paint);
            paint.setColor(0xDDFFFFFF);
            paint.setTextAlign(Paint.Align.CENTER);
            paint.setTextSize(r.height()*0.46f);
            paint.setTypeface(Typeface.DEFAULT_BOLD);
            c.drawText(label, r.centerX(), r.centerY()+paint.getTextSize()*0.35f, paint);
        }

        private void face(Canvas c, float x, float y, int mask, int color, int shape) {
            boolean on = (shown & mask) != 0;
            fill(c, on, 0xFFFFFF);
            c.drawCircle(x, y, faceR, paint);
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(faceR*0.16f);
            paint.setColor(0xFF000000 | color);
            float q = faceR*0.46f;
            if (shape==0) { path.reset(); path.moveTo(x, y-q); path.lineTo(x+q*1.05f, y+q*0.8f); path.lineTo(x-q*1.05f, y+q*0.8f); path.close(); c.drawPath(path, paint); }
            else if (shape==1) c.drawCircle(x, y, q, paint);
            else if (shape==2) { c.drawLine(x-q, y-q, x+q, y+q, paint); c.drawLine(x-q, y+q, x+q, y-q, paint); }
            else c.drawRect(x-q, y-q, x+q, y+q, paint);
            paint.setStyle(Paint.Style.FILL);
        }

        private int hitDpad(float x, float y) {
            float dx=x-dpadCx, dy=y-dpadCy, d=(float)Math.hypot(dx, dy);
            if (d > dpadR*1.25f || d < dpadR*0.12f) return 0;
            int m = 0;
            if (Math.abs(dx) > d*0.38f) m |= dx<0 ? LEFT : RIGHT;
            if (Math.abs(dy) > d*0.38f) m |= dy<0 ? UP : DOWN;
            return m;
        }

        private int hitFace(float x, float y) {
            float[][] c = {{faceCx, faceCy-faceD}, {faceCx+faceD, faceCy}, {faceCx, faceCy+faceD}, {faceCx-faceD, faceCy}};
            int[] masks = {TRIANGLE, CIRCLE, CROSS, SQUARE};
            int m = 0;
            float lim = faceR*1.05f;   // between two neighbours both are pressed (combos like circle+cross)
            for (int k = 0; k < 4; k++) if (Math.hypot(x-c[k][0], y-c[k][1]) < lim) m |= masks[k];
            return m;
        }

        @Override public boolean onTouchEvent(MotionEvent e) {
            int action = e.getActionMasked();
            if (action==MotionEvent.ACTION_CANCEL || action==MotionEvent.ACTION_UP) {
                stickPointer = -1; stickVx = stickVy = 0; shown = 0; lastSent = 0;
                nativeSetTouchState(0, 128, 128);
                invalidate();
                return true;
            }
            if (action==MotionEvent.ACTION_DOWN || action==MotionEvent.ACTION_POINTER_DOWN) {
                int i = e.getActionIndex();
                if (stickPointer < 0 && Math.hypot(e.getX(i)-stickCx, e.getY(i)-stickCy) < stickR*1.5f) stickPointer = e.getPointerId(i);
            }
            int skip = -1;
            if (action==MotionEvent.ACTION_POINTER_UP) {
                skip = e.getActionIndex();
                if (e.getPointerId(skip) == stickPointer) { stickPointer = -1; stickVx = stickVy = 0; }
            }
            int buttons = 0, sx = 128, sy = 128;
            for (int i = 0; i < e.getPointerCount(); i++) {
                if (i == skip) continue;
                float x = e.getX(i), y = e.getY(i);
                if (e.getPointerId(i) == stickPointer) {
                    float dx = (x-stickCx)/stickR, dy = (y-stickCy)/stickR, d = (float)Math.hypot(dx, dy);
                    if (d > 1f) { dx /= d; dy /= d; d = 1f; }
                    stickVx = dx; stickVy = dy;
                    if (d > 0.14f) { sx = 128+Math.round(dx*127f); sy = 128+Math.round(dy*127f); }
                    continue;
                }
                buttons |= hitDpad(x, y) | hitFace(x, y);
                if (rectL.contains(x, y)) buttons |= L;
                if (rectR.contains(x, y)) buttons |= R;
                if (rectSelect.contains(x, y)) buttons |= SELECT;
                if (rectStart.contains(x, y)) buttons |= START;
            }
            if ((buttons & ~lastSent) != 0) performHapticFeedback(android.view.HapticFeedbackConstants.VIRTUAL_KEY);
            lastSent = buttons;
            shown = buttons;
            nativeSetTouchState(buttons, sx, sy);
            invalidate();
            return true;
        }
    }
}
