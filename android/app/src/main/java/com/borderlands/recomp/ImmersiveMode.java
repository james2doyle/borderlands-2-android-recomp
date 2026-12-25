package com.borderlands.recomp;

import android.app.Dialog;
import android.graphics.Color;
import android.os.Build;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

/**
 * Keeps the system bars hidden and lets the game draw behind them.
 *
 * SDL hides the bars with setSystemUiVisibility(), but it does so once, after
 * the window has already been laid out with them showing. The activity theme
 * (Theme.Black.NoTitleBar.Fullscreen) does not set
 * FLAG_DRAWS_SYSTEM_BAR_BACKGROUNDS, so the platform forces the bar colour to
 * opaque black, and that strip can stay over the game's SurfaceView until
 * something else redraws the window (for example Home and back).
 *
 * All methods must run on the UI thread and are safe to call repeatedly.
 */
final class ImmersiveMode {
    @SuppressWarnings("deprecation")
    private static final int LEGACY_HIDE_FLAGS =
            View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_LAYOUT_STABLE;

    private ImmersiveMode() {
    }

    /** Hides the bars for the game window and stops them reserving a strip. */
    @SuppressWarnings("deprecation")
    static void apply(Window window) {
        if (window == null) {
            return;
        }
        // Without this flag the platform ignores the colours below and paints
        // the bar areas opaque black.
        window.addFlags(WindowManager.LayoutParams.FLAG_DRAWS_SYSTEM_BAR_BACKGROUNDS);
        window.clearFlags(WindowManager.LayoutParams.FLAG_FORCE_NOT_FULLSCREEN
                | WindowManager.LayoutParams.FLAG_TRANSLUCENT_STATUS
                | WindowManager.LayoutParams.FLAG_TRANSLUCENT_NAVIGATION);
        window.setStatusBarColor(Color.TRANSPARENT);
        window.setNavigationBarColor(Color.TRANSPARENT);
        window.setStatusBarContrastEnforced(false);
        window.setNavigationBarContrastEnforced(false);

        WindowManager.LayoutParams attributes = window.getAttributes();
        int cutoutMode = Build.VERSION.SDK_INT >= Build.VERSION_CODES.R
                ? WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
                : WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        if (attributes.layoutInDisplayCutoutMode != cutoutMode) {
            attributes.layoutInDisplayCutoutMode = cutoutMode;
            window.setAttributes(attributes);
        }

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            window.setDecorFitsSystemWindows(false);
        }
        hideBars(window);
        // The game draws to a SurfaceView, so nothing else may ask the view
        // hierarchy to repaint the area the bars used to cover.
        window.getDecorView().invalidate();
    }

    /**
     * Shows a dialog without the bars flashing back in. The bars follow the
     * focused window, so the dialog has to hide them before it takes focus.
     */
    static void show(Dialog dialog) {
        Window window = dialog.getWindow();
        if (window == null) {
            dialog.show();
            return;
        }
        window.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);
        dialog.show();
        hideBars(window);
        window.clearFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);
    }

    @SuppressWarnings("deprecation")
    private static void hideBars(Window window) {
        View decor = window.getDecorView();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            WindowInsetsController controller = decor.getWindowInsetsController();
            if (controller != null) {
                controller.setSystemBarsBehavior(
                        WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                controller.hide(WindowInsets.Type.systemBars());
                return;
            }
        }
        decor.setSystemUiVisibility(LEGACY_HIDE_FLAGS);
    }
}
