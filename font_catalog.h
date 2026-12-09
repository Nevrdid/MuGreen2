#ifndef ERMREADER_FONT_CATALOG_H
#define ERMREADER_FONT_CATALOG_H
#include <stddef.h>
int ermreader_font_catalog_scan(const char *directory);
size_t ermreader_font_catalog_count(void);
const char *ermreader_font_catalog_family(size_t index);
const char *ermreader_font_catalog_path(size_t index);
int ermreader_font_catalog_weight(size_t index);
int ermreader_font_catalog_italic(size_t index);
int ermreader_font_catalog_has_family(const char *name);
#endif
