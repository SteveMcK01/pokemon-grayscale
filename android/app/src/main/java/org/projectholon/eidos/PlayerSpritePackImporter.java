package org.projectholon.eidos;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.Uri;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.TreeMap;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/**
 * On-device Android importer converting a 1024x704 Custom Player Sprite Template PNG,
 * a direct .bwpp archive, or a .zip of loose player PNG/Nitro files into a validated
 * BWPP v1 pack inside <save_dir>/player_sprites/.
 *
 * Cell coordinates MUST stay in sync with tools/player_template.py.
 */
public final class PlayerSpritePackImporter {

    public interface ProgressCallback {
        void onProgress(String message);
    }

    public static final class ImportResult {
        public final String filename;
        public final int slotCount;
        public final String message;

        public ImportResult(String filename, int slotCount, String message) {
            this.filename = filename;
            this.slotCount = slotCount;
            this.message = message;
        }
    }

    private static final int SHEET_W = 1024;
    private static final int SHEET_H = 704;
    private static final byte[] BWPP_MAGIC = new byte[] { 'B', 'W', 'P', 'P' };
    private static final int BWPP_VERSION = 1;
    private static final int MAX_FILE_BYTES = 16 * 1024 * 1024;
    private static final int MAX_ZIP_ENTRY_BYTES = 8 * 1024 * 1024;

    private static final String[] RESERVED_STEMS = {
        "vanilla", "custom", "custom_v2"
    };

    private static final Map<String, Integer> OW_STEM_SLOTS = new HashMap<>();
    static {
        OW_STEM_SLOTS.put("hero_walk", 0);
        OW_STEM_SLOTS.put("hero_bike", 1);
        OW_STEM_SLOTS.put("hero_skateboard", 2);
        OW_STEM_SLOTS.put("hero_surf", 3);
        OW_STEM_SLOTS.put("hero_action_4", 4);
        OW_STEM_SLOTS.put("hero_action_5", 5);
        OW_STEM_SLOTS.put("hero_action_6", 6);
        OW_STEM_SLOTS.put("hero_action_7", 7);
        OW_STEM_SLOTS.put("hero_action_8", 8);
        OW_STEM_SLOTS.put("hero_action_9", 9);
        OW_STEM_SLOTS.put("vanilla_hero_skateboard", 10);
        OW_STEM_SLOTS.put("vanilla_heroine_skateboard", 11);
        OW_STEM_SLOTS.put("hero_fly", 26);
    }

    private PlayerSpritePackImporter() {
    }

    public static ImportResult importFromUri(
        Context ctx,
        Uri uri,
        String displayName,
        String destDirPath,
        ProgressCallback cb
    ) throws IOException {
        File destDir = new File(destDirPath);
        if (!destDir.exists() && !destDir.mkdirs()) {
            throw new IOException("Could not create folder: " + destDirPath);
        }

        byte[] raw = readAllBytes(ctx, uri, MAX_FILE_BYTES);
        if (raw.length < 16) {
            throw new IOException("Selected file is empty or too small");
        }

        String lowerName = (displayName != null ? displayName : "custom_player").toLowerCase(Locale.ROOT);
        String outStem = sanitizeStem(displayName);
        String outFilename = outStem + ".bwpp";
        File outFile = new File(destDir, outFilename);

        // 1. Direct .bwpp file
        if (isBwppHeader(raw)) {
            int count = validateBwpp(raw);
            writeAtomic(outFile, raw);
            return new ImportResult(outFilename, count,
                "Imported " + outFilename + " (" + count + " slots).");
        }

        // 2. ZIP archive (.bwpp, template PNG, or loose PNG/Nitro files)
        if (lowerName.endsWith(".zip") || isZipHeader(raw)) {
            emit(cb, "Scanning player pack archive...");
            Map<Integer, byte[]> slots = parseZipArchive(raw, cb);
            if (slots.isEmpty()) {
                throw new IOException("No valid player sprite assets found inside .zip");
            }
            byte[] bwpp = buildBwpp(slots);
            writeAtomic(outFile, bwpp);
            return new ImportResult(outFilename, slots.size(),
                "Imported " + outFilename + " from .zip (" + slots.size() + " slots).");
        }

        // 3. Direct template PNG (1024x704)
        emit(cb, "Decoding player sprite template...");
        Bitmap bmp = decodeBitmap(raw);
        if (bmp == null) {
            throw new IOException("Unrecognized file. Select a 1024x704 template .png, .bwpp, or .zip.");
        }
        try {
            if (bmp.getWidth() != SHEET_W || bmp.getHeight() != SHEET_H) {
                throw new IOException(
                    "Expected " + SHEET_W + "x" + SHEET_H + " template PNG (got "
                    + bmp.getWidth() + "x" + bmp.getHeight() + ")."
                );
            }
            emit(cb, "Slicing & packing player sprites...");
            Map<Integer, byte[]> slots = sliceTemplateBitmap(bmp);
            byte[] bwpp = buildBwpp(slots);
            writeAtomic(outFile, bwpp);
            return new ImportResult(outFilename, slots.size(),
                "Imported " + outFilename + " (" + slots.size() + " slots, "
                + (bwpp.length / 1024) + " KB).");
        } finally {
            bmp.recycle();
        }
    }

    public static String exportBundledTemplates(Context ctx, String destDirPath) throws IOException {
        File destDir = new File(destDirPath);
        if (!destDir.exists() && !destDir.mkdirs()) {
            throw new IOException("Could not create folder: " + destDirPath);
        }
        String[] names = new String[] {
            "pokebw_player_template_blank.png",
            "pokebw_player_template_custom_v2.png"
        };
        int copied = 0;
        for (String name : names) {
            byte[] data;
            try (InputStream is = ctx.getAssets().open(name)) {
                data = readStreamLimit(is, MAX_FILE_BYTES);
            }
            writeAtomic(new File(destDir, name), data);
            copied++;
        }
        return "Exported " + copied + " template PNGs to " + destDir.getAbsolutePath();
    }

    private static void emit(ProgressCallback cb, String msg) {
        if (cb != null && msg != null) {
            cb.onProgress(msg);
        }
    }

    private static String sanitizeStem(String displayName) {
        String base = (displayName != null ? displayName.trim() : "");
        int dot = base.lastIndexOf('.');
        if (dot > 0) {
            base = base.substring(0, dot);
        }
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < base.length(); i++) {
            char c = Character.toLowerCase(base.charAt(i));
            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-') {
                sb.append(c);
            } else if (c == ' ' || c == '.') {
                if (sb.length() > 0 && sb.charAt(sb.length() - 1) != '_') {
                    sb.append('_');
                }
            }
        }
        String stem = sb.toString();
        while (stem.startsWith("_") || stem.startsWith("-")) {
            stem = stem.substring(1);
        }
        while (stem.endsWith("_") || stem.endsWith("-")) {
            stem = stem.substring(0, stem.length() - 1);
        }
        if (stem.isEmpty()) {
            stem = "custom_player";
        }
        if (stem.length() > 48) {
            stem = stem.substring(0, 48);
        }
        for (String res : RESERVED_STEMS) {
            if (stem.equals(res)) {
                stem = stem + "_user";
                break;
            }
        }
        return stem;
    }

    private static byte[] readAllBytes(Context ctx, Uri uri, int maxBytes) throws IOException {
        try (InputStream is = ctx.getContentResolver().openInputStream(uri)) {
            if (is == null) {
                throw new IOException("Could not open selected file");
            }
            return readStreamLimit(is, maxBytes);
        }
    }

    private static byte[] readStreamLimit(InputStream is, int maxBytes) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] buf = new byte[16384];
        int total = 0;
        int n;
        while ((n = is.read(buf)) > 0) {
            total += n;
            if (total > maxBytes) {
                throw new IOException("File exceeds maximum allowed size (" + (maxBytes / (1024 * 1024)) + " MB)");
            }
            out.write(buf, 0, n);
        }
        return out.toByteArray();
    }

    private static void writeAtomic(File dst, byte[] data) throws IOException {
        File tmp = new File(dst.getParentFile(), dst.getName() + ".tmp");
        try (BufferedOutputStream bos = new BufferedOutputStream(new FileOutputStream(tmp))) {
            bos.write(data);
            bos.flush();
        }
        if (dst.exists() && !dst.delete()) {
            tmp.delete();
            throw new IOException("Could not replace existing file: " + dst.getName());
        }
        if (!tmp.renameTo(dst)) {
            tmp.delete();
            throw new IOException("Could not finalize file: " + dst.getName());
        }
    }

    private static boolean isBwppHeader(byte[] raw) {
        return raw.length >= 16 &&
            raw[0] == 'B' && raw[1] == 'W' && raw[2] == 'P' && raw[3] == 'P';
    }

    private static boolean isZipHeader(byte[] raw) {
        return raw.length >= 4 &&
            raw[0] == 'P' && raw[1] == 'K' && (raw[2] == 3 || raw[2] == 5 || raw[2] == 7);
    }

    private static int validateBwpp(byte[] raw) throws IOException {
        if (!isBwppHeader(raw)) {
            throw new IOException("Invalid BWPP magic");
        }
        ByteBuffer bb = ByteBuffer.wrap(raw).order(ByteOrder.LITTLE_ENDIAN);
        int ver = bb.getShort(4) & 0xFFFF;
        int cnt = bb.getShort(6) & 0xFFFF;
        if (ver != BWPP_VERSION || cnt <= 0 || cnt > 64 || 16 + cnt * 12 > raw.length) {
            throw new IOException("Invalid or corrupted BWPP header");
        }
        for (int i = 0; i < cnt; i++) {
            int doff = bb.getInt(16 + i * 12 + 4);
            int dsz = bb.getInt(16 + i * 12 + 8);
            if (doff < 16 + cnt * 12 || dsz < 0 || (long) doff + (long) dsz > raw.length) {
                throw new IOException("Truncated BWPP entry #" + i);
            }
        }
        return cnt;
    }

    private static Bitmap decodeBitmap(byte[] raw) {
        BitmapFactory.Options opts = new BitmapFactory.Options();
        opts.inScaled = false;
        opts.inPreferredConfig = Bitmap.Config.ARGB_8888;
        opts.inPremultiplied = false;
        return BitmapFactory.decodeByteArray(raw, 0, raw.length, opts);
    }

    private static Map<Integer, byte[]> parseZipArchive(byte[] zipBytes, ProgressCallback cb) throws IOException {
        Map<Integer, byte[]> slots = new TreeMap<>();
        try (ZipInputStream zis = new ZipInputStream(
                new BufferedInputStream(new java.io.ByteArrayInputStream(zipBytes), 32768))) {
            ZipEntry ent;
            while ((ent = zis.getNextEntry()) != null) {
                if (ent.isDirectory()) {
                    continue;
                }
                String entryName = ent.getName();
                int slash = Math.max(entryName.lastIndexOf('/'), entryName.lastIndexOf('\\'));
                String base = (slash >= 0) ? entryName.substring(slash + 1) : entryName;
                if (base.isEmpty() || base.startsWith(".") || entryName.contains("__MACOSX")) {
                    continue;
                }
                String lower = base.toLowerCase(Locale.ROOT);
                byte[] data = readStreamLimit(zis, MAX_ZIP_ENTRY_BYTES);

                if (lower.endsWith(".bwpp") && isBwppHeader(data)) {
                    validateBwpp(data);
                    return unpackBwpp(data);
                }

                int dot = lower.lastIndexOf('.');
                if (dot <= 0) {
                    continue;
                }
                String stem = lower.substring(0, dot);
                String ext = lower.substring(dot + 1);

                // Check OW BTX0 / NSBTX / PNG stems
                Integer owSlot = OW_STEM_SLOTS.get(stem);
                if (owSlot != null) {
                    if (ext.equals("btx0") || ext.equals("nsbtx")) {
                        slots.put(owSlot, data);
                    } else if (ext.equals("png")) {
                        Bitmap bmp = decodeBitmap(data);
                        if (bmp != null) {
                            try {
                                slots.put(owSlot, encodeOwBitmap(bmp));
                            } finally {
                                bmp.recycle();
                            }
                        }
                    }
                    continue;
                }

                // G2D PNG sheets
                if (ext.equals("png")) {
                    Bitmap bmp = decodeBitmap(data);
                    if (bmp == null) {
                        continue;
                    }
                    try {
                        if (bmp.getWidth() == SHEET_W && bmp.getHeight() == SHEET_H) {
                            emit(cb, "Slicing template PNG from archive...");
                            return sliceTemplateBitmap(bmp);
                        }
                        if (stem.equals("hero_battle_back")) {
                            int[] px = extractBitmapPixels(bmp);
                            int[] pal = new int[16];
                            byte[] idx = quantizePalette(px, 16, pal);
                            slots.put(12, compressLz10(buildNcgr4bpp(bmp.getWidth(), bmp.getHeight(), idx, false)));
                            slots.put(13, compressLz10(buildNcgr4bpp(bmp.getWidth(), bmp.getHeight(), idx, true)));
                            slots.put(14, buildNclr16(pal));
                        } else if (stem.equals("hero_battle_front")) {
                            int[] px = extractBitmapPixels(bmp);
                            int[] pal = new int[16];
                            byte[] idx = quantizePalette(px, 16, pal);
                            slots.put(15, compressLz10(buildNcgr4bpp(bmp.getWidth(), bmp.getHeight(), idx, false)));
                            slots.put(16, compressLz10(buildNcgr4bpp(bmp.getWidth(), bmp.getHeight(), idx, true)));
                            slots.put(17, buildNclr16(pal));
                        } else if (stem.equals("hero_title")) {
                            int[] px = extractBitmapPixels(bmp);
                            int[] pal = new int[16];
                            byte[] idx = quantizePalette(px, 16, pal);
                            slots.put(18, buildNcgr4bpp(bmp.getWidth(), bmp.getHeight(), idx, false));
                            slots.put(19, buildNclr16(pal));
                        } else if (stem.equals("skateboard_icon")) {
                            int[] rawPx = extractBitmapPixels(bmp);
                            int[] pad = padPixels(rawPx, bmp.getWidth(), bmp.getHeight(), 32, 32);
                            int[] pal = new int[16];
                            byte[] idx = quantizePalette(pad, 16, pal);
                            slots.put(20, buildNcgr4bpp(32, 32, idx, false));
                            slots.put(21, buildNclr16(pal));
                        } else if (stem.equals("hero_xtrans") && bmp.getWidth() == 128 && bmp.getHeight() == 192) {
                            int[] px = extractBitmapPixels(bmp);
                            int[] pal = new int[256];
                            byte[] idx = quantizePalette(px, 64, pal);
                            slots.put(22, compressLz10(buildNcgr8bpp(128, 192, idx)));
                            slots.put(23, buildNclr256(pal));
                        } else if (stem.equals("hero_vs") && bmp.getWidth() == 128 && bmp.getHeight() == 128) {
                            int[] px = extractBitmapPixels(bmp);
                            int[] pal16 = new int[16];
                            byte[] idx = quantizePalette(px, 16, pal16);
                            int[] pal256 = new int[256];
                            System.arraycopy(pal16, 0, pal256, 0, 16);
                            slots.put(24, compressLz10(buildNcgr4bpp(128, 128, idx, false)));
                            slots.put(25, buildNclr256(pal256));
                        }
                    } finally {
                        bmp.recycle();
                    }
                    continue;
                }

                // Raw Nitro files
                if (stem.equals("hero_battle_back") && ext.equals("ncgr")) slots.put(12, ensureLz10Ncgr(data));
                else if (stem.equals("hero_battle_back") && ext.equals("ncbr")) slots.put(13, ensureLz10Ncgr(data));
                else if (stem.equals("hero_battle_back") && ext.equals("nclr")) slots.put(14, data);
                else if (stem.equals("hero_battle_front") && ext.equals("ncgr")) slots.put(15, ensureLz10Ncgr(data));
                else if (stem.equals("hero_battle_front") && ext.equals("ncbr")) slots.put(16, ensureLz10Ncgr(data));
                else if (stem.equals("hero_battle_front") && ext.equals("nclr")) slots.put(17, data);
                else if (stem.equals("hero_title") && ext.equals("ncgr")) slots.put(18, data);
                else if (stem.equals("hero_title") && ext.equals("nclr")) slots.put(19, data);
                else if (stem.equals("skateboard_icon") && ext.equals("ncgr")) slots.put(20, data);
                else if (stem.equals("skateboard_icon") && ext.equals("nclr")) slots.put(21, data);
                else if (stem.equals("hero_xtrans") && ext.equals("ncgr")) slots.put(22, ensureLz10Ncgr(data));
                else if (stem.equals("hero_xtrans") && ext.equals("nclr")) slots.put(23, data);
                else if (stem.equals("hero_vs") && ext.equals("ncgr")) slots.put(24, ensureLz10Ncgr(data));
                else if (stem.equals("hero_vs") && ext.equals("nclr")) slots.put(25, data);
            }
        }
        return slots;
    }

    private static Map<Integer, byte[]> unpackBwpp(byte[] raw) {
        Map<Integer, byte[]> out = new TreeMap<>();
        ByteBuffer bb = ByteBuffer.wrap(raw).order(ByteOrder.LITTLE_ENDIAN);
        int cnt = bb.getShort(6) & 0xFFFF;
        for (int i = 0; i < cnt; i++) {
            int sid = bb.getShort(16 + i * 12) & 0xFFFF;
            int doff = bb.getInt(16 + i * 12 + 4);
            int dsz = bb.getInt(16 + i * 12 + 8);
            out.put(sid, Arrays.copyOfRange(raw, doff, doff + dsz));
        }
        return out;
    }

    /* ------------------------------------------------------------------ */
    /* Template Slicing (exact mirror of tools/player_template.py)        */
    /* ------------------------------------------------------------------ */

    private static int[] extractBitmapPixels(Bitmap bmp) {
        int w = bmp.getWidth();
        int h = bmp.getHeight();
        int[] px = new int[w * h];
        bmp.getPixels(px, 0, w, 0, 0, w, h);
        return px;
    }

    private static int[] cropCell(int[] sheet, int x, int y, int w, int h) {
        int[] out = new int[w * h];
        for (int row = 0; row < h; row++) {
            System.arraycopy(sheet, (y + row) * SHEET_W + x, out, row * w, w);
        }
        return out;
    }

    private static int[] cropGroup4x3(int[] sheet, int originX, int originY, int idx) {
        int g = idx / 3;
        int f = idx % 3;
        return cropCell(sheet, originX + g * 120 + f * 36, originY, 32, 32);
    }

    private static boolean isNonEmpty(int[] px) {
        for (int c : px) {
            if (((c >>> 24) & 0xFF) >= 128) {
                return true;
            }
        }
        return false;
    }

    private static int[] stackVertical(int[][] cells, int w, int h) {
        int[] out = new int[cells.length * w * h];
        int frameLen = w * h;
        for (int i = 0; i < cells.length; i++) {
            System.arraycopy(cells[i], 0, out, i * frameLen, frameLen);
        }
        return out;
    }

    private static void blit(int[] dst, int dw, int dh, int[] src, int sw, int sh, int dx, int dy) {
        for (int y = 0; y < sh; y++) {
            int ty = dy + y;
            if (ty < 0 || ty >= dh) continue;
            for (int x = 0; x < sw; x++) {
                int tx = dx + x;
                if (tx < 0 || tx >= dw) continue;
                dst[ty * dw + tx] = src[y * sw + x];
            }
        }
    }

    private static int[] padPixels(int[] src, int sw, int sh, int tw, int th) {
        int[] out = new int[tw * th];
        blit(out, tw, th, src, Math.min(sw, tw), Math.min(sh, th), 0, 0);
        return out;
    }

    private static Map<Integer, byte[]> sliceTemplateBitmap(Bitmap bmp) throws IOException {
        int[] sheet = extractBitmapPixels(bmp);
        Map<Integer, byte[]> slots = new TreeMap<>();

        // 1. Walk (0..11)
        int[][] walk = new int[12][];
        boolean hasWalk = false;
        for (int i = 0; i < 12; i++) {
            walk[i] = cropGroup4x3(sheet, 16, 66, i);
            if (isNonEmpty(walk[i])) hasWalk = true;
        }
        if (!hasWalk) {
            throw new IOException("Template WALK section is empty — draw at least the Walk frames.");
        }
        int[] su = isNonEmpty(walk[0]) ? walk[0] : walk[3];
        int[] sd = isNonEmpty(walk[3]) ? walk[3] : su;
        int[] sl = isNonEmpty(walk[6]) ? walk[6] : sd;
        int[] sr = isNonEmpty(walk[9]) ? walk[9] : sl;
        int[][] standDirs = new int[][] { su, sd, sl, sr };
        for (int g = 0; g < 4; g++) {
            for (int f = 0; f < 3; f++) {
                int idx = g * 3 + f;
                if (!isNonEmpty(walk[idx])) walk[idx] = standDirs[g];
            }
        }

        // Run (12..23)
        int[][] run = new int[12][];
        for (int i = 0; i < 12; i++) {
            int[] c = cropGroup4x3(sheet, 516, 66, i);
            run[i] = isNonEmpty(c) ? c : walk[i];
        }

        // Walk turns (24..31)
        int[][] defTurns = new int[][] { su, su, sd, sd, sl, sl, sr, sr };
        int[][] walkAll = new int[32][];
        System.arraycopy(walk, 0, walkAll, 0, 12);
        System.arraycopy(run, 0, walkAll, 12, 12);
        for (int i = 0; i < 8; i++) {
            int[] c = cropCell(sheet, 16 + i * 36, 626, 32, 32);
            walkAll[24 + i] = isNonEmpty(c) ? c : defTurns[i];
        }
        slots.put(0, encodeOwPixels(32, 1024, stackVertical(walkAll, 32, 32)));

        // 2. Skateboard (0..11 + turns 12..15)
        int[][] skate = new int[16][];
        boolean hasSkate = false;
        for (int i = 0; i < 12; i++) {
            skate[i] = cropGroup4x3(sheet, 516, 132, i);
            if (isNonEmpty(skate[i])) hasSkate = true;
        }
        if (hasSkate) {
            for (int i = 0; i < 12; i++) {
                if (!isNonEmpty(skate[i])) skate[i] = walk[i];
            }
            int[][] sDef = new int[][] { skate[0], skate[3], skate[6], skate[9] };
            for (int i = 0; i < 4; i++) {
                int[] c = cropCell(sheet, 516 + i * 36, 626, 32, 32);
                skate[12 + i] = isNonEmpty(c) ? c : sDef[i];
            }
            slots.put(2, encodeOwPixels(32, 512, stackVertical(skate, 32, 32)));
        }

        // 3. Bicycle (0..11 + turns 12..15)
        int[][] bike = new int[16][];
        boolean hasBike = false;
        for (int i = 0; i < 12; i++) {
            bike[i] = cropGroup4x3(sheet, 16, 132, i);
            if (isNonEmpty(bike[i])) hasBike = true;
        }
        if (hasBike) {
            for (int i = 0; i < 12; i++) {
                if (!isNonEmpty(bike[i])) bike[i] = hasSkate ? skate[i] : walk[i];
            }
            int[][] bDef = new int[][] { bike[0], bike[3], bike[6], bike[9] };
            for (int i = 0; i < 4; i++) {
                int[] c = cropCell(sheet, 336 + i * 36, 626, 32, 32);
                bike[12 + i] = isNonEmpty(c) ? c : bDef[i];
            }
            slots.put(1, encodeOwPixels(32, 512, stackVertical(bike, 32, 32)));
        }

        // 4. Surf (0..7)
        int[] surfXs = new int[] { 16, 52, 88, 124, 176, 212, 248, 284 };
        int[][] surf = new int[8][];
        boolean hasSurf = false;
        for (int i = 0; i < 8; i++) {
            surf[i] = cropCell(sheet, surfXs[i], 198, 32, 32);
            if (isNonEmpty(surf[i])) hasSurf = true;
        }
        if (hasSurf) {
            for (int i = 0; i < 4; i++) {
                if (!isNonEmpty(surf[i])) surf[i] = standDirs[i];
            }
            for (int i = 4; i < 8; i++) {
                if (!isNonEmpty(surf[i])) surf[i] = surf[i - 4];
            }
            slots.put(3, encodeOwPixels(32, 256, stackVertical(surf, 32, 32)));
        }

        // 5. HM Fly (0..3)
        int[][] fly = new int[4][];
        boolean hasFly = false;
        for (int i = 0; i < 4; i++) {
            fly[i] = cropCell(sheet, 340 + i * 36, 198, 32, 32);
            if (isNonEmpty(fly[i])) hasFly = true;
        }
        if (hasFly) {
            for (int i = 0; i < 4; i++) {
                if (!isNonEmpty(fly[i])) fly[i] = sd;
            }
            slots.put(26, encodeOwPixels(32, 128, stackVertical(fly, 32, 32)));
        }

        // 6. Action 4 (Item Get)
        int[] a4c0 = cropCell(sheet, 516, 198, 32, 32);
        int[] a4c1 = cropCell(sheet, 552, 198, 32, 32);
        int[] a4Hold = isNonEmpty(a4c0) ? a4c0 : sd;
        int[] a4Bob = isNonEmpty(a4c1) ? a4c1 : a4Hold;
        slots.put(4, encodeOwPixels(32, 256, stackVertical(
            new int[][] { a4Hold, sd, su, sl, sr, a4Hold, a4Bob, sd }, 32, 32)));

        // Actions 5, 6, 7, 9
        int[] actSlots = new int[] { 5, 6, 7, 9 };
        int[] actXs = new int[] { 600, 684, 768, 852 };
        for (int ai = 0; ai < actSlots.length; ai++) {
            int[] c0 = cropCell(sheet, actXs[ai], 198, 32, 32);
            int[] c1 = cropCell(sheet, actXs[ai] + 36, 198, 32, 32);
            boolean hasC0 = isNonEmpty(c0);
            int[] pose = hasC0 ? c0 : a4Hold;
            int[] bob = isNonEmpty(c1) ? c1 : (hasC0 ? pose : a4Bob);
            slots.put(actSlots[ai], encodeOwPixels(32, 256, stackVertical(
                new int[][] { su, sd, sl, sr, pose, bob, sd, sd }, 32, 32)));
        }

        // 7. Fishing (Action 8: 64x64 x 8)
        int[] fishXs = new int[] { 16, 84, 164, 232, 312, 380, 460, 528 };
        int[][] fish = new int[8][];
        boolean hasFish = false;
        for (int i = 0; i < 8; i++) {
            fish[i] = cropCell(sheet, fishXs[i], 264, 64, 64);
            if (isNonEmpty(fish[i])) hasFish = true;
        }
        if (hasFish) {
            for (int d = 0; d < 4; d++) {
                for (int f = 0; f < 2; f++) {
                    int idx = d * 2 + f;
                    if (!isNonEmpty(fish[idx])) {
                        if (f == 1 && isNonEmpty(fish[idx - 1])) {
                            fish[idx] = fish[idx - 1];
                        } else {
                            int[] c64 = new int[64 * 64];
                            blit(c64, 64, 64, standDirs[d], 32, 32, 16, 16);
                            fish[idx] = c64;
                        }
                    }
                }
            }
            slots.put(8, encodeOwPixels(64, 512, stackVertical(fish, 64, 64)));
        }

        // 8. Bag Skateboard Icon (24x24 -> padded 32x32)
        int[] ic24 = cropCell(sheet, 948, 202, 24, 24);
        if (isNonEmpty(ic24)) {
            int[] pad = padPixels(ic24, 24, 24, 32, 32);
            int[] pal = new int[16];
            byte[] idx = quantizePalette(pad, 16, pal);
            slots.put(20, buildNcgr4bpp(32, 32, idx, false));
            slots.put(21, buildNclr16(pal));
        }

        // 9. Battle Back (256x128)
        int[] bb = cropCell(sheet, 16, 376, 256, 128);
        if (isNonEmpty(bb)) {
            int[] pal = new int[16];
            byte[] idx = quantizePalette(bb, 16, pal);
            slots.put(12, compressLz10(buildNcgr4bpp(256, 128, idx, false)));
            slots.put(13, compressLz10(buildNcgr4bpp(256, 128, idx, true)));
            slots.put(14, buildNclr16(pal));
        }

        // 10. Battle Front (80x80 -> top-left of 256x128)
        int[] bf80 = cropCell(sheet, 300, 376, 80, 80);
        if (isNonEmpty(bf80)) {
            int[] bf256 = new int[256 * 128];
            blit(bf256, 256, 128, bf80, 80, 80, 0, 0);
            int[] pal = new int[16];
            byte[] idx = quantizePalette(bf256, 16, pal);
            slots.put(15, compressLz10(buildNcgr4bpp(256, 128, idx, false)));
            slots.put(16, compressLz10(buildNcgr4bpp(256, 128, idx, true)));
            slots.put(17, buildNclr16(pal));
        }

        // 11. VS Mugshot (128x128, 4bpp + 256-entry NCLR)
        int[] vs = cropCell(sheet, 412, 376, 128, 128);
        if (isNonEmpty(vs)) {
            int[] pal16 = new int[16];
            byte[] idx = quantizePalette(vs, 16, pal16);
            int[] pal256 = new int[256];
            System.arraycopy(pal16, 0, pal256, 0, 16);
            slots.put(24, compressLz10(buildNcgr4bpp(128, 128, idx, false)));
            slots.put(25, buildNclr256(pal256));
        }

        // 12. Xtransceiver Portrait (128x192, 8bpp up to 63 colors + 256-entry NCLR)
        int[] xt = cropCell(sheet, 572, 376, 128, 192);
        if (isNonEmpty(xt)) {
            int[] pal256 = new int[256];
            byte[] idx = quantizePalette(xt, 64, pal256);
            slots.put(22, compressLz10(buildNcgr8bpp(128, 192, idx)));
            slots.put(23, buildNclr256(pal256));
        }

        return slots;
    }

    /* ------------------------------------------------------------------ */
    /* BGR555 Quantizer & Nitro / LZ10 / BWPP Encoders                    */
    /* ------------------------------------------------------------------ */

    private static int argbToBgr555(int argb) {
        int r = (argb >>> 16) & 0xFF;
        int g = (argb >>> 8) & 0xFF;
        int b = argb & 0xFF;
        return ((r >> 3) & 31) | (((g >> 3) & 31) << 5) | (((b >> 3) & 31) << 10);
    }

    private static int colorDist2(int c0, int c1) {
        int dr = (c0 & 31) - (c1 & 31);
        int dg = ((c0 >> 5) & 31) - ((c1 >> 5) & 31);
        int db = ((c0 >> 10) & 31) - ((c1 >> 10) & 31);
        return dr * dr + dg * dg + db * db;
    }

    private static byte[] quantizePalette(int[] argbPixels, int maxColors, int[] outPal) {
        int limit = Math.max(1, maxColors - 1);
        Map<Integer, Integer> freq = new HashMap<>();
        int[] bgr = new int[argbPixels.length];
        for (int i = 0; i < argbPixels.length; i++) {
            int px = argbPixels[i];
            if (((px >>> 24) & 0xFF) < 128) {
                bgr[i] = -1;
            } else {
                int c = argbToBgr555(px);
                bgr[i] = c;
                Integer prev = freq.get(c);
                freq.put(c, prev == null ? 1 : prev + 1);
            }
        }

        List<Map.Entry<Integer, Integer>> ranked = new ArrayList<>(freq.entrySet());
        ranked.sort(new Comparator<Map.Entry<Integer, Integer>>() {
            @Override
            public int compare(Map.Entry<Integer, Integer> a, Map.Entry<Integer, Integer> b) {
                int cmp = Integer.compare(b.getValue(), a.getValue());
                return cmp != 0 ? cmp : Integer.compare(a.getKey(), b.getKey());
            }
        });

        Arrays.fill(outPal, 0);
        int used = 1; // index 0 = transparent
        if (ranked.size() <= limit) {
            for (Map.Entry<Integer, Integer> e : ranked) {
                outPal[used++] = e.getKey();
            }
        } else {
            int[] minD2s = new int[] { 24, 16, 8, 4, 1, 0 };
            boolean[] picked = new boolean[ranked.size()];
            for (int minD2 : minD2s) {
                for (int i = 0; i < ranked.size() && used <= limit; i++) {
                    if (picked[i]) continue;
                    int c = ranked.get(i).getKey();
                    boolean ok = true;
                    for (int j = 1; j < used; j++) {
                        if (colorDist2(c, outPal[j]) < minD2) {
                            ok = false;
                            break;
                        }
                    }
                    if (ok) {
                        outPal[used++] = c;
                        picked[i] = true;
                    }
                }
            }
        }

        byte[] indices = new byte[bgr.length];
        Map<Integer, Integer> cache = new HashMap<>();
        for (int i = 0; i < bgr.length; i++) {
            int c = bgr[i];
            if (c < 0) {
                indices[i] = 0;
                continue;
            }
            Integer cached = cache.get(c);
            if (cached != null) {
                indices[i] = cached.byteValue();
                continue;
            }
            int bestI = 1;
            int bestD = Integer.MAX_VALUE;
            for (int pi = 1; pi < used; pi++) {
                int d = colorDist2(c, outPal[pi]);
                if (d < bestD) {
                    bestD = d;
                    bestI = pi;
                    if (d == 0) break;
                }
            }
            cache.put(c, bestI);
            indices[i] = (byte) bestI;
        }
        return indices;
    }

    private static int log2SizeCode(int px) throws IOException {
        switch (px) {
            case 8: return 0;
            case 16: return 1;
            case 32: return 2;
            case 64: return 3;
            case 128: return 4;
            case 256: return 5;
            case 512: return 6;
            case 1024: return 7;
            default: throw new IOException("Unsupported DS texture dimension: " + px);
        }
    }

    private static byte[] encodeOwBitmap(Bitmap bmp) throws IOException {
        return encodeOwPixels(bmp.getWidth(), bmp.getHeight(), extractBitmapPixels(bmp));
    }

    private static byte[] encodeOwPixels(int width, int height, int[] argb) throws IOException {
        int[] pal = new int[16];
        byte[] idx = quantizePalette(argb, 16, pal);
        return buildSingleBtx0(width, height, idx, pal);
    }

    private static byte[] buildSingleBtx0(int width, int height, byte[] indices, int[] pal16) throws IOException {
        int sCode = log2SizeCode(width);
        int tCode = log2SizeCode(height);
        int texelBytes = (width * height) / 2;
        int palBytes = 32;
        int texDictSize = 44;
        int palDictSize = 40;
        int tex0HdrSize = 0x3C;
        int ofsTex = tex0HdrSize + texDictSize + palDictSize;
        int ofsPal = ofsTex + texelBytes;
        int tex0Size = ofsPal + palBytes;
        int fileSize = 0x14 + tex0Size;

        ByteBuffer buf = ByteBuffer.allocate(fileSize).order(ByteOrder.LITTLE_ENDIAN);
        // File header (0x14 bytes)
        buf.put(new byte[] { 'B', 'T', 'X', '0' });
        buf.putShort((short) 0xFEFF);
        buf.putShort((short) 1);
        buf.putInt(fileSize);
        buf.putShort((short) 0x10);
        buf.putShort((short) 1);
        buf.putInt(0x14);

        // TEX0 header (0x3C bytes)
        int t0 = buf.position();
        buf.put(new byte[] { 'T', 'E', 'X', '0' });
        buf.putInt(tex0Size);
        buf.putShort(t0 + 0x0C, (short) (texelBytes >>> 3));
        buf.putShort(t0 + 0x0E, (short) 0x3C);
        buf.putInt(t0 + 0x14, ofsTex);
        buf.putShort(t0 + 0x1E, (short) 0x3C);
        buf.putInt(t0 + 0x24, ofsPal);
        buf.putInt(t0 + 0x28, ofsPal);
        buf.putShort(t0 + 0x30, (short) 4);
        buf.putShort(t0 + 0x34, (short) (0x3C + texDictSize));
        buf.putInt(t0 + 0x38, ofsPal);
        buf.position(t0 + tex0HdrSize);

        // Texture dictionary (44 bytes)
        int params = (sCode << 4) | (tCode << 7) | (3 << 10) | (1 << 13);
        int extra = (width & 0x7FF) | ((height & 0x7FF) << 11) | (1 << 31);
        buf.put((byte) 0).put((byte) 1);
        buf.putShort((short) texDictSize).putShort((short) 8).putShort((short) 16);
        buf.put((byte) 0x7F).put((byte) 1).put((byte) 0).put((byte) 0);
        buf.put((byte) 0x00).put((byte) 1).put((byte) 0).put((byte) 0);
        buf.putShort((short) 8).putShort((short) 28);
        buf.putShort((short) 0).putShort((short) params).putInt(extra);
        putFixedAscii(buf, "pl_ow", 16);

        // Palette dictionary (40 bytes)
        buf.put((byte) 0).put((byte) 1);
        buf.putShort((short) palDictSize).putShort((short) 8).putShort((short) 16);
        buf.put((byte) 0x7F).put((byte) 1).put((byte) 0).put((byte) 0);
        buf.put((byte) 0x00).put((byte) 1).put((byte) 0).put((byte) 0);
        buf.putShort((short) 4).putShort((short) 24);
        buf.putShort((short) 0).putShort((short) 0);
        putFixedAscii(buf, "pl_ow_pl", 16);

        // 4bpp texels
        for (int i = 0; i < indices.length; i += 2) {
            buf.put((byte) ((indices[i] & 0xF) | ((indices[i + 1] & 0xF) << 4)));
        }
        // BGR555 palette
        for (int i = 0; i < 16; i++) {
            buf.putShort((short) (pal16[i] & 0x7FFF));
        }
        return buf.array();
    }

    private static void putFixedAscii(ByteBuffer buf, String s, int len) {
        byte[] b = s.getBytes(StandardCharsets.US_ASCII);
        for (int i = 0; i < len; i++) {
            buf.put(i < b.length ? b[i] : (byte) 0);
        }
    }

    private static byte[] buildNclr16(int[] pal16) {
        ByteBuffer buf = ByteBuffer.allocate(72).order(ByteOrder.LITTLE_ENDIAN);
        buf.put(new byte[] { 'R', 'L', 'C', 'N' });
        buf.putShort((short) 0xFEFF).putShort((short) 0x0100);
        buf.putInt(72).putShort((short) 0x10).putShort((short) 1);
        buf.put(new byte[] { 'T', 'T', 'L', 'P' });
        buf.putInt(0x38).putInt(3).putInt(0).putInt(32).putInt(0x10);
        for (int i = 0; i < 16; i++) {
            buf.putShort((short) (pal16[i] & 0x7FFF));
        }
        return buf.array();
    }

    private static byte[] buildNclr256(int[] pal256) {
        ByteBuffer buf = ByteBuffer.allocate(552).order(ByteOrder.LITTLE_ENDIAN);
        buf.put(new byte[] { 'R', 'L', 'C', 'N' });
        buf.putShort((short) 0xFEFF).putShort((short) 0x0100);
        buf.putInt(552).putShort((short) 0x10).putShort((short) 1);
        buf.put(new byte[] { 'T', 'T', 'L', 'P' });
        buf.putInt(0x218).putInt(4).putInt(0).putInt(512).putInt(0x10);
        for (int i = 0; i < 256; i++) {
            buf.putShort((short) (pal256[i] & 0x7FFF));
        }
        return buf.array();
    }

    private static byte[] buildNcgr4bpp(int w, int h, byte[] indices, boolean linear) throws IOException {
        if (w % 8 != 0 || h % 8 != 0) {
            throw new IOException("NCGR dimensions must be multiples of 8");
        }
        int tilesW = w / 8;
        int tilesH = h / 8;
        int dataSize = (w * h) / 2;
        int fileSize = 0x30 + dataSize;
        ByteBuffer buf = ByteBuffer.allocate(fileSize).order(ByteOrder.LITTLE_ENDIAN);
        buf.put(new byte[] { 'R', 'G', 'C', 'N' });
        buf.putShort((short) 0xFEFF).putShort((short) 0x0100);
        buf.putInt(fileSize).putShort((short) 0x10).putShort((short) 1);
        buf.put(new byte[] { 'R', 'A', 'H', 'C' });
        buf.putInt(0x20 + dataSize);
        buf.putShort((short) tilesH).putShort((short) tilesW);
        buf.putInt(3).putInt(0).putInt(linear ? 1 : 0).putInt(dataSize).putInt(0x18);

        if (linear) {
            for (int i = 0; i < indices.length; i += 2) {
                buf.put((byte) ((indices[i] & 0xF) | ((indices[i + 1] & 0xF) << 4)));
            }
        } else {
            for (int ty = 0; ty < tilesH; ty++) {
                for (int tx = 0; tx < tilesW; tx++) {
                    for (int py = 0; py < 8; py++) {
                        int y = ty * 8 + py;
                        for (int px = 0; px < 8; px += 2) {
                            int x = tx * 8 + px;
                            int p0 = indices[y * w + x] & 0xF;
                            int p1 = indices[y * w + x + 1] & 0xF;
                            buf.put((byte) (p0 | (p1 << 4)));
                        }
                    }
                }
            }
        }
        return buf.array();
    }

    private static byte[] buildNcgr8bpp(int w, int h, byte[] indices) throws IOException {
        if (w % 8 != 0 || h % 8 != 0) {
            throw new IOException("NCGR dimensions must be multiples of 8");
        }
        int tilesW = w / 8;
        int tilesH = h / 8;
        int dataSize = w * h;
        int fileSize = 0x30 + dataSize;
        ByteBuffer buf = ByteBuffer.allocate(fileSize).order(ByteOrder.LITTLE_ENDIAN);
        buf.put(new byte[] { 'R', 'G', 'C', 'N' });
        buf.putShort((short) 0xFEFF).putShort((short) 0x0100);
        buf.putInt(fileSize).putShort((short) 0x10).putShort((short) 1);
        buf.put(new byte[] { 'R', 'A', 'H', 'C' });
        buf.putInt(0x20 + dataSize);
        buf.putShort((short) tilesH).putShort((short) tilesW);
        buf.putInt(4).putInt(0).putInt(0).putInt(dataSize).putInt(0x18);

        for (int ty = 0; ty < tilesH; ty++) {
            for (int tx = 0; tx < tilesW; tx++) {
                for (int py = 0; py < 8; py++) {
                    int y = ty * 8 + py;
                    buf.put(indices, y * w + tx * 8, 8);
                }
            }
        }
        return buf.array();
    }

    private static byte[] ensureLz10Ncgr(byte[] blob) {
        if (blob.length >= 4 && blob[0] == 'R' && blob[1] == 'G' && blob[2] == 'C' && blob[3] == 'N') {
            return compressLz10(blob);
        }
        return blob;
    }

    /** Fast literal-safe DS LZ10 compressor (`0x10` header + sliding window). */
    private static byte[] compressLz10(byte[] data) {
        int n = data.length;
        ByteArrayOutputStream out = new ByteArrayOutputStream(n + 16);
        out.write(0x10);
        out.write(n & 0xFF);
        out.write((n >>> 8) & 0xFF);
        out.write((n >>> 16) & 0xFF);

        // Simple 24-bit trigram hash table for compact, fast LZ10 compression
        final int HASH_MASK = 0x3FFF;
        int[] head = new int[HASH_MASK + 1];
        Arrays.fill(head, -1);
        int[] prev = new int[n];
        Arrays.fill(prev, -1);

        int i = 0;
        while (i < n) {
            byte[] block = new byte[17];
            int bpos = 1;
            int flags = 0;
            for (int bit = 0; bit < 8 && i < n; bit++) {
                int bestLen = 0;
                int bestDisp = 0;
                if (i + 3 <= n) {
                    int h = (((data[i] & 0xFF) << 8) ^ ((data[i + 1] & 0xFF) << 4) ^ (data[i + 2] & 0xFF)) & HASH_MASK;
                    int pos = head[h];
                    int steps = 0;
                    int maxLen = Math.min(18, n - i);
                    while (pos >= 0 && i - pos <= 4096 && steps < 24) {
                        if (data[pos] == data[i] && data[pos + 1] == data[i + 1] && data[pos + 2] == data[i + 2]) {
                            int ml = 3;
                            while (ml < maxLen && data[pos + ml] == data[i + ml]) {
                                ml++;
                            }
                            if (ml > bestLen) {
                                bestLen = ml;
                                bestDisp = i - pos;
                                if (bestLen == 18) break;
                            }
                        }
                        pos = prev[pos];
                        steps++;
                    }
                    if (bestLen >= 3) {
                        flags |= (1 << (7 - bit));
                        int encDisp = bestDisp - 1;
                        int encLen = bestLen - 3;
                        block[bpos++] = (byte) (((encLen & 0x0F) << 4) | ((encDisp >>> 8) & 0x0F));
                        block[bpos++] = (byte) (encDisp & 0xFF);
                        for (int k = i; k < i + bestLen && k + 3 <= n; k++) {
                            int hk = (((data[k] & 0xFF) << 8) ^ ((data[k + 1] & 0xFF) << 4) ^ (data[k + 2] & 0xFF)) & HASH_MASK;
                            prev[k] = head[hk];
                            head[hk] = k;
                        }
                        i += bestLen;
                    } else {
                        block[bpos++] = data[i];
                        prev[i] = head[h];
                        head[h] = i;
                        i++;
                    }
                } else {
                    block[bpos++] = data[i++];
                }
            }
            block[0] = (byte) flags;
            out.write(block, 0, bpos);
        }
        return out.toByteArray();
    }

    private static byte[] buildBwpp(Map<Integer, byte[]> entries) {
        int count = entries.size();
        int curOff = 16 + count * 12;
        ByteArrayOutputStream table = new ByteArrayOutputStream(count * 12);
        ByteArrayOutputStream payload = new ByteArrayOutputStream();
        ByteBuffer tmp = ByteBuffer.allocate(16).order(ByteOrder.LITTLE_ENDIAN);

        tmp.put(BWPP_MAGIC);
        tmp.putShort((short) BWPP_VERSION);
        tmp.putShort((short) count);
        tmp.putInt(0);
        tmp.putInt(0);

        for (Map.Entry<Integer, byte[]> e : entries.entrySet()) {
            byte[] blob = e.getValue();
            ByteBuffer ent = ByteBuffer.allocate(12).order(ByteOrder.LITTLE_ENDIAN);
            ent.putShort((short) (e.getKey() & 0xFFFF));
            ent.putShort((short) 0);
            ent.putInt(curOff);
            ent.putInt(blob.length);
            table.write(ent.array(), 0, 12);
            payload.write(blob, 0, blob.length);
            curOff += blob.length;
            int pad = (-blob.length) & 3;
            for (int p = 0; p < pad; p++) {
                payload.write(0);
                curOff++;
            }
        }

        ByteArrayOutputStream out = new ByteArrayOutputStream(curOff);
        out.write(tmp.array(), 0, 16);
        out.write(table.toByteArray(), 0, table.size());
        out.write(payload.toByteArray(), 0, payload.size());
        return out.toByteArray();
    }
}
