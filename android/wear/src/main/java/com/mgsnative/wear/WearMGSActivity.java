package com.mgsnative.wear;

import android.content.Context;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.os.Bundle;
import android.util.Log;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.ViewGroup;
import android.view.WindowManager;

import org.libsdl.app.SDLActivity;

/**
 * WearMGSActivity - Metal Gear Solid 1 on Wear OS
 *
 * Implements:
 * 1. Screen WakeLock for stealth sessions and Codec cutscenes.
 * 2. Rotary Crown navigation for Codec frequency tuning.
 * 3. Wrist Gyroscope + Arm Tilt Aiming in Toggleable First-Person Mode (Triangle).
 * 4. Minimalist Icon-Only HUD Overlay (CODEC, □, R2, ✕, △, L2) + 3-tap 2-finger START.
 */
public class WearMGSActivity extends SDLActivity
        implements SensorEventListener, WearMGSTouchOverlay.Host {

    // The screen's orientation is the app's, not SDL's: SDL asks for one that follows the game's
    // window shape (portrait for the square window it opens). A watch never rotates: portrait is
    // rotation 0 on a round or square face ("nosensor" would keep whatever rotation the lock
    // screen left). A phone plays sideways, either way up.
    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        setRequestedOrientation(fixedOrientation());
    }

    @Override
    public void setRequestedOrientation(int requestedOrientation) {
        super.setRequestedOrientation(fixedOrientation());
    }

    private int fixedOrientation() {
        return isWatchDevice() ? android.content.pm.ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
                : android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE;
    }

    private boolean isWatchDevice() {
        return getPackageManager().hasSystemFeature(android.content.pm.PackageManager.FEATURE_WATCH);
    }

    private static final String TAG = "WearMGSActivity";

    private WearMGSTouchOverlay touchOverlay;
    private SensorManager sensorManager;
    private Sensor gyroscope;
    private Sensor accelerometer;

    // Rotary Crown tracking
    private float rotaryAccum = 0f;
    private static final float ROTARY_STEP = 1.0f;

    // Gyro aim in first person: the wrist's turn rates, filtered (GyroAim).
    private final GyroAim gyroAim = new GyroAim();
    private float[] gravity = {0f, 0f, 9.8f};
    private boolean gyroEnabled = true;
    private volatile boolean mLibsLoaded = false;
    private android.os.PowerManager.WakeLock wakeLock;

    @Override
    protected String[] getLibraries() {
        return new String[] {
            "SDL3",
            "mgsnative"
        };
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        // A watch never rotates; a phone plays sideways (fixedOrientation).
        setRequestedOrientation(fixedOrientation());
        super.onCreate(savedInstanceState);
        mLibsLoaded = true;

        // Tell the native presenter whether the panel is round (Galaxy Watch 4-7, Pixel Watch)
        // or square, so the PS1 HUD corners (life bar, radar, item/weapon boxes) are pulled
        // inside the visible circle on round panels instead of being cut off.
        try {
            WearMGSTouchOverlay.nativeSetScreenRound(getResources().getConfiguration().isScreenRound());
        } catch (Throwable t) {
            Log.w(TAG, "Could not report screen shape to native", t);
        }

        // Extra: pin display rotation via WindowManager so the compositor never rotates us
        android.view.WindowManager.LayoutParams lp = getWindow().getAttributes();
        lp.screenOrientation = fixedOrientation();
        getWindow().setAttributes(lp);

        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

        android.os.PowerManager pm = (android.os.PowerManager) getSystemService(Context.POWER_SERVICE);
        if (pm != null) {
            wakeLock = pm.newWakeLock(android.os.PowerManager.SCREEN_BRIGHT_WAKE_LOCK | android.os.PowerManager.ON_AFTER_RELEASE, "WearMGS:GameLock");
        }
        if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.O_MR1) {
            setShowWhenLocked(true);
            setTurnScreenOn(true);
        }

        gyroEnabled = getSharedPreferences("mgs_controls", MODE_PRIVATE).getBoolean("gyro", true);
        sensorManager = (SensorManager) getSystemService(Context.SENSOR_SERVICE);
        if (sensorManager != null) {
            gyroscope = sensorManager.getDefaultSensor(Sensor.TYPE_GYROSCOPE);
            accelerometer = sensorManager.getDefaultSensor(Sensor.TYPE_ACCELEROMETER);
        }

        setupOverlay();

        // Lock system gestures (prevent swipe-to-minimize from the edges)
        if (android.os.Build.VERSION.SDK_INT >= 33) {
            // The same for the predictive back gesture (Android 13 and later).
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                    android.window.OnBackInvokedDispatcher.PRIORITY_OVERLAY, () -> { });
        }
        if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.Q) {
            getWindow().getDecorView().post(() -> {
                android.view.View decor = getWindow().getDecorView();
                java.util.List<android.graphics.Rect> exclusionRects = java.util.Collections.singletonList(
                        new android.graphics.Rect(0, 0, decor.getWidth(), decor.getHeight())
                );
                decor.setSystemGestureExclusionRects(exclusionRects);
            });
        }
    }

    @Override
    public boolean onKeyDown(int keyCode, android.view.KeyEvent event) {
        if (keyCode == android.view.KeyEvent.KEYCODE_BACK) {
            // Pulse START or ignore back button so it doesn't minimize the game
            if (touchOverlay != null) {
                touchOverlay.pulseButton(WearMGSTouchOverlay.BTN_MASK_START, 200);
            }
            return true;
        }
        return super.onKeyDown(keyCode, event);
    }

    // Wear OS sends its back gesture here, not as KEYCODE_BACK, and SDL's own
    // onBackPressed finishes the activity: a thumb dragging the stick or
    // the aim from the left edge must never close the game.
    @Override
    public void onBackPressed() {
    }

    @Override
    public boolean onKeyUp(int keyCode, android.view.KeyEvent event) {
        if (keyCode == android.view.KeyEvent.KEYCODE_BACK) {
            return true;
        }
        return super.onKeyUp(keyCode, event);
    }

    private void setupOverlay() {
        touchOverlay = new WearMGSTouchOverlay(this);
        ViewGroup.LayoutParams params = new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT
        );
        addContentView(touchOverlay, params);
    }

    // ---- WearMGSTouchOverlay.Host

    @Override
    public boolean gyroEnabled() {
        return gyroEnabled;
    }

    @Override
    public void setGyroEnabled(boolean on) {
        gyroEnabled = on;
        getSharedPreferences("mgs_controls", MODE_PRIVATE).edit().putBoolean("gyro", on).apply();
        gyroAim.reset();
        if (!on && touchOverlay != null) touchOverlay.setGyroAim(false, 0, 0);
    }

    /** First person (Triangle) toggled: the aim starts from rest wherever the wrist is. */
    @Override
    public void onFpsModeToggled(boolean enabled) {
        gyroAim.reset();
        if (!enabled) {
            if (touchOverlay != null) touchOverlay.setGyroAim(false, 0, 0);
            try {
                WearMGSTouchOverlay.nativeSetFirstPersonLook(0f, 0f);
            } catch (Throwable ignored) {}
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (wakeLock != null && !wakeLock.isHeld()) {
            wakeLock.acquire(60 * 60 * 1000L);
        }
        if (sensorManager != null) {
            if (gyroscope != null) {
                sensorManager.registerListener(this, gyroscope, SensorManager.SENSOR_DELAY_GAME);
            }
            if (accelerometer != null) {
                sensorManager.registerListener(this, accelerometer, SensorManager.SENSOR_DELAY_GAME);
            }
        }
    }

    @Override
    protected void onPause() {
        super.onPause();
        if (wakeLock != null && wakeLock.isHeld()) {
            wakeLock.release();
        }
        if (sensorManager != null) {
            sensorManager.unregisterListener(this);
        }
    }

    @Override
    public boolean onGenericMotionEvent(MotionEvent event) {
        if (event.getAction() == MotionEvent.ACTION_SCROLL &&
                event.isFromSource(InputDevice.SOURCE_ROTARY_ENCODER)) {

            float axisVal = -event.getAxisValue(MotionEvent.AXIS_SCROLL);
            rotaryAccum += axisVal;

            if (Math.abs(rotaryAccum) >= ROTARY_STEP) {
                int direction = rotaryAccum > 0 ? 1 : -1;
                rotaryAccum = 0f;
                handleRotaryStep(direction);
            }
            return true;
        }
        return super.onGenericMotionEvent(event);
    }

    private void handleRotaryStep(int direction) {
        if (touchOverlay != null) {
            // Tune Codec frequency or cycle menu items with rotary crown
            touchOverlay.pulseButton(direction > 0 ? WearMGSTouchOverlay.BTN_MASK_RIGHT : WearMGSTouchOverlay.BTN_MASK_LEFT, 90);
        }
        Log.d(TAG, "Rotary Step: " + direction);
    }

    @Override
    public void onSensorChanged(SensorEvent event) {
        if (!mLibsLoaded || touchOverlay == null) return;
        if (event.sensor.getType() == Sensor.TYPE_ACCELEROMETER) {
            // Gravity, slowly: the accelerometer also reads every shake.
            for (int i = 0; i < 3; i++) gravity[i] += (event.values[i] - gravity[i]) * 0.1f;
            return;
        }
        if (event.sensor.getType() != Sensor.TYPE_GYROSCOPE) return;
        // Only first person aims, and only with gyro aim on: the gyroscope never moves Snake.
        if (!gyroEnabled || !touchOverlay.isFpsModeToggled()) {
            gyroAim.reset();
            return;
        }
        int[] stick = gyroAim.update(event.values, gravity, event.timestamp);
        if (stick == null) return;
        touchOverlay.setGyroAim(stick[0] != 0 || stick[1] != 0, stick[0], stick[1]);
    }

    @Override
    public void onAccuracyChanged(Sensor sensor, int accuracy) {
        // No-op
    }
}
