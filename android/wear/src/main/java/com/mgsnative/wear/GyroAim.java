package com.mgsnative.wear;

/**
 * Gyro aim for first person: the device's turn rates become the look stick, the same response as
 * Portable Ops' gyro camera (PortableKit host/input/motion.cpp).
 *
 * <ul>
 *   <li>Yaw is the turn about gravity, so it reads the same with a watch on the wrist and a phone
 *       held upright; pitch is the turn about the screen's horizontal axis.</li>
 *   <li>A One Euro filter takes the hand's tremor (8-12 Hz) and the sensor noise off: a low cutoff
 *       while the device moves slowly, for a steady aim, rising with how fast the turn changes so a
 *       deliberate turn is not left behind.</li>
 *   <li>A still zone eases in instead of cutting in, then the response is linear, and capped: a
 *       flick turns the view no faster than the device turned.</li>
 *   <li>MGS1's first person may read the stick as a D-pad (a direction past half way). Below that,
 *       the direction is pulsed for the share of frames the rate asks, so a slow turn of the wrist
 *       is a slow turn of the view instead of nothing or full speed.</li>
 * </ul>
 */
final class GyroAim {
    private static final float DEG = (float) (180.0 / Math.PI);
    private static final float MIN_CUTOFF = 1.2f;   // Hz, holding still
    private static final float BETA = 0.004f;       // Hz more per degree a second squared
    private static final float SLOPE_CUTOFF = 1.0f; // Hz
    private static final float STILL = 1.0f;        // degrees a second: below, nothing
    private static final float EASE = 4.0f;         // ... eased in up to this
    private static final float MAX_RATE = 240.0f;   // degrees a second at most
    // Stick units (of 127) per degree a second: full deflection at 90 degrees a second.
    private static final float GAIN = 127f / 90f;
    // The native side presses the D-pad past 64 of 127; pulses below that use this value.
    private static final int PULSE = 80;

    private final float[] rate = new float[2];
    private final float[] slope = new float[2];
    private final float[] pulse = new float[2];
    private boolean primed;
    private long lastNs;

    void reset() {
        primed = false;
        lastNs = 0;
        pulse[0] = pulse[1] = 0f;
    }

    /** Stick x, y (-127..127, right and down positive), or null for the first reading. */
    int[] update(float[] gyro, float[] gravity, long timestampNs) {
        float seconds = lastNs == 0 ? 0f : (timestampNs - lastNs) * 1e-9f;
        lastNs = timestampNs;
        if (seconds <= 0f || seconds > 0.25f) {
            primed = false;
            return null;
        }
        float g = (float) Math.sqrt(gravity[0] * gravity[0] + gravity[1] * gravity[1] + gravity[2] * gravity[2]);
        float ux = 0f, uy = 0f, uz = 1f;
        if (g > 1f) { ux = gravity[0] / g; uy = gravity[1] / g; uz = gravity[2] / g; }
        float[] raw = {
                (gyro[0] * ux + gyro[1] * uy + gyro[2] * uz) * DEG,  // about gravity: yaw
                gyro[0] * DEG,                                       // about the screen's x: pitch
        };
        if (!primed) {
            rate[0] = raw[0]; rate[1] = raw[1];
            slope[0] = slope[1] = 0f;
            primed = true;
        }
        int[] out = new int[2];
        for (int i = 0; i < 2; i++) {
            float s = (raw[i] - rate[i]) / seconds;
            slope[i] += (s - slope[i]) * alpha(SLOPE_CUTOFF, seconds);
            rate[i] += (raw[i] - rate[i]) * alpha(MIN_CUTOFF + BETA * Math.abs(slope[i]), seconds);
            float m = Math.min(Math.abs(rate[i]), MAX_RATE), eased = 0f;
            if (m >= EASE) eased = m - (STILL + EASE) * 0.5f;
            else if (m > STILL) eased = (m - STILL) * (m - STILL) / (2f * (EASE - STILL));
            // Turning anticlockwise seen from above looks left; tipping the top towards you looks up.
            float value = -Math.signum(rate[i]) * eased * GAIN;
            float magnitude = Math.min(Math.abs(value), 127f);
            if (magnitude >= PULSE) {
                out[i] = Math.round(Math.signum(value) * magnitude);
                pulse[i] = 0f;
            } else {
                pulse[i] += magnitude / PULSE;
                if (pulse[i] >= 1f) {
                    pulse[i] -= 1f;
                    out[i] = Math.round(Math.signum(value) * PULSE);
                }
            }
        }
        return out;
    }

    private static float alpha(float cutoff, float seconds) {
        float tau = 1f / (2f * (float) Math.PI * cutoff);
        return 1f / (1f + tau / seconds);
    }
}
