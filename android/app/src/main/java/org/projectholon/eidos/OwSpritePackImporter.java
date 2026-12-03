package org.projectholon.eidos;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.Uri;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.BufferedReader;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.StringReader;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.TreeMap;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/**
 * On-device Android importer converting PokeMMO Follower Sprite mods (.mod/.zip),
 * Pokemon Essentials follower packs (.zip, numeric or species-named), or direct
 * .bwsp archives into BWSP v1 Nitro BTX0 packs inside <save_dir>/ow_sprites/.
 */
public final class OwSpritePackImporter {

    public interface ProgressCallback {
        void onProgress(String message);
    }

    public static final class ImportResult {
        public final String filename;
        public final int totalEntries;
        public final String message;

        public ImportResult(String filename, int totalEntries, String message) {
            this.filename = filename;
            this.totalEntries = totalEntries;
            this.message = message;
        }
    }

    private static final int MAX_SLOTS = 2048;
    private static final int MAX_SPECIES = 649;
    private static final int BWSP_VERSION = 1;
    private static final int BWSP_FLAG_ORIENT_V2 = 0x0001;
    private static final int BWSP_HEADER_SIZE = 16;
    private static final int BWSP_ENTRY_SIZE = 20;
    private static final int ANIM_ID_DEFAULT = 14;

    private static final String[] RESERVED_PACK_STEMS = {
        "hgss", "pmd", "gen8", "rom_icons"
    };

    private static final Pattern POKEMMO_NAME_RE = Pattern.compile(
        "^(\\d{1,4})-([bmf]|both|male|female)-([ns])(?:-(\\d{1,2})?)?$",
        Pattern.CASE_INSENSITIVE
    );

    private static final Pattern POKEMMO_UNDERSCORE_NAME_RE = Pattern.compile(
        "^(\\d{1,4})_(\\d{1,2})-([bmf]|both|male|female)-([ns])$",
        Pattern.CASE_INSENSITIVE
    );

    private static final Pattern NUM_NAME_RE = Pattern.compile(
        "^(\\d{1,4})(?:(?:[-_]f?|f)(\\d{1,2}))?(?:[_-]?(s|shiny))?$",
        Pattern.CASE_INSENSITIVE
    );

    private static final Pattern FORM_NUM_SUFFIX_RE = Pattern.compile(
        "^(.+?)(?:[-_]f?|[-_])(\\d{1,2})$",
        Pattern.CASE_INSENSITIVE
    );

    // Normalized National Dex #001..#649 names (lowercase alphanumeric).
    private static final String[] SPECIES_NAMES_649 = {
        // Gen 1 (1..151)
        "bulbasaur", "ivysaur", "venusaur", "charmander", "charmeleon",
        "charizard", "squirtle", "wartortle", "blastoise", "caterpie",
        "metapod", "butterfree", "weedle", "kakuna", "beedrill",
        "pidgey", "pidgeotto", "pidgeot", "rattata", "raticate",
        "spearow", "fearow", "ekans", "arbok", "pikachu",
        "raichu", "sandshrew", "sandslash", "nidoranf", "nidorina",
        "nidoqueen", "nidoranm", "nidorino", "nidoking", "clefairy",
        "clefable", "vulpix", "ninetales", "jigglypuff", "wigglytuff",
        "zubat", "golbat", "oddish", "gloom", "vileplume",
        "paras", "parasect", "venonat", "venomoth", "diglett",
        "dugtrio", "meowth", "persian", "psyduck", "golduck",
        "mankey", "primeape", "growlithe", "arcanine", "poliwag",
        "poliwhirl", "poliwrath", "abra", "kadabra", "alakazam",
        "machop", "machoke", "machamp", "bellsprout", "weepinbell",
        "victreebel", "tentacool", "tentacruel", "geodude", "graveler",
        "golem", "ponyta", "rapidash", "slowpoke", "slowbro",
        "magnemite", "magneton", "farfetchd", "doduo", "dodrio",
        "seel", "dewgong", "grimer", "muk", "shellder",
        "cloyster", "gastly", "haunter", "gengar", "onix",
        "drowzee", "hypno", "krabby", "kingler", "voltorb",
        "electrode", "exeggcute", "exeggutor", "cubone", "marowak",
        "hitmonlee", "hitmonchan", "lickitung", "koffing", "weezing",
        "rhyhorn", "rhydon", "chansey", "tangela", "kangaskhan",
        "horsea", "seadra", "goldeen", "seaking", "staryu",
        "starmie", "mrmime", "scyther", "jynx", "electabuzz",
        "magmar", "pinsir", "tauros", "magikarp", "gyarados",
        "lapras", "ditto", "eevee", "vaporeon", "jolteon",
        "flareon", "porygon", "omanyte", "omastar", "kabuto",
        "kabutops", "aerodactyl", "snorlax", "articuno", "zapdos",
        "moltres", "dratini", "dragonair", "dragonite", "mewtwo",
        "mew",
        // Gen 2 (152..251)
        "chikorita", "bayleef", "meganium", "cyndaquil", "quilava",
        "typhlosion", "totodile", "croconaw", "feraligatr", "sentret",
        "furret", "hoothoot", "noctowl", "ledyba", "ledian",
        "spinarak", "ariados", "crobat", "chinchou", "lanturn",
        "pichu", "cleffa", "igglybuff", "togepi", "togetic",
        "natu", "xatu", "mareep", "flaaffy", "ampharos",
        "bellossom", "marill", "azumarill", "sudowoodo", "politoed",
        "hoppip", "skiploom", "jumpluff", "aipom", "sunkern",
        "sunflora", "yanma", "wooper", "quagsire", "espeon",
        "umbreon", "murkrow", "slowking", "misdreavus", "unown",
        "wobbuffet", "girafarig", "pineco", "forretress", "dunsparce",
        "gligar", "steelix", "snubbull", "granbull", "qwilfish",
        "scizor", "shuckle", "heracross", "sneasel", "teddiursa",
        "ursaring", "slugma", "magcargo", "swinub", "piloswine",
        "corsola", "remoraid", "octillery", "delibird", "mantine",
        "skarmory", "houndour", "houndoom", "kingdra", "phanpy",
        "donphan", "porygon2", "stantler", "smeargle", "tyrogue",
        "hitmontop", "smoochum", "elekid", "magby", "miltank",
        "blissey", "raikou", "entei", "suicune", "larvitar",
        "pupitar", "tyranitar", "lugia", "hooh", "celebi",
        // Gen 3 (252..386)
        "treecko", "grovyle", "sceptile", "torchic", "combusken",
        "blaziken", "mudkip", "marshtomp", "swampert", "poochyena",
        "mightyena", "zigzagoon", "linoone", "wurmple", "silcoon",
        "beautifly", "cascoon", "dustox", "lotad", "lombre",
        "ludicolo", "seedot", "nuzleaf", "shiftry", "taillow",
        "swellow", "wingull", "pelipper", "ralts", "kirlia",
        "gardevoir", "surskit", "masquerain", "shroomish", "breloom",
        "slakoth", "vigoroth", "slaking", "nincada", "ninjask",
        "shedinja", "whismur", "loudred", "exploud", "makuhita",
        "hariyama", "azurill", "nosepass", "skitty", "delcatty",
        "sableye", "mawile", "aron", "lairon", "aggron",
        "meditite", "medicham", "electrike", "manectric", "plusle",
        "minun", "volbeat", "illumise", "roselia", "gulpin",
        "swalot", "carvanha", "sharpedo", "wailmer", "wailord",
        "numel", "camerupt", "torkoal", "spoink", "grumpig",
        "spinda", "trapinch", "vibrava", "flygon", "cacnea",
        "cacturne", "swablu", "altaria", "zangoose", "seviper",
        "lunatone", "solrock", "barboach", "whiscash", "corphish",
        "crawdaunt", "baltoy", "claydol", "lileep", "cradily",
        "anorith", "armaldo", "feebas", "milotic", "castform",
        "kecleon", "shuppet", "banette", "duskull", "dusclops",
        "tropius", "chimecho", "absol", "wynaut", "snorunt",
        "glalie", "spheal", "sealeo", "walrein", "clamperl",
        "huntail", "gorebyss", "relicanth", "luvdisc", "bagon",
        "shelgon", "salamence", "beldum", "metang", "metagross",
        "regirock", "regice", "registeel", "latias", "latios",
        "kyogre", "groudon", "rayquaza", "jirachi", "deoxys",
        // Gen 4 (387..493)
        "turtwig", "grotle", "torterra", "chimchar", "monferno",
        "infernape", "piplup", "prinplup", "empoleon", "starly",
        "staravia", "staraptor", "bidoof", "bibarel", "kricketot",
        "kricketune", "shinx", "luxio", "luxray", "budew",
        "roserade", "cranidos", "rampardos", "shieldon", "bastiodon",
        "burmy", "wormadam", "mothim", "combee", "vespiquen",
        "pachirisu", "buizel", "floatzel", "cherubi", "cherrim",
        "shellos", "gastrodon", "ambipom", "drifloon", "drifblim",
        "buneary", "lopunny", "mismagius", "honchkrow", "glameow",
        "purugly", "chingling", "stunky", "skuntank", "bronzor",
        "bronzong", "bonsly", "mimejr", "happiny", "chatot",
        "spiritomb", "gible", "gabite", "garchomp", "munchlax",
        "riolu", "lucario", "hippopotas", "hippowdon", "skorupi",
        "drapion", "croagunk", "toxicroak", "carnivine", "finneon",
        "lumineon", "mantyke", "snover", "abomasnow", "weavile",
        "magnezone", "lickilicky", "rhyperior", "tangrowth", "electivire",
        "magmortar", "togekiss", "yanmega", "leafeon", "glaceon",
        "gliscor", "mamoswine", "porygonz", "gallade", "probopass",
        "dusknoir", "froslass", "rotom", "uxie", "mesprit",
        "azelf", "dialga", "palkia", "heatran", "regigigas",
        "giratina", "cresselia", "phione", "manaphy", "darkrai",
        "shaymin", "arceus",
        // Gen 5 (494..649)
        "victini", "snivy", "servine", "serperior", "tepig",
        "pignite", "emboar", "oshawott", "dewott", "samurott",
        "patrat", "watchog", "lillipup", "herdier", "stoutland",
        "purrloin", "liepard", "pansage", "simisage", "pansear",
        "simisear", "panpour", "simipour", "munna", "musharna",
        "pidove", "tranquill", "unfezant", "blitzle", "zebstrika",
        "roggenrola", "boldore", "gigalith", "woobat", "swoobat",
        "drilbur", "excadrill", "audino", "timburr", "gurdurr",
        "conkeldurr", "tympole", "palpitoad", "seismitoad", "throh",
        "sawk", "sewaddle", "swadloon", "leavanny", "venipede",
        "whirlipede", "scolipede", "cottonee", "whimsicott", "petilil",
        "lilligant", "basculin", "sandile", "krokorok", "krookodile",
        "darumaka", "darmanitan", "maractus", "dwebble", "crustle",
        "scraggy", "scrafty", "sigilyph", "yamask", "cofagrigus",
        "tirtouga", "carracosta", "archen", "archeops", "trubbish",
        "garbodor", "zorua", "zoroark", "minccino", "cinccino",
        "gothita", "gothorita", "gothitelle", "solosis", "duosion",
        "reuniclus", "ducklett", "swanna", "vanillite", "vanillish",
        "vanilluxe", "deerling", "sawsbuck", "emolga", "karrablast",
        "escavalier", "foongus", "amoonguss", "frillish", "jellicent",
        "alomomola", "joltik", "galvantula", "ferroseed", "ferrothorn",
        "klink", "klang", "klinklang", "tynamo", "eelektrik",
        "eelektross", "elgyem", "beheeyem", "litwick", "lampent",
        "chandelure", "axew", "fraxure", "haxorus", "cubchoo",
        "beartic", "cryogonal", "shelmet", "accelgor", "stunfisk",
        "mienfoo", "mienshao", "druddigon", "golett", "golurk",
        "pawniard", "bisharp", "bouffalant", "rufflet", "braviary",
        "vullaby", "mandibuzz", "heatmor", "durant", "deino",
        "zweilous", "hydreigon", "larvesta", "volcarona", "cobalion",
        "terrakion", "virizion", "tornadus", "thundurus", "reshiram",
        "zekrom", "landorus", "kyurem", "keldeo", "meloetta",
        "genesect"
    };

    private static final Map<String, Integer> SPECIES_MAP = buildSpeciesMap();
    private static final Map<String, Integer> FORM_NAME_MAP = buildFormNameMap();

    private static Map<String, Integer> buildSpeciesMap() {
        Map<String, Integer> m = new HashMap<>(1024);
        for (int i = 0; i < SPECIES_NAMES_649.length; i++) {
            m.put(SPECIES_NAMES_649[i], i + 1);
        }
        // Common Essentials / community filename aliases
        m.put("nidoranfe", 29);
        m.put("nidoranfemale", 29);
        m.put("nidoranma", 32);
        m.put("nidoranmale", 32);
        return m;
    }

    private static Map<String, Integer> buildFormNameMap() {
        Map<String, Integer> f = new HashMap<>(128);
        for (int i = 0; i < 25; i++) {
            char ch = (char) ('b' + i);
            f.put("201:" + ch, i + 1);
        }
        f.put("201:exclamation", 26);
        f.put("201:em", 26);
        f.put("201:question", 27);
        f.put("201:qm", 27);

        f.put("351:sunny", 1);
        f.put("351:rainy", 2);
        f.put("351:snowy", 3);

        f.put("386:attack", 1);
        f.put("386:defense", 2);
        f.put("386:speed", 3);

        f.put("412:sandy", 1);
        f.put("412:trash", 2);
        f.put("413:sandy", 1);
        f.put("413:trash", 2);
        f.put("421:sunshine", 1);
        f.put("422:east", 1);
        f.put("423:east", 1);

        f.put("479:heat", 1);
        f.put("479:wash", 2);
        f.put("479:frost", 3);
        f.put("479:fan", 4);
        f.put("479:mow", 5);

        f.put("487:origin", 1);
        f.put("492:sky", 1);

        f.put("493:fighting", 1);
        f.put("493:flying", 2);
        f.put("493:poison", 3);
        f.put("493:ground", 4);
        f.put("493:rock", 5);
        f.put("493:bug", 6);
        f.put("493:ghost", 7);
        f.put("493:steel", 8);
        f.put("493:fire", 9);
        f.put("493:water", 10);
        f.put("493:grass", 11);
        f.put("493:electric", 12);
        f.put("493:psychic", 13);
        f.put("493:ice", 14);
        f.put("493:dragon", 15);
        f.put("493:dark", 16);

        f.put("550:blue", 1);
        f.put("550:bluestriped", 1);
        f.put("555:zen", 1);

        f.put("585:summer", 1);
        f.put("585:autumn", 2);
        f.put("585:winter", 3);
        f.put("586:summer", 1);
        f.put("586:autumn", 2);
        f.put("586:winter", 3);

        f.put("641:therian", 1);
        f.put("642:therian", 1);
        f.put("645:therian", 1);
        f.put("646:white", 1);
        f.put("646:black", 2);
        f.put("647:resolute", 1);
        f.put("648:pirouette", 1);
        f.put("649:douse", 1);
        f.put("649:shock", 2);
        f.put("649:burn", 3);
        f.put("649:chill", 4);
        return f;
    }

    private static final class AtlasSpec {
        int rows = 4;
        int cols = 4;
        // Gen 5 sBlactAnimeTable[14] frame groups: Up(0,1), Down(2,3), Left(4,5), Right(6,7)
        int[] up    = { 12, 13, 14, 15 };
        int[] down  = { 0, 1, 2, 3 };
        int[] left  = { 4, 5, 6, 7 };
        int[] right = { 8, 9, 10, 11 };
        final Map<Integer, int[]> cellMap = new HashMap<>();
    }

    private static final class ParsedSpriteKey {
        final int species;
        final int form;
        final int shiny;
        final int priority;

        ParsedSpriteKey(int species, int form, int shiny, int priority) {
            this.species = species;
            this.form = form;
            this.shiny = shiny;
            this.priority = priority;
        }
    }

    private static final class PackedEntry {
        final int species;
        final int form;
        final int shiny;
        final int mdlSize;
        final int animId;
        final int shadowSize;
        final int priority;
        final byte[] btx;

        PackedEntry(int species, int form, int shiny, int mdlSize, int animId,
                    int shadowSize, int priority, byte[] btx) {
            this.species = species;
            this.form = form;
            this.shiny = shiny;
            this.mdlSize = mdlSize;
            this.animId = animId;
            this.shadowSize = shadowSize;
            this.priority = priority;
            this.btx = btx;
        }
    }

    private static final class Frame {
        final int w;
        final int h;
        final int[] argb;

        Frame(int w, int h, int[] argb) {
            this.w = w;
            this.h = h;
            this.argb = argb;
        }
    }

    private OwSpritePackImporter() {
    }

    public static ImportResult importFromUri(
        Context ctx,
        Uri uri,
        String displayName,
        String destDirPath,
        ProgressCallback progress
    ) throws Exception {
        if (ctx == null || uri == null) {
            throw new IllegalArgumentException("Missing source file");
        }
        if (destDirPath == null || destDirPath.trim().isEmpty()) {
            throw new IllegalArgumentException("Missing destination folder");
        }
        File destDir = new File(destDirPath);
        if (!destDir.exists() && !destDir.mkdirs()) {
            throw new IOException("Could not create " + destDir.getAbsolutePath());
        }

        byte[] head = new byte[16];
        int headLen = 0;
        try (InputStream in = ctx.getContentResolver().openInputStream(uri)) {
            if (in == null) {
                throw new IOException("Could not open selected file");
            }
            while (headLen < head.length) {
                int r = in.read(head, headLen, head.length - headLen);
                if (r < 0) {
                    break;
                }
                headLen += r;
            }
        }
        if (headLen < 8) {
            throw new IllegalArgumentException("Selected file is empty or too small");
        }

        String outFilename = sanitizePackFilename(displayName);
        File outFile = new File(destDir, outFilename);

        if (isBwspHeader(head, headLen)) {
            if (progress != null) {
                progress.onProgress("Copying " + outFilename + "...");
            }
            int count = copyDirectBwsp(ctx, uri, outFile);
            return new ImportResult(
                outFilename,
                count,
                "Imported " + outFilename + " (" + count + " sprites)"
            );
        }

        if (head[0] != 'P' || head[1] != 'K') {
            throw new IllegalArgumentException(
                "Unsupported file format (select a PokeMMO .mod/.zip, Essentials .zip, or .bwsp pack)"
            );
        }

        return importZipPack(ctx, uri, outFilename, outFile, progress);
    }

    private static boolean isBwspHeader(byte[] head, int len) {
        if (len < BWSP_HEADER_SIZE) {
            return false;
        }
        if (head[0] != 'B' || head[1] != 'W' || head[2] != 'S' || head[3] != 'P') {
            return false;
        }
        int ver = (head[4] & 0xFF) | ((head[5] & 0xFF) << 8);
        return ver == BWSP_VERSION;
    }

    private static int copyDirectBwsp(Context ctx, Uri uri, File outFile) throws Exception {
        File tmp = new File(outFile.getParentFile(), outFile.getName() + ".tmp");
        byte[] header = new byte[BWSP_HEADER_SIZE];
        int headerRead = 0;
        byte[] buf = new byte[16384];
        try (InputStream raw = ctx.getContentResolver().openInputStream(uri);
             BufferedOutputStream out = new BufferedOutputStream(new FileOutputStream(tmp))) {
            if (raw == null) {
                throw new IOException("Could not reopen .bwsp file");
            }
            int n;
            while ((n = raw.read(buf)) > 0) {
                if (headerRead < header.length) {
                    int take = Math.min(n, header.length - headerRead);
                    System.arraycopy(buf, 0, header, headerRead, take);
                    headerRead += take;
                }
                out.write(buf, 0, n);
            }
            out.flush();
        } catch (Exception e) {
            tmp.delete();
            throw e;
        }
        if (!isBwspHeader(header, headerRead)) {
            tmp.delete();
            throw new IllegalArgumentException("Invalid BWSP header");
        }
        int count = (header[8] & 0xFF)
            | ((header[9] & 0xFF) << 8)
            | ((header[10] & 0xFF) << 16)
            | ((header[11] & 0xFF) << 24);
        if (count <= 0 || count > MAX_SLOTS) {
            tmp.delete();
            throw new IllegalArgumentException("Unexpected sprite count in BWSP: " + count);
        }
        replaceAtomically(tmp, outFile);
        return count;
    }

    private static ImportResult importZipPack(
        Context ctx,
        Uri uri,
        String outFilename,
        File outFile,
        ProgressCallback progress
    ) throws Exception {
        Map<String, AtlasSpec> atlases = new HashMap<>();
        boolean hasDedicatedFollowerDir = false;
        int candidateCount = 0;

        // Pass 1: inspect directory structure and parse any PokeMMO atlasdata.txt
        try (InputStream raw = ctx.getContentResolver().openInputStream(uri);
             ZipInputStream zis = new ZipInputStream(new BufferedInputStream(raw, 32768))) {
            ZipEntry ent;
            while ((ent = zis.getNextEntry()) != null) {
                if (ent.isDirectory()) {
                    continue;
                }
                String normPath = normalizeZipPath(ent.getName());
                if (shouldSkipSystemEntry(normPath)) {
                    continue;
                }
                String lower = normPath.toLowerCase(Locale.US);
                if (hasFollowerDirSegment(lower)) {
                    hasDedicatedFollowerDir = true;
                }
                if (lower.endsWith("/atlasdata.txt") || lower.equals("atlasdata.txt")) {
                    byte[] txtBytes = readLimitedEntry(zis, 128 * 1024);
                    AtlasSpec spec = parseAtlasData(new String(txtBytes, StandardCharsets.UTF_8));
                    String dir = parentDir(normPath).toLowerCase(Locale.US);
                    atlases.put(dir, spec);
                } else if (lower.endsWith(".png") || lower.endsWith(".btx0") || lower.endsWith(".nsbtx")) {
                    candidateCount++;
                }
            }
        }

        if (candidateCount == 0) {
            throw new IllegalArgumentException(
                "No PNG or BTX0 sprite files found inside archive"
            );
        }

        Map<Integer, PackedEntry> packedMap = new TreeMap<>();
        int processed = 0;
        int failed = 0;

        BitmapFactory.Options bmpOpts = new BitmapFactory.Options();
        bmpOpts.inScaled = false;
        bmpOpts.inPreferredConfig = Bitmap.Config.ARGB_8888;
        bmpOpts.inPremultiplied = false;

        // Pass 2: decode and encode matching follower/overworld sprites directly to BTX0
        try (InputStream raw = ctx.getContentResolver().openInputStream(uri);
             ZipInputStream zis = new ZipInputStream(new BufferedInputStream(raw, 32768))) {
            ZipEntry ent;
            while ((ent = zis.getNextEntry()) != null) {
                if (ent.isDirectory()) {
                    continue;
                }
                String normPath = normalizeZipPath(ent.getName());
                if (shouldSkipSystemEntry(normPath)) {
                    continue;
                }
                String lower = normPath.toLowerCase(Locale.US);
                if (hasDedicatedFollowerDir && !isFollowerEntryAllowed(lower)) {
                    continue;
                }

                boolean isPng = lower.endsWith(".png");
                boolean isBtx = lower.endsWith(".btx0") || lower.endsWith(".nsbtx");
                if (!isPng && !isBtx) {
                    continue;
                }

                ParsedSpriteKey key = parseEntryKey(normPath);
                if (key == null) {
                    continue;
                }

                int mapKey = (key.species << 10) | ((key.form & 0x1F) << 1) | (key.shiny & 1);
                PackedEntry existing = packedMap.get(mapKey);
                if (existing != null && existing.priority >= key.priority) {
                    continue;
                }
                if (existing == null && packedMap.size() >= MAX_SLOTS) {
                    continue;
                }

                byte[] rawBytes = readLimitedEntry(zis, 16 * 1024 * 1024);
                if (rawBytes.length < 16) {
                    continue;
                }

                if (isBtx) {
                    if (isValidBtx0(rawBytes)) {
                        int texPx = readBtx0CellPx(rawBytes);
                        int mdlSize = (texPx <= 16) ? 1 : ((texPx >= 64) ? 2 : 0);
                        packedMap.put(
                            mapKey,
                            new PackedEntry(key.species, key.form, key.shiny, mdlSize,
                                ANIM_ID_DEFAULT, 1, 10, rawBytes)
                        );
                        processed++;
                    }
                    continue;
                }

                Bitmap bmp = null;
                try {
                    bmp = BitmapFactory.decodeByteArray(rawBytes, 0, rawBytes.length, bmpOpts);
                    if (bmp == null) {
                        failed++;
                        continue;
                    }
                    int bw = bmp.getWidth();
                    int bh = bmp.getHeight();
                    if (bw < 8 || bh < 8 || bw > 4096 || bh > 4096) {
                        failed++;
                        continue;
                    }
                    int[] pixels = new int[bw * bh];
                    bmp.getPixels(pixels, 0, bw, 0, 0, bw, bh);
                    bmp.recycle();
                    bmp = null;

                    AtlasSpec atlas = findAtlasForPath(atlases, normPath);
                    List<Frame> frames = extractFrames(bw, bh, pixels, atlas);
                    if (frames == null || frames.size() != 8) {
                        failed++;
                        continue;
                    }
                    frames = maybeDownsample2x(frames);
                    EncodedBtx encoded = encodeFramesToBtx0(frames);
                    packedMap.put(
                        mapKey,
                        new PackedEntry(key.species, key.form, key.shiny, encoded.mdlSize,
                            ANIM_ID_DEFAULT, 1, key.priority, encoded.btx)
                    );
                    processed++;
                    if (progress != null && (processed % 25) == 0) {
                        progress.onProgress("Importing " + outFilename + ": " + processed + " sprites...");
                    }
                } catch (Throwable t) {
                    failed++;
                    if (bmp != null && !bmp.isRecycled()) {
                        bmp.recycle();
                    }
                }
            }
        }

        if (packedMap.isEmpty()) {
            throw new IllegalArgumentException(
                "No recognized #001-#649 PokeMMO or Essentials sprites found in archive"
            );
        }

        if (progress != null) {
            progress.onProgress("Writing " + outFilename + " (" + packedMap.size() + " sprites)...");
        }
        writeBwsp(new ArrayList<>(packedMap.values()), outFile);

        int normalCount = 0;
        int shinyCount = 0;
        for (PackedEntry pe : packedMap.values()) {
            if (pe.shiny != 0) {
                shinyCount++;
            } else {
                normalCount++;
            }
        }
        String summary = "Imported " + outFilename + ": " + packedMap.size()
            + " sprites (" + normalCount + " normal, " + shinyCount + " shiny)"
            + (failed > 0 ? ", " + failed + " skipped" : "");
        return new ImportResult(outFilename, packedMap.size(), summary);
    }

    private static String normalizeZipPath(String raw) {
        if (raw == null) {
            return "";
        }
        String s = raw.replace('\\', '/');
        while (s.startsWith("/")) {
            s = s.substring(1);
        }
        return s;
    }

    private static boolean shouldSkipSystemEntry(String normPath) {
        if (normPath.isEmpty()) {
            return true;
        }
        String lower = normPath.toLowerCase(Locale.US);
        if (lower.startsWith("__macosx/") || lower.contains("/__macosx/")) {
            return true;
        }
        String base = baseName(normPath);
        return base.isEmpty() || base.startsWith(".");
    }

    private static String parentDir(String path) {
        int idx = path.lastIndexOf('/');
        return (idx >= 0) ? path.substring(0, idx) : "";
    }

    private static String baseName(String path) {
        int idx = path.lastIndexOf('/');
        return (idx >= 0) ? path.substring(idx + 1) : path;
    }

    private static String stripExtension(String name) {
        int dot = name.lastIndexOf('.');
        return (dot > 0) ? name.substring(0, dot) : name;
    }

    private static boolean hasFollowerDirSegment(String lowerPath) {
        String dir = parentDir(lowerPath);
        if (dir.isEmpty()) {
            return false;
        }
        for (String seg : dir.split("/")) {
            if (seg.contains("follow") || seg.contains("overworld")
                || seg.equals("characters") || seg.equals("character")) {
                return true;
            }
        }
        return false;
    }

    private static boolean hasNonFollowerDirSegment(String lowerPath) {
        String dir = parentDir(lowerPath);
        if (dir.isEmpty()) {
            return false;
        }
        for (String seg : dir.split("/")) {
            if (seg.contains("battler") || seg.contains("icon")
                || seg.equals("front") || seg.equals("back")
                || seg.contains("footprint") || seg.contains("cries")
                || seg.equals("cry") || seg.equals("eggs") || seg.equals("egg")
                || seg.contains("portrait") || seg.contains("trainer")
                || seg.contains("tileset") || seg.contains("battleback")) {
                return true;
            }
        }
        return false;
    }

    private static boolean isFollowerEntryAllowed(String lowerPath) {
        if (hasNonFollowerDirSegment(lowerPath)) {
            return false;
        }
        return hasFollowerDirSegment(lowerPath);
    }

    private static byte[] readLimitedEntry(InputStream in, int maxBytes) throws IOException {
        ByteArrayOutputStream bos = new ByteArrayOutputStream(4096);
        byte[] buf = new byte[8192];
        int total = 0;
        int n;
        while ((n = in.read(buf)) > 0) {
            if (total + n > maxBytes) {
                throw new IOException("ZIP entry exceeds size limit");
            }
            bos.write(buf, 0, n);
            total += n;
        }
        return bos.toByteArray();
    }

    private static AtlasSpec parseAtlasData(String text) {
        AtlasSpec spec = new AtlasSpec();
        if (text == null || text.isEmpty()) {
            return spec;
        }
        BufferedReader br = new BufferedReader(new StringReader(text));
        int gridRow = 0;
        Pattern bracketCell = Pattern.compile("\\[(\\d+)]");
        try {
            String line;
            while ((line = br.readLine()) != null) {
                int semi = line.indexOf(';');
                if (semi >= 0) {
                    line = line.substring(0, semi);
                }
                int hash = line.indexOf('#');
                if (hash >= 0) {
                    line = line.substring(0, hash);
                }
                line = line.trim();
                if (line.isEmpty()) {
                    continue;
                }
                if (line.startsWith("[")) {
                    Matcher cm = bracketCell.matcher(line);
                    int gridCol = 0;
                    boolean found = false;
                    while (cm.find()) {
                        int cellId = parseIntSafe(cm.group(1), -1);
                        if (cellId >= 0) {
                            spec.cellMap.put(cellId, new int[] { gridCol, gridRow });
                        }
                        gridCol++;
                        found = true;
                    }
                    if (found) {
                        gridRow++;
                    }
                    continue;
                }
                int eq = line.indexOf('=');
                if (eq <= 0) {
                    continue;
                }
                String k = line.substring(0, eq).trim().toLowerCase(Locale.US);
                String v = line.substring(eq + 1).trim();
                switch (k) {
                    case "rows": {
                        int val = parseIntSafe(v, 4);
                        if (val >= 1 && val <= 16) {
                            spec.rows = val;
                        }
                        break;
                    }
                    case "columns":
                    case "cols": {
                        int val = parseIntSafe(v, 4);
                        if (val >= 1 && val <= 16) {
                            spec.cols = val;
                        }
                        break;
                    }
                    // PokeMMO's atlasdata.txt uses `north=` for row 0 (facing DOWN toward camera)
                    // and `south=` for row 3 (facing UP away from camera).
                    case "south":
                    case "up":
                        spec.up = parseIndexList(v, spec.up);
                        break;
                    case "north":
                    case "down":
                        spec.down = parseIndexList(v, spec.down);
                        break;
                    case "west":
                    case "left":
                        spec.left = parseIndexList(v, spec.left);
                        break;
                    case "east":
                    case "right":
                        spec.right = parseIndexList(v, spec.right);
                        break;
                    default:
                        break;
                }
            }
        } catch (IOException ignored) {
        }
        return spec;
    }

    private static int parseIntSafe(String s, int fallback) {
        try {
            return Integer.parseInt(s.trim());
        } catch (NumberFormatException e) {
            return fallback;
        }
    }

    private static int[] parseIndexList(String v, int[] fallback) {
        String[] parts = v.split("[,\\s]+");
        List<Integer> list = new ArrayList<>();
        for (String p : parts) {
            if (!p.isEmpty()) {
                int idx = parseIntSafe(p, -1);
                if (idx >= 0) {
                    list.add(idx);
                }
            }
        }
        if (list.isEmpty()) {
            return fallback;
        }
        int[] out = new int[list.size()];
        for (int i = 0; i < list.size(); i++) {
            out[i] = list.get(i);
        }
        return out;
    }

    private static AtlasSpec findAtlasForPath(Map<String, AtlasSpec> atlases, String normPath) {
        if (atlases.isEmpty()) {
            return null;
        }
        String dir = parentDir(normPath).toLowerCase(Locale.US);
        while (true) {
            AtlasSpec hit = atlases.get(dir);
            if (hit != null) {
                return hit;
            }
            if (dir.isEmpty()) {
                break;
            }
            dir = parentDir(dir);
        }
        if (atlases.size() == 1) {
            return atlases.values().iterator().next();
        }
        return null;
    }

    private static ParsedSpriteKey parseEntryKey(String normPath) {
        String file = baseName(normPath);
        String stem = stripExtension(file);
        if (stem.isEmpty()) {
            return null;
        }

        String lowerPath = normPath.toLowerCase(Locale.US);
        boolean dirShiny = false;
        String dir = parentDir(lowerPath);
        if (!dir.isEmpty()) {
            for (String seg : dir.split("/")) {
                if (seg.contains("shiny")) {
                    dirShiny = true;
                    break;
                }
            }
        }

        // 1. PokeMMO naming: <id>-<gender>-<shiny>[-<form>] (e.g., 25-b-n, 386-b-s-1, 112-b-n-)
        Matcher pm = POKEMMO_NAME_RE.matcher(stem);
        if (pm.matches()) {
            int sp = parseIntSafe(pm.group(1), 0);
            if (sp < 1 || sp > MAX_SPECIES) {
                return null;
            }
            String g = pm.group(2).toLowerCase(Locale.US);
            String sh = pm.group(3).toLowerCase(Locale.US);
            String fmStr = pm.group(4);
            int form = (fmStr != null && !fmStr.isEmpty()) ? parseIntSafe(fmStr, 0) : 0;
            if (form < 0 || form >= 32) {
                return null;
            }
            int shiny = (dirShiny || "s".equals(sh)) ? 1 : 0;
            int priority = g.startsWith("b") ? 5 : (g.startsWith("m") ? 4 : 2);
            return new ParsedSpriteKey(sp, form, shiny, priority);
        }

        // 1b. PokeMMO underscore-form naming quirk (e.g., 422_1-b-n, 422_2-b-n, 451_1-b-n)
        Matcher pum = POKEMMO_UNDERSCORE_NAME_RE.matcher(stem);
        if (pum.matches()) {
            int sp = parseIntSafe(pum.group(1), 0);
            if (sp < 1 || sp > MAX_SPECIES) {
                return null;
            }
            int rawForm = parseIntSafe(pum.group(2), 0);
            int form = (sp == 422 || sp == 423 || (sp >= 451 && sp <= 455))
                ? Math.max(0, rawForm - 1)
                : rawForm;
            if (form < 0 || form >= 32) {
                return null;
            }
            String g = pum.group(3).toLowerCase(Locale.US);
            String sh = pum.group(4).toLowerCase(Locale.US);
            int shiny = (dirShiny || "s".equals(sh)) ? 1 : 0;
            int priority = g.startsWith("b") ? 3 : (g.startsWith("m") ? 2 : 1);
            return new ParsedSpriteKey(sp, form, shiny, priority);
        }

        // 2. Numeric naming (pack_ow_sprites.py compatible): 001, 001_s, 386_f1, 025-1_shiny, 025s
        Matcher nm = NUM_NAME_RE.matcher(stem);
        if (nm.matches()) {
            int sp = parseIntSafe(nm.group(1), 0);
            if (sp < 1 || sp > MAX_SPECIES) {
                return null;
            }
            String fmStr = nm.group(2);
            String shStr = nm.group(3);
            int form = (fmStr != null) ? parseIntSafe(fmStr, 0) : 0;
            if (form < 0 || form >= 32) {
                return null;
            }
            int shiny = (dirShiny || shStr != null) ? 1 : 0;
            return new ParsedSpriteKey(sp, form, shiny, 4);
        }

        // 3. Essentials / named sprites (e.g. BULBASAUR, DEOXYS_1, PIKACHU_shiny, ROTOM_HEAT, MRMIME)
        String work = stem.trim();
        int shiny = dirShiny ? 1 : 0;
        String workLower = work.toLowerCase(Locale.US);
        if (workLower.endsWith("_shiny") || workLower.endsWith("-shiny")) {
            shiny = 1;
            work = work.substring(0, work.length() - 6);
        } else if (workLower.endsWith("_s") || workLower.endsWith("-s")) {
            shiny = 1;
            work = work.substring(0, work.length() - 2);
        }

        int priority = 4;
        String workClean = work.toLowerCase(Locale.US);
        if (workClean.endsWith("_female")) {
            priority = 2;
            work = work.substring(0, work.length() - 7);
        } else if (workClean.endsWith("_male")) {
            priority = 4;
            work = work.substring(0, work.length() - 5);
        } else if (workClean.endsWith("_f") && !workClean.equals("nidoran_f")) {
            priority = 2;
            work = work.substring(0, work.length() - 2);
        } else if (workClean.endsWith("_m") && !workClean.equals("nidoran_m")) {
            priority = 4;
            work = work.substring(0, work.length() - 2);
        }

        String normWhole = normalizeName(work);
        Integer directSp = SPECIES_MAP.get(normWhole);
        if (directSp != null) {
            return new ParsedSpriteKey(directSp, 0, shiny, priority);
        }

        // Numeric form suffix: DEOXYS_1, DEOXYS-2, DEOXYS_f1
        Matcher fnm = FORM_NUM_SUFFIX_RE.matcher(work);
        if (fnm.matches()) {
            String baseNorm = normalizeName(fnm.group(1));
            Integer sp = SPECIES_MAP.get(baseNorm);
            if (sp != null) {
                int form = parseIntSafe(fnm.group(2), 0);
                if (form >= 0 && form < 32) {
                    return new ParsedSpriteKey(sp, form, shiny, priority);
                }
            }
        }

        // Named form suffix: ROTOM_HEAT, DEOXYS_ATTACK, UNOWN_B, KYUREM_BLACK
        int sep = Math.max(work.lastIndexOf('_'), work.lastIndexOf('-'));
        if (sep > 0 && sep + 1 < work.length()) {
            String baseNorm = normalizeName(work.substring(0, sep));
            String formNorm = normalizeName(work.substring(sep + 1));
            Integer sp = SPECIES_MAP.get(baseNorm);
            if (sp != null) {
                Integer formIdx = FORM_NAME_MAP.get(sp + ":" + formNorm);
                if (formIdx != null) {
                    return new ParsedSpriteKey(sp, formIdx, shiny, priority);
                }
                if (formNorm.equals("normal") || formNorm.equals("standard")
                    || formNorm.equals("land") || formNorm.equals("altered")
                    || formNorm.equals("ordinary") || formNorm.equals("aria")
                    || formNorm.equals("incarnate") || formNorm.equals("overcast")
                    || formNorm.equals("plant") || formNorm.equals("west")
                    || formNorm.equals("red") || formNorm.equals("redstriped")
                    || formNorm.equals("spring") || formNorm.equals("a")) {
                    return new ParsedSpriteKey(sp, 0, shiny, priority);
                }
            }
        }

        return null;
    }

    private static String normalizeName(String s) {
        StringBuilder sb = new StringBuilder(s.length());
        for (int i = 0; i < s.length(); i++) {
            char c = Character.toLowerCase(s.charAt(i));
            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
                sb.append(c);
            }
        }
        return sb.toString();
    }

    private static List<Frame> extractFrames(int w, int h, int[] pixels, AtlasSpec atlas) {
        if (atlas != null && atlas.rows >= 1 && atlas.cols >= 1
            && (w % atlas.cols) == 0 && (h % atlas.rows) == 0) {
            int cw = w / atlas.cols;
            int ch = h / atlas.rows;
            int total = atlas.rows * atlas.cols;
            if (cw >= 8 && ch >= 8 && total >= 4) {
                int[] uIdx = pickTwoFrames(pixels, w, cw, ch, atlas.cols, atlas.rows, atlas.cellMap, atlas.up);
                int[] dIdx = pickTwoFrames(pixels, w, cw, ch, atlas.cols, atlas.rows, atlas.cellMap, atlas.down);
                int[] lIdx = pickTwoFrames(pixels, w, cw, ch, atlas.cols, atlas.rows, atlas.cellMap, atlas.left);
                int[] rIdx = pickTwoFrames(pixels, w, cw, ch, atlas.cols, atlas.rows, atlas.cellMap, atlas.right);
                int[] order = {
                    uIdx[0], uIdx[1],
                    dIdx[0], dIdx[1],
                    lIdx[0], lIdx[1],
                    rIdx[0], rIdx[1]
                };
                List<Frame> out = new ArrayList<>(8);
                for (int idx : order) {
                    int[] xy = resolveCellXY(atlas.cellMap, idx, atlas.cols, atlas.rows);
                    out.add(cropCell(pixels, w, xy[0], xy[1], cw, ch, false));
                }
                return out;
            }
        }

        // Standard layout auto-detection matching tools/pack_ow_sprites.py
        if (w * 8 == h) {
            int cw = w;
            int ch = h / 8;
            List<Frame> out = new ArrayList<>(8);
            for (int i = 0; i < 8; i++) {
                out.add(cropCell(pixels, w, 0, i, cw, ch, false));
            }
            return out;
        }
        if (w == h && (w % 4) == 0) {
            // 4x4 RPGM / Essentials / PokeMMO: rows Down(0), Left(1), Right(2), Up(3)
            int cw = w / 4;
            int ch = h / 4;
            int[] uIdx = pickTwoFrames(pixels, w, cw, ch, 4, 4, null, new int[] {12, 13, 14, 15});
            int[] dIdx = pickTwoFrames(pixels, w, cw, ch, 4, 4, null, new int[] {0, 1, 2, 3});
            int[] lIdx = pickTwoFrames(pixels, w, cw, ch, 4, 4, null, new int[] {4, 5, 6, 7});
            int[] rIdx = pickTwoFrames(pixels, w, cw, ch, 4, 4, null, new int[] {8, 9, 10, 11});
            int[] order = {
                uIdx[0], uIdx[1],
                dIdx[0], dIdx[1],
                lIdx[0], lIdx[1],
                rIdx[0], rIdx[1]
            };
            List<Frame> out = new ArrayList<>(8);
            for (int idx : order) {
                int[] xy = resolveCellXY(null, idx, 4, 4);
                out.add(cropCell(pixels, w, xy[0], xy[1], cw, ch, false));
            }
            return out;
        }
        if (w * 2 == h && (w % 2) == 0 && (h % 4) == 0) {
            // 4x2: 2 cols x 4 rows
            int cw = w / 2;
            int ch = h / 4;
            int[][] coords = {
                {0, 3}, {1, 3},
                {0, 0}, {1, 0},
                {0, 1}, {1, 1},
                {0, 2}, {1, 2}
            };
            List<Frame> out = new ArrayList<>(8);
            for (int[] c : coords) {
                out.add(cropCell(pixels, w, c[0], c[1], cw, ch, false));
            }
            return out;
        }
        if (h * 2 == w && (w % 4) == 0 && (h % 2) == 0) {
            // 2x4: 4 cols (D,L,R,U) x 2 rows
            int cw = w / 4;
            int ch = h / 2;
            int[][] coords = {
                {3, 0}, {3, 1},
                {0, 0}, {0, 1},
                {1, 0}, {1, 1},
                {2, 0}, {2, 1}
            };
            List<Frame> out = new ArrayList<>(8);
            for (int[] c : coords) {
                out.add(cropCell(pixels, w, c[0], c[1], cw, ch, false));
            }
            return out;
        }
        if ((w % h) == 0) {
            int cw = h;
            int ch = h;
            int n = w / cw;
            int[][] map = null;
            switch (n) {
                case 6:
                    map = new int[][] {{2,0},{3,0},{0,0},{1,0},{4,0},{5,0},{4,1},{5,1}};
                    break;
                case 8:
                    map = new int[][] {{2,0},{3,0},{0,0},{1,0},{4,0},{5,0},{6,0},{7,0}};
                    break;
                case 9:
                    map = new int[][] {{1,0},{5,0},{0,0},{3,0},{2,0},{7,0},{2,1},{7,1}};
                    break;
                case 4:
                    map = new int[][] {{1,0},{1,0},{0,0},{0,0},{2,0},{2,0},{3,0},{3,0}};
                    break;
                case 2:
                    map = new int[][] {{0,0},{1,0},{0,0},{1,0},{0,0},{1,0},{0,1},{1,1}};
                    break;
                case 1:
                    map = new int[][] {{0,0},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0}};
                    break;
                default:
                    break;
            }
            if (map != null) {
                List<Frame> out = new ArrayList<>(8);
                for (int[] m : map) {
                    out.add(cropCell(pixels, w, m[0], 0, cw, ch, m[1] != 0));
                }
                return out;
            }
        }
        return null;
    }

    private static int[] resolveCellXY(Map<Integer, int[]> cellMap, int idx, int cols, int rows) {
        int[] mapped = (cellMap != null) ? cellMap.get(idx) : null;
        if (mapped != null && mapped[0] >= 0 && mapped[0] < cols && mapped[1] >= 0 && mapped[1] < rows) {
            return mapped;
        }
        int total = cols * rows;
        int c = (idx < 0) ? 0 : ((idx < total) ? idx : (total - 1));
        return new int[] { c % cols, c / cols };
    }

    private static int[] pickTwoFrames(
        int[] sheet, int sheetW, int cw, int ch, int cols, int rows, Map<Integer, int[]> cellMap, int[] candidates
    ) {
        if (candidates == null || candidates.length == 0) {
            return new int[] { 0, 0 };
        }
        int f0 = candidates[0];
        if (candidates.length == 1) {
            return new int[] { f0, f0 };
        }
        if (candidates.length == 2) {
            return new int[] { f0, candidates[1] };
        }
        // Evaluate poseDiff (shift-invariant) + rawDiff so PokeMMO [PoseA, PoseA_bob, PoseB, PoseB_bob]
        // picks actual striding leg frames rather than a 1px-shifted duplicate.
        int n = candidates.length;
        int[] poseDiffs = new int[n];
        int[] rawDiffs = new int[n];
        int maxPose = 0;
        for (int i = 1; i < n; i++) {
            int[] d = measureCellDiffs(sheet, sheetW, cw, ch, cols, rows, cellMap, f0, candidates[i]);
            poseDiffs[i] = d[0];
            rawDiffs[i] = d[1];
            if (d[0] > maxPose) {
                maxPose = d[0];
            }
        }
        int poseThresh = (maxPose * 9) / 10;
        int bestIdx = candidates[1];
        int bestPose = -1;
        int bestRaw = -1;
        for (int i = 1; i < n; i++) {
            if (poseDiffs[i] >= poseThresh) {
                if (rawDiffs[i] > bestRaw || (rawDiffs[i] == bestRaw && poseDiffs[i] > bestPose)) {
                    bestRaw = rawDiffs[i];
                    bestPose = poseDiffs[i];
                    bestIdx = candidates[i];
                }
            }
        }
        return new int[] { f0, bestIdx };
    }

    private static int[] measureCellDiffs(
        int[] sheet, int sheetW, int cw, int ch, int cols, int rows, Map<Integer, int[]> cellMap, int idxA, int idxB
    ) {
        int[] a = resolveCellXY(cellMap, idxA, cols, rows);
        int[] b = resolveCellXY(cellMap, idxB, cols, rows);
        int ax = a[0] * cw;
        int ay = a[1] * ch;
        int bx = b[0] * cw;
        int by = b[1] * ch;
        int step = (cw > 32 || ch > 32) ? 2 : 1;

        int rawDiff = 0;
        for (int y = 0; y < ch; y += step) {
            int ra = (ay + y) * sheetW + ax;
            int rb = (by + y) * sheetW + bx;
            for (int x = 0; x < cw; x += step) {
                int pa = sheet[ra + x];
                int pb = sheet[rb + x];
                int aa = (pa >>> 24) & 0xFF;
                int ab = (pb >>> 24) & 0xFF;
                if (aa < 128 && ab < 128) {
                    continue;
                }
                if (pa != pb) {
                    rawDiff++;
                }
            }
        }

        int bestPose = rawDiff;
        if (bestPose == 0) {
            return new int[] { 0, 0 };
        }
        for (int dy = -2; dy <= 2; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
                if (dx == 0 && dy == 0) {
                    continue;
                }
                int d = 0;
                for (int y = 0; y < ch; y += step) {
                    int ny = y + dy;
                    int ra = (ay + y) * sheetW + ax;
                    int rb = (ny >= 0 && ny < ch) ? ((by + ny) * sheetW + bx) : -1;
                    for (int x = 0; x < cw; x += step) {
                        int pa = sheet[ra + x];
                        int aa = (pa >>> 24) & 0xFF;
                        int nx = x + dx;
                        int pb = (rb >= 0 && nx >= 0 && nx < cw) ? sheet[rb + nx] : 0;
                        int ab = (pb >>> 24) & 0xFF;
                        if (aa < 128 && ab < 128) {
                            continue;
                        }
                        if (pa != pb) {
                            d++;
                            if (d >= bestPose) {
                                break;
                            }
                        }
                    }
                    if (d >= bestPose) {
                        break;
                    }
                }
                if (d < bestPose) {
                    bestPose = d;
                    if (bestPose == 0) {
                        return new int[] { 0, rawDiff };
                    }
                }
            }
        }
        return new int[] { bestPose, rawDiff };
    }

    private static Frame cropCell(
        int[] sheet, int sheetW, int cx, int cy, int cw, int ch, boolean hflip
    ) {
        int[] out = new int[cw * ch];
        int sx0 = cx * cw;
        int sy0 = cy * ch;
        for (int y = 0; y < ch; y++) {
            int srcRow = (sy0 + y) * sheetW + sx0;
            int dstRow = y * cw;
            if (!hflip) {
                System.arraycopy(sheet, srcRow, out, dstRow, cw);
            } else {
                for (int x = 0; x < cw; x++) {
                    out[dstRow + (cw - 1 - x)] = sheet[srcRow + x];
                }
            }
        }
        return new Frame(cw, ch, out);
    }

    /**
     * Essentials sprite packs are commonly authored at 2x scale (64x64 cells for
     * 32x32 DS sprites). If at least 98% of opaque 2x2 blocks are uniform, drop back
     * to crisp 1x pixel dimensions so 32x32 sprites render at native DS size (mdlSize=0).
     */
    private static List<Frame> maybeDownsample2x(List<Frame> frames) {
        int uniform = 0;
        int checked = 0;
        for (Frame f : frames) {
            if ((f.w & 1) != 0 || (f.h & 1) != 0 || f.w < 32 || f.h < 32) {
                return frames;
            }
            for (int y = 0; y < f.h; y += 2) {
                int r0 = y * f.w;
                int r1 = (y + 1) * f.w;
                for (int x = 0; x < f.w; x += 2) {
                    int p00 = f.argb[r0 + x];
                    int p01 = f.argb[r0 + x + 1];
                    int p10 = f.argb[r1 + x];
                    int p11 = f.argb[r1 + x + 1];
                    boolean t00 = ((p00 >>> 24) & 0xFF) < 128;
                    boolean t01 = ((p01 >>> 24) & 0xFF) < 128;
                    boolean t10 = ((p10 >>> 24) & 0xFF) < 128;
                    boolean t11 = ((p11 >>> 24) & 0xFF) < 128;
                    if (t00 && t01 && t10 && t11) {
                        continue;
                    }
                    checked++;
                    if (t00 == t01 && t00 == t10 && t00 == t11
                        && (t00 || (p00 == p01 && p00 == p10 && p00 == p11))) {
                        uniform++;
                    }
                }
            }
        }
        if (checked == 0 || (uniform * 100L) < (checked * 98L)) {
            return frames;
        }
        List<Frame> scaled = new ArrayList<>(frames.size());
        for (Frame f : frames) {
            int nw = f.w / 2;
            int nh = f.h / 2;
            int[] np = new int[nw * nh];
            for (int y = 0; y < nh; y++) {
                int sr = (y * 2) * f.w;
                int dr = y * nw;
                for (int x = 0; x < nw; x++) {
                    np[dr + x] = f.argb[sr + x * 2];
                }
            }
            scaled.add(new Frame(nw, nh, np));
        }
        return scaled;
    }

    private static final class EncodedBtx {
        final byte[] btx;
        final int mdlSize;

        EncodedBtx(byte[] btx, int mdlSize) {
            this.btx = btx;
            this.mdlSize = mdlSize;
        }
    }

    private static EncodedBtx encodeFramesToBtx0(List<Frame> frames) {
        int fw = frames.get(0).w;
        int fh = frames.get(0).h;
        boolean sameSize = true;
        for (int i = 1; i < frames.size(); i++) {
            if (frames.get(i).w != fw || frames.get(i).h != fh) {
                sameSize = false;
                break;
            }
        }

        int minX = fw;
        int minY = fh;
        int maxX = -1;
        int maxY = -1;
        int uw;
        int uh;
        List<Frame> cropped;

        if (sameSize) {
            for (Frame f : frames) {
                for (int y = 0; y < fh; y++) {
                    int rowOff = y * fw;
                    for (int x = 0; x < fw; x++) {
                        if (((f.argb[rowOff + x] >>> 24) & 0xFF) >= 128) {
                            if (x < minX) minX = x;
                            if (y < minY) minY = y;
                            if (x > maxX) maxX = x;
                            if (y > maxY) maxY = y;
                        }
                    }
                }
            }
            if (maxX < 0) {
                minX = 0;
                minY = 0;
                maxX = fw - 1;
                maxY = fh - 1;
            }
            uw = maxX - minX + 1;
            uh = maxY - minY + 1;
            cropped = new ArrayList<>(frames.size());
            for (Frame f : frames) {
                int[] sub = new int[uw * uh];
                for (int y = 0; y < uh; y++) {
                    System.arraycopy(f.argb, (minY + y) * fw + minX, sub, y * uw, uw);
                }
                cropped.add(new Frame(uw, uh, sub));
            }
        } else {
            uw = 1;
            uh = 1;
            for (Frame f : frames) {
                if (f.w > uw) uw = f.w;
                if (f.h > uh) uh = f.h;
            }
            cropped = frames;
        }

        int target;
        int mdlSize;
        if (uw <= 32 && uh <= 32) {
            target = 32;
            mdlSize = 0;
        } else {
            target = 64;
            mdlSize = 2;
        }

        int stripW = target;
        int stripH = target * 8;
        int[] strip = new int[stripW * stripH];
        int frameArea = target * target;

        for (int fi = 0; fi < cropped.size(); fi++) {
            Frame f = cropped.get(fi);
            int cw = f.w;
            int ch = f.h;
            int sw;
            int sh;
            boolean downscale = (cw > target || ch > target);
            if (downscale) {
                if (cw >= ch) {
                    sw = target;
                    sh = Math.max(1, (ch * target + cw / 2) / cw);
                } else {
                    sh = target;
                    sw = Math.max(1, (cw * target + ch / 2) / ch);
                }
            } else {
                sw = cw;
                sh = ch;
            }

            int padX = (target - sw) / 2;
            int bottomMargin = (sh < target) ? 1 : 0;
            int padY = target - sh - bottomMargin;
            int baseOff = fi * frameArea;

            for (int ty = 0; ty < target; ty++) {
                int dy = ty - padY;
                if (dy < 0 || dy >= sh) {
                    continue;
                }
                int sy = downscale ? ((dy * ch) / sh) : dy;
                int srcRow = sy * cw;
                int dstRow = baseOff + ty * target;
                for (int tx = 0; tx < target; tx++) {
                    int dx = tx - padX;
                    if (dx < 0 || dx >= sw) {
                        continue;
                    }
                    int sx = downscale ? ((dx * cw) / sw) : dx;
                    int px = f.argb[srcRow + sx];
                    if (((px >>> 24) & 0xFF) >= 128) {
                        strip[dstRow + tx] = px;
                    }
                }
            }
        }

        return new EncodedBtx(quantizeAndBuildBtx0(stripW, stripH, strip), mdlSize);
    }

    private static byte[] quantizeAndBuildBtx0(int width, int height, int[] stripArgb) {
        int totalPx = width * height;
        int[] bgrPixels = new int[totalPx];
        Map<Integer, Integer> freq = new HashMap<>();

        for (int i = 0; i < totalPx; i++) {
            int argb = stripArgb[i];
            if (((argb >>> 24) & 0xFF) < 128) {
                bgrPixels[i] = -1;
            } else {
                int r = (argb >>> 16) & 0xFF;
                int g = (argb >>> 8) & 0xFF;
                int b = argb & 0xFF;
                int bgr = ((r >> 3) & 31) | (((g >> 3) & 31) << 5) | (((b >> 3) & 31) << 10);
                bgrPixels[i] = bgr;
                Integer cur = freq.get(bgr);
                freq.put(bgr, (cur == null) ? 1 : (cur + 1));
            }
        }

        List<Map.Entry<Integer, Integer>> ranked = new ArrayList<>(freq.entrySet());
        Collections.sort(ranked, new Comparator<Map.Entry<Integer, Integer>>() {
            @Override
            public int compare(Map.Entry<Integer, Integer> a, Map.Entry<Integer, Integer> b) {
                int cmp = Integer.compare(b.getValue(), a.getValue());
                return (cmp != 0) ? cmp : Integer.compare(a.getKey(), b.getKey());
            }
        });

        int[] palBgr = new int[16];
        int palFill = 1;
        if (ranked.size() <= 15) {
            for (Map.Entry<Integer, Integer> e : ranked) {
                palBgr[palFill++] = e.getKey();
            }
        } else {
            int step = Math.max(1, ranked.size() / 15);
            for (int i = 0; i < ranked.size() && palFill < 16; i += step) {
                palBgr[palFill++] = ranked.get(i).getKey();
            }
            for (int i = 0; i < ranked.size() && palFill < 16; i++) {
                palBgr[palFill++] = ranked.get(i).getKey();
            }
        }

        int[] palR = new int[16];
        int[] palG = new int[16];
        int[] palB = new int[16];
        for (int i = 1; i < 16; i++) {
            palR[i] = palBgr[i] & 31;
            palG[i] = (palBgr[i] >> 5) & 31;
            palB[i] = (palBgr[i] >> 10) & 31;
        }

        Map<Integer, Integer> matchCache = new HashMap<>(64);
        byte[] indices = new byte[totalPx];
        for (int i = 0; i < totalPx; i++) {
            int c = bgrPixels[i];
            if (c < 0) {
                indices[i] = 0;
                continue;
            }
            Integer cached = matchCache.get(c);
            if (cached == null) {
                int r0 = c & 31;
                int g0 = (c >> 5) & 31;
                int b0 = (c >> 10) & 31;
                int bestIdx = 1;
                int bestDist = Integer.MAX_VALUE;
                for (int pi = 1; pi < 16; pi++) {
                    int dr = r0 - palR[pi];
                    int dg = g0 - palG[pi];
                    int db = b0 - palB[pi];
                    int d = dr * dr + dg * dg + db * db;
                    if (d < bestDist) {
                        bestDist = d;
                        bestIdx = pi;
                        if (d == 0) {
                            break;
                        }
                    }
                }
                cached = bestIdx;
                matchCache.put(c, cached);
            }
            indices[i] = (byte) (cached & 0x0F);
        }

        return buildSingleBtx0(width, height, indices, palBgr);
    }

    private static int log2SizeCode(int px) {
        switch (px) {
            case 8: return 0;
            case 16: return 1;
            case 32: return 2;
            case 64: return 3;
            case 128: return 4;
            case 256: return 5;
            case 512: return 6;
            case 1024: return 7;
            default: throw new IllegalArgumentException("Unsupported BTX0 dimension: " + px);
        }
    }

    private static byte[] buildSingleBtx0(int width, int height, byte[] indices, int[] palBgr) {
        int sCode = log2SizeCode(width);
        int tCode = log2SizeCode(height);
        int texelBytes = (width * height) / 2;
        int palBytes = 32;
        int texDictSize = 44;
        int palDictSize = 40;
        int tex0HdrSize = 0x3C;
        int ofsTex = tex0HdrSize + texDictSize + palDictSize; // 0x90
        int ofsPal = ofsTex + texelBytes;
        int tex0Size = ofsPal + palBytes;
        int fileSize = 0x14 + tex0Size;

        ByteBuffer bb = ByteBuffer.allocate(fileSize).order(ByteOrder.LITTLE_ENDIAN);

        // BTX0 container header (20 bytes)
        bb.put((byte) 'B').put((byte) 'T').put((byte) 'X').put((byte) '0');
        bb.putShort((short) 0xFEFF);
        bb.putShort((short) 1);
        bb.putInt(fileSize);
        bb.putShort((short) 0x10);
        bb.putShort((short) 1);
        bb.putInt(0x14);

        // TEX0 header (0x3C bytes)
        int tex0Start = bb.position();
        byte[] tex0Hdr = new byte[tex0HdrSize];
        ByteBuffer th = ByteBuffer.wrap(tex0Hdr).order(ByteOrder.LITTLE_ENDIAN);
        th.put((byte) 'T').put((byte) 'E').put((byte) 'X').put((byte) '0');
        th.putInt(0x04, tex0Size);
        th.putShort(0x0C, (short) (texelBytes >> 3));
        th.putShort(0x0E, (short) tex0HdrSize);
        th.putInt(0x14, ofsTex);
        th.putShort(0x1E, (short) tex0HdrSize);
        th.putInt(0x24, ofsPal);
        th.putInt(0x28, ofsPal);
        th.putShort(0x30, (short) 4);
        th.putShort(0x34, (short) (tex0HdrSize + texDictSize));
        th.putInt(0x38, ofsPal);
        bb.put(tex0Hdr);

        // Texture ResDict (44 bytes)
        int params = (sCode << 4) | (tCode << 7) | (3 << 10) | (1 << 13);
        int extra = (width & 0x7FF) | ((height & 0x7FF) << 11) | (1 << 31);
        bb.put((byte) 0).put((byte) 1);
        bb.putShort((short) texDictSize).putShort((short) 8).putShort((short) 16);
        bb.put((byte) 0x7F).put((byte) 1).put((byte) 0).put((byte) 0);
        bb.put((byte) 0x00).put((byte) 1).put((byte) 0).put((byte) 0);
        bb.putShort((short) 8).putShort((short) 28);
        bb.putShort((short) 0).putShort((short) params).putInt(extra);
        byte[] tname = new byte[16];
        System.arraycopy("pk_ow".getBytes(StandardCharsets.US_ASCII), 0, tname, 0, 5);
        bb.put(tname);

        // Palette ResDict (40 bytes)
        bb.put((byte) 0).put((byte) 1);
        bb.putShort((short) palDictSize).putShort((short) 8).putShort((short) 16);
        bb.put((byte) 0x7F).put((byte) 1).put((byte) 0).put((byte) 0);
        bb.put((byte) 0x00).put((byte) 1).put((byte) 0).put((byte) 0);
        bb.putShort((short) 4).putShort((short) 24);
        bb.putShort((short) 0).putShort((short) 0);
        byte[] pname = new byte[16];
        System.arraycopy("pk_ow_pl".getBytes(StandardCharsets.US_ASCII), 0, pname, 0, 8);
        bb.put(pname);

        // 4bpp packed texels
        for (int i = 0; i < indices.length; i += 2) {
            int lo = indices[i] & 0x0F;
            int hi = indices[i + 1] & 0x0F;
            bb.put((byte) (lo | (hi << 4)));
        }

        // 16 BGR555 colors
        for (int i = 0; i < 16; i++) {
            bb.putShort((short) (palBgr[i] & 0x7FFF));
        }

        if (bb.position() != tex0Start + tex0Size || bb.position() != fileSize) {
            throw new IllegalStateException("BTX0 size mismatch");
        }
        return bb.array();
    }

    private static boolean isValidBtx0(byte[] b) {
        if (b == null || b.length < 0x14 + 0x3C + 44) {
            return false;
        }
        return b[0] == 'B' && b[1] == 'T' && b[2] == 'X' && b[3] == '0';
    }

    private static int readBtx0CellPx(byte[] b) {
        if (b.length < 0x54) {
            return 32;
        }
        ByteBuffer bb = ByteBuffer.wrap(b).order(ByteOrder.LITTLE_ENDIAN);
        int secOff = bb.getInt(0x10);
        if (secOff < 0x10 || secOff + 0x3C > b.length) {
            return 32;
        }
        int tdOff = secOff + (bb.getShort(secOff + 0x0E) & 0xFFFF);
        if (tdOff + 24 > b.length) {
            return 32;
        }
        int ofsEntries = bb.getShort(tdOff + 6) & 0xFFFF;
        if (tdOff + ofsEntries + 8 > b.length) {
            return 32;
        }
        int params = bb.getShort(tdOff + ofsEntries + 6) & 0xFFFF;
        int w = 8 << ((params >> 4) & 7);
        return (w <= 16) ? 16 : ((w >= 64) ? 64 : 32);
    }

    private static void writeBwsp(List<PackedEntry> entries, File outFile) throws IOException {
        Collections.sort(entries, new Comparator<PackedEntry>() {
            @Override
            public int compare(PackedEntry a, PackedEntry b) {
                if (a.species != b.species) return Integer.compare(a.species, b.species);
                if (a.form != b.form) return Integer.compare(a.form, b.form);
                return Integer.compare(a.shiny, b.shiny);
            }
        });

        int count = entries.size();
        int dataCursor = BWSP_HEADER_SIZE + count * BWSP_ENTRY_SIZE;
        int blobBytes = 0;
        int[] offsets = new int[count];
        for (int i = 0; i < count; i++) {
            blobBytes = (blobBytes + 3) & ~3;
            offsets[i] = dataCursor + blobBytes;
            blobBytes += entries.get(i).btx.length;
        }

        File tmp = new File(outFile.getParentFile(), outFile.getName() + ".tmp");
        try (BufferedOutputStream out = new BufferedOutputStream(new FileOutputStream(tmp), 65536)) {
            ByteBuffer hdr = ByteBuffer.allocate(BWSP_HEADER_SIZE).order(ByteOrder.LITTLE_ENDIAN);
            hdr.put((byte) 'B').put((byte) 'W').put((byte) 'S').put((byte) 'P');
            hdr.putShort((short) BWSP_VERSION);
            hdr.putShort((short) BWSP_FLAG_ORIENT_V2);
            hdr.putInt(count);
            hdr.putInt(0);
            out.write(hdr.array());

            ByteBuffer ent = ByteBuffer.allocate(BWSP_ENTRY_SIZE).order(ByteOrder.LITTLE_ENDIAN);
            for (int i = 0; i < count; i++) {
                PackedEntry e = entries.get(i);
                ent.clear();
                ent.putShort((short) e.species);
                ent.put((byte) e.form);
                ent.put((byte) e.shiny);
                ent.put((byte) e.mdlSize);
                ent.put((byte) e.animId);
                ent.put((byte) 0); // off_x
                ent.put((byte) 0); // off_y
                ent.put((byte) 0); // off_z
                ent.put((byte) e.shadowSize);
                ent.putShort((short) 0);
                ent.putInt(offsets[i]);
                ent.putInt(e.btx.length);
                out.write(ent.array());
            }

            int writtenBlobs = 0;
            byte[] zeros = new byte[4];
            for (int i = 0; i < count; i++) {
                int pad = (-writtenBlobs) & 3;
                if (pad > 0) {
                    out.write(zeros, 0, pad);
                    writtenBlobs += pad;
                }
                byte[] btx = entries.get(i).btx;
                out.write(btx);
                writtenBlobs += btx.length;
            }
            out.flush();
        } catch (IOException e) {
            tmp.delete();
            throw e;
        }
        replaceAtomically(tmp, outFile);
    }

    private static void replaceAtomically(File tmp, File dst) throws IOException {
        if (dst.exists() && !dst.delete()) {
            tmp.delete();
            throw new IOException("Could not overwrite " + dst.getName());
        }
        if (!tmp.renameTo(dst)) {
            tmp.delete();
            throw new IOException("Could not finalize " + dst.getName());
        }
    }

    private static String sanitizePackFilename(String rawName) {
        String base = (rawName != null) ? rawName.trim() : "";
        int slash = Math.max(base.lastIndexOf('/'), base.lastIndexOf('\\'));
        if (slash >= 0) {
            base = base.substring(slash + 1);
        }
        String lower = base.toLowerCase(Locale.US);
        if (lower.endsWith(".bwsp")) {
            base = base.substring(0, base.length() - 5);
        } else if (lower.endsWith(".mod") || lower.endsWith(".zip")) {
            base = base.substring(0, base.length() - 4);
        }

        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < base.length(); i++) {
            char c = base.charAt(i);
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
                || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-') {
                sb.append(c);
            } else if (c == ' ' || c == '+' || c == '&') {
                if (sb.length() > 0 && sb.charAt(sb.length() - 1) != '_') {
                    sb.append('_');
                }
            }
        }
        String stem = sb.toString();
        while (stem.startsWith(".")) {
            stem = stem.substring(1);
        }
        if (stem.isEmpty()) {
            stem = "imported_ow_pack";
        }
        for (String r : RESERVED_PACK_STEMS) {
            if (stem.equalsIgnoreCase(r)) {
                stem = "custom_" + stem;
                break;
            }
        }
        if (stem.length() > 54) {
            stem = stem.substring(0, 54);
        }
        return stem + ".bwsp";
    }
}
