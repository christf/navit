#include <glib.h>
#include <string.h>

#include "color.h"
#include "debug.h"
#include "font_freetype.h"
#include "font_provider.h"
#include "plugin.h"
#include "point.h"

struct freetype_provider {
    struct font_freetype_methods methods;
};

static struct graphics_font_priv *freetype_font_new(void *priv, struct graphics_font_methods *meth, char *font,
                                                    int size, int flags) {
    struct freetype_provider *p = priv;
    return (struct graphics_font_priv *)p->methods.font_new(NULL, meth, font, size, flags);
}

static void freetype_get_text_bbox(void *priv, struct graphics_font_priv *font, char *text, int dx, int dy,
                                   struct point *ret, int estimate) {
    struct freetype_provider *p = priv;
    p->methods.get_text_bbox(NULL, (struct font_freetype_font *)font, text, dx, dy, ret, estimate);
}

static void bgra_to_rgba(unsigned char *data, int w, int h, int stride) {
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            unsigned char *px = data + (gsize)y * stride + x * 4;
            unsigned char tmp = px[0];
            px[0] = px[2];
            px[2] = tmp;
        }
    }
}

static void freetype_bitmap(struct font_layout *layout, int *count, float x, float y, float quad_w, float quad_h, int w,
                            int h, int stride, unsigned char *data) {
    struct font_bitmap *item = &layout->items[(*count)++];
    item->x = x;
    item->y = y;
    item->quad_w = quad_w;
    item->quad_h = quad_h;
    item->w = w;
    item->h = h;
    item->stride = stride;
    item->data = data;
}

static struct font_layout *freetype_layout(void *priv, struct graphics_font_priv *font, char *text, int dx, int dy,
                                           int scale, struct color *fg, struct color *bg) {
    struct freetype_provider *p = priv;
    struct font_freetype_text *t;
    struct font_layout *layout;
    struct color transparent = {0x0000, 0x0000, 0x0000, 0x0000};
    struct color black = *fg;
    struct color white = bg ? *bg : (struct color){0xffff, 0xffff, 0xffff, 0xffff};
    int i, sc = scale > 0 ? scale : 1;
    float fsc = sc;
    int count = 0;
    int pen_x = 0, pen_y = 0;

    if (bg) {
        if (COLOR_IS_WHITE(black) && COLOR_IS_BLACK(white)) {
            black = (struct color){65535, 65535, 65535, 65535};
            white = (struct color){0, 0, 0, 65535};
        } else if (COLOR_IS_BLACK(black) && COLOR_IS_WHITE(white)) {
            white = (struct color){65535, 65535, 65535, 65535};
            black = (struct color){0, 0, 0, 65535};
        }
    } else {
        white = transparent;
    }

    t = p->methods.text_new(text, (struct font_freetype_font *)font, dx * sc, dy * sc);
    layout = g_new0(struct font_layout, 1);
    if (!t)
        return layout;
    layout->items = g_new0(struct font_bitmap, t->glyph_count * 2);

    for (i = 0; i < t->glyph_count; i++) {
        struct font_freetype_glyph *g = t->glyph[i];
        if (g->w && g->h && bg) {
            int w = g->w + 2 * sc;
            int h = g->h + 2 * sc;
            int stride = w * 4;
            unsigned char *data = g_malloc(stride * h);
            p->methods.get_shadow(g, data, stride, &white, &transparent, sc);
            bgra_to_rgba(data, w, h, stride);
            freetype_bitmap(layout, &count, (float)(pen_x >> 6) + (float)g->x / (fsc * 64.0f) - 1.0f,
                            (float)(pen_y >> 6) + (float)g->y / (fsc * 64.0f) - 1.0f, (float)w / fsc, (float)h / fsc, w,
                            h, stride, data);
        }
        pen_x += g->dx / sc;
        pen_y += g->dy / sc;
    }

    pen_x = pen_y = 0;
    for (i = 0; i < t->glyph_count; i++) {
        struct font_freetype_glyph *g = t->glyph[i];
        if (g->w && g->h) {
            int stride = g->w * 4;
            unsigned char *data = g_malloc(stride * g->h);
            p->methods.get_glyph(g, data, stride, &black, bg ? &white : &transparent, &transparent);
            bgra_to_rgba(data, g->w, g->h, stride);
            freetype_bitmap(layout, &count, (float)(pen_x >> 6) + (float)g->x / (fsc * 64.0f),
                            (float)(pen_y >> 6) + (float)g->y / (fsc * 64.0f), (float)g->w / fsc, (float)g->h / fsc,
                            g->w, g->h, stride, data);
        }
        pen_x += g->dx / sc;
        pen_y += g->dy / sc;
    }

    p->methods.text_destroy(t);
    layout->count = count;
    return layout;
}

static void freetype_layout_destroy(void *priv, struct font_layout *layout) {
    (void)priv;
    if (!layout)
        return;
    for (int i = 0; i < layout->count; i++)
        g_free(layout->items[i].data);
    g_free(layout->items);
    g_free(layout);
}

static void freetype_destroy(void *priv) {
    g_free(priv);
}

struct font_provider *font_provider_freetype_new(void) {
    struct font_priv *(*font_new)(void *meth);
    struct freetype_provider *priv;
    struct font_provider *provider;

    font_new = plugin_get_category_font("freetype");
    if (!font_new)
        return NULL;
    priv = g_new0(struct freetype_provider, 1);
    font_new(&priv->methods);
    if (!priv->methods.font_new || !priv->methods.get_text_bbox || !priv->methods.text_new
        || !priv->methods.text_destroy || !priv->methods.get_glyph || !priv->methods.get_shadow) {
        g_free(priv);
        return NULL;
    }
    provider = g_new0(struct font_provider, 1);
    provider->priv = priv;
    provider->font_new = freetype_font_new;
    provider->get_text_bbox = freetype_get_text_bbox;
    provider->layout = freetype_layout;
    provider->layout_destroy = freetype_layout_destroy;
    provider->destroy = freetype_destroy;
    return provider;
}
