package com.scpmisakistar.dragonlr;

import android.content.Context;
import android.os.Build;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.PrintWriter;
import java.io.StringWriter;
import java.text.SimpleDateFormat;
import java.util.Arrays;
import java.util.Date;
import java.util.Locale;

/** One plain-text log per run in the app's external files folder (Android/data/<package>/files/logs), also mirrored to logcat. */
final class AppLog {
    private static final int KEEP = 12;
    private static File file;
    private static long t0;

    static synchronized File init(Context ctx) {
        if (file != null) return file;
        File dir = ctx.getExternalFilesDir("logs");
        if (dir == null) dir = new File(ctx.getFilesDir(), "logs");
        dir.mkdirs();
        File[] old = dir.listFiles((d, n) -> n.startsWith("session_") && n.endsWith(".txt"));
        if (old != null && old.length >= KEEP) {
            Arrays.sort(old);
            for (int i = 0; i < old.length - KEEP + 1; i++) old[i].delete();
        }
        t0 = System.currentTimeMillis();
        file = new File(dir, "session_" + new SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US).format(new Date(t0)) + ".txt");
        log("log", "file " + file.getAbsolutePath());
        try {
            log("device", Build.MANUFACTURER + " " + Build.MODEL + " (" + Build.DEVICE + "), SoC " + (Build.VERSION.SDK_INT >= 31 ? Build.SOC_MODEL : "?"));
            log("device", "Android " + Build.VERSION.RELEASE + " API " + Build.VERSION.SDK_INT + ", ABI " + Arrays.toString(Build.SUPPORTED_ABIS));
            log("app", ctx.getPackageName() + " v" + ctx.getPackageManager().getPackageInfo(ctx.getPackageName(), 0).versionName);
        } catch (Exception e) { log("app", "info: " + e); }
        Runtime rt = Runtime.getRuntime();
        log("device", "cores " + rt.availableProcessors() + ", java heap max " + (rt.maxMemory() >> 20) + " MB");
        log("storage", "app files free " + (ctx.getFilesDir().getUsableSpace() >> 20) + " MB");
        final Thread.UncaughtExceptionHandler prev = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((t, e) -> {
            log("CRASH", "uncaught exception in thread " + t.getName() + "\n" + stack(e));
            if (prev != null) prev.uncaughtException(t, e);
        });
        return file;
    }

    static String path() { return file == null ? "" : file.getAbsolutePath(); }
    static File file() { return file; }

    static String stack(Throwable e) {
        StringWriter w = new StringWriter();
        e.printStackTrace(new PrintWriter(w));
        return w.toString();
    }

    static void log(String tag, String msg) {
        Log.i("DragonLR", "[" + tag + "] " + msg);
        File f = file;
        if (f == null) return;
        String line = String.format(Locale.US, "[+%8.3fs] [%s] %s\n", (System.currentTimeMillis() - t0) / 1000.0, tag, msg);
        synchronized (AppLog.class) {
            try (FileOutputStream out = new FileOutputStream(f, true)) { out.write(line.getBytes("UTF-8")); }
            catch (IOException ignored) { }
        }
    }

    static void error(String tag, String msg, Throwable e) { log(tag, msg + "\n" + stack(e)); }
}
