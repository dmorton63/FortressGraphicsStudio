#ifndef GFX_H
#define GFX_H

#include <stdint.h>

#define GFX_MAX_W 1920
#define GFX_MAX_H 1200

struct rect {
    int x;
    int y;
    int w;
    int h;
};

static inline uint32_t rgb(uint8_t r, uint8_t g, uint8_t b)
{
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

static inline int rect_contains(struct rect r, int x, int y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

uint32_t shade(uint32_t color, int numerator, int denominator);
uint32_t blend(uint32_t a, uint32_t b, int amount_of_b_256);

void gfx_init(void *framebuffer, uint32_t width, uint32_t height, uint64_t pitch);
int gfx_width(void);
int gfx_height(void);

void gfx_set_clip(struct rect r);
void gfx_reset_clip(void);

void gfx_clear(uint32_t color);
void gfx_pixel(int x, int y, uint32_t color);
void gfx_hline(int x0, int x1, int y, uint32_t color);
void gfx_line(int x0, int y0, int x1, int y1, uint32_t color);
void gfx_fill_rect(int x, int y, int w, int h, uint32_t color);
void gfx_rect(int x, int y, int w, int h, uint32_t color);
void gfx_vgradient(struct rect r, uint32_t top, uint32_t bottom);
void gfx_fill_quad(const int points[4][2], uint32_t color);

#define GFX_FONT_W 8
#define GFX_FONT_H 8

int gfx_text(int x, int y, const char *text, uint32_t color);
int gfx_text_scaled(int x, int y, const char *text, uint32_t color, int scale);
int gfx_text_width(const char *text);

void gfx_present(void);

#endif
