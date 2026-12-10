package com.borderlands.recomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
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
    private static final String[] UE3_DRAW_DISTANCE_LABELS =
            {"Default", "50%", "65%", "80%", "100%"};
    private static final int[] UE3_DRAW_DISTANCE_VALUES = {0, 50, 65, 80, 100};
    private static final String[] UE3_DETAIL_MODE_LABELS =
            {"Default", "Low (0)", "Medium (1)", "High (2)"};
    private static final int[] UE3_DETAIL_MODE_VALUES = {-1, 0, 1, 2};
    private static final String[] UE3_DYNAMIC_SHADOWS_LABELS = {"Default", "Off", "On"};
    private static final int[] UE3_DYNAMIC_SHADOWS_VALUES = {-1, 0, 1};
    private static final String[] UE3_POST_PROCESSING_LABELS =
            {"Default", "Off (Faster)", "On"};
    private static final int[] UE3_POST_PROCESSING_VALUES = {-1, 0, 1};
    private static final String[] UE3_PARTICLE_LOD_BIAS_LABELS =
            {"Default", "High (0)", "Medium (1)", "Low (2)"};
    private static final int[] UE3_PARTICLE_LOD_BIAS_VALUES = {-1, 0, 1, 2};
    private static final String[] RENDER_SCALE_LABELS =
            {"100% (native)", "75%", "50% (fastest, blurry)"};
    private static final int[] RENDER_SCALE_VALUES = {100, 75, 50};
    private static final String[] AUDIO_LATENCY_VALUES = {"low", "balanced", "safe"};
    private static final String[] AUDIO_LATENCY_LABELS = {
            "Low (~80 ms, may crackle)", "Balanced (~130 ms)", "Safe (~300 ms, default)"};

    public interface InGameActions {
        void onEditTouchLayout();
        void onControlSettings();
        void onRestartApp();
    }

    public interface DriverActions {
        void onPickTurnipZip();
        void onRemoveTurnip();
    }

    public interface SaveActions {
        void onExportSaves();
        void onImportSaves();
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
                                   SaveActions saveActions,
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
        Switch swAtalhoResolve = makeSwitch(themed,
                "Direct GPU resolve shortcut (faster)", store.atalhoResolve);
        Switch swPerformanceHints = makeSwitch(themed,
                "Android performance hints (ADPF)", store.performanceHints);
        Switch swRtAlign16 = makeSwitch(themed,
                "16-px render target alignment (experimental)", store.rtAlign16);
        Switch swAtalhoRgba16f = makeSwitch(themed,
                "RGBA16F fixed-point GPU resolve (faster)", store.atalhoRgba16f);
        Switch swAtalhoPartialStamp = makeSwitch(themed,
                "Partial resolve stamp (faster)", store.atalhoPartialStampOnly);
        Switch swDescriptorMemo = makeSwitch(themed,
                "Expanded Descriptor Memo (4096)", store.descriptorMemoCapacity != 0);
        Switch swConstantDedupCache = makeSwitch(themed,
                "Constant upload dedup cache (faster)", store.constantDedupCache);

        Spinner spRenderScale = makeSpinner(themed, RENDER_SCALE_LABELS,
                indexOfInt(RENDER_SCALE_VALUES, store.renderScalePct));
        Spinner spReadback = makeSpinner(themed, READBACK_OPTIONS,
                indexOf(READBACK_OPTIONS, store.readbackResolve));
        Spinner spPipeThreads = makeSpinner(themed, THREAD_LABELS,
                indexOfInt(THREAD_VALUES, store.pipelineThreads));
        Spinner spUe3DrawDistance = makeSpinner(themed, UE3_DRAW_DISTANCE_LABELS,
                indexOfInt(UE3_DRAW_DISTANCE_VALUES, store.ue3DrawDistanceScale));
        Spinner spUe3DetailMode = makeSpinner(themed, UE3_DETAIL_MODE_LABELS,
                indexOfInt(UE3_DETAIL_MODE_VALUES, store.ue3DetailMode));
        Spinner spUe3DynamicShadows = makeSpinner(themed, UE3_DYNAMIC_SHADOWS_LABELS,
                indexOfInt(UE3_DYNAMIC_SHADOWS_VALUES, store.ue3DynamicShadows));
        Spinner spUe3PostProcessing = makeSpinner(themed, UE3_POST_PROCESSING_LABELS,
                indexOfInt(UE3_POST_PROCESSING_VALUES, store.ue3PostProcessing));
        Spinner spUe3ParticleLodBias = makeSpinner(themed, UE3_PARTICLE_LOD_BIAS_LABELS,
                indexOfInt(UE3_PARTICLE_LOD_BIAS_VALUES, store.ue3ParticleLodBias));
        Spinner spAudioLatency = makeSpinner(themed, AUDIO_LATENCY_LABELS,
                indexOf(AUDIO_LATENCY_VALUES, store.getAudioLatencyMode()));

        Runnable syncUi = () -> {
            swRbSwap.setChecked(store.rbSwap);
            swNoMsaa.setChecked(store.noMsaa);
            swAsync.setChecked(store.asyncShaders);
            swThreads.setChecked(store.threadPlacement);
            swIntro.setChecked(store.introSkip);
            swNewGameIntro.setChecked(store.newGameIntroSkip);
            swPerf.setChecked(store.perfBaseline);
            swAtalhoResolve.setChecked(store.atalhoResolve);
            swPerformanceHints.setChecked(store.performanceHints);
            swRtAlign16.setChecked(store.rtAlign16);
            swAtalhoRgba16f.setChecked(store.atalhoRgba16f);
            swAtalhoPartialStamp.setChecked(store.atalhoPartialStampOnly);
            swDescriptorMemo.setChecked(store.descriptorMemoCapacity != 0);
            swConstantDedupCache.setChecked(store.constantDedupCache);
            spRenderScale.setSelection(
                    indexOfInt(RENDER_SCALE_VALUES, store.renderScalePct));
            spReadback.setSelection(indexOf(READBACK_OPTIONS, store.readbackResolve));
            spPipeThreads.setSelection(indexOfInt(THREAD_VALUES, store.pipelineThreads));
            spUe3DrawDistance.setSelection(
                    indexOfInt(UE3_DRAW_DISTANCE_VALUES, store.ue3DrawDistanceScale));
            spUe3DetailMode.setSelection(
                    indexOfInt(UE3_DETAIL_MODE_VALUES, store.ue3DetailMode));
            spUe3DynamicShadows.setSelection(
                    indexOfInt(UE3_DYNAMIC_SHADOWS_VALUES, store.ue3DynamicShadows));
            spUe3PostProcessing.setSelection(
                    indexOfInt(UE3_POST_PROCESSING_VALUES, store.ue3PostProcessing));
            spUe3ParticleLodBias.setSelection(
                    indexOfInt(UE3_PARTICLE_LOD_BIAS_VALUES, store.ue3ParticleLodBias));
            spAudioLatency.setSelection(
                    indexOf(AUDIO_LATENCY_VALUES, store.getAudioLatencyMode()));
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
        swAtalhoResolve.setOnCheckedChangeListener((b, on) -> store.atalhoResolve = on);
        swPerformanceHints.setOnCheckedChangeListener((b, on) -> store.performanceHints = on);
        swRtAlign16.setOnCheckedChangeListener((b, on) -> store.rtAlign16 = on);
        swAtalhoRgba16f.setOnCheckedChangeListener((b, on) -> store.atalhoRgba16f = on);
        swAtalhoPartialStamp.setOnCheckedChangeListener((b, on) -> store.atalhoPartialStampOnly = on);
        swDescriptorMemo.setOnCheckedChangeListener(
                (b, on) -> store.descriptorMemoCapacity = on ? 4096 : 0);
        swConstantDedupCache.setOnCheckedChangeListener(
                (b, on) -> store.constantDedupCache = on);

        spRenderScale.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                store.renderScalePct = RENDER_SCALE_VALUES[pos];
            }
            @Override
            public void onNothingSelected(AdapterView<?> p) {}
        });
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
        spUe3DrawDistance.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                store.ue3DrawDistanceScale = UE3_DRAW_DISTANCE_VALUES[pos];
            }
            @Override
            public void onNothingSelected(AdapterView<?> p) {}
        });
        spUe3DetailMode.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                store.ue3DetailMode = UE3_DETAIL_MODE_VALUES[pos];
            }
            @Override
            public void onNothingSelected(AdapterView<?> p) {}
        });
        spUe3DynamicShadows.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                store.ue3DynamicShadows = UE3_DYNAMIC_SHADOWS_VALUES[pos];
            }
            @Override
            public void onNothingSelected(AdapterView<?> p) {}
        });
        spUe3PostProcessing.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                store.ue3PostProcessing = UE3_POST_PROCESSING_VALUES[pos];
            }
            @Override
            public void onNothingSelected(AdapterView<?> p) {}
        });
        spUe3ParticleLodBias.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                store.ue3ParticleLodBias = UE3_PARTICLE_LOD_BIAS_VALUES[pos];
            }
            @Override
            public void onNothingSelected(AdapterView<?> p) {}
        });
        spAudioLatency.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                store.setAudioLatencyMode(AUDIO_LATENCY_VALUES[pos]);
            }
            @Override
            public void onNothingSelected(AdapterView<?> p) {}
        });

        panel.addView(settingRow(activity, "Turnip R/B color swap fix",
                "Swaps red and blue channels at presentation to correct Turnip colors. "
                        + "Disable it if your driver already shows correct colors.", swRbSwap));
        panel.addView(settingRow(activity, "Disable MSAA",
                "Turns off multisample anti-aliasing to reduce GPU work; edges can look more jagged.",
                swNoMsaa));
        panel.addView(settingRow(activity, "Render resolution (experimental, restart to apply)",
                "Experimental: draws the 3D scene at 75% or 50% and stretches it back: much less GPU work, "
                        + "softer image. 100% is native. Effects that read the scene (post-processing) "
                        + "may look smeared at lower scales.",
                spRenderScale));
        panel.addView(settingRow(activity, "Readback resolve",
                "Controls GPU readback resolution: Fast is optimized, None skips it, "
                        + "and Full uses the conservative path.", spReadback));
        panel.addView(settingRow(activity, "Async shader compilation",
                "Builds shaders in the background to reduce rendering stalls; "
                        + "newly encountered effects may appear late.", swAsync));
        panel.addView(settingRow(activity, "Pipeline compile threads",
                "Sets the Vulkan pipeline compiler worker count. Auto chooses a count; "
                        + "Sync compiles on the calling thread.", spPipeThreads));
        panel.addView(settingRow(activity, "Helper threads on little cores",
                "Moves selected lightweight helpers to efficiency cores; game, renderer, "
                        + "streaming, and pipeline threads remain scheduler-managed.", swThreads));
        panel.addView(settingRow(activity, "Skip startup intro movies",
                "Skips startup logo movies so the game reaches the title screen sooner.", swIntro));
        panel.addView(settingRow(activity, "Skip New Game intro movie",
                "Skips the MegaIntro cinematic when starting a new game.", swNewGameIntro));
        panel.addView(settingRow(activity, "Performance baseline logging",
                "Writes periodic performance metrics to the runtime log for profiling; "
                        + "leave it off during normal play.", swPerf));
        panel.addView(settingRow(activity, "Direct GPU resolve shortcut (faster)",
                "Uses a direct GPU resolve shortcut instead of the readback path; "
                        + "can reduce presentation stalls.", swAtalhoResolve));
        panel.addView(settingRow(activity, "Android performance hints (ADPF)",
                "Reports Android performance hints (ADPF) to help the system "
                        + "schedule CPU/GPU resources during gameplay.", swPerformanceHints));
        panel.addView(settingRow(activity, "16-px render target alignment (experimental)",
                "Aligns render targets to 16 pixels; experimental, leave it off "
                        + "if you see artifacts.", swRtAlign16));
        panel.addView(settingRow(activity, "RGBA16F fixed-point GPU resolve (faster)",
                "Uses the fixed-point RGBA16F resolve path for bloom/downscale "
                        + "effects; can reduce presentation stalls in combat.", swAtalhoRgba16f));
        panel.addView(settingRow(activity, "Partial resolve stamp (faster)",
                "For partial GPU resolve shortcuts, stamps the pooled parts onto the "
                        + "resident texture instead of reloading the whole guest texture; "
                        + "removes full-frame reloads in the inventory screen.", swAtalhoPartialStamp));
        panel.addView(settingRow(activity, "Expanded Descriptor Memo (4096)",
                "Expands the texture descriptor memo from the legacy 512 entries "
                        + "to 4096 entries; can reduce descriptor writes in combat.", swDescriptorMemo));
        panel.addView(settingRow(activity, "Constant upload dedup cache (faster)",
                "Caches repeated System+Fetch constant uploads within a frame "
                        + "to reduce upload work.", swConstantDedupCache));
        panel.addView(settingRow(activity, "UE3 draw distance scale (experimental)",
                "Experimental: scales UE3 MaxDrawDistanceScale (and the foliage draw radius). "
                        + "Default keeps the game setting; lower percentages can "
                        + "improve performance.", spUe3DrawDistance));
        panel.addView(settingRow(activity, "UE3 detail mode (experimental)",
                "Experimental: sets UE3 DetailMode to Low, Medium, or High. Default keeps "
                        + "the game setting.", spUe3DetailMode));
        panel.addView(settingRow(activity, "UE3 dynamic shadows (experimental)",
                "Experimental: turns UE3 dynamic shadows off or on. Default keeps the game "
                        + "setting; Off can improve performance but may cause crashes or "
                        + "visual issues on some drivers.", spUe3DynamicShadows));
        panel.addView(settingRow(activity, "UE3 Post-Processing (experimental)",
                "Experimental: turns UE3 post-processing effects (motion blur, depth of field, "
                        + "ambient occlusion, bloom, light shafts, distortion, and "
                        + "fog volumes) off or on. Default keeps the game setting; "
                        + "Off can improve performance.", spUe3PostProcessing));
        panel.addView(settingRow(activity, "UE3 Particle Detail (experimental)",
                "Experimental: sets UE3 particle detail via ParticleLODBias: High (0), "
                        + "Medium (1), or Low (2). Default keeps the game setting; "
                        + "Low reduces particle work.", spUe3ParticleLodBias));
        panel.addView(settingRow(activity, "Audio Latency",
                "Controls audio buffering: Low is most responsive but may crackle; "
                        + "Safe uses larger buffers (~300 ms) and is best for low-end devices.",
                spAudioLatency));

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

        // Save Data section (available both pre-launch and in-game)
        if (saveActions != null) {
            boolean hasSaves = SaveDataManager.hasSaveData(homeDir);
            panel.addView(sectionHeader(themed, "Save Data"));
            LinearLayout saveRow = new LinearLayout(themed);
            saveRow.setOrientation(LinearLayout.HORIZONTAL);
            saveRow.setGravity(Gravity.CENTER_HORIZONTAL);
            Button exportBtn = smallButton(activity, "Export Saves (.zip)", 0xFF2A3440, v -> {
                if (holder[0] != null) holder[0].dismiss();
                saveActions.onExportSaves();
            });
            exportBtn.setEnabled(hasSaves);
            if (!hasSaves) {
                exportBtn.setAlpha(0.45f);
            }
            saveRow.addView(exportBtn);
            saveRow.addView(smallButton(activity, "Import Saves (.zip)", 0xFF2A3440, v -> {
                if (holder[0] != null) holder[0].dismiss();
                saveActions.onImportSaves();
            }));
            panel.addView(saveRow);
        }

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

    private static Switch makeSwitch(Context a, String title, boolean checked) {
        Switch s = new Switch(a);
        s.setContentDescription(title);
        s.setChecked(checked);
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

    private static View settingRow(Context a, String title, String hint, View control) {
        LinearLayout row = new LinearLayout(a);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(0, dp(a, 8), 0, dp(a, 8));

        LinearLayout text = new LinearLayout(a);
        text.setOrientation(LinearLayout.VERTICAL);
        text.setPadding(0, 0, dp(a, 16), 0);
        LinearLayout.LayoutParams textParams = new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f);
        text.setLayoutParams(textParams);

        TextView titleView = new TextView(a);
        titleView.setText(title);
        titleView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        titleView.setTypeface(titleView.getTypeface(), Typeface.BOLD);
        text.addView(titleView);

        TextView hintView = new TextView(a);
        hintView.setText(hint);
        hintView.setTextColor(0xB3FFFFFF);
        hintView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        hintView.setPadding(0, dp(a, 2), 0, 0);
        text.addView(hintView);

        row.addView(text);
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
