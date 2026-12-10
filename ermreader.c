/* ermReader - the document reader
 * Copyright (C) 2009 Florian Tobias Schandinat
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 3.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/* This Green-derived file retains its original GPL-3.0 terms.
 * The combined ermReader application is distributed under AGPL-3.0-only;
 * see LICENSE and README.md. The original copyright notice is preserved.
 * ermReader modifications and adaptation: 2026; distributed as part of
 * the AGPL-3.0-only application. Original Green attribution is retained.
 */

#define _GNU_SOURCE
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>
#include <math.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <errno.h>
#include "ermreader.h"


/* Per-document state lives below the shared ermReader data directory.
 * Two independent 64-bit hashes keep filenames short; the canonical URI is
 * stored inside each file and checked on load to detect hash collisions.
 */
static uint64_t StateHash( const char *text, uint64_t basis, uint64_t prime )
{
	uint64_t hash = basis;
	while (*text)
	{
		hash ^= (unsigned char)*text++;
		hash *= prime;
	}
	return hash;
}

static int MakeDirectory( const char *path )
{
	struct stat st;
	if (mkdir( path, 0700 ) && errno != EEXIST)
		return -1;
	if (stat( path, &st ) || !S_ISDIR( st.st_mode ))
		return -1;
	return 0;
}

static int EnsureDirectory( char *path )
{
	char *p;
	for (p = path + 1; *p; p++)
		if (*p == '/')
		{
			*p = 0;
			if (MakeDirectory( path )) { *p = '/'; return -1; }
			*p = '/';
		}
	return MakeDirectory( path );
}

static int UsableDirectory( char *path )
{
	return EnsureDirectory( path ) == 0 && access( path, W_OK | X_OK ) == 0 ? 0 : -1;
}

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

/* Resolve one writable, shared application data directory. All settings and
 * per-document state use this directory so launchers have one override. */
const char *ErmReader_GetDataDirectory( void )
{
	static char directory[PATH_MAX];
	static bool resolved = false;
	static bool warned = false;
	const char *override, *xdg, *home;
	char candidate[PATH_MAX], executable[PATH_MAX];
	ssize_t length;
	char *slash;
	int n;

	if (resolved)
		return directory[0] ? directory : NULL;
	resolved = true;

	override = getenv( "ERMREADER_DATA_DIR" );
	if (override && *override)
	{
		if (override[0] == '/')
			n = snprintf( candidate, sizeof( candidate ), "%s", override );
		else
		{
			char *cwd = getcwd( NULL, 0 );
			if (!cwd) n = -1;
			else
			{
				n = snprintf( candidate, sizeof( candidate ), "%s/%s", cwd, override );
				free( cwd );
			}
		}
		if (n >= 0 && n < (int)sizeof( candidate ) && UsableDirectory( candidate ) == 0)
			goto use_candidate;
		fprintf( stderr, "ermReader: warning: ERMREADER_DATA_DIR '%s' is unusable; trying default data directories.\n", override );
	}

	xdg = getenv( "XDG_DATA_HOME" );
	if (xdg && xdg[0] == '/')
	{
		n = snprintf( candidate, sizeof( candidate ), "%s/ermreader", xdg );
		if (n >= 0 && n < (int)sizeof( candidate ) && UsableDirectory( candidate ) == 0)
			goto use_candidate;
	}

	home = getenv( "HOME" );
	if (home && home[0] == '/')
	{
		n = snprintf( candidate, sizeof( candidate ), "%s/.local/share/ermreader", home );
		if (n >= 0 && n < (int)sizeof( candidate ) && UsableDirectory( candidate ) == 0)
			goto use_candidate;
	}

	/* /proc/self/exe is available on the Linux handheld targets. The
	 * executable directory is deliberately the final, writable-if-possible
	 * fallback rather than an assumed writable system installation path. */
	length = readlink( "/proc/self/exe", executable, sizeof( executable ) - 1 );
	if (length > 0 && length < (ssize_t)sizeof( executable ))
	{
		executable[length] = 0;
		slash = strrchr( executable, '/' );
		if (slash)
		{
			*slash = 0;
			n = snprintf( candidate, sizeof( candidate ), "%s/.ermreader-data", executable );
			if (n >= 0 && n < (int)sizeof( candidate ) && UsableDirectory( candidate ) == 0)
				goto use_candidate;
		}
	}

	if (!warned)
	{
		fprintf( stderr, "ermReader: warning: no writable data directory; reading state and settings will not be saved. Set ERMREADER_DATA_DIR to choose a writable directory.\n" );
		warned = true;
	}
	return NULL;

use_candidate:
	strcpy( directory, candidate );
	return directory;
}

static const char *GetDocumentsDirectory( void )
{
	static char directory[PATH_MAX];
	static bool resolved = false;
	const char *base;
	int n;

	if (resolved)
		return directory[0] ? directory : NULL;
	resolved = true;
	base = ErmReader_GetDataDirectory();
	if (!base)
		return NULL;
	n = snprintf( directory, sizeof( directory ), "%s/documents", base );
	if (n < 0 || n >= (int)sizeof( directory ) || UsableDirectory( directory ))
	{
		directory[0] = 0;
		fprintf( stderr, "ermReader: warning: document-state directory is not writable; document state will not be saved.\n" );
		return NULL;
	}
	return directory;
}

static char *DocumentStatePath( const char *uri, char *path, size_t size )
{
	const char *directory = GetDocumentsDirectory();
	uint64_t h1, h2;
	int n;

	if (!uri || !*uri || !directory)
		return NULL;

	h1 = StateHash( uri, UINT64_C(14695981039346656037), UINT64_C(1099511628211) );
	h2 = StateHash( uri, UINT64_C(7809847782465536322), UINT64_C(14029467366897019727) );
	n = snprintf( path, size, "%s/%016llx%016llx.state", directory,
		(unsigned long long)h1, (unsigned long long)h2 );
	if (n < 0 || n >= (int)size)
		return NULL;
	return path;
}

#define ERMREADER_MIN_FINE_SCALE 0.05
#define ERMREADER_MAX_FINE_SCALE 20.0

static double ClampFineScale( double scale )
{
	if (!isfinite( scale ) || scale < ERMREADER_MIN_FINE_SCALE)
		return ERMREADER_MIN_FINE_SCALE;
	if (scale > ERMREADER_MAX_FINE_SCALE)
		return ERMREADER_MAX_FINE_SCALE;
	return scale;
}

static char *SkipSpace( char *p )
{
	while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
		p++;
	return p;
}

/* Parse the current version-4 state format strictly. */
static bool ParseDocumentState(char *line, int *page, int *saved_page_count,
    double *scale, int *x, int *y, int *rotation, int *fit)
{
    char *p = line, *end;
    long page_value, count_value, values[4];
    double d;
    int i;

    p = SkipSpace(p);
    errno = 0;
    page_value = strtol(p, &end, 10);
    if (end == p || errno == ERANGE || page_value < INT_MIN || page_value > INT_MAX)
        return false;
    p = SkipSpace(end);
    errno = 0;
    count_value = strtol(p, &end, 10);
    if (end == p || errno == ERANGE || count_value < 1 || count_value > INT_MAX)
        return false;
    p = SkipSpace(end);
    errno = 0;
    d = strtod(p, &end);
    if (end == p || errno == ERANGE || !isfinite(d))
        return false;
    p = end;
    for (i = 0; i < 4; i++) {
        p = SkipSpace(p);
        errno = 0;
        values[i] = strtol(p, &end, 10);
        if (end == p || errno == ERANGE || values[i] < INT_MIN || values[i] > INT_MAX)
            return false;
        p = end;
    }
    p = SkipSpace(p);
    if (*p)
        return false;

    *page = (int)page_value;
    *saved_page_count = (int)count_value;
    *scale = d;
    *x = (int)values[0];
    *y = (int)values[1];
    *rotation = (int)values[2];
    *fit = (int)values[3];
    return true;
}

static bool LoadDocumentState(ErmReader_Document *doc)
{
    char path[PATH_MAX + 64], saved_uri[8192], line[512];
    FILE *file;
    int page, saved_page_count, x, y, rotation, fit;
    double scale;

    if (!DocumentStatePath(doc->uri, path, sizeof(path)))
        return false;
    file = fopen(path, "r");
    if (!file)
        return false;
    if (!fgets(line, sizeof(line), file)) {
        fclose(file);
        return false;
    }
    if (strcmp(line, "ERMREADER 4\n")) {
        fclose(file);
        return false;
    }
    if (!fgets(saved_uri, sizeof(saved_uri), file)) {
        fclose(file);
        return false;
    }
    /* A truncated URI must never be accepted as a different document. */
    if (!strchr(saved_uri, '\n') && !feof(file)) {
        fclose(file);
        return false;
    }
    saved_uri[strcspn(saved_uri, "\r\n")] = 0;
    if (strcmp(saved_uri, doc->uri) || !fgets(line, sizeof(line), file)
        || (!strchr(line, '\n') && !feof(file))
        || !ParseDocumentState(line, &page, &saved_page_count,
            &scale, &x, &y, &rotation, &fit)
        || fgetc(file) != EOF || ferror(file)) {
        fclose(file);
        return false;
    }
    fclose(file);
    if (page < 1 || page > saved_page_count
        || scale <= 0 || rotation < 0 || rotation > 3
        || fit < NATURAL || fit > PAGE)
        return false;

    /* Keep the raw saved progress for the first real viewport layout.
     * The existing proportional mapping remains useful for fixed-layout
     * documents and as a safe pre-layout fallback. */
    doc->restore_progress = saved_page_count <= 1 ? 0.0
        : (double)(page - 1) / (double)(saved_page_count - 1);
    doc->has_restore_progress = true;
    if (saved_page_count <= 1 || doc->page_count <= 1)
        page = 1;
    else
        page = 1 + (int)(((long long)(page - 1) * (doc->page_count - 1)
            + (saved_page_count - 1) / 2) / (saved_page_count - 1));
    if (page > doc->page_count)
        page = doc->page_count;
    doc->page_cur = page - 1;
    doc->finescale = ClampFineScale(scale);
    doc->xoffset = x < 0 ? 0 : x;
    doc->yoffset = y < 0 ? 0 : y;
    doc->rotation = ((rotation % 4) + 4) % 4;
    doc->fit_method = (ErmReader_FitMethod)fit;
    return true;
}

/* Write through a private temporary file, sync its contents, then atomically
 * replace the destination. Syncing the parent directory makes the rename
 * durable across a sudden power loss on filesystems that support it. */
static void AtomicWriteText( const char *path, const char *content )
{
	char temporary[PATH_MAX + 128], directory[PATH_MAX + 64], *slash;
	int fd, dirfd;
	FILE *file;
	size_t length;

	if (!path || !content
		|| snprintf( temporary, sizeof( temporary ), "%s.tmp.XXXXXX", path ) >= (int)sizeof( temporary ))
		return;
	fd = mkstemp( temporary );
	if (fd < 0)
		return;
	file = fdopen( fd, "w" );
	if (!file)
	{
		close( fd );
		unlink( temporary );
		return;
	}
	length = strlen( content );
	if (fwrite( content, 1, length, file ) != length
		|| fflush( file ) || fsync( fileno( file )))
	{
		fclose( file );
		unlink( temporary );
		return;
	}
	if (fclose( file ))
	{
		unlink( temporary );
		return;
	}
	if (rename( temporary, path ))
	{
		unlink( temporary );
		return;
	}

	if (snprintf( directory, sizeof( directory ), "%s", path ) >= (int)sizeof( directory ))
		return;
	slash = strrchr( directory, '/' );
	if (!slash)
		strcpy( directory, "." );
	else if (slash == directory)
		slash[1] = 0;
	else
		*slash = 0;
	dirfd = open( directory, O_RDONLY
#ifdef O_DIRECTORY
		| O_DIRECTORY
#endif
	);
	if (dirfd >= 0)
	{
		(void)fsync( dirfd );
		close( dirfd );
	}
}

static void SaveDocumentState(ErmReader_Document *doc)
{
    char path[PATH_MAX + 64], content[9000];
    double scale;
    if (!doc || !DocumentStatePath(doc->uri, path, sizeof(path)))
        return;
    scale = ClampFineScale(doc->finescale);
    if (snprintf(content, sizeof(content),
        "ERMREADER 4\n%s\n%d %d %.6f %d %d %d %d\n",
        doc->uri, doc->page_cur + 1, doc->page_count, scale,
        doc->xoffset < 0 ? 0 : doc->xoffset,
        doc->yoffset < 0 ? 0 : doc->yoffset,
        ((doc->rotation % 4) + 4) % 4,
        doc->fit_method >= NATURAL && doc->fit_method <= PAGE ? (int)doc->fit_method : WIDTH) >= (int)sizeof(content))
        return;
    AtomicWriteText(path, content);
}

void ErmReader_SaveDocumentState( ErmReader_Document *doc )
{
	SaveDocumentState( doc );
}

static void	RestoreLastPage( ErmReader_Document *doc )
{
	if (!doc || !doc->uri)
		return;
	LoadDocumentState( doc );
	return;
}

static char *PathToURI( const char *path )
{
	static const char hex[] = "0123456789ABCDEF";
	size_t i, n = 0, len = strlen( path );
	char *uri;
	if (len > (SIZE_MAX - 6) / 3)
		return NULL;
	uri = malloc( 5 + len * 3 + 1 );
	if (!uri)
		return NULL;
	memcpy( uri, "file:", 5 );
	for (i = 0; i < len; i++)
	{
		unsigned char c = (unsigned char)path[i];
		/* Keep URI path separators and unreserved bytes; escape delimiters,
		 * percent signs, spaces, and non-ASCII bytes. */
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
			|| (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_'
			|| c == '~' || c == '/')
			uri[5 + n++] = (char)c;
		else
		{
			uri[5 + n++] = '%';
			uri[5 + n++] = hex[c >> 4];
			uri[5 + n++] = hex[c & 15];
		}
	}
	uri[5 + n] = 0;
	return uri;
}

static char *FilenameToURI( const char *filename )
{
	char *canonical, *cwd = NULL, *absolute = NULL, *uri;
	size_t len;

	if (!filename || !*filename)
		return NULL;

	/* Canonical paths make equivalent launcher spellings share one state
	 * record. realpath requires the document to exist; retain the previous
	 * absolute-path fallback so failures remain representable. */
	canonical = realpath( filename, NULL );
	if (canonical)
	{
		uri = PathToURI( canonical );
		free( canonical );
		return uri;
	}

	if (filename[0] == '/')
		return PathToURI( filename );
	cwd = getcwd( NULL, 0 );
	if (!cwd)
		return NULL;
	len = strlen( cwd ) + strlen( filename ) + 2;
	absolute = malloc( len );
	if (absolute)
		snprintf( absolute, len, "%s/%s", cwd, filename );
	free( cwd );
	if (!absolute)
		return NULL;
	uri = PathToURI( absolute );
	free( absolute );
	return uri;
}

db_open_result ErmReader_Open( ErmReader_RTD *rtd, const char *filename, char *message, size_t message_size )
{
	ErmReader_Document	*doc;
	db_open_result result;

	if (message && message_size)
		message[0] = 0;
	if (!rtd || !filename || !*filename || rtd->doc)
	{
		if (message && message_size)
			snprintf( message, message_size, "invalid document argument" );
		return DB_OPEN_INVALID_ARGUMENT;
	}
	doc = calloc( 1, sizeof( *doc ) );
	if (!doc)
	{
		if (message && message_size)
			snprintf( message, message_size, "out of memory allocating document" );
		return DB_OPEN_NO_MEMORY;
	}
	
	doc->uri = FilenameToURI( filename );
	
	if (!doc->uri)
	{
		if (message && message_size)
			snprintf( message, message_size, "could not resolve document path" );
		free( doc );
		return DB_OPEN_IO_ERROR;
	}
	
	result = db_open( doc->uri, &doc->doc, message, message_size );
	if (result != DB_OPEN_OK)
	{
		free( doc->uri );
		free( doc );
		return result;
	}
	
	doc->page_count = db_page_count( doc->doc );
	doc->page_cur = 0;
	doc->xoffset = 0;
	doc->yoffset = 0;
	doc->rotation = 0;
	doc->fit_method = rtd->fit_method;
	doc->finescale = 1;
	RestoreLastPage( doc );
	/* Explicit command-line fit and rotation take precedence over saved state. */
	if (rtd->fit_method_set)
		doc->fit_method = rtd->fit_method;
	if (rtd->startup_rotation_set) {
		doc->rotation = ((rtd->startup_rotation % 4) + 4) % 4;
		doc->xoffset = 0;
		doc->yoffset = 0;
	}
	rtd->doc = doc;
	return DB_OPEN_OK;
}

void	ErmReader_Close( ErmReader_RTD *rtd )
{
	ErmReader_Document	*doc;

	if (!rtd || !rtd->doc)
		return;
	doc = rtd->doc;
	SaveDocumentState( doc );
	db_close( doc->doc );
	free( doc->uri );
	free( doc );
	rtd->doc = NULL;
}

void	ErmReader_SaveAllLastPages( ErmReader_RTD *rtd )
{
	if (!rtd)
		return;
	if (rtd->doc)
		SaveDocumentState( rtd->doc );
	
	ErmReader_SaveSettings( rtd );
	return;
}

void ErmReader_LogMessage( const char *message )
{
	char path[PATH_MAX + 32];
	const char *directory = ErmReader_GetDataDirectory();
	FILE *file;

	if (!directory || !message || !*message
		|| snprintf( path, sizeof( path ), "%s/ermreader.log", directory ) >= (int)sizeof( path ))
		return;
	file = fopen( path, "a" );
	if (!file)
		return;
	fprintf( file, "%s\n", message );
	fclose( file );
}

static char *SettingsPath( void )
{
	static char path[PATH_MAX + 32];
	const char *directory = ErmReader_GetDataDirectory();

	if (!directory || snprintf( path, sizeof( path ), "%s/settings", directory ) >= (int)sizeof( path ))
		return NULL;
	return path;
}

static bool ParseIntegerSetting(const char *line, const char *key, int *value)
{
	size_t n = strlen(key);
	char *end;
	long parsed;
	if (strncmp(line, key, n)) return false;
	errno = 0;
	parsed = strtol(line + n, &end, 10);
	if (end == line + n || errno || parsed < 20 || parsed > 100
		|| (*end != '\n' && *end != '\r' && *end != 0))
		return false;
	if (*end == '\r' && end[1] != '\n' && end[1] != 0) return false;
	*value = (int)parsed;
	return true;
}

static bool ParseGuiFontSizeSetting(const char *line, int *value)
{
	const char *key = "gui_font_size=";
	size_t n = strlen(key);
	char *end;
	long parsed;
	if (strncmp(line, key, n)) return false;
	errno = 0;
	parsed = strtol(line + n, &end, 10);
	if (end == line + n || errno || parsed < 14 || parsed > 30
		|| (*end != '\n' && *end != '\r' && *end != 0))
		return false;
	if (*end == '\r' && end[1] != '\n' && end[1] != 0) return false;
	*value = (int)parsed;
	return true;
}

static bool ParseReadingFontSetting(const char *line, char *value, size_t capacity)
{
	const char *key = "reading_font=";
	size_t n = strlen(key), length;
	const char *end;
	if (strncmp(line, key, n)) return false;
	end = line + strlen(line);
	while (end > line + n && (end[-1] == '\n' || end[-1] == '\r')) end--;
	length = (size_t)(end - (line + n));
	if (!length || length >= capacity) return false;
	memcpy(value, line + n, length);
	value[length] = 0;
	return true;
}

static bool ParseReadingFontSizeSetting(const char *line, int *value)
{
	const char *key = "reading_font_size=";
	size_t n = strlen(key);
	char *end;
	long parsed;
	if (strncmp(line, key, n)) return false;
	errno = 0;
	parsed = strtol(line + n, &end, 10);
	if (end == line + n || errno || parsed < 8 || parsed > 32
		|| (*end != '\n' && *end != '\r' && *end != 0))
		return false;
	if (*end == '\r' && end[1] != '\n' && end[1] != 0) return false;
	*value = (int)parsed;
	return true;
}

static bool ParseBooleanSetting( const char *line, const char *key, bool *value )
{
	size_t n = strlen( key );
	if (strncmp( line, key, n ))
		return false;
	if ((line[n] == '0' || line[n] == '1')
		&& (line[n + 1] == '\n' || line[n + 1] == 0
			|| (line[n + 1] == '\r' && (line[n + 2] == '\n' || line[n + 2] == 0))))
	{
		*value = line[n] == '1';
		return true;
	}
	return false;
}

void	ErmReader_LoadSettings( ErmReader_RTD *rtd )
{
	FILE	*file;
	char	*path = SettingsPath();
	char	line[128];
	bool side_by_side, spread_vertical, cover_page_offset;
	
	if (!rtd || !path)
		return;
	
	side_by_side = rtd->side_by_side != 0;
	spread_vertical = rtd->spread_vertical;
	cover_page_offset = rtd->cover_page_offset;
	file = fopen( path, "r" );
	if (!file)
		return;
	
	while (fgets( line, sizeof( line ), file ))
	{
		(void)ParseBooleanSetting( line, "night=", &rtd->night );
		(void)ParseBooleanSetting( line, "right_to_left=", &rtd->right_to_left );
		(void)ParseBooleanSetting( line, "side_by_side=", &side_by_side );
		(void)ParseBooleanSetting( line, "spread_vertical=", &spread_vertical );
		(void)ParseBooleanSetting( line, "cover_page_offset=", &cover_page_offset );
		(void)ParseBooleanSetting( line, "xbox_layout=", &rtd->xbox_layout );
		(void)ParseBooleanSetting( line, "face_buttons_rotate=", &rtd->face_buttons_rotate );
		(void)ParseIntegerSetting(line, "toc_panel_width=", &rtd->toc_panel_width);
		(void)ParseIntegerSetting(line, "help_panel_width=", &rtd->help_panel_width);
		(void)ParseGuiFontSizeSetting(line, &rtd->gui_font_size);
		(void)ParseReadingFontSizeSetting(line, &rtd->reading_font_size);
		(void)ParseReadingFontSetting(line, rtd->reading_font, sizeof(rtd->reading_font));
	}
	
	fclose( file );
	rtd->side_by_side = side_by_side ? 1 : 0;
	rtd->spread_vertical = spread_vertical;
	rtd->cover_page_offset = cover_page_offset;
	return;
}

void	ErmReader_SaveSettings( ErmReader_RTD *rtd )
{
	char	*path = SettingsPath();
	char	content[512];
	
	if (!rtd || !path)
		return;
	
	{
		int written = snprintf(content, sizeof(content),
			"night=%d\nright_to_left=%d\nside_by_side=%d\nspread_vertical=%d\ncover_page_offset=%d\nxbox_layout=%d\nface_buttons_rotate=%d\ntoc_panel_width=%d\nhelp_panel_width=%d\ngui_font_size=%d\nreading_font_size=%d\nreading_font=%s\n",
			rtd->night ? 1 : 0, rtd->right_to_left ? 1 : 0,
			rtd->side_by_side ? 1 : 0, rtd->spread_vertical ? 1 : 0,
			rtd->cover_page_offset ? 1 : 0,
			rtd->xbox_layout ? 1 : 0, rtd->face_buttons_rotate ? 1 : 0,
			rtd->toc_panel_width, rtd->help_panel_width,
			rtd->gui_font_size, rtd->reading_font_size,
			rtd->reading_font);
		if (written < 0 || (size_t)written >= sizeof(content))
			return;
	}
	AtomicWriteText(path, content);
	return;
}

double	ErmReader_Fit( ErmReader_Document *doc, int w, int h )
{
	double	pwidth, pheight;
	
	if (doc->fit_method == NATURAL)
		return 1;
	
	if (doc->rotation % 2)
		ErmReader_PageSize( doc, doc->page_cur, &pheight, &pwidth );
	else
		ErmReader_PageSize( doc, doc->page_cur, &pwidth, &pheight );
	
	if (!isfinite(pwidth) || !isfinite(pheight) || pwidth <= 0 || pheight <= 0)
		return 1;

	if (doc->fit_method == WIDTH)
		return w / pwidth;
	else if (doc->fit_method == HEIGHT)
		return h / pheight;
	else if (doc->fit_method == PAGE)
		return (w / pwidth <= h / pheight) ? w / pwidth : h / pheight;
	
	return 1;
}

/* Calculate fit in the unrotated logical page coordinate system used by the
 * SDL renderer, without changing the document's saved reader rotation. */
double ErmReader_FitLogical( ErmReader_Document *doc, int w, int h )
{
	ErmReader_Document logical_doc;

	if (!doc)
		return 1;
	logical_doc = *doc;
	logical_doc.rotation = 0;
	return ErmReader_Fit( &logical_doc, w, h );
}

