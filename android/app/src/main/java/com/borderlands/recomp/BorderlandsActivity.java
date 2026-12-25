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
import android.widget.Toast;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * User-editable driver environment overrides, loaded from
 * files/home/driver.env before any native library (and therefore Vulkan
 * driver) loads. Only an explicit allow-list of Turnip/Mesa debug knobs is
 * honored; everything else is ignored and reported.
 */
final class DriverEnvLoader {
    private static final String TAG = "Borderlands";
    private static final String FILE_NAME = "driver.env";

    /** Turnip/Mesa variables that are safe to set for the game process. */
    private static final java.util.Set<String> ALLOWED_KEYS = new java.util.HashSet<>(java.util.Arrays.asList(
            "TU_DEBUG",
            "MESA_SHADER_CACHE_DISABLE",
            "MESA_SHADER_CACHE_MAX_SIZE",
            "MESA_SHADER_CACHE_DIR",
            "FD_MESA_DEBUG"
    ));

    private final Map<String, String> applied = new HashMap<>();
    private final List<String> rejected = new ArrayList<>();

    /**
     * Reads and applies the overrides. Returns false when the file is absent.
     * Must be called before loadLibraries()/Vulkan initialization.
     */
    boolean load(File homeDir) {
        File file = new File(homeDir, FILE_NAME);
        if (!file.isFile()) {
            return false;
        }
        String text;
        try (java.io.BufferedReader reader = new java.io.BufferedReader(
                new java.io.InputStreamReader(new java.io.FileInputStream(file),
                    java.nio.charset.StandardCharsets.UTF_8))) {
            StringBuilder builder = new StringBuilder();
            String line;
            while ((line = reader.readLine()) != null) {
                builder.append(line).append('\n');
            }
            text = builder.toString();
        } catch (Exception exc) {
            Log.w(TAG, "[driver-env] could not read " + file, exc);
            return false;
        }
        for (String rawLine : text.split("\n")) {
            String line = rawLine.trim();
            if (line.isEmpty() || line.startsWith("#")) {
                continue;
            }
            int eq = line.indexOf('=');
            if (eq <= 0) {
                Log.w(TAG, "[driver-env] malformed line skipped: " + line);
                continue;
            }
            String key = line.substring(0, eq).trim();
            String value = line.substring(eq + 1).trim();
            // Optional surrounding quotes.
            if (value.length() >= 2
                    && ((value.startsWith("\"") && value.endsWith("\""))
                        || (value.startsWith("'") && value.endsWith("'")))) {
                value = value.substring(1, value.length() - 1);
            }
            if (!ALLOWED_KEYS.contains(key) || value.isEmpty()) {
                rejected.add(key + " (not allowed or empty)");
                continue;
            }
            try {
                Os.setenv(key, value, true);
            } catch (Exception exc) {
                Log.w(TAG, "[driver-env] setenv failed for " + key, exc);
                rejected.add(key + " (setenv failed)");
                continue;
            }
            applied.put(key, value);
            Log.i(TAG, "[driver-env] applied " + key + "=" + value);
        }
        for (String entry : rejected) {
            Log.w(TAG, "[driver-env] rejected " + entry);
        }
        return !applied.isEmpty();
    }

    /** Keys/values actually exported (used to preserve them in the capture). */
    Map<String, String> applied() {
        return applied;
    }
}

/**
 * SDL3 activity for the Borderlands recompilation, with the full on-screen Xbox 360 pad.
 *
 * The game data is read from Android/data/com.borderlands.recomp/files/game.
 * HOME, XDG_DATA_HOME, TMPDIR and REX_APP_FOLDER are set before SDL loads
 * libmain.so, because ReXGlue keeps its config, saves, shader cache and logs
 * in those folders (an app process has no /tmp and its executable is
 * app_process64).
 *
 * If a Mesa Turnip driver has been installed via the Settings / first-run
 * picker (or pushed as a `.zip` under files/drivers/), its
 * libvulkan_freedreno.so is copied into app-private storage and loaded through
 * the SDK's libadrenotools integration. Without it the stock Vulkan driver is
 * used.
 */
public final class BorderlandsActivity extends SDLActivity
        implements TouchControlsView.Host, InputManager.InputDeviceListener {
    private static final String TAG = "Borderlands";
    private static final String TURNIP_LIB = "libvulkan_freedreno.so";
    private static final int REQ_PICK_TURNIP = 1002;
    private static final int REQ_EXPORT_SAVES = 1003;
    private static final int REQ_IMPORT_SAVES = 1004;

    // True while a BorderlandsActivity instance exists in this process.
    // LauncherActivity checks it on re-entry (launcher icon tap while the
    // game is running) so it returns to the running game instead of
    // stacking a second BorderlandsActivity and restarting the engine.
    static volatile boolean gameRunning;

    public static native void pgoChdir(String path);

    private File gameRoot;
    private File homeDir;
    private File turnipDir;
    private File pgoDir;
    private String pgoProfilePath;
    private DriverEnvLoader driverEnvLoader;
    private AlertDialog configDialog;
    // Legacy A/START path (key events + adb hotspots). The full touch pad in
    // TouchControlsView drives the same native state; this mask is merged into it.
    private volatile int touchButtons;
    private static final int XINPUT_A = 0x1000;
    private static final int XINPUT_START = 0x0010;

    private TouchControlsView controls;
    private LinearLayout toolbar;
    private Button homeButton;
    private boolean gamepadActive;
    private View legacyA;
    private View legacyStart;
    private InputManager inputManager;

    private static native void rex_sdl_set_touch_gamepad_state(short buttons, short leftX, short leftY,
            short rightX, short rightY, byte leftTrigger, byte rightTrigger);
    private static native void rex_sdl_note_input_event();
    // Native shader-progress toasts (shader_toast_jni.cpp): register this
    // activity once libmain.so is loaded so the SDK pipeline cache can ask
    // for a toast during startup shader translation / pipeline preload.
    private native void rex_sdl_register_shader_toast_activity();
    private native void rex_sdl_unregister_shader_toast_activity();

    @Override
    public void loadLibraries() {
        super.loadLibraries();
        // libmain.so is now loaded, so pgoChdir can resolve. Move the process
        // cwd to app storage before the first instrumented call; the compiler-rt
        // runtime falls back to a relative default profile file when its
        // environment is not parsed.
        if (pgoProfilePath != null
            && (pgoDir.isDirectory() || pgoDir.mkdirs())) {
            pgoChdir(pgoDir.getAbsolutePath());
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        gameRunning = true;
        File base = getExternalFilesDir(null);
        if (base == null) {
            base = getFilesDir();
        }
        // Driver overrides must be applied before any native library loads
        // (super.onCreate -> loadLibraries -> libmain.so -> Vulkan), because
        // Mesa/Turnip read TU_DEBUG / MESA_* / FD_MESA_DEBUG at driver load.
        driverEnvLoader = new DriverEnvLoader();
        homeDir = new File(base, "home");
        if (!homeDir.exists() && !homeDir.mkdirs()) {
            Log.w(TAG, "Could not create " + homeDir);
        }
        if (driverEnvLoader.load(homeDir)) {
            Log.i(TAG, "[driver-env] loaded " + driverEnvLoader.applied().size()
                    + " override(s) from " + new File(homeDir, "driver.env"));
        } else {
            Log.i(TAG, "[driver-env] no usable overrides; stock environment");
        }
        String profilePath = null;
        File profilePathFile = new File(base, "home/pgo/profile_path");
        if (profilePathFile.isFile()) {
            try (java.io.BufferedReader reader = new java.io.BufferedReader(
                    new java.io.InputStreamReader(
                        new java.io.FileInputStream(profilePathFile),
                        java.nio.charset.StandardCharsets.UTF_8))) {
                String path = reader.readLine();
                if (path != null && !path.isEmpty()) {
                    profilePath = path;
                }
            } catch (Exception exc) {
                Log.w(TAG, "Could not read PGO profile path", exc);
            }
        }
        if (profilePath != null) {
            try {
                Os.setenv("LLVM_PROFILE_FILE", profilePath, true);
                Log.i(TAG, "PGO profile file: " + profilePath);
            } catch (Exception exc) {
                Log.w(TAG, "Could not set PGO profile file", exc);
            }
        }
        if (profilePath == null) {
            Bundle extras = getIntent() == null ? null : getIntent().getExtras();
            if (extras != null) {
                Object profileValue = extras.get("pgo_profile_path");
                if (profileValue instanceof String) {
                    profilePath = (String) profileValue;
                } else if (profileValue instanceof String[]) {
                    String[] values = (String[]) profileValue;
                    if (values.length > 0) {
                        profilePath = values[0];
                    }
                }
            }
            if (profilePath != null) {
                try {
                    Os.setenv("LLVM_PROFILE_FILE", profilePath, true);
                    Log.i(TAG, "PGO profile file: " + profilePath);
                } catch (Exception exc) {
                    Log.w(TAG, "Could not set PGO profile file", exc);
                }
            }
        }
        pgoDir = new File(base, "pgo");
        pgoProfilePath = profilePath;
        gameRoot = new File(base, "game");
        File home = new File(base, "home");
        if (!home.exists() && !home.mkdirs()) {
            Log.w(TAG, "Could not create " + home);
        }
        captureDriverEnvironment(home, driverEnvLoader.applied());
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
        applyImmersiveModeSoon();
        // libmain.so is loaded by super.onCreate(); hand this activity to
        // the native shader-toast bridge. Losing the toast must never fail
        // startup, so a missing native library is only logged.
        try {
            rex_sdl_register_shader_toast_activity();
        } catch (UnsatisfiedLinkError exc) {
            Log.w(TAG, "[shader-toast] native bridge unavailable", exc);
        }
    }

    /** Captures only approved, non-secret driver variables before Vulkan loads. */
    private void captureDriverEnvironment(File home, Map<String, String> overrides) {
        String[] keys = {
                "TU_DEBUG",
                "MESA_SHADER_CACHE_DIR",
                "MESA_SHADER_CACHE_DISABLE",
                "MESA_SHADER_CACHE_MAX_SIZE",
                "MESA_GL_VERSION_OVERRIDE",
                "MESA_GLES_VERSION_OVERRIDE",
                "VK_LOADER_DRIVERS_SELECT",
                "VK_ICD_FILENAMES",
                "LD_LIBRARY_PATH",
                "LD_PRELOAD"
        };
        StringBuilder contents = new StringBuilder();
        for (String key : keys) {
            String value = System.getenv(key);
            if (value == null) {
                continue;
            }
            String escaped = value.replace("\\", "\\\\").replace("\n", "\\n").replace("\r", "\\r");
            contents.append(key).append('=').append(escaped).append('\n');
            Log.i(TAG, "[driver-env] " + key + "=" + escaped);
        }
        // Overrides applied from driver.env may add keys outside the capture
        // list (e.g. FD_MESA_DEBUG); keep them so the capture reflects the
        // live process environment.
        if (overrides != null) {
            for (Map.Entry<String, String> entry : overrides.entrySet()) {
                if (contents.indexOf(entry.getKey() + "=") == -1) {
                    contents.append(entry.getKey()).append('=').append(entry.getValue()).append('\n');
                }
            }
        }
        File output = new File(home, "driver.env");
        try (FileOutputStream stream = new FileOutputStream(output)) {
            stream.write(contents.toString().getBytes());
        } catch (Exception exc) {
            Log.w(TAG, "Could not write driver.env", exc);
        }
    }

    /** Extracts the user-supplied Turnip package into app-private storage. */
    private File prepareTurnip(File base) {
        File dir = new File(getFilesDir(), TurnipDriverManager.TURNIP_REL_DIR);
        if (TurnipDriverManager.isInstalled(getFilesDir())) {
            return dir;
        }
        File driversDir = new File(base, "drivers");
        File zip = findTurnipZip(driversDir);
        if (zip == null) {
            Log.i(TAG, "No Turnip package; using the stock Vulkan driver");
            return null;
        }
        try (java.io.InputStream in = new java.io.FileInputStream(zip)) {
            String name = TurnipDriverManager.installFromZip(in, getFilesDir());
            Log.i(TAG, "Turnip driver installed from " + zip.getName() + " (" + name + ")");
            return dir;
        } catch (Exception e) {
            Log.e(TAG, "Could not import " + zip.getName(), e);
            return null;
        }
    }

    /** Picks the most recently modified .zip in files/drivers/ (if any). */
    private static File findTurnipZip(File driversDir) {
        if (driversDir == null || !driversDir.isDirectory()) {
            return null;
        }
        File[] entries = driversDir.listFiles();
        if (entries == null) {
            return null;
        }
        File newest = null;
        for (File f : entries) {
            if (f.isFile() && f.getName().toLowerCase(Locale.US).endsWith(".zip")) {
                if (newest == null || f.lastModified() > newest.lastModified()) {
                    newest = f;
                }
            }
        }
        return newest;
    }

    @Override
    protected String[] getArguments() {
        List<String> args = new ArrayList<>();
        args.add("--game_data_root=" + gameRoot.getAbsolutePath());
        args.add("--gpu_plugin=xenos");
        // Mobile Vulkan compatibility pins: many mobile GPUs lack
        // geometryShader, and fillModeNonSolid is unreliable on mobile;
        // requiring either can reject the phone GPU. The SDK keeps fallback
        // primitive-emulation / solid-fill paths when a feature is absent.
        // Command line outranks borderlands.toml (kCommandLine > kConfig);
        // these are kInitOnly and this app performs no runtime override.
        args.add("--no-vulkan_require_geometry_shader");
        args.add("--no-vulkan_require_fill_mode_non_solid");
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

    /** Re-hides the system bars after the callbacks SDL has already queued. */
    private void applyImmersiveModeSoon() {
        getWindow().getDecorView().post(() -> ImmersiveMode.apply(getWindow()));
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            applyImmersiveModeSoon();
        }
    }

    @Override
    @SuppressWarnings("deprecation")
    public void onSystemUiVisibilityChange(int visibility) {
        super.onSystemUiVisibilityChange(visibility);
        // A focused dialog owns the bars, so only react when the game does.
        boolean barVisible = (visibility & View.SYSTEM_UI_FLAG_FULLSCREEN) == 0
                || (visibility & View.SYSTEM_UI_FLAG_HIDE_NAVIGATION) == 0;
        if (barVisible && hasWindowFocus()) {
            applyImmersiveModeSoon();
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        applyImmersiveModeSoon();
        if (controls == null) {
            return;
        }
        controls.onHostResume();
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
        releaseTouchState();
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        gameRunning = false;
        try {
            rex_sdl_unregister_shader_toast_activity();
        } catch (UnsatisfiedLinkError ignored) {
            // libmain.so may never have loaded; nothing was registered.
        }
        super.onDestroy();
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
        gamepadActive = any;
        if (any) {
            controls.onGamepadActive();
        } else {
            controls.onGamepadGone();
        }
        updateHomeButtonVisibility();
    }

    private void updateHomeButtonVisibility() {
        if (homeButton == null) {
            return;
        }
        boolean editing = controls != null && controls.isEditing();
        boolean hideForPad = gamepadActive && controls != null && controls.hideWithGamepad;
        homeButton.setVisibility((editing || hideForPad) ? View.GONE : View.VISIBLE);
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
            gamepadActive = true;
            controls.onGamepadActive();
            updateHomeButtonVisibility();
        }
        // Enter key -> gamepad START: adb/keyboard Enter advances the UE3
        // title menu, which only listens to gamepad input (XamInput). Route
        // it through the same touch-button state as the overlay START button.
        // Gamepad buttons (e.g. keyevent 108) keep their own path untouched.
        int keyCode = event.getKeyCode();
        if (keyCode == KeyEvent.KEYCODE_BUTTON_MODE || keyCode == KeyEvent.KEYCODE_BACK) {
            if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) {
                toggleConfigOverlay();
            }
            return true;
        }
        if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) {
            rex_sdl_note_input_event();
        }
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
            gamepadActive = true;
            controls.onGamepadActive();
            updateHomeButtonVisibility();
        }
        return super.dispatchGenericMotionEvent(event);
    }

    // ---- Layout editor -------------------------------------------------------------------------------------

    @Override
    public void onEditModeChanged(boolean editing) {
        if (toolbar != null) {
            toolbar.setVisibility(editing ? View.VISIBLE : View.GONE);
        }
        int hotspot = editing ? View.GONE : View.VISIBLE;
        updateHomeButtonVisibility();
        if (legacyA != null) {
            legacyA.setVisibility(hotspot);
        }
        if (legacyStart != null) {
            legacyStart.setVisibility(hotspot);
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
        ImmersiveMode.show(new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle("Reset controls")
                .setMessage("Reset the size and position of every control to the originals?")
                .setPositiveButton("Reset", (d, w) -> controls.resetLayout())
                .setNegativeButton("Cancel", null)
                .create());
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

        ImmersiveMode.show(new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle("Control settings")
                .setView(panel)
                .setPositiveButton("Close", (d, w) -> {
                    controls.save();
                    updateHomeButtonVisibility();
                })
                .setOnDismissListener(d -> {
                    controls.save();
                    updateHomeButtonVisibility();
                })
                .create());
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
        if (mLayout == null) {
            return;
        }
        // Full pad: left/right sticks, A/B/X/Y, D-pad, LB/RB, LT/RT and
        // BACK/START. TouchControlsView owns all pointer tracking and sends
        // the XInput state through touch_gamepad_jni.cpp.
        //
        // Historical caveat: the 2026-11-10 bisect reported that a build with
        // this full overlay never reached Bink decode (no LENTO read), while a
        // minimal-buttons build did (docs/ANDROID_BORDERLANDS2_COMPLETION_PLAN.md
        // "Wire full touch controls ... behind a cvar default off"). Verify the
        // boot log after the first install; the legacy A/START hotspots below
        // keep the adb menu tools independent of the Canvas pad.
        controls = new TouchControlsView(this);
        controls.setHost(this);
        mLayout.addView(controls, new RelativeLayout.LayoutParams(
                RelativeLayout.LayoutParams.MATCH_PARENT,
                RelativeLayout.LayoutParams.MATCH_PARENT));

        // Editor toolbar (size/show-hide/reset/settings/done), hidden in play.
        toolbar = buildToolbar();
        RelativeLayout.LayoutParams toolbarParams = new RelativeLayout.LayoutParams(
                RelativeLayout.LayoutParams.WRAP_CONTENT,
                RelativeLayout.LayoutParams.WRAP_CONTENT);
        toolbarParams.addRule(RelativeLayout.ALIGN_PARENT_BOTTOM);
        toolbarParams.addRule(RelativeLayout.CENTER_HORIZONTAL);
        toolbarParams.setMargins(0, 0, 0, dp(12));
        toolbar.setVisibility(View.GONE);
        mLayout.addView(toolbar, toolbarParams);

        // Bottom-center Home button for opening the config overlay.
        homeButton = new Button(this);
        homeButton.setText("HOME");
        homeButton.setAllCaps(true);
        homeButton.setTextColor(0xCCFFFFFF);
        homeButton.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        homeButton.setMinHeight(0);
        homeButton.setMinimumHeight(0);
        homeButton.setMinWidth(0);
        homeButton.setMinimumWidth(0);
        homeButton.setPadding(dp(14), dp(6), dp(14), dp(6));
        GradientDrawable homeBg = new GradientDrawable();
        homeBg.setColor(0x88121A22);
        homeBg.setCornerRadius(dp(14));
        homeBg.setStroke(dp(1), 0x55FFFFFF);
        homeButton.setBackground(homeBg);
        homeButton.setOnClickListener(v -> toggleConfigOverlay());
        RelativeLayout.LayoutParams homeParams = new RelativeLayout.LayoutParams(
                RelativeLayout.LayoutParams.WRAP_CONTENT,
                RelativeLayout.LayoutParams.WRAP_CONTENT);
        homeParams.addRule(RelativeLayout.ALIGN_PARENT_BOTTOM);
        homeParams.addRule(RelativeLayout.CENTER_HORIZONTAL);
        homeParams.setMargins(0, 0, 0, dp(10));
        mLayout.addView(homeButton, homeParams);

        // Compatibility hotspots for the menu tools. tools/title_watch.py
        // injects START at display (194,1240) and tools/gameplay_watch.py
        // injects A at (654,1239) / docs cite (686,1230). These two targets
        // reproduce the old 72 dp button bounds exactly (START 84..308 x
        // 1104..1356, A 560..812 x 1104..1356 at 560 dpi) but stay invisible;
        // the full pad's left stick sits above them.
        legacyStart = touchHotspot("START", XINPUT_START, dp(64), dp(72), dp(24), dp(24));
        legacyA = touchHotspot("A", XINPUT_A, dp(72), dp(72), dp(160), dp(24));
    }

    /** Transparent, fixed-position touch target used by the adb menu tools. */
    private View touchHotspot(String label, int mask, int width, int height,
                              int leftMargin, int bottomMargin) {
        View hotspot = new View(this);
        hotspot.setBackgroundColor(Color.TRANSPARENT);
        hotspot.setClickable(true);
        hotspot.setFocusable(false);
        hotspot.setContentDescription(label);
        hotspot.setOnTouchListener((v, event) -> {
            Log.i("Borderlands", "BTN hotspot label=" + label + " action=" + event.getAction()
                    + " rawX=" + event.getRawX() + " rawY=" + event.getRawY()
                    + " x=" + event.getX() + " y=" + event.getY()
                    + " event=" + event.getEventTime()
                    + " uptime=" + SystemClock.uptimeMillis());
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    setTouchButton(mask, true, "hotspot", event.getEventTime());
                    break;
                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_CANCEL:
                    setTouchButton(mask, false, "hotspot", event.getEventTime());
                    break;
                default:
                    break;
            }
            return true;
        });
        RelativeLayout.LayoutParams params = new RelativeLayout.LayoutParams(width, height);
        params.addRule(RelativeLayout.ALIGN_PARENT_BOTTOM);
        params.addRule(RelativeLayout.ALIGN_PARENT_START);
        params.setMargins(leftMargin, 0, 0, bottomMargin);
        mLayout.addView(hotspot, params);
        return hotspot;
    }

    private void setTouchButton(int mask, boolean down, String source, long eventTime) {
        // Manual timing probe: log every overlay/key press with both the event
        // timestamp and the injection time so the observed flow can be replayed.
        Log.i("Borderlands", "BTN source=" + source + " mask=0x" + Integer.toHexString(mask)
                + " down=" + (down ? 1 : 0) + " uptime=" + SystemClock.uptimeMillis()
                + " event=" + eventTime);
        int state;
        synchronized (this) {
            if (down) {
                touchButtons |= mask;
            } else {
                touchButtons &= ~mask;
            }
            state = touchButtons;
        }
        if (controls != null) {
            // Merge with the full pad so a held A/START is not clobbered when
            // a stick or trigger update arrives from TouchControlsView.
            controls.setExternalButtons(state);
        } else {
            rex_sdl_set_touch_gamepad_state((short) state, (short) 0, (short) 0,
                    (short) 0, (short) 0, (byte) 0, (byte) 0);
        }
    }

    private void releaseTouchState() {
        int held;
        synchronized (this) {
            held = touchButtons;
            touchButtons = 0;
        }
        if (controls != null) {
            controls.onHostPause();
        } else if (held != 0) {
            // Only when the legacy path actually drove the native state.
            rex_sdl_set_touch_gamepad_state((short) 0, (short) 0, (short) 0,
                    (short) 0, (short) 0, (byte) 0, (byte) 0);
        }
    }

    /**
     * Shows a short toast requested by native code (SDK pipeline-cache
     * startup shader translation / pipeline preload; see
     * shader_toast_jni.cpp). Called via JNI from an arbitrary thread, so
     * the toast itself is posted to the UI thread. Best-effort only: any
     * failure is logged and ignored, never propagated into native code.
     */
    public void showShaderToast(final String message) {
        if (message == null || message.isEmpty() || isFinishing() || isDestroyed()) {
            return;
        }
        runOnUiThread(() -> {
            try {
                Toast.makeText(this, message, Toast.LENGTH_LONG).show();
            } catch (Exception exc) {
                Log.w(TAG, "[shader-toast] could not show toast", exc);
            }
        });
    }

    private void toggleConfigOverlay() {
        if (configDialog != null && configDialog.isShowing()) {
            configDialog.dismiss();
            configDialog = null;
            return;
        }
        releaseTouchState();
        configDialog = ConfigOverlayDialog.show(
                this,
                homeDir,
                true,
                new ConfigOverlayDialog.InGameActions() {
                    @Override
                    public void onEditTouchLayout() {
                        if (controls != null) {
                            controls.setEditing(true);
                        }
                    }

                    @Override
                    public void onControlSettings() {
                        showSettings();
                    }

                    @Override
                    public void onRestartApp() {
                        restartApp();
                    }
                },
                new ConfigOverlayDialog.DriverActions() {
                    @Override
                    public void onPickTurnipZip() {
                        android.content.Intent intent = new android.content.Intent(
                                android.content.Intent.ACTION_OPEN_DOCUMENT);
                        intent.addCategory(android.content.Intent.CATEGORY_OPENABLE);
                        intent.setType("*/*");
                        startActivityForResult(intent, REQ_PICK_TURNIP);
                    }

                    @Override
                    public void onRemoveTurnip() {
                        TurnipDriverManager.remove(getFilesDir());
                        ConfigOverlayDialog.promptRestart(
                                BorderlandsActivity.this,
                                "Stock Driver Selected",
                                "Custom Turnip driver removed. Restart now to use the stock Vulkan driver?",
                                BorderlandsActivity.this::restartApp);
                    }
                },
                new ConfigOverlayDialog.SaveActions() {
                    @Override
                    public void onExportSaves() {
                        android.content.Intent intent = new android.content.Intent(
                                android.content.Intent.ACTION_CREATE_DOCUMENT);
                        intent.addCategory(android.content.Intent.CATEGORY_OPENABLE);
                        intent.setType("application/zip");
                        intent.putExtra(android.content.Intent.EXTRA_TITLE,
                                SaveDataManager.defaultBackupFilename());
                        startActivityForResult(intent, REQ_EXPORT_SAVES);
                    }

                    @Override
                    public void onImportSaves() {
                        android.content.Intent intent = new android.content.Intent(
                                android.content.Intent.ACTION_OPEN_DOCUMENT);
                        intent.addCategory(android.content.Intent.CATEGORY_OPENABLE);
                        intent.setType("*/*");
                        startActivityForResult(intent, REQ_IMPORT_SAVES);
                    }
                },
                () -> configDialog = null);
    }

    private void restartApp() {
        android.content.Intent intent = new android.content.Intent(
                BorderlandsActivity.this, LauncherActivity.class);
        intent.addFlags(android.content.Intent.FLAG_ACTIVITY_NEW_TASK
                | android.content.Intent.FLAG_ACTIVITY_CLEAR_TASK);
        startActivity(intent);
        finish();
        System.exit(0);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, android.content.Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (resultCode != RESULT_OK || data == null) {
            return;
        }
        android.net.Uri uri = data.getData();
        if (uri == null) {
            return;
        }
        if (requestCode == REQ_PICK_TURNIP) {
            try (InputStream in = getContentResolver().openInputStream(uri)) {
                if (in == null) {
                    throw new IllegalStateException("Could not open selected .zip");
                }
                String driverName = TurnipDriverManager.installFromZip(in, getFilesDir());
                Log.i(TAG, "Installed custom Turnip driver from picker: " + driverName);
                ConfigOverlayDialog.promptRestart(
                        this,
                        "Turnip Driver Installed",
                        "Installed " + driverName + ". Restart the game now to apply the new Vulkan driver?",
                        this::restartApp);
            } catch (Exception e) {
                Log.e(TAG, "Custom Turnip driver install failed", e);
                ImmersiveMode.show(new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                        .setTitle("Driver Install Failed")
                        .setMessage(e.getMessage() != null ? e.getMessage() : e.getClass().getSimpleName())
                        .setPositiveButton("OK", null)
                        .create());
            }
        } else if (requestCode == REQ_EXPORT_SAVES) {
            try (java.io.OutputStream out = getContentResolver().openOutputStream(uri)) {
                if (out == null) {
                    throw new IllegalStateException("Could not open destination file");
                }
                int count = SaveDataManager.exportToZip(homeDir, out);
                Log.i(TAG, "Exported " + count + " save file(s)");
                android.widget.Toast.makeText(
                        this,
                        "Exported " + count + " save file(s).",
                        android.widget.Toast.LENGTH_LONG).show();
            } catch (Exception e) {
                Log.e(TAG, "Save data export failed", e);
                ImmersiveMode.show(new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                        .setTitle("Save Export Failed")
                        .setMessage(e.getMessage() != null ? e.getMessage() : e.getClass().getSimpleName())
                        .setPositiveButton("OK", null)
                        .create());
            }
        } else if (requestCode == REQ_IMPORT_SAVES) {
            try (InputStream in = getContentResolver().openInputStream(uri)) {
                if (in == null) {
                    throw new IllegalStateException("Could not open selected .zip");
                }
                int count = SaveDataManager.importFromZip(in, homeDir);
                Log.i(TAG, "Imported " + count + " save file(s)");
                ConfigOverlayDialog.promptRestart(
                        this,
                        "Save Data Imported",
                        "Imported " + count + " save file(s). Restart the game now to load the imported saves?",
                        this::restartApp);
            } catch (Exception e) {
                Log.e(TAG, "Save data import failed", e);
                ImmersiveMode.show(new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                        .setTitle("Save Import Failed")
                        .setMessage(e.getMessage() != null ? e.getMessage() : e.getClass().getSimpleName())
                        .setPositiveButton("OK", null)
                        .create());
            }
        }
    }

    private int dp(int v) {
        return (int) (v * getResources().getDisplayMetrics().density + 0.5f);
    }
}

