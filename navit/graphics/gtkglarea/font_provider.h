#ifndef NAVIT_GTKGL_FONT_PROVIDER_H
#define NAVIT_GTKGL_FONT_PROVIDER_H

struct color;
struct graphics_font_methods;
struct graphics_font_priv;
struct point;

struct font_bitmap {
    float x;
    float y;
    float quad_w;
    float quad_h;
    int w;
    int h;
    int stride;
    unsigned char *data;
};

struct font_layout {
    int count;
    struct font_bitmap *items;
};

struct font_provider {
    void *priv;
    struct graphics_font_priv *(*font_new)(void *priv, struct graphics_font_methods *meth, char *font, int size,
                                           int flags);
    void (*get_text_bbox)(void *priv, struct graphics_font_priv *font, char *text, int dx, int dy, struct point *ret,
                          int estimate);
    struct font_layout *(*layout)(void *priv, struct graphics_font_priv *font, char *text, int dx, int dy, int scale,
                                  struct color *fg, struct color *bg);
    void (*layout_destroy)(void *priv, struct font_layout *layout);
    void (*destroy)(void *priv);
};

struct font_provider *font_provider_freetype_new(void);
struct font_provider *font_provider_pango_new(void);

#endif
