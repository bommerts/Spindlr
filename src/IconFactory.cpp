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

// Anti-aliased filled circle with a 1px darker border.
void DrawCircle(BYTE* pixels, int sizePx, Color fill, Color border) {
    const double cx = (sizePx - 1) / 2.0;
    const double cy = (sizePx - 1) / 2.0;
    const double r  = sizePx / 2.0 - 1.0;
    const double rBorder = r;
    const double rFill   = r - 1.0;

    for (int y = 0; y < sizePx; ++y) {
        for (int x = 0; x < sizePx; ++x) {
            const double dx = x - cx;
            const double dy = y - cy;
            const double dist = std::sqrt(dx * dx + dy * dy);
            BYTE* px = pixels + (y * sizePx + x) * 4;

            if (dist <= rFill - 0.5) {
                BlendPixel(px, fill);
            } else if (dist <= rFill + 0.5) {
                // AA edge between fill and border.
                const double t = rFill + 0.5 - dist; // 0..1
                Color blended = {
                    static_cast<BYTE>(border.r * (1 - t) + fill.r * t),
                    static_cast<BYTE>(border.g * (1 - t) + fill.g * t),
                    static_cast<BYTE>(border.b * (1 - t) + fill.b * t),
                    255,
                };
                BlendPixel(px, blended);
            } else if (dist <= rBorder - 0.5) {
                BlendPixel(px, border);
            } else if (dist <= rBorder + 0.5) {
                // AA outer edge.
                const double t = rBorder + 0.5 - dist; // 0..1
                Color edge = border;
                edge.a = static_cast<BYTE>(border.a * t);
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

    Color fill, border;
    if (style == TrayIconStyle::Active) {
        fill   = { 60, 140, 240, 255 }; // bright blue
        border = { 20,  80, 180, 255 };
    } else {
        fill   = { 130, 130, 135, 255 }; // muted gray
        border = {  80,  80,  85, 255 };
    }
    DrawCircle(pixels, sizePx, fill, border);

    // Mask bitmap is required by CreateIconIndirect even for 32-bpp icons.
    HBITMAP mask = CreateBitmap(sizePx, sizePx, 1, 1, nullptr);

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
