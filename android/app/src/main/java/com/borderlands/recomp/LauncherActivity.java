package com.borderlands.recomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.opengl.GLES20;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.os.StatFs;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import javax.microedition.khronos.egl.EGL10;
import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.egl.EGLContext;
import javax.microedition.khronos.egl.EGLDisplay;
import javax.microedition.khronos.egl.EGLSurface;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.nio.channels.FileChannel;
import java.nio.charset.StandardCharsets;
import java.util.Locale;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Entry activity that checks whether Borderlands 2 game files are already
 * present under files/game. If ready, it immediately hands off to
 * BorderlandsActivity. Otherwise it lets the user pick their Xbox 360 .iso
 * via Storage Access Framework and extracts it on-device.
 */
public final class LauncherActivity extends Activity {
    private static final String TAG = "Borderlands";
    private static final int REQ_PICK_ISO = 1001;
    private static final int REQ_PICK_TURNIP = 1002;
    private static final int REQ_EXPORT_SAVES = 1003;
    private static final int REQ_IMPORT_SAVES = 1004;
    private static final String PREFS_NAME = "borderlands_launcher";
    private static final String PREF_FIRST_RUN_GPU_HANDLED = "first_run_gpu_prompt_handled";
    private static final long FREE_SPACE_HEADROOM_BYTES = 256L * 1024 * 1024;
    public static final String EXTRA_REIMPORT = "reimport";

    private File baseDir;
    private File gameDir;
    private File stagingDir;
    private AlertDialog firstRunDialog;

    private TextView statusText;
    private TextView detailText;
    private ProgressBar progressBar;
    private Button pickButton;
    private Button settingsButton;
    private Button cancelButton;

    private final AtomicBoolean cancelled = new AtomicBoolean(false);
    private volatile boolean extracting = false;
    private Thread workerThread;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        baseDir = getExternalFilesDir(null);
        if (baseDir == null) {
            baseDir = getFilesDir();
        }
        gameDir = new File(baseDir, "game");
        stagingDir = new File(baseDir, "game.tmp");

        boolean forceReimport = getIntent() != null
                && getIntent().getBooleanExtra(EXTRA_REIMPORT, false);

        // Re-entry via the launcher icon while the game is already running
        // in this process (e.g. after pressing Home): do not launch a
        // second BorderlandsActivity (that restarts the engine). Finish
        // so the running game's task/activity comes back to the front.
        if (!forceReimport && BorderlandsActivity.gameRunning) {
            finish();
            return;
        }

        if (!forceReimport && XdvdfsExtractor.isGameInstalled(gameDir)) {
            launchGame();
            return;
        }

        // Clean up any partial extraction from a previous interrupted run.
        deleteRecursive(stagingDir);

        setContentView(buildLayout());
        maybeShowFirstRunDialog(forceReimport);
    }

    private void maybeShowFirstRunDialog(boolean forceReimport) {
        SharedPreferences prefs = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
        boolean alreadyHandled = prefs.getBoolean(PREF_FIRST_RUN_GPU_HANDLED, false);
        boolean hasKgsl = new File(GpuSupport.KGSL_DEVICE_PATH).exists();
        String[] gpuInfo = hasKgsl ? new String[] { null, null } : queryEglGpuInfo();
        boolean isAdreno = GpuSupport.isAdrenoDevice(hasKgsl, gpuInfo[0], gpuInfo[1]);
        boolean turnipInstalled = TurnipDriverManager.isInstalled(getFilesDir());

        GpuSupport.FirstRunPrompt prompt = GpuSupport.decideFirstRunPrompt(
                forceReimport, alreadyHandled, isAdreno, turnipInstalled);
        if (prompt == GpuSupport.FirstRunPrompt.UNSUPPORTED_GPU) {
            showUnsupportedGpuDialog(gpuInfo[0]);
        } else if (prompt == GpuSupport.FirstRunPrompt.ADRENO_DRIVER_SETUP) {
            showAdrenoDriverDialog();
        }
    }

    private void markFirstRunGpuHandled() {
        getSharedPreferences(PREFS_NAME, MODE_PRIVATE)
                .edit()
                .putBoolean(PREF_FIRST_RUN_GPU_HANDLED, true)
                .apply();
    }

    private void showUnsupportedGpuDialog(String renderer) {
        String gpuLine = (renderer != null && !renderer.trim().isEmpty())
                ? "\n\nDetected GPU: " + renderer.trim()
                : "";
        firstRunDialog = new AlertDialog.Builder(
                this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle("Device Not Yet Supported")
                .setMessage("Borderlands 2 currently requires a Qualcomm Adreno GPU with a custom "
                        + "Mesa Turnip Vulkan driver. Your device is not yet supported and may "
                        + "crash or fail to render." + gpuLine)
                .setCancelable(false)
                .setPositiveButton("Exit", (d, which) -> finish())
                .setNegativeButton("Continue Anyway", (d, which) -> markFirstRunGpuHandled())
                .show();
    }

    private void showAdrenoDriverDialog() {
        AlertDialog dialog = new AlertDialog.Builder(
                this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle("Select Custom Vulkan Driver")
                .setMessage("Adreno devices require a custom Mesa Turnip Vulkan driver (.zip) "
                        + "for proper rendering and stability. Not all driver versions work "
                        + "properly.\n\nYou can download a compatible Turnip release from:\n"
                        + GpuSupport.TURNIP_RELEASES_URL)
                .setCancelable(false)
                .setPositiveButton("Select Driver (.zip)", null)
                .setNeutralButton("Get Turnip Driver", null)
                .setNegativeButton("Skip for Now", (d, which) -> markFirstRunGpuHandled())
                .create();
        dialog.show();
        firstRunDialog = dialog;

        Button selectBtn = dialog.getButton(AlertDialog.BUTTON_POSITIVE);
        if (selectBtn != null) {
            selectBtn.setOnClickListener(v -> openTurnipPicker());
        }
        Button linkBtn = dialog.getButton(AlertDialog.BUTTON_NEUTRAL);
        if (linkBtn != null) {
            linkBtn.setOnClickListener(v -> openTurnipReleasesUrl());
        }
    }

    private void openTurnipReleasesUrl() {
        try {
            Intent intent = new Intent(Intent.ACTION_VIEW,
                    Uri.parse(GpuSupport.TURNIP_RELEASES_URL));
            startActivity(intent);
        } catch (ActivityNotFoundException e) {
            android.widget.Toast.makeText(this,
                    "No browser found. Open: " + GpuSupport.TURNIP_RELEASES_URL,
                    android.widget.Toast.LENGTH_LONG).show();
        }
    }

    /**
     * Queries GL_RENDERER and GL_VENDOR via a tiny offscreen EGL pbuffer so GPU
     * detection works even if /dev/kgsl-3d0 is hidden by SELinux or absent.
     */
    private static String[] queryEglGpuInfo() {
        String[] result = new String[] { null, null };
        EGL10 egl = null;
        EGLDisplay display = EGL10.EGL_NO_DISPLAY;
        EGLSurface surface = EGL10.EGL_NO_SURFACE;
        EGLContext context = EGL10.EGL_NO_CONTEXT;
        try {
            egl = (EGL10) EGLContext.getEGL();
            display = egl.eglGetDisplay(EGL10.EGL_DEFAULT_DISPLAY);
            if (display == EGL10.EGL_NO_DISPLAY || !egl.eglInitialize(display, new int[2])) {
                return result;
            }
            int[] configAttribs = {
                    EGL10.EGL_SURFACE_TYPE, EGL10.EGL_PBUFFER_BIT,
                    EGL10.EGL_RENDERABLE_TYPE, 4, // EGL_OPENGL_ES2_BIT
                    EGL10.EGL_NONE
            };
            EGLConfig[] configs = new EGLConfig[1];
            int[] numConfigs = new int[1];
            if (!egl.eglChooseConfig(display, configAttribs, configs, 1, numConfigs)
                    || numConfigs[0] <= 0) {
                return result;
            }
            int[] ctxAttribs = { 0x3098 /* EGL_CONTEXT_CLIENT_VERSION */, 2, EGL10.EGL_NONE };
            context = egl.eglCreateContext(display, configs[0], EGL10.EGL_NO_CONTEXT, ctxAttribs);
            int[] surfAttribs = { EGL10.EGL_WIDTH, 1, EGL10.EGL_HEIGHT, 1, EGL10.EGL_NONE };
            surface = egl.eglCreatePbufferSurface(display, configs[0], surfAttribs);
            if (context != EGL10.EGL_NO_CONTEXT && surface != EGL10.EGL_NO_SURFACE
                    && egl.eglMakeCurrent(display, surface, surface, context)) {
                result[0] = GLES20.glGetString(GLES20.GL_RENDERER);
                result[1] = GLES20.glGetString(GLES20.GL_VENDOR);
            }
        } catch (Throwable t) {
            Log.w(TAG, "EGL GPU query failed", t);
        } finally {
            if (egl != null && display != EGL10.EGL_NO_DISPLAY) {
                egl.eglMakeCurrent(display, EGL10.EGL_NO_SURFACE, EGL10.EGL_NO_SURFACE,
                        EGL10.EGL_NO_CONTEXT);
                if (surface != EGL10.EGL_NO_SURFACE) {
                    egl.eglDestroySurface(display, surface);
                }
                if (context != EGL10.EGL_NO_CONTEXT) {
                    egl.eglDestroyContext(display, context);
                }
                egl.eglTerminate(display);
            }
        }
        return result;
    }

    private View buildLayout() {
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER);
        root.setBackgroundColor(0xFF0E1318);
        root.setPadding(dp(36), dp(24), dp(36), dp(24));

        TextView title = new TextView(this);
        title.setText("Borderlands 2");
        title.setTextColor(0xFFF2A900);
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 28);
        title.setGravity(Gravity.CENTER);
        root.addView(title);

        statusText = new TextView(this);
        statusText.setText("Select your Xbox 360 Borderlands 2 .iso file to install game data on this device.");
        statusText.setTextColor(0xFFE0E6ED);
        statusText.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        statusText.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams statusLp = new LinearLayout.LayoutParams(
                dp(520), LinearLayout.LayoutParams.WRAP_CONTENT);
        statusLp.topMargin = dp(12);
        statusText.setLayoutParams(statusLp);
        root.addView(statusText);

        progressBar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progressBar.setMax(1000);
        progressBar.setProgress(0);
        progressBar.setVisibility(View.GONE);
        LinearLayout.LayoutParams barLp = new LinearLayout.LayoutParams(
                dp(460), LinearLayout.LayoutParams.WRAP_CONTENT);
        barLp.topMargin = dp(20);
        progressBar.setLayoutParams(barLp);
        root.addView(progressBar);

        detailText = new TextView(this);
        detailText.setText("");
        detailText.setTextColor(0xFF9AA8B6);
        detailText.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        detailText.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams detailLp = new LinearLayout.LayoutParams(
                dp(520), LinearLayout.LayoutParams.WRAP_CONTENT);
        detailLp.topMargin = dp(8);
        detailText.setLayoutParams(detailLp);
        root.addView(detailText);

        LinearLayout buttons = new LinearLayout(this);
        buttons.setOrientation(LinearLayout.HORIZONTAL);
        buttons.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams btnRowLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        btnRowLp.topMargin = dp(24);
        buttons.setLayoutParams(btnRowLp);

        pickButton = makeButton("Select .iso File", 0xFFE07B00, v -> openIsoPicker());
        buttons.addView(pickButton);

        settingsButton = makeButton("Settings", 0xFF2A3440, v ->
                ConfigOverlayDialog.show(
                        this,
                        new File(baseDir, "home"),
                        false,
                        null,
                        new ConfigOverlayDialog.DriverActions() {
                            @Override
                            public void onPickTurnipZip() {
                                openTurnipPicker();
                            }

                            @Override
                            public void onRemoveTurnip() {
                                TurnipDriverManager.remove(getFilesDir());
                                android.widget.Toast.makeText(LauncherActivity.this,
                                        "Reverted to stock Vulkan driver",
                                        android.widget.Toast.LENGTH_SHORT).show();
                            }
                        },
                        new ConfigOverlayDialog.SaveActions() {
                            @Override
                            public void onExportSaves() {
                                openExportSavesPicker();
                            }

                            @Override
                            public void onImportSaves() {
                                openImportSavesPicker();
                            }
                        },
                        null));
        buttons.addView(settingsButton);

        cancelButton = makeButton("Cancel", 0xFF3A4450, v -> {
            cancelled.set(true);
            cancelButton.setEnabled(false);
            statusText.setText("Cancelling...");
        });
        cancelButton.setVisibility(View.GONE);
        buttons.addView(cancelButton);

        root.addView(buttons);
        return root;
    }

    private Button makeButton(String label, int color, View.OnClickListener onClick) {
        Button b = new Button(this);
        b.setText(label);
        b.setAllCaps(false);
        b.setTextColor(Color.WHITE);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        b.setPadding(dp(24), dp(12), dp(24), dp(12));
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(color);
        bg.setCornerRadius(dp(10));
        b.setBackground(bg);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.setMargins(dp(8), 0, dp(8), 0);
        b.setLayoutParams(lp);
        b.setOnClickListener(onClick);
        return b;
    }

    private void openIsoPicker() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        startActivityForResult(intent, REQ_PICK_ISO);
    }

    private void openTurnipPicker() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        startActivityForResult(intent, REQ_PICK_TURNIP);
    }

    private void openExportSavesPicker() {
        Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("application/zip");
        intent.putExtra(Intent.EXTRA_TITLE, SaveDataManager.defaultBackupFilename());
        startActivityForResult(intent, REQ_EXPORT_SAVES);
    }

    private void openImportSavesPicker() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        startActivityForResult(intent, REQ_IMPORT_SAVES);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (resultCode != RESULT_OK || data == null) {
            return;
        }
        Uri uri = data.getData();
        if (uri == null) {
            return;
        }
        if (requestCode == REQ_PICK_ISO) {
            startExtraction(uri);
        } else if (requestCode == REQ_PICK_TURNIP) {
            installTurnipFromUri(uri);
        } else if (requestCode == REQ_EXPORT_SAVES) {
            exportSavesToUri(uri);
        } else if (requestCode == REQ_IMPORT_SAVES) {
            importSavesFromUri(uri);
        }
    }

    private void exportSavesToUri(Uri uri) {
        try (java.io.OutputStream out = getContentResolver().openOutputStream(uri)) {
            if (out == null) {
                throw new IllegalStateException("Could not open destination file");
            }
            int count = SaveDataManager.exportToZip(new File(baseDir, "home"), out);
            android.widget.Toast.makeText(this,
                    "Exported " + count + " save file(s).",
                    android.widget.Toast.LENGTH_LONG).show();
        } catch (Exception e) {
            Log.e(TAG, "Save data export failed", e);
            android.widget.Toast.makeText(this,
                    "Save export failed: " + e.getMessage(),
                    android.widget.Toast.LENGTH_LONG).show();
        }
    }

    private void importSavesFromUri(Uri uri) {
        try (java.io.InputStream in = getContentResolver().openInputStream(uri)) {
            if (in == null) {
                throw new IllegalStateException("Could not open selected .zip");
            }
            int count = SaveDataManager.importFromZip(in, new File(baseDir, "home"));
            android.widget.Toast.makeText(this,
                    "Imported " + count + " save file(s).",
                    android.widget.Toast.LENGTH_LONG).show();
        } catch (Exception e) {
            Log.e(TAG, "Save data import failed", e);
            android.widget.Toast.makeText(this,
                    "Save import failed: " + e.getMessage(),
                    android.widget.Toast.LENGTH_LONG).show();
        }
    }

    private void installTurnipFromUri(Uri uri) {
        try (java.io.InputStream in = getContentResolver().openInputStream(uri)) {
            if (in == null) {
                throw new IllegalStateException("Could not open selected .zip");
            }
            String driverName = TurnipDriverManager.installFromZip(in, getFilesDir());
            markFirstRunGpuHandled();
            if (firstRunDialog != null && firstRunDialog.isShowing()) {
                firstRunDialog.dismiss();
                firstRunDialog = null;
            }
            android.widget.Toast.makeText(this,
                    "Turnip driver installed (" + driverName + "). It will be used on launch.",
                    android.widget.Toast.LENGTH_LONG).show();
        } catch (Exception e) {
            Log.e(TAG, "Turnip driver install failed", e);
            android.widget.Toast.makeText(this,
                    "Driver install failed: " + e.getMessage(),
                    android.widget.Toast.LENGTH_LONG).show();
        }
    }

    private void startExtraction(Uri uri) {
        if (extracting) {
            return;
        }
        extracting = true;
        cancelled.set(false);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

        pickButton.setEnabled(false);
        pickButton.setVisibility(View.GONE);
        settingsButton.setVisibility(View.GONE);
        cancelButton.setEnabled(true);
        cancelButton.setVisibility(View.VISIBLE);
        progressBar.setVisibility(View.VISIBLE);
        progressBar.setIndeterminate(true);
        statusText.setText("Inspecting ISO and verifying default.xex...");
        detailText.setText("");

        workerThread = new Thread(() -> runExtraction(uri), "iso-extract");
        workerThread.start();
    }

    private void runExtraction(Uri uri) {
        long[] lastUiUpdate = {0L};
        try (ParcelFileDescriptor pfd = getContentResolver().openFileDescriptor(uri, "r")) {
            if (pfd == null) {
                throw new IllegalStateException("Could not open selected file.");
            }
            try (FileInputStream fis = new FileInputStream(pfd.getFileDescriptor());
                 FileChannel channel = fis.getChannel()) {

                XdvdfsExtractor.ExtractionPlan plan =
                        XdvdfsExtractor.inspect(channel, XdvdfsExtractor.EXPECTED_XEX_SHA256);

                long availBytes = new StatFs(baseDir.getAbsolutePath()).getAvailableBytes();
                XdvdfsExtractor.checkFreeSpace(availBytes, plan.totalBytes, FREE_SPACE_HEADROOM_BYTES);

                XdvdfsExtractor.deleteRecursive(stagingDir);
                runOnUiThread(() -> {
                    progressBar.setIndeterminate(false);
                    progressBar.setProgress(0);
                    statusText.setText("Extracting game files...");
                });

                XdvdfsExtractor.extract(channel, plan, stagingDir, cancelled,
                        (bytesDone, totalBytes, filesDone, totalFiles, currentFile) -> {
                            long now = System.currentTimeMillis();
                            if (now - lastUiUpdate[0] < 100 && bytesDone < totalBytes) {
                                return;
                            }
                            lastUiUpdate[0] = now;
                            int permille = totalBytes > 0
                                    ? (int) Math.min(1000L, (bytesDone * 1000L) / totalBytes)
                                    : 1000;
                            String detail = String.format(Locale.US,
                                    "%.1f / %.1f MB  (%d / %d files)\n%s",
                                    bytesDone / (1024.0 * 1024.0),
                                    totalBytes / (1024.0 * 1024.0),
                                    filesDone, totalFiles, currentFile);
                            runOnUiThread(() -> {
                                progressBar.setProgress(permille);
                                detailText.setText(detail);
                            });
                        });

                XdvdfsExtractor.finalizeInstall(baseDir, stagingDir, gameDir, plan.xexSha256);

                Log.i(TAG, "ISO extracted successfully: " + plan.files.size()
                        + " files, " + plan.totalBytes + " bytes");
                runOnUiThread(() -> {
                    finishExtractionUi();
                    launchGame();
                });
            }
        } catch (XdvdfsExtractor.CancelledException e) {
            Log.i(TAG, "ISO extraction cancelled by user");
            deleteRecursive(stagingDir);
            runOnUiThread(() -> {
                finishExtractionUi();
                statusText.setText("Extraction cancelled. Select your Borderlands 2 .iso to try again.");
                detailText.setText("");
            });
        } catch (Exception e) {
            Log.e(TAG, "ISO extraction failed", e);
            deleteRecursive(stagingDir);
            String msg = e.getMessage() != null ? e.getMessage() : e.getClass().getSimpleName();
            runOnUiThread(() -> {
                finishExtractionUi();
                statusText.setText("Import failed: " + msg);
                detailText.setText("");
            });
        }
    }

    private void finishExtractionUi() {
        extracting = false;
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        progressBar.setVisibility(View.GONE);
        cancelButton.setVisibility(View.GONE);
        pickButton.setVisibility(View.VISIBLE);
        pickButton.setEnabled(true);
        settingsButton.setVisibility(View.VISIBLE);
    }

    private void launchGame() {
        if (BorderlandsActivity.gameRunning) {
            finish();
            return;
        }
        Intent intent = new Intent(this, BorderlandsActivity.class);
        startActivity(intent);
        finish();
    }

    @Override
    protected void onDestroy() {
        cancelled.set(true);
        super.onDestroy();
    }

    private static void deleteRecursive(File f) {
        if (f == null || !f.exists()) {
            return;
        }
        if (f.isDirectory()) {
            File[] children = f.listFiles();
            if (children != null) {
                for (File child : children) {
                    deleteRecursive(child);
                }
            }
        }
        f.delete();
    }

    private int dp(int v) {
        return (int) (v * getResources().getDisplayMetrics().density + 0.5f);
    }
}
