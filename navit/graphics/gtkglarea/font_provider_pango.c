#include <cairo/cairo.h>
#include <gtk/gtk.h>
#include <math.h>

#include "navit/graphics.h"
#include <pango/pangocairo.h>

#include "color.h"
#include "font_provider.h"
#include "point.h"

struct pango_provider {
    PangoContext *context;
};

struct pango_font {
    char *family;
    int size;
    int flags;
};

static double color_channel(int value) {
    return value > 0 ? (double)value / 65535.0 : 0.0;
}

static void pango_font_destroy(struct graphics_font_priv *font) {
    struct pango_font *f = (struct pango_font *)font;
    if (!f)
        return;
    g_free(f->family);
    g_free(f);
}

static struct graphics_font_priv *pango_font_new(void *priv, struct graphics_font_methods *meth, char *font, int size,
                                                 int flags) {
    struct pango_font *f = g_new0(struct pango_font, 1);
    (void)priv;
    f->family = font && *font ? g_strdup(font) : g_strdup("sans-serif");
    f->size = size;
    f->flags = flags;
    meth->font_destroy = pango_font_destroy;
    return (struct graphics_font_priv *)f;
}

static PangoFontDescription *pango_font_description(struct pango_font *font, int scale) {
    PangoFontDescription *desc = pango_font_description_new();
    pango_font_description_set_family(desc, font->family);
    pango_font_description_set_size(desc, (int)(font->size / 64.0 * PANGO_SCALE));
    if (font->flags)
        pango_font_description_set_weight(desc, PANGO_WEIGHT_BOLD);
    (void)scale;
    return desc;
}

static PangoLayout *pango_create_layout(struct pango_provider *p, struct pango_font *font, const char *text,
                                        int scale) {
    PangoLayout *layout = pango_layout_new(p->context);
    PangoFontDescription *desc = pango_font_description(font, scale);
    pango_cairo_context_set_resolution(p->context, 300.0 * (scale > 0 ? scale : 1));
    pango_layout_set_font_description(layout, desc);
    pango_layout_set_text(layout, text, -1);
    pango_font_description_free(desc);
    return layout;
}

static void pango_get_text_bbox(void *priv, struct graphics_font_priv *font, char *text, int dx, int dy,
                                struct point *ret, int estimate) {
    struct pango_provider *p = priv;
    PangoLayout *layout = pango_create_layout(p, (struct pango_font *)font, text, 1);
    PangoRectangle ink;
    int i;

    (void)estimate;
    pango_layout_get_pixel_extents(layout, &ink, NULL);
    ret[0].x = ink.x;
    ret[0].y = ink.y;
    ret[1].x = ink.x;
    ret[1].y = ink.y + ink.height;
    ret[2].x = ink.x + ink.width;
    ret[2].y = ink.y + ink.height;
    ret[3].x = ink.x + ink.width;
    ret[3].y = ink.y;
    if (dy != 0 || dx != 0x10000) {
        for (i = 0; i < 4; i++) {
            struct point pt = ret[i];
            ret[i].x = (pt.x * dx - pt.y * dy) / 0x10000;
            ret[i].y = (pt.y * dx + pt.x * dy) / 0x10000;
        }
    }
    g_object_unref(layout);
}

static unsigned char *pango_copy_pixels(cairo_surface_t *surface, int w, int h, int *stride_out) {
    unsigned char *src = cairo_image_surface_get_data(surface);
    int src_stride = cairo_image_surface_get_stride(surface);
    int stride = w * 4;
    unsigned char *data = g_malloc((gsize)stride * h);

    cairo_surface_flush(surface);
    for (int y = 0; y < h; y++) {
        unsigned char *d = data + y * stride;
        unsigned char *s = src + y * src_stride;
        for (int x = 0; x < w; x++, s += 4, d += 4) {
            unsigned int a = s[3];
            if (a) {
                d[0] = (unsigned char)(s[2] * 255 / a);
                d[1] = (unsigned char)(s[1] * 255 / a);
                d[2] = (unsigned char)(s[0] * 255 / a);
                d[3] = (unsigned char)a;
            } else {
                d[0] = d[1] = d[2] = d[3] = 0;
            }
        }
    }
    *stride_out = stride;
    return data;
}

static void pango_rotate_point(int x, int y, double cos_a, double sin_a, double *rx, double *ry) {
    *rx = (double)x * cos_a - (double)y * sin_a;
    *ry = (double)y * cos_a + (double)x * sin_a;
}

static struct font_layout *pango_layout_render(void *priv, struct graphics_font_priv *font, char *text, int dx, int dy,
                                               int scale, struct color *fg, struct color *bg) {
    struct pango_provider *p = priv;
    struct font_layout *layout = g_new0(struct font_layout, 1);
    PangoLayout *pl;
    PangoRectangle ink;
    cairo_surface_t *surface;
    cairo_t *cr;
    cairo_matrix_t matrix;
    double cos_a = dx / 65536.0, sin_a = dy / 65536.0;
    double rx[4], ry[4], minx, maxx, miny, maxy;
    int sc = scale > 0 ? scale : 1;
    int halo = bg ? sc : 0;
    int pad = halo + 1;
    int sx, sy, ex, ey, w, h, stride;

    pl = pango_create_layout(p, (struct pango_font *)font, text, sc);
    pango_layout_get_pixel_extents(pl, &ink, NULL);
    if (ink.width <= 0 || ink.height <= 0) {
        g_object_unref(pl);
        return layout;
    }
    pango_rotate_point(ink.x - pad, ink.y - pad, cos_a, sin_a, &rx[0], &ry[0]);
    pango_rotate_point(ink.x + ink.width + pad, ink.y - pad, cos_a, sin_a, &rx[1], &ry[1]);
    pango_rotate_point(ink.x - pad, ink.y + ink.height + pad, cos_a, sin_a, &rx[2], &ry[2]);
    pango_rotate_point(ink.x + ink.width + pad, ink.y + ink.height + pad, cos_a, sin_a, &rx[3], &ry[3]);
    minx = maxx = rx[0];
    miny = maxy = ry[0];
    for (int i = 1; i < 4; i++) {
        if (rx[i] < minx)
            minx = rx[i];
        if (rx[i] > maxx)
            maxx = rx[i];
        if (ry[i] < miny)
            miny = ry[i];
        if (ry[i] > maxy)
            maxy = ry[i];
    }
    sx = (int)floor(minx);
    sy = (int)floor(miny);
    ex = (int)ceil(maxx);
    ey = (int)ceil(maxy);
    w = ex - sx;
    h = ey - sy;
    if (w <= 0 || h <= 0) {
        g_object_unref(pl);
        return layout;
    }

    surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cr = cairo_create(surface);
    pango_cairo_update_layout(cr, pl);
    cairo_translate(cr, -sx, -sy);
    cairo_matrix_init(&matrix, cos_a, sin_a, -sin_a, cos_a, 0, 0);
    cairo_transform(cr, &matrix);
    if (bg) {
        pango_cairo_layout_path(cr, pl);
        cairo_set_source_rgba(cr, color_channel(bg->r), color_channel(bg->g), color_channel(bg->b),
                              color_channel(bg->a));
        cairo_set_line_width(cr, 2.0 * halo);
        cairo_stroke(cr);
    }
    cairo_set_source_rgba(cr, color_channel(fg->r), color_channel(fg->g), color_channel(fg->b), color_channel(fg->a));
    pango_cairo_show_layout(cr, pl);
    cairo_destroy(cr);

    layout->items = g_new0(struct font_bitmap, 1);
    layout->items[0].x = sx / (float)sc;
    layout->items[0].y = sy / (float)sc;
    layout->items[0].quad_w = (float)w / sc;
    layout->items[0].quad_h = (float)h / sc;
    layout->items[0].w = w;
    layout->items[0].h = h;
    layout->items[0].data = pango_copy_pixels(surface, w, h, &stride);
    layout->items[0].stride = stride;
    layout->count = 1;

    cairo_surface_destroy(surface);
    g_object_unref(pl);
    return layout;
}

static void pango_layout_destroy(void *priv, struct font_layout *layout) {
    (void)priv;
    if (!layout)
        return;
    for (int i = 0; i < layout->count; i++)
        g_free(layout->items[i].data);
    g_free(layout->items);
    g_free(layout);
}

static void pango_destroy(void *priv) {
    struct pango_provider *p = priv;
    if (!p)
        return;
    if (p->context)
        g_object_unref(p->context);
    g_free(p);
}

struct font_provider *font_provider_pango_new(void) {
    PangoFontMap *fontmap = pango_cairo_font_map_get_default();
    struct pango_provider *priv;
    struct font_provider *provider;
    if (!fontmap)
        return NULL;
    priv = g_new0(struct pango_provider, 1);
    priv->context = pango_font_map_create_context(fontmap);
    if (!priv->context) {
        g_free(priv);
        return NULL;
    }
    provider = g_new0(struct font_provider, 1);
    provider->priv = priv;
    provider->font_new = pango_font_new;
    provider->get_text_bbox = pango_get_text_bbox;
    provider->layout = pango_layout_render;
    provider->layout_destroy = pango_layout_destroy;
    provider->destroy = pango_destroy;
    return provider;
}
