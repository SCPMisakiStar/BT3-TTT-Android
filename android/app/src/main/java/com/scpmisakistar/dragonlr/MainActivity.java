package com.scpmisakistar.dragonlr;

import android.app.Activity;
import android.content.Context;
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

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import android.widget.FrameLayout;
import android.widget.TextView;

public final class MainActivity extends Activity {
    static { System.loadLibrary("dragonlr_android"); }

    private SurfaceView surfaceView;
    private TextView rendererStatus;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private boolean surfaceReady;
    private int gamepadButtons;
    private int gamepadAxisButtons;
    private int gamepadX = 128;
    private int gamepadY = 128;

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
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        nativeSetAppDataDir(getFilesDir().getAbsolutePath());
        copyBundledSupportAssets();
        FrameLayout root = new FrameLayout(this);

        surfaceView = new SurfaceView(this);
        surfaceView.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override public void surfaceCreated(SurfaceHolder holder) {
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
        setContentView(root);
    }

    private void copyBundledSupportAssets() {
        File appRoot = new File(getFilesDir(), "DragonLR");
        File marker = new File(appRoot, ".support-assets-v1");
        if (marker.exists()) return;
        try {
            copyAssetTree("games/ttt", new File(appRoot, "games/ttt"));
            if (!appRoot.exists() && !appRoot.mkdirs())
                throw new IOException("No se pudo crear el directorio privado de DragonLR");
            if (!marker.createNewFile() && !marker.exists())
                throw new IOException("No se pudo crear el marcador de recursos");
        } catch (IOException error) {
            Log.e("DragonLR", "No se pudieron copiar los recursos de soporte", error);
        }
    }

    private void copyAssetTree(String assetPath, File destination) throws IOException {
        String[] children = getAssets().list(assetPath);
        if (children != null && children.length > 0) {
            if (!destination.exists() && !destination.mkdirs())
                throw new IOException("No se pudo crear " + destination);
            for (String child : children)
                copyAssetTree(assetPath + "/" + child, new File(destination, child));
            return;
        }

        if (destination.exists()) return;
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

    private void refreshRendererInfo() {
        handler.postDelayed(() -> {
            if (surfaceReady && rendererStatus != null)
                rendererStatus.setText(nativeGetRendererInfo());
        }, 500);
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.isFromSource(InputDevice.SOURCE_GAMEPAD) ||
                event.isFromSource(InputDevice.SOURCE_JOYSTICK)) {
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
            gamepadX = axisToByte(x);
            gamepadY = axisToByte(y);
            gamepadAxisButtons = 0;
            if (hatX < -0.5f) gamepadAxisButtons |= 0x0080;
            if (hatX > 0.5f) gamepadAxisButtons |= 0x0020;
            if (hatY < -0.5f) gamepadAxisButtons |= 0x0010;
            if (hatY > 0.5f) gamepadAxisButtons |= 0x0040;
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
            case KeyEvent.KEYCODE_BUTTON_L1: return 0x0100;
            case KeyEvent.KEYCODE_BUTTON_R1: return 0x0200;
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

    @Override protected void onDestroy() {
        nativeStopPlatformDemo();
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
            paint.setColor(0x553FFFFFF);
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
