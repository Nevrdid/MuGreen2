/* ermReader MuPDF document backend.
 * SPDX-License-Identifier: AGPL-3.0-only
 * This backend is part of the combined ermReader application; see LICENSE.
 * ermReader backend/interface additions: Copyright (C) 2026 ermReader contributors.
 */
/* document_backend.c - see document_backend.h. Tested against the MuPDF 1.2x API; not yet compiled
 * on the target: if a signature differs in your version, the compiler will point at it. */
#define _XOPEN_SOURCE 700
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>
#include <mupdf/fitz.h>
#include "document_backend.h"
#include "font_catalog.h"
#include "ermreader.h"

/* fz_search_page() gained a hit_mark argument around 1.23. Override with -DDB_SEARCH_HAS_MARK=0/1 */
#ifndef DB_SEARCH_HAS_MARK
# if defined(FZ_VERSION_MAJOR) && (FZ_VERSION_MAJOR > 1 || FZ_VERSION_MINOR >= 23)
#  define DB_SEARCH_HAS_MARK 1
# else
#  define DB_SEARCH_HAS_MARK 0
# endif
#endif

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
	/* cached display list */
	fz_display_list	*list;
	int		list_page;
	fz_rect		bounds;		/* page bounds (may not start at 0,0) */
};

static fz_context *g_ctx;
static int   g_refs;
static size_t g_store = 32u << 20;
static int   g_aa = 8;
static uint8_t *g_scratch;	/* BGRA scratch for the RGB565 path */
static size_t g_scratch_sz;
static char *g_reading_font;
static char *g_font_dir;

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
    char fallback[4096]; struct stat st;
    if (!chosen || !*chosen) {
        if (env && *env) chosen = env;
        else {
            const char *data = ErmReader_GetDataDirectory();
            if (!data) { free(g_font_dir); g_font_dir=NULL; ermreader_font_catalog_scan(NULL); return 0; }
            if (snprintf(fallback,sizeof(fallback),"%s/fonts",data)>=(int)sizeof(fallback)) return -1;
            chosen=fallback;
            if (mkdir(chosen,0700) && errno!=EEXIST) {
                fprintf(stderr,"ermReader: warning: cannot create default font directory '%s': %s\n",chosen,strerror(errno));
                free(g_font_dir); g_font_dir=NULL; ermreader_font_catalog_scan(NULL); return 0;
            }
        }
    }
    if (stat(chosen,&st) || !S_ISDIR(st.st_mode) || access(chosen,R_OK|X_OK)) return -1;
    free(g_font_dir); g_font_dir=realpath(chosen,NULL);
    if (!g_font_dir || ermreader_font_catalog_scan(g_font_dir)) return -1;
    return 0;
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
    char *copy=NULL;
    if(font && *font) {
        if(builtin_css_family(font) || ermreader_font_catalog_has_family(font)) copy=strdup(font);
        else {
            struct stat st; copy=realpath(font,NULL);
            if(!copy || stat(copy,&st) || !S_ISREG(st.st_mode) || access(copy,R_OK)) { free(copy); return -1; }
        }
        if(!copy) return -1;
    }
    free(g_reading_font); g_reading_font=copy; return 0;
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
static void load_user_css(fz_context *ctx)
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
            size_t fi, cap=1024, used=0;
            int found=0;
            font_css=malloc(cap);
            if(font_css) font_css[0]=0;
            for(fi=0;font_css && fi<ermreader_font_catalog_count();fi++) {
                const char *family=ermreader_font_catalog_family(fi); char *face_uri; char rule[8192]; int nr;
                if(strcasecmp(family,g_reading_font)) continue;
                found=1;
                face_uri=font_file_uri(ermreader_font_catalog_path(fi)); if(!face_uri) continue;
                nr=snprintf(rule,sizeof(rule),"@font-face { font-family: \"%s\"; src: url(\"%s\"); font-weight: %d; font-style: %s; }\n",
                    family,face_uri,ermreader_font_catalog_weight(fi),ermreader_font_catalog_italic(fi)?"italic":"normal");
                free(face_uri);
                if(nr<=0 || (size_t)nr>=sizeof(rule)) continue;
                if(used+(size_t)nr+96>cap) { size_t next=cap*2+(size_t)nr+96; char *grown=realloc(font_css,next); if(!grown){free(font_css);font_css=NULL;break;} font_css=grown;cap=next; }
                memcpy(font_css+used,rule,(size_t)nr); used+=(size_t)nr; font_css[used]=0;
            }
            if (font_css && !found) {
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
                        if (font_css) { memcpy(font_css + used, rule, (size_t)nr + 1); used += (size_t)nr; }
                    }
                }
            } else if (font_css) {
                int nr = snprintf(font_css + used, cap - used, "* { font-family: \"%s\" !important; }\n", g_reading_font);
                if (nr < 0 || (size_t)nr >= cap - used) { free(font_css); font_css = NULL; }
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
			fz_try(ctx)
				fz_set_user_css(ctx, combined);
			fz_catch(ctx)
				fprintf(stderr, "ermReader: cannot apply user/reading font CSS: %s\n", fz_caught_message(ctx));
		}
		else
			fprintf(stderr, "ermReader: out of memory combining user CSS and reading font\n");
	}
	free(user_css);
	free(font_css);
	free(combined);
	free(uri);
}

const char *db_backend_name(void)
{
	return "mupdf";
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
		if (!c)
			return NULL;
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
		g_ctx = c;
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
		g_refs = 0;
		free(g_scratch);
		g_scratch = NULL;
		g_scratch_sz = 0;
	}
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
	else
	{
		memcpy(r, u, n + 1);
		return r;
	}
	n = strlen(u);
	for (i = 0; i < n; i++)
	{
		if (u[i] == '%' && i + 2 < n)
		{
			char h[3] = { u[i+1], u[i+2], 0 };
			char *e;
			long v = strtol(h, &e, 16);
			if (!*e)
			{
				r[o++] = (char)v;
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
	if (d->list)
		fz_drop_display_list(d->ctx, d->list);
	d->list = NULL;
	d->list_page = -1;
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

/* Re-layout reflowable documents for the current logical viewport. The
 * bookmark preserves the reader's position across pagination changes.
 * Fixed-layout documents (PDF, images, etc.) are deliberately unchanged. */
int db_layout(db_doc *d, int *page, float width, float height, float em)
{
	fz_context *ctx;
	fz_bookmark bookmark = 0;
	fz_location location;
	unsigned char *errors = NULL, *warnings = NULL, *bounds_valid = NULL;
	fz_rect *bounds = NULL;
	int old_page, new_count = 0, new_page = 0, ok = 1;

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
	fz_var(location);
	fz_var(new_count);
	fz_var(new_page);
	fz_var(errors);
	fz_var(warnings);
	fz_var(bounds);
	fz_var(bounds_valid);
	fz_try(ctx)
	{
		if (old_page >= 0)
			bookmark = fz_make_bookmark(ctx, d->doc,
				fz_location_from_page_number(ctx, d->doc, old_page));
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
	}
	fz_catch(ctx)
	{
		set_error(d, fz_caught_message(ctx));
		ok = 0;
	}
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

static int ensure_bounds(db_doc *d, int pageno)
{
	fz_context *ctx = d->ctx;
	fz_page *page = NULL;
	fz_rect bounds;
	int ok = 1;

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
	int ok = 1;

	if (pageno < 0 || pageno >= d->page_count)
	{
		set_error(d, "page index is out of range");
		return -1;
	}
	if (ensure_bounds(d, pageno))
		return -1;
	if (d->list && d->list_page == pageno)
		return 0;
	drop_list(d);
	fz_var(page);
	fz_var(list);
	fz_var(dev);
	fz_try(ctx)
	{
		page = fz_load_page(ctx, d->doc, pageno);
		list = fz_new_display_list(ctx, d->bounds);
		dev = fz_new_list_device(ctx, list);
		fz_run_page(ctx, page, dev, fz_identity, &cookie);
		fz_close_device(ctx, dev);
		d->list = list;
		list = NULL;
		d->list_page = pageno;
		if (cookie.errors > 0)
			d->page_errors[pageno] = 1;
	}
	fz_always(ctx)
	{
		if (dev) fz_drop_device(ctx, dev);
		if (list) fz_drop_display_list(ctx, list);
		if (page) fz_drop_page(ctx, page);
	}
	fz_catch(ctx)
	{
		set_error(d, fz_caught_message(ctx));
		ok = 0;
	}
	if (ok)
		d->last_error[0] = 0;
	return ok ? 0 : -1;
}

int db_page_size(db_doc *d, int page, float *w, float *h)
{
	if (!d || ensure_bounds(d, page))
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
	if (!d || ensure_bounds(d, page))
		return -1;
	(void)make_ctm(d, scale, w, h);
	return 0;
}

static void bgra_to_565(const uint8_t *src, int sp, uint8_t *dst, int dp, int w, int h)
{
	int x, y;
	for (y = 0; y < h; y++)
	{
		const uint32_t *s = (const uint32_t *)(src + (size_t)y * sp);
		uint16_t *o = (uint16_t *)(dst + (size_t)y * dp);
		for (x = 0; x < w; x++)
		{
			uint32_t p = s[x];
			o[x] = (uint16_t)(((p >> 8) & 0xF800) | ((p >> 5) & 0x07E0) | ((p >> 3) & 0x001F));
		}
	}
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

	if (fmt == DB_FMT_XRGB8888)
	{
		if (((uintptr_t)dst & 3) || (pitch & 3) || pitch < w * 4)
		{
			set_error(d, "invalid XRGB8888 destination alignment or pitch");
			return -1;
		}
		buf = dst;
		bpitch = pitch;
	}
	else
	{
		size_t need = (size_t)w * h * 4;
		if (pitch < w * 2)
		{
			set_error(d, "invalid RGB565 destination pitch");
			return -1;
		}
		if (need > g_scratch_sz)
		{
			uint8_t *n = realloc(g_scratch, need);
			if (!n)
			{
				set_error(d, "out of memory allocating render buffer");
				return -1;
			}
			g_scratch = n;
			g_scratch_sz = need;
		}
		buf = g_scratch;
		bpitch = w * 4;
	}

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
	if (fmt == DB_FMT_RGB565)
		bgra_to_565(buf, bpitch, dst, pitch, w, h);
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

int db_search(db_doc *d, int pageno, const char *needle, db_rect *out, int max)
{
	fz_context *ctx;
	fz_page *page = NULL;
	fz_quad *q;
	fz_rect b = { 0, 0, 0, 0 };
	int n = 0, i;

	if (!d || !needle || !*needle || max <= 0 || pageno < 0 || pageno >= d->page_count)
		return 0;
	ctx = d->ctx;
	q = malloc(sizeof(*q) * (size_t)max);
	if (!q)
		return 0;
	fz_var(page);
	fz_try(ctx)
	{
		page = fz_load_page(ctx, d->doc, pageno);
		b = fz_bound_page(ctx, page);
#if DB_SEARCH_HAS_MARK
		n = fz_search_page(ctx, page, needle, NULL, q, max);
#else
		n = fz_search_page(ctx, page, needle, q, max);
#endif
	}
	fz_always(ctx)
		fz_drop_page(ctx, page);
	fz_catch(ctx)
		n = 0;
	for (i = 0; i < n; i++)
	{
		fz_rect r = fz_rect_from_quad(q[i]);
		out[i].x0 = r.x0 - b.x0;
		out[i].y0 = r.y0 - b.y0;
		out[i].x1 = r.x1 - b.x0;
		out[i].y1 = r.y1 - b.y0;
	}
	free(q);
	return n;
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

static int walk(db_doc *d, fz_outline *o, int level, vec_t *v)
{
	for (; o; o = o->next)
	{
		db_outline_item it;
		it.title = strdup(o->title ? o->title : "");
		it.page = resolve_page(d, o->uri);
		it.level = level;
		it.is_open = o->is_open ? 1 : 0;
		it.has_children = o->down ? 1 : 0;
		if (!it.title || vec_push(v, &it))
		{
			free(it.title);
			return -1;
		}
		if (o->down && walk(d, o->down, level + 1, v))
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
