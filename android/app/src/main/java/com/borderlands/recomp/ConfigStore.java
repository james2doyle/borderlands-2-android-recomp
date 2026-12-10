package com.borderlands.recomp;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * Pure-Java reader/writer for files/home/borderlands.toml.
 *
 * Updates curated keys in place while preserving comments and any
 * unrecognized/custom keys already in the file.
 */
public final class ConfigStore {
    public static final String FILE_NAME = "borderlands.toml";

    public static final String KEY_RB_SWAP = "gpu_cor_presenta_rb_swap";
    public static final String KEY_NO_MSAA = "gpu_sin_msaa";
    public static final String KEY_READBACK = "readback_resolve";
    public static final String KEY_ASYNC_SHADERS = "async_shader_compilation";
    public static final String KEY_PIPELINE_THREADS = "vulkan_pipeline_creation_threads";
    public static final String KEY_THREAD_PLACEMENT = "bl_thread_placement";
    public static final String KEY_INTRO_SKIP = "bl_intro_skip";
    public static final String KEY_NEW_GAME_INTRO_SKIP = "bl_intro_frameskip";
    public static final String KEY_PERF_BASELINE = "perf_baseline";
    public static final String KEY_ATALHO_RESOLVE = "gpu_atalho_resolve";
    public static final String KEY_PERFORMANCE_HINTS = "android_performance_hints";
    public static final String KEY_RT_ALIGN_16 = "gpu_rt_align_16";
    public static final String KEY_ATALHO_RGBA16F = "gpu_atalho_rgba16f";
    public static final String KEY_ATALHO_PARTIAL_STAMP_ONLY = "gpu_atalho_partial_stamp_only";
    public static final String KEY_DESCRIPTOR_MEMO_CAPACITY = "vulkan_descriptor_memo_capacity";
    public static final String KEY_CONSTANT_DEDUP_CACHE = "vulkan_constant_dedup_cache";
    public static final String KEY_RENDER_SCALE_PCT = "gpu_escala_render";
    public static final String KEY_UE3_DRAW_DISTANCE_SCALE = "bl_ue3_draw_distance_scale";
    public static final String KEY_UE3_DETAIL_MODE = "bl_ue3_detail_mode";
    public static final String KEY_UE3_DYNAMIC_SHADOWS = "bl_ue3_dynamic_shadows";
    public static final String KEY_UE3_POST_PROCESSING = "bl_ue3_post_processing";
    public static final String KEY_UE3_PARTICLE_LOD_BIAS = "bl_ue3_particle_lod_bias";
    public static final String KEY_AUDIO_MAXQFRAMES = "audio_maxqframes";
    public static final String KEY_AUDIO_BOMBA_COLA = "audio_sdl_bomba_cola";
    public static final String KEY_AUDIO_DEVICE_FRAMES = "audio_sdl_tramas_dispositivo";
    public static final String KEY_AUDIO_LOW_LATENCY = "audio_android_low_latency";
    public static final String KEY_AUDIO_GAIN_PCT = "audio_ganancia_pct";

    public boolean rbSwap = true;
    public boolean noMsaa = true;
    public String readbackResolve = "fast";
    public boolean asyncShaders = false;
    public int pipelineThreads = -1;
    public boolean threadPlacement = false;
    public boolean introSkip = false;
    public boolean newGameIntroSkip = false;
    public boolean perfBaseline = false;
    public boolean atalhoResolve = true;
    public boolean performanceHints = false;
    public boolean rtAlign16 = false;
    public boolean atalhoRgba16f = true;
    public boolean atalhoPartialStampOnly = true;
    public int descriptorMemoCapacity = 4096;
    public boolean constantDedupCache = true;
    // Render resolution in percent of the guest size (gpu_escala_render,
    // InitOnly; rounded to eighths in the SDK). 100 = native. Values below
    // 100 draw the 3D smaller and stretch it back. The 2026-11-22 screen
    // corrupted dependent passes at 50/75; the 2026-12-10 MAIN MENU
    // re-screen on 30c1f958 was clean (75: 11.4 ms GPU/58.4 fps, 50:
    // 9.7 ms/61.6 fps vs 14.7 ms/49.95 fps control) and the scale setting
    // is marked experimental in the overlay. Performance preset uses 75%;
    // Balanced/Compatibility stay at 100 pending a gameplay-HUD gate.
    public int renderScalePct = 100;
    // UE3 GSystemSettings overrides. Field defaults mirror the Balanced
    // preset (see applyPreset) so a missing TOML boots in the Balanced
    // state; sentinels (-1/0-off) remain available via the presets.
    public int ue3DrawDistanceScale = 80;
    public int ue3DetailMode = 1;
    public int ue3DynamicShadows = -1;
    public int ue3PostProcessing = -1;
    public int ue3ParticleLodBias = 1;
    // Audio latency profile (see getAudioLatencyMode/setAudioLatencyMode);
    // defaults to "balanced" (8, 12, 1024).
    public int audioMaxqframes = 8;
    public int audioBombaCola = 12;
    public int audioDeviceFrames = 1024;
    public boolean audioLowLatency = true;
    public int audioGainPct = 75;

    private final List<String> originalLines = new ArrayList<>();

    public static ConfigStore load(File homeDir) {
        ConfigStore store = new ConfigStore();
        File file = new File(homeDir, FILE_NAME);
        if (!file.isFile()) {
            return store;
        }
        try {
            List<String> lines = Files.readAllLines(file.toPath(), StandardCharsets.UTF_8);
            store.originalLines.addAll(lines);
            for (String raw : lines) {
                String line = raw.trim();
                if (line.isEmpty() || line.startsWith("#") || line.startsWith("[")) {
                    continue;
                }
                int eq = line.indexOf('=');
                if (eq <= 0) {
                    continue;
                }
                String key = line.substring(0, eq).trim();
                String val = stripInlineComment(line.substring(eq + 1)).trim();
                store.applyParsed(key, val);
            }
        } catch (IOException ignored) {
            // Fall back to defaults if unreadable.
        }
        return store;
    }

    /**
     * Audio latency profiles as (audioMaxqframes, audioBombaCola, audioDeviceFrames):
     * "low" -&gt; (6, 8, 512), lowest latency (~70-90 ms);
     * "balanced" -&gt; (8, 12, 1024), snappy + smooth (~130 ms);
     * "safe" -&gt; (12, 32, 2048), SDK Android default (~300 ms, best for low-end devices).
     * Unknown/null modes fall back to "balanced".
     */
    public String getAudioLatencyMode() {
        if (audioMaxqframes == 6 && audioBombaCola == 8 && audioDeviceFrames == 512) {
            return "low";
        }
        if (audioMaxqframes == 12 && audioBombaCola == 32 && audioDeviceFrames == 2048) {
            return "safe";
        }
        if (audioMaxqframes == 8 && audioBombaCola == 12 && audioDeviceFrames == 1024) {
            return "balanced";
        }
        // Custom/manual values: approximate by device buffer size for the UI.
        if (audioDeviceFrames <= 512) {
            return "low";
        }
        if (audioDeviceFrames <= 1024) {
            return "balanced";
        }
        return "safe";
    }

    public void setAudioLatencyMode(String mode) {
        if ("low".equals(mode)) {
            audioMaxqframes = 6;
            audioBombaCola = 8;
            audioDeviceFrames = 512;
            audioLowLatency = true;
            audioGainPct = 75;
        } else if ("safe".equals(mode)) {
            audioMaxqframes = 12;
            audioBombaCola = 32;
            audioDeviceFrames = 2048;
            audioLowLatency = false;
            audioGainPct = 75;
        } else {
            // "balanced" (and any unknown/null mode).
            audioMaxqframes = 8;
            audioBombaCola = 12;
            audioDeviceFrames = 1024;
            audioLowLatency = true;
            audioGainPct = 75;
        }
    }

    public void applyPreset(String preset) {
        if ("performance".equals(preset)) {
            rbSwap = true;
            noMsaa = true;
            readbackResolve = "fast";
            asyncShaders = false;
            pipelineThreads = -1;
            threadPlacement = false;
            atalhoResolve = true;
            performanceHints = true;
            rtAlign16 = false;
            atalhoRgba16f = true;
            atalhoPartialStampOnly = true;
            descriptorMemoCapacity = 4096;
            constantDedupCache = true;
            renderScalePct = 75;
            ue3DrawDistanceScale = 50;
            ue3DetailMode = 0;
            ue3DynamicShadows = 0;
            ue3PostProcessing = 0;
            ue3ParticleLodBias = 2;
            setAudioLatencyMode("balanced");
        } else if ("compatibility".equals(preset)) {
            rbSwap = true;
            noMsaa = false;
            readbackResolve = "full";
            asyncShaders = false;
            pipelineThreads = 0;
            threadPlacement = false;
            atalhoResolve = false;
            performanceHints = false;
            rtAlign16 = false;
            atalhoRgba16f = false;
            atalhoPartialStampOnly = false;
            descriptorMemoCapacity = 0;
            constantDedupCache = false;
            renderScalePct = 100;
            ue3DrawDistanceScale = 0;
            ue3DetailMode = -1;
            ue3DynamicShadows = -1;
            ue3PostProcessing = -1;
            ue3ParticleLodBias = -1;
            setAudioLatencyMode("safe");
        } else {
            // balanced (matches m11_presenta_rb.toml baseline)
            rbSwap = true;
            noMsaa = true;
            readbackResolve = "fast";
            asyncShaders = false;
            pipelineThreads = -1;
            threadPlacement = false;
            atalhoResolve = true;
            performanceHints = false;
            rtAlign16 = false;
            atalhoRgba16f = true;
            atalhoPartialStampOnly = true;
            descriptorMemoCapacity = 4096;
            constantDedupCache = true;
            renderScalePct = 100;
            ue3DrawDistanceScale = 80;
            ue3DetailMode = 1;
            ue3DynamicShadows = -1;
            ue3PostProcessing = -1;
            ue3ParticleLodBias = 1;
            setAudioLatencyMode("balanced");
        }
    }

    public void save(File homeDir) throws IOException {
        if (!homeDir.exists() && !homeDir.mkdirs()) {
            throw new IOException("Could not create home directory: " + homeDir);
        }
        Map<String, String> desired = new LinkedHashMap<>();
        desired.put(KEY_RB_SWAP, Boolean.toString(rbSwap));
        desired.put(KEY_NO_MSAA, Boolean.toString(noMsaa));
        desired.put(KEY_READBACK, "\"" + sanitizeReadback(readbackResolve) + "\"");
        desired.put(KEY_ASYNC_SHADERS, Boolean.toString(asyncShaders));
        desired.put(KEY_PIPELINE_THREADS, Integer.toString(pipelineThreads));
        desired.put(KEY_THREAD_PLACEMENT, Boolean.toString(threadPlacement));
        desired.put(KEY_INTRO_SKIP, Boolean.toString(introSkip));
        desired.put(KEY_NEW_GAME_INTRO_SKIP, Boolean.toString(newGameIntroSkip));
        desired.put(KEY_PERF_BASELINE, Boolean.toString(perfBaseline));
        desired.put(KEY_ATALHO_RESOLVE, Boolean.toString(atalhoResolve));
        desired.put(KEY_PERFORMANCE_HINTS, Boolean.toString(performanceHints));
        desired.put(KEY_RT_ALIGN_16, Boolean.toString(rtAlign16));
        desired.put(KEY_ATALHO_RGBA16F, Boolean.toString(atalhoRgba16f));
        desired.put(KEY_ATALHO_PARTIAL_STAMP_ONLY, Boolean.toString(atalhoPartialStampOnly));
        desired.put(KEY_DESCRIPTOR_MEMO_CAPACITY, Integer.toString(descriptorMemoCapacity));
        desired.put(KEY_CONSTANT_DEDUP_CACHE, Boolean.toString(constantDedupCache));
        desired.put(KEY_RENDER_SCALE_PCT, Integer.toString(sanitizeRenderScalePct(renderScalePct)));
        desired.put(KEY_UE3_DRAW_DISTANCE_SCALE, Integer.toString(ue3DrawDistanceScale));
        desired.put(KEY_UE3_DETAIL_MODE, Integer.toString(ue3DetailMode));
        desired.put(KEY_UE3_DYNAMIC_SHADOWS, Integer.toString(ue3DynamicShadows));
        desired.put(KEY_UE3_POST_PROCESSING, Integer.toString(ue3PostProcessing));
        desired.put(KEY_UE3_PARTICLE_LOD_BIAS, Integer.toString(ue3ParticleLodBias));
        desired.put(KEY_AUDIO_MAXQFRAMES, Integer.toString(audioMaxqframes));
        desired.put(KEY_AUDIO_BOMBA_COLA, Integer.toString(audioBombaCola));
        desired.put(KEY_AUDIO_DEVICE_FRAMES, Integer.toString(audioDeviceFrames));
        desired.put(KEY_AUDIO_LOW_LATENCY, Boolean.toString(audioLowLatency));
        desired.put(KEY_AUDIO_GAIN_PCT, Integer.toString(audioGainPct));

        List<String> outLines = new ArrayList<>();
        Map<String, Boolean> written = new LinkedHashMap<>();

        for (String raw : originalLines) {
            String trimmed = raw.trim();
            if (!trimmed.isEmpty() && !trimmed.startsWith("#") && !trimmed.startsWith("[")) {
                int eq = trimmed.indexOf('=');
                if (eq > 0) {
                    String key = trimmed.substring(0, eq).trim();
                    if (desired.containsKey(key)) {
                        if (!written.containsKey(key)) {
                            outLines.add(key + " = " + desired.get(key));
                            written.put(key, Boolean.TRUE);
                        }
                        continue;
                    }
                }
            }
            outLines.add(raw);
        }

        for (Map.Entry<String, String> entry : desired.entrySet()) {
            if (!written.containsKey(entry.getKey())) {
                outLines.add(entry.getKey() + " = " + entry.getValue());
            }
        }

        StringBuilder sb = new StringBuilder();
        for (String line : outLines) {
            sb.append(line).append('\n');
        }
        File file = new File(homeDir, FILE_NAME);
        File tmp = new File(homeDir, FILE_NAME + ".tmp");
        try (FileOutputStream out = new FileOutputStream(tmp)) {
            out.write(sb.toString().getBytes(StandardCharsets.UTF_8));
            out.getFD().sync();
        } catch (IOException e) {
            tmp.delete();
            throw e;
        }
        replaceFile(tmp, file, File::renameTo);
    }

    public interface RenameOp {
        boolean rename(File from, File to);
    }

    public static void replaceFile(File tmp, File file, RenameOp renamer) throws IOException {
        if (renamer.rename(tmp, file)) {
            return;
        }
        // Fallback for filesystems where renameTo does not overwrite an existing file:
        // move the existing target to a backup first so it can be restored if replacement fails.
        File backup = new File(file.getParentFile(), file.getName() + ".bak");
        backup.delete();
        boolean backedUp = false;
        if (file.exists()) {
            backedUp = renamer.rename(file, backup);
            if (!backedUp) {
                tmp.delete();
                throw new IOException("Could not replace " + file.getName());
            }
        }
        if (renamer.rename(tmp, file)) {
            if (backedUp) {
                backup.delete();
            }
            return;
        }
        if (backedUp) {
            renamer.rename(backup, file);
        }
        tmp.delete();
        throw new IOException("Could not replace " + file.getName());
    }

    private void applyParsed(String key, String val) {
        switch (key) {
            case KEY_RB_SWAP:
                rbSwap = Boolean.parseBoolean(val);
                break;
            case KEY_NO_MSAA:
                noMsaa = Boolean.parseBoolean(val);
                break;
            case KEY_READBACK:
                readbackResolve = sanitizeReadback(unquote(val));
                break;
            case KEY_ASYNC_SHADERS:
                asyncShaders = Boolean.parseBoolean(val);
                break;
            case KEY_PIPELINE_THREADS:
                try {
                    pipelineThreads = Integer.parseInt(val);
                } catch (NumberFormatException ignored) {
                }
                break;
            case KEY_THREAD_PLACEMENT:
                threadPlacement = Boolean.parseBoolean(val);
                break;
            case KEY_INTRO_SKIP:
                introSkip = Boolean.parseBoolean(val);
                break;
            case KEY_NEW_GAME_INTRO_SKIP:
                newGameIntroSkip = Boolean.parseBoolean(val);
                break;
            case KEY_PERF_BASELINE:
                perfBaseline = Boolean.parseBoolean(val);
                break;
            case KEY_ATALHO_RESOLVE:
                atalhoResolve = Boolean.parseBoolean(val);
                break;
            case KEY_PERFORMANCE_HINTS:
                performanceHints = Boolean.parseBoolean(val);
                break;
            case KEY_RT_ALIGN_16:
                rtAlign16 = Boolean.parseBoolean(val);
                break;
            case KEY_ATALHO_RGBA16F:
                atalhoRgba16f = Boolean.parseBoolean(val);
                break;
            case KEY_ATALHO_PARTIAL_STAMP_ONLY:
                atalhoPartialStampOnly = Boolean.parseBoolean(val);
                break;
            case KEY_DESCRIPTOR_MEMO_CAPACITY:
                try {
                    descriptorMemoCapacity = Integer.parseInt(val);
                } catch (NumberFormatException ignored) {
                }
                break;
            case KEY_CONSTANT_DEDUP_CACHE:
                constantDedupCache = Boolean.parseBoolean(val);
                break;
            case KEY_RENDER_SCALE_PCT:
                try {
                    renderScalePct = sanitizeRenderScalePct(Integer.parseInt(val));
                } catch (NumberFormatException ignored) {
                }
                break;
            case KEY_UE3_DRAW_DISTANCE_SCALE:
                try {
                    ue3DrawDistanceScale = Integer.parseInt(val);
                } catch (NumberFormatException ignored) {
                }
                break;
            case KEY_UE3_DETAIL_MODE:
                try {
                    ue3DetailMode = Integer.parseInt(val);
                } catch (NumberFormatException ignored) {
                }
                break;
            case KEY_UE3_DYNAMIC_SHADOWS:
                try {
                    ue3DynamicShadows = Integer.parseInt(val);
                } catch (NumberFormatException ignored) {
                }
                break;
            case KEY_UE3_POST_PROCESSING:
                try {
                    ue3PostProcessing = Integer.parseInt(val);
                } catch (NumberFormatException ignored) {
                }
                break;
            case KEY_UE3_PARTICLE_LOD_BIAS:
                try {
                    ue3ParticleLodBias = Integer.parseInt(val);
                } catch (NumberFormatException ignored) {
                }
                break;
            case KEY_AUDIO_MAXQFRAMES:
                try {
                    audioMaxqframes = Integer.parseInt(val);
                } catch (NumberFormatException ignored) {
                }
                break;
            case KEY_AUDIO_BOMBA_COLA:
                try {
                    audioBombaCola = Integer.parseInt(val);
                } catch (NumberFormatException ignored) {
                }
                break;
            case KEY_AUDIO_DEVICE_FRAMES:
                try {
                    audioDeviceFrames = Integer.parseInt(val);
                } catch (NumberFormatException ignored) {
                }
                break;
            case KEY_AUDIO_LOW_LATENCY:
                audioLowLatency = Boolean.parseBoolean(val);
                break;
            case KEY_AUDIO_GAIN_PCT:
                try {
                    audioGainPct = Integer.parseInt(val);
                } catch (NumberFormatException ignored) {
                }
                break;
            default:
                break;
        }
    }

    /**
     * Clamps a render-scale percent to the launcher's offered steps
     * (50 / 75 / 100). The SDK rounds to eighths and clamps to [12.5%, 100%]
     * (render_eighths.h), but the overlay only intentionally supports these
     * three; anything else (hand-edited TOML, stale values) snaps to the
     * nearest step, with invalid/low values falling back to native 100.
     */
    public static int sanitizeRenderScalePct(int pct) {
        if (pct <= 62) {
            return pct >= 37 ? 50 : 100;
        }
        if (pct <= 87) {
            return 75;
        }
        return 100;
    }

    private static String sanitizeReadback(String v) {
        if ("none".equals(v) || "full".equals(v) || "fast".equals(v)) {
            return v;
        }
        return "fast";
    }

    private static String unquote(String v) {
        if (v.length() >= 2 && ((v.startsWith("\"") && v.endsWith("\""))
                || (v.startsWith("'") && v.endsWith("'")))) {
            return v.substring(1, v.length() - 1);
        }
        return v;
    }

    private static String stripInlineComment(String v) {
        boolean inQuotes = false;
        for (int i = 0; i < v.length(); i++) {
            char c = v.charAt(i);
            if (c == '"') {
                inQuotes = !inQuotes;
            } else if (c == '#' && !inQuotes) {
                return v.substring(0, i);
            }
        }
        return v;
    }
}
