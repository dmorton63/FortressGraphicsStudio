#include "gfx.h"
#include "font8x8.h"
#include "util.h"

#define GFX_MAX_W 1920
#define GFX_MAX_H 1200

static uint32_t back_buffer[GFX_MAX_W * GFX_MAX_H];
static uint32_t *front_buffer;
static int screen_w;
static int screen_h;
static uint64_t front_pitch_pixels;
static struct rect clip;

uint32_t shade(uint32_t color, int numerator, int denominator)
{
    int r = (int)((color >> 16) & 0xff) * numerator / denominator;
    int g = (int)((color >> 8) & 0xff) * numerator / denominator;
    int b = (int)(color & 0xff) * numerator / denominator;
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    return rgb((uint8_t)r, (uint8_t)g, (uint8_t)b);
}

uint32_t blend(uint32_t a, uint32_t b, int amount_of_b_256)
{
    int inv = 256 - amount_of_b_256;
    int r = ((int)((a >> 16) & 0xff) * inv + (int)((b >> 16) & 0xff) * amount_of_b_256) >> 8;
    int g = ((int)((a >> 8) & 0xff) * inv + (int)((b >> 8) & 0xff) * amount_of_b_256) >> 8;
    int bl = ((int)(a & 0xff) * inv + (int)(b & 0xff) * amount_of_b_256) >> 8;
    return rgb((uint8_t)r, (uint8_t)g, (uint8_t)bl);
}

void gfx_init(void *framebuffer, uint32_t width, uint32_t height, uint64_t pitch)
{
    front_buffer = framebuffer;
    screen_w = width > GFX_MAX_W ? GFX_MAX_W : (int)width;
    screen_h = height > GFX_MAX_H ? GFX_MAX_H : (int)height;
    front_pitch_pixels = pitch / 4;
    gfx_reset_clip();
}

int gfx_width(void) { return screen_w; }
int gfx_height(void) { return screen_h; }

void gfx_reset_clip(void)
{
    clip.x = 0;
    clip.y = 0;
    clip.w = screen_w;
    clip.h = screen_h;
}

void gfx_set_clip(struct rect r)
{
    int x0 = r.x < 0 ? 0 : r.x;
    int y0 = r.y < 0 ? 0 : r.y;
    int x1 = r.x + r.w > screen_w ? screen_w : r.x + r.w;
    int y1 = r.y + r.h > screen_h ? screen_h : r.y + r.h;
    clip.x = x0;
    clip.y = y0;
    clip.w = x1 > x0 ? x1 - x0 : 0;
    clip.h = y1 > y0 ? y1 - y0 : 0;
}

void gfx_clear(uint32_t color)
{
    uint64_t count = (uint64_t)screen_w * (uint64_t)screen_h;
    void *dest = back_buffer;
    __asm__ volatile("rep stosl"
                     : "+D"(dest), "+c"(count)
                     : "a"(color)
                     : "memory");
}

void gfx_pixel(int x, int y, uint32_t color)
{
    if (x < clip.x || y < clip.y || x >= clip.x + clip.w || y >= clip.y + clip.h) {
        return;
    }
    back_buffer[y * screen_w + x] = color;
}

void gfx_hline(int x0, int x1, int y, uint32_t color)
{
    if (y < clip.y || y >= clip.y + clip.h) return;
    if (x0 > x1) {
        int t = x0;
        x0 = x1;
        x1 = t;
    }
    if (x0 < clip.x) x0 = clip.x;
    if (x1 > clip.x + clip.w - 1) x1 = clip.x + clip.w - 1;
    if (x0 > x1) return;

    uint64_t count = (uint64_t)(x1 - x0 + 1);
    void *dest = &back_buffer[y * screen_w + x0];
    __asm__ volatile("rep stosl"
                     : "+D"(dest), "+c"(count)
                     : "a"(color)
                     : "memory");
}

void gfx_line(int x0, int y0, int x1, int y1, uint32_t color)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int err = dx - dy;

    /* Projected lines can be far off-screen; bound the walk. */
    if (dx > 8192 || dy > 8192) return;

    for (;;) {
        gfx_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 > -dy) {
            err -= dy;
            x0 += sx;
        }
        if (e2 < dx) {
            err += dx;
            y0 += sy;
        }
    }
}

void gfx_fill_rect(int x, int y, int w, int h, uint32_t color)
{
    for (int row = y; row < y + h; row++) {
        gfx_hline(x, x + w - 1, row, color);
    }
}

void gfx_rect(int x, int y, int w, int h, uint32_t color)
{
    if (w <= 0 || h <= 0) return;
    gfx_hline(x, x + w - 1, y, color);
    gfx_hline(x, x + w - 1, y + h - 1, color);
    for (int row = y + 1; row < y + h - 1; row++) {
        gfx_pixel(x, row, color);
        gfx_pixel(x + w - 1, row, color);
    }
}

void gfx_vgradient(struct rect r, uint32_t top, uint32_t bottom)
{
    for (int row = 0; row < r.h; row++) {
        int amount = r.h > 1 ? row * 256 / (r.h - 1) : 0;
        gfx_hline(r.x, r.x + r.w - 1, r.y + row, blend(top, bottom, amount));
    }
}

void gfx_fill_quad(const int points[4][2], uint32_t color)
{
    int min_y = points[0][1];
    int max_y = points[0][1];
    for (int i = 1; i < 4; i++) {
        if (points[i][1] < min_y) min_y = points[i][1];
        if (points[i][1] > max_y) max_y = points[i][1];
    }
    if (min_y < clip.y) min_y = clip.y;
    if (max_y > clip.y + clip.h - 1) max_y = clip.y + clip.h - 1;

    for (int y = min_y; y <= max_y; y++) {
        int left = 0x7fffffff;
        int right = -0x7fffffff;
        for (int i = 0; i < 4; i++) {
            int j = (i + 1) & 3;
            int y1 = points[i][1];
            int y2 = points[j][1];
            if (y1 == y2) continue;
            if ((y >= y1 && y < y2) || (y >= y2 && y < y1)) {
                int x = points[i][0] +
                        (int)((int64_t)(y - y1) * (points[j][0] - points[i][0]) / (y2 - y1));
                if (x < left) left = x;
                if (x > right) right = x;
            }
        }
        if (left <= right) gfx_hline(left, right, y, color);
    }
}

static void draw_glyph(int x, int y, unsigned char ch, uint32_t color, int scale)
{
    if (ch > 127) ch = '?';
    const unsigned char *glyph = font8x8_basic[ch];
    for (int row = 0; row < 8; row++) {
        unsigned char bits = glyph[row];
        if (bits == 0) continue;
        for (int col = 0; col < 8; col++) {
            if ((bits & (1u << col)) == 0) continue;
            if (scale == 1) {
                gfx_pixel(x + col, y + row, color);
            } else {
                gfx_fill_rect(x + col * scale, y + row * scale, scale, scale, color);
            }
        }
    }
}

int gfx_text_scaled(int x, int y, const char *text, uint32_t color, int scale)
{
    for (; *text != '\0'; text++) {
        draw_glyph(x, y, (unsigned char)*text, color, scale);
        x += GFX_FONT_W * scale;
    }
    return x;
}

int gfx_text(int x, int y, const char *text, uint32_t color)
{
    return gfx_text_scaled(x, y, text, color, 1);
}

int gfx_text_width(const char *text)
{
    return (int)k_strlen(text) * GFX_FONT_W;
}

void gfx_present(void)
{
    for (int y = 0; y < screen_h; y++) {
        memcpy(&front_buffer[(uint64_t)y * front_pitch_pixels],
               &back_buffer[y * screen_w],
               (size_t)screen_w * sizeof(uint32_t));
    }
}
