package com.borderlands.recomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.util.TypedValue;
import android.view.ContextThemeWrapper;
import android.view.Gravity;
import android.view.View;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Spinner;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;

/**
 * Shared config overlay dialog for editing files/home/borderlands.toml.
 * Shown pre-launch from LauncherActivity or in-game from BorderlandsActivity
 * (bottom-center Home button, controller Home button, or Android Back button).
 */
public final class ConfigOverlayDialog {
    private static final String[] READBACK_OPTIONS = {"fast", "none", "full"};
    private static final String[] THREAD_LABELS = {"Auto (-1)", "Sync (0)", "1", "2", "4"};
    private static final int[] THREAD_VALUES = {-1, 0, 1, 2, 4};

    public interface InGameActions {
        void onEditTouchLayout();
        void onControlSettings();
        void onRestartApp();
    }

    public interface DriverActions {
        void onPickTurnipZip();
        void onRemoveTurnip();
    }

    public static void promptRestart(Activity activity, String title, String message, Runnable onRestart) {
        new AlertDialog.Builder(activity, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(title)
                .setMessage(message)
                .setPositiveButton("Restart Now", (d, w) -> {
                    if (onRestart != null) onRestart.run();
                })
                .setNegativeButton("Later", null)
                .show();
    }

    private ConfigOverlayDialog() {
    }

    public static AlertDialog show(Activity activity,
                                   File homeDir,
                                   boolean inGame,
                                   InGameActions actions,
                                   DriverActions driverActions,
                                   Runnable onDismiss) {
        ConfigStore store = ConfigStore.load(homeDir);
        Context themed = new ContextThemeWrapper(
                activity, android.R.style.Theme_DeviceDefault_Dialog_Alert);

        ScrollView scroll = new ScrollView(themed);
        LinearLayout panel = new LinearLayout(themed);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(dp(activity, 20), dp(activity, 12), dp(activity, 20), dp(activity, 12));
        scroll.addView(panel);

        // Presets row
        panel.addView(sectionHeader(themed, "Presets"));
        LinearLayout presetRow = new LinearLayout(themed);
        presetRow.setOrientation(LinearLayout.HORIZONTAL);
        presetRow.setGravity(Gravity.CENTER_HORIZONTAL);
        panel.addView(presetRow);

        // Controls bound to store
        Switch swRbSwap = makeSwitch(themed, "Turnip R/B color swap fix", store.rbSwap);
        Switch swNoMsaa = makeSwitch(themed, "Disable MSAA (faster)", store.noMsaa);
        Switch swAsync = makeSwitch(themed, "Async shader compilation", store.asyncShaders);
        Switch swThreads = makeSwitch(themed, "Helper threads on little cores", store.threadPlacement);
        Switch swIntro = makeSwitch(themed, "Skip startup intro movies", store.introSkip);
        Switch swNewGameIntro = makeSwitch(themed, "Skip New Game intro movie", store.newGameIntroSkip);
        Switch swPerf = makeSwitch(themed, "Performance baseline logging", store.perfBaseline);

        Spinner spReadback = makeSpinner(themed, READBACK_OPTIONS,
                indexOf(READBACK_OPTIONS, store.readbackResolve));
        Spinner spPipeThreads = makeSpinner(themed, THREAD_LABELS,
                indexOfInt(THREAD_VALUES, store.pipelineThreads));

        Runnable syncUi = () -> {
            swRbSwap.setChecked(store.rbSwap);
            swNoMsaa.setChecked(store.noMsaa);
            swAsync.setChecked(store.asyncShaders);
            swThreads.setChecked(store.threadPlacement);
            swIntro.setChecked(store.introSkip);
            swNewGameIntro.setChecked(store.newGameIntroSkip);
            swPerf.setChecked(store.perfBaseline);
            spReadback.setSelection(indexOf(READBACK_OPTIONS, store.readbackResolve));
            spPipeThreads.setSelection(indexOfInt(THREAD_VALUES, store.pipelineThreads));
        };

        presetRow.addView(smallButton(activity, "Balanced", 0xFF2A3440, v -> {
            store.applyPreset("balanced");
            syncUi.run();
        }));
        presetRow.addView(smallButton(activity, "Performance", 0xFF2A3440, v -> {
            store.applyPreset("performance");
            syncUi.run();
        }));
        presetRow.addView(smallButton(activity, "Compatibility", 0xFF2A3440, v -> {
            store.applyPreset("compatibility");
            syncUi.run();
        }));

        // Graphics & Performance
        panel.addView(sectionHeader(activity, "Graphics & Performance (restart to apply)"));
        swRbSwap.setOnCheckedChangeListener((b, on) -> store.rbSwap = on);
        swNoMsaa.setOnCheckedChangeListener((b, on) -> store.noMsaa = on);
        swAsync.setOnCheckedChangeListener((b, on) -> store.asyncShaders = on);
        swThreads.setOnCheckedChangeListener((b, on) -> store.threadPlacement = on);
        swIntro.setOnCheckedChangeListener((b, on) -> store.introSkip = on);
        swNewGameIntro.setOnCheckedChangeListener((b, on) -> store.newGameIntroSkip = on);
        swPerf.setOnCheckedChangeListener((b, on) -> store.perfBaseline = on);

        spReadback.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                store.readbackResolve = READBACK_OPTIONS[pos];
            }
            @Override
            public void onNothingSelected(AdapterView<?> p) {}
        });
        spPipeThreads.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                store.pipelineThreads = THREAD_VALUES[pos];
            }
            @Override
            public void onNothingSelected(AdapterView<?> p) {}
        });

        panel.addView(swRbSwap);
        panel.addView(swNoMsaa);
        panel.addView(labeledRow(activity, "Readback resolve", spReadback));
        panel.addView(swAsync);
        panel.addView(labeledRow(activity, "Pipeline compile threads", spPipeThreads));
        panel.addView(swThreads);
        panel.addView(swIntro);
        panel.addView(swNewGameIntro);
        panel.addView(swPerf);

        AlertDialog.Builder builder = new AlertDialog.Builder(
                activity, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle("Borderlands 2 Settings")
                .setView(scroll)
                .setNegativeButton("Close", null);

        AlertDialog[] holder = new AlertDialog[1];

        // GPU Driver section (available both pre-launch and in-game)
        boolean turnipInstalled = TurnipDriverManager.isInstalled(activity.getFilesDir());
        panel.addView(sectionHeader(themed, "GPU Driver: "
                + (turnipInstalled ? "Custom Turnip" : "Stock Vulkan")));
        LinearLayout driverRow = new LinearLayout(themed);
        driverRow.setOrientation(LinearLayout.HORIZONTAL);
        driverRow.setGravity(Gravity.CENTER_HORIZONTAL);
        if (driverActions != null) {
            driverRow.addView(smallButton(activity, "Install Turnip (.zip)", 0xFF2A3440, v -> {
                if (holder[0] != null) holder[0].dismiss();
                driverActions.onPickTurnipZip();
            }));
            if (turnipInstalled) {
                driverRow.addView(smallButton(activity, "Use Stock Driver", 0xFF4A2C2A, v -> {
                    if (holder[0] != null) holder[0].dismiss();
                    driverActions.onRemoveTurnip();
                }));
            }
        }
        panel.addView(driverRow);

        if (inGame) {
            panel.addView(sectionHeader(activity, "Game & Controls"));
            LinearLayout gameRow = new LinearLayout(activity);
            gameRow.setOrientation(LinearLayout.HORIZONTAL);
            gameRow.setGravity(Gravity.CENTER_HORIZONTAL);
            if (actions != null) {
                gameRow.addView(smallButton(activity, "Edit Layout", 0xFF2A3440, v -> {
                    if (holder[0] != null) holder[0].dismiss();
                    actions.onEditTouchLayout();
                }));
                gameRow.addView(smallButton(activity, "Touch Controls", 0xFF2A3440, v -> {
                    if (holder[0] != null) holder[0].dismiss();
                    actions.onControlSettings();
                }));
            }
            gameRow.addView(smallButton(activity, "Re-import .iso", 0xFF4A2C2A, v -> {
                if (holder[0] != null) holder[0].dismiss();
                Intent i = new Intent(activity, LauncherActivity.class);
                i.putExtra(LauncherActivity.EXTRA_REIMPORT, true);
                activity.startActivity(i);
                activity.finish();
            }));
            panel.addView(gameRow);

            builder.setPositiveButton("Save & Restart", (d, w) -> {
                if (saveWithToast(activity, homeDir, store) && actions != null) {
                    actions.onRestartApp();
                }
            });
            builder.setNeutralButton("Save", (d, w) -> saveWithToast(activity, homeDir, store));
        } else {
            builder.setPositiveButton("Save", (d, w) -> saveWithToast(activity, homeDir, store));
        }

        if (onDismiss != null) {
            builder.setOnDismissListener(d -> onDismiss.run());
        }

        AlertDialog dialog = builder.create();
        holder[0] = dialog;
        dialog.show();
        return dialog;
    }

    private static boolean saveWithToast(Activity activity, File homeDir, ConfigStore store) {
        try {
            store.save(homeDir);
            Toast.makeText(activity, "Saved borderlands.toml", Toast.LENGTH_SHORT).show();
            return true;
        } catch (Exception e) {
            Toast.makeText(activity, "Save failed: " + e.getMessage(), Toast.LENGTH_LONG).show();
            return false;
        }
    }

    private static TextView sectionHeader(Context a, String text) {
        TextView tv = new TextView(a);
        tv.setText(text);
        tv.setTextColor(0xFFF2A900);
        tv.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        tv.setPadding(0, dp(a, 12), 0, dp(a, 4));
        return tv;
    }

    private static Switch makeSwitch(Context a, String label, boolean checked) {
        Switch s = new Switch(a);
        s.setText(label);
        s.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        s.setChecked(checked);
        s.setPadding(0, dp(a, 6), 0, dp(a, 6));
        return s;
    }

    private static Spinner makeSpinner(Context a, String[] items, int selected) {
        Spinner sp = new Spinner(a);
        ArrayAdapter<String> adapter = new ArrayAdapter<>(
                a, android.R.layout.simple_spinner_item, items);
        adapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        sp.setAdapter(adapter);
        sp.setSelection(Math.max(0, Math.min(items.length - 1, selected)));
        return sp;
    }

    private static View labeledRow(Context a, String label, View control) {
        LinearLayout row = new LinearLayout(a);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(0, dp(a, 6), 0, dp(a, 6));
        TextView tv = new TextView(a);
        tv.setText(label);
        tv.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f);
        tv.setLayoutParams(lp);
        row.addView(tv);
        row.addView(control);
        return row;
    }

    private static Button smallButton(Activity a, String label, int color, View.OnClickListener onClick) {
        Button b = new Button(a);
        b.setText(label);
        b.setAllCaps(false);
        b.setTextColor(Color.WHITE);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        b.setMinHeight(0);
        b.setMinimumHeight(0);
        b.setPadding(dp(a, 12), dp(a, 6), dp(a, 12), dp(a, 6));
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(color);
        bg.setCornerRadius(dp(a, 8));
        b.setBackground(bg);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.setMargins(dp(a, 4), dp(a, 4), dp(a, 4), dp(a, 4));
        b.setLayoutParams(lp);
        b.setOnClickListener(onClick);
        return b;
    }

    private static int indexOf(String[] arr, String val) {
        for (int i = 0; i < arr.length; i++) {
            if (arr[i].equals(val)) return i;
        }
        return 0;
    }

    private static int indexOfInt(int[] arr, int val) {
        for (int i = 0; i < arr.length; i++) {
            if (arr[i] == val) return i;
        }
        return 0;
    }

    private static int dp(Context a, int v) {
        return (int) (v * a.getResources().getDisplayMetrics().density + 0.5f);
    }
}
