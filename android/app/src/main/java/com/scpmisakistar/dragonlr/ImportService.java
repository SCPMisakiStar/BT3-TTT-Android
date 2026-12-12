package com.scpmisakistar.dragonlr;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.net.Uri;
import android.os.IBinder;
import android.os.ParcelFileDescriptor;
import android.os.PowerManager;
import android.system.Os;
import android.system.OsConstants;

import com.chaquo.python.PyObject;
import com.chaquo.python.Python;
import com.chaquo.python.android.AndroidPlatform;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Map;

/** Runs the ISO import in a foreground service so it survives the activity being closed, recreated or sent to the background. */
public final class ImportService extends Service {
    public interface ImportProgress { void onProgress(String stage, int index, int count, double fraction, String text); }

    // state read by the activity (polled)
    static volatile boolean running, finished, ok;
    static volatile String stage = "", text = "", message = "";
    static volatile int index, count;
    static volatile double fraction = -1;

    static String statusLine() {
        String pct = fraction >= 0 ? String.format(" %d%%", Math.round(fraction * 100)) : "";
        return String.format("Importando (%d/%d) %s%s\n%s", index, count, stage, pct, text);
    }

    @Override public IBinder onBind(Intent intent) { return null; }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent == null || intent.getData() == null || running) return START_NOT_STICKY;
        NotificationManager nm = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
        nm.createNotificationChannel(new NotificationChannel("import", "Importación de DragonLR", NotificationManager.IMPORTANCE_LOW));
        Notification n = new Notification.Builder(this, "import").setContentTitle("DragonLR: importando la ISO")
                .setContentText("Prepara el juego en tu dispositivo").setSmallIcon(android.R.drawable.stat_sys_download).setOngoing(true).build();
        startForeground(1, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
        running = true; finished = false; ok = false; message = ""; stage = "iso"; text = "Preparando…"; fraction = 0; index = 1; count = 4;
        final Uri iso = intent.getData();
        new Thread(() -> run(iso), "dragonlr-import").start();
        return START_NOT_STICKY;
    }

    private void run(Uri isoUri) {
        File appRoot = new File(getFilesDir(), "DragonLR");
        PowerManager.WakeLock lock = null;
        ParcelFileDescriptor pfd = null;
        File copy = null;
        boolean good = false; String msg = "", st = "app";
        try {
            lock = ((PowerManager) getSystemService(Context.POWER_SERVICE)).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "dragonlr:import");
            lock.acquire(3 * 60 * 60 * 1000L);
            AppLog.log("import", "service start, ISO " + isoUri + ", free " + (appRoot.getUsableSpace() >> 20) + " MB");
            pfd = getContentResolver().openFileDescriptor(isoUri, "r");
            if (pfd == null) throw new IOException("No se pudo abrir la ISO seleccionada");
            String isoPath = "/proc/self/fd/" + pfd.getFd();
            try { Os.lseek(pfd.getFileDescriptor(), 0, OsConstants.SEEK_END); Os.lseek(pfd.getFileDescriptor(), 0, OsConstants.SEEK_SET); }
            catch (Exception notSeekable) {   // cloud/streamed provider: a private temporary copy is needed
                copy = new File(getCacheDir(), "import.iso");
                try (InputStream in = getContentResolver().openInputStream(isoUri); FileOutputStream out = new FileOutputStream(copy)) {
                    byte[] buf = new byte[1 << 16]; int k;
                    while ((k = in.read(buf)) > 0) out.write(buf, 0, k);
                }
                isoPath = copy.getAbsolutePath();
            }
            String ebootPath = "";
            File eboot = new File(appRoot, "private/EBOOT.elf");
            try (InputStream in = getAssets().open("private/EBOOT.elf")) {   // private builds carry the owner's decrypted EBOOT
                eboot.getParentFile().mkdirs();
                try (FileOutputStream out = new FileOutputStream(eboot)) { byte[] buf = new byte[1 << 16]; int k; while ((k = in.read(buf)) > 0) out.write(buf, 0, k); }
                ebootPath = eboot.getAbsolutePath();
            } catch (IOException none) { /* public builds have none */ }

            System.loadLibrary("at3conv");   // the importer calls this ATRAC3 decoder through ctypes (no compiler on Android)
            Os.setenv("TTT_AT3_LIB", "libat3conv.so", true);
            if (!Python.isStarted()) Python.start(new AndroidPlatform(this));
            final ImportProgress cb = (s, i, c, f, t) -> {
                stage = s; index = i; count = c; fraction = f; text = t == null ? "" : t;
                AppLog.log("import/" + s, (f >= 0 ? Math.round(f * 100) + "% " : "") + t);
            };
            PyObject entry = Python.getInstance().getModule("dragonlr_entry");
            Map<PyObject, PyObject> result = entry.callAttr("run", isoPath, appRoot.getAbsolutePath(), ebootPath, cb).asMap();
            for (Map.Entry<PyObject, PyObject> e : result.entrySet()) {
                String k = e.getKey().toString();
                if (k.equals("ok")) good = e.getValue().toBoolean();
                else if (k.equals("message")) msg = e.getValue().toString();
                else if (k.equals("stage")) st = e.getValue().toString();
                else AppLog.log("import/result", k + " = " + e.getValue());
            }
        } catch (Throwable error) {
            AppLog.error("import", "exception", error);
            msg = String.valueOf(error.getMessage() != null ? error.getMessage() : error);
        } finally {
            try { if (pfd != null) pfd.close(); } catch (IOException ignored) { }
            if (copy != null) copy.delete();
            if (lock != null && lock.isHeld()) lock.release();
        }
        AppLog.log("import", good ? "OK" : "FAILED at " + st + ": " + msg);
        if (good) new File(appRoot, ".import-in-progress").delete();
        message = msg; stage = st; ok = good; finished = true; running = false;
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
    }
}
