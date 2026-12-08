package com.borderlands.recomp;

import java.util.Locale;

/**
 * Pure-Java GPU compatibility and first-run setup decision helpers.
 *
 * Kept free of Android framework types so it can be unit-tested offline.
 */
public final class GpuSupport {
    public static final String KGSL_DEVICE_PATH = "/dev/kgsl-3d0";
    public static final String TURNIP_RELEASES_URL =
            "https://github.com/The412Banner/Banners-Turnip/releases";

    public enum FirstRunPrompt {
        NONE,
        UNSUPPORTED_GPU,
        ADRENO_DRIVER_SETUP
    }

    private GpuSupport() {
    }

    public static boolean isAdrenoRenderer(String renderer, String vendor) {
        if (renderer != null) {
            String r = renderer.toLowerCase(Locale.US);
            if (r.contains("adreno") || r.contains("freedreno") || r.contains("turnip")) {
                return true;
            }
        }
        if (vendor != null) {
            String v = vendor.toLowerCase(Locale.US);
            if (v.contains("qualcomm")) {
                return true;
            }
        }
        return false;
    }

    public static boolean isAdrenoDevice(boolean hasKgslNode, String renderer, String vendor) {
        return hasKgslNode || isAdrenoRenderer(renderer, vendor);
    }

    /**
     * Decides which first-run popup (if any) to show before ISO selection.
     */
    public static FirstRunPrompt decideFirstRunPrompt(
            boolean forceReimport,
            boolean alreadyHandled,
            boolean adrenoDevice,
            boolean turnipInstalled) {
        if (forceReimport || alreadyHandled) {
            return FirstRunPrompt.NONE;
        }
        if (!adrenoDevice) {
            return FirstRunPrompt.UNSUPPORTED_GPU;
        }
        if (turnipInstalled) {
            return FirstRunPrompt.NONE;
        }
        return FirstRunPrompt.ADRENO_DRIVER_SETUP;
    }
}
