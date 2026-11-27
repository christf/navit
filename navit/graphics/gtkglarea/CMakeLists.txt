list(APPEND graphics_gtkglarea_LIBS ${GTK4_LIBRARIES} PkgConfig::EPoxy)
module_add_library(graphics_gtkglarea graphics_gtkglarea.c font_provider_freetype.c font_provider_pango.c)
target_include_directories(graphics_gtkglarea PRIVATE ${GTK4_INCLUDE_DIRS})
target_link_directories(graphics_gtkglarea PRIVATE ${GTK4_LIBRARY_DIRS})
