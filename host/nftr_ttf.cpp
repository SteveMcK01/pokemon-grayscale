/*
 * host/nftr_ttf.cpp -- Pure C++17 converter from Nintendo DS 2bpp NFTR
 * fonts (a/0/2/3) to standards-compliant in-memory TrueType (.ttf) fonts.
 */

#include "nftr_ttf.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace {

uint16_t rd16_le(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t rd32_le(const uint8_t *p)
{
    return static_cast<uint32_t>(rd16_le(p)) |
           (static_cast<uint32_t>(rd16_le(p + 2)) << 16);
}

void push_u16_be(std::vector<uint8_t> &buf, uint16_t v)
{
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void push_i16_be(std::vector<uint8_t> &buf, int16_t v)
{
    push_u16_be(buf, static_cast<uint16_t>(v));
}

void push_u32_be(std::vector<uint8_t> &buf, uint32_t v)
{
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void wr32_be_at(std::vector<uint8_t> &buf, size_t off, uint32_t v)
{
    buf[off + 0] = static_cast<uint8_t>((v >> 24) & 0xFFu);
    buf[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    buf[off + 2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    buf[off + 3] = static_cast<uint8_t>(v & 0xFFu);
}

uint32_t calc_table_checksum(const uint8_t *data, size_t len)
{
    uint32_t sum = 0;
    size_t i = 0;
    while (i + 4 <= len) {
        uint32_t w = (static_cast<uint32_t>(data[i]) << 24) |
                     (static_cast<uint32_t>(data[i + 1]) << 16) |
                     (static_cast<uint32_t>(data[i + 2]) << 8) |
                     static_cast<uint32_t>(data[i + 3]);
        sum += w;
        i += 4;
    }
    if (i < len) {
        uint32_t w = 0;
        for (size_t k = 0; i + k < len; k++) {
            w |= static_cast<uint32_t>(data[i + k]) << (24 - k * 8);
        }
        sum += w;
    }
    return sum;
}

struct ParsedNftr {
    int cell_w = 0;
    int cell_h = 0;
    int cell_size = 0;
    int bpp = 0;
    uint32_t glyph_count = 0;
    uint32_t glyph_off = 0;
    std::vector<uint16_t> map;
};

bool parse_nftr(const uint8_t *data, size_t size, ParsedNftr *out)
{
    if (data == nullptr || size < 0x30 || std::memcmp(data, "RTFN", 4) != 0) {
        return false;
    }
    uint32_t finf = rd16_le(data + 0x0C);
    if (finf + 0x1C > size || std::memcmp(data + finf, "FNIF", 4) != 0) {
        return false;
    }
    uint32_t cglp = rd32_le(data + finf + 16);
    uint32_t cmap = rd32_le(data + finf + 24);
    if (cglp < 8 || cglp + 8 > size || std::memcmp(data + cglp - 8, "PLGC", 4) != 0) {
        return false;
    }
    out->cell_w = data[cglp];
    out->cell_h = data[cglp + 1];
    out->cell_size = static_cast<int>(rd16_le(data + cglp + 2));
    out->bpp = static_cast<int>(rd16_le(data + cglp + 6));
    if (out->cell_w <= 0 || out->cell_h <= 0 || out->bpp != 2 ||
        out->cell_size != 3 + (out->cell_w * out->cell_h * out->bpp + 7) / 8) {
        return false;
    }
    uint32_t plgc_chunk_size = rd32_le(data + cglp - 4);
    if (plgc_chunk_size < 16) {
        return false;
    }
    uint32_t glen = plgc_chunk_size - 16;
    out->glyph_off = cglp + 8;
    if (out->glyph_off + glen > size) {
        return false;
    }
    out->glyph_count = glen / static_cast<uint32_t>(out->cell_size);
    if (out->glyph_count == 0) {
        return false;
    }

    out->map.assign(0x10000u, 0xFFFFu);
    uint32_t off = cmap;
    for (uint32_t guard = 0; off != 0 && guard < 64; guard++) {
        if (off < 8 || off + 12 > size || std::memcmp(data + off - 8, "PAMC", 4) != 0) {
            break;
        }
        const uint8_t *b = data + off;
        uint32_t first = rd16_le(b);
        uint32_t last = rd16_le(b + 2);
        uint32_t method = rd16_le(b + 4);
        uint32_t next = rd32_le(b + 8);
        if (method == 0 && off + 14 <= size) {
            uint32_t base = rd16_le(b + 12);
            for (uint32_t c = first; c <= last && c < 0x10000u; c++) {
                if (out->map[c] == 0xFFFFu) {
                    out->map[c] = static_cast<uint16_t>(base + (c - first));
                }
            }
        } else if (method == 1 && last >= first &&
                   off + 12 + (last - first + 1) * 2 <= size) {
            for (uint32_t c = first; c <= last && c < 0x10000u; c++) {
                uint32_t g = rd16_le(b + 12 + (c - first) * 2);
                if (g != 0xFFFFu && out->map[c] == 0xFFFFu) {
                    out->map[c] = static_cast<uint16_t>(g);
                }
            }
        } else if (method == 2 && off + 14 <= size) {
            uint32_t n = rd16_le(b + 12);
            if (off + 14 + n * 4 <= size) {
                for (uint32_t i = 0; i < n; i++) {
                    uint32_t ch = rd16_le(b + 14 + i * 4);
                    uint32_t g = rd16_le(b + 16 + i * 4);
                    if (ch < 0x10000u && out->map[ch] == 0xFFFFu) {
                        out->map[ch] = static_cast<uint16_t>(g);
                    }
                }
            }
        }
        off = next;
    }
    return true;
}

struct RectSpan {
    int16_t x0, y0, x1, y1; /* in font units, Y-up */
};

struct GlyphBuild {
    uint16_t codepoint = 0;
    uint16_t adv_w = 0;
    int16_t lsb = 0;
    int16_t xMin = 0;
    int16_t yMin = 0;
    int16_t xMax = 0;
    int16_t yMax = 0;
    std::vector<uint8_t> glyf_bytes;
    uint16_t num_contours = 0;
    uint16_t num_points = 0;
};

void build_glyph_from_rects(const std::vector<RectSpan> &rects, uint16_t adv_w,
                            uint16_t codepoint, GlyphBuild *out)
{
    out->codepoint = codepoint;
    out->adv_w = adv_w;
    out->glyf_bytes.clear();
    out->num_contours = 0;
    out->num_points = 0;

    if (rects.empty()) {
        out->lsb = 0;
        out->xMin = 0;
        out->yMin = 0;
        out->xMax = 0;
        out->yMax = 0;
        return;
    }

    int16_t xMin = rects[0].x0;
    int16_t yMin = rects[0].y0;
    int16_t xMax = rects[0].x1;
    int16_t yMax = rects[0].y1;
    for (size_t i = 1; i < rects.size(); i++) {
        xMin = std::min(xMin, rects[i].x0);
        yMin = std::min(yMin, rects[i].y0);
        xMax = std::max(xMax, rects[i].x1);
        yMax = std::max(yMax, rects[i].y1);
    }

    out->lsb = xMin;
    out->xMin = xMin;
    out->yMin = yMin;
    out->xMax = xMax;
    out->yMax = yMax;
    out->num_contours = static_cast<uint16_t>(rects.size());
    out->num_points = static_cast<uint16_t>(rects.size() * 4);

    std::vector<uint8_t> &g = out->glyf_bytes;
    push_i16_be(g, static_cast<int16_t>(out->num_contours));
    push_i16_be(g, xMin);
    push_i16_be(g, yMin);
    push_i16_be(g, xMax);
    push_i16_be(g, yMax);

    for (size_t i = 0; i < rects.size(); i++) {
        push_u16_be(g, static_cast<uint16_t>(i * 4 + 3));
    }
    push_u16_be(g, 0); /* instructionLength = 0 */

    /* Flags: 0x01 (on-curve, 16-bit signed dx and dy deltas) */
    g.insert(g.end(), out->num_points, 0x01u);

    /* X coordinates (clockwise: TL -> TR -> BR -> BL in Y-up) */
    int32_t prev_x = 0;
    for (size_t i = 0; i < rects.size(); i++) {
        const RectSpan &r = rects[i];
        const int16_t xs[4] = { r.x0, r.x1, r.x1, r.x0 };
        for (int k = 0; k < 4; k++) {
            push_i16_be(g, static_cast<int16_t>(static_cast<int32_t>(xs[k]) - prev_x));
            prev_x = xs[k];
        }
    }

    /* Y coordinates (clockwise: TL(y1) -> TR(y1) -> BR(y0) -> BL(y0) in Y-up) */
    int32_t prev_y = 0;
    for (size_t i = 0; i < rects.size(); i++) {
        const RectSpan &r = rects[i];
        const int16_t ys[4] = { r.y1, r.y1, r.y0, r.y0 };
        for (int k = 0; k < 4; k++) {
            push_i16_be(g, static_cast<int16_t>(static_cast<int32_t>(ys[k]) - prev_y));
            prev_y = ys[k];
        }
    }

    while ((g.size() & 3u) != 0u) {
        g.push_back(0u);
    }
}

struct TtfTable {
    char tag[5];
    std::vector<uint8_t> data;
    uint32_t checksum = 0;
    uint32_t offset = 0;
};

void pow2_search_params(uint16_t count, uint16_t unit_sz,
                        uint16_t *out_sr, uint16_t *out_es, uint16_t *out_rs)
{
    uint16_t pow2 = 1;
    uint16_t sel = 0;
    while (static_cast<uint32_t>(pow2) * 2u <= count) {
        pow2 = static_cast<uint16_t>(pow2 * 2u);
        sel++;
    }
    *out_sr = static_cast<uint16_t>(pow2 * unit_sz);
    *out_es = sel;
    *out_rs = static_cast<uint16_t>(count * unit_sz - *out_sr);
}

} // namespace

bool nftr_build_ttf(const uint8_t *nftr, size_t nftr_size, std::vector<uint8_t> *out_ttf)
{
    if (out_ttf == nullptr) {
        return false;
    }
    out_ttf->clear();

    ParsedNftr parsed;
    if (!parse_nftr(nftr, nftr_size, &parsed)) {
        return false;
    }

    const int16_t scale = 64;
    const int16_t cell_w = static_cast<int16_t>(parsed.cell_w);
    const int16_t cell_h = static_cast<int16_t>(parsed.cell_h);
    const uint16_t units_per_em = static_cast<uint16_t>(cell_h * scale);
    const int16_t asc_px = std::max<int16_t>(1, cell_h - 2);
    const int16_t desc_px = -2;
    const int16_t ascender = static_cast<int16_t>(asc_px * scale);
    const int16_t descender = static_cast<int16_t>(desc_px * scale);

    std::vector<uint16_t> cps;
    cps.reserve(256);
    for (uint16_t c = 0x0020u; c <= 0x007Eu; c++) {
        if (parsed.map[c] != 0xFFFFu && parsed.map[c] < parsed.glyph_count) {
            cps.push_back(c);
        }
    }
    for (uint16_t c = 0x00A0u; c <= 0x00FFu; c++) {
        if (parsed.map[c] != 0xFFFFu && parsed.map[c] < parsed.glyph_count) {
            cps.push_back(c);
        }
    }
    const uint16_t extra_cps[3] = { 0x2026u, 0x2640u, 0x2642u };
    for (uint16_t c : extra_cps) {
        if (parsed.map[c] != 0xFFFFu && parsed.map[c] < parsed.glyph_count) {
            cps.push_back(c);
        }
    }
    std::sort(cps.begin(), cps.end());
    cps.erase(std::unique(cps.begin(), cps.end()), cps.end());

    if (cps.empty()) {
        return false;
    }

    std::vector<GlyphBuild> glyphs;
    glyphs.reserve(cps.size() + 1);

    /* Glyph 0: .notdef hollow rectangle */
    {
        GlyphBuild nd;
        int16_t w = std::max<int16_t>(4, cell_w - 4) * scale;
        int16_t t = scale;
        int16_t top = static_cast<int16_t>((asc_px - 2) * scale);
        int16_t bot = 0;
        std::vector<RectSpan> r = {
            { scale, static_cast<int16_t>(top - t), static_cast<int16_t>(scale + w), top },
            { scale, bot, static_cast<int16_t>(scale + w), static_cast<int16_t>(bot + t) },
            { scale, static_cast<int16_t>(bot + t), static_cast<int16_t>(scale * 2), static_cast<int16_t>(top - t) },
            { static_cast<int16_t>(w), static_cast<int16_t>(bot + t), static_cast<int16_t>(scale + w), static_cast<int16_t>(top - t) },
        };
        build_glyph_from_rects(r, static_cast<uint16_t>(scale * std::max<int16_t>(6, cell_w - 2)), 0, &nd);
        glyphs.push_back(nd);
    }

    for (uint16_t cp : cps) {
        uint16_t gid = parsed.map[cp];
        const uint8_t *rec = nftr + parsed.glyph_off +
                             static_cast<size_t>(gid) * static_cast<size_t>(parsed.cell_size);
        int16_t bearing = static_cast<int16_t>(static_cast<int8_t>(rec[0]));
        int16_t adv_px = static_cast<int16_t>(rec[2]);
        if (adv_px <= 0) {
            adv_px = (cp == 0x0020u) ? 4 : std::max<int16_t>(4, cell_w / 2);
        }
        const uint8_t *bm = rec + 3;

        std::vector<RectSpan> rects;
        if (cp != 0x0020u && cp != 0x00A0u) {
            for (int y = 0; y < cell_h; y++) {
                int x = 0;
                while (x < cell_w) {
                    int bit_idx = y * cell_w + x;
                    int v = (bm[(bit_idx * 2) >> 3] >> (6 - ((bit_idx & 3) * 2))) & 3;
                    if (v != 1) {
                        x++;
                        continue;
                    }
                    int x_end = x + 1;
                    while (x_end < cell_w) {
                        int bi2 = y * cell_w + x_end;
                        int v2 = (bm[(bi2 * 2) >> 3] >> (6 - ((bi2 & 3) * 2))) & 3;
                        if (v2 != 1) {
                            break;
                        }
                        x_end++;
                    }
                    RectSpan sp;
                    sp.x0 = static_cast<int16_t>((bearing + x) * scale);
                    sp.x1 = static_cast<int16_t>((bearing + x_end) * scale);
                    sp.y1 = static_cast<int16_t>((asc_px - y) * scale);
                    sp.y0 = static_cast<int16_t>((asc_px - y - 1) * scale);
                    rects.push_back(sp);
                    x = x_end;
                }
            }
        }

        GlyphBuild gb;
        build_glyph_from_rects(rects, static_cast<uint16_t>(adv_px * scale), cp, &gb);
        glyphs.push_back(gb);
    }

    int16_t gxMin = glyphs[0].xMin;
    int16_t gyMin = glyphs[0].yMin;
    int16_t gxMax = glyphs[0].xMax;
    int16_t gyMax = glyphs[0].yMax;
    uint16_t max_adv = 0;
    int16_t min_lsb = 0;
    int16_t min_rsb = 0;
    int16_t max_ext = 0;
    uint16_t max_pts = 0;
    uint16_t max_contours = 0;
    bool have_bbox = false;

    for (const GlyphBuild &g : glyphs) {
        max_adv = std::max(max_adv, g.adv_w);
        max_pts = std::max(max_pts, g.num_points);
        max_contours = std::max(max_contours, g.num_contours);
        if (!g.glyf_bytes.empty()) {
            if (!have_bbox) {
                gxMin = g.xMin;
                gyMin = g.yMin;
                gxMax = g.xMax;
                gyMax = g.yMax;
                min_lsb = g.lsb;
                min_rsb = static_cast<int16_t>(g.adv_w - (g.lsb + (g.xMax - g.xMin)));
                max_ext = static_cast<int16_t>(g.lsb + (g.xMax - g.xMin));
                have_bbox = true;
            } else {
                gxMin = std::min(gxMin, g.xMin);
                gyMin = std::min(gyMin, g.yMin);
                gxMax = std::max(gxMax, g.xMax);
                gyMax = std::max(gyMax, g.yMax);
                min_lsb = std::min(min_lsb, g.lsb);
                int16_t rsb = static_cast<int16_t>(g.adv_w - (g.lsb + (g.xMax - g.xMin)));
                min_rsb = std::min(min_rsb, rsb);
                max_ext = std::max(max_ext, static_cast<int16_t>(g.lsb + (g.xMax - g.xMin)));
            }
        }
    }

    /* Build tables (sorted alphabetically by 4-byte tag) */
    std::vector<TtfTable> tables;

    /* 1. OS/2 (78 bytes, version 1) */
    {
        TtfTable t;
        std::strcpy(t.tag, "OS/2");
        std::vector<uint8_t> &d = t.data;
        uint32_t adv_sum = 0;
        for (size_t i = 1; i < glyphs.size(); i++) {
            adv_sum += glyphs[i].adv_w;
        }
        int16_t avg_w = static_cast<int16_t>(adv_sum / std::max<size_t>(1, glyphs.size() - 1));
        uint16_t win_asc = static_cast<uint16_t>(std::max<int>(ascender, gyMax));
        uint16_t win_desc = static_cast<uint16_t>(std::max<int>(-descender, std::max<int>(0, -gyMin)));

        push_u16_be(d, 1);                     /* version */
        push_i16_be(d, avg_w);                 /* xAvgCharWidth */
        push_u16_be(d, 400);                   /* usWeightClass */
        push_u16_be(d, 5);                     /* usWidthClass */
        push_u16_be(d, 0);                     /* fsType */
        push_i16_be(d, units_per_em / 2);      /* ySubscriptXSize */
        push_i16_be(d, units_per_em / 2);      /* ySubscriptYSize */
        push_i16_be(d, 0);                     /* ySubscriptXOffset */
        push_i16_be(d, units_per_em / 4);      /* ySubscriptYOffset */
        push_i16_be(d, units_per_em / 2);      /* ySuperscriptXSize */
        push_i16_be(d, units_per_em / 2);      /* ySuperscriptYSize */
        push_i16_be(d, 0);                     /* ySuperscriptXOffset */
        push_i16_be(d, units_per_em / 2);      /* ySuperscriptYOffset */
        push_i16_be(d, scale);                 /* yStrikeoutSize */
        push_i16_be(d, ascender / 2);          /* yStrikeoutPosition */
        push_i16_be(d, 0);                     /* sFamilyClass */
        d.insert(d.end(), 10, 0u);             /* panose */
        push_u32_be(d, 3u);                    /* ulUnicodeRange1 (Basic Latin + Latin-1) */
        push_u32_be(d, 0u);
        push_u32_be(d, 0u);
        push_u32_be(d, 0u);
        d.push_back('E'); d.push_back('I'); d.push_back('D'); d.push_back('O');
        push_u16_be(d, 0x0040u);               /* fsSelection: REGULAR */
        push_u16_be(d, cps.front());           /* usFirstCharIndex */
        push_u16_be(d, cps.back());            /* usLastCharIndex */
        push_i16_be(d, ascender);              /* sTypoAscender */
        push_i16_be(d, descender);             /* sTypoDescender */
        push_i16_be(d, 0);                     /* sTypoLineGap */
        push_u16_be(d, win_asc);               /* usWinAscent */
        push_u16_be(d, win_desc);              /* usWinDescent */
        push_u32_be(d, 1u);                    /* ulCodePageRange1 */
        push_u32_be(d, 0u);                    /* ulCodePageRange2 */
        tables.push_back(std::move(t));
    }

    /* 2. cmap (format 4) */
    {
        struct Seg {
            uint16_t start_cp;
            uint16_t end_cp;
            int16_t delta;
        };
        std::vector<Seg> segs;
        size_t i = 0;
        while (i < cps.size()) {
            uint16_t start_cp = cps[i];
            uint16_t start_gid = static_cast<uint16_t>(i + 1);
            size_t j = i + 1;
            while (j < cps.size() && cps[j] == cps[j - 1] + 1) {
                j++;
            }
            uint16_t end_cp = cps[j - 1];
            int16_t delta = static_cast<int16_t>(
                (static_cast<int32_t>(start_gid) - static_cast<int32_t>(start_cp)) & 0xFFFF);
            segs.push_back({ start_cp, end_cp, delta });
            i = j;
        }
        segs.push_back({ 0xFFFFu, 0xFFFFu, 1 });

        uint16_t seg_count = static_cast<uint16_t>(segs.size());
        uint16_t sub_len = static_cast<uint16_t>(16u + seg_count * 8u);
        uint16_t sr, es, rs;
        pow2_search_params(seg_count, 2, &sr, &es, &rs);

        TtfTable t;
        std::strcpy(t.tag, "cmap");
        std::vector<uint8_t> &d = t.data;
        push_u16_be(d, 0);        /* cmap version */
        push_u16_be(d, 1);        /* numTables */
        push_u16_be(d, 3);        /* platformID = Windows */
        push_u16_be(d, 1);        /* encodingID = Unicode BMP */
        push_u32_be(d, 12);       /* subtable offset */

        push_u16_be(d, 4);        /* format 4 */
        push_u16_be(d, sub_len);
        push_u16_be(d, 0);        /* language */
        push_u16_be(d, static_cast<uint16_t>(seg_count * 2u));
        push_u16_be(d, sr);
        push_u16_be(d, es);
        push_u16_be(d, rs);

        for (const Seg &s : segs) push_u16_be(d, s.end_cp);
        push_u16_be(d, 0); /* reservedPad */
        for (const Seg &s : segs) push_u16_be(d, s.start_cp);
        for (const Seg &s : segs) push_i16_be(d, s.delta);
        for (size_t s = 0; s < segs.size(); s++) push_u16_be(d, 0);
        tables.push_back(std::move(t));
    }

    /* 3. glyf + loca offsets */
    std::vector<uint32_t> loca_offsets;
    loca_offsets.reserve(glyphs.size() + 1);
    {
        TtfTable tg;
        std::strcpy(tg.tag, "glyf");
        for (const GlyphBuild &g : glyphs) {
            loca_offsets.push_back(static_cast<uint32_t>(tg.data.size()));
            if (!g.glyf_bytes.empty()) {
                tg.data.insert(tg.data.end(), g.glyf_bytes.begin(), g.glyf_bytes.end());
            }
        }
        loca_offsets.push_back(static_cast<uint32_t>(tg.data.size()));
        if (tg.data.empty()) {
            tg.data.resize(4, 0);
        }
        tables.push_back(std::move(tg));
    }

    /* 4. head (placeholder checkSumAdjustment at offset 8) */
    {
        TtfTable t;
        std::strcpy(t.tag, "head");
        std::vector<uint8_t> &d = t.data;
        push_u16_be(d, 1); push_u16_be(d, 0); /* major/minor */
        push_u32_be(d, 0x00010000u);          /* fontRevision */
        push_u32_be(d, 0u);                   /* checkSumAdjustment */
        push_u32_be(d, 0x5F0F3CF5u);          /* magicNumber */
        push_u16_be(d, 0x0003u);              /* flags */
        push_u16_be(d, units_per_em);
        push_u32_be(d, 0u); push_u32_be(d, 0u); /* created */
        push_u32_be(d, 0u); push_u32_be(d, 0u); /* modified */
        push_i16_be(d, gxMin);
        push_i16_be(d, gyMin);
        push_i16_be(d, gxMax);
        push_i16_be(d, gyMax);
        push_u16_be(d, 0u);                   /* macStyle */
        push_u16_be(d, 8u);                   /* lowestRecPPEM */
        push_i16_be(d, 2);                    /* fontDirectionHint */
        push_i16_be(d, 1);                    /* indexToLocFormat = 32-bit */
        push_i16_be(d, 0);                    /* glyphDataFormat */
        tables.push_back(std::move(t));
    }

    /* 5. hhea */
    {
        TtfTable t;
        std::strcpy(t.tag, "hhea");
        std::vector<uint8_t> &d = t.data;
        push_u16_be(d, 1); push_u16_be(d, 0);
        push_i16_be(d, ascender);
        push_i16_be(d, descender);
        push_i16_be(d, 0);                    /* lineGap */
        push_u16_be(d, max_adv);
        push_i16_be(d, min_lsb);
        push_i16_be(d, min_rsb);
        push_i16_be(d, max_ext);
        push_i16_be(d, 1);                    /* caretSlopeRise */
        push_i16_be(d, 0);                    /* caretSlopeRun */
        push_i16_be(d, 0);                    /* caretOffset */
        push_i16_be(d, 0); push_i16_be(d, 0);
        push_i16_be(d, 0); push_i16_be(d, 0);
        push_i16_be(d, 0);                    /* metricDataFormat */
        push_u16_be(d, static_cast<uint16_t>(glyphs.size()));
        tables.push_back(std::move(t));
    }

    /* 6. hmtx */
    {
        TtfTable t;
        std::strcpy(t.tag, "hmtx");
        for (const GlyphBuild &g : glyphs) {
            push_u16_be(t.data, g.adv_w);
            push_i16_be(t.data, g.lsb);
        }
        tables.push_back(std::move(t));
    }

    /* 7. loca */
    {
        TtfTable t;
        std::strcpy(t.tag, "loca");
        for (uint32_t off : loca_offsets) {
            push_u32_be(t.data, off);
        }
        tables.push_back(std::move(t));
    }

    /* 8. maxp */
    {
        TtfTable t;
        std::strcpy(t.tag, "maxp");
        push_u32_be(t.data, 0x00010000u);
        push_u16_be(t.data, static_cast<uint16_t>(glyphs.size()));
        push_u16_be(t.data, max_pts);
        push_u16_be(t.data, max_contours);
        while (t.data.size() < 32) {
            push_u16_be(t.data, 0);
        }
        tables.push_back(std::move(t));
    }

    /* 9. name (minimal placeholder header) */
    {
        TtfTable t;
        std::strcpy(t.tag, "name");
        const char *fstr = "EidosGen5";
        uint16_t slen = static_cast<uint16_t>(std::strlen(fstr) * 2u);
        push_u16_be(t.data, 0);  /* format */
        push_u16_be(t.data, 1);  /* count */
        push_u16_be(t.data, 18); /* stringOffset */
        push_u16_be(t.data, 3);  /* platformID */
        push_u16_be(t.data, 1);  /* encodingID */
        push_u16_be(t.data, 0x0409u);
        push_u16_be(t.data, 1);  /* nameID = family */
        push_u16_be(t.data, slen);
        push_u16_be(t.data, 0);
        for (const char *p = fstr; *p != '\0'; p++) {
            t.data.push_back(0);
            t.data.push_back(static_cast<uint8_t>(*p));
        }
        tables.push_back(std::move(t));
    }

    /* 10. post (format 3.0) */
    {
        TtfTable t;
        std::strcpy(t.tag, "post");
        push_u32_be(t.data, 0x00030000u);
        push_u32_be(t.data, 0u);
        push_i16_be(t.data, -scale);
        push_i16_be(t.data, scale);
        push_u32_be(t.data, 0u);
        push_u32_be(t.data, 0u);
        push_u32_be(t.data, 0u);
        push_u32_be(t.data, 0u);
        push_u32_be(t.data, 0u);
        tables.push_back(std::move(t));
    }

    std::sort(tables.begin(), tables.end(), [](const TtfTable &a, const TtfTable &b) {
        return std::memcmp(a.tag, b.tag, 4) < 0;
    });

    uint16_t num_tables = static_cast<uint16_t>(tables.size());
    uint16_t sr, es, rs;
    pow2_search_params(num_tables, 16, &sr, &es, &rs);

    uint32_t cursor = 12u + num_tables * 16u;
    size_t head_idx = 0;
    for (size_t i = 0; i < tables.size(); i++) {
        while ((tables[i].data.size() & 3u) != 0u) {
            tables[i].data.push_back(0u);
        }
        tables[i].offset = cursor;
        tables[i].checksum = calc_table_checksum(tables[i].data.data(), tables[i].data.size());
        cursor += static_cast<uint32_t>(tables[i].data.size());
        if (std::memcmp(tables[i].tag, "head", 4) == 0) {
            head_idx = i;
        }
    }

    std::vector<uint8_t> &ttf = *out_ttf;
    ttf.reserve(cursor);

    push_u32_be(ttf, 0x00010000u);
    push_u16_be(ttf, num_tables);
    push_u16_be(ttf, sr);
    push_u16_be(ttf, es);
    push_u16_be(ttf, rs);

    for (const TtfTable &t : tables) {
        ttf.push_back(static_cast<uint8_t>(t.tag[0]));
        ttf.push_back(static_cast<uint8_t>(t.tag[1]));
        ttf.push_back(static_cast<uint8_t>(t.tag[2]));
        ttf.push_back(static_cast<uint8_t>(t.tag[3]));
        push_u32_be(ttf, t.checksum);
        push_u32_be(ttf, t.offset);
        push_u32_be(ttf, static_cast<uint32_t>(t.data.size()));
    }

    uint32_t head_offset = tables[head_idx].offset;
    for (const TtfTable &t : tables) {
        ttf.insert(ttf.end(), t.data.begin(), t.data.end());
    }

    uint32_t whole_sum = calc_table_checksum(ttf.data(), ttf.size());
    wr32_be_at(ttf, head_offset + 8u, 0xB1B0AFBAu - whole_sum);
    return true;
}
