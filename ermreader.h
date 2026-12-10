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
/* This Green-derived header retains its original GPL-3.0 terms.
 * The combined ermReader application is distributed under AGPL-3.0-only;
 * see LICENSE and README.md. The original copyright notice is preserved.
 * ermReader modifications and adaptation: 2026; distributed as part of
 * the AGPL-3.0-only application. Original Green attribution is retained.
 */
#ifndef __ERMREADER_H__
#define __ERMREADER_H__
#include <stdbool.h>
#include "document_backend.h"

#define ERMREADER_FULLSCREEN 0x0001

typedef enum { NATURAL, WIDTH, HEIGHT, PAGE } ErmReader_FitMethod;

/* Stable process exit codes; see README.md. */
#define ERMREADER_EXIT_USAGE 1
#define ERMREADER_EXIT_FILE_NOT_FOUND 2
#define ERMREADER_EXIT_FILE_UNREADABLE 3
#define ERMREADER_EXIT_INVALID_DOCUMENT 4
#define ERMREADER_EXIT_PASSWORD_REQUIRED 5
#define ERMREADER_EXIT_OPEN_ERROR 6
#define ERMREADER_EXIT_SDL_INIT 7
#define ERMREADER_EXIT_DISPLAY 8
#define ERMREADER_EXIT_RENDER 9
#define ERMREADER_EXIT_EVENT 10
#define ERMREADER_EXIT_RESIZE 11
#define ERMREADER_EXIT_EXPORT 12
typedef struct { unsigned char r, g, b, a; } ErmReader_RGBA;
typedef struct {
	db_doc *doc;
	char *uri;
	int page_count, page_cur, xoffset, yoffset;
	int rotation;
	ErmReader_FitMethod fit_method;
	double finescale;
	/* Version-4 saved progress, applied after the first viewport layout. */
	double restore_progress;
	bool has_restore_progress;
} ErmReader_Document;
typedef struct {
	unsigned short flags;
	ErmReader_Document *doc;
	ErmReader_RGBA c_background;
	ErmReader_FitMethod fit_method;
	double step, zoomstep;
	unsigned char side_by_side;
	bool night;
	bool right_to_left;
	bool spread_vertical;
	bool cover_page_offset;
	/* Controller face-button convention; false = Nintendo, true = Xbox. */
	bool xbox_layout;
	/* Rotate face-button bindings with the reader rotation; D-pad always rotates. */
	bool face_buttons_rotate;
	/* Persistent overlay widths as percentages of the viewport. */
	int toc_panel_width;
	int help_panel_width;
	/* Shared UI font size in framebuffer pixels (independent of reading text). */
	int gui_font_size;
	/* Reflowable book typography, in MuPDF points. */
	int reading_font_size;
	char reading_font[128];
	/* Explicit command-line startup overrides; applied after restoring document state. */
	int startup_rotation;
	bool startup_rotation_set;
	bool fit_method_set;
	int display_rotation;
} ErmReader_RTD;

db_open_result ErmReader_Open(ErmReader_RTD *rtd, const char *filename, char *message, size_t message_size);
int ErmReader_SDL_Main(ErmReader_RTD *rtd);
void ErmReader_Close(ErmReader_RTD *rtd);
void ErmReader_SaveAllLastPages(ErmReader_RTD *rtd);
void ErmReader_SaveDocumentState(ErmReader_Document *doc);
void ErmReader_LoadSettings(ErmReader_RTD *rtd);
void ErmReader_SaveSettings(ErmReader_RTD *rtd);
void ErmReader_LogMessage(const char *message);
const char *ErmReader_GetDataDirectory(void);
double ErmReader_Fit(ErmReader_Document *doc, int width, int height);
double ErmReader_FitLogical(ErmReader_Document *doc, int width, int height);

inline static int ErmReader_IsDocValid(ErmReader_RTD *rtd) { return rtd && rtd->doc; }
inline static void ErmReader_PageSize(ErmReader_Document *doc, int page, double *w, double *h)
{
	float fw = 1, fh = 1;
	if (db_page_size(doc->doc, page, &fw, &fh)) { fw = 612; fh = 792; }
	*w = fw; *h = fh;
}
inline static int ErmReader_GotoPage(ErmReader_Document *doc, int page, bool set_offset)
{
	if (page < 0 || page >= doc->page_count) return 0;
	doc->page_cur = page;
	if (set_offset) doc->xoffset = doc->yoffset = 0;
	return 1;
}
inline static void ErmReader_RotateRight(ErmReader_Document *doc)
{
	doc->rotation = (doc->rotation + 1) % 4;
}
inline static void ErmReader_RotateLeft(ErmReader_Document *doc)
{
	doc->rotation = (doc->rotation + 3) % 4;
}
#endif /* __ERMREADER_H__ */
