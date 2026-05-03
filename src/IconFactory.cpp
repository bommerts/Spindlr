#include "IconFactory.h"

#include <cmath>
#include <cstring>
#include <vector>

namespace spindlr {

namespace {

// Build a 32-bpp ARGB DIB section. Returns the bitmap and the writable pixel
// pointer. Pixels are top-down (row 0 is top), in BGRA byte order.
HBITMAP CreateArgbDib(int sizePx, BYTE** outPixels) {
    BITMAPINFO bi{};
    bi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth       = sizePx;
    bi.bmiHeader.biHeight      = -sizePx; // top-down
    bi.bmiHeader.biPlanes      = 1;
    bi.bmiHeader.biBitCount    = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    *outPixels = static_cast<BYTE*>(bits);
    return bmp;
}

struct Color {
    BYTE r, g, b, a;
};

// Pre-multiplied alpha blend onto a BGRA pixel.
inline void BlendPixel(BYTE* px, Color c) {
    const int a = c.a;
    const int ia = 255 - a;
    px[0] = static_cast<BYTE>((c.b * a + px[0] * ia) / 255);
    px[1] = static_cast<BYTE>((c.g * a + px[1] * ia) / 255);
    px[2] = static_cast<BYTE>((c.r * a + px[2] * ia) / 255);
    px[3] = static_cast<BYTE>(a + (px[3] * ia) / 255);
}

// Anti-aliased annular disc:
//   - Pixels strictly inside `rInner` get `inner`.
//   - Pixels in the ring [rInner, rOuter] get `ring`.
//   - The outer edge is anti-aliased.
//   - The boundary between ring and inner is anti-aliased.
// Set `inner.a == 0` to leave the center transparent (outline-only look).
void DrawDisc(BYTE* pixels, int sizePx,
              double rInner, double rOuter,
              Color inner, Color ring) {
    const double cx = (sizePx - 1) / 2.0;
    const double cy = (sizePx - 1) / 2.0;

    for (int y = 0; y < sizePx; ++y) {
        for (int x = 0; x < sizePx; ++x) {
            const double dx = x - cx;
            const double dy = y - cy;
            const double dist = std::sqrt(dx * dx + dy * dy);
            BYTE* px = pixels + (y * sizePx + x) * 4;

            if (dist <= rInner - 0.5) {
                if (inner.a) BlendPixel(px, inner);
            } else if (dist <= rInner + 0.5) {
                // AA boundary between inner and ring.
                const double t = rInner + 0.5 - dist; // 0..1, 1 = inside
                Color blended = {
                    static_cast<BYTE>(ring.r * (1 - t) + inner.r * t),
                    static_cast<BYTE>(ring.g * (1 - t) + inner.g * t),
                    static_cast<BYTE>(ring.b * (1 - t) + inner.b * t),
                    static_cast<BYTE>(ring.a * (1 - t) + inner.a * t),
                };
                BlendPixel(px, blended);
            } else if (dist <= rOuter - 0.5) {
                BlendPixel(px, ring);
            } else if (dist <= rOuter + 0.5) {
                // AA outer edge.
                const double t = rOuter + 0.5 - dist; // 0..1
                Color edge = ring;
                edge.a = static_cast<BYTE>(ring.a * t);
                BlendPixel(px, edge);
            }
            // else: leave transparent
        }
    }
}

} // namespace

HICON CreateTrayIcon(TrayIconStyle style, int sizePx) {
    if (sizePx < 8) sizePx = 16;

    BYTE* pixels = nullptr;
    HBITMAP color = CreateArgbDib(sizePx, &pixels);
    if (!color || !pixels) {
        if (color) DeleteObject(color);
        return nullptr;
    }

    // All zeros = fully transparent background.
    std::memset(pixels, 0, static_cast<size_t>(sizePx) * sizePx * 4);

    // Render the icon as a disk-activity LED:
    //   - Idle:   dim hollow ring ("off"). Easy to ignore at a glance.
    //   - Active: bright amber filled disc with a darker rim ("lit"). Pops
    //             against both light and dark taskbars and reads as "the
    //             drive light just came on" rather than "subtle color shift".
    const double rOuter = sizePx / 2.0 - 0.5;          // outermost circle
    const double ringThickness = std::max(1.5, sizePx / 8.0);
    const double rInner = rOuter - ringThickness;

    Color inner{}, ring{};
    if (style == TrayIconStyle::Active) {
        inner = { 255, 170,  20, 255 };  // bright amber fill
        ring  = { 180,  90,   0, 255 };  // darker amber rim
    } else {
        inner = {   0,   0,   0,   0 };  // fully transparent center
        ring  = { 150, 150, 155, 200 };  // dim translucent gray ring
    }
    DrawDisc(pixels, sizePx, rInner, rOuter, inner, ring);

    // Mask bitmap is required by CreateIconIndirect even for 32-bpp icons.
    // Initialize to zeros so transparency comes purely from the color bitmap's
    // alpha channel (CreateBitmap with NULL bits leaves contents undefined).
    const int maskStride = ((sizePx + 15) / 16) * 2; // word-aligned per row
    std::vector<BYTE> maskBits(static_cast<size_t>(maskStride) * sizePx, 0);
    HBITMAP mask = CreateBitmap(sizePx, sizePx, 1, 1, maskBits.data());

    ICONINFO ii{};
    ii.fIcon    = TRUE;
    ii.hbmColor = color;
    ii.hbmMask  = mask;
    HICON icon = CreateIconIndirect(&ii);

    DeleteObject(color);
    DeleteObject(mask);
    return icon;
}

} // namespace spindlr
