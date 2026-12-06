// AVC Studio – HAP-Rahmen lesen
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Hap.h"

#include <algorithm>
#include <cstring>

namespace avc::media::hap
{
size_t textureBytes (Texture t, int w, int h)
{
    const size_t blocks = (size_t) ((w + 3) / 4) * (size_t) ((h + 3) / 4);
    return t == Texture::Dxt1 ? blocks * 8 : t == Texture::None ? 0 : blocks * 16;
}

bool snappyDecompress (const std::uint8_t* in, size_t size, std::vector<std::uint8_t>& out)
{
    size_t p = 0;
    // Länge als Varint
    std::uint64_t len = 0;
    for (int shift = 0; shift < 35; shift += 7)
    {
        if (p >= size) return false;
        const std::uint8_t b = in[p++];
        len |= (std::uint64_t) (b & 0x7f) << shift;
        if ((b & 0x80) == 0) break;
    }
    if (len > ((size_t) 1 << 30)) return false;
    out.resize ((size_t) len);
    size_t o = 0;
    while (p < size)
    {
        const std::uint8_t tag = in[p++];
        size_t n = 0, off = 0;
        switch (tag & 3)
        {
            case 0: // Literal
            {
                n = (size_t) (tag >> 2) + 1;
                if (n > 60)
                {
                    const size_t extra = n - 60;
                    if (p + extra > size) return false;
                    n = 0;
                    for (size_t i = 0; i < extra; ++i) n |= (size_t) in[p + i] << (8 * i);
                    n += 1;
                    p += extra;
                }
                if (p + n > size || o + n > out.size()) return false;
                std::memcpy (out.data() + o, in + p, n);
                p += n;
                o += n;
                continue;
            }
            case 1:
                if (p >= size) return false;
                n = 4 + ((tag >> 2) & 7);
                off = ((size_t) (tag >> 5) << 8) | in[p++];
                break;
            case 2:
                if (p + 2 > size) return false;
                n = (size_t) (tag >> 2) + 1;
                off = (size_t) in[p] | ((size_t) in[p + 1] << 8);
                p += 2;
                break;
            default:
                if (p + 4 > size) return false;
                n = (size_t) (tag >> 2) + 1;
                off = (size_t) in[p] | ((size_t) in[p + 1] << 8) | ((size_t) in[p + 2] << 16) | ((size_t) in[p + 3] << 24);
                p += 4;
                break;
        }
        if (off == 0 || off > o || o + n > out.size()) return false;
        for (size_t i = 0; i < n; ++i, ++o) out[o] = out[o - off]; // Überlappung erlaubt
    }
    return o == out.size();
}

namespace
{
struct Section
{
    size_t header = 0, size = 0;
    int type = 0;
};

bool readSection (const std::uint8_t* d, size_t avail, Section& s)
{
    if (avail < 4) return false;
    s.size = (size_t) d[0] | ((size_t) d[1] << 8) | ((size_t) d[2] << 16);
    s.type = d[3];
    s.header = 4;
    if (s.size == 0)
    {
        if (avail < 8) return false;
        s.size = (size_t) d[4] | ((size_t) d[5] << 8) | ((size_t) d[6] << 16) | ((size_t) d[7] << 24);
        s.header = 8;
    }
    return s.header + s.size <= avail;
}

std::uint32_t le32 (const std::uint8_t* d) { return (std::uint32_t) d[0] | ((std::uint32_t) d[1] << 8) | ((std::uint32_t) d[2] << 16) | ((std::uint32_t) d[3] << 24); }
}

bool decodeFrame (const std::uint8_t* data, size_t size, Texture& texture, std::vector<std::uint8_t>& out, std::string& error)
{
    Section top;
    if (! readSection (data, size, top)) { error = "HAP: Rahmen unvollständig"; return false; }
    switch (top.type & 0x0f)
    {
        case 0x0b: texture = Texture::Dxt1; break;
        case 0x0e: texture = Texture::Dxt5; break;
        case 0x0f: texture = Texture::YCoCgDxt5; break;
        default: error = "HAP-Variante wird über FFmpeg dekodiert"; return false; // HAP Q Alpha (mehrere Texturen), HAP R …
    }
    const std::uint8_t* body = data + top.header;
    const size_t bodySize = top.size;
    switch (top.type & 0xf0)
    {
        case 0xa0: out.assign (body, body + bodySize); return true;          // unkomprimiert
        case 0xb0: return snappyDecompress (body, bodySize, out) || (error = "HAP: Snappy-Fehler", false);
        case 0xc0: break;                                                     // in Stücken (Decode Instructions)
        default: error = "HAP: unbekannter Kompressor"; return false;
    }
    // Decode Instructions: Kompressor- und Größentabelle der Stücke, danach die Stücke
    Section instr;
    if (! readSection (body, bodySize, instr) || instr.type != 0x01) { error = "HAP: Anweisungen fehlen"; return false; }
    const std::uint8_t* compressors = nullptr;
    const std::uint8_t* sizes = nullptr;
    const std::uint8_t* offsets = nullptr;
    size_t chunks = 0;
    for (size_t p = 0; p < instr.size;)
    {
        Section s;
        if (! readSection (body + instr.header + p, instr.size - p, s)) { error = "HAP: Anweisungen defekt"; return false; }
        const std::uint8_t* d = body + instr.header + p + s.header;
        if (s.type == 0x02) { compressors = d; chunks = s.size; }
        else if (s.type == 0x03) sizes = d;
        else if (s.type == 0x04) offsets = d;
        p += s.header + s.size;
    }
    if (compressors == nullptr || sizes == nullptr || chunks == 0) { error = "HAP: Stücktabelle fehlt"; return false; }
    const std::uint8_t* chunkData = body + instr.header + instr.size;
    const size_t chunkAvail = bodySize - instr.header - instr.size;
    out.clear();
    std::vector<std::uint8_t> tmp;
    size_t pos = 0;
    for (size_t i = 0; i < chunks; ++i)
    {
        const size_t len = le32 (sizes + 4 * i);
        const size_t at = offsets != nullptr ? le32 (offsets + 4 * i) : pos;
        if (at + len > chunkAvail) { error = "HAP: Stück außerhalb"; return false; }
        if (compressors[i] == 0x0a) out.insert (out.end(), chunkData + at, chunkData + at + len);
        else if (compressors[i] == 0x0b)
        {
            if (! snappyDecompress (chunkData + at, len, tmp)) { error = "HAP: Snappy-Fehler"; return false; }
            out.insert (out.end(), tmp.begin(), tmp.end());
        }
        else { error = "HAP: unbekannter Stück-Kompressor"; return false; }
        pos = at + len;
    }
    return true;
}

// ===================================================================== DXT auf dem Prozessor

namespace
{
void colourBlock (const std::uint8_t* b, std::uint8_t px[16][4], bool dxt1)
{
    const unsigned c0 = (unsigned) b[0] | ((unsigned) b[1] << 8), c1 = (unsigned) b[2] | ((unsigned) b[3] << 8);
    std::uint8_t pal[4][4];
    auto expand = [] (unsigned c, std::uint8_t* o)
    {
        o[0] = (std::uint8_t) (((c >> 11) & 31) * 255 / 31);
        o[1] = (std::uint8_t) (((c >> 5) & 63) * 255 / 63);
        o[2] = (std::uint8_t) ((c & 31) * 255 / 31);
        o[3] = 255;
    };
    expand (c0, pal[0]);
    expand (c1, pal[1]);
    for (int k = 0; k < 3; ++k)
    {
        if (c0 > c1 || ! dxt1)
        {
            pal[2][k] = (std::uint8_t) ((2 * pal[0][k] + pal[1][k]) / 3);
            pal[3][k] = (std::uint8_t) ((pal[0][k] + 2 * pal[1][k]) / 3);
        }
        else
        {
            pal[2][k] = (std::uint8_t) ((pal[0][k] + pal[1][k]) / 2);
            pal[3][k] = 0;
        }
    }
    pal[2][3] = 255;
    pal[3][3] = (c0 > c1 || ! dxt1) ? 255 : 0;
    const std::uint32_t bits = (std::uint32_t) b[4] | ((std::uint32_t) b[5] << 8) | ((std::uint32_t) b[6] << 16) | ((std::uint32_t) b[7] << 24);
    for (int i = 0; i < 16; ++i) std::memcpy (px[i], pal[(bits >> (2 * i)) & 3], 4);
}

void alphaBlock (const std::uint8_t* b, std::uint8_t px[16][4])
{
    unsigned a[8];
    a[0] = b[0];
    a[1] = b[1];
    if (a[0] > a[1]) for (int i = 1; i < 7; ++i) a[i + 1] = ((7 - i) * a[0] + i * a[1]) / 7;
    else
    {
        for (int i = 1; i < 5; ++i) a[i + 1] = ((5 - i) * a[0] + i * a[1]) / 5;
        a[6] = 0;
        a[7] = 255;
    }
    std::uint64_t bits = 0;
    for (int i = 0; i < 6; ++i) bits |= (std::uint64_t) b[2 + i] << (8 * i);
    for (int i = 0; i < 16; ++i) px[i][3] = (std::uint8_t) a[(bits >> (3 * i)) & 7];
}
} // namespace

void toRgba (Texture t, const std::uint8_t* blocks, int w, int h, std::uint8_t* rgba)
{
    const int bw = (w + 3) / 4, bh = (h + 3) / 4;
    const size_t stride = t == Texture::Dxt1 ? 8 : 16;
    std::uint8_t px[16][4];
    for (int by = 0; by < bh; ++by)
        for (int bx = 0; bx < bw; ++bx)
        {
            const std::uint8_t* b = blocks + ((size_t) by * (size_t) bw + (size_t) bx) * stride;
            if (t == Texture::Dxt1) colourBlock (b, px, true);
            else { colourBlock (b + 8, px, false); alphaBlock (b, px); }
            for (int i = 0; i < 16; ++i)
            {
                const int x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                if (x >= w || y >= h) continue;
                std::uint8_t* o = rgba + ((size_t) y * (size_t) w + (size_t) x) * 4;
                if (t == Texture::YCoCgDxt5)
                {
                    // HAP Q: R = Co, G = Cg, B = Skalierung, A = Y
                    const double scale = px[i][2] / 255.0 * (255.0 / 8.0) + 1.0;
                    const double co = (px[i][0] / 255.0 - 0.50196078431) / scale, cg = (px[i][1] / 255.0 - 0.50196078431) / scale;
                    const double y0 = px[i][3] / 255.0;
                    const double rgb[3] = { y0 + co - cg, y0 + cg, y0 - co - cg };
                    for (int k = 0; k < 3; ++k) o[k] = (std::uint8_t) std::clamp (rgb[k] * 255.0 + 0.5, 0.0, 255.0);
                    o[3] = 255;
                }
                else std::memcpy (o, px[i], 4);
            }
        }
}
} // namespace avc::media::hap
