package com.mgsnative.wear;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.os.Handler;
import android.os.Looper;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.view.MotionEvent;
import android.view.View;

import java.util.HashMap;
import java.util.Locale;
import java.util.Map;

/**
 * Metal Gear Solid 1 touch controls, for a watch (round or square face) and for a phone held
 * sideways. Drawn the same way as Portable Ops' on-screen controls: no disc behind a button, only
 * a faint ring, the icon of what the button does in the game now and the PlayStation symbol small
 * at its corner.
 *
 * <p>Watch layout, around the bezel: SELECT (Codec) and START at the top, L (items) and R (weapons)
 * at the upper corners, Square, Circle and Cross down the right edge, Triangle (first person) at
 * the bottom. Phone layout: the PlayStation diamond at the bottom right, L and R at the top
 * corners, SELECT and START at the top centre.
 *
 * <p>The left of the screen is a floating stick: it appears where the thumb lands and stays there
 * while the thumb is down; lifted and put down again, it appears under the thumb anew.
 *
 * <p>Icons follow the game: Square is a fist bare-handed and a pistol firing once a weapon is
 * equipped; Cross is a crouch, and a dive while Snake runs. Triangle toggles first person, where
 * the gyroscope aims (WearMGSActivity).
 *
 * <p>Menu: swipe up from the bottom rim of a watch (the handle drawn there), or the menu button on
 * a phone. Picture mode, gyro aim, START. Three quick taps with two fingers also press START.
 */
public class WearMGSTouchOverlay extends View {

    public static boolean SHOW_CONTROLS_FOR_PRINT = false;

    // JNI Native Input Hooks
    public static native void nativeSetTouchButtons(int buttons);
    public static native void nativeSetWearAnalog(boolean active, int lx, int ly);
    public static native void nativeSetFirstPersonLook(float deltaPitch, float deltaYaw);
    public static native boolean nativeIsFirstPersonActive();
    public static native boolean nativeIsInCodec();
    public static native int nativeCycleScreenMode();
    public static native int nativeGetScreenMode();
    public static native void nativeSetScreenMode(int mode);
    public static native void nativeSetScreenRound(boolean round);
    public static native boolean nativeIsGameReady();
    public static native int nativeGetGameState();
    public static native void nativeSetFirstPersonWalk(float x, float y);

    /** Activity side: the gyroscope lives there. */
    public interface Host {
        boolean gyroEnabled();
        void setGyroEnabled(boolean on);
        void onFpsModeToggled(boolean on);
    }

    // PS1 Bitmasks (Active HIGH in Java; converted to Active LOW in native C)
    public static final int BTN_MASK_SELECT   = 0x0001; // Codec
    public static final int BTN_MASK_L3       = 0x0002;
    public static final int BTN_MASK_R3       = 0x0004;
    public static final int BTN_MASK_START    = 0x0008; // Start / Pause
    public static final int BTN_MASK_UP       = 0x0010;
    public static final int BTN_MASK_RIGHT    = 0x0020;
    public static final int BTN_MASK_DOWN     = 0x0040;
    public static final int BTN_MASK_LEFT     = 0x0080;
    public static final int BTN_MASK_L2       = 0x0100; // Items Menu
    public static final int BTN_MASK_R2       = 0x0200; // Weapons Menu
    public static final int BTN_MASK_L1       = 0x0400;
    public static final int BTN_MASK_R1       = 0x0800;
    public static final int BTN_MASK_TRIANGLE = 0x1000; // 1st Person View (Toggle)
    public static final int BTN_MASK_CIRCLE   = 0x2000; // Punch / Choke / Confirm
    public static final int BTN_MASK_CROSS    = 0x4000; // Crouch / Crawl
    public static final int BTN_MASK_SQUARE   = 0x8000; // Shoot / Weapon Aim

    private static final int STATE_ARMED = 1; // MGSWEAR_STATE_ARMED
    private static final int STATE_FIRST_PERSON = 2; // MGSWEAR_STATE_FIRST_PERSON

    // Controls, in Portable Ops' order.
    private static final int C_TRIANGLE = 0, C_CIRCLE = 1, C_CROSS = 2, C_SQUARE = 3, C_L = 4, C_R = 5,
            C_START = 6, C_SELECT = 7, C_MENU = 8, C_COUNT = 9;
    private static final int[] MASKS = {BTN_MASK_TRIANGLE, BTN_MASK_CIRCLE, BTN_MASK_CROSS, BTN_MASK_SQUARE,
            BTN_MASK_L2, BTN_MASK_R2, BTN_MASK_START, BTN_MASK_SELECT, 0};
    // The PlayStation symbols' colours (Triangle, Circle, Cross, Square).
    private static final int[] SYMBOL_COLOURS = {Color.rgb(46, 213, 115), Color.rgb(255, 71, 87),
            Color.rgb(91, 134, 229), Color.rgb(243, 104, 224)};

    private final float[] cx = new float[C_COUNT];
    private final float[] cy = new float[C_COUNT];
    private final float[] cr = new float[C_COUNT];
    private boolean round = true;       // a watch face (round or square): the bezel layout
    private float stickReach;           // the stick's reach from where the thumb landed
    private float stickSplit;           // x: fingers landing left of it are for the stick
    private float swipeFrom, swipeHalf, swipePull; // the menu swipe from the bottom rim

    private final Paint ring = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint icon = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private final RectF rowRect = new RectF();
    private final Handler handler = new Handler(Looper.getMainLooper());
    private Vibrator vibrator;
    private final SharedPreferences prefs;
    private Host host;

    private int touchButtons = 0;
    private int pulseButtons = 0;
    private boolean fpsModeToggled = false;
    private final Map<Integer, Integer> pointerButtons = new HashMap<>();
    private final Map<Integer, float[]> swipes = new HashMap<>(); // pointer -> start x, y

    // Floating stick
    private boolean analogActive = false;
    private float analogOriginX, analogOriginY;
    private float analogCurrentX, analogCurrentY;
    private float analogAmount;          // 0..1, how far it is pushed
    private int analogPointerId = -1;

    // First person: a drag on the right of the screen looks around, as a phone shooter does. The
    // drag's speed becomes the look stick (the same pulsed response as the gyro aim).
    private int lookPointerId = -1;
    private float lookX, lookY;
    private long lookNs;
    private final float[] lookPulse = new float[2];
    private static final int LOOK_PULSE = 80;
    private static final float WALK_DEAD = 0.15f;
    private final Runnable lookStop = () -> {
        if (lookPointerId >= 0 && (!analogActive || fpsModeToggled)) setTouchLook(0f, 0f);
    };

    // Gyro aiming analog values when in FPS mode
    private boolean gyroAimActive = false;
    private int gyroAimLX = 0;
    private int gyroAimLY = 0;

    // Game state for the icons, read from the game's RAM a few times a second.
    private int gameState = 0;
    private long fpsToggledAt;
    private int firstPersonLostPolls;
    private final Runnable pollState = new Runnable() {
        @Override public void run() {
            int state = 0;
            try { state = nativeGetGameState(); } catch (Throwable ignored) {}
            if (state != gameState) { gameState = state; invalidate(); }
            // The game can leave the first-person view on its own (a scripted
            // scene, a hit). Follow it, so the stick moves Snake again instead
            // of walking a view that is no longer up.
            boolean waiting = fpsModeToggled && (touchButtons & BTN_MASK_SQUARE) == 0
                    && android.os.SystemClock.uptimeMillis() - fpsToggledAt > 1000;
            if (waiting && (state & STATE_FIRST_PERSON) == 0) {
                if (++firstPersonLostPolls >= 3) {
                    firstPersonLostPolls = 0;
                    toggleFirstPerson();
                }
            } else {
                firstPersonLostPolls = 0;
            }
            handler.postDelayed(this, 200);
        }
    };

    // Menu
    private boolean menuOpen;
    private boolean menuDownSeen;

    // 2-finger multi-tap detection (3 taps with 2 fingers = START)
    private int twoFingerTapCount = 0;
    private long lastTwoFingerTapTime = 0;
    private boolean twoFingerDownActive = false;
    private long twoFingerDownTime = 0;
    private static final long TWO_FINGER_TAP_MAX_HOLD_MS = 350;
    private static final long TWO_FINGER_MULTI_TAP_WINDOW_MS = 650;

    public WearMGSTouchOverlay(Context context) {
        super(context);
        prefs = context.getSharedPreferences("mgs_controls", Context.MODE_PRIVATE);
        if (context instanceof Host) host = (Host) context;
        setWillNotDraw(false);
        vibrator = (Vibrator) context.getSystemService(Context.VIBRATOR_SERVICE);
        ring.setStyle(Paint.Style.STROKE);
        icon.setStyle(Paint.Style.STROKE);
        icon.setStrokeCap(Paint.Cap.ROUND);
        icon.setStrokeJoin(Paint.Join.ROUND);
        text.setTextAlign(Paint.Align.CENTER);
        text.setFakeBoldText(true);
        fill.setStyle(Paint.Style.FILL);
        try { nativeSetScreenMode(prefs.getInt("screen_mode", 0)); } catch (Throwable ignored) {}
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        handler.post(pollState);
    }

    @Override
    protected void onDetachedFromWindow() {
        handler.removeCallbacks(pollState);
        super.onDetachedFromWindow();
    }

    public boolean isFpsModeToggled() {
        return fpsModeToggled;
    }

    public void setGyroAim(boolean active, int lx, int ly) {
        if (!fpsModeToggled) {
            this.gyroAimActive = false;
            this.gyroAimLX = 0;
            this.gyroAimLY = 0;
            if (!analogActive) updateAnalogOutput(false, 0, 0);
            return;
        }
        this.gyroAimActive = active;
        this.gyroAimLX = lx;
        this.gyroAimLY = ly;
        if ((!analogActive || fpsModeToggled) && lookPointerId < 0) updateAnalogOutput(active, lx, ly);
    }

    private void performHaptic(int effectType) {
        if (vibrator != null && vibrator.hasVibrator()) {
            try {
                if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.Q) {
                    vibrator.vibrate(VibrationEffect.createPredefined(effectType));
                } else {
                    vibrator.vibrate(18);
                }
            } catch (Exception ignored) {}
        }
    }

    public void pulseButton(final int mask, long durationMs) {
        pulseButtons |= mask;
        syncNativeButtons();
        invalidate();
        handler.postDelayed(() -> {
            pulseButtons &= ~mask;
            syncNativeButtons();
            invalidate();
        }, durationMs);
    }

    // ------------------------------------------------------------------ layout

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        layoutControls(w, h);
    }

    /** False while the native side prepares the game from the player's disc. */
    private static boolean gameReady() {
        try {
            return nativeIsGameReady();
        } catch (UnsatisfiedLinkError e) {
            return false;
        }
    }

    private void place(int c, float x, float y, float r) { cx[c] = x; cy[c] = y; cr[c] = r; }

    private void layoutControls(float w, float h) {
        round = Math.max(w, h) / Math.max(1f, Math.min(w, h)) < 1.2f;
        if (round) {
            float mx = w / 2f, my = h / 2f, r = Math.min(mx, my);
            float face = r * 0.135f, shoulder = face * 0.9f, small = face * 0.72f;
            place(C_SQUARE, mx + 0.78f * r, my - 0.21f * r, face);
            place(C_CIRCLE, mx + 0.80f * r, my + 0.17f * r, face);
            place(C_CROSS, mx + 0.57f * r, my + 0.55f * r, face);
            place(C_TRIANGLE, mx, my + 0.70f * r, face);
            place(C_L, mx - 0.58f * r, my - 0.58f * r, shoulder);
            place(C_R, mx + 0.58f * r, my - 0.58f * r, shoulder);
            place(C_SELECT, mx - 0.20f * r, my - 0.80f * r, small);
            place(C_START, mx + 0.20f * r, my - 0.80f * r, small);
            place(C_MENU, -1e6f, -1e6f, 0f);  // the swipe opens the menu
            stickReach = 0.30f * r;
            stickSplit = mx + 0.05f * r;
            swipeFrom = my + 0.87f * r;
            swipeHalf = 0.45f * r;
            swipePull = 0.25f * r;
        } else {
            // A phone held sideways: the short side is what the thumbs span.
            float unit = Math.min(h, w * 9f / 16f);
            float face = unit * 0.075f, spread = face * 1.55f, margin = Math.min(w, h) * 0.02f;
            float right = w - margin, top = margin, left = margin, bottom = h - margin;
            float dx = right - spread - face * 1.3f, dy = bottom - spread - face * 1.3f;
            place(C_TRIANGLE, dx, dy - spread, face);
            place(C_CIRCLE, dx + spread, dy, face);
            place(C_CROSS, dx, dy + spread, face);
            place(C_SQUARE, dx - spread, dy, face);
            float shoulder = face * 0.95f, small = face * 0.6f;
            // A little down from the corners, where the game's HUD sits.
            float shoulderY = top + shoulder * 1.4f + unit * 0.2f;
            place(C_L, left + shoulder * 1.6f, shoulderY, shoulder);
            place(C_R, right - shoulder * 1.6f, shoulderY, shoulder);
            place(C_SELECT, w / 2f - small * 3f, top + small * 1.6f, small);
            place(C_MENU, w / 2f, top + small * 1.6f, small);
            place(C_START, w / 2f + small * 3f, top + small * 1.6f, small);
            stickReach = unit * 0.13f;
            stickSplit = left + (right - left) * 0.45f;
            swipeFrom = 0f;
        }
    }

    private int controlAt(float x, float y, boolean faceOnly) {
        int best = -1;
        float bestDistance = 0f;
        int last = faceOnly ? C_SQUARE : C_COUNT - 1;
        for (int c = 0; c <= last; c++) {
            if (cr[c] <= 0f) continue;
            float d = (float) Math.hypot(x - cx[c], y - cy[c]) / cr[c];
            if (d > 1.35f) continue;  // a thumb is wider than its aim
            if (best < 0 || d < bestDistance) { best = c; bestDistance = d; }
        }
        return best;
    }

    // ------------------------------------------------------------------ touch

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (!gameReady()) return false; // nothing to control during "Preparando o jogo"
        // Keep Wear OS' swipe-to-dismiss away from the game.
        if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(true);

        int action = event.getActionMasked();
        int actionIndex = event.getActionIndex();
        int pointerId = event.getPointerId(actionIndex);
        int pointerCount = event.getPointerCount();
        long now = System.currentTimeMillis();

        if (menuOpen) {
            if (action == MotionEvent.ACTION_DOWN) menuDownSeen = true;
            if (action == MotionEvent.ACTION_UP && menuDownSeen) {
                menuDownSeen = false;
                menuTap(event.getX(actionIndex), event.getY(actionIndex));
            }
            return true;
        }

        // Two fingers at once: a tap with both (three in a row = START).
        if (action == MotionEvent.ACTION_POINTER_DOWN && pointerCount == 2 && pointerButtons.isEmpty()
                && !analogActive) {
            twoFingerDownActive = true;
            twoFingerDownTime = now;
            swipes.clear();
            invalidate();
            return true;
        }
        if (twoFingerDownActive) {
            if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
                twoFingerDownActive = false;
                if (now - twoFingerDownTime <= TWO_FINGER_TAP_MAX_HOLD_MS) {
                    if (now - lastTwoFingerTapTime > TWO_FINGER_MULTI_TAP_WINDOW_MS) twoFingerTapCount = 0;
                    twoFingerTapCount++;
                    lastTwoFingerTapTime = now;
                    if (twoFingerTapCount == 3) {
                        twoFingerTapCount = 0;
                        performHaptic(VibrationEffect.EFFECT_HEAVY_CLICK);
                        pulseButton(BTN_MASK_START, 220);
                    }
                }
            }
            return true;
        }

        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN:
                handleTouchDown(pointerId, event.getX(actionIndex), event.getY(actionIndex));
                break;
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < pointerCount; i++) {
                    if (handleTouchMove(event.getPointerId(i), event.getX(i), event.getY(i))) return true;
                }
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
            case MotionEvent.ACTION_CANCEL:
                handleTouchUp(pointerId);
                break;
        }
        invalidate();
        return true;
    }

    private void handleTouchDown(int pointerId, float x, float y) {
        float w = getWidth();
        // The bottom rim of a watch: a swipe up from here opens the menu.
        if (round && swipeFrom > 0f && y >= swipeFrom && Math.abs(x - w / 2f) <= swipeHalf) {
            swipes.put(pointerId, new float[]{x, y});
            return;
        }
        int c = controlAt(x, y, false);
        if (c == C_MENU) {
            openMenu();
            return;
        }
        if (c == C_TRIANGLE) {
            toggleFirstPerson();
            return;
        }
        if (c >= 0) {
            pointerButtons.put(pointerId, MASKS[c]);
            rebuildTouchButtons();
            performHaptic(c <= C_SQUARE ? VibrationEffect.EFFECT_CLICK : VibrationEffect.EFFECT_TICK);
            return;
        }
        if (fpsModeToggled && x >= stickSplit && lookPointerId < 0) {
            lookPointerId = pointerId;
            lookX = x;
            lookY = y;
            lookNs = System.nanoTime();
            lookPulse[0] = lookPulse[1] = 0f;
            return;
        }
        if (x < stickSplit && !analogActive) {
            analogActive = true;
            analogPointerId = pointerId;
            analogOriginX = analogCurrentX = x;
            analogOriginY = analogCurrentY = y;
            analogAmount = 0f;
            if (fpsModeToggled) setWalk(0f, 0f);
            else updateAnalogOutput(true, 0, 0);
        }
    }

    /** True when the move opened the menu (the event is consumed). */
    private boolean handleTouchMove(int pointerId, float x, float y) {
        float[] start = swipes.get(pointerId);
        if (start != null) {
            float up = start[1] - y;
            if (up >= swipePull && Math.abs(x - start[0]) < up) {
                swipes.remove(pointerId);
                openMenu();
                return true;
            }
            return false;
        }
        if (pointerId == lookPointerId) {
            long now = System.nanoTime();
            float seconds = Math.max(0.004f, (now - lookNs) * 1e-9f);
            float dx = x - lookX, dy = y - lookY;
            lookX = x;
            lookY = y;
            lookNs = now;
            // A drag of one screen radius a second is a full push of the look stick.
            float r = Math.min(getWidth(), getHeight()) / 2f;
            setTouchLook(dx / seconds / r, dy / seconds / r);
            handler.removeCallbacks(lookStop);
            handler.postDelayed(lookStop, 70);
            return false;
        }
        if (pointerId == analogPointerId && analogActive) {
            // The stick stays where the thumb landed; past its reach it reads fully pushed.
            float adx = x - analogOriginX, ady = y - analogOriginY;
            float dist = (float) Math.hypot(adx, ady);
            if (dist > stickReach) {
                adx = adx / dist * stickReach;
                ady = ady / dist * stickReach;
            }
            analogCurrentX = analogOriginX + adx;
            analogCurrentY = analogOriginY + ady;
            float amount = Math.min(dist / stickReach, 1f);
            if (amount >= 0.6f != analogAmount >= 0.6f) invalidate();  // Cross: crouch <-> dive
            analogAmount = amount;
            if (fpsModeToggled) {
                // In first person the stick walks; the view stays with the drag and the gyro.
                setWalk(amount < WALK_DEAD ? 0f : adx / stickReach, amount < WALK_DEAD ? 0f : ady / stickReach);
                return false;
            }
            int lx = Math.round((adx / stickReach) * 127f);
            int ly = Math.round((ady / stickReach) * 127f);
            updateAnalogOutput(true, lx, ly);
            return false;
        }
        Integer mask = pointerButtons.get(pointerId);
        if (mask != null && (mask & (BTN_MASK_CIRCLE | BTN_MASK_CROSS | BTN_MASK_SQUARE)) != 0) {
            // A thumb may slide from one face button to the next.
            int c = controlAt(x, y, true);
            if (c >= 0 && c != C_TRIANGLE && MASKS[c] != mask) {
                pointerButtons.put(pointerId, MASKS[c]);
                rebuildTouchButtons();
                performHaptic(VibrationEffect.EFFECT_TICK);
            }
        }
        return false;
    }

    private void handleTouchUp(int pointerId) {
        swipes.remove(pointerId);
        if (pointerId == lookPointerId) {
            lookPointerId = -1;
            handler.removeCallbacks(lookStop);
            setTouchLook(0f, 0f);
        }
        if (pointerId == analogPointerId) {
            analogActive = false;
            analogPointerId = -1;
            analogAmount = 0f;
            setWalk(0f, 0f);
            if (fpsModeToggled && gyroAimActive) updateAnalogOutput(true, gyroAimLX, gyroAimLY);
            else if (!fpsModeToggled || lookPointerId < 0) updateAnalogOutput(false, 0, 0);
        }
        if (pointerButtons.remove(pointerId) != null) rebuildTouchButtons();
    }

    /** The look stick from a drag, each axis -1..1 of a full push; the thumb stick wins. */
    private void setTouchLook(float fx, float fy) {
        if (analogActive && !fpsModeToggled) return;
        float[] f = {fx, fy};
        int[] out = new int[2];
        for (int i = 0; i < 2; i++) {
            float magnitude = Math.min(Math.abs(f[i]) * 127f, 127f);
            if (magnitude >= LOOK_PULSE) {
                out[i] = Math.round(Math.signum(f[i]) * magnitude);
                lookPulse[i] = 0f;
            } else {
                lookPulse[i] += magnitude / LOOK_PULSE;
                if (lookPulse[i] >= 1f) {
                    lookPulse[i] -= 1f;
                    out[i] = Math.round(Math.signum(f[i]) * LOOK_PULSE);
                }
            }
        }
        boolean active = out[0] != 0 || out[1] != 0;
        if (active) updateAnalogOutput(true, out[0], out[1]);
        else if (fpsModeToggled && gyroAimActive) updateAnalogOutput(true, gyroAimLX, gyroAimLY);
        else updateAnalogOutput(false, 0, 0);
    }

    private void toggleFirstPerson() {
        fpsModeToggled = !fpsModeToggled;
        fpsToggledAt = android.os.SystemClock.uptimeMillis();
        firstPersonLostPolls = 0;
        setWalk(0f, 0f);
        // A thumb already on the stick walks from now on, rather than turning the view.
        if (fpsModeToggled && analogActive && !gyroAimActive) updateAnalogOutput(false, 0, 0);
        if (!fpsModeToggled) {
            gyroAimActive = false;
            gyroAimLX = 0;
            gyroAimLY = 0;
            if (!analogActive) updateAnalogOutput(false, 0, 0);
        }
        if (host != null) host.onFpsModeToggled(fpsModeToggled);
        syncNativeButtons();
        performHaptic(VibrationEffect.EFFECT_HEAVY_CLICK);
    }

    private void releaseAll() {
        lookPointerId = -1;
        handler.removeCallbacks(lookStop);
        pointerButtons.clear();
        swipes.clear();
        analogActive = false;
        analogPointerId = -1;
        analogAmount = 0f;
        setWalk(0f, 0f);
        updateAnalogOutput(false, 0, 0);
        rebuildTouchButtons();
    }

    private void rebuildTouchButtons() {
        int m = 0;
        for (int b : pointerButtons.values()) m |= b;
        touchButtons = m;
        syncNativeButtons();
    }

    private void syncNativeButtons() {
        int combined = touchButtons | pulseButtons;
        if (fpsModeToggled) {
            // In first person Triangle stays held; Square drops it for the shot, so the weapon
            // fires where the view looks.
            if ((combined & BTN_MASK_SQUARE) == 0) combined |= BTN_MASK_TRIANGLE;
        }
        try {
            nativeSetTouchButtons(combined);
        } catch (UnsatisfiedLinkError ignored) {}
    }

    /** Walking in first person, each axis -1..1 (x right, y down); see mgs_first_person.cpp. */
    private void setWalk(float x, float y) {
        try {
            nativeSetFirstPersonWalk(x, y);
        } catch (UnsatisfiedLinkError ignored) {}
    }

    private void updateAnalogOutput(boolean active, int lx, int ly) {
        try {
            nativeSetWearAnalog(active, lx, ly);
        } catch (UnsatisfiedLinkError ignored) {}
    }

    // ------------------------------------------------------------------ menu

    private static boolean pt() {
        return "pt".equals(Locale.getDefault().getLanguage());
    }

    private void openMenu() {
        releaseAll();
        menuOpen = true;
        menuDownSeen = false;
        performHaptic(VibrationEffect.EFFECT_HEAVY_CLICK);
        invalidate();
    }

    private void closeMenu() {
        menuOpen = false;
        invalidate();
    }

    private String[] menuRows() {
        boolean pt = pt();
        int mode = 0;
        try { mode = nativeGetScreenMode(); } catch (Throwable ignored) {}
        // Two choices: the whole 4:3 frame (0; 1 is read as 0) and Fill (2).
        String[] modes = pt ? new String[]{"Inteira 4:3", "Inteira 4:3", "Cheia"} : new String[]{"Full 4:3", "Full 4:3", "Fill"};
        boolean gyro = host != null && host.gyroEnabled();
        return new String[]{
                (pt ? "Imagem: " : "Picture: ") + modes[Math.max(0, Math.min(2, mode))],
                (pt ? "Mira por giro: " : "Gyro aim: ") + (gyro ? (pt ? "ligada" : "on") : (pt ? "desligada" : "off")),
                "START",
                pt ? "Voltar ao jogo" : "Back to game"};
    }

    private float rowTop(int i, int rows, float my, float r) {
        float rowH = 0.24f * r, gap = 0.05f * r;
        return my - (rows * rowH + (rows - 1) * gap) / 2f + i * (rowH + gap);
    }

    private void menuTap(float x, float y) {
        String[] rows = menuRows();
        float my = getHeight() / 2f, r = Math.min(getWidth(), getHeight()) / 2f;
        for (int i = 0; i < rows.length; i++) {
            float top = rowTop(i, rows.length, my, r);
            if (y < top || y > top + 0.24f * r) continue;
            performHaptic(VibrationEffect.EFFECT_CLICK);
            switch (i) {
                case 0:
                    try {
                        int mode = nativeCycleScreenMode();
                        prefs.edit().putInt("screen_mode", mode).apply();
                    } catch (Throwable ignored) {}
                    break;
                case 1:
                    if (host != null) host.setGyroEnabled(!host.gyroEnabled());
                    break;
                case 2:
                    closeMenu();
                    handler.postDelayed(() -> pulseButton(BTN_MASK_START, 200), 120);
                    return;
                default:
                    closeMenu();
                    return;
            }
            invalidate();
            return;
        }
    }

    // ------------------------------------------------------------------ drawing

    private int iconFor(int c) {
        switch (c) {
            case C_TRIANGLE: return TouchIcons.LOOK;
            case C_CIRCLE: return TouchIcons.GRAB;
            case C_CROSS: return analogActive && analogAmount >= 0.6f ? TouchIcons.DIVE : TouchIcons.CROUCH;
            case C_SQUARE: return (gameState & STATE_ARMED) != 0 ? TouchIcons.SHOOT : TouchIcons.PUNCH;
            case C_L: return TouchIcons.ITEMS;
            case C_R: return TouchIcons.WEAPONS;
            case C_START: return TouchIcons.PAUSE;
            case C_SELECT: return TouchIcons.CODEC;
            default: return TouchIcons.MENU;
        }
    }

    private static int alpha(int colour, float a) {
        return Color.argb(Math.round(Math.max(0f, Math.min(1f, a)) * 255f),
                Color.red(colour), Color.green(colour), Color.blue(colour));
    }

    private void drawIcon(Canvas canvas, int which, float x, float y, float size, int colour) {
        float scale = size / 24f;
        icon.setStrokeWidth(Math.max(1.2f, 2f * scale));
        icon.setColor(colour);
        for (float[] line : TouchIcons.LINES[which]) {
            path.reset();
            path.moveTo(x + (line[0] - 12f) * scale, y + (line[1] - 12f) * scale);
            for (int k = 2; k + 1 < line.length; k += 2)
                path.lineTo(x + (line[k] - 12f) * scale, y + (line[k + 1] - 12f) * scale);
            canvas.drawPath(path, icon);
        }
    }

    private void drawSymbol(Canvas canvas, int c, float x, float y, float r, int colour, float stroke) {
        float s = r * 0.5f;
        icon.setStrokeWidth(stroke);
        icon.setColor(colour);
        switch (c) {
            case C_TRIANGLE:
                path.reset();
                path.moveTo(x, y - s);
                path.lineTo(x + s * 0.95f, y + s * 0.65f);
                path.lineTo(x - s * 0.95f, y + s * 0.65f);
                path.close();
                canvas.drawPath(path, icon);
                break;
            case C_CIRCLE: canvas.drawCircle(x, y, s * 0.9f, icon); break;
            case C_CROSS:
                canvas.drawLine(x - s * 0.8f, y - s * 0.8f, x + s * 0.8f, y + s * 0.8f, icon);
                canvas.drawLine(x + s * 0.8f, y - s * 0.8f, x - s * 0.8f, y + s * 0.8f, icon);
                break;
            case C_SQUARE: canvas.drawRect(x - s * 0.75f, y - s * 0.75f, x + s * 0.75f, y + s * 0.75f, icon); break;
            default: break;
        }
    }

    private static String label(int c) {
        switch (c) {
            case C_L: return "L";
            case C_R: return "R";
            case C_START: return "START";
            case C_SELECT: return "SELECT";
            default: return null;
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (!gameReady()) {
            postInvalidateDelayed(250); // appear as soon as the game is loaded
            return;
        }
        float w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0) return;
        if (cr[C_SQUARE] == 0f) layoutControls(w, h);
        float mx = w / 2f, my = h / 2f, r = Math.min(mx, my);
        if (menuOpen) {
            drawMenu(canvas, mx, my, r);
            return;
        }
        final float base = 0.85f;
        int shadow = Color.argb(140, 0, 0, 0);
        int active = touchButtons | pulseButtons;
        for (int c = 0; c < C_COUNT; c++) {
            if (cr[c] <= 0f) continue;
            float x = cx[c], y = cy[c], rad = cr[c];
            boolean held = c == C_TRIANGLE ? fpsModeToggled : (MASKS[c] != 0 && (active & MASKS[c]) != 0);
            float ringW = Math.max(1f, rad * 0.045f);
            ring.setStrokeWidth(held ? ringW * 1.8f : ringW);
            ring.setColor(Color.argb(Math.round(255 * base * (held ? 0.75f : 0.3f)), 255, 255, 255));
            canvas.drawCircle(x, y, rad, ring);
            int which = iconFor(c);
            float size = rad * (c <= C_SQUARE ? 1.05f : 1.0f);
            drawIcon(canvas, which, x + 1f, y + 1f, size, shadow);
            drawIcon(canvas, which, x, y, size, Color.argb(held ? 255 : Math.round(255 * base * 0.95f), 255, 255, 255));
            float kx = x + rad * 0.72f, ky = y + rad * 0.72f;
            if (c <= C_SQUARE) {
                float sym = rad * 0.5f, stroke = Math.max(1.2f, sym * 0.14f);
                drawSymbol(canvas, c, kx + 0.8f, ky + 0.8f, sym, shadow, stroke * 1.5f);
                drawSymbol(canvas, c, kx, ky, sym, alpha(SYMBOL_COLOURS[c], held ? 1f : base), stroke);
            } else {
                String l = label(c);
                if (l != null) {
                    boolean letter = l.length() == 1;
                    text.setTextSize(rad * (letter ? 0.5f : 0.36f));
                    float tx = letter ? kx : x, ty = letter ? ky : y + rad * 1.32f;
                    Paint.FontMetrics fm = text.getFontMetrics();
                    float baseline = ty - (fm.ascent + fm.descent) / 2f;
                    text.setColor(shadow);
                    canvas.drawText(l, tx + 1f, baseline + 1f, text);
                    text.setColor(Color.argb(Math.round(255 * base * 0.85f), 255, 255, 255));
                    canvas.drawText(l, tx, baseline, text);
                }
            }
        }
        // The menu handle on a watch's bottom rim.
        if (round) {
            ring.setStrokeWidth(Math.max(2f, r * 0.022f));
            ring.setStrokeCap(Paint.Cap.ROUND);
            ring.setColor(Color.argb(Math.round(255 * base * 0.45f), 255, 255, 255));
            canvas.drawLine(mx - r * 0.08f, my + r * 0.93f, mx + r * 0.08f, my + r * 0.93f, ring);
            ring.setStrokeCap(Paint.Cap.BUTT);
        }
        // The floating stick while the thumb is down: a ring where it landed and the knob.
        if (analogActive || SHOW_CONTROLS_FOR_PRINT) {
            float ox = analogActive ? analogOriginX : mx - r * 0.45f;
            float oy = analogActive ? analogOriginY : my + r * 0.15f;
            float kx = analogActive ? analogCurrentX : ox, ky = analogActive ? analogCurrentY : oy;
            float ringW = Math.max(1f, stickReach * 0.03f);
            ring.setStrokeWidth(ringW);
            ring.setColor(Color.argb(Math.round(255 * base * 0.35f), 255, 255, 255));
            canvas.drawCircle(ox, oy, stickReach, ring);
            ring.setStrokeWidth(ringW * 1.6f);
            ring.setColor(Color.argb(Math.round(255 * base * 0.8f), 255, 255, 255));
            canvas.drawCircle(kx, ky, stickReach * 0.42f, ring);
        }
    }

    private void drawMenu(Canvas canvas, float mx, float my, float r) {
        canvas.drawColor(Color.argb(215, 0, 0, 0));
        String[] rows = menuRows();
        text.setTextSize(r * 0.095f);
        for (int i = 0; i < rows.length; i++) {
            float top = rowTop(i, rows.length, my, r), bottom = top + 0.24f * r;
            float dy = Math.max(Math.abs(top - my), Math.abs(bottom - my));
            float half = (float) Math.sqrt(Math.max(0f, r * r - dy * dy)) * 0.88f;
            if (!round) half = Math.min(half, r * 0.9f);
            rowRect.set(mx - half, top, mx + half, bottom);
            boolean last = i == rows.length - 1;
            ring.setStrokeWidth(Math.max(1f, r * 0.012f));
            ring.setColor(last ? Color.argb(200, 150, 196, 120) : Color.argb(70, 255, 255, 255));
            canvas.drawRoundRect(rowRect, 0.12f * r, 0.12f * r, ring);
            text.setColor(last ? Color.rgb(190, 230, 160) : Color.argb(235, 255, 255, 255));
            Paint.FontMetrics fm = text.getFontMetrics();
            canvas.drawText(rows[i], mx, (top + bottom) / 2f - (fm.ascent + fm.descent) / 2f, text);
        }
    }
}
