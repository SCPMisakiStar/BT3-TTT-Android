package com.scpmisakistar.dragonlr;

import android.app.Activity;
import android.graphics.Color;
import android.graphics.Typeface;
import android.opengl.GLSurfaceView;
import android.os.Bundle;
import android.view.Gravity;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.TextView;

import java.util.Locale;

public final class MainActivity extends Activity {
    static {
        System.loadLibrary("dragonlr_android");
    }

    private GLSurfaceView glSurfaceView;
    private TextView rendererStatus;

    private static native void nativeOnSurfaceCreated();
    private static native void nativeOnSurfaceChanged(int width, int height);
    private static native void nativeRender();
    private static native String nativeGetRendererInfo();

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

        FrameLayout root = new FrameLayout(this);

        glSurfaceView = new GLSurfaceView(this);
        glSurfaceView.setEGLContextClientVersion(3);
        glSurfaceView.setRenderer(new GLSurfaceView.Renderer() {
            @Override
            public void onSurfaceCreated(javax.microedition.khronos.opengles.GL10 gl,
                                         javax.microedition.khronos.egl.EGLConfig config) {
                nativeOnSurfaceCreated();
                final String info = nativeGetRendererInfo();
                runOnUiThread(() -> rendererStatus.setText(info));
            }

            @Override
            public void onSurfaceChanged(javax.microedition.khronos.opengles.GL10 gl,
                                         javax.microedition.khronos.egl.EGLConfig config,
                                         int width, int height) {
                nativeOnSurfaceChanged(width, height);
            }

            @Override
            public void onDrawFrame(javax.microedition.khronos.opengles.GL10 gl) {
                nativeRender();
            }
        });
        glSurfaceView.setRenderMode(GLSurfaceView.RENDERMODE_CONTINUOUSLY);
        root.addView(glSurfaceView, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));

        rendererStatus = new TextView(this);
        rendererStatus.setText("DragonLR · inicializando OpenGL ES 3.0…");
        rendererStatus.setTextColor(Color.WHITE);
        rendererStatus.setTextSize(14);
        rendererStatus.setTypeface(Typeface.MONOSPACE);
        rendererStatus.setGravity(Gravity.START);
        rendererStatus.setPadding(dp(12), dp(10), dp(12), dp(10));
        rendererStatus.setBackgroundColor(0xB0202633);

        FrameLayout.LayoutParams statusParams = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.TOP | Gravity.START);
        int margin = dp(12);
        statusParams.setMargins(margin, margin, margin, 0);
        root.addView(rendererStatus, statusParams);

        setContentView(root);
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (glSurfaceView != null) {
            glSurfaceView.onResume();
        }
    }

    @Override
    protected void onPause() {
        if (glSurfaceView != null) {
            glSurfaceView.onPause();
        }
        super.onPause();
    }

    private int dp(float value) {
        return (int) (value * getResources().getDisplayMetrics().density + 0.5f);
    }
}
