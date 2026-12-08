#ifndef MUGREEN2_FONT_CATALOG_H
#define MUGREEN2_FONT_CATALOG_H
#include <stddef.h>
int mugreen2_font_catalog_scan(const char *directory);
size_t mugreen2_font_catalog_count(void);
const char *mugreen2_font_catalog_family(size_t index);
const char *mugreen2_font_catalog_path(size_t index);
int mugreen2_font_catalog_weight(size_t index);
int mugreen2_font_catalog_italic(size_t index);
int mugreen2_font_catalog_has_family(const char *name);
#endif
