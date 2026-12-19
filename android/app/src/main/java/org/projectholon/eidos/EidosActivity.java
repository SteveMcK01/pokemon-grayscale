package org.projectholon.eidos;

import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.database.Cursor;
import android.graphics.Insets;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.provider.Settings;
import android.view.View;
import android.view.WindowInsets;

import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.PrintWriter;
import java.io.StringWriter;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.util.TimeZone;

/*
 * eidos on Android: SDL's activity, with one change to what the game is
 * told about the screen's edges (SDL_GetWindowSafeArea), plus a folder
 * picker for external .sav storage.
 *
 * SDL counts the system's gesture areas (the swipe down from the top, the
 * home gesture at the bottom, the back gestures at the sides) as unsafe.
 * In a fullscreen game those are only places a swipe starts; nothing
 * covers the picture there, so the one-screen layout would leave empty
 * bands for nothing.  The game is told only about what does cover it: the
 * display's cutouts (a camera hole) and the system bars while they show.
 */
public class EidosActivity extends SDLActivity {

    private static final int REQ_MANAGE_STORAGE = 9101;
    private static final int REQ_PICK_SAVE_DIR = 9102;
    private static final int REQ_PICK_OW_PACK = 9103;
    private static final int REQ_PICK_PLAYER_PACK = 9104;
    private static volatile boolean sCrashHandlerInstalled = false;

    private volatile String mPendingOwPackDestDir = null;
    private volatile boolean mOwPackImporting = false;
    private volatile String mPendingPlayerPackDestDir = null;
    private volatile boolean mPlayerPackImporting = false;

    private native void nativeOnSaveFolderPicked(String path);
    private native void nativeOnOwPackImportStatus(String status);
    private native void nativeOnOwPackImported(String filename, String message);
    private native void nativeOnPlayerPackImportStatus(String status);
    private native void nativeOnPlayerPackImported(String filename, String message);

    static class EidosSurface extends SDLSurface {
        EidosSurface(Context context) {
            super(context);
        }

        @Override
        public WindowInsets onApplyWindowInsets(View v, WindowInsets insets) {
            WindowInsets out = super.onApplyWindowInsets(v, insets);

            if (Build.VERSION.SDK_INT >= 30 /* Android 11 (R) */) {
                Insets in = insets.getInsets(WindowInsets.Type.systemBars() |
                                             WindowInsets.Type.displayCutout());

                SDLActivity.onNativeInsetsChanged(in.left, in.right, in.top, in.bottom);
            }
            return out;
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        installCrashHandler();
        super.onCreate(savedInstanceState);
        extractBundledAsset("pokebw_ow_sprites.bwsp");
        extractBundledAsset("pokebw_ow_sprites_pmd.bwsp");
        extractBundledAsset("pokebw_ow_sprites_gen8.bwsp");
        extractBundledAsset("pokebw_player_sprites.bwpp");
        extractBundledAsset("pokebw_player_sprites_v2.bwpp");
    }

    private void installCrashHandler() {
        File extDir = getExternalFilesDir(null);
        if (extDir != null && !extDir.exists()) {
            extDir.mkdirs();
        }
        if (sCrashHandlerInstalled) {
            return;
        }
        sCrashHandlerInstalled = true;
        final File intLog = new File(getFilesDir(), "pokebw_crash.log");
        final File extLog = extDir != null ? new File(extDir, "pokebw_crash.log") : null;
        final Thread.UncaughtExceptionHandler prev = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler(new Thread.UncaughtExceptionHandler() {
            @Override
            public void uncaughtException(Thread thread, Throwable throwable) {
                try {
                    SimpleDateFormat fmt = new SimpleDateFormat("yyyy-MM-dd HH:mm:ss 'UTC'", Locale.US);
                    fmt.setTimeZone(TimeZone.getTimeZone("UTC"));
                    StringWriter sw = new StringWriter();
                    PrintWriter pw = new PrintWriter(sw);
                    pw.println("=== PokeBW Fold Java Crash Report ===");
                    pw.println("Time: " + fmt.format(new Date()));
                    pw.println("Thread: " + (thread != null ? thread.getName() : "unknown"));
                    if (throwable != null) {
                        throwable.printStackTrace(pw);
                    }
                    pw.flush();
                    byte[] bytes = sw.toString().getBytes(StandardCharsets.UTF_8);
                    File[] targets = extLog != null ? new File[] { extLog, intLog } : new File[] { intLog };
                    for (File dst : targets) {
                        try (FileOutputStream fos = new FileOutputStream(dst, false)) {
                            fos.write(bytes);
                            fos.getFD().sync();
                        } catch (Exception ignored) {
                        }
                    }
                } catch (Throwable ignored) {
                }
                if (prev != null) {
                    prev.uncaughtException(thread, throwable);
                }
            }
        });
    }

    private void extractBundledAsset(String name) {
        File dst = new File(getFilesDir(), name);
        File stampFile = new File(getFilesDir(), name + ".stamp");
        String expectedStamp = null;
        try {
            PackageInfo pi = getPackageManager().getPackageInfo(getPackageName(), 0);
            long vcode = Build.VERSION.SDK_INT >= 28 ? pi.getLongVersionCode() : pi.versionCode;
            expectedStamp = pi.lastUpdateTime + ":" + vcode;
            if (dst.exists() && dst.length() > 16 && stampFile.exists()) {
                byte[] sb = new byte[128];
                try (FileInputStream sin = new FileInputStream(stampFile)) {
                    int sn = sin.read(sb);
                    if (sn > 0) {
                        String cur = new String(sb, 0, sn, StandardCharsets.UTF_8).trim();
                        if (expectedStamp.equals(cur)) {
                            return;
                        }
                    }
                }
            }
        } catch (Exception ignored) {
            expectedStamp = null;
        }
        try (InputStream in = getAssets().open(name)) {
            File tmp = new File(getFilesDir(), name + ".tmp");
            long total = 0;
            try (FileOutputStream out = new FileOutputStream(tmp)) {
                byte[] buf = new byte[16384];
                int n;
                while ((n = in.read(buf)) > 0) {
                    out.write(buf, 0, n);
                    total += n;
                }
            }
            if (total <= 16) {
                tmp.delete();
                return;
            }
            if (dst.exists()) {
                dst.delete();
            }
            if (tmp.renameTo(dst) && expectedStamp != null) {
                try (FileOutputStream sout = new FileOutputStream(stampFile)) {
                    sout.write(expectedStamp.getBytes(StandardCharsets.UTF_8));
                } catch (Exception ignored) {
                }
            }
        } catch (Exception ignored) {
            /* No bundled .bwsp pack in APK assets; runtime falls back to ROM synthesis. */
        }
    }

    @Override
    protected SDLSurface createSDLSurface(Context context) {
        return new EidosSurface(context);
    }

    public void pickSaveFolder() {
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                if (Build.VERSION.SDK_INT >= 30 && !Environment.isExternalStorageManager()) {
                    try {
                        Intent intent = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION);
                        intent.setData(Uri.parse("package:" + getPackageName()));
                        startActivityForResult(intent, REQ_MANAGE_STORAGE);
                        return;
                    } catch (ActivityNotFoundException e) {
                        try {
                            Intent fallback = new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION);
                            startActivityForResult(fallback, REQ_MANAGE_STORAGE);
                            return;
                        } catch (Exception ignored) {
                            nativeOnSaveFolderPicked("ERR:Could not open All Files Access settings");
                            return;
                        }
                    }
                }
                launchFolderPicker();
            }
        });
    }

    private void launchFolderPicker() {
        try {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
            intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION |
                            Intent.FLAG_GRANT_WRITE_URI_PERMISSION |
                            Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
            startActivityForResult(intent, REQ_PICK_SAVE_DIR);
        } catch (Exception e) {
            nativeOnSaveFolderPicked("ERR:No folder picker available on this device");
        }
    }

    public void importOwSpritePack(final String destDir) {
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                if (mOwPackImporting) {
                    return;
                }
                mPendingOwPackDestDir = destDir;
                try {
                    Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                    intent.addCategory(Intent.CATEGORY_OPENABLE);
                    intent.setType("*/*");
                    startActivityForResult(intent, REQ_PICK_OW_PACK);
                } catch (Exception e) {
                    nativeOnOwPackImported("", "ERR:No file picker available on this device");
                }
            }
        });
    }

    public void importPlayerSpritePack(final String destDir) {
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                if (mPlayerPackImporting) {
                    return;
                }
                mPendingPlayerPackDestDir = destDir;
                try {
                    Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                    intent.addCategory(Intent.CATEGORY_OPENABLE);
                    intent.setType("*/*");
                    startActivityForResult(intent, REQ_PICK_PLAYER_PACK);
                } catch (Exception e) {
                    nativeOnPlayerPackImported("", "ERR:No file picker available on this device");
                }
            }
        });
    }

    public void exportPlayerTemplates(final String destDir) {
        final String targetDir = (destDir != null && !destDir.isEmpty())
            ? destDir
            : new File(getFilesDir(), "player_sprites").getAbsolutePath();
        nativeOnPlayerPackImportStatus("Exporting player templates...");
        Thread worker = new Thread(new Runnable() {
            @Override
            public void run() {
                try {
                    String msg = PlayerSpritePackImporter.exportBundledTemplates(EidosActivity.this, targetDir);
                    nativeOnPlayerPackImported("", msg);
                } catch (Throwable t) {
                    String msg = t.getMessage();
                    if (msg == null || msg.trim().isEmpty()) {
                        msg = t.getClass().getSimpleName();
                    }
                    nativeOnPlayerPackImported("", "ERR:" + msg);
                }
            }
        }, "player-template-export");
        worker.start();
    }

    private String queryDisplayName(Uri uri) {
        String name = null;
        if ("content".equals(uri.getScheme())) {
            try (Cursor cursor = getContentResolver().query(
                    uri, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
                if (cursor != null && cursor.moveToFirst()) {
                    int idx = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                    if (idx >= 0) {
                        name = cursor.getString(idx);
                    }
                }
            } catch (Exception ignored) {
            }
        }
        if (name == null || name.trim().isEmpty()) {
            String seg = uri.getLastPathSegment();
            if (seg != null && !seg.isEmpty()) {
                int slash = seg.lastIndexOf('/');
                name = (slash >= 0) ? seg.substring(slash + 1) : seg;
            }
        }
        return (name != null && !name.trim().isEmpty()) ? name.trim() : "imported_ow_pack.bwsp";
    }

    private String resolveTreeUri(Uri treeUri) {
        if (treeUri == null) {
            return null;
        }
        String docId = DocumentsContract.getTreeDocumentId(treeUri);
        if (docId == null || docId.isEmpty()) {
            return null;
        }
        String[] parts = docId.split(":", 2);
        String vol = parts[0];
        String rel = parts.length > 1 ? parts[1] : "";
        if ("primary".equalsIgnoreCase(vol)) {
            String base = Environment.getExternalStorageDirectory().getAbsolutePath();
            return rel.isEmpty() ? base : (base + "/" + rel);
        }
        if ("home".equalsIgnoreCase(vol)) {
            String docs = Environment.getExternalStoragePublicDirectory(
                Environment.DIRECTORY_DOCUMENTS).getAbsolutePath();
            return rel.isEmpty() ? docs : (docs + "/" + rel);
        }
        if (vol.indexOf('/') >= 0 || "downloads".equalsIgnoreCase(vol) ||
            "raw".equalsIgnoreCase(vol)) {
            if ("raw".equalsIgnoreCase(vol) && rel.startsWith("/")) {
                return rel;
            }
            return null;
        }
        return rel.isEmpty() ? ("/storage/" + vol) : ("/storage/" + vol + "/" + rel);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (requestCode == REQ_MANAGE_STORAGE) {
            if (Build.VERSION.SDK_INT >= 30 && Environment.isExternalStorageManager()) {
                launchFolderPicker();
            } else {
                nativeOnSaveFolderPicked("ERR:All Files Access permission is required to save outside app storage");
            }
            return;
        }
        if (requestCode == REQ_PICK_SAVE_DIR) {
            if (resultCode != RESULT_OK || data == null || data.getData() == null) {
                nativeOnSaveFolderPicked("");
                return;
            }
            try {
                Uri uri = data.getData();
                String path = resolveTreeUri(uri);
                if (path == null) {
                    nativeOnSaveFolderPicked("ERR:Choose a local folder on device storage (e.g. Documents)");
                    return;
                }
                File dir = new File(path);
                if (dir.isDirectory() && dir.canWrite()) {
                    nativeOnSaveFolderPicked(dir.getAbsolutePath());
                } else {
                    nativeOnSaveFolderPicked("ERR:Folder is not writable (" + path + ")");
                }
            } catch (Exception e) {
                nativeOnSaveFolderPicked("ERR:Could not access selected folder");
            }
            return;
        }
        if (requestCode == REQ_PICK_OW_PACK) {
            if (resultCode != RESULT_OK || data == null || data.getData() == null) {
                nativeOnOwPackImported("", "");
                return;
            }
            final Uri uri = data.getData();
            final String displayName = queryDisplayName(uri);
            final String destDir = (mPendingOwPackDestDir != null && !mPendingOwPackDestDir.isEmpty())
                ? mPendingOwPackDestDir
                : new File(getFilesDir(), "ow_sprites").getAbsolutePath();
            mOwPackImporting = true;
            nativeOnOwPackImportStatus("Importing " + displayName + "...");
            Thread worker = new Thread(new Runnable() {
                @Override
                public void run() {
                    try {
                        OwSpritePackImporter.ImportResult res = OwSpritePackImporter.importFromUri(
                            EidosActivity.this,
                            uri,
                            displayName,
                            destDir,
                            new OwSpritePackImporter.ProgressCallback() {
                                @Override
                                public void onProgress(String msg) {
                                    nativeOnOwPackImportStatus(msg);
                                }
                            }
                        );
                        nativeOnOwPackImported(res.filename, res.message);
                    } catch (Throwable t) {
                        String msg = t.getMessage();
                        if (msg == null || msg.trim().isEmpty()) {
                            msg = t.getClass().getSimpleName();
                        }
                        nativeOnOwPackImported("", "ERR:" + msg);
                    } finally {
                        mOwPackImporting = false;
                    }
                }
            }, "ow-pack-import");
            worker.start();
            return;
        }
        if (requestCode == REQ_PICK_PLAYER_PACK) {
            if (resultCode != RESULT_OK || data == null || data.getData() == null) {
                nativeOnPlayerPackImported("", "");
                return;
            }
            final Uri uri = data.getData();
            final String displayName = queryDisplayName(uri);
            final String destDir = (mPendingPlayerPackDestDir != null && !mPendingPlayerPackDestDir.isEmpty())
                ? mPendingPlayerPackDestDir
                : new File(getFilesDir(), "player_sprites").getAbsolutePath();
            mPlayerPackImporting = true;
            nativeOnPlayerPackImportStatus("Importing " + displayName + "...");
            Thread worker = new Thread(new Runnable() {
                @Override
                public void run() {
                    try {
                        PlayerSpritePackImporter.ImportResult res = PlayerSpritePackImporter.importFromUri(
                            EidosActivity.this,
                            uri,
                            displayName,
                            destDir,
                            new PlayerSpritePackImporter.ProgressCallback() {
                                @Override
                                public void onProgress(String msg) {
                                    nativeOnPlayerPackImportStatus(msg);
                                }
                            }
                        );
                        nativeOnPlayerPackImported(res.filename, res.message);
                    } catch (Throwable t) {
                        String msg = t.getMessage();
                        if (msg == null || msg.trim().isEmpty()) {
                            msg = t.getClass().getSimpleName();
                        }
                        nativeOnPlayerPackImported("", "ERR:" + msg);
                    } finally {
                        mPlayerPackImporting = false;
                    }
                }
            }, "player-pack-import");
            worker.start();
            return;
        }
        super.onActivityResult(requestCode, resultCode, data);
    }
}
