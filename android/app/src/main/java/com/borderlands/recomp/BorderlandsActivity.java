package com.borderlands.recomp;

import android.app.AlertDialog;
import android.content.Context;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.hardware.input.InputManager;
import android.os.Bundle;
import android.os.SystemClock;
import android.system.Os;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.RelativeLayout;
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.TextView;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.List;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * Minimal SDL3 activity for the Borderlands recompilation.
 *
 * The game data is read from Android/data/com.borderlands.recomp/files/game.
 * HOME, XDG_DATA_HOME, TMPDIR and REX_APP_FOLDER are set before SDL loads
 * libmain.so, because ReXGlue keeps its config, saves, shader cache and logs
 * in those folders (an app process has no /tmp and its executable is
 * app_process64).
 *
 * If a Mesa Turnip package is present at
 * files/drivers/Turnip-Rutabaga-v3.zip, its libvulkan_freedreno.so is copied
 * into app-private storage and loaded through the SDK's libadrenotools
 * integration. Without it the stock Vulkan driver is used.
 */
public final class BorderlandsActivity extends SDLActivity
        implements TouchControlsView.Host, InputManager.InputDeviceListener {
    private static final String TAG = "Borderlands";
    private static final String TURNIP_ZIP = "Turnip-Rutabaga-v3.zip";
    private static final String TURNIP_LIB = "libvulkan_freedreno.so";

    private File gameRoot;
    private File turnipDir;
    // Legacy minimal overlay (A/START buttons): kept so the existing code path and
    // native symbol stay working; the full touch gamepad below drives the pad now.
    private volatile int touchButtons;
    private static final int XINPUT_A = 0x1000;
    private static final int XINPUT_START = 0x0010;
    private static final int XINPUT_BACK = 0x0020;
    private static final int XINPUT_DPAD_UP = 0x0001;
    private static final int XINPUT_DPAD_DOWN = 0x0002;
    private static final int XINPUT_DPAD_LEFT = 0x0004;
    private static final int XINPUT_DPAD_RIGHT = 0x0008;
    private static final int XINPUT_Y = 0x8000;

    private TouchControlsView controls;
    private LinearLayout toolbar;
    private InputManager inputManager;

    private static native void rex_sdl_set_touch_gamepad_state(short buttons, short leftX, short leftY,
            short rightX, short rightY, byte leftTrigger, byte rightTrigger);

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        File base = getExternalFilesDir(null);
        if (base == null) {
            base = getFilesDir();
        }
        gameRoot = new File(base, "game");
        File home = new File(base, "home");
        if (!home.exists() && !home.mkdirs()) {
            Log.w(TAG, "Could not create " + home);
        }
        turnipDir = prepareTurnip(base);
        try {
            Os.setenv("HOME", home.getAbsolutePath(), true);
            Os.setenv("XDG_DATA_HOME", home.getAbsolutePath(), true);
            Os.setenv("TMPDIR", getCacheDir().getAbsolutePath(), true);
            Os.setenv("REX_APP_FOLDER", home.getAbsolutePath(), true);
        } catch (Exception e) {
            Log.e(TAG, "Could not set the runtime environment", e);
        }
        Log.i(TAG, "Game data root: " + gameRoot.getAbsolutePath());
        super.onCreate(savedInstanceState);
        inputManager = (InputManager) getSystemService(Context.INPUT_SERVICE);
        addTouchOverlay();
    }

    /** Extracts the user-supplied Turnip package into app-private storage. */
    private File prepareTurnip(File base) {
        File dir = new File(getFilesDir(), "drivers/turnip");
        File library = new File(dir, TURNIP_LIB);
        if (library.isFile()) {
            return dir;
        }
        File zip = new File(new File(base, "drivers"), TURNIP_ZIP);
        if (!zip.isFile()) {
            Log.i(TAG, "No Turnip package; using the stock Vulkan driver");
            return null;
        }
        if (!dir.mkdirs() && !dir.isDirectory()) {
            Log.w(TAG, "Could not create " + dir);
            return null;
        }
        try (ZipFile archive = new ZipFile(zip)) {
            ZipEntry entry = archive.getEntry(TURNIP_LIB);
            if (entry == null) {
                Log.e(TAG, TURNIP_ZIP + " has no " + TURNIP_LIB);
                return null;
            }
            try (InputStream in = archive.getInputStream(entry);
                 FileOutputStream out = new FileOutputStream(library)) {
                byte[] buffer = new byte[1 << 20];
                int count;
                while ((count = in.read(buffer)) > 0) {
                    out.write(buffer, 0, count);
                }
            }
            Log.i(TAG, "Turnip driver installed at " + library);
            if (!isUsableVulkanDriver(library)) {
                Log.e(TAG, "Turnip driver rejected (not an ARM64 Vulkan driver); using stock");
                library.delete();
                return null;
            }
            return dir;
        } catch (Exception e) {
            Log.e(TAG, "Could not import " + TURNIP_ZIP, e);
            library.delete();
            return null;
        }
    }

    private static boolean isUsableVulkanDriver(File so) {
        // GearsRecomp DriverProblem() equivalent: ELF64/EM_AARCH64/ET_DYN.
        try (java.io.RandomAccessFile raf = new java.io.RandomAccessFile(so, "r")) {
            if (raf.length() < 64) return false;
            byte[] hdr = new byte[64]; raf.readFully(hdr);
            if (!(hdr[0]==0x7F && hdr[1]=='E' && hdr[2]=='L' && hdr[3]=='F')) return false;
            if (hdr[4] != 2 || hdr[5] != 1) return false;          // ELF64, little-endian
            int machine = (hdr[18] & 0xFF) | ((hdr[19] & 0xFF) << 8);
            return machine == 183;                                 // EM_AARCH64
        } catch (Exception e) { return false; }
    }

    @Override
    protected String[] getArguments() {
        List<String> args = new ArrayList<>();
        args.add("--game_data_root=" + gameRoot.getAbsolutePath());
        args.add("--gpu_plugin=xenos");
        if (turnipDir != null) {
            args.add("--android_native_lib_dir="
                    + getApplicationInfo().nativeLibraryDir);
            args.add("--android_gpu_driver_dir=" + turnipDir.getAbsolutePath() + "/");
            args.add("--android_gpu_driver_name=" + TURNIP_LIB);
            args.add("--android_tmp_dir=" + getCacheDir().getAbsolutePath());
        }
        args.add("--log_level=debug");
        args.add("--log_flush_interval=1");
        // Skip UE3 startup movies (2K/Gearbox/NVidia logos) so boot falls
        // through to the menu even if Bink video never presents. The guest
        // reads this via ExLoadedCommandLine ("default.xex -nostartupmovies").
        args.add("--cl=-nostartupmovies");
        return args.toArray(new String[0]);
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (controls == null) {
            return;
        }
        if (inputManager != null) {
            inputManager.registerInputDeviceListener(this, null);
            refreshGamepads();
        }
    }

    @Override
    protected void onPause() {
        if (inputManager != null) {
            inputManager.unregisterInputDeviceListener(this);
        }
        if (controls != null && controls.isEditing()) {
            controls.setEditing(false);
        }
        super.onPause();
    }

    // ---- Physical gamepads ---------------------------------------------------------------------------------

    private static boolean isGamepad(InputDevice device) {
        if (device == null || device.isVirtual()) {
            return false;
        }
        int sources = device.getSources();
        return (sources & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD ||
                (sources & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
    }

    private void refreshGamepads() {
        if (controls == null || inputManager == null) {
            return;
        }
        boolean any = false;
        for (int id : inputManager.getInputDeviceIds()) {
            any |= isGamepad(inputManager.getInputDevice(id));
        }
        if (any) {
            controls.onGamepadActive();
        } else {
            controls.onGamepadGone();
        }
    }

    @Override
    public void onInputDeviceAdded(int deviceId) {
        refreshGamepads();
    }

    @Override
    public void onInputDeviceRemoved(int deviceId) {
        refreshGamepads();
    }

    @Override
    public void onInputDeviceChanged(int deviceId) {
        refreshGamepads();
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (controls != null && isGamepad(event.getDevice())) {
            controls.onGamepadActive();
        }
        // Enter key -> gamepad START: adb/keyboard Enter advances the UE3
        // title menu, which only listens to gamepad input (XamInput). Route
        // it through the same touch-button state as the overlay START button.
        // Gamepad buttons (e.g. keyevent 108) keep their own path untouched.
        int keyCode = event.getKeyCode();
        if (keyCode == KeyEvent.KEYCODE_ENTER
                || keyCode == KeyEvent.KEYCODE_NUMPAD_ENTER
                || keyCode == KeyEvent.KEYCODE_DPAD_CENTER) {
            int action = event.getAction();
            Log.i("Borderlands", "BTN key code=" + keyCode + " action=" + action
                    + " event=" + event.getEventTime()
                    + " uptime=" + SystemClock.uptimeMillis());
            if (action == KeyEvent.ACTION_DOWN) {
                setTouchButton(XINPUT_START, true, "key", event.getEventTime());
            } else if (action == KeyEvent.ACTION_UP) {
                setTouchButton(XINPUT_START, false, "key", event.getEventTime());
            }
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if (controls != null && isGamepad(event.getDevice())) {
            controls.onGamepadActive();
        }
        return super.dispatchGenericMotionEvent(event);
    }

    // ---- Layout editor -------------------------------------------------------------------------------------

    @Override
    public void onEditModeChanged(boolean editing) {
        if (toolbar != null) {
            toolbar.setVisibility(editing ? View.VISIBLE : View.GONE);
        }
    }

    private LinearLayout buildToolbar() {
        LinearLayout bar = new LinearLayout(this);
        bar.setOrientation(LinearLayout.VERTICAL);
        bar.setGravity(Gravity.CENTER_HORIZONTAL);
        bar.setPadding(dp(10), dp(6), dp(10), dp(8));
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(0xE6121A22);
        bg.setCornerRadius(dp(14));
        bg.setStroke(dp(1), 0x55FFFFFF);
        bar.setBackground(bg);

        TextView hint = new TextView(this);
        hint.setText("Tap a control to select it · drag to move · pinch to resize");
        hint.setTextColor(0xCCFFFFFF);
        hint.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        hint.setGravity(Gravity.CENTER);
        bar.addView(hint);

        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.addView(toolButton("Size -", v -> controls.resizeSelected(1f / 1.12f)));
        row.addView(toolButton("Size +", v -> controls.resizeSelected(1.12f)));
        row.addView(toolButton("Show / hide", v -> controls.toggleSelectedVisible()));
        row.addView(toolButton("Settings", v -> showSettings()));
        row.addView(toolButton("Reset", v -> confirmReset()));
        Button done = toolButton("Done", v -> controls.setEditing(false));
        ((GradientDrawable) done.getBackground()).setColor(0xFFE07B00);
        row.addView(done);
        bar.addView(row);
        return bar;
    }

    private Button toolButton(String label, View.OnClickListener onClick) {
        Button b = new Button(this);
        b.setText(label);
        b.setAllCaps(false);
        b.setTextColor(Color.WHITE);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        b.setMinHeight(0);
        b.setMinimumHeight(0);
        b.setPadding(dp(12), dp(6), dp(12), dp(6));
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(0xFF2A3440);
        bg.setCornerRadius(dp(10));
        b.setBackground(bg);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.setMargins(dp(4), dp(6), dp(4), 0);
        b.setLayoutParams(lp);
        b.setOnClickListener(onClick);
        return b;
    }

    private void confirmReset() {
        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle("Reset controls")
                .setMessage("Reset the size and position of every control to the originals?")
                .setPositiveButton("Reset", (d, w) -> controls.resetLayout())
                .setNegativeButton("Cancel", null)
                .show();
    }

    private void showSettings() {
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(dp(20), dp(8), dp(20), dp(8));

        panel.addView(toggle("Vibrate on press", controls.haptics, on -> controls.haptics = on));
        panel.addView(toggle("Hide controls when using a gamepad", controls.hideWithGamepad,
                on -> controls.hideWithGamepad = on));
        panel.addView(slider("Control opacity", 15, 100,
                Math.round(controls.opacity * 100), v -> {
                    controls.opacity = v / 100f;
                    controls.invalidate();
                }));

        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle("Control settings")
                .setView(panel)
                .setPositiveButton("Close", (d, w) -> controls.save())
                .setOnDismissListener(d -> controls.save())
                .show();
    }

    private interface OnToggle {
        void set(boolean on);
    }

    private interface OnValue {
        void set(int value);
    }

    private View toggle(String label, boolean value, OnToggle onToggle) {
        Switch s = new Switch(this);
        s.setText(label);
        s.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        s.setChecked(value);
        s.setPadding(0, dp(8), 0, dp(8));
        s.setOnCheckedChangeListener((v, on) -> onToggle.set(on));
        return s;
    }

    private View slider(String label, int min, int max, int value, OnValue onValue) {
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(0, dp(8), 0, dp(4));
        TextView title = new TextView(this);
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        box.addView(title);
        SeekBar bar = new SeekBar(this);
        bar.setMax(max - min);
        bar.setProgress(Math.max(0, Math.min(max - min, value - min)));
        title.setText(label + ": " + value + " %");
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar s, int progress, boolean fromUser) {
                title.setText(label + ": " + (progress + min) + " %");
                onValue.set(progress + min);
            }

            @Override
            public void onStartTrackingTouch(SeekBar s) {
            }

            @Override
            public void onStopTrackingTouch(SeekBar s) {
            }
        });
        box.addView(bar);
        return box;
    }

    // Touch gamepad: taps/keyevents never reach guest XamInput (SDL only
    // consumes GAMEPAD/STICK sources), so the UE3 menu cannot advance
    // without physical pads. The full Xbox 360 touch pad (see TouchControlsView)
    // drives the SDK touch device (user 0); see touch_gamepad_jni.cpp.
    private void addTouchOverlay() {
        // Bisect 2026-11-10: full overlay build never reaches Bink decode
        // (no LENTO read); minimal buttons build decoded (proof-r92/u6/t5).
        // Install legacy A/START buttons only while bisecting.
        if (mLayout == null) {
            return;
        }
        int size = dp(72);
        Button aButton = touchButton("A", XINPUT_A);
        RelativeLayout.LayoutParams aParams = new RelativeLayout.LayoutParams(size, size);
        aParams.addRule(RelativeLayout.ALIGN_PARENT_BOTTOM);
        // TEMP TEST ONLY (A-button unreachable via adb input at right edge):
        // park A on the left half until menu navigation is proven, then revert.
        aParams.addRule(RelativeLayout.ALIGN_PARENT_START);
        aParams.setMargins(dp(160), 0, 0, dp(24));
        mLayout.addView(aButton, aParams);
        Button startButton = touchButton("START", XINPUT_START);
        RelativeLayout.LayoutParams startParams =
                new RelativeLayout.LayoutParams(RelativeLayout.LayoutParams.WRAP_CONTENT, size);
        startParams.addRule(RelativeLayout.ALIGN_PARENT_BOTTOM);
        startParams.addRule(RelativeLayout.ALIGN_PARENT_START);
        startParams.setMargins(dp(24), 0, 0, dp(24));
        mLayout.addView(startButton, startParams);

        // Minimal menu navigation: the save panel cannot be reached with
        // A/START alone (full TouchControlsView is still deferred for the
        // Bink-decode risk). Bottom-right cross plus BACK.
        int pad = dp(56);
        addPadButton("UP", XINPUT_DPAD_UP, pad, dp(88), dp(88));
        addPadButton("DOWN", XINPUT_DPAD_DOWN, pad, dp(88), dp(24));
        addPadButton("LEFT", XINPUT_DPAD_LEFT, pad, dp(152), dp(24));
        addPadButton("RIGHT", XINPUT_DPAD_RIGHT, pad, dp(24), dp(24));
        addPadButton("BACK", XINPUT_BACK, pad, dp(216), dp(24));
        addPadButton("Y", XINPUT_Y, pad, dp(216), dp(88));
    }

    private void addPadButton(String label, int mask, int size, int rightMargin, int bottomMargin) {
        if (mLayout == null) {
            return;
        }
        Button b = touchButton(label, mask);
        RelativeLayout.LayoutParams params = new RelativeLayout.LayoutParams(size, size);
        params.addRule(RelativeLayout.ALIGN_PARENT_BOTTOM);
        params.addRule(RelativeLayout.ALIGN_PARENT_END);
        params.setMargins(0, 0, rightMargin, bottomMargin);
        mLayout.addView(b, params);
    }

    // Legacy A/START buttons: the full touch pad above replaces these visually,
    // but the path is kept working (touchButtons + the native JNI symbol) so
    // existing integrations keep functioning.
    private Button touchButton(String label, int mask) {
        Button b = new Button(this);
        b.setText(label);
        b.setAlpha(0.6f);
        b.setFocusable(false);
        b.setOnTouchListener((v, event) -> {
            Log.i("Borderlands", "BTN touch label=" + label + " action=" + event.getAction()
                    + " rawX=" + event.getRawX() + " rawY=" + event.getRawY()
                    + " x=" + event.getX() + " y=" + event.getY()
                    + " event=" + event.getEventTime()
                    + " uptime=" + SystemClock.uptimeMillis());
            switch (event.getAction()) {
                case MotionEvent.ACTION_DOWN:
                    setTouchButton(mask, true, "touch", event.getEventTime());
                    break;
                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_CANCEL:
                    setTouchButton(mask, false, "touch", event.getEventTime());
                    break;
            }
            return false;
        });
        return b;
    }

    private void setTouchButton(int mask, boolean down, String source, long eventTime) {
        // Manual timing probe: log every overlay/key press with both the event
        // timestamp and the injection time so the observed flow can be replayed.
        Log.i("Borderlands", "BTN source=" + source + " mask=0x" + Integer.toHexString(mask)
                + " down=" + (down ? 1 : 0) + " uptime=" + SystemClock.uptimeMillis()
                + " event=" + eventTime);
        synchronized (this) {
            if (down) {
                touchButtons |= mask;
            } else {
                touchButtons &= ~mask;
            }
        }
        rex_sdl_set_touch_gamepad_state((short) touchButtons, (short) 0, (short) 0,
                (short) 0, (short) 0, (byte) 0, (byte) 0);
    }

    private int dp(int v) {
        return (int) (v * getResources().getDisplayMetrics().density + 0.5f);
    }
}

