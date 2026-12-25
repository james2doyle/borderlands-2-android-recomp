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
import java.util.ArrayList;
import java.util.List;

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
    private static final String[] UE3_PARTICLE_LOD_BIAS_LABELS =
            {"Default", "High (0)", "Medium (1)", "Low (2)"};
    private static final int[] UE3_PARTICLE_LOD_BIAS_VALUES = {-1, 0, 1, 2};
    private static final String[] UE3_BOOL_LABELS = {"Default", "Off", "On"};
    private static final int[] UE3_BOOL_VALUES = {-1, 0, 1};
    private static final String[] UE3_TEXTURE_QUALITY_LABELS =
            {"Default", "Low (0)", "Medium (1)", "High (2)"};
    private static final int[] UE3_TEXTURE_QUALITY_VALUES = {-1, 0, 1, 2};
    private static final String[] UE3_VIEW_DISTANCE_LABELS =
            {"Default", "Low (0)", "Medium (1)", "High (2)", "Ultra (3)"};
    private static final int[] UE3_VIEW_DISTANCE_VALUES = {-1, 0, 1, 2, 3};
    private static final String[] UE3_MAX_ANISOTROPY_LABELS =
            {"Default", "1x", "2x", "4x", "8x", "16x"};
    private static final int[] UE3_MAX_ANISOTROPY_VALUES = {-1, 1, 2, 4, 8, 16};
    private static final String[] UE3_SHADOW_CASCADES_LABELS =
            {"Default", "1", "2", "3", "4"};
    private static final int[] UE3_SHADOW_CASCADES_VALUES = {-1, 1, 2, 3, 4};
    private static final String[] UE3_MAX_SHADOW_RESOLUTION_LABELS =
            {"Default", "512", "768", "1024", "1536", "2048"};
    private static final int[] UE3_MAX_SHADOW_RESOLUTION_VALUES =
            {-1, 512, 768, 1024, 1536, 2048};
    private static final String[] UE3_SHADOW_DISTANCE_MULTIPLIER_LABELS =
            {"Default", "0.5x (50%)", "0.7x (70%)", "1.0x (100%)", "1.3x (130%)",
                    "1.5x (150%)", "2.0x (200%)"};
    private static final int[] UE3_SHADOW_DISTANCE_MULTIPLIER_VALUES =
            {0, 50, 70, 100, 130, 150, 200};
    private static final String[] UE3_NUMBER_OF_DECALS_LABELS =
            {"Default", "Low (0)", "Medium (1)", "High (2)"};
    private static final int[] UE3_NUMBER_OF_DECALS_VALUES = {-1, 0, 1, 2};
    private static final String[] UE3_DECAL_CULL_SCALE_LABELS =
            {"Default", "0.2x (20%)", "0.4x (40%)", "0.6x (60%)", "0.8x (80%)",
                    "1.0x (100%)"};
    private static final int[] UE3_DECAL_CULL_SCALE_VALUES = {0, 20, 40, 60, 80, 100};
    private static final String[] UE3_SKELETAL_LOD_LABELS =
            {"Default", "-2", "-1", "0", "+1", "+2"};
    private static final int[] UE3_SKELETAL_LOD_VALUES = {-99, -2, -1, 0, 1, 2};

    private interface IntGetter {
        int get(ConfigStore store);
    }

    private interface IntSetter {
        void set(ConfigStore store, int value);
    }

    private static final class Ue3Choice {
        final String title;
        final String hint;
        final String[] labels;
        final int[] values;
        final IntGetter getter;
        final IntSetter setter;
        Spinner spinner;

        Ue3Choice(String title, String hint, String[] labels, int[] values,
                  IntGetter getter, IntSetter setter) {
            this.title = title;
            this.hint = hint;
            this.labels = labels;
            this.values = values;
            this.getter = getter;
            this.setter = setter;
        }
    }
    private static final String[] RENDER_SCALE_LABELS =
            {"100% (native)", "75%", "50% (fastest, blurry)"};
    private static final int[] RENDER_SCALE_VALUES = {100, 75, 50};
    private static final String[] PRESENT_SCALE_LABELS =
            {"100% (full frame)", "75%", "50% (fastest, softest)"};
    private static final int[] PRESENT_SCALE_VALUES = {100, 75, 50};
    private static final String[] PRESENT_EFFECT_VALUES = {
            ConfigStore.PRESENT_EFFECT_BILINEAR,
            ConfigStore.PRESENT_EFFECT_CAS,
            ConfigStore.PRESENT_EFFECT_FSR};
    private static final String[] PRESENT_EFFECT_LABELS = {
            "Bilinear (stock)", "CAS (sharpen)", "FSR 1 EASU + RCAS"};
    private static final double[] PRESENT_FSR_SHARPNESS_PRESETS =
            {0.0, 0.1, 0.2, 0.3, 0.5, 0.75, 1.0, 1.5, 2.0};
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
        ImmersiveMode.show(new AlertDialog.Builder(activity, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(title)
                .setMessage(message)
                .setPositiveButton("Restart Now", (d, w) -> {
                    if (onRestart != null) onRestart.run();
                })
                .setNegativeButton("Later", null)
                .create());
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
        final double currentPresentSharpness =
                ConfigStore.sanitizePresentFsrSharpness(store.presentFsrSharpnessReduction);
        final double[] presentSharpnessValues =
                presentSharpnessValues(currentPresentSharpness);
        final String[] presentSharpnessLabels =
                presentSharpnessLabels(presentSharpnessValues);
        Spinner spPresentEffect = makeSpinner(themed, PRESENT_EFFECT_LABELS,
                indexOf(PRESENT_EFFECT_VALUES,
                        ConfigStore.sanitizePresentEffect(store.presentEffect)));
        Spinner spPresentSharpness = makeSpinner(themed, presentSharpnessLabels,
                indexOfDouble(presentSharpnessValues, currentPresentSharpness));
        Switch swPresentDither = makeSwitch(themed, "Output dithering", store.presentDither);
        Spinner spPresentScale = makeSpinner(themed, PRESENT_SCALE_LABELS,
                indexOfInt(PRESENT_SCALE_VALUES,
                        ConfigStore.sanitizePresentScalePct(store.presentScalePct)));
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
        Spinner spUe3ParticleLodBias = makeSpinner(themed, UE3_PARTICLE_LOD_BIAS_LABELS,
                indexOfInt(UE3_PARTICLE_LOD_BIAS_VALUES, store.ue3ParticleLodBias));
        List<Ue3Choice> ue3Choices = buildUe3Choices();
        for (Ue3Choice choice : ue3Choices) {
            choice.spinner = makeSpinner(themed, choice.labels,
                    indexOfInt(choice.values, choice.getter.get(store)));
        }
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
            spPresentEffect.setSelection(indexOf(PRESENT_EFFECT_VALUES,
                    ConfigStore.sanitizePresentEffect(store.presentEffect)));
            spPresentSharpness.setSelection(indexOfDouble(presentSharpnessValues,
                    ConfigStore.sanitizePresentFsrSharpness(
                            store.presentFsrSharpnessReduction)));
            swPresentDither.setChecked(store.presentDither);
            spPresentScale.setSelection(indexOfInt(PRESENT_SCALE_VALUES,
                    ConfigStore.sanitizePresentScalePct(store.presentScalePct)));
            spReadback.setSelection(indexOf(READBACK_OPTIONS, store.readbackResolve));
            spPipeThreads.setSelection(indexOfInt(THREAD_VALUES, store.pipelineThreads));
            spUe3DrawDistance.setSelection(
                    indexOfInt(UE3_DRAW_DISTANCE_VALUES, store.ue3DrawDistanceScale));
            spUe3DetailMode.setSelection(
                    indexOfInt(UE3_DETAIL_MODE_VALUES, store.ue3DetailMode));
            spUe3DynamicShadows.setSelection(
                    indexOfInt(UE3_DYNAMIC_SHADOWS_VALUES, store.ue3DynamicShadows));
            spUe3ParticleLodBias.setSelection(
                    indexOfInt(UE3_PARTICLE_LOD_BIAS_VALUES, store.ue3ParticleLodBias));
            for (Ue3Choice choice : ue3Choices) {
                choice.spinner.setSelection(
                        indexOfInt(choice.values, choice.getter.get(store)));
            }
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
        spPresentEffect.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                store.presentEffect = PRESENT_EFFECT_VALUES[pos];
            }
            @Override
            public void onNothingSelected(AdapterView<?> p) {}
        });
        spPresentSharpness.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                store.presentFsrSharpnessReduction = presentSharpnessValues[pos];
            }
            @Override
            public void onNothingSelected(AdapterView<?> p) {}
        });
        swPresentDither.setOnCheckedChangeListener(
                (b, on) -> store.presentDither = on);
        spPresentScale.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                store.presentScalePct = PRESENT_SCALE_VALUES[pos];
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
        spUe3ParticleLodBias.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                store.ue3ParticleLodBias = UE3_PARTICLE_LOD_BIAS_VALUES[pos];
            }
            @Override
            public void onNothingSelected(AdapterView<?> p) {}
        });
        for (Ue3Choice choice : ue3Choices) {
            choice.spinner.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
                @Override
                public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                    choice.setter.set(store, choice.values[pos]);
                }
                @Override
                public void onNothingSelected(AdapterView<?> p) {}
            });
        }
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
        panel.addView(settingRow(activity, "Present scale (restart to apply)",
                "Scales the final presented frame, not the 3D scene. Example: on a 3200x1440 "
                        + "screen, 75% presents a 2400x1080 frame (3D still renders at the guest "
                        + "1280x720 unless Render resolution/gpu_escala_render is lowered) and "
                        + "Android stretches it to the screen; use Render resolution to cut 3D "
                        + "work and Present scale to cut present/upscaler cost. Text and UI "
                        + "look softer at lower scales; 100% is the full frame.",
                spPresentScale));
        panel.addView(settingRow(activity, "Present upscaler (restart to apply)",
                "Bilinear is stock. CAS and FSR 1 (EASU + RCAS) sharpen the final "
                        + "guest-output copy when it is scaled to your screen; restart the game "
                        + "after changing. This runs after rendering and does not undo the soft "
                        + "stretch from Render resolution below 100%.", spPresentEffect));
        panel.addView(settingRow(activity, "FSR sharpness reduction (restart to apply)",
                "RCAS sharpness in stops for the FSR 1 upscaler: 0.0 is sharpest, "
                        + "0.2 is the default, 2.0 is softest. Used only when Present upscaler "
                        + "is FSR 1.", spPresentSharpness));
        panel.addView(settingRow(activity, "Output dithering (restart to apply)",
                "Adds dithering in the final present pass to reduce color banding; "
                        + "off by default.", swPresentDither));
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
        panel.addView(sectionHeader(activity, "UE3 Graphics (experimental, restart to apply)"));
        LinearLayout ue3ResetRow = new LinearLayout(themed);
        ue3ResetRow.setOrientation(LinearLayout.HORIZONTAL);
        ue3ResetRow.setGravity(Gravity.CENTER_HORIZONTAL);
        ue3ResetRow.addView(smallButton(activity, "Reset UE3 to Defaults", 0xFF4A2C2A, v -> {
            store.resetUe3Defaults();
            syncUi.run();
        }));
        panel.addView(ue3ResetRow);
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
        panel.addView(settingRow(activity, "UE3 Particle Detail (experimental)",
                "Experimental: sets UE3 particle detail via ParticleLODBias: High (0), "
                        + "Medium (1), or Low (2). Default keeps the game setting; "
                        + "Low reduces particle work.", spUe3ParticleLodBias));
        for (Ue3Choice choice : ue3Choices) {
            panel.addView(settingRow(activity, choice.title, choice.hint, choice.spinner));
        }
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
        ImmersiveMode.show(dialog);
        return dialog;
    }

    private static Ue3Choice ue3Bool(String title, String hint,
                                     IntGetter getter, IntSetter setter) {
        return new Ue3Choice(title, hint, UE3_BOOL_LABELS, UE3_BOOL_VALUES, getter, setter);
    }

    private static List<Ue3Choice> buildUe3Choices() {
        List<Ue3Choice> choices = new ArrayList<>();
        choices.add(ue3Bool("UE3 Motion Blur", "Per-effect override for MotionBlur. Default preserves the game setting.",
                s -> s.ue3MotionBlur, (s, v) -> s.ue3MotionBlur = v));
        choices.add(ue3Bool("UE3 Depth of Field", "Per-effect override for DepthOfField. Default preserves the game setting.",
                s -> s.ue3DepthOfField, (s, v) -> s.ue3DepthOfField = v));
        choices.add(ue3Bool("UE3 Ambient Occlusion", "Per-effect override for AmbientOcclusion. Default preserves the game setting.",
                s -> s.ue3AmbientOcclusion, (s, v) -> s.ue3AmbientOcclusion = v));
        choices.add(ue3Bool("UE3 Bloom", "Per-effect override for Bloom. Default preserves the game setting.",
                s -> s.ue3Bloom, (s, v) -> s.ue3Bloom = v));
        choices.add(ue3Bool("UE3 Light Shafts", "Per-effect override for bAllowLightShafts. Default preserves the game setting.",
                s -> s.ue3AllowLightShafts, (s, v) -> s.ue3AllowLightShafts = v));
        choices.add(ue3Bool("UE3 Distortion", "Per-effect override for Distortion. Default preserves the game setting.",
                s -> s.ue3Distortion, (s, v) -> s.ue3Distortion = v));
        choices.add(ue3Bool("UE3 Fog Volumes", "Per-effect override for FogVolumes. Default preserves the game setting.",
                s -> s.ue3FogVolumes, (s, v) -> s.ue3FogVolumes = v));
        choices.add(ue3Bool("UE3 Filtered Distortion", "Per-effect override for FilteredDistortion.",
                s -> s.ue3FilteredDistortion, (s, v) -> s.ue3FilteredDistortion = v));
        choices.add(ue3Bool("UE3 Lens Flares", "Per-effect override for LensFlares.",
                s -> s.ue3LensFlares, (s, v) -> s.ue3LensFlares = v));
        choices.add(ue3Bool("UE3 Radial Blur", "Per-effect override for AllowRadialBlur.",
                s -> s.ue3AllowRadialBlur, (s, v) -> s.ue3AllowRadialBlur = v));
        choices.add(ue3Bool("UE3 Subsurface Scattering", "Per-effect override for AllowSubsurfaceScattering.",
                s -> s.ue3AllowSubsurfaceScattering, (s, v) -> s.ue3AllowSubsurfaceScattering = v));
        choices.add(ue3Bool("UE3 Dynamic Lights", "Per-effect override for DynamicLights.",
                s -> s.ue3DynamicLights, (s, v) -> s.ue3DynamicLights = v));
        choices.add(ue3Bool("UE3 Light Environment Shadows", "Per-effect override for LightEnvironmentShadows.",
                s -> s.ue3LightEnvironmentShadows, (s, v) -> s.ue3LightEnvironmentShadows = v));
        choices.add(ue3Bool("UE3 SH Secondary Lighting", "Per-effect override for SHSecondaryLighting.",
                s -> s.ue3ShSecondaryLighting, (s, v) -> s.ue3ShSecondaryLighting = v));
        choices.add(ue3Bool("UE3 Static Decals", "Per-effect override for StaticDecals.",
                s -> s.ue3StaticDecals, (s, v) -> s.ue3StaticDecals = v));
        choices.add(ue3Bool("UE3 Dynamic Decals", "Per-effect override for DynamicDecals.",
                s -> s.ue3DynamicDecals, (s, v) -> s.ue3DynamicDecals = v));
        choices.add(ue3Bool("UE3 Unbatched Decals", "Per-effect override for UnbatchedDecals.",
                s -> s.ue3UnbatchedDecals, (s, v) -> s.ue3UnbatchedDecals = v));
        choices.add(ue3Bool("UE3 Foreground Shadows on World", "Per-effect override for bEnableForegroundShadowsOnWorld.",
                s -> s.ue3ForegroundShadowsOnWorld, (s, v) -> s.ue3ForegroundShadowsOnWorld = v));
        choices.add(ue3Bool("UE3 Hardware Shadow Filtering", "Per-effect override for bAllowHardwareShadowFiltering.",
                s -> s.ue3HardwareShadowFiltering, (s, v) -> s.ue3HardwareShadowFiltering = v));
        choices.add(ue3Bool("UE3 Whole-Scene Dominant Shadows", "Per-effect override for bAllowWholeSceneDominantShadows.",
                s -> s.ue3WholeSceneDominantShadows, (s, v) -> s.ue3WholeSceneDominantShadows = v));
        choices.add(ue3Bool("UE3 High-Precision G-Buffers", "Per-effect override for HighPrecisionGBuffers.",
                s -> s.ue3HighPrecisionGBuffers, (s, v) -> s.ue3HighPrecisionGBuffers = v));
        choices.add(new Ue3Choice("UE3 Texture Quality",
                "TextureQuality stop: Low (0), Medium (1), or High (2). Default preserves the game setting.",
                UE3_TEXTURE_QUALITY_LABELS, UE3_TEXTURE_QUALITY_VALUES,
                s -> s.ue3TextureQuality, (s, v) -> s.ue3TextureQuality = v));
        choices.add(new Ue3Choice("UE3 View Distance",
                "ViewDistance stop: Low (0), Medium (1), High (2), or Ultra (3). Default preserves the game setting.",
                UE3_VIEW_DISTANCE_LABELS, UE3_VIEW_DISTANCE_VALUES,
                s -> s.ue3ViewDistance, (s, v) -> s.ue3ViewDistance = v));
        choices.add(new Ue3Choice("UE3 Max Anisotropy",
                "MaxAnisotropy stop: 1x through 16x. Default preserves the game setting.",
                UE3_MAX_ANISOTROPY_LABELS, UE3_MAX_ANISOTROPY_VALUES,
                s -> s.ue3MaxAnisotropy, (s, v) -> s.ue3MaxAnisotropy = v));
        choices.add(new Ue3Choice("UE3 Shadow Cascades",
                "ShadowCascades stop: 1 through 4. Default preserves the game setting.",
                UE3_SHADOW_CASCADES_LABELS, UE3_SHADOW_CASCADES_VALUES,
                s -> s.ue3ShadowCascades, (s, v) -> s.ue3ShadowCascades = v));
        choices.add(new Ue3Choice("UE3 Max Shadow Resolution",
                "MaxShadowResolution stop: 512 through 2048. Default preserves the game setting.",
                UE3_MAX_SHADOW_RESOLUTION_LABELS, UE3_MAX_SHADOW_RESOLUTION_VALUES,
                s -> s.ue3MaxShadowResolution, (s, v) -> s.ue3MaxShadowResolution = v));
        choices.add(new Ue3Choice("UE3 Shadow Distance Multiplier",
                "ShadowDistanceMultiplier: 0.5x through 2.0x. Default preserves the game setting.",
                UE3_SHADOW_DISTANCE_MULTIPLIER_LABELS, UE3_SHADOW_DISTANCE_MULTIPLIER_VALUES,
                s -> s.ue3ShadowDistanceMultiplier, (s, v) -> s.ue3ShadowDistanceMultiplier = v));
        choices.add(new Ue3Choice("UE3 Number of Decals",
                "NumberOfDecals stop: Low (0), Medium (1), or High (2). Default preserves the game setting.",
                UE3_NUMBER_OF_DECALS_LABELS, UE3_NUMBER_OF_DECALS_VALUES,
                s -> s.ue3NumberOfDecals, (s, v) -> s.ue3NumberOfDecals = v));
        choices.add(new Ue3Choice("UE3 Decal Cull Distance Scale",
                "DecalCullDistanceScale: 0.2x through 1.0x. Default preserves the game setting.",
                UE3_DECAL_CULL_SCALE_LABELS, UE3_DECAL_CULL_SCALE_VALUES,
                s -> s.ue3DecalCullDistanceScale, (s, v) -> s.ue3DecalCullDistanceScale = v));
        choices.add(new Ue3Choice("UE3 Skeletal Mesh LOD Bias",
                "SkeletalMeshLODBias: -2 through +2. Default preserves the game setting.",
                UE3_SKELETAL_LOD_LABELS, UE3_SKELETAL_LOD_VALUES,
                s -> s.ue3SkeletalMeshLodBias, (s, v) -> s.ue3SkeletalMeshLodBias = v));
        return choices;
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

    private static double[] presentSharpnessValues(double current) {
        boolean hasCurrent = false;
        for (double preset : PRESENT_FSR_SHARPNESS_PRESETS) {
            if (Double.compare(preset, current) == 0) {
                hasCurrent = true;
                break;
            }
        }
        if (hasCurrent) {
            return PRESENT_FSR_SHARPNESS_PRESETS;
        }
        double[] values = new double[PRESENT_FSR_SHARPNESS_PRESETS.length + 1];
        int i = 0;
        boolean inserted = false;
        for (double preset : PRESENT_FSR_SHARPNESS_PRESETS) {
            if (!inserted && current < preset) {
                values[i++] = current;
                inserted = true;
            }
            values[i++] = preset;
        }
        if (!inserted) {
            values[i] = current;
        }
        return values;
    }

    private static String[] presentSharpnessLabels(double[] values) {
        String[] labels = new String[values.length];
        for (int i = 0; i < values.length; i++) {
            double v = values[i];
            String label = Double.toString(v);
            if (v == 0.0) {
                label += " (sharpest)";
            } else if (v == ConfigStore.PRESENT_FSR_SHARPNESS_DEFAULT) {
                label += " (default)";
            } else if (v == ConfigStore.PRESENT_FSR_SHARPNESS_MAX) {
                label += " (softest)";
            }
            labels[i] = label;
        }
        return labels;
    }

    private static int indexOfDouble(double[] arr, double val) {
        for (int i = 0; i < arr.length; i++) {
            if (Double.compare(arr[i], val) == 0) return i;
        }
        return 0;
    }

    private static int dp(Context a, int v) {
        return (int) (v * a.getResources().getDisplayMetrics().density + 0.5f);
    }
}
