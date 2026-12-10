/* ermReader MuPDF backend interface.
 * SPDX-License-Identifier: AGPL-3.0-only
 * This interface is part of the combined ermReader application; see LICENSE.
 * ermReader backend/interface additions: Copyright (C) 2026 ermReader contributors.
 */
/* document_backend.h - thin MuPDF wrapper for ermReader.
 * SPDX-License-Identifier: AGPL-3.0-only
 * The backend exposes page geometry, rendering and document outline operations.
 */
#ifndef DOCUMENT_BACKEND_H
#define DOCUMENT_BACKEND_H
#include <stddef.h>
#include <stdint.h>
typedef struct db_doc db_doc;
typedef enum {
	DB_OPEN_OK = 0,
	DB_OPEN_INVALID_ARGUMENT,
	DB_OPEN_NOT_FOUND,
	DB_OPEN_NOT_READABLE,
	DB_OPEN_NOT_REGULAR,
	DB_OPEN_INVALID_DOCUMENT,
	DB_OPEN_PASSWORD_REQUIRED,
	DB_OPEN_NO_MEMORY,
	DB_OPEN_BACKEND_ERROR,
	DB_OPEN_IO_ERROR
} db_open_result;
typedef enum { DB_FMT_XRGB8888 = 0 } db_format;
typedef struct {
	char *title;
	int page, level;
} db_outline_item;
void db_configure(size_t store_bytes, int aa_bits);
/* Select a built-in reading family (serif, sans-serif, monospace) or a readable
 * external font file. May be changed at runtime; the active MuPDF context is updated. */
int db_configure_font(const char *font);
/* Cycle through the built-in reading families and apply to the live context. */
int db_cycle_reading_font(int direction);
const char *db_get_reading_font(void);
int db_configure_font_dir(const char *directory);
int db_scan_font_catalog(void);
void db_print_fonts(void);
db_open_result db_open(const char *path, db_doc **out, char *message, size_t message_size);
const char *db_error_message(db_doc *d);
int db_page_has_warnings(db_doc *d, int page);
int db_take_page_warning(db_doc *d, int page);
void db_close(db_doc *d);
int db_page_count(db_doc *d);
int db_is_reflowable(db_doc *d);
int db_reopen_for_font(db_doc *d, int *page, float width, float height, float em);
/* Apply a viewport/font layout to reflowable documents; preserves page location.
 * Returns the new page count, 0 for fixed-layout documents, or -1 on error. */
int db_layout(db_doc *d, int *page, float width, float height, float em);
int db_page_size(db_doc *d, int page, float *w, float *h);
int db_device_size(db_doc *d, int page, float scale, int *w, int *h);
int db_render(db_doc *d, int page, float scale, int night,
              int x, int y, int w, int h, db_format fmt, void *dst, int pitch);
#define DB_EXPORT_OK 0
#define DB_EXPORT_RENDER_FAILED -1
#define DB_EXPORT_WRITE_FAILED -2
/* Render `page` (0-based) fitted inside max_w x max_h and write it as a PNG.
 * The file is written atomically. Returns one of the DB_EXPORT_* codes; on
 * failure db_error_message() describes the problem. */
int db_export_image(db_doc *d, int page, int max_w, int max_h, const char *path);
int db_outline_load(db_doc *d, db_outline_item **items);
void db_outline_free(db_outline_item *items, int count);

/* A batch of UI text to render through MuPDF's HTML layout engine.
 * Coordinates and dimensions are logical screen pixels. */
typedef struct {
	const char *text;
	int x, y, max_width, line_height, font_size;
	unsigned char r, g, b;
} db_text_item;

/* Render a batch of UTF-8 UI labels into a transparent RGBA bitmap.
 * The caller owns *rgba and releases it with free(). */
int db_render_ui_text(db_doc *d, int width, int height,
	const db_text_item *items, int count, unsigned char **rgba, int *stride);
#endif
