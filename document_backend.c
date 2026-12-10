/* ermReader MuPDF document backend.
 * SPDX-License-Identifier: AGPL-3.0-only
 * This backend is part of the combined ermReader application; see LICENSE.
 * ermReader backend/interface additions: Copyright (C) 2026 ermReader contributors.
 */
/* document_backend.c - see document_backend.h. */
#define _XOPEN_SOURCE 700
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <strings.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>
#include <mupdf/fitz.h>
#include "document_backend.h"
#include "font_catalog.h"
#include "ermreader.h"

#define DB_DISPLAY_LIST_CACHE_SIZE 2

struct db_doc {
	fz_context	*ctx;
	fz_document	*doc;
	int		page_count;
	int		reflowable;
	char		last_error[256];
	unsigned char	*page_errors;
	unsigned char	*page_warning_reported;
	fz_rect		*page_bounds;
	unsigned char	*page_bounds_valid;
	/* A two-page LRU keeps both sides of a spread reusable. The active
	 * pointer aliases one cache entry and owns no separate reference. */
	fz_display_list	*list;
	int		list_page;
	fz_display_list	*list_cache[DB_DISPLAY_LIST_CACHE_SIZE];
	int		list_cache_page[DB_DISPLAY_LIST_CACHE_SIZE];
	unsigned long long list_cache_used[DB_DISPLAY_LIST_CACHE_SIZE];
	unsigned long long list_cache_clock;
	fz_rect		bounds;		/* page bounds (may not start at 0,0) */
};

static fz_context *g_ctx;
static fz_context *g_ui_ctx;
static int   g_refs;
static size_t g_store = 32u << 20;
static int   g_aa = 8;
static char *g_reading_font;
static char *g_font_dir;
static int g_font_catalog_scanned;

static void load_user_css(fz_context *ctx);

static int scan_font_catalog(void)
{
    int result = ermreader_font_catalog_scan(g_font_dir);
    if (result == 0)
        g_font_catalog_scanned = 1;
    return result;
}

static const char *builtin_css_family(const char *font)
{
    if (!font) return NULL;
    if (!strcmp(font, "serif") || !strcasecmp(font, "Charis SIL")) return "serif";
    if (!strcmp(font, "sans-serif") || !strcasecmp(font, "Helvetica")) return "sans-serif";
    if (!strcmp(font, "monospace") || !strcasecmp(font, "Courier")) return "monospace";
    return NULL;
}
int db_configure_font_dir(const char *directory)
{
    const char *chosen = directory, *env = getenv("ERMREADER_FONT_DIR");
    char fallback[4096];
    struct stat st;

    if (!chosen || !*chosen) {
        if (env && *env)
            chosen = env;
        else {
            const char *data = ErmReader_GetDataDirectory();
            if (!data) {
                free(g_font_dir);
                g_font_dir = NULL;
                g_font_catalog_scanned = 0;
                return 0;
            }
            if (snprintf(fallback, sizeof(fallback), "%s/fonts", data)
                >= (int)sizeof(fallback))
                return -1;
            chosen = fallback;
            if (mkdir(chosen, 0700) && errno != EEXIST) {
                fprintf(stderr, "ermReader: warning: cannot create default font directory '%s': %s\n",
                    chosen, strerror(errno));
                free(g_font_dir);
                g_font_dir = NULL;
                g_font_catalog_scanned = 0;
                return 0;
            }
        }
    }
    if (stat(chosen, &st) || !S_ISDIR(st.st_mode) || access(chosen, R_OK | X_OK))
        return -1;
    {
        char *resolved = realpath(chosen, NULL);
        if (!resolved)
            return -1;
        if (!g_font_dir || strcmp(g_font_dir, resolved))
            g_font_catalog_scanned = 0;
        free(g_font_dir);
        g_font_dir = resolved;
    }
    return 0;
}

int db_scan_font_catalog(void)
{
    return scan_font_catalog();
}
void db_print_fonts(void)
{
    size_t i, j;
    puts("Built-in reading fonts:");
    puts("  serif       Charis SIL (SIL International)");
    puts("  sans-serif  Helvetica (Base-14; URW Nimbus Sans equivalent)");
    puts("  monospace   Courier (Base-14; URW Nimbus Mono PS equivalent)");
    puts("");
    puts("External font families:");
    for (i = 0; i < ermreader_font_catalog_count(); i++) {
        const char *family = ermreader_font_catalog_family(i);
        int seen = 0, styles[4] = {0,0,0,0};
        for (j = 0; j < i; j++)
            if (!strcasecmp(ermreader_font_catalog_family(j), family)) { seen = 1; break; }
        if (seen) continue;
        for (j = 0; j < ermreader_font_catalog_count(); j++) {
            int bold, italic;
            if (strcasecmp(ermreader_font_catalog_family(j), family)) continue;
            bold = ermreader_font_catalog_weight(j) >= 600;
            italic = ermreader_font_catalog_italic(j);
            styles[(bold ? 1 : 0) + (italic ? 2 : 0)] = 1;
        }
        printf("  %s\n    Styles:", family);
        if (styles[0]) printf(" Regular");
        if (styles[1]) printf("%sBold", styles[0] ? "," : " ");
        if (styles[2]) printf("%sItalic", (styles[0] || styles[1]) ? "," : " ");
        if (styles[3]) printf("%sBold Italic", (styles[0] || styles[1] || styles[2]) ? "," : " ");
        putchar('\n');
    }
    if (!ermreader_font_catalog_count()) puts("  (none found)");
    puts("");
    puts("Select a built-in alias or family name with -font=<name>.");
    puts("A specific file can also be selected with -font=/path/to/font.ttf");
    if (g_font_dir) printf("Font directory: %s\n", g_font_dir);
    else puts("Font directory: unavailable; built-in fonts remain available");
}

int db_configure_font(const char *font)
{
    char *copy = NULL;

    if (font && *font) {
        struct stat st;
        if (builtin_css_family(font)) {
            copy = strdup(font);
        } else {
            copy = realpath(font, NULL);
            if (copy) {
                if (stat(copy, &st) || !S_ISREG(st.st_mode) || access(copy, R_OK)) {
                    free(copy);
                    return -1;
                }
            } else {
                if (!g_font_dir && db_configure_font_dir(NULL))
                    return -1;
                if ((!g_font_catalog_scanned && scan_font_catalog())
                    || !ermreader_font_catalog_has_family(font))
                    return -1;
                copy = strdup(font);
            }
        }
        if (!copy)
            return -1;
    }
    free(g_reading_font);
    g_reading_font = copy;
    /* The live context uses the same stylesheet path as initial setup. */
    if (g_ctx)
        load_user_css(g_ctx);
    return 0;
}

const char *db_get_reading_font(void)
{
	return g_reading_font;
}

int db_cycle_reading_font(int direction)
{
	static const char *builtins[] = { "serif", "sans-serif", "monospace" };
	const char **families;
	size_t count = 3, i, j;
	int current = 0;
	if (!g_font_catalog_scanned) {
        if (!g_font_dir)
            (void)db_configure_font_dir(NULL);
        if (g_font_dir && scan_font_catalog())
            return -1;
        g_font_catalog_scanned = 1;
    }
	families = malloc((ermreader_font_catalog_count() + 3) * sizeof(*families));
	if (!families)
		return -1;
	for (i = 0; i < 3; i++)
		families[i] = builtins[i];
	for (i = 0; i < ermreader_font_catalog_count(); i++) {
		const char *name = ermreader_font_catalog_family(i);
		for (j = 0; j < count; j++)
			if (!strcasecmp(name, families[j]))
				break;
		if (j == count)
			families[count++] = name;
	}
	if (g_reading_font) {
		for (i = 0; i < count; i++)
			if (!strcasecmp(g_reading_font, families[i])) {
				current = (int)i;
				break;
			}
	}
	current = (current + (direction < 0 ? (int)count - 1 : 1)) % (int)count;
	i = (size_t)current;
	{
		int result = db_configure_font(families[i]);
		free(families);
		return result;
	}
}

/* Convert an absolute filesystem path to a file URI suitable for CSS. */
static char *font_file_uri(const char *path)
{
	static const char hex[] = "0123456789ABCDEF";
	size_t i, n = strlen(path), out = 0;
	char *uri = malloc(7 + n * 3 + 1);

	if (!uri)
		return NULL;
	memcpy(uri, "file://", 7);
	out = 7;
	for (i = 0; i < n; ++i)
	{
		unsigned char ch = (unsigned char)path[i];
		if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')
			|| (ch >= '0' && ch <= '9') || ch == '/' || ch == '-'
			|| ch == '_' || ch == '.' || ch == '~')
			uri[out++] = (char)ch;
		else
		{
			uri[out++] = '%';
			uri[out++] = hex[ch >> 4];
			uri[out++] = hex[ch & 15];
		}
	}
	uri[out] = 0;
	return uri;
}

/* Optional user CSS is combined with the selected reading font. The selected
 * family is appended with !important so it takes precedence over publication
 * styling; MuPDF still supplies glyph fallback for characters it lacks. */
static char *build_user_css(void)
{
	const char *path = getenv("ERMREADER_USER_CSS");
	FILE *file = NULL;
	long length = 0;
	char *user_css = NULL, *font_css = NULL, *combined = NULL, *uri = NULL;
	size_t font_len = 0, total = 0;

	if (path && *path)
	{
		file = fopen(path, "rb");
		if (!file)
			fprintf(stderr, "ermReader: cannot open user CSS '%s': %s\n", path, strerror(errno));
		else if (fseek(file, 0, SEEK_END) || (length = ftell(file)) < 0 || length > (1 << 20))
			fprintf(stderr, "ermReader: ignoring invalid or oversized user CSS '%s'\n", path);
		else
		{
			rewind(file);
			user_css = malloc((size_t)length + 1);
			if (user_css && fread(user_css, 1, (size_t)length, file) == (size_t)length)
				user_css[length] = 0;
			else
			{
				fprintf(stderr, "ermReader: cannot read user CSS '%s'\n", path);
				free(user_css);
				user_css = NULL;
				length = 0;
			}
		}
		if (file)
			fclose(file);
	}
	if (g_reading_font)
	{
		if (builtin_css_family(g_reading_font))
		{
			font_len = strlen(g_reading_font) + 64;
			font_css = malloc(font_len);
			if (font_css)
				snprintf(font_css, font_len,
					"\n* { font-family: \"%s\" !important; }\n", builtin_css_family(g_reading_font));
		}
        else
        {
            size_t fi, cap = 1024, used = 0;
            int found = 0;
            font_css = malloc(cap);
            if (font_css) font_css[0] = 0;
            for (fi = 0; font_css && fi < ermreader_font_catalog_count(); fi++) {
                char *face_uri;
                char rule[8192];
                int nr;
                if (strcasecmp(ermreader_font_catalog_family(fi), g_reading_font))
                    continue;
                face_uri = font_file_uri(ermreader_font_catalog_path(fi));
                if (!face_uri)
                    continue;
                /* Use an internal CSS family alias: font metadata must never be
                 * interpolated as CSS syntax. Multiple faces retain their styles. */
                nr = snprintf(rule, sizeof(rule),
                    "@font-face { font-family: \"ermReaderSelected\"; src: url(\"%s\"); font-weight: %d; font-style: %s; }\n",
                    face_uri, ermreader_font_catalog_weight(fi),
                    ermreader_font_catalog_italic(fi) ? "italic" : "normal");
                free(face_uri);
                if (nr <= 0 || (size_t)nr >= sizeof(rule))
                    continue;
                if (used + (size_t)nr + 96 > cap) {
                    size_t next = cap * 2 + (size_t)nr + 96;
                    char *grown = realloc(font_css, next);
                    if (!grown) { free(font_css); font_css = NULL; break; }
                    font_css = grown;
                    cap = next;
                }
                memcpy(font_css + used, rule, (size_t)nr);
                used += (size_t)nr;
                font_css[used] = 0;
                found = 1;
            }
            if (font_css && found) {
                const char *selection = "* { font-family: \"ermReaderSelected\" !important; }\n";
                size_t length = strlen(selection);
                if (used + length + 1 > cap) {
                    char *grown = realloc(font_css, used + length + 1);
                    if (grown) { font_css = grown; cap = used + length + 1; }
                    else { free(font_css); font_css = NULL; }
                }
                if (font_css) {
                    memcpy(font_css + used, selection, length + 1);
                    used += length;
                }
            } else if (font_css) {
                /* A direct file path is not present in the catalogue. */
                uri = font_file_uri(g_reading_font);
                if (uri) {
                    char rule[8192];
                    int nr = snprintf(rule, sizeof(rule),
                        "@font-face { font-family: \"ermReaderSelected\"; src: url(\"%s\"); font-weight: normal; font-style: normal; }\n"
                        "* { font-family: \"ermReaderSelected\" !important; }\n", uri);
                    if (nr > 0 && (size_t)nr < sizeof(rule)) {
                        if (used + (size_t)nr + 1 > cap) {
                            char *grown = realloc(font_css, used + (size_t)nr + 1);
                            if (grown) { font_css = grown; cap = used + (size_t)nr + 1; }
                            else { free(font_css); font_css = NULL; }
                        }
                        if (font_css) {
                            memcpy(font_css + used, rule, (size_t)nr + 1);
                            used += (size_t)nr;
                        }
                    }
                }
            }
        }
		if (!font_css)
			fprintf(stderr, "ermReader: could not construct selected font stylesheet\n");
	}
	if (user_css || font_css)
	{
		total = (user_css ? (size_t)length : 0) + (font_css ? strlen(font_css) : 0) + 2;
		combined = malloc(total);
		if (combined)
		{
			size_t used = 0;
			if (user_css)
			{
				memcpy(combined, user_css, (size_t)length);
				used = (size_t)length;
			}
			if (font_css)
			{
				if (used)
					combined[used++] = '\n';
				memcpy(combined + used, font_css, strlen(font_css));
				used += strlen(font_css);
			}
			combined[used] = 0;

		}
		else
			fprintf(stderr, "ermReader: out of memory combining user CSS and reading font\n");
	}
	free(user_css);
	free(font_css);
	free(uri);
	return combined;
}

static void load_user_css(fz_context *ctx)
{
	char *css = build_user_css();
	fz_try(ctx)
		fz_set_user_css(ctx, css);
	fz_catch(ctx)
		fprintf(stderr, "ermReader: cannot apply user/reading font CSS: %s\n", fz_caught_message(ctx));
	free(css);
}

void db_configure(size_t store_bytes, int aa_bits)
{
	if (store_bytes)
		g_store = store_bytes;
	if (aa_bits >= 0 && aa_bits <= 8)
		g_aa = aa_bits;
}

static fz_context *ctx_acquire(void)
{
	if (!g_ctx)
	{
		fz_context *c = fz_new_context(NULL, NULL, g_store);
		fz_context *ui;
		if (!c) return NULL;
		fz_try(c)
		{
			fz_register_document_handlers(c);
			fz_set_aa_level(c, g_aa);
			load_user_css(c);
		}
		fz_catch(c)
		{
			fz_drop_context(c);
			return NULL;
		}
		ui = fz_new_context(NULL, NULL, g_store);
		if (!ui) {
			fz_drop_context(c);
			return NULL;
		}
		fz_try(ui)
		{
			fz_register_document_handlers(ui);
			fz_set_aa_level(ui, g_aa);
		}
		fz_catch(ui)
		{
			fz_drop_context(ui);
			fz_drop_context(c);
			return NULL;
		}
		g_ctx = c;
		g_ui_ctx = ui;
	}
	g_refs++;
	return g_ctx;
}

static void ctx_release(void)
{
	if (--g_refs <= 0 && g_ctx)
	{
		fz_drop_context(g_ctx);
		g_ctx = NULL;
		if (g_ui_ctx) fz_drop_context(g_ui_ctx);
		g_ui_ctx = NULL;
		g_refs = 0;
	}
}

static int uri_hex_digit(unsigned char c)
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

static char *uri_to_path(const char *u)
{
	size_t n = strlen(u), i, o = 0;
	char *r = malloc(n + 1);
	if (!r)
		return NULL;
	if (!strncmp(u, "file://", 7))
		u += 7;
	else if (!strncmp(u, "file:", 5))
		u += 5;
	else {
		memcpy(r, u, n + 1);
		return r;
	}
	n = strlen(u);
	for (i = 0; i < n; i++) {
		if (u[i] == '%' && i + 2 < n) {
			int hi = uri_hex_digit((unsigned char)u[i + 1]);
			int lo = uri_hex_digit((unsigned char)u[i + 2]);
			if (hi >= 0 && lo >= 0) {
				int value = (hi << 4) | lo;
				if (value == 0) {
					free(r);
					return NULL;
				}
				r[o++] = (char)value;
				i += 2;
				continue;
			}
		}
		r[o++] = u[i];
	}
	r[o] = 0;
	return r;
}

static void copy_message(char *out, size_t size, const char *message)
{
	if (out && size)
		snprintf(out, size, "%s", message ? message : "unspecified error");
}

db_open_result db_open(const char *path, db_doc **out, char *message, size_t message_size)
{
	db_doc *d;
	char *p;
	fz_context *ctx;
	struct stat st;
	int saved_errno;
	int password_required = 0;
	int tracking_alloc_failed = 0;

	if (out)
		*out = NULL;
	if (message && message_size)
		message[0] = 0;
	if (!path || !out)
	{
		copy_message(message, message_size, "invalid document path");
		return DB_OPEN_INVALID_ARGUMENT;
	}
	p = uri_to_path(path);
	if (!p)
	{
		copy_message(message, message_size, "out of memory while resolving document path");
		return DB_OPEN_NO_MEMORY;
	}
	if (stat(p, &st))
	{
		saved_errno = errno;
		copy_message(message, message_size, strerror(saved_errno));
		free(p);
		if (saved_errno == ENOENT || saved_errno == ENOTDIR)
			return DB_OPEN_NOT_FOUND;
		if (saved_errno == EACCES || saved_errno == EPERM)
			return DB_OPEN_NOT_READABLE;
		return DB_OPEN_IO_ERROR;
	}
	if (!S_ISREG(st.st_mode))
	{
		copy_message(message, message_size, "path is not a regular file");
		free(p);
		return DB_OPEN_NOT_REGULAR;
	}
	if (access(p, R_OK))
	{
		saved_errno = errno;
		copy_message(message, message_size, strerror(saved_errno));
		free(p);
		if (saved_errno == EACCES || saved_errno == EPERM)
			return DB_OPEN_NOT_READABLE;
		if (saved_errno == ENOENT || saved_errno == ENOTDIR)
			return DB_OPEN_NOT_FOUND;
		return DB_OPEN_IO_ERROR;
	}
	ctx = ctx_acquire();
	if (!ctx)
	{
		copy_message(message, message_size, "could not initialise MuPDF");
		free(p);
		return DB_OPEN_BACKEND_ERROR;
	}
	d = calloc(1, sizeof(*d));
	if (!d)
	{
		copy_message(message, message_size, "out of memory allocating document");
		free(p);
		ctx_release();
		return DB_OPEN_NO_MEMORY;
	}
	d->ctx = ctx;
	d->list_page = -1;
	for (int i = 0; i < DB_DISPLAY_LIST_CACHE_SIZE; i++)
		d->list_cache_page[i] = -1;
	fz_var(password_required);
	fz_var(tracking_alloc_failed);
	fz_try(ctx)
	{
		d->doc = fz_open_document(ctx, p);
		if (fz_needs_password(ctx, d->doc))
		{
			password_required = 1;
			fz_throw(ctx, FZ_ERROR_GENERIC, "document requires a password");
		}
		d->reflowable = fz_is_document_reflowable(ctx, d->doc);
		/* Reflowable documents need an initial layout before page counting. */
		if (d->reflowable)
			fz_layout_document(ctx, d->doc, 595, 842, 12);
		d->page_count = fz_count_pages(ctx, d->doc);
		if (d->page_count <= 0)
			fz_throw(ctx, FZ_ERROR_GENERIC, "document has no pages");
		d->page_errors = calloc((size_t)d->page_count, 1);
		d->page_warning_reported = calloc((size_t)d->page_count, 1);
		d->page_bounds = calloc((size_t)d->page_count, sizeof(*d->page_bounds));
		d->page_bounds_valid = calloc((size_t)d->page_count, 1);
		if (!d->page_errors || !d->page_warning_reported
			|| !d->page_bounds || !d->page_bounds_valid)
		{
			tracking_alloc_failed = 1;
			fz_throw(ctx, FZ_ERROR_GENERIC, "out of memory tracking per-page metadata");
		}
	}
	fz_catch(ctx)
	{
		copy_message(message, message_size, fz_caught_message(ctx));
		if (d->doc)
			fz_drop_document(ctx, d->doc);
		free(d->page_errors);
		free(d->page_warning_reported);
		free(d->page_bounds);
		free(d->page_bounds_valid);
		free(d);
		free(p);
		ctx_release();
		if (password_required)
			return DB_OPEN_PASSWORD_REQUIRED;
		if (tracking_alloc_failed)
			return DB_OPEN_NO_MEMORY;
		return DB_OPEN_INVALID_DOCUMENT;
	}
	free(p);
	*out = d;
	return DB_OPEN_OK;
}

int db_page_has_warnings(db_doc *d, int page)
{
	return d && page >= 0 && page < d->page_count && d->page_errors[page];
}

int db_take_page_warning(db_doc *d, int page)
{
	if (!db_page_has_warnings(d, page) || d->page_warning_reported[page])
		return 0;
	d->page_warning_reported[page] = 1;
	return 1;
}

const char *db_error_message(db_doc *d)
{
	return d && d->last_error[0] ? d->last_error : "unspecified MuPDF rendering error";
}

static void set_error(db_doc *d, const char *message)
{
	if (d)
		snprintf(d->last_error, sizeof(d->last_error), "%s",
			message ? message : "unspecified MuPDF error");
}

static void drop_list(db_doc *d)
{
	int i;

	for (i = 0; i < DB_DISPLAY_LIST_CACHE_SIZE; i++) {
		if (d->list_cache[i])
			fz_drop_display_list(d->ctx, d->list_cache[i]);
		d->list_cache[i] = NULL;
		d->list_cache_page[i] = -1;
		d->list_cache_used[i] = 0;
	}
	d->list = NULL;
	d->list_page = -1;
	d->list_cache_clock = 0;
}

void db_close(db_doc *d)
{
	if (!d)
		return;
	drop_list(d);
	fz_drop_document(d->ctx, d->doc);
	free(d->page_errors);
	free(d->page_warning_reported);
	free(d->page_bounds);
	free(d->page_bounds_valid);
	free(d);
	ctx_release();
}

int db_page_count(db_doc *d)
{
	return d ? d->page_count : 0;
}

int db_is_reflowable(db_doc *d)
{
	return d ? d->reflowable : 0;
}

/* Re-layout reflowable documents for the current logical viewport. The
 * bookmark preserves the reader's position across pagination changes.
 * Fixed-layout documents (PDF, images, etc.) are deliberately unchanged. */
int db_layout(db_doc *d, int *page, float width, float height, float em)
{
	fz_context *ctx;
	fz_bookmark bookmark = 0;
	fz_location old_location, location;
	unsigned char *errors = NULL, *warnings = NULL, *bounds_valid = NULL;
	fz_rect *bounds = NULL;
	char *style_css = NULL;
	int old_page, old_chapter_pages = 0;
	int new_count = 0, new_page = 0, ok = 1;

	if (!d || !page || !isfinite(width) || !isfinite(height) || !isfinite(em)
		|| width <= 0 || height <= 0 || em <= 0)
		return -1;
	if (!d->reflowable)
		return 0;

	ctx = d->ctx;
	old_page = *page;
	if (old_page < 0) old_page = 0;
	if (old_page >= d->page_count) old_page = d->page_count - 1;
	/* Any cached display list and page geometry belong to the old layout. */
	drop_list(d);
	fz_var(bookmark);
	fz_var(old_location);
	fz_var(location);
	fz_var(new_count);
	fz_var(new_page);
	fz_var(errors);
	fz_var(warnings);
	fz_var(bounds);
	fz_var(bounds_valid);
	fz_var(style_css);
	fz_try(ctx)
	{
		old_location = fz_make_location(-1, -1);
		if (old_page >= 0) {
			old_location = fz_location_from_page_number(ctx, d->doc, old_page);
			if (old_location.chapter >= 0)
				old_chapter_pages = fz_count_chapter_pages(ctx, d->doc, old_location.chapter);
			bookmark = fz_make_bookmark(ctx, d->doc, old_location);
		}
		/* Style the existing reflowable document before laying it out.
		 * MuPDF's EPUB style callback invalidates its parsed chapter cache when
		 * this stylesheet changes. The bookmark was made before styling. */
		style_css = build_user_css();
		fz_style_document(ctx, d->doc, 1, style_css);
		fz_layout_document(ctx, d->doc, width, height, em);
		new_count = fz_count_pages(ctx, d->doc);
		if (new_count <= 0)
			fz_throw(ctx, FZ_ERROR_GENERIC, "reflowable document has no pages");
		errors = calloc((size_t)new_count, 1);
		warnings = calloc((size_t)new_count, 1);
		bounds = calloc((size_t)new_count, sizeof(*bounds));
		bounds_valid = calloc((size_t)new_count, 1);
		if (!errors || !warnings || !bounds || !bounds_valid)
			fz_throw(ctx, FZ_ERROR_GENERIC, "out of memory updating layout metadata");
		location = fz_lookup_bookmark(ctx, d->doc, bookmark);
		new_page = fz_page_number_from_location(ctx, d->doc, location);
		/* EPUB bookmarks point into parsed HTML flow nodes. A stylesheet
		 * change discards those nodes, so the bookmark cannot be resolved
		 * against the rebuilt chapter HTML. Preserve the same chapter and
		 * relative position within it as a stable fallback. */
		if (new_page < 0 && old_location.chapter >= 0) {
			int chapters = fz_count_chapters(ctx, d->doc);
			int chapter = old_location.chapter;
			if (chapter >= chapters)
				chapter = chapters - 1;
			if (chapter >= 0) {
				int chapter_pages = fz_count_chapter_pages(ctx, d->doc, chapter);
				if (chapter_pages > 0) {
					int chapter_page = 0;
					if (old_chapter_pages > 1 && chapter_pages > 1)
						chapter_page = (int)(((double)old_location.page
							/ (old_chapter_pages - 1)) * (chapter_pages - 1) + 0.5);
					if (chapter_page >= chapter_pages)
						chapter_page = chapter_pages - 1;
					location = fz_make_location(chapter, chapter_page);
					new_page = fz_page_number_from_location(ctx, d->doc, location);
				}
			}
		}
	}
	fz_catch(ctx)
	{
		set_error(d, fz_caught_message(ctx));
		ok = 0;
	}
	free(style_css);
	style_css = NULL;
	if (!ok)
	{
		free(errors);
		free(warnings);
		free(bounds);
		free(bounds_valid);
		return -1;
	}

	free(d->page_errors);
	free(d->page_warning_reported);
	free(d->page_bounds);
	free(d->page_bounds_valid);
	d->page_errors = errors;
	d->page_warning_reported = warnings;
	d->page_bounds = bounds;
	d->page_bounds_valid = bounds_valid;
	d->page_count = new_count;
	if (new_page < 0) new_page = 0;
	if (new_page >= new_count) new_page = new_count - 1;
	*page = new_page;
	d->last_error[0] = 0;
	return new_count;
}

static int ensure_bounds(db_doc *d, int pageno, fz_page **loaded_page)
{
	fz_context *ctx = d->ctx;
	fz_page *page = NULL;
	fz_rect bounds;
	int ok = 1;

	if (loaded_page)
		*loaded_page = NULL;
	if (pageno < 0 || pageno >= d->page_count)
	{
		set_error(d, "page index is out of range");
		return -1;
	}
	if (d->page_bounds_valid[pageno])
	{
		d->bounds = d->page_bounds[pageno];
		return 0;
	}
	fz_var(page);
	fz_var(bounds);
	fz_try(ctx)
	{
		page = fz_load_page(ctx, d->doc, pageno);
		bounds = fz_bound_page(ctx, page);
		if (!isfinite(bounds.x0) || !isfinite(bounds.y0)
			|| !isfinite(bounds.x1) || !isfinite(bounds.y1)
			|| bounds.x1 <= bounds.x0 || bounds.y1 <= bounds.y0)
			fz_throw(ctx, FZ_ERROR_GENERIC, "page has empty or invalid bounds");
		/* A caller building the display list can reuse this page object. */
		if (loaded_page) {
			*loaded_page = page;
			page = NULL;
		}
	}
	fz_always(ctx)
	{
		if (page) fz_drop_page(ctx, page);
	}
	fz_catch(ctx)
	{
		set_error(d, fz_caught_message(ctx));
		ok = 0;
	}
	if (!ok)
		return -1;
	d->page_bounds[pageno] = bounds;
	d->page_bounds_valid[pageno] = 1;
	d->bounds = bounds;
	d->last_error[0] = 0;
	return 0;
}

static int ensure_page(db_doc *d, int pageno)
{
	fz_context *ctx = d->ctx;
	fz_page *page = NULL;
	fz_display_list *list = NULL;
	fz_device *dev = NULL;
	fz_cookie cookie = { 0 };
	unsigned long long oldest;
	int i, slot = -1, ok = 1;

	if (pageno < 0 || pageno >= d->page_count)
	{
		set_error(d, "page index is out of range");
		return -1;
	}
	if (d->list && d->list_page == pageno)
		return 0;

	/* Reuse either cached spread page before loading page geometry. */
	for (i = 0; i < DB_DISPLAY_LIST_CACHE_SIZE; i++) {
		if (d->list_cache[i] && d->list_cache_page[i] == pageno) {
			d->list = d->list_cache[i];
			d->list_page = pageno;
			d->list_cache_used[i] = ++d->list_cache_clock;
			return 0;
		}
	}

	/* On a bounds-cache miss, keep the loaded page for display-list creation. */
	if (ensure_bounds(d, pageno, &page))
		return -1;

	/* Prefer an empty slot; otherwise replace the least recently used page. */
	oldest = 0;
	for (i = 0; i < DB_DISPLAY_LIST_CACHE_SIZE; i++) {
		if (!d->list_cache[i]) {
			slot = i;
			break;
		}
		if (slot < 0 || d->list_cache_used[i] < oldest) {
			slot = i;
			oldest = d->list_cache_used[i];
		}
	}

	fz_var(page);
	fz_var(list);
	fz_var(dev);
	fz_try(ctx)
	{
		if (!page)
			page = fz_load_page(ctx, d->doc, pageno);
		list = fz_new_display_list(ctx, d->bounds);
		dev = fz_new_list_device(ctx, list);
		fz_run_page(ctx, page, dev, fz_identity, &cookie);
		fz_close_device(ctx, dev);
		if (cookie.errors > 0)
			d->page_errors[pageno] = 1;
	}
	fz_always(ctx)
	{
		if (dev) fz_drop_device(ctx, dev);
		if (page) fz_drop_page(ctx, page);
	}
	fz_catch(ctx)
	{
		set_error(d, fz_caught_message(ctx));
		ok = 0;
	}
	if (!ok) {
		if (list) fz_drop_display_list(ctx, list);
		return -1;
	}

	/* Publish only a fully built list; a failed page must not evict a good one. */
	if (d->list_cache[slot])
		fz_drop_display_list(ctx, d->list_cache[slot]);
	d->list_cache[slot] = list;
	d->list_cache_page[slot] = pageno;
	d->list_cache_used[slot] = ++d->list_cache_clock;
	d->list = list;
	d->list_page = pageno;
	d->last_error[0] = 0;
	return 0;
}

int db_page_size(db_doc *d, int page, float *w, float *h)
{
	if (!d || ensure_bounds(d, page, NULL))
		return -1;
	*w = d->bounds.x1 - d->bounds.x0;
	*h = d->bounds.y1 - d->bounds.y0;
	return 0;
}

/* Convert unrotated page coordinates to device pixels. Presentation
 * rotation and mirroring belong to the SDL logical-frame pipeline. */
static fz_matrix make_ctm(db_doc *d, float scale, int *W, int *H)
{
	float pw = d->bounds.x1 - d->bounds.x0;
	float ph = d->bounds.y1 - d->bounds.y0;
	fz_matrix m = fz_translate(-d->bounds.x0, -d->bounds.y0);
	fz_rect r;
	float fw, fh;

	m = fz_concat(m, fz_scale(scale, scale));
	r = fz_transform_rect(fz_make_rect(0, 0, pw, ph), m);
	m = fz_concat(m, fz_translate(-r.x0, -r.y0));
	fw = r.x1 - r.x0;
	fh = r.y1 - r.y0;
	*W = (int)ceilf(fw);
	*H = (int)ceilf(fh);
	if (*W < 1) *W = 1;
	if (*H < 1) *H = 1;
	return m;
}

int db_device_size(db_doc *d, int page, float scale, int *w, int *h)
{
	if (!d || ensure_bounds(d, page, NULL))
		return -1;
	(void)make_ctm(d, scale, w, h);
	return 0;
}


int db_render(db_doc *d, int page, float scale, int night,
              int x, int y, int w, int h, db_format fmt, void *dst, int pitch)
{
	fz_context *ctx;
	fz_matrix ctm;
	fz_pixmap *pix = NULL;
	fz_device *dev = NULL;
	uint8_t *buf;
	int bpitch, W, H, ok = 1;
	fz_cookie cookie = { 0 };

	if (!d)
		return -1;
	d->last_error[0] = 0;
	if (!dst || w <= 0 || h <= 0)
	{
		set_error(d, "invalid render target or dimensions");
		return -1;
	}
	if (ensure_page(d, page))
		return -1;
	ctx = d->ctx;
	ctm = make_ctm(d, scale, &W, &H);
	if (x < 0 || y < 0 || x + w > W || y + h > H)
	{
		set_error(d, "render rectangle is outside the page bounds");
		return -1;
	}
	ctm = fz_concat(ctm, fz_translate((float)-x, (float)-y));

	if (fmt != DB_FMT_XRGB8888
		|| ((uintptr_t)dst & 3) || (pitch & 3) || pitch < w * 4)
	{
		set_error(d, "invalid XRGB8888 destination format, alignment or pitch");
		return -1;
	}
	buf = dst;
	bpitch = pitch;

	fz_var(pix);
	fz_var(dev);
	fz_try(ctx)
	{
		/* BGR + alpha = bytes B,G,R,A = little-endian 0xAARRGGBB */
		pix = fz_new_pixmap_with_data(ctx, fz_device_bgr(ctx), w, h, NULL, 1, bpitch, buf);
		fz_clear_pixmap_with_value(ctx, pix, 0xff);	/* opaque white paper */
		dev = fz_new_draw_device(ctx, fz_identity, pix);
		fz_run_display_list(ctx, d->list, dev, ctm, fz_make_rect(0, 0, (float)w, (float)h), &cookie);
		if (cookie.errors > 0) d->page_errors[page] = 1;
		fz_close_device(ctx, dev);
		if (night)
			fz_invert_pixmap(ctx, pix);
	}
	fz_always(ctx)
	{
		fz_drop_device(ctx, dev);
		fz_drop_pixmap(ctx, pix);
	}
	fz_catch(ctx)
	{
		set_error(d, fz_caught_message(ctx));
		ok = 0;
	}
	if (!ok)
		return -1;
	return 0;
}


int db_export_image(db_doc *d, int page, int max_w, int max_h, const char *path)
{
	fz_context *ctx;
	fz_matrix ctm;
	fz_pixmap *pix = NULL;
	fz_device *dev = NULL;
	fz_cookie cookie = { 0 };
	char part[4096 + 16];
	float sx, sy, scale;
	int W, H, ok = 1, rendered = 0;
	int saved_errno;

	if (!d)
		return DB_EXPORT_RENDER_FAILED;
	d->last_error[0] = 0;
	if (!path || !*path || max_w <= 0 || max_h <= 0
		|| snprintf(part, sizeof(part), "%s.part", path) >= (int)sizeof(part))
	{
		set_error(d, "invalid export path or size");
		return DB_EXPORT_RENDER_FAILED;
	}
	/* Remove an abandoned temporary file from an earlier interrupted export. */
	unlink(part);
	if (ensure_page(d, page))
		return DB_EXPORT_RENDER_FAILED;
	ctx = d->ctx;
	sx = (float)max_w / (d->bounds.x1 - d->bounds.x0);
	sy = (float)max_h / (d->bounds.y1 - d->bounds.y0);
	scale = sx < sy ? sx : sy;
	ctm = make_ctm(d, scale, &W, &H);
	fz_var(pix);
	fz_var(dev);
	fz_var(ok);
	fz_var(rendered);
	fz_try(ctx)
	{
		/* RGB without alpha: PNG output does not use db_render's BGR scratch format. */
		pix = fz_new_pixmap(ctx, fz_device_rgb(ctx), W, H, NULL, 0);
		fz_clear_pixmap_with_value(ctx, pix, 0xff);	/* opaque white paper */
		dev = fz_new_draw_device(ctx, fz_identity, pix);
		fz_run_display_list(ctx, d->list, dev, ctm,
			fz_make_rect(0, 0, (float)W, (float)H), &cookie);
		fz_close_device(ctx, dev);
		if (cookie.errors > 0)
			d->page_errors[page] = 1;	/* a partial thumbnail is still useful */
		rendered = 1;
		fz_save_pixmap_as_png(ctx, pix, part);
	}
	fz_always(ctx)
	{
		fz_drop_device(ctx, dev);
		fz_drop_pixmap(ctx, pix);
	}
	fz_catch(ctx)
	{
		set_error(d, fz_caught_message(ctx));
		ok = 0;
	}
	if (!ok)
	{
		unlink(part);
		return rendered ? DB_EXPORT_WRITE_FAILED : DB_EXPORT_RENDER_FAILED;
	}
	if (rename(part, path))
	{
		saved_errno = errno;
		set_error(d, strerror(saved_errno));
		unlink(part);
		return DB_EXPORT_WRITE_FAILED;
	}
	return DB_EXPORT_OK;
}


/* ---- Unicode UI text rendering ----
 * Use the same MuPDF HTML/CSS text pipeline as EPUB/TXT reflow. This keeps
 * font selection, glyph fallback, HarfBuzz shaping and bidi handling in one
 * place instead of maintaining a second, ASCII-only UI font path. */
typedef struct {
	char *data;
	size_t length, capacity;
} ui_html_builder;

static int ui_html_appendf(ui_html_builder *b, const char *format, ...)
{
	va_list ap, copy;
	int needed;
	size_t required;
	char *grown;

	va_start(ap, format);
	va_copy(copy, ap);
	needed = vsnprintf(NULL, 0, format, copy);
	va_end(copy);
	if (needed < 0) {
		va_end(ap);
		return -1;
	}
	required = b->length + (size_t)needed + 1;
	if (required > b->capacity) {
		size_t capacity = b->capacity ? b->capacity : 1024;
		while (capacity < required) {
			if (capacity > 4u * 1024u * 1024u / 2u) {
				capacity = 4u * 1024u * 1024u;
				break;
			}
			capacity *= 2;
		}
		if (capacity < required) {
			va_end(ap);
			return -1;
		}
		grown = realloc(b->data, capacity);
		if (!grown) {
			va_end(ap);
			return -1;
		}
		b->data = grown;
		b->capacity = capacity;
	}
	vsnprintf(b->data + b->length, b->capacity - b->length, format, ap);
	va_end(ap);
	b->length += (size_t)needed;
	return 0;
}

static const unsigned char *ui_utf8_next(const unsigned char *p, int *rune)
{
	unsigned char c = p[0];
	if (c < 0x80) {
		*rune = c;
		return p + 1;
	}
	if (c >= 0xC2 && c <= 0xDF && (p[1] & 0xC0) == 0x80) {
		*rune = ((c & 0x1F) << 6) | (p[1] & 0x3F);
		return p + 2;
	}
	if (c >= 0xE0 && c <= 0xEF
		&& (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80
		&& !(c == 0xE0 && p[1] < 0xA0)
		&& !(c == 0xED && p[1] >= 0xA0)) {
		*rune = ((c & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
		return p + 3;
	}
	if (c >= 0xF0 && c <= 0xF4
		&& (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80
		&& (p[3] & 0xC0) == 0x80
		&& !(c == 0xF0 && p[1] < 0x90)
		&& !(c == 0xF4 && p[1] >= 0x90)) {
		*rune = ((c & 7) << 18) | ((p[1] & 0x3F) << 12)
			| ((p[2] & 0x3F) << 6) | (p[3] & 0x3F);
		return p + 4;
	}
	*rune = 0xFFFD;
	return p + 1;
}

static int ui_html_append_escaped(ui_html_builder *b, const char *text,
	int max_width, int font_size)
{
	const unsigned char *p = (const unsigned char *)text, *start = p;
	(void)max_width;
	(void)font_size;
	while (*p) {
		const char *replacement = NULL;
		if (*p == ' ') replacement = "&#160;";
		else if (*p == '&') replacement = "&amp;";
		else if (*p == '<') replacement = "&lt;";
		else if (*p == '>') replacement = "&gt;";
		else if (*p == '"') replacement = "&quot;";
		else if (*p == 39) replacement = "&#39;";
		else if (*p == '\r' || *p == '\n' || *p == '\t') {
			if (p > start && ui_html_appendf(b, "%.*s", (int)(p - start), start)) return -1;
			if (ui_html_appendf(b, " ")) return -1;
			p++; start = p; continue;
		}
		if (replacement) {
			if (p > start && ui_html_appendf(b, "%.*s", (int)(p - start), start)) return -1;
			if (ui_html_appendf(b, "%s", replacement)) return -1;
			p++; start = p;
		} else p++;
	}
	if (p > start && ui_html_appendf(b, "%.*s", (int)(p - start), start)) return -1;
	return 0;
}

int db_render_ui_text(db_doc *d, int width, int height,
	const db_text_item *items, int count, unsigned char **rgba, int *stride)
{
	fz_context *ctx;
	fz_buffer *buffer = NULL;
	fz_document *html_doc = NULL;
	fz_page *page = NULL;
	fz_pixmap *pix = NULL;
	fz_device *dev = NULL;
	ui_html_builder html = { 0 };
	unsigned char *out = NULL, *samples;
	int sample_stride, components, i, y, ok = 1;

	if (rgba) *rgba = NULL;
	if (stride) *stride = 0;
	if (!d || !rgba || !stride || width <= 0 || height <= 0
		|| count < 0 || (count > 0 && !items))
		return -1;
	if (!count)
		return 0;

	ctx = g_ui_ctx ? g_ui_ctx : d->ctx;
	if (ui_html_appendf(&html,
		"<!doctype html><html><head><meta charset=\"utf-8\"><style>"
		"@page{margin:0;}html,body{margin:0;padding:0;width:100%%;height:100%%;"
		"background-color:transparent;}body{display:block;font-family:sans-serif;}"
		"</style></head><body style=\"width:%dpx;height:%dpx;\">",
		width, height))
		goto memory_error;

	{
		int cursor_y = 0;
		for (i = 0; i < count; i++) {
			const db_text_item *item = &items[i];
			/* The HTML page is laid out at 0.75 points per output pixel,
			 * then rendered at 4/3. Scale horizontal positions and widths into
			 * that CSS coordinate space just as the page dimensions are scaled. */
			int x = (item->x * 3 + 2) / 4;
			int y = item->y;
			int max_width = (item->max_width * 3 + 2) / 4;
			int line_height = item->line_height > 0 ? item->line_height : 16;
			int font_size = item->font_size > 0 ? item->font_size : 14;
			int margin_top;

			if (!item->text || !*item->text || max_width <= 0)
				continue;
			if (item->x >= width || y >= height)
				continue;
			if (max_width > width - x)
				max_width = width - x;
			if (max_width <= 0)
				continue;
			/* MuPDF's CSS subset supports block flow and margins, not absolute
			 * positioning. Negative top margins preserve overlapping UI rows. */
			margin_top = y - cursor_y;
			if (ui_html_appendf(&html,
				"<div style=\"display:block;margin-top:%dpx;margin-left:%dpx;"
				"margin-right:0;margin-bottom:0;padding:0;width:%dpx;height:%dpx;"
				"white-space:nowrap;font-family:inherit;font-size:%dpx;"
				"line-height:%dpx;color:#%02X%02X%02X;\">",
				margin_top, x, max_width, line_height, font_size,
				line_height, item->r, item->g, item->b)
				|| ui_html_append_escaped(&html, item->text, max_width, font_size)
				|| ui_html_appendf(&html, "</div>"))
				goto memory_error;
			if (y + line_height > cursor_y)
				cursor_y = y + line_height;
		}
	}
	if (ui_html_appendf(&html, "</body></html>"))
		goto memory_error;

	fz_var(buffer);
	fz_var(html_doc);
	fz_var(page);
	fz_var(pix);
	fz_var(dev);
	fz_var(out);
	fz_try(ctx)
	{
		buffer = fz_new_buffer_from_copied_data(ctx,
			(const unsigned char *)html.data, html.length);
		html_doc = fz_open_document_with_buffer(ctx, "text/html", buffer);
		/* CSS pixels are 0.75 MuPDF points; scale back to one output pixel. */
		fz_layout_document(ctx, html_doc, width * 0.75f, height * 0.75f, 12.0f);
		if (fz_count_pages(ctx, html_doc) < 1)
			fz_throw(ctx, FZ_ERROR_GENERIC, "MuPDF produced no UI text page");
		page = fz_load_page(ctx, html_doc, 0);
		pix = fz_new_pixmap_with_bbox(ctx, fz_device_rgb(ctx),
			fz_make_irect(0, 0, width, height), NULL, 1);
		/* Clear every component, including alpha, to zero. The _with_value
		 * variant forces alpha to 255 and creates an opaque black canvas. */
		fz_clear_pixmap(ctx, pix);
		dev = fz_new_draw_device(ctx, fz_identity, pix);
		fz_run_page(ctx, page, dev, fz_scale(4.0f / 3.0f, 4.0f / 3.0f), NULL);
		fz_close_device(ctx, dev);
		samples = fz_pixmap_samples(ctx, pix);
		sample_stride = fz_pixmap_stride(ctx, pix);
		components = fz_pixmap_components(ctx, pix);
		if (components != 4 || sample_stride < width * 4)
			fz_throw(ctx, FZ_ERROR_GENERIC, "unexpected MuPDF UI text pixmap format");
		out = malloc((size_t)width * (size_t)height * 4u);
		if (!out)
			fz_throw(ctx, FZ_ERROR_GENERIC, "out of memory copying UI text");
		for (y = 0; y < height; y++)
			memcpy(out + (size_t)y * (size_t)width * 4u,
				samples + (size_t)y * (size_t)sample_stride,
				(size_t)width * 4u);
		/* MuPDF's HTML renderer does not guarantee per-block clipping for
		 * nowrap text. Clip each line in the raster output using the exact
		 * framebuffer width supplied by the caller, independent of font metrics. */
		for (i = 0; i < count; i++) {
			int right = items[i].x + items[i].max_width;
			int top = (items[i].y * 4 + 2) / 3;
			int bottom = top + (items[i].line_height * 4 + 2) / 3;
			int row;
			if (right < 0) right = 0;
			if (right > width) right = width;
			if (top < 0) top = 0;
			if (bottom > height) bottom = height;
			if (right >= width || bottom <= top) continue;
			for (row = top; row < bottom; row++)
				memset(out + ((size_t)row * (size_t)width + (size_t)right) * 4u,
					0, (size_t)(width - right) * 4u);
		}


	}
	fz_always(ctx)
	{
		fz_drop_device(ctx, dev);
		fz_drop_pixmap(ctx, pix);
		fz_drop_page(ctx, page);
		fz_drop_document(ctx, html_doc);
		fz_drop_buffer(ctx, buffer);
	}
	fz_catch(ctx)
	{
		set_error(d, fz_caught_message(ctx));
		free(out);
		out = NULL;
		ok = 0;
	}
	free(html.data);
	if (!ok)
		return -1;
	*rgba = out;
	*stride = width * 4;
	return 0;

memory_error:
	free(html.data);
	set_error(d, "out of memory building UI text");
	return -1;
}


/* ---- outline ---- */

typedef struct { db_outline_item *v; int n, cap; } vec_t;

static int vec_push(vec_t *v, const db_outline_item *it)
{
	if (v->n == v->cap)
	{
		int nc = v->cap ? v->cap * 2 : 64;
		db_outline_item *nv = realloc(v->v, sizeof(*nv) * (size_t)nc);
		if (!nv)
			return -1;
		v->v = nv;
		v->cap = nc;
	}
	v->v[v->n++] = *it;
	return 0;
}

static int resolve_page(db_doc *d, const char *uri)
{
	fz_context *ctx = d->ctx;
	int pg = -1;
	float fx, fy;

	if (!uri)
		return -1;
	fz_try(ctx)
	{
		fz_location loc = fz_resolve_link(ctx, d->doc, uri, &fx, &fy);
		pg = fz_page_number_from_location(ctx, d->doc, loc);
	}
	fz_catch(ctx)
		pg = -1;
	return pg;
}

#define DB_OUTLINE_MAX_DEPTH 128

static int walk(db_doc *d, fz_outline *o, int level, vec_t *v)
{
	for (; o; o = o->next)
	{
		db_outline_item it;
		it.title = strdup(o->title ? o->title : "");
		it.page = resolve_page(d, o->uri);
		it.level = level;
		if (!it.title || vec_push(v, &it))
		{
			free(it.title);
			return -1;
		}
		/* Ignore descendants beyond this limit rather than recurse without bound
		 * on a malformed or pathologically deep document outline. */
		if (o->down && level + 1 < DB_OUTLINE_MAX_DEPTH
			&& walk(d, o->down, level + 1, v))
			return -1;
	}
	return 0;
}

int db_outline_load(db_doc *d, db_outline_item **items)
{
	fz_context *ctx;
	fz_outline *o = NULL;
	vec_t v = { NULL, 0, 0 };
	int ok = 1;

	*items = NULL;
	if (!d)
		return 0;
	ctx = d->ctx;
	fz_var(o);
	fz_try(ctx)
		o = fz_load_outline(ctx, d->doc);
	fz_catch(ctx)
		ok = 0;
	if (!ok || !o)
		return 0;
	if (walk(d, o, 0, &v))
	{
		db_outline_free(v.v, v.n);
		fz_drop_outline(ctx, o);
		return 0;
	}
	fz_drop_outline(ctx, o);
	*items = v.v;
	return v.n;
}

void db_outline_free(db_outline_item *items, int count)
{
	int i;
	for (i = 0; i < count; i++)
		free(items[i].title);
	free(items);
}
