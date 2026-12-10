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

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <limits.h>
#include <stdint.h>
/* SDL2 installations differ on whether the SDL2 directory itself is
 * part of the include path. Support both layouts without source changes. */
#if defined(__has_include)
# if __has_include(<SDL.h>)
#  include <SDL.h>
#  include <SDL_gamecontroller.h>
# elif __has_include(<SDL2/SDL.h>)
#  include <SDL2/SDL.h>
#  include <SDL2/SDL_gamecontroller.h>
# else
#  error "SDL2 headers not found; check SDL2_CONFIG --cflags"
# endif
#else
# include <SDL.h>
# include <SDL_gamecontroller.h>
#endif
#include "ermreader.h"

#ifndef ERMREADER_VERSION
#define ERMREADER_VERSION "unknown"
#endif


#define FLAG_QUIT	0x0001
#define FLAG_RENDER	0x0002
#define FLAG_OVERLAY	0x0004


typedef enum
{
	NORMAL, TOC, HELP, MAIN_MENU, OPTIONS
} RState;

static RState	g_state = NORMAL;
static RState g_help_return_state = NORMAL;
static void CloseCurrentFile(ErmReader_RTD *rtd, unsigned short *flags);

typedef struct TOCNode
{
	char	*title;
	int	page;
		// 0-based page index, -1 if none
	bool	open;
	int	n_children;
	struct TOCNode	**children;
	
}	TOCNode;

typedef struct
{
	TOCNode	*node;
	int	depth;
	
}	TOCEntry;

static TOCNode	*g_toc = NULL;
static TOCEntry	*g_toc_entries = NULL;
static int	g_toc_count = 0, g_toc_sel = 0;
static bool	g_toc_active = false;

/* Tap Select for the TOC; hold it as the hotkey for reader shortcuts. */
static bool	g_select_button_held = false;
static bool	g_select_chord_used = false;
/* Face-button zoom repeats while held; a short press still zooms once. */
static int	g_zoom_button = -1;
static bool	g_zoom_repeated = false;
static Uint32	g_zoom_next = 0;
#define ZOOM_REPEAT_DELAY_MS	300
#define ZOOM_REPEAT_RATE_MS	100
/* L2/R2 are optional trigger-axis bindings. */
static bool	g_l2_held = false;
static bool	g_r2_held = false;

/* Physical display mounting correction, independent of document rotation. */
static int	g_display_rotation = 0;

/* Hold D-pad to repeat reading scroll or TOC/help navigation. */
static int	g_list_nav_dir = 0;
static int	g_list_nav_button = -1;
static Uint32	g_list_nav_next = 0;
#define LIST_NAV_DELAY_MS	300
#define LIST_NAV_RATE_MS	100
#define PAGE_INDICATOR_DURATION_MS	1200
#define ACTION_OVERLAY_DURATION_MS	1400
static int	g_page_indicator_page = -1;
static Uint32	g_page_indicator_until = 0;
static int	g_page_indicator_pending = 0;
static char	g_action_message[80] = "";
static Uint32	g_action_message_until = 0;
/* SDL presents the logical content framebuffer with one final transform. */
static int	g_reader_rotation = 0;

static bool	g_help_active = false;
static int g_main_menu_selection = 0;
static int g_options_selection = 0;
static int g_gui_font_size = 21;

/* Shared interface scale: 21 px is the original baseline. */
static int GuiScale(int value)
{
	int size = g_gui_font_size > 0 ? g_gui_font_size : 21;
	return (value * size + 10) / 21;
}

static bool	g_has_presented_frame = false;
static bool	g_rendered_content_this_frame = false;
static int	g_help_scroll = 0;

static const char	*g_help_lines[] = {
	"Game controller controls",
	"",
	"D-pad          Scroll / navigate; hold to repeat",
	"A              Cycle fit: width / height / page; select TOC entry",
	"Select+Left    Previous reading font",
	"Select+Right   Next reading font",
	"X / Y          Zoom in / zoom out",
	"L1 / R1        Previous / next in reading order",
	"L2 / R2        Jump -10 / +10 pages (optional)",
	"Start          Open main menu",
	"TOC: L1/R1 narrow/widen; Help: L1/R1 widen/narrow (20-100%)",
	"Select         Tap: table of contents / hold: Hotkey",
	"B              Exit reader / close menu or panel",
	"Guide          Exit / dismiss overlay (optional)",
	"",
	"Reader shortcuts (hold Select in reading view)",
	"",
	"Hotkey+Up      Increase reading font size",
	"Hotkey+Down    Decrease reading font size",
	"Hotkey+Left    Previous reading font",
	"Hotkey+Right   Next reading font",
	"Hotkey+B       Toggle night mode",
	"Hotkey+X       Toggle cover-page offset",
	"Hotkey+L1      Toggle dual-page mode",
	"Hotkey+R1      Toggle right-to-left manga reading",
	"",
	"Reading behaviour",
	"",
	"Hold D-pad to repeat scrolling",
	"Default scroll step: 90% of viewport",
	"Page/spread number appears briefly after navigation",
	"Dual-page mode pairs consecutive pages where possible",
	"Cover offset: page 1 alone, then 2-3, 4-5, etc.",
	"Rotate the reader to match the handheld orientation",
	"",
	"In document TOC",
	"",
	"Up/Down        Move selection",
	"Left/Right     Collapse / expand sections",
	"A              Jump to selected section",
	"B / Select     Close TOC",
	"Start          Close TOC",
	"",
	"Optional controls",
	"",
	"Layout: -controller-layout=nintendo|xbox",
	"Rotate face buttons: -face-button-rotation (default: off)",
	"L2 / R2        Page jumps (if supported)",
	"",
	"About ermReader",
	"Version " ERMREADER_VERSION,
	"License: AGPL-3.0-only",
};
#define HELP_LINE_COUNT	((int)(sizeof( g_help_lines ) / sizeof( g_help_lines[0] )))
#define HELP_SECTION_COUNT 6
static bool g_help_section_open[HELP_SECTION_COUNT] = { false, false, false, false, false, false };
static int g_help_selected = 0;

static int HelpSectionForLine(int line)
{
	const char *title = g_help_lines[line];
	if (!strcmp(title, "Game controller controls")) return 0;
	if (!strcmp(title, "Reader shortcuts")) return 1;
	if (!strcmp(title, "Reading behaviour")) return 2;
	if (!strcmp(title, "In document TOC")) return 3;
	if (!strcmp(title, "Optional controls")) return 4;
	if (!strcmp(title, "About ermReader")) return 5;
	return -1;
}

static int HelpLineIsVisible(int line)
{
	int i, section = -1;
	for (i = line; i >= 0; i--)
	{
		section = HelpSectionForLine(i);
		if (section >= 0)
			break;
	}
	return section < 0 || g_help_section_open[section] || HelpSectionForLine(line) >= 0;
}

static int HelpVisibleLineCount(void)
{
	int i, count = 0;
	for (i = 0; i < HELP_LINE_COUNT; i++)
		if (HelpLineIsVisible(i))
			count++;
	return count;
}

static int HelpLineAtVisibleIndex(int index)
{
	int i, visible = 0;
	for (i = 0; i < HELP_LINE_COUNT; i++)
	{
		if (!HelpLineIsVisible(i))
			continue;
		if (visible++ == index)
			return i;
	}
	return -1;
}


static SDL_Surface *DrawSurface(void);
static Uint8 *DstPixel(SDL_Surface *d, int lx, int ly);
void DrawString(SDL_Surface *display, int x, int y, const char *str, Uint32 color);

typedef struct {
	SDL_Surface *surface;
	db_text_item item;
	char *owned_text;
	int background_padding_left, background_padding_right;
	int background_y_offset, background_height;
	Uint32 background_color;
	int highlight_x, highlight_width, highlight_height;
	Uint32 highlight_color;
} PendingUIText;

static PendingUIText *g_pending_ui_text;
static int g_pending_ui_text_count;
static int g_pending_ui_text_capacity;

static void QueueUIText(SDL_Surface *display, int x, int y, int max_width,
	int line_height, int font_size, const char *text, Uint8 r, Uint8 g, Uint8 b);
static void FlushUIText(SDL_Surface *display, db_doc *doc);
static void DrawStringBitmap(SDL_Surface *display, int x, int y,
	const char *str, Uint32 color);
static void DrawUtf8Bitmap(SDL_Surface *display, int x, int y, int max_w,
	int line_h, const char *utf8, Uint8 r, Uint8 g, Uint8 b);

/* Combined-spread geometry: offsets are device pixels from the spread's
 * leading top-left corner, allowing either page to move across the viewport. */

static RState	OpenHelpPanel( unsigned short *flags );
static void	RenderHelp( SDL_Surface *display, ErmReader_RTD *rtd );
static void RenderHelpContent(SDL_Surface *display, ErmReader_RTD *rtd);
static void RenderMainMenu(SDL_Surface *display);
static void RenderOptionsPanel(SDL_Surface *display, ErmReader_RTD *rtd);
static RState MainMenuInput(ErmReader_RTD *rtd, Uint8 button, unsigned short *flags);
static RState OptionsInput(ErmReader_RTD *rtd, Uint8 button, unsigned short *flags);

static void RenderHelp(SDL_Surface *display, ErmReader_RTD *rtd)
{
	if (g_help_active)
		RenderHelpContent(display, rtd);
}

static RState	HelpInput( ErmReader_RTD *rtd, Uint8 button, unsigned short *flags );
static int	HelpMaxScrollForHeight( int height );

/* ---- SDL2 display ----
 * PDF drawing goes into g_fb, an off-screen XRGB8888 surface. Overlay drawing
 * stays on a separate ARGB layer. Present() uploads only layers dirtied by the
 * current invalidation; display_rotation rotates both layers together. */
static SDL_Window	*g_window = NULL;
static SDL_Renderer	*g_renderer = NULL;
static SDL_Texture	*g_texture = NULL;
static SDL_Surface	*g_fb = NULL;
/* Logical-PDF UI is kept on its own layer. Both layers receive the same final rotation. */
static SDL_Surface	*g_overlay_fb = NULL;
static SDL_Texture	*g_overlay_texture = NULL;
static bool g_overlay_visible = false;

static SDL_Surface	*DrawSurface( void )
{
	return g_fb;
}

static void	DestroyFramebuffer( void )
{
	if (g_texture)
		SDL_DestroyTexture( g_texture );
	if (g_fb)
		SDL_FreeSurface( g_fb );
	if (g_overlay_texture)
		SDL_DestroyTexture( g_overlay_texture );
	if (g_overlay_fb)
		SDL_FreeSurface( g_overlay_fb );
	g_texture = NULL;
	g_fb = NULL;
	g_overlay_texture = NULL;
	g_overlay_fb = NULL;
	g_overlay_visible = false;
}

/* (Re)create the framebuffer and its texture; 0 on success */
static int	CreateFramebuffer( int w, int h )
{
	DestroyFramebuffer();
	g_fb = SDL_CreateRGBSurfaceWithFormat( 0, w, h, 32, SDL_PIXELFORMAT_XRGB8888 );
	if (!g_fb)
		return -1;
	g_texture = SDL_CreateTexture( g_renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, w, h );
	if (!g_texture)
	{
		DestroyFramebuffer();
		return -1;
	}
	{
		g_overlay_fb = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
		g_overlay_texture = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_ARGB8888,
			SDL_TEXTUREACCESS_STREAMING, w, h);
		if (!g_overlay_fb || !g_overlay_texture
			|| SDL_SetTextureBlendMode(g_overlay_texture, SDL_BLENDMODE_BLEND) != 0)
		{
			DestroyFramebuffer();
			return -1;
		}
	}
	return 0;
}

static Uint8	*DstPixel( SDL_Surface *d, int lx, int ly )
{
	return (Uint8 *)d->pixels + ly * d->pitch + lx * d->format->BytesPerPixel;
}

/* PDF content and UI are composed in logical coordinates. Present() applies
 * the same final reader/display rotation to both layers. */
static void	Present( bool content_dirty, bool overlay_dirty )
{
	int ow, oh;
	SDL_Rect dst;
	double angle = (double)(((g_reader_rotation + g_display_rotation) & 3) * 90);
	if (!g_fb || !g_texture)
		return;
	if (content_dirty)
		SDL_UpdateTexture(g_texture, NULL, g_fb->pixels, g_fb->pitch);
	SDL_RenderClear(g_renderer);
	if (SDL_GetRendererOutputSize(g_renderer, &ow, &oh) == 0)
	{
		dst.w = g_fb->w;
		dst.h = g_fb->h;
		dst.x = (ow - dst.w) / 2;
		dst.y = (oh - dst.h) / 2;
		SDL_RenderCopyEx(g_renderer, g_texture, NULL, &dst, angle, NULL,
			SDL_FLIP_NONE);
		/* UI follows reader rotation. */
		if (overlay_dirty && g_overlay_visible && g_overlay_fb && g_overlay_texture)
		{
			SDL_UpdateTexture(g_overlay_texture, NULL, g_overlay_fb->pixels,
				g_overlay_fb->pitch);
		}
		if (g_overlay_visible && g_overlay_texture)
			SDL_RenderCopyEx(g_renderer, g_overlay_texture, NULL, &dst, angle,
				NULL, SDL_FLIP_NONE);
	}
	SDL_RenderPresent(g_renderer);
}

// Simple 5x7 bitmap font for basic ASCII characters (32-126)
// Each character is represented by 7 bytes, one per row
static const unsigned char bitmap_font[][7] = {
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00}, // 32: space
	{0x04,0x04,0x04,0x04,0x00,0x04,0x00}, // 33: !
	{0x0A,0x0A,0x00,0x00,0x00,0x00,0x00}, // 34: "
	{0x0A,0x1F,0x0A,0x0A,0x1F,0x0A,0x00}, // 35: #
	{0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04}, // 36: $
	{0x18,0x19,0x02,0x04,0x08,0x13,0x03}, // 37: %
	{0x0C,0x12,0x14,0x08,0x15,0x12,0x0D}, // 38: &
	{0x04,0x04,0x00,0x00,0x00,0x00,0x00}, // 39: '
	{0x02,0x04,0x08,0x08,0x08,0x04,0x02}, // 40: (
	{0x08,0x04,0x02,0x02,0x02,0x04,0x08}, // 41: )
	{0x00,0x04,0x15,0x0E,0x15,0x04,0x00}, // 42: *
	{0x00,0x04,0x04,0x1F,0x04,0x04,0x00}, // 43: +
	{0x00,0x00,0x00,0x00,0x04,0x04,0x08}, // 44: ,
	{0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, // 45: -
	{0x00,0x00,0x00,0x00,0x00,0x04,0x00}, // 46: .
	{0x01,0x02,0x04,0x08,0x10,0x00,0x00}, // 47: /
	{0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, // 48: 0
	{0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, // 49: 1
	{0x0E,0x11,0x01,0x06,0x08,0x10,0x1F}, // 50: 2
	{0x0E,0x11,0x01,0x06,0x01,0x11,0x0E}, // 51: 3
	{0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, // 52: 4
	{0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, // 53: 5
	{0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, // 54: 6
	{0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, // 55: 7
	{0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, // 56: 8
	{0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, // 57: 9
	{0x00,0x04,0x00,0x00,0x04,0x00,0x00}, // 58: :
	{0x00,0x04,0x00,0x00,0x04,0x04,0x08}, // 59: ;
	{0x02,0x04,0x08,0x10,0x08,0x04,0x02}, // 60: <
	{0x00,0x00,0x1F,0x00,0x1F,0x00,0x00}, // 61: =
	{0x08,0x04,0x02,0x01,0x02,0x04,0x08}, // 62: >
	{0x0E,0x11,0x01,0x02,0x04,0x00,0x04}, // 63: ?
	{0x0E,0x11,0x17,0x15,0x17,0x10,0x0E}, // 64: @	{0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, // 65: A	{0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, // 66: B	{0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, // 67: C
	{0x1E,0x11,0x11,0x11,0x11,0x11,0x1E}, // 68: D
	{0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, // 69: E
	{0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, // 70: F
	{0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, // 71: G
	{0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, // 72: H
	{0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, // 73: I
	{0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, // 74: J
	{0x11,0x12,0x14,0x18,0x14,0x12,0x11}, // 75: K
	{0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, // 76: L
	{0x11,0x1B,0x15,0x11,0x11,0x11,0x11}, // 77: M
	{0x11,0x19,0x15,0x13,0x11,0x11,0x11}, // 78: N
	{0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, // 79: O
	{0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, // 80: P
	{0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, // 81: Q
	{0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, // 82: R
	{0x0E,0x11,0x10,0x0E,0x01,0x11,0x0E}, // 83: S
	{0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, // 84: T
	{0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, // 85: U
	{0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, // 86: V
	{0x11,0x11,0x11,0x15,0x15,0x1B,0x11}, // 87: W
	{0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, // 88: X
	{0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, // 89: Y
	{0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, // 90: Z
	{0x0E,0x08,0x08,0x08,0x08,0x08,0x0E}, // 91: [
	{0x10,0x08,0x04,0x02,0x01,0x00,0x00}, // 92: backslash
	{0x0E,0x02,0x02,0x02,0x02,0x02,0x0E}, // 93: ]
	{0x04,0x0A,0x11,0x00,0x00,0x00,0x00}, // 94: ^
	{0x00,0x00,0x00,0x00,0x00,0x00,0x1F}, // 95: _
	{0x08,0x04,0x00,0x00,0x00,0x00,0x00}, // 96: `
	{0x00,0x00,0x0E,0x01,0x0F,0x11,0x0F}, // 97: a
	{0x10,0x10,0x16,0x19,0x11,0x11,0x1E}, // 98: b
	{0x00,0x00,0x0E,0x10,0x10,0x11,0x0E}, // 99: c
	{0x01,0x01,0x0D,0x13,0x11,0x11,0x0F}, // 100: d
	{0x00,0x00,0x0E,0x11,0x1F,0x10,0x0E}, // 101: e
	{0x06,0x09,0x08,0x1C,0x08,0x08,0x08}, // 102: f
	{0x00,0x0F,0x11,0x11,0x0F,0x01,0x0E}, // 103: g
	{0x10,0x10,0x16,0x19,0x11,0x11,0x11}, // 104: h
	{0x04,0x00,0x0C,0x04,0x04,0x04,0x0E}, // 105: i
	{0x02,0x00,0x06,0x02,0x02,0x12,0x0C}, // 106: j
	{0x10,0x10,0x12,0x14,0x18,0x14,0x12}, // 107: k
	{0x0C,0x04,0x04,0x04,0x04,0x04,0x0E}, // 108: l
	{0x00,0x00,0x1A,0x15,0x15,0x11,0x11}, // 109: m
	{0x00,0x00,0x16,0x19,0x11,0x11,0x11}, // 110: n
	{0x00,0x00,0x0E,0x11,0x11,0x11,0x0E}, // 111: o
	{0x00,0x00,0x1E,0x11,0x1E,0x10,0x10}, // 112: p
	{0x00,0x00,0x0D,0x13,0x0F,0x01,0x01}, // 113: q
	{0x00,0x00,0x16,0x19,0x10,0x10,0x10}, // 114: r
	{0x00,0x00,0x0E,0x10,0x0E,0x01,0x1E}, // 115: s
	{0x08,0x08,0x1C,0x08,0x08,0x09,0x06}, // 116: t
	{0x00,0x00,0x11,0x11,0x11,0x13,0x0D}, // 117: u
	{0x00,0x00,0x11,0x11,0x11,0x0A,0x04}, // 118: v
	{0x00,0x00,0x11,0x11,0x15,0x15,0x0A}, // 119: w
	{0x00,0x00,0x11,0x0A,0x04,0x0A,0x11}, // 120: x
	{0x00,0x00,0x11,0x11,0x0F,0x01,0x0E}, // 121: y
	{0x00,0x00,0x1F,0x02,0x04,0x08,0x1F}, // 122: z
	{0x06,0x08,0x08,0x10,0x08,0x08,0x06}, // 123: {
	{0x04,0x04,0x04,0x00,0x04,0x04,0x04}, // 124: |
	{0x0C,0x02,0x02,0x01,0x02,0x02,0x0C}, // 125: }
	{0x00,0x08,0x15,0x02,0x00,0x00,0x00}  // 126: ~
};


// Emergency ASCII-only fallback, used only if MuPDF's UI text render fails.
static void DrawCharBitmap(SDL_Surface *display, int x, int y, char c, Uint32 color)
{
	SDL_Rect pixel;
	int row, col;
	unsigned char bits;

	if (c < 32 || c > 126)
		return;
	const unsigned char *char_bitmap = bitmap_font[c - 32];
	pixel.w = 2;
	pixel.h = 2;
	for (row = 0; row < 7; row++) {
		bits = char_bitmap[row];
		for (col = 0; col < 5; col++) {
			if (bits & (1 << (4 - col))) {
				pixel.x = x + col * 2;
				pixel.y = y + row * 2;
				SDL_FillRect(display, &pixel, color);
			}
		}
	}
}

static void DrawStringBitmap(SDL_Surface *display, int x, int y,
	const char *str, Uint32 color)
{
	int i;
	for (i = 0; str && str[i] != '\0'; i++)
		DrawCharBitmap(display, x + i * 12, y, str[i], color);
}

static void DrawUtf8Bitmap(SDL_Surface *display, int x, int y, int max_w,
	int line_h, const char *utf8, Uint8 r, Uint8 g, Uint8 b)
{
	const unsigned char *p = (const unsigned char *)utf8;
	char buf[256];
	int max_chars, n = 0;

	if (!utf8 || !*utf8 || max_w < 12 || line_h < 8)
		return;
	max_chars = max_w / 12;
	if (max_chars > (int)sizeof(buf) - 1)
		max_chars = (int)sizeof(buf) - 1;
	while (*p && n < max_chars) {
		if (*p < 0x80) {
			buf[n++] = (*p >= 32 && *p < 127) ? (char)*p : ' ';
			p++;
		} else {
			buf[n++] = '?';
			p++;
			while ((*p & 0xC0) == 0x80)
				p++;
		}
	}
	if (*p && n >= 3)
		buf[n-1] = buf[n-2] = buf[n-3] = '.';
	buf[n] = 0;
	DrawStringBitmap(display, x, y, buf,
		SDL_MapRGB(display->format, r, g, b));
}

static void QueueUIText(SDL_Surface *display, int x, int y, int max_width,
	int line_height, int font_size, const char *text, Uint8 r, Uint8 g, Uint8 b)
{
	SDL_Rect clip;
	PendingUIText *grown;
	char *copy;
	int right, bottom;

	if (!display || !text || !*text || line_height <= 0)
		return;
	SDL_GetClipRect(display, &clip);
	right = clip.x + clip.w;
	bottom = clip.y + clip.h;
	if (x < clip.x || y < clip.y || x >= right || y >= bottom)
		return;
	if (max_width <= 0 || max_width > right - x)
		max_width = right - x;
	if (line_height > bottom - y)
		line_height = bottom - y;
	if (max_width <= 0 || line_height <= 0)
		return;
	copy = strdup(text);
	if (!copy) {
		DrawUtf8Bitmap(display, x, y, max_width, line_height, text, r, g, b);
		return;
	}
	if (g_pending_ui_text_count == g_pending_ui_text_capacity) {
		int capacity = g_pending_ui_text_capacity
			? g_pending_ui_text_capacity * 2 : 32;
		grown = realloc(g_pending_ui_text,
			(size_t)capacity * sizeof(*grown));
		if (!grown) {
			free(copy);
			DrawUtf8Bitmap(display, x, y, max_width, line_height, text, r, g, b);
			return;
		}
		g_pending_ui_text = grown;
		g_pending_ui_text_capacity = capacity;
	}
	{
		PendingUIText *pending = &g_pending_ui_text[g_pending_ui_text_count++];
		pending->surface = display;
		pending->owned_text = copy;
		pending->item.text = copy;
		pending->item.x = x;
		pending->item.y = y;
		pending->item.max_width = max_width;
		pending->item.line_height = line_height;
		pending->item.font_size = font_size;
		pending->item.r = r;
		pending->item.g = g;
		pending->item.b = b;
		pending->background_padding_left = 0;
		pending->background_padding_right = 0;
		pending->background_y_offset = 0;
		pending->background_height = 0;
		pending->background_color = 0;
		pending->highlight_x = pending->highlight_width = pending->highlight_height = 0;
		pending->highlight_color = 0;
	}
}

static void QueueUITextWithBackground(SDL_Surface *display, int x, int y,
	int max_width, int line_height, int font_size, const char *text,
	Uint8 r, Uint8 g, Uint8 b, int pad_left, int pad_right,
	int y_offset, int box_height, Uint32 background_color)
{
	int before = g_pending_ui_text_count;

	QueueUIText(display, x, y, max_width, line_height, font_size,
		text, r, g, b);
	if (g_pending_ui_text_count > before) {
		PendingUIText *pending = &g_pending_ui_text[g_pending_ui_text_count - 1];
		pending->background_padding_left = pad_left;
		pending->background_padding_right = pad_right;
		pending->background_y_offset = y_offset;
		pending->background_height = box_height;
		pending->background_color = background_color;
	}
}

/* TOC and Help share this glyph-measured row-highlight path. */
static void QueueUITextWithRowHighlight(SDL_Surface *display, int x, int y,
	int max_width, int line_height, int font_size, const char *text,
	Uint8 r, Uint8 g, Uint8 b, int highlight_x, int highlight_width,
	int highlight_height, Uint32 highlight_color)
{
	int before = g_pending_ui_text_count;

	QueueUIText(display, x, y, max_width, line_height, font_size,
		text, r, g, b);
	if (g_pending_ui_text_count > before) {
		PendingUIText *pending = &g_pending_ui_text[g_pending_ui_text_count - 1];
		pending->highlight_x = highlight_x;
		pending->highlight_width = highlight_width;
		pending->highlight_height = highlight_height;
		pending->highlight_color = highlight_color;
	} else if (display && highlight_width > 0 && highlight_height > 0) {
		/* QueueUIText already used the bitmap fallback. Redraw it over the
		 * highlight so the fallback preserves the same text-on-top layering. */
		SDL_Rect box = {
			highlight_x, (y * 4 + 2) / 3,
			highlight_width, highlight_height
		};
		SDL_FillRect(display, &box, highlight_color);
		DrawUtf8Bitmap(display, x, y, max_width, line_height, text, r, g, b);
	}
}

static SDL_Surface *g_cached_ui_surface;
static unsigned long long g_cached_ui_hash;
static int g_cached_ui_width, g_cached_ui_height, g_cached_ui_count;

static unsigned long long UIHashBytes(unsigned long long hash, const void *data, size_t length)
{
	const unsigned char *p = (const unsigned char *)data;
	size_t i;
	for (i = 0; i < length; i++) { hash ^= p[i]; hash *= 1099511628211ULL; }
	return hash;
}

static unsigned long long UIHashItems(const db_text_item *items, int count, int width, int height)
{
	unsigned long long hash = 1469598103934665603ULL;
	int i;
	hash = UIHashBytes(hash, &width, sizeof(width));
	hash = UIHashBytes(hash, &height, sizeof(height));
	hash = UIHashBytes(hash, &count, sizeof(count));
	for (i = 0; i < count; i++) {
		const db_text_item *item = &items[i];
		hash = UIHashBytes(hash, &item->x, sizeof(item->x));
		hash = UIHashBytes(hash, &item->y, sizeof(item->y));
		hash = UIHashBytes(hash, &item->max_width, sizeof(item->max_width));
		hash = UIHashBytes(hash, &item->line_height, sizeof(item->line_height));
		hash = UIHashBytes(hash, &item->font_size, sizeof(item->font_size));
		hash = UIHashBytes(hash, &item->r, sizeof(item->r));
		hash = UIHashBytes(hash, &item->g, sizeof(item->g));
		hash = UIHashBytes(hash, &item->b, sizeof(item->b));
		if (item->text) hash = UIHashBytes(hash, item->text, strlen(item->text) + 1);
	}
	return hash;
}

static void FlushUIText(SDL_Surface *display, db_doc *doc)
{
	db_text_item *items = NULL;
	unsigned char *rgba = NULL;
	SDL_Surface *source = NULL, *rendered = NULL;
	int count = 0, i, out = 0, stride = 0, result = -1;
	int text_width;
	unsigned long long hash = 0;

	if (!display || !g_pending_ui_text_count) return;
	text_width = display->w;
	for (i = 0; i < g_pending_ui_text_count; i++)
		if (g_pending_ui_text[i].surface == display) count++;
	if (!count) return;
	items = malloc((size_t)count * sizeof(*items));
	if (items) {
		int n = 0;
		for (i = 0; i < g_pending_ui_text_count; i++)
			if (g_pending_ui_text[i].surface == display) items[n++] = g_pending_ui_text[i].item;
		hash = UIHashItems(items, count, text_width, display->h);
		if (g_cached_ui_surface && g_cached_ui_width == text_width
			&& g_cached_ui_height == display->h && g_cached_ui_count == count
			&& g_cached_ui_hash == hash) {
			rendered = g_cached_ui_surface;
			result = 0;
		} else if (doc) {
			result = db_render_ui_text(doc, text_width, display->h,
				items, count, &rgba, &stride);
			if (result == 0 && rgba) {
				source = SDL_CreateRGBSurfaceWithFormat(0, text_width,
					display->h, 32, SDL_PIXELFORMAT_RGBA32);
				if (!source) result = -1;
				else {
					int y;
					for (y = 0; y < display->h; y++)
						memcpy((Uint8 *)source->pixels + y * source->pitch,
							rgba + y * stride, (size_t)text_width * 4u);
					if (SDL_SetSurfaceBlendMode(source, SDL_BLENDMODE_BLEND) != 0)
						result = -1;
					else {
						rendered = source;
						if ((size_t)text_width * (size_t)display->h * 4u
							<= 4u * 1024u * 1024u) {
							SDL_FreeSurface(g_cached_ui_surface);
							g_cached_ui_surface = source;
							source = NULL;
							g_cached_ui_width = text_width;
							g_cached_ui_height = display->h;
							g_cached_ui_count = count;
							g_cached_ui_hash = hash;
							rendered = g_cached_ui_surface;
						}
					}
				}
			}
		}
	}
	if (result == 0 && rendered) {
		/* Measure the visible glyph bounds from MuPDF's own RGBA output.
		 * This follows the selected font and size without a second render. */
		for (i = 0; i < g_pending_ui_text_count; i++) {
			PendingUIText *pending = &g_pending_ui_text[i];
			db_text_item *item = &pending->item;
			SDL_Rect box;
			int x, y, top = rendered->h, bottom = -1, rightmost = -1;
			int line_top, line_bottom;

			if (pending->surface != display
				|| (pending->background_height <= 0
					&& pending->highlight_height <= 0))
				continue;

			line_top = (item->y * 4 + 2) / 3;
			line_bottom = line_top + (item->line_height * 4 + 2) / 3;
			if (line_top < 0)
				line_top = 0;
			if (line_bottom > rendered->h)
				line_bottom = rendered->h;

			for (y = line_top; y < line_bottom; y++) {
				for (x = item->x; x < item->x + item->max_width
					&& x < rendered->w; x++) {
					Uint32 pixel;
					Uint8 rr, gg, bb, aa;

					if (x < 0)
						continue;
					memcpy(&pixel, (Uint8 *)rendered->pixels
						+ y * rendered->pitch
						+ x * rendered->format->BytesPerPixel,
						rendered->format->BytesPerPixel);
					SDL_GetRGBA(pixel, rendered->format, &rr, &gg, &bb, &aa);
					if (aa > 8) {
						if (x > rightmost) rightmost = x;
						if (y < top) top = y;
						if (y > bottom) bottom = y;
					}
				}
			}
			if (rightmost < item->x)
				continue;

			if (pending->background_height > 0) {
				box.x = item->x - pending->background_padding_left;
				box.y = line_top + pending->background_y_offset;
				box.w = rightmost - item->x + 1
					+ pending->background_padding_left
					+ pending->background_padding_right;
				box.h = pending->background_height;
				if (box.x < 0) {
					box.w += box.x;
					box.x = 0;
				}
				if (box.y < 0) {
					box.h += box.y;
					box.y = 0;
				}
				if (box.x + box.w > display->w)
					box.w = display->w - box.x;
				if (box.y + box.h > display->h)
					box.h = display->h - box.y;
				if (box.w > 0 && box.h > 0)
					SDL_FillRect(display, &box, pending->background_color);
			}

			if (pending->highlight_height > 0 && bottom >= top) {
				int ink_height = bottom - top + 1;

				box.x = pending->highlight_x;
				box.y = top - (pending->highlight_height - ink_height) / 2;
				box.w = pending->highlight_width;
				box.h = pending->highlight_height;
				if (box.x < 0) {
					box.w += box.x;
					box.x = 0;
				}
				if (box.y < 0) {
					box.h += box.y;
					box.y = 0;
				}
				if (box.x + box.w > display->w)
					box.w = display->w - box.x;
				if (box.y + box.h > display->h)
					box.h = display->h - box.y;
				if (box.w > 0 && box.h > 0)
					SDL_FillRect(display, &box, pending->highlight_color);
			}
		}
		SDL_BlitSurface(rendered, NULL, display, NULL);
	} else {
		for (i = 0; i < g_pending_ui_text_count; i++) {
			PendingUIText *pending = &g_pending_ui_text[i];
			if (pending->surface == display) {
				if (pending->background_height > 0) {
					SDL_Rect box = {
						pending->item.x - pending->background_padding_left,
						(pending->item.y * 4 + 2) / 3
							+ pending->background_y_offset,
						pending->item.max_width + pending->background_padding_left
							+ pending->background_padding_right,
						pending->background_height
					};
					SDL_FillRect(display, &box, pending->background_color);
				}
				if (pending->highlight_height > 0) {
					SDL_Rect box = {
						pending->highlight_x, (pending->item.y * 4 + 2) / 3,
						pending->highlight_width, pending->highlight_height
					};
					SDL_FillRect(display, &box, pending->highlight_color);
				}
				DrawUtf8Bitmap(display, pending->item.x, pending->item.y,
					pending->item.max_width, pending->item.line_height,
					pending->item.text, pending->item.r, pending->item.g, pending->item.b);
			}
		}
	}
	SDL_FreeSurface(source);
	free(rgba);
	free(items);
	for (i = 0; i < g_pending_ui_text_count; i++) {
		if (g_pending_ui_text[i].surface == display) {
			free(g_pending_ui_text[i].owned_text);
			continue;
		}
		if (out != i) g_pending_ui_text[out] = g_pending_ui_text[i];
		out++;
	}
	g_pending_ui_text_count = out;
}
void DrawString(SDL_Surface *display, int x, int y, const char *str, Uint32 color)
{
	/* Fixed ASCII labels and error messages use the allocation-free bitmap path. */
	DrawStringBitmap(display, x, y, str, color);
}

/* Queue Unicode labels for one batched MuPDF render per overlay surface.
 * db_render_ui_text lays out CSS coordinates at 3/4 scale and rasterizes at
 * 4/3. Keep this legacy helper for TOC/Help, whose layout uses CSS units. */
static int DrawUtf8(SDL_Surface *display, int x, int y, int max_w, int line_h,
	const char *utf8, Uint8 r, Uint8 g, Uint8 b)
{
	if (!utf8 || !*utf8 || max_w <= 0 || line_h < 8)
		return 0;
	QueueUIText(display, x, y, max_w, line_h, GuiScale(21), utf8, r, g, b);
	return line_h;
}

/* Menu and dialog geometry is expressed in actual framebuffer pixels, like
 * SDL_FillRect. Convert only the vertical metrics/font size to the CSS space
 * used by MuPDF; horizontal coordinates already round-trip unchanged. */
static void DrawUtf8Pixels(SDL_Surface *display, int x, int y, int max_w,
	int line_h, int font_size, const char *utf8, Uint8 r, Uint8 g, Uint8 b)
{
	int css_y = (y * 3 + 2) / 4;
	int css_line_h = (line_h * 3 + 2) / 4;
	int css_font_size = (GuiScale(font_size) * 3 + 2) / 4;

	if (!utf8 || !*utf8 || max_w <= 0 || css_line_h < 6)
		return;
	QueueUIText(display, x, css_y, max_w, css_line_h, css_font_size,
		utf8, r, g, b);
}

static void QueueUITextWithRowHighlightPixels(SDL_Surface *display,
	int x, int y, int max_width, int line_height, int font_size,
	const char *text, Uint8 r, Uint8 g, Uint8 b,
	int highlight_x, int highlight_width, int highlight_height,
	Uint32 highlight_color)
{
	int before = g_pending_ui_text_count;

	QueueUIText(display, x, (y * 3 + 2) / 4, max_width,
		(GuiScale(line_height) * 3 + 2) / 4, (GuiScale(font_size) * 3 + 2) / 4,
		text, r, g, b);
	if (g_pending_ui_text_count > before) {
		PendingUIText *pending = &g_pending_ui_text[g_pending_ui_text_count - 1];
		pending->highlight_x = highlight_x;
		pending->highlight_width = highlight_width;
		pending->highlight_height = highlight_height;
		pending->highlight_color = highlight_color;
	} else if (display && highlight_width > 0 && highlight_height > 0) {
		SDL_Rect box = { highlight_x, y, highlight_width, highlight_height };
		SDL_FillRect(display, &box, highlight_color);
		DrawUtf8Pixels(display, x, y, max_width, GuiScale(line_height), font_size,
			text, r, g, b);
	}
}


static void	FreeTOC( TOCNode *node )
{
	int	i;
	
	if (!node)
		return;
	
	for (i = 0; i < node->n_children; i++)		FreeTOC( node->children[i] );
	free( node->children );
	free( node->title );
	free( node );
	return;
}

static void	RebuildTOCFlat( void );

static void	BuildTOC( ErmReader_RTD *rtd )
{
	db_outline_item	*items = NULL;
	TOCNode		**last = NULL;
	int		n, i, maxlevel = 0;
	
	FreeTOC( g_toc );
	g_toc = NULL;
	if (!ErmReader_IsDocValid( rtd))
		return;
	
	n = db_outline_load( rtd->doc->doc, &items );
	g_toc = calloc( 1, sizeof( *g_toc ) );
	if (!g_toc)
	{
		db_outline_free( items, n );
		return;
	}
	g_toc->page = -1;
	
	for (i = 0; i < n; i++)
		if (items[i].level > maxlevel)
			maxlevel = items[i].level;
	last = calloc( (size_t)maxlevel + 1, sizeof( *last ) );
	if (!last)
	{
		db_outline_free( items, n );
		return;
	}
	
	/* the backend gives a flat list in document order with a depth: rebuild the tree */
	for (i = 0; i < n; i++)
	{
		TOCNode	*node = calloc( 1, sizeof( *node ) ), *parent, **arr;
		int	level = items[i].level;
		
		if (!node)
			break;
		node->title = strdup( items[i].title ? items[i].title : "" );
		node->page = items[i].page;
		/* Start with a compact tree; SyncTOCToPage() opens the active path. */
		node->open = false;
		
		parent = (level > 0 && last[level - 1]) ? last[level - 1] : g_toc;
		arr = realloc( parent->children, (parent->n_children + 1) * sizeof( *arr ) );
		if (!arr || !node->title)
		{
			free( node->title );
			free( node );
			break;
		}
		parent->children = arr;
		arr[parent->n_children++] = node;
		last[level] = node;
	}
	
	free( last );
	db_outline_free( items, n );
	g_toc_sel = 0;
	RebuildTOCFlat();
	return;
}

static void	EnsureTOC( ErmReader_RTD *rtd )
{
	if (!ErmReader_IsDocValid( rtd))
		return;
	
	if (!g_toc)
		BuildTOC( rtd );
	return;
}

static int CollectVisible(TOCNode *node, int depth, TOCEntry **arr,
	int *count, int *cap)
{
	int i;

	for (i = 0; i < node->n_children; i++) {
		TOCNode *child = node->children[i];

		if (*count >= *cap) {
			int new_cap;
			TOCEntry *grown;

			if (*cap > INT_MAX / 2)
				return -1;
			new_cap = *cap ? *cap * 2 : 32;
			if ((size_t)new_cap > SIZE_MAX / sizeof(**arr))
				return -1;
			grown = realloc(*arr, (size_t)new_cap * sizeof(**arr));
			if (!grown)
				return -1;
			*arr = grown;
			*cap = new_cap;
		}

		(*arr)[*count].node = child;
		(*arr)[*count].depth = depth;
		(*count)++;
		if (child->open && CollectVisible(child, depth + 1, arr, count, cap))
			return -1;
	}
	return 0;
}

static void	RebuildTOCFlat( void )
{
	TOCEntry	*arr = NULL;
	int		count = 0, cap = 0;
	
	free( g_toc_entries );
	g_toc_entries = NULL;
	g_toc_count = 0;
	if (g_toc && CollectVisible(g_toc, 0, &arr, &count, &cap)) {
		free(arr);
		arr = NULL;
		count = 0;
	}
	g_toc_entries = arr;
	g_toc_count = count;
	if (g_toc_sel >= g_toc_count)
		g_toc_sel = g_toc_count ? g_toc_count - 1 : 0;
	return;
}

/* Select the deepest outline entry whose destination is not after the
 * current page. Later entries win when several destinations share a page. */
static void	FindTOCForPage( TOCNode *node, int page, TOCNode **best,
	int *best_page, int *best_depth, int depth )
{
	int i;

	for (i = 0; i < node->n_children; i++)
	{
		TOCNode *child = node->children[i];

		if (child->page >= 0 && child->page <= page
			&& (child->page > *best_page
				|| (child->page == *best_page && depth >= *best_depth)))
		{
			*best = child;
			*best_page = child->page;
			*best_depth = depth;
		}
		FindTOCForPage(child, page, best, best_page, best_depth, depth + 1);
	}
}

static int	OpenTOCPath( TOCNode *node, TOCNode *target )
{
	int i;

	if (node == target)
		return 1;
	for (i = 0; i < node->n_children; i++)
	{
		if (OpenTOCPath(node->children[i], target))
		{
			node->open = true;
			return 1;
		}
	}
	return 0;
}

static void CollapseTOCBranches(TOCNode *node)
{
	int i;
	if (!node) return;
	for (i = 0; i < node->n_children; i++) {
		node->children[i]->open = false;
		CollapseTOCBranches(node->children[i]);
	}
}

static void	SyncTOCToPage( int page )
{
	TOCNode *best = NULL;
	int best_page = -1, best_depth = -1, i;

	if (!g_toc || page < 0)
		return;

	FindTOCForPage(g_toc, page, &best, &best_page, &best_depth, 0);
	if (!best)
		return;

	OpenTOCPath(g_toc, best);
	RebuildTOCFlat();
	for (i = 0; i < g_toc_count; i++)
	{
		if (g_toc_entries[i].node == best)
		{
			g_toc_sel = i;
			return;
		}
	}
}

static void AdjustPanelWidth(ErmReader_RTD *rtd, bool help, int direction, unsigned short *flags)
{
	int *width = help ? &rtd->help_panel_width : &rtd->toc_panel_width;
	if (*width < 20 || *width > 100) *width = 60;
	*width += direction * 10;
	if (*width < 20) *width = 20;
	if (*width > 100) *width = 100;
	ErmReader_SaveSettings(rtd);
	*flags |= FLAG_OVERLAY;
}

static void RenderTOCContent(SDL_Surface *display, int panel_width)
{
	SDL_Rect panel;
	Uint32 sel_bg;
	int panel_extent, content_w, content_h, origin_x, origin_y;
	int x0, y0, line_h, visual_line_h, max_lines, start, i, indent, text_w;
	int pad = GuiScale(8), row_step = GuiScale(36), indent_step = GuiScale(21);
	Uint8 er, eg, eb;

	if (!g_toc_active) return;

	/* Draw the TOC along the logical left edge. The final presentation
	 * transform rotates this overlay with the reader. */
	/* The cached MuPDF text surface is presented at 4/3 scale.
	 * Keep the TOC panel narrower and account for that scale when
	 * calculating how many rendered rows fit vertically. */
	panel_extent = display->w * panel_width / 100;

	origin_x = 0;
	origin_y = 0;
	content_w = panel_extent;
	content_h = display->h;

	panel.x = origin_x;
	panel.y = origin_y;
	panel.w = content_w;
	panel.h = content_h;
	/* This is an ARGB overlay: make the panel explicitly opaque.
	 * SDL_MapRGB does not document the alpha value we need here. */
	SDL_FillRect(display, &panel,
		SDL_MapRGBA(display->format, 0x30, 0x30, 0x30, 0xFF));

	sel_bg = SDL_MapRGBA(display->format, 0x2E, 0x2E, 0x5E, 0xFF);

	x0 = origin_x + pad;
	y0 = origin_y + pad;
	line_h = GuiScale(27);
	DrawUtf8(display, x0, y0, content_w - 2 * pad, line_h,
		"Table of Contents", 0xE8, 0xE8, 0xE8);
	y0 += row_step;
	visual_line_h = (line_h * 4 + 2) / 3;
	if (visual_line_h < line_h) visual_line_h = line_h;
	max_lines = (origin_y + content_h - y0) / visual_line_h;
	if (max_lines <= 0) return;

	if (g_toc_count <= 0)
	{
		DrawUtf8(display, x0, y0, content_w - 16, line_h,
			"No table of contents", 0xB8, 0xB8, 0xB8);
		return;
	}

	start = 0;
	if (g_toc_count > max_lines)
	{
		/* Keep the selected entry comfortably inside the viewport instead
		 * of waiting until it reaches the very last visible row. */
		start = g_toc_sel - (max_lines * 2 / 3);
		if (start < 0) start = 0;
		if (start + max_lines > g_toc_count) start = g_toc_count - max_lines;
	}
	for (i = start; i < g_toc_count && i < start + max_lines; i++)
	{
		TOCNode *n = g_toc_entries[i].node;
		int y = y0 + (i - start) * line_h;

		if (i == g_toc_sel) {
			er = eg = 0xFF;
			eb = 0x00;
		} else {
			er = eg = eb = 0xB8;
		}

		indent = x0 + g_toc_entries[i].depth * indent_step;
		text_w = origin_x + content_w - indent - GuiScale(10);
		if (text_w < 8) text_w = 8;
		{
			/* Keep the tree marker and title in one MuPDF text run. Separate
			 * block items with the same y coordinate were laid out as separate
			 * rows by MuPDF's HTML flow engine on the device. Four spaces keep
			 * the title at the same visual x position as the former marker. */
			char row[1024];
			snprintf(row, sizeof(row), "%s    %s",
				n->n_children > 0 ? (n->open ? "-" : "+") : "",
				n->title ? n->title : "");
			if (i == g_toc_sel)
				QueueUITextWithRowHighlight(display, indent + 2, y,
					text_w, line_h, GuiScale(21), row, er, eg, eb,
					origin_x, content_w, visual_line_h, sel_bg);
			else
				DrawUtf8(display, indent + 2, y, text_w, line_h,
					row, er, eg, eb);
		}
	}
}

static void RenderTOC(SDL_Surface *display, ErmReader_RTD *rtd)
{
	if (g_toc_active)
		RenderTOCContent(display, rtd->toc_panel_width);
}

static int	FindParentIndex( TOCNode *target )
{
	int	i, j;
	
	for (i = 0; i < g_toc_count; i++)
		for (j = 0; j < g_toc_entries[i].node->n_children; j++)
			if (g_toc_entries[i].node->children[j] == target)
				return i;
	
	return -1;
}

static int	TOCGoToPage( ErmReader_RTD *rtd, TOCNode *node, unsigned short *flags )
{
	ErmReader_Document	*doc;
	
	if (!node || node->page < 0 || !ErmReader_IsDocValid( rtd))
		return 0;
	
	doc = rtd->doc;
	if (ErmReader_GotoPage( doc, node->page, true ))
	{
		*flags |= FLAG_RENDER;
		return 1;
	}
	return 0;
}

static void	ListNavStop( void )
{
	g_list_nav_dir = 0;
	g_list_nav_button = -1;
	g_list_nav_next = 0;
}

static void	ListNavStart( Uint8 button )
{
	if (button == SDL_CONTROLLER_BUTTON_DPAD_UP || button == SDL_CONTROLLER_BUTTON_DPAD_LEFT)
		g_list_nav_dir = -1;
	else if (button == SDL_CONTROLLER_BUTTON_DPAD_DOWN || button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT)
		g_list_nav_dir = 1;
	else
		return;
	g_list_nav_button = button;
	g_list_nav_next = SDL_GetTicks() + LIST_NAV_DELAY_MS;
}

static int ZoomLogicalPDFPage(ErmReader_RTD *rtd, SDL_Surface *display, double factor);
static int ZoomLogicalPDFSpread(ErmReader_RTD *rtd, SDL_Surface *display, double factor);

static int ApplyHeldZoom(ErmReader_RTD *rtd, SDL_Surface *display, Uint8 button)
{
	if (!ErmReader_IsDocValid(rtd))
		return 0;
	if (button == SDL_CONTROLLER_BUTTON_X)
	{
		if (rtd->side_by_side && rtd->doc->page_count > 1)
			return ZoomLogicalPDFSpread(rtd, display, 1.0 / rtd->zoomstep);
		return ZoomLogicalPDFPage(rtd, display, 1.0 / rtd->zoomstep);
	}
	if (button == SDL_CONTROLLER_BUTTON_Y)
	{
		if (rtd->side_by_side && rtd->doc->page_count > 1)
			return ZoomLogicalPDFSpread(rtd, display, rtd->zoomstep);
		return ZoomLogicalPDFPage(rtd, display, rtd->zoomstep);
	}
	return 0;
}

static void StopHeldZoom(void){
	g_zoom_button = -1;
	g_zoom_repeated = false;
	g_zoom_next = 0;
}

static int IsDpadButton(Uint8 button)
{
	return button == SDL_CONTROLLER_BUTTON_DPAD_UP || button == SDL_CONTROLLER_BUTTON_DPAD_DOWN
		|| button == SDL_CONTROLLER_BUTTON_DPAD_LEFT || button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
}

/* Convert SDL GameController button IDs into the reader's logical controls. */
static Uint8 MapControllerButton(ErmReader_RTD *rtd, Uint8 button)
{
	int rotation = ErmReader_IsDocValid(rtd) ? (rtd->doc->rotation & 3) : 0;
	int face_rotation = rtd->face_buttons_rotate ? rotation : 0;
	int dpad_rotation = g_select_button_held ? face_rotation : rotation;

	if (rtd->xbox_layout)
	{
		if (button == SDL_CONTROLLER_BUTTON_A) button = SDL_CONTROLLER_BUTTON_B;
		else if (button == SDL_CONTROLLER_BUTTON_B) button = SDL_CONTROLLER_BUTTON_A;
		else if (button == SDL_CONTROLLER_BUTTON_X) button = SDL_CONTROLLER_BUTTON_Y;
		else if (button == SDL_CONTROLLER_BUTTON_Y) button = SDL_CONTROLLER_BUTTON_X;
	}

	/* Plain D-pad navigation always follows document orientation. When held
	 * with Select, it follows the face-button rotation setting instead. */
	switch (dpad_rotation)
	{
		case 1:
			switch (button) {
				case SDL_CONTROLLER_BUTTON_DPAD_UP: button = SDL_CONTROLLER_BUTTON_DPAD_LEFT; break;
				case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: button = SDL_CONTROLLER_BUTTON_DPAD_UP; break;
				case SDL_CONTROLLER_BUTTON_DPAD_DOWN: button = SDL_CONTROLLER_BUTTON_DPAD_RIGHT; break;
				case SDL_CONTROLLER_BUTTON_DPAD_LEFT: button = SDL_CONTROLLER_BUTTON_DPAD_DOWN; break;
			}
			break;
		case 2:
			switch (button) {
				case SDL_CONTROLLER_BUTTON_DPAD_UP: button = SDL_CONTROLLER_BUTTON_DPAD_DOWN; break;
				case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: button = SDL_CONTROLLER_BUTTON_DPAD_LEFT; break;
				case SDL_CONTROLLER_BUTTON_DPAD_DOWN: button = SDL_CONTROLLER_BUTTON_DPAD_UP; break;
				case SDL_CONTROLLER_BUTTON_DPAD_LEFT: button = SDL_CONTROLLER_BUTTON_DPAD_RIGHT; break;
			}
			break;
		case 3:
			switch (button) {
				case SDL_CONTROLLER_BUTTON_DPAD_UP: button = SDL_CONTROLLER_BUTTON_DPAD_RIGHT; break;
				case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: button = SDL_CONTROLLER_BUTTON_DPAD_DOWN; break;
				case SDL_CONTROLLER_BUTTON_DPAD_DOWN: button = SDL_CONTROLLER_BUTTON_DPAD_LEFT; break;
				case SDL_CONTROLLER_BUTTON_DPAD_LEFT: button = SDL_CONTROLLER_BUTTON_DPAD_UP; break;
			}
			break;
		default:
			break;
	}

	/* Face-button bindings rotate only when explicitly enabled. */
	switch (face_rotation)
	{
		case 1:
			switch (button) {
				case SDL_CONTROLLER_BUTTON_A: button = SDL_CONTROLLER_BUTTON_X; break;
				case SDL_CONTROLLER_BUTTON_B: button = SDL_CONTROLLER_BUTTON_A; break;
				case SDL_CONTROLLER_BUTTON_X: button = SDL_CONTROLLER_BUTTON_Y; break;
				case SDL_CONTROLLER_BUTTON_Y: button = SDL_CONTROLLER_BUTTON_B; break;
			}
			break;
		case 2:
			switch (button) {
				case SDL_CONTROLLER_BUTTON_A: button = SDL_CONTROLLER_BUTTON_Y; break;
				case SDL_CONTROLLER_BUTTON_B: button = SDL_CONTROLLER_BUTTON_X; break;
				case SDL_CONTROLLER_BUTTON_X: button = SDL_CONTROLLER_BUTTON_B; break;
				case SDL_CONTROLLER_BUTTON_Y: button = SDL_CONTROLLER_BUTTON_A; break;
			}
			break;
		case 3:
			switch (button) {
				case SDL_CONTROLLER_BUTTON_A: button = SDL_CONTROLLER_BUTTON_B; break;
				case SDL_CONTROLLER_BUTTON_B: button = SDL_CONTROLLER_BUTTON_Y; break;
				case SDL_CONTROLLER_BUTTON_X: button = SDL_CONTROLLER_BUTTON_A; break;
				case SDL_CONTROLLER_BUTTON_Y: button = SDL_CONTROLLER_BUTTON_X; break;
			}
			break;
		default:
			break;
	}

	return button;
}
static void	TOCStepSel( int dir )
{
	if (g_toc_count <= 0)
		return;
	if (dir > 0 && g_toc_sel < g_toc_count - 1)
		g_toc_sel++;
	else if (dir < 0 && g_toc_sel > 0)
		g_toc_sel--;
}


/* Input has already been rotated into logical overlay coordinates. */
static int TOCSelectDirection(Uint8 button)
{
	if (button == SDL_CONTROLLER_BUTTON_DPAD_UP) return -1;
	if (button == SDL_CONTROLLER_BUTTON_DPAD_DOWN) return 1;
	return 0;
}

static int TOCHierarchyDirection(Uint8 button)
{
	if (button == SDL_CONTROLLER_BUTTON_DPAD_LEFT) return -1;
	if (button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) return 1;
	return 0;
}

static void TOCListNavStart(Uint8 button, int dir)
{
	if (!dir) return;
	g_list_nav_dir = dir;
	g_list_nav_button = button;
	g_list_nav_next = SDL_GetTicks() + LIST_NAV_DELAY_MS;
}

static RState TOCInput(ErmReader_RTD *rtd, Uint8 button, unsigned short *flags)
{
	int dir;
	TOCNode *n;
	switch (button)
	{
		case SDL_CONTROLLER_BUTTON_B:
		case SDL_CONTROLLER_BUTTON_START:
			ListNavStop(); g_toc_active = false; *flags |= FLAG_OVERLAY; return NORMAL;
		case SDL_CONTROLLER_BUTTON_A:
			if (g_toc_count > 0 && TOCGoToPage(rtd, g_toc_entries[g_toc_sel].node, flags))
			{ ListNavStop(); g_toc_active = false; return NORMAL; }
			break;
		case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
			AdjustPanelWidth(rtd, false, -1, flags);
			break;
		case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
			AdjustPanelWidth(rtd, false, 1, flags);
			break;
		default:
			dir = TOCSelectDirection(button);
			if (dir)
			{
				int old_sel = g_toc_sel;
				TOCStepSel(dir);
				if (g_toc_sel != old_sel)
				{
					TOCListNavStart(button, dir);
					*flags |= FLAG_OVERLAY;
				}
				else
					ListNavStop();
				break;
			}
			dir = TOCHierarchyDirection(button);
			if (dir && g_toc_count > 0)
			{
				int changed = 0;
				n = g_toc_entries[g_toc_sel].node;
				if (dir > 0 && n->n_children > 0 && !n->open)
				{
					n->open = true;
					RebuildTOCFlat();
					changed = 1;
				}
				else if (dir < 0)
				{
					if (n->n_children > 0 && n->open)
					{
						n->open = false;
						RebuildTOCFlat();
						changed = 1;
					}
					else
					{
						int idx = FindParentIndex(n);
						if (idx >= 0 && idx != g_toc_sel)
						{
							g_toc_sel = idx;
							changed = 1;
						}
					}
				}
				/* A leaf or an already-open node has no hierarchy action.
				 * Avoid needlessly re-running the cached text composition. */
				if (changed)
					*flags |= FLAG_OVERLAY;
			}
			break;
	}
	return TOC;
}

/* Horizontal spread order follows reading direction; vertical spreads
 * always retain document order. The optional cover offset leaves page 1
 * unpaired, then groups pages 2-3, 4-5, and so on. */
static int LogicalSpreadOrderReversed(ErmReader_RTD *rtd)
{
    return !rtd->spread_vertical && rtd->right_to_left;
}

/* L1/R1 and L2/R2 have their own rotation/RTL progression rules.
 * The D-pad is already mapped to logical reader directions before page turns. */
static int LogicalShoulderPageDelta(ErmReader_RTD *rtd, int left, int count)
{
	int rotation = rtd->doc->rotation & 3;
	int delta = left ? -count : count;

	/* L/R swap at 90 and 180 degrees. RTL reverses them only at 0 and 180. */
	if (rotation == 1 || rotation == 2)
		delta = -delta;
	if (rtd->right_to_left && (rotation == 0 || rotation == 2))
		delta = -delta;
	return delta;
}

static int LogicalPDFPageDelta(ErmReader_RTD *rtd, Uint8 button)
{
	int page_delta;

	switch (button) {
		case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
			return LogicalShoulderPageDelta(rtd, 1, 1);
		case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
			return LogicalShoulderPageDelta(rtd, 0, 1);
		case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
		case SDL_CONTROLLER_BUTTON_DPAD_UP:
			page_delta = -1;
			break;
		case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
		case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
			page_delta = 1;
			break;
		default:
			return 0;
	}

	/* D-pad buttons have already been rotated into logical reader directions.
	 * RTL reverses page turns along the logical horizontal axis only. */
	if ((button == SDL_CONTROLLER_BUTTON_DPAD_LEFT
			|| button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT)
		&& rtd->right_to_left)
		page_delta = -page_delta;
	return page_delta;
}

static int GetLogicalSpreadMetrics(ErmReader_RTD *rtd, SDL_Surface *display,
    double *scale, int *lp, int *rp, int *lw, int *lh, int *rw, int *rh,
    int *vertical);

#define LOGICAL_SPREAD_DIMENSION_TOLERANCE 2
#define LOGICAL_PAGE_EDGE_TOLERANCE 8

/* A page without a compatible fixed neighbour occupies one virtual spread
 * slot. Fit it as though an equal-sized partner occupied the other slot. */
static double LogicalPDFPageScale(ErmReader_RTD *rtd, SDL_Surface *display)
{
    ErmReader_Document *doc = rtd->doc;
    double page_w, page_h, fit_w, fit_h, base_scale;
    int lp, rp, lw, lh, rw, rh, vertical;

    if (rtd->side_by_side && doc->page_count > 0) {
        if (GetLogicalSpreadMetrics(rtd, display, &base_scale, &lp, &rp,
            &lw, &lh, &rw, &rh, &vertical))
            return base_scale;
        ErmReader_PageSize(doc, doc->page_cur, &page_w, &page_h);
        if (!isfinite(page_w) || !isfinite(page_h) || page_w <= 0 || page_h <= 0)
            return ErmReader_FitLogical(doc, display->w, display->h) * doc->finescale;
        if (rtd->spread_vertical) {
            fit_w = page_w;
            fit_h = page_h * 2.0;
        } else {
            fit_w = page_w * 2.0;
            fit_h = page_h;
        }
        switch (doc->fit_method) {
            case NATURAL: base_scale = 1.0; break;
            case WIDTH: base_scale = display->w / fit_w; break;
            case HEIGHT: base_scale = display->h / fit_h; break;
            case PAGE:
            default:
                base_scale = display->w / fit_w;
                if (display->h / fit_h < base_scale) base_scale = display->h / fit_h;
                break;
        }
        return base_scale * doc->finescale;
    }
    return ErmReader_FitLogical(doc, display->w, display->h) * doc->finescale;
}

static int LogicalSpreadPageTurn(ErmReader_RTD *rtd, SDL_Surface *display, int page_delta);

/* Pan in logical page coordinates. A D-pad page turn is allowed once the
 * viewport is within a small tolerance of the corresponding edge. Page and
 * viewport dimensions are logical, including after display-axis rotation. */
static int ScrollLogicalPDFPage(ErmReader_RTD *rtd, SDL_Surface *display, Uint8 button, int allow_page_turn)
{
	ErmReader_Document *doc = rtd->doc;
	double scale;
	int page_w, page_h, max_x, max_y;
	int dx = 0, dy = 0, logical_dx, logical_dy, step;
	int old_x, old_y, proposed_x, proposed_y;

	switch (button) {
		case SDL_CONTROLLER_BUTTON_DPAD_LEFT: dx = -1; break;
		case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: dx = 1; break;
		case SDL_CONTROLLER_BUTTON_DPAD_UP: dy = -1; break;
		case SDL_CONTROLLER_BUTTON_DPAD_DOWN: dy = 1; break;
		default: return 0;
	}
	scale = LogicalPDFPageScale(rtd, display);
	if (db_device_size(doc->doc, doc->page_cur, (float)scale,  &page_w, &page_h))
		return 0;

	/* Input directions are already in logical page coordinates. */
	logical_dx = dx;
	logical_dy = dy;


	max_x = page_w > display->w ? page_w - display->w : 0;
	max_y = page_h > display->h ? page_h - display->h : 0;
	old_x = doc->xoffset;
	old_y = doc->yoffset;
	if (old_x < 0) old_x = 0;
	else if (old_x > max_x) old_x = max_x;
	if (old_y < 0) old_y = 0;
	else if (old_y > max_y) old_y = max_y;
	doc->xoffset = old_x;
	doc->yoffset = old_y;

	/* Handle each axis independently. If the page fits within the logical
	 * viewport on that axis, D-pad input changes page immediately. Otherwise,
	 * panning continues until the viewport is within the edge tolerance. */
	if ((logical_dx < 0 && ((max_x > 0 && old_x <= LOGICAL_PAGE_EDGE_TOLERANCE)
			|| page_w <= display->w))
		|| (logical_dx > 0 && ((max_x > 0 && max_x - old_x <= LOGICAL_PAGE_EDGE_TOLERANCE)
			|| page_w <= display->w))
		|| (logical_dy < 0 && ((max_y > 0 && old_y <= LOGICAL_PAGE_EDGE_TOLERANCE)
			|| page_h <= display->h))
		|| (logical_dy > 0 && ((max_y > 0 && max_y - old_y <= LOGICAL_PAGE_EDGE_TOLERANCE)
			|| page_h <= display->h))) {
		if (!allow_page_turn) return 0;
		int page_delta = LogicalPDFPageDelta(rtd, button);
		if (page_delta && rtd->side_by_side && doc->page_count > 1)
			return LogicalSpreadPageTurn(rtd, display, page_delta);
		if (page_delta && ErmReader_GotoPage(doc, doc->page_cur + page_delta, true)) {
			int next_page = rtd->right_to_left ? page_delta < 0 : page_delta > 0;
			int enter_from_right = rtd->right_to_left ? next_page : !next_page;
			/* Page turns always enter at the top. The reading direction chooses
			 * the horizontal entry corner; reader rotation never changes it. */
			scale = LogicalPDFPageScale(rtd, display);
			doc->xoffset = 0;
			doc->yoffset = 0;
			if (!db_device_size(doc->doc, doc->page_cur, (float)scale,
				&page_w, &page_h) && enter_from_right
				&& page_w > display->w)
				doc->xoffset = page_w - display->w;
			return 1;
		}
		/* At the first/last page, keep the view clamped at this edge. */
		return 0;
	}

	step = logical_dx ? (int)(display->w * rtd->step)
		: (int)(display->h * rtd->step);
	if (step < 1) step = 1;
	proposed_x = old_x + logical_dx * step;
	proposed_y = old_y + logical_dy * step;
	doc->xoffset = proposed_x < 0 ? 0 : (proposed_x > max_x ? max_x : proposed_x);
	doc->yoffset = proposed_y < 0 ? 0 : (proposed_y > max_y ? max_y : proposed_y);

	return doc->xoffset != old_x || doc->yoffset != old_y;
}

/* Zoom a logical single page around the viewport centre. */
static int ZoomLogicalPDFPage(ErmReader_RTD *rtd, SDL_Surface *display, double factor)
{
	ErmReader_Document *doc = rtd->doc;
	double base_scale, old_scale, new_scale, center_x, center_y;
	double old_page_x, old_page_y, new_fs = doc->finescale * factor;
	int old_page_w, old_page_h, new_page_w, new_page_h, max_x, max_y;
	int old_x = doc->xoffset, old_y = doc->yoffset;

	if (new_fs < 0.05) new_fs = 0.05;
	if (new_fs > 20.0) new_fs = 20.0;
	if (new_fs == doc->finescale) return 0;
	base_scale = LogicalPDFPageScale(rtd, display) / doc->finescale;
	old_scale = base_scale * doc->finescale;
	new_scale = base_scale * new_fs;
	if (old_scale <= 0.0 || new_scale <= 0.0
		|| db_device_size(doc->doc, doc->page_cur, (float)old_scale,  &old_page_w, &old_page_h)
		|| db_device_size(doc->doc, doc->page_cur, (float)new_scale,  &new_page_w, &new_page_h))
		return 0;

	old_page_x = old_page_w < display->w ? (display->w - old_page_w) / 2.0 : -old_x;
	old_page_y = old_page_h < display->h ? (display->h - old_page_h) / 2.0 : -old_y;
	center_x = (display->w / 2.0 - old_page_x) / old_scale;
	center_y = (display->h / 2.0 - old_page_y) / old_scale;

	doc->finescale = new_fs;
	max_x = new_page_w > display->w ? new_page_w - display->w : 0;
	max_y = new_page_h > display->h ? new_page_h - display->h : 0;
	doc->xoffset = (int)(center_x * new_scale - display->w / 2.0 + 0.5);
	doc->yoffset = (int)(center_y * new_scale - display->h / 2.0 + 0.5);
	if (doc->xoffset < 0) doc->xoffset = 0;
	else if (doc->xoffset > max_x) doc->xoffset = max_x;
	if (doc->yoffset < 0) doc->yoffset = 0;
	else if (doc->yoffset > max_y) doc->yoffset = max_y;

	return 1;
}
/* Logical-coordinate facing-page geometry. The stack preference is kept
 * unchanged across reader rotations: horizontal remains side-by-side and
 * vertical remains top-and-bottom from the user's viewing orientation. */
static void RenderPageWarning(SDL_Surface *display, ErmReader_Document *doc,
	int page, int x1, int y1, int x2)
{
	if (!db_page_has_warnings(doc->doc, page))
		return;
	if (x2 - x1 >= 18)
	{
		SDL_Rect marker = { x2 - 18, y1 + 4, 14, 14 };
		SDL_FillRect(display, &marker, SDL_MapRGB(display->format, 0xD0, 0x90, 0x20));
		DrawString(display, marker.x + 3, marker.y + 1, "!",
			SDL_MapRGB(display->format, 0x00, 0x00, 0x00));
	}
	if (db_take_page_warning(doc->doc, page))
	{
		char message[256];
		snprintf(message, sizeof(message),
			"Page %d contains content that MuPDF could not fully interpret", page + 1);
		ErmReader_LogMessage(message);
		fprintf(stderr, "ermReader: %s\n", message);
	}
}

static int GetLogicalSpreadMetrics(ErmReader_RTD *rtd, SDL_Surface *display,
    double *scale, int *lp, int *rp, int *lw, int *lh, int *rw, int *rh,
    int *vertical)
{
    ErmReader_Document *doc = rtd->doc;
    double lpage_w, lpage_h, rpage_w, rpage_h, fit_w, fit_h;
    double base_scale;
    int check_lw, check_lh, check_rw, check_rh;
    if (!rtd->side_by_side || doc->page_count < 2) return 0;
    /* Pairing slots are fixed. The cover-offset mode leaves page zero
     * alone, then pairs (1,2), (3,4), and so on. A mismatch splits its slot;
     * it never shifts either page into another pair. */
    if (rtd->cover_page_offset && doc->page_cur == 0)
        return 0;
    {
        int first = rtd->cover_page_offset
            ? 1 + ((doc->page_cur - 1) / 2) * 2
            : (doc->page_cur / 2) * 2;
        *lp = first;
        *rp = first + 1;
    }
    if (*lp < 0 || *rp < 0 || *lp >= doc->page_count || *rp >= doc->page_count)
        return 0;
    *vertical = rtd->spread_vertical;
    /* Horizontal RTL reverses the visual left/right order; vertical spreads
     * always retain document order. */
    if (LogicalSpreadOrderReversed(rtd)) {
        int page = *lp; *lp = *rp; *rp = page;
    }
    ErmReader_PageSize(doc, *lp, &lpage_w, &lpage_h);
    ErmReader_PageSize(doc, *rp, &rpage_w, &rpage_h);
    if (*vertical) {
        fit_w = lpage_w > rpage_w ? lpage_w : rpage_w;
        fit_h = lpage_h + rpage_h;
    } else {
        fit_w = lpage_w + rpage_w;
        fit_h = lpage_h > rpage_h ? lpage_h : rpage_h;
    }
    if (fit_w <= 0 || fit_h <= 0) return 0;
    switch (doc->fit_method) {
        case NATURAL: base_scale = 1.0; break;
        case WIDTH: base_scale = display->w / fit_w; break;
        case HEIGHT: base_scale = display->h / fit_h; break;
        case PAGE:
        default:
            base_scale = display->w / fit_w;
            if (display->h / fit_h < base_scale) base_scale = display->h / fit_h;
            break;
    }
    /* Pairing is based on the unzoomed fit geometry, so zooming cannot make
     * pages unexpectedly join or split. Compare the stacked-axis dimensions
     * in rendered pixels, allowing small PDF-box rounding differences. */
    if (db_device_size(doc->doc, *lp, (float)base_scale, &check_lw, &check_lh)
        || db_device_size(doc->doc, *rp, (float)base_scale, &check_rw, &check_rh))
        return 0;
    if ((!*vertical && abs(check_lh - check_rh) > LOGICAL_SPREAD_DIMENSION_TOLERANCE)
        || (*vertical && abs(check_lw - check_rw) > LOGICAL_SPREAD_DIMENSION_TOLERANCE))
        return 0;

    *scale = base_scale * doc->finescale;
    if (db_device_size(doc->doc, *lp, (float)*scale, lw, lh)
        || db_device_size(doc->doc, *rp, (float)*scale, rw, rh))
        return 0;
    return 1;
}

static int LogicalSpreadPageTurn(ErmReader_RTD *rtd, SDL_Surface *display,
    int page_delta)
{
    ErmReader_Document *doc = rtd->doc;
    int lp, rp, lw, lh, rw, rh, vertical, spread_w, spread_h;
    int lx, ly, rx, ry, target_x, target_y, target_w;
    int max_x, max_y, choose_left;
    int current_start, current_end, target_page;
    double left_center_x, left_center_y, right_center_x, right_center_y;
    double scale;

    if (!page_delta) return 0;
    current_start = current_end = doc->page_cur;
    if (GetLogicalSpreadMetrics(rtd, display, &scale, &lp, &rp,
        &lw, &lh, &rw, &rh, &vertical)) {
        current_start = lp < rp ? lp : rp;
        current_end = lp > rp ? lp : rp;
    }
    target_page = page_delta > 0 ? current_end + 1 : current_start - 1;
    if (target_page < 0 || target_page >= doc->page_count
        || !ErmReader_GotoPage(doc, target_page, true)) return 0;
    if (!GetLogicalSpreadMetrics(rtd, display, &scale, &lp, &rp,
        &lw, &lh, &rw, &rh, &vertical)) {
        int page_w, page_h;
        scale = LogicalPDFPageScale(rtd, display);
        doc->xoffset = doc->yoffset = 0;
        if (!db_device_size(doc->doc, doc->page_cur, (float)scale, &page_w, &page_h)
            && !rtd->right_to_left && page_w > display->w)
            doc->xoffset = page_w - display->w;
        return 1;
    }
    spread_w = vertical ? (lw > rw ? lw : rw) : lw + rw;
    spread_h = vertical ? lh + rh : (lh > rh ? lh : rh);

    /* Match the renderer's page positions, then choose the page whose
     * centre is highest; on a vertical tie, choose the reading-side page. */
    if (vertical) {
        lx = (spread_w - lw) / 2;
        ly = 0;
        rx = (spread_w - rw) / 2;
        ry = lh;
    } else {
        lx = 0;
        ly = (spread_h - lh) / 2;
        rx = lw;
        ry = (spread_h - rh) / 2;
    }
    left_center_x = lx + lw / 2.0;
    left_center_y = ly + lh / 2.0;
    right_center_x = rx + rw / 2.0;
    right_center_y = ry + rh / 2.0;
    choose_left = left_center_y < right_center_y
        || (left_center_y == right_center_y
            && (rtd->right_to_left
                ? left_center_x <= right_center_x
                : left_center_x >= right_center_x));

    if (choose_left) {
        target_x = lx;
        target_y = ly;
        target_w = lw;
    } else {
        target_x = rx;
        target_y = ry;
        target_w = rw;
    }

    max_x = spread_w > display->w ? spread_w - display->w : 0;
    max_y = spread_h > display->h ? spread_h - display->h : 0;

    /* Align the chosen page's reading-side top corner with the viewport:
     * top-right in LTR, top-left in RTL. The full spread remains pannable. */
    doc->xoffset = rtd->right_to_left
        ? target_x : target_x + target_w - display->w;
    doc->yoffset = target_y;
    if (doc->xoffset < 0) doc->xoffset = 0;
    else if (doc->xoffset > max_x) doc->xoffset = max_x;
    if (doc->yoffset < 0) doc->yoffset = 0;
    else if (doc->yoffset > max_y) doc->yoffset = max_y;

    return 1;
}

static int ScrollLogicalPDFSpread(ErmReader_RTD *rtd, SDL_Surface *display, Uint8 button, int allow_page_turn)
{
    ErmReader_Document *doc = rtd->doc;
    int lp, rp, lw, lh, rw, rh, vertical, spread_w, spread_h;
    int dx = 0, dy = 0, logical_dx, logical_dy, max_x, max_y, step;
    int old_x, old_y, proposed_x, proposed_y;
    double scale;
    switch (button) {
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: dx = -1; break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: dx = 1; break;
        case SDL_CONTROLLER_BUTTON_DPAD_UP: dy = -1; break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: dy = 1; break;
        default: return 0;
    }
    if (!GetLogicalSpreadMetrics(rtd, display, &scale, &lp, &rp,
        &lw, &lh, &rw, &rh, &vertical))
        return ScrollLogicalPDFPage(rtd, display, button, allow_page_turn);
    spread_w = vertical ? (lw > rw ? lw : rw) : lw + rw;
    spread_h = vertical ? lh + rh : (lh > rh ? lh : rh);
    logical_dx = dx;
    logical_dy = dy;
    max_x = spread_w > display->w ? spread_w - display->w : 0;
    max_y = spread_h > display->h ? spread_h - display->h : 0;
    old_x = doc->xoffset < 0 ? 0 : (doc->xoffset > max_x ? max_x : doc->xoffset);
    old_y = doc->yoffset < 0 ? 0 : (doc->yoffset > max_y ? max_y : doc->yoffset);
    doc->xoffset = old_x; doc->yoffset = old_y;
    if ((logical_dx < 0 && old_x <= LOGICAL_PAGE_EDGE_TOLERANCE)
        || (logical_dx > 0 && max_x - old_x <= LOGICAL_PAGE_EDGE_TOLERANCE)
        || (logical_dy < 0 && old_y <= LOGICAL_PAGE_EDGE_TOLERANCE)
        || (logical_dy > 0 && max_y - old_y <= LOGICAL_PAGE_EDGE_TOLERANCE)) {
        if (!allow_page_turn) return 0;
        return LogicalSpreadPageTurn(rtd, display, LogicalPDFPageDelta(rtd, button));
    }
    step = logical_dx ? (int)(display->w * rtd->step) : (int)(display->h * rtd->step);
    if (step < 1) step = 1;
    proposed_x = old_x + logical_dx * step;
    proposed_y = old_y + logical_dy * step;
    doc->xoffset = proposed_x < 0 ? 0 : (proposed_x > max_x ? max_x : proposed_x);
    doc->yoffset = proposed_y < 0 ? 0 : (proposed_y > max_y ? max_y : proposed_y);
    return doc->xoffset != old_x || doc->yoffset != old_y;
}

static int ZoomLogicalPDFSpread(ErmReader_RTD *rtd, SDL_Surface *display, double factor)
{
    ErmReader_Document *doc = rtd->doc;
    int lp, rp, lw, lh, rw, rh, vertical, old_w, old_h, new_w, new_h, max_x, max_y;
    double scale, old_scale, old_fs = doc->finescale, anchor_x, anchor_y;
    int old_x = doc->xoffset, old_y = doc->yoffset;
    if (!GetLogicalSpreadMetrics(rtd, display, &old_scale, &lp, &rp,
        &lw, &lh, &rw, &rh, &vertical))
        return ZoomLogicalPDFPage(rtd, display, factor);
    old_w = vertical ? (lw > rw ? lw : rw) : lw + rw;
    old_h = vertical ? lh + rh : (lh > rh ? lh : rh);
    anchor_x = old_x + display->w / 2.0
        - (old_w < display->w ? (display->w - old_w) / 2.0 : 0);
    anchor_y = old_y + display->h / 2.0
        - (old_h < display->h ? (display->h - old_h) / 2.0 : 0);
    doc->finescale *= factor;
    if (doc->finescale < 0.05) doc->finescale = 0.05;
    if (doc->finescale > 20.0) doc->finescale = 20.0;
    if (doc->finescale == old_fs) return 0;
    if (!GetLogicalSpreadMetrics(rtd, display, &scale, &lp, &rp,
        &lw, &lh, &rw, &rh, &vertical)) {
        doc->finescale = old_fs; return 0;
    }
    /* The anchor is measured in old spread pixels; convert it to the new
     * scale before deriving offsets, otherwise zoom shifts the viewed point. */
    anchor_x *= scale / old_scale;
    anchor_y *= scale / old_scale;
    new_w = vertical ? (lw > rw ? lw : rw) : lw + rw;
    new_h = vertical ? lh + rh : (lh > rh ? lh : rh);
    doc->xoffset = (int)(anchor_x - display->w / 2.0
        + (new_w < display->w ? (display->w - new_w) / 2.0 : 0) + 0.5);
    doc->yoffset = (int)(anchor_y - display->h / 2.0
        + (new_h < display->h ? (display->h - new_h) / 2.0 : 0) + 0.5);
    max_x = new_w > display->w ? new_w - display->w : 0;
    max_y = new_h > display->h ? new_h - display->h : 0;
    if (doc->xoffset < 0) doc->xoffset = 0;
    else if (doc->xoffset > max_x) doc->xoffset = max_x;
    if (doc->yoffset < 0) doc->yoffset = 0;
    else if (doc->yoffset > max_y) doc->yoffset = max_y;
    return 1;
}

/* Render an unmodified page crop into the logical document framebuffer. */
static int RenderLogicalPageRegion(ErmReader_RTD *rtd, SDL_Surface *display,
    int page, int page_w, int page_h, double scale,
    int local_x, int local_y, int width, int height, int dst_x, int dst_y)
{
    (void)page_w;
    (void)page_h;
    return db_render(rtd->doc->doc, page, (float)scale, rtd->night,
        local_x, local_y, width, height, DB_FMT_XRGB8888,
        DstPixel(display, dst_x, dst_y), display->pitch);
}

static void RenderLogicalSpreadPage(ErmReader_RTD *rtd, SDL_Surface *display,
    int page, int px, int py, int pw, int ph, double scale, int *failed_page)
{
    int x1 = px < 0 ? 0 : px, y1 = py < 0 ? 0 : py;
    int x2 = px + pw > display->w ? display->w : px + pw;
    int y2 = py + ph > display->h ? display->h : py + ph;
    const char *error;
    if (x1 >= x2 || y1 >= y2) return;
    {
        int result = RenderLogicalPageRegion(rtd, display, page, pw, ph, scale,
            x1 - px, y1 - py, x2 - x1, y2 - y1, x1, y1);
        if (result == 0) {
            g_rendered_content_this_frame = true;
            RenderPageWarning(display, rtd->doc, page, x1, y1, x2);
            return;
        }
        error = result == -2 ? SDL_GetError() : db_error_message(rtd->doc->doc);
    }
    if (error) {
        SDL_Rect failed = { x1, y1, x2 - x1, y2 - y1 };
        SDL_FillRect(display, &failed, SDL_MapRGB(display->format, 0x28, 0x18, 0x18));
        SDL_SetClipRect(display, &failed);
        DrawString(display, x1 + 8, y1 + 8, "Page cannot be rendered",
            SDL_MapRGB(display->format, 0xFF, 0x80, 0x80));
        DrawString(display, x1 + 8, y1 + 30, error,
            SDL_MapRGB(display->format, 0xE0, 0xE0, 0xE0));
        SDL_SetClipRect(display, NULL);
        fprintf(stderr, "ermReader: logical spread rendering failed on page %d: %s\n",
            page + 1, error);
        if (*failed_page < 0) *failed_page = page;
    }
}

static int RenderLogicalPDFSpread(ErmReader_RTD *rtd, SDL_Surface *display,
    int *failed_page)
{
    int lp, rp, lw, lh, rw, rh, vertical, spread_w, spread_h, ox, oy;
    double scale;
    ErmReader_Document *doc = rtd->doc;
    if (!GetLogicalSpreadMetrics(rtd, display, &scale, &lp, &rp,
        &lw, &lh, &rw, &rh, &vertical))
        return 0;
    spread_w = vertical ? (lw > rw ? lw : rw) : lw + rw;
    spread_h = vertical ? lh + rh : (lh > rh ? lh : rh);
    if (doc->xoffset < 0) doc->xoffset = 0;
    if (doc->yoffset < 0) doc->yoffset = 0;
    if (spread_w <= display->w) doc->xoffset = 0;
    else if (doc->xoffset > spread_w - display->w) doc->xoffset = spread_w - display->w;
    if (spread_h <= display->h) doc->yoffset = 0;
    else if (doc->yoffset > spread_h - display->h) doc->yoffset = spread_h - display->h;
    ox = (spread_w < display->w ? (display->w - spread_w) / 2 : 0) - doc->xoffset;
    oy = (spread_h < display->h ? (display->h - spread_h) / 2 : 0) - doc->yoffset;
    if (vertical) {
        RenderLogicalSpreadPage(rtd, display, lp, ox + (spread_w - lw) / 2,
            oy, lw, lh, scale, failed_page);
        RenderLogicalSpreadPage(rtd, display, rp, ox + (spread_w - rw) / 2,
            oy + lh, rw, rh, scale, failed_page);
    } else {
        RenderLogicalSpreadPage(rtd, display, lp, ox, oy + (spread_h - lh) / 2,
            lw, lh, scale, failed_page);
        RenderLogicalSpreadPage(rtd, display, rp, ox + lw, oy + (spread_h - rh) / 2,
            rw, rh, scale, failed_page);
    }
    return 1;
}

static int RenderLogicalPDFPage(ErmReader_RTD *rtd, SDL_Surface *display, int *failed_page)
{
	ErmReader_Document *doc = rtd->doc;
	double scale;
	int page_w, page_h, page_x, page_y, x1, y1, x2, y2, offset_x, offset_y;
	const char *error = NULL;
	scale = LogicalPDFPageScale(rtd, display);
	if (db_device_size(doc->doc, doc->page_cur, (float)scale,  &page_w, &page_h))
		error = db_error_message(doc->doc);
	if (error)
		goto render_error;

	/* Single-page fallback for unpaired first/last pages. */
	offset_x = doc->xoffset;
	offset_y = doc->yoffset;
	if (offset_x < 0) offset_x = 0;
	if (offset_y < 0) offset_y = 0;
	if (page_w <= display->w) offset_x = 0;
	else if (offset_x > page_w - display->w) offset_x = page_w - display->w;
	if (page_h <= display->h) offset_y = 0;
	else if (offset_y > page_h - display->h) offset_y = page_h - display->h;

	page_x = page_w < display->w ? (display->w - page_w) / 2 : -offset_x;
	page_y = page_h < display->h ? (display->h - page_h) / 2 : -offset_y;
	x1 = page_x < 0 ? 0 : page_x;
	y1 = page_y < 0 ? 0 : page_y;
	x2 = page_x + page_w > display->w ? display->w : page_x + page_w;
	y2 = page_y + page_h > display->h ? display->h : page_y + page_h;
	if (x1 < x2 && y1 < y2) {
        int result = RenderLogicalPageRegion(rtd, display, doc->page_cur,
            page_w, page_h, scale, x1 - page_x, y1 - page_y,
            x2 - x1, y2 - y1, x1, y1);
        if (result == -2)
            error = SDL_GetError();
        else if (result != 0)
            error = db_error_message(doc->doc);
    }
	if (!error) {
		g_rendered_content_this_frame = true;
		if (x1 < x2 && y1 < y2)
			RenderPageWarning(display, doc, doc->page_cur, x1, y1, x2);
		return 0;
	}

render_error:
	{
		SDL_Rect failed = { 0, 0, display->w, display->h };
		SDL_FillRect(display, &failed, SDL_MapRGB(display->format, 0x28, 0x18, 0x18));		DrawString(display, 8, 8, "Page cannot be rendered",
			SDL_MapRGB(display->format, 0xFF, 0x80, 0x80));
		if (error) {			SDL_SetClipRect(display, &failed);
			DrawString(display, 8, 30, error, SDL_MapRGB(display->format, 0xE0, 0xE0, 0xE0));
			SDL_SetClipRect(display, NULL);
			fprintf(stderr, "ermReader: PDF rendering failed on page %d: %s\n",
				doc->page_cur + 1, error);
		}
		if (*failed_page < 0) *failed_page = doc->page_cur;
	}
	return -1;
}

static void ShowActionMessage(const char *message){
	snprintf(g_action_message, sizeof(g_action_message), "%s", message);
	g_action_message_until = SDL_GetTicks() + ACTION_OVERLAY_DURATION_MS;
}

static void RenderActionMessage(SDL_Surface *display)
{
	int text_chars = 0, old_box_w;
	SDL_Rect box;
	const unsigned char *p;
	Uint32 bg = SDL_MapRGB(display->format, 0x30, 0x30, 0x30);

	for (p = (const unsigned char *)g_action_message; *p; p++)
		if ((*p & 0xC0) != 0x80) text_chars++;
	old_box_w = text_chars * 12 + 24;
	box.x = (display->w - old_box_w) / 2;
	if (box.x < 8) box.x = 8;
	box.y = display->h - 28 - 8;
	QueueUITextWithBackground(display, box.x + 12,
		(box.y + 3) * 3 / 4, display->w - box.x - 20, 18, 15,
		g_action_message, 0xF0, 0xF0, 0xF0, 12, 12, -3, 28, bg);
}

static void RenderLogicalPageIndicator(SDL_Surface *display, ErmReader_RTD *rtd,
	ErmReader_Document *doc)
{
	char label[64];
	int first = doc->page_cur, last = first, old_box_w;
	SDL_Rect box;
	Uint32 bg = SDL_MapRGB(display->format, 0x30, 0x30, 0x30);
	if (rtd->side_by_side && doc->page_count > 1) {
		int lp, rp, lw, lh, rw, rh, vertical;
		double scale;
		if (GetLogicalSpreadMetrics(rtd, display, &scale,
			&lp, &rp, &lw, &lh, &rw, &rh, &vertical)) {
			first = lp < rp ? lp : rp;
			last = lp > rp ? lp : rp;
		}
	}
	if (last < doc->page_count && last != first)
		snprintf(label, sizeof(label), "%d-%d / %d", first + 1, last + 1, doc->page_count);
	else
		snprintf(label, sizeof(label), "%d / %d", first + 1, doc->page_count);
	old_box_w = (int)strlen(label) * 12 + 16;
	/* Preserve the previous left edge and padding; the right edge is
	 * determined later from the actual MuPDF-rendered glyph pixels. */
	box.x = (display->w - old_box_w) / 2;
	box.y = 8;
	QueueUITextWithBackground(display, box.x + 8,
		(box.y + 2) * 3 / 4, display->w - box.x - 8, 18, 15,
		label, 0xF0, 0xF0, 0xF0, 8, 8, -2, 24, bg);
}

/* Reflowable formats such as EPUB must be paginated for the current
 * logical display size. MuPDF dimensions and font size are expressed in points. */
static int LayoutDocumentForViewport(ErmReader_RTD *rtd, SDL_Surface *display)
{
	ErmReader_Document *doc;
	float layout_w, layout_h;
	int page, count;

	if (!ErmReader_IsDocValid(rtd) || !display)
		return 0;
	doc = rtd->doc;
	layout_w = display->w * 0.75f;
	layout_h = display->h * 0.75f;
	/* In a spread, each EPUB page must be laid out for its own slot. */
	if (rtd->side_by_side) {
		if (rtd->spread_vertical)
			layout_h *= 0.5f;
		else
			layout_w *= 0.5f;
	}
	page = doc->page_cur;
	count = db_layout(doc->doc, &page, layout_w, layout_h,
		(float)(rtd->reading_font_size >= 8 && rtd->reading_font_size <= 32
			? rtd->reading_font_size : 12));
	if (count < 0)
	{
		fprintf(stderr, "ermReader: document layout failed: %s\n",
			db_error_message(doc->doc));
		return -1;
	}
	if (count > 0)
	{
		/* Version-4 progress is mapped against the actual viewport pagination,
		 * not the temporary A4 layout used while opening a reflowable document. */
		if (doc->has_restore_progress) {
			page = count > 1
				? (int)(doc->restore_progress * (count - 1) + 0.5)
				: 0;
			doc->has_restore_progress = false;
		}
		doc->page_count = count;
		doc->page_cur = page;
		doc->xoffset = 0;
		doc->yoffset = 0;

		/* Reflowable destinations change page number after pagination changes.
		 * Rebuild only an already-created TOC and preserve its visibility. */
		if (g_toc) {
			bool was = g_toc_active;
			BuildTOC(rtd);
			SyncTOCToPage(doc->page_cur);
			g_toc_active = was;
		}
	}
	return 0;
}
 
static int	Render( ErmReader_RTD *rtd, int *failed_page, bool render_content, bool render_overlay )
{
	ErmReader_Document *doc;
	SDL_Surface *display;
	SDL_Rect rect;
	int rotation;

	*failed_page = -1;
	g_rendered_content_this_frame = false;
	display = DrawSurface();
	if (!display)
		return -1;

	if (render_content && ErmReader_IsDocValid(rtd))
	{
		doc = rtd->doc;
		rotation = doc->rotation & 3;
		if (rotation != g_reader_rotation)
		{
			int ow, oh;
			if (SDL_GetRendererOutputSize(g_renderer, &ow, &oh) != 0
				|| CreateFramebuffer(((rotation + g_display_rotation) & 1) ? oh : ow,
					((rotation + g_display_rotation) & 1) ? ow : oh) != 0)
			{
				fprintf(stderr, "ermReader: logical framebuffer resize failed: %s\n",
					SDL_GetError());
				*failed_page = doc->page_cur;
				return -1;
			}
			g_reader_rotation = rotation;
			display = DrawSurface();
			if (LayoutDocumentForViewport(rtd, display))
			{
				*failed_page = doc->page_cur;
				return -1;
			}
		}
		SDL_FillRect(display, NULL, SDL_MapRGB(display->format,
			rtd->night ? 0x00 : rtd->c_background.r,
			rtd->night ? 0x00 : rtd->c_background.g,
			rtd->night ? 0x00 : rtd->c_background.b));
		if (!(rtd->side_by_side && doc->page_count > 1
			&& RenderLogicalPDFSpread(rtd, display, failed_page)))
			(void)RenderLogicalPDFPage(rtd, display, failed_page);
	}
	else if (render_content)
	{
		rect.x = rect.y = 0;
		rect.w = display->w;
		rect.h = display->h;
		if (rtd->night)
			SDL_FillRect(display, &rect, SDL_MapRGB(display->format, 0x10, 0x10, 0x10));
		else
			SDL_FillRect(display, &rect, SDL_MapRGB(display->format,
				rtd->c_background.r, rtd->c_background.g, rtd->c_background.b));
	}


	if (render_content && ErmReader_IsDocValid(rtd) && g_page_indicator_pending)
	{
		g_page_indicator_until = SDL_GetTicks() + PAGE_INDICATOR_DURATION_MS;
		g_page_indicator_pending = 0;
	}
	if (render_overlay && g_overlay_fb)
	{
		bool page_indicator_visible = ErmReader_IsDocValid(rtd) && g_state == NORMAL
			&& g_page_indicator_until
			&& !SDL_TICKS_PASSED(SDL_GetTicks(), g_page_indicator_until);
		bool action_message_visible = g_state == NORMAL && g_action_message[0]
			&& g_action_message_until
			&& !SDL_TICKS_PASSED(SDL_GetTicks(), g_action_message_until);
		g_overlay_visible = g_toc_active || g_help_active
			|| g_state == MAIN_MENU || g_state == OPTIONS
			|| page_indicator_visible || action_message_visible;
		/* An empty overlay needs no surface clear, text composition, upload,
		 * or second texture copy. Its stale texture is simply not presented. */
		if (g_overlay_visible)
		{
			SDL_FillRect(g_overlay_fb, NULL,
				SDL_MapRGBA(g_overlay_fb->format, 0, 0, 0, 0));
			if (ErmReader_IsDocValid(rtd))
				RenderTOC(g_overlay_fb, rtd);
			RenderHelp(g_overlay_fb, rtd);
			if (g_state == MAIN_MENU)
				RenderMainMenu(g_overlay_fb);
			else if (g_state == OPTIONS)
				RenderOptionsPanel(g_overlay_fb, rtd);
			if (page_indicator_visible)
				RenderLogicalPageIndicator(g_overlay_fb, rtd, rtd->doc);
			if (action_message_visible)
				RenderActionMessage(g_overlay_fb);
			FlushUIText(g_overlay_fb, ErmReader_IsDocValid(rtd) ? rtd->doc->doc : NULL);
		}
	}
	Present(render_content, render_overlay);
	return *failed_page >= 0 ? -1 : 0;
}

static void	CloseCurrentFile( ErmReader_RTD *rtd, unsigned short *flags )
{
	if (ErmReader_IsDocValid( rtd))
		ErmReader_Close( rtd );

	/* There is exactly one document: closing it exits the reader. */
	*flags |= FLAG_QUIT;
	*flags &= ~FLAG_RENDER;
}

static void SetLogicalPageStart(ErmReader_RTD *rtd, SDL_Surface *display);

/* Reset the viewport to the physical reading edge after changing reading
 * direction. The selected logical offset axis depends on reader rotation. */
static void SetLogicalPageStart(ErmReader_RTD *rtd, SDL_Surface *display)
{
	ErmReader_Document *doc = rtd->doc;
	int page_w, page_h, max_x, max_y;
	double scale;
	int rotation = doc->rotation & 3;
	scale = LogicalPDFPageScale(rtd, display);
	doc->xoffset = doc->yoffset = 0;
	if (db_device_size(doc->doc, doc->page_cur, (float)scale, 
		&page_w, &page_h))
		return;
	max_x = page_w > display->w ? page_w - display->w : 0;
	max_y = page_h > display->h ? page_h - display->h : 0;

	/* Select the physical reading edge in logical page coordinates. */
	if (rtd->right_to_left)
	{
		switch (rotation)
		{
			case 1: doc->yoffset = 0; break;
			case 2: doc->xoffset = 0; break;
			case 3: doc->yoffset = max_y; break;
			default: doc->xoffset = max_x; break;
		}
	}
	else
	{
		switch (rotation)
		{
			case 1: doc->yoffset = max_y; break;
			case 2: doc->xoffset = max_x; break;
			case 3: doc->yoffset = 0; break;
			default: doc->xoffset = 0; break;
		}
	}
}

/* Scroll in screen directions and change pages at the corresponding edges. */


static void SkipPages(ErmReader_Document *doc, ErmReader_RTD *rtd, int delta,
	unsigned short *flags)
{
	int page, max_x, max_y;

	if (!doc)
		return;
	page = doc->page_cur + (rtd->right_to_left ? -delta : delta);
	if (page < 0) page = 0;
	else if (page >= doc->page_count) page = doc->page_count - 1;
	if (page == doc->page_cur || !ErmReader_GotoPage(doc, page, false))
		return;

	if (rtd->side_by_side && doc->page_count > 1)
	{
		int lp, rp, lw, lh, rw, rh, vertical;
		double scale;
		if (GetLogicalSpreadMetrics(rtd, DrawSurface(), &scale,
			&lp, &rp, &lw, &lh, &rw, &rh, &vertical))
		{
			int spread_w = vertical ? (lw > rw ? lw : rw) : lw + rw;
			int spread_h = vertical ? lh + rh : (lh > rh ? lh : rh);
			max_x = spread_w > DrawSurface()->w ? spread_w - DrawSurface()->w : 0;
			max_y = spread_h > DrawSurface()->h ? spread_h - DrawSurface()->h : 0;
		}
		else
		{
			int page_w, page_h;
			if (db_device_size(doc->doc, doc->page_cur,
				(float)LogicalPDFPageScale(rtd, DrawSurface()), &page_w, &page_h))
			{
				*flags |= FLAG_RENDER;
				return;
			}
			max_x = page_w > DrawSurface()->w ? page_w - DrawSurface()->w : 0;
			max_y = page_h > DrawSurface()->h ? page_h - DrawSurface()->h : 0;
		}
	}
	else
	{
		int page_w, page_h;
		if (db_device_size(doc->doc, doc->page_cur,
			(float)LogicalPDFPageScale(rtd, DrawSurface()),  &page_w, &page_h))
		{
			*flags |= FLAG_RENDER;
			return;
		}
		max_x = page_w > DrawSurface()->w ? page_w - DrawSurface()->w : 0;
		max_y = page_h > DrawSurface()->h ? page_h - DrawSurface()->h : 0;
	}
	if (doc->xoffset < 0) doc->xoffset = 0;
	if (doc->yoffset < 0) doc->yoffset = 0;
	if (doc->xoffset > max_x) doc->xoffset = max_x;
	if (doc->yoffset > max_y) doc->yoffset = max_y;
	*flags |= FLAG_RENDER;
}

static void HelpStepSelection(int dir, int height)
{
	int count = HelpVisibleLineCount();
	int visible = (height - GuiScale(88)) / GuiScale(36);
	int max_scroll;
	if (visible < 1) visible = 1;
	if (dir > 0 && g_help_selected < count - 1)
		g_help_selected++;
	else if (dir < 0 && g_help_selected > 0)
		g_help_selected--;
	max_scroll = count > visible ? count - visible : 0;
	if (g_help_selected < g_help_scroll)
		g_help_scroll = g_help_selected;
	else if (g_help_selected >= g_help_scroll + visible)
		g_help_scroll = g_help_selected - visible + 1;
	if (g_help_scroll > max_scroll)
		g_help_scroll = max_scroll;
}

/* Input has already been rotated into logical overlay coordinates. */
static int HelpScrollDirection(Uint8 button)
{
	if (button == SDL_CONTROLLER_BUTTON_DPAD_UP) return -1;
	if (button == SDL_CONTROLLER_BUTTON_DPAD_DOWN) return 1;
	return 0;
}

static void HelpListNavStart(Uint8 button, int dir)
{
	if (!dir) return;
	g_list_nav_dir = dir;
	g_list_nav_button = button;
	g_list_nav_next = SDL_GetTicks() + LIST_NAV_DELAY_MS;
}

static int HelpMaxScrollForHeight(int height)
{
	int visible = (height - GuiScale(88)) / GuiScale(36);
	int count = HelpVisibleLineCount();
	if (visible < 1) visible = 1;
	return count > visible ? count - visible : 0;
}

static RState	OpenHelpPanel( unsigned short *flags )
{
	StopHeldZoom();
	if (g_help_active)
	{
		ListNavStop();
		g_help_active = false;
		*flags |= FLAG_OVERLAY;
		return g_help_return_state;
	}
	
	g_toc_active = false;
	ListNavStop();
	g_help_active = true;
	for (int i = 0; i < HELP_SECTION_COUNT; i++)
		g_help_section_open[i] = false;
	g_help_scroll = 0;
	g_help_selected = 0;
	*flags |= FLAG_OVERLAY;
	return HELP;
}

static void RenderHelpContent(SDL_Surface *display, ErmReader_RTD *rtd)
{
	SDL_Rect panel;
	int x0, y0 = GuiScale(80), line_h = GuiScale(27), visual_line_h = GuiScale(36);
	int visible, i, max_scroll, panel_extent, count;
	if (!g_help_active)
		return;

	panel_extent = display->w * rtd->help_panel_width / 100;
	panel.x = display->w - panel_extent; panel.y = 0;
	panel.w = panel_extent; panel.h = display->h;
	x0 = panel.x + GuiScale(4);
	SDL_FillRect(display, &panel,
		SDL_MapRGBA(display->format, 0x30, 0x30, 0x30, 0xFF));

	DrawUtf8(display, x0, GuiScale(8), panel_extent - GuiScale(8), line_h,
		"Controls  (B / Start: close)", 0xFF, 0xFF, 0xCC);
	DrawUtf8(display, x0, GuiScale(44), panel_extent - GuiScale(8), line_h,
		"Up/Down: select   Left/Right: fold   L1: widen   R1: narrow", 0x80, 0x80, 0x90);
	visible = (display->h - y0 - GuiScale(8)) / visual_line_h;
	if (visible < 1) visible = 1;
	count = HelpVisibleLineCount();
	max_scroll = count > visible ? count - visible : 0;
	if (g_help_scroll > max_scroll) g_help_scroll = max_scroll;
	if (g_help_selected >= count) g_help_selected = count ? count - 1 : 0;
	if (g_help_selected < g_help_scroll) g_help_scroll = g_help_selected;
	if (g_help_selected >= g_help_scroll + visible)
		g_help_scroll = g_help_selected - visible + 1;

	for (i = 0; i < visible && g_help_scroll + i < count; i++)
	{
		int source_line = HelpLineAtVisibleIndex(g_help_scroll + i);
		int y = y0 + i * line_h;
		int section;
		const char *line;
		char display_line[256];
		Uint8 r = 0xD0, g = 0xD0, b = 0xD0;
		if (source_line < 0) continue;
		line = g_help_lines[source_line];
		section = HelpSectionForLine(source_line);
		if (section >= 0)
		{
			snprintf(display_line, sizeof(display_line), "%s %s",
				g_help_section_open[section] ? "-" : "+", line);
			r = 0xFF; g = 0xFF; b = 0xCC;
		}
		else
			snprintf(display_line, sizeof(display_line), "%s", line);

		if (g_help_scroll + i == g_help_selected) {
			r = 0xFF;
			g = 0xFF;
			b = 0x00;
			QueueUITextWithRowHighlight(display, x0, y, panel_extent - 8,
				line_h, GuiScale(21), display_line, r, g, b, panel.x, panel_extent,
				visual_line_h,
				SDL_MapRGBA(display->format, 0x2E, 0x2E, 0x5E, 0xFF));
		} else {
			DrawUtf8(display, x0, y, panel_extent - 8, line_h,
				display_line, r, g, b);
		}
	}
	if (max_scroll > 0 && g_help_scroll < max_scroll)
		DrawUtf8(display, panel.x + panel_extent - GuiScale(88), display->h - GuiScale(36), GuiScale(80),
			line_h, "more", 0x80, 0x80, 0x90);
}

static void RenderMainMenu(SDL_Surface *display)
{
	SDL_Rect panel, border;
	int panel_w = display->w < GuiScale(480) ? display->w - GuiScale(24) : GuiScale(420);
	int panel_h = GuiScale(244);
	int x = (display->w - panel_w) / 2;
	int y = (display->h - panel_h) / 2;
	int pad = GuiScale(24), row_y = y + GuiScale(76), row_gap = GuiScale(44), i;
	const char *items[] = { "Options", "Help", "Exit" };
	Uint32 background = SDL_MapRGBA(display->format, 0x20, 0x20, 0x20, 0xF4);
	Uint32 outline = SDL_MapRGBA(display->format, 0x88, 0x88, 0x98, 0xFF);
	Uint32 selected = SDL_MapRGBA(display->format, 0x2E, 0x2E, 0x5E, 0xFF);

	panel.x = x; panel.y = y; panel.w = panel_w; panel.h = panel_h;
	SDL_FillRect(display, &panel, background);
	border = panel;
	border.h = GuiScale(2); SDL_FillRect(display, &border, outline);
	border.y = y + panel_h - GuiScale(2); SDL_FillRect(display, &border, outline);
	border = panel; border.w = GuiScale(2); SDL_FillRect(display, &border, outline);
	border.x = x + panel_w - GuiScale(2); SDL_FillRect(display, &border, outline);

	DrawUtf8Pixels(display, x + pad, y + GuiScale(20), panel_w - 2 * pad,
		GuiScale(34), 26, "Menu", 0xF0, 0xF0, 0xF0);
	for (i = 0; i < 3; i++)
	{
		int item_y = row_y + i * row_gap;
		if (i == g_main_menu_selection)
			QueueUITextWithRowHighlightPixels(display, x + pad, item_y,
				panel_w - 2 * pad, 30, 22, items[i], 0xFF, 0xFF, 0x00,
				x + GuiScale(12), panel_w - GuiScale(24), GuiScale(34), selected);
		else
			DrawUtf8Pixels(display, x + pad, item_y, panel_w - 2 * pad,
				GuiScale(30), 22, items[i], 0xD0, 0xD0, 0xD0);
	}
	DrawUtf8Pixels(display, x + pad, y + panel_h - GuiScale(30),
		panel_w - 2 * pad, GuiScale(20), 14, "A: select    B: close",
		0x90, 0x90, 0xA0);
}

static void RenderOptionsPanel(SDL_Surface *display, ErmReader_RTD *rtd)
{
	ErmReader_Document *doc = ErmReader_IsDocValid(rtd) ? rtd->doc : NULL;
	SDL_Rect panel, border;
	int panel_w = display->w * 3 / 5;
	int panel_h = GuiScale(500);
	int x, y;
	int pad = GuiScale(24), row_y, row_gap = GuiScale(38), i;
	Uint32 selected = SDL_MapRGBA(display->format, 0x2E, 0x2E, 0x5E, 0xFF);
	char row_text[10][96], rotation[32], gui_size[24];
	const char *labels[10] = {
		"Night mode", "Reading direction", "Dual-page mode",
		"Spread orientation", "Cover-page offset", "Page rotation",
		"Page fit", "Controller layout", "Rotate face buttons", "GUI font size"
	};
	const char *values[10];

	if (panel_w < GuiScale(360)) panel_w = display->w - GuiScale(24);
	if (panel_w > GuiScale(560)) panel_w = GuiScale(560);
	if (panel_h > display->h - GuiScale(24)) panel_h = display->h - GuiScale(24);
	x = (display->w - panel_w) / 2;
	y = (display->h - panel_h) / 2;
	row_y = y + GuiScale(78);

	snprintf(gui_size, sizeof(gui_size), "%d px", rtd->gui_font_size);
	values[9] = gui_size;
	values[0] = rtd->night ? "On" : "Off";
	values[1] = rtd->right_to_left ? "Right to left" : "Left to right";
	values[2] = rtd->side_by_side ? "On" : "Off";
	values[3] = rtd->spread_vertical ? "Vertical" : "Horizontal";
	values[4] = rtd->cover_page_offset ? "On" : "Off";
	if (doc) {
		snprintf(rotation, sizeof(rotation), "%d degrees",
			(doc->rotation & 3) * 90);
		values[5] = rotation;
		values[6] = doc->fit_method == HEIGHT ? "Height"
			: doc->fit_method == PAGE ? "Page" : "Width";
	} else {
		values[5] = "Unavailable";
		values[6] = "Unavailable";
	}
	values[7] = rtd->xbox_layout ? "Xbox" : "Nintendo";
	values[8] = rtd->face_buttons_rotate ? "On" : "Off";

	panel.x = x; panel.y = y; panel.w = panel_w; panel.h = panel_h;
	SDL_FillRect(display, &panel,
		SDL_MapRGBA(display->format, 0x30, 0x30, 0x30, 0xF4));
	border = panel;
	border.h = GuiScale(2);
	SDL_FillRect(display, &border,
		SDL_MapRGBA(display->format, 0x88, 0x88, 0x98, 0xFF));
	border.y = y + panel_h - GuiScale(2);
	SDL_FillRect(display, &border,
		SDL_MapRGBA(display->format, 0x88, 0x88, 0x98, 0xFF));

	DrawUtf8Pixels(display, x + pad, y + GuiScale(18), panel_w - 2 * pad,
		GuiScale(34), 26, "Options", 0xF0, 0xF0, 0xF0);
	for (i = 0; i < 10; i++) {
		int item_y = row_y + i * row_gap;
		int disabled = (i == 3 || i == 4) && !rtd->side_by_side;
		Uint8 color = disabled ? 0x70 : 0xD8;
		snprintf(row_text[i], sizeof(row_text[i]), "%s: %s",
			labels[i], values[i]);
		if (i == g_options_selection)
			QueueUITextWithRowHighlightPixels(display, x + pad, item_y,
				panel_w - 2 * pad, 28, 19, row_text[i], 0xFF, 0xFF, 0x00,
				x + GuiScale(12), panel_w - GuiScale(24), GuiScale(32), selected);
		else
			DrawUtf8Pixels(display, x + pad, item_y, panel_w - 2 * pad,
				GuiScale(28), GuiScale(19), row_text[i], color, color, color);
	}
	DrawUtf8Pixels(display, x + pad, y + panel_h - GuiScale(34),
		panel_w - 2 * pad, GuiScale(20), 14,
		"Up/Down: choose   Left/Right or A: change   B: back",
		0x90, 0x90, 0xA0);
}

static RState MainMenuInput(ErmReader_RTD *rtd, Uint8 button, unsigned short *flags)
{
	switch (button)
	{
		case SDL_CONTROLLER_BUTTON_B:
			ListNavStop(); *flags |= FLAG_OVERLAY; return NORMAL;
		case SDL_CONTROLLER_BUTTON_DPAD_UP:
		case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
			g_main_menu_selection = (g_main_menu_selection + 2) % 3;
			*flags |= FLAG_OVERLAY; break;
		case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
		case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
			g_main_menu_selection = (g_main_menu_selection + 1) % 3;
			*flags |= FLAG_OVERLAY; break;
		case SDL_CONTROLLER_BUTTON_A:
			ListNavStop();
			if (g_main_menu_selection == 0) { *flags |= FLAG_OVERLAY; return OPTIONS; }
			if (g_main_menu_selection == 1) {
				g_help_return_state = MAIN_MENU;
				return OpenHelpPanel(flags);
			}
			CloseCurrentFile(rtd, flags);
			return NORMAL;
		default: break;
	}
	return MAIN_MENU;
}

static RState OptionsInput(ErmReader_RTD *rtd, Uint8 button, unsigned short *flags)
{
	ErmReader_Document *doc = ErmReader_IsDocValid(rtd) ? rtd->doc : NULL;
	SDL_Surface *display = DrawSurface();
	int direction = 0;

	if (button == SDL_CONTROLLER_BUTTON_B || button == SDL_CONTROLLER_BUTTON_START)
	{
		ListNavStop();
		*flags |= FLAG_OVERLAY;
		return MAIN_MENU;
	}
	if (button == SDL_CONTROLLER_BUTTON_DPAD_UP) {
		g_options_selection = (g_options_selection + 9) % 10;
		*flags |= FLAG_OVERLAY;
		return OPTIONS;
	}
	if (button == SDL_CONTROLLER_BUTTON_DPAD_DOWN) {
		g_options_selection = (g_options_selection + 1) % 10;
		*flags |= FLAG_OVERLAY;
		return OPTIONS;
	}
	if (button == SDL_CONTROLLER_BUTTON_DPAD_LEFT)
		direction = -1;
	else if (button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT
		|| button == SDL_CONTROLLER_BUTTON_A)
		direction = 1;
	else
		return OPTIONS;

	switch (g_options_selection)
	{
		case 0:
			rtd->night = !rtd->night;
			break;
		case 1:
			rtd->right_to_left = !rtd->right_to_left;
			if (doc) {
				if (rtd->side_by_side && doc->page_count > 1)
					doc->xoffset = doc->yoffset = 0;
				else
					SetLogicalPageStart(rtd, display);
			}
			break;
		case 2:
			rtd->side_by_side = !rtd->side_by_side;
			if (doc) {
				doc->xoffset = doc->yoffset = 0;
				if (LayoutDocumentForViewport(rtd, display))
					*flags |= FLAG_QUIT;
			}
			break;
		case 3:
			if (!rtd->side_by_side) break;
			rtd->spread_vertical = !rtd->spread_vertical;
			if (doc) {
				doc->xoffset = doc->yoffset = 0;
				if (LayoutDocumentForViewport(rtd, display))
					*flags |= FLAG_QUIT;
			}
			break;
		case 4:
			if (!rtd->side_by_side) break;
			rtd->cover_page_offset = !rtd->cover_page_offset;
			if (doc) doc->xoffset = doc->yoffset = 0;
			break;
		case 5:
			if (!doc) break;
			if (direction > 0) ErmReader_RotateRight(doc);
			else ErmReader_RotateLeft(doc);
			doc->xoffset = doc->yoffset = 0;
			break;
		case 6:
			if (!doc) break;
			if (direction > 0)
				doc->fit_method = doc->fit_method == WIDTH ? HEIGHT
					: doc->fit_method == HEIGHT ? PAGE : WIDTH;
			else
				doc->fit_method = doc->fit_method == WIDTH ? PAGE
					: doc->fit_method == PAGE ? HEIGHT : WIDTH;
			doc->finescale = 1;
			doc->xoffset = doc->yoffset = 0;
			break;
		case 7:
			rtd->xbox_layout = !rtd->xbox_layout;
			break;
		case 8:
			rtd->face_buttons_rotate = !rtd->face_buttons_rotate;
			break;
		case 9:
			rtd->gui_font_size += direction * 2;
			if (rtd->gui_font_size < 14) rtd->gui_font_size = 14;
			if (rtd->gui_font_size > 30) rtd->gui_font_size = 30;
			g_gui_font_size = rtd->gui_font_size;
			break;
		default:
			break;
	}
	ErmReader_SaveSettings(rtd);
	if (doc && (g_options_selection == 5 || g_options_selection == 6))
		ErmReader_SaveDocumentState(doc);
	if (g_options_selection <= 6)
		*flags |= FLAG_RENDER;
	else
		*flags |= FLAG_OVERLAY;
	return OPTIONS;
}

static RState HelpInput(ErmReader_RTD *rtd, Uint8 button, unsigned short *flags)
{
	int dir;
	int source_line = HelpLineAtVisibleIndex(g_help_selected);
	int section = source_line >= 0 ? HelpSectionForLine(source_line) : -1;
	switch (button)
	{
		case SDL_CONTROLLER_BUTTON_B:
		case SDL_CONTROLLER_BUTTON_START:
			ListNavStop();
			g_help_active = false;
			*flags |= FLAG_OVERLAY;
			return g_help_return_state;
		case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
			AdjustPanelWidth(rtd, true, 1, flags);
			break;
		case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
			AdjustPanelWidth(rtd, true, -1, flags);
			break;
		default:
			dir = HelpScrollDirection(button);
			if (dir)
			{
				HelpStepSelection(dir, DrawSurface()->h);
				HelpListNavStart(button, dir);
				*flags |= FLAG_OVERLAY;
			}
			else if (section >= 0
				&& (button == SDL_CONTROLLER_BUTTON_DPAD_LEFT
					|| button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT))
			{
				bool open = button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
				if (g_help_section_open[section] != open)
				{
					g_help_section_open[section] = open;
					if (!open)
					{
						int i;
						for (i = 0; i < g_help_selected; i++)
							if (HelpSectionForLine(HelpLineAtVisibleIndex(i)) == section)
								g_help_selected = i;
					}
					if (g_help_scroll > HelpMaxScrollForHeight(DrawSurface()->h))
						g_help_scroll = HelpMaxScrollForHeight(DrawSurface()->h);
					*flags |= FLAG_OVERLAY;
				}
			}
			break;
	}
	return HELP;
}

static RState	OpenTOCPanel( ErmReader_RTD *rtd, unsigned short *flags )
{
	ListNavStop();
	/* Opening an overlay must cancel any pending held-zoom repeat. */
	StopHeldZoom();
	/* Select tap toggles the TOC. */
	if (g_toc_active)
	{
		g_toc_active = false;
		*flags |= FLAG_OVERLAY;
		return NORMAL;
	}
	
	if (!ErmReader_IsDocValid( rtd))
		return NORMAL;
	
	g_help_active = false;
	EnsureTOC( rtd );
	CollapseTOCBranches(g_toc);
	SyncTOCToPage( rtd->doc->page_cur );
	g_toc_active = true;
	*flags |= FLAG_OVERLAY;
	return TOC;
}

static RState NormalInput(ErmReader_RTD *rtd, Uint8 button, unsigned short *flags, int allow_page_turn)
{
	ErmReader_Document *doc = ErmReader_IsDocValid(rtd) ? rtd->doc : NULL;
	SDL_Surface *display = DrawSurface();

	if (!doc)
		return button == SDL_CONTROLLER_BUTTON_START
			? OpenTOCPanel(rtd, flags) : NORMAL;

	switch (button)
	{
		case SDL_CONTROLLER_BUTTON_DPAD_UP:
		case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
		case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
		case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
			if (rtd->side_by_side && doc->page_count > 1)
			{
				if (ScrollLogicalPDFSpread(rtd, display, button, allow_page_turn))
					*flags |= FLAG_RENDER;
			}
			else if (ScrollLogicalPDFPage(rtd, display, button, allow_page_turn))
				*flags |= FLAG_RENDER;
			break;
		case SDL_CONTROLLER_BUTTON_A:
			doc->fit_method = doc->fit_method == WIDTH ? HEIGHT
				: doc->fit_method == HEIGHT ? PAGE : WIDTH;
			doc->finescale = 1;
			doc->xoffset = doc->yoffset = 0;
			ShowActionMessage(doc->fit_method == WIDTH ? "Fit: width"
				: doc->fit_method == HEIGHT ? "Fit: height" : "Fit: page");
			*flags |= FLAG_RENDER;
			break;
		case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
		case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
		{
			int page_delta = LogicalPDFPageDelta(rtd, button);
			if (rtd->side_by_side && doc->page_count > 1)
			{
				if (LogicalSpreadPageTurn(rtd, display, page_delta))
					*flags |= FLAG_RENDER;
			}
			else if (page_delta && ErmReader_GotoPage(doc,
				doc->page_cur + page_delta, true))
				*flags |= FLAG_RENDER;
			break;
		}
		case SDL_CONTROLLER_BUTTON_START:
			StopHeldZoom();
			g_main_menu_selection = 0;
			*flags |= FLAG_RENDER;
			return MAIN_MENU;
		default:
			break;
	}
	return NORMAL;
}

/* Apply Select+button shortcuts directly from controller input. */
static void SelectChord(ErmReader_RTD *rtd, Uint8 button, unsigned short *flags)
{
	ErmReader_Document *doc = ErmReader_IsDocValid(rtd) ? rtd->doc : NULL;
	SDL_Surface *display = DrawSurface();

	switch (button)
	{
		case SDL_CONTROLLER_BUTTON_B:
			rtd->night = !rtd->night;
			ShowActionMessage(rtd->night ? "Night mode ON" : "Night mode OFF");
			ErmReader_SaveSettings(rtd);
			*flags |= FLAG_RENDER;
			break;
		case SDL_CONTROLLER_BUTTON_X:
			rtd->cover_page_offset = !rtd->cover_page_offset;
			if (doc)
				doc->xoffset = doc->yoffset = 0;
			ShowActionMessage(rtd->cover_page_offset
				? "Cover-page offset ON" : "Cover-page offset OFF");
			ErmReader_SaveSettings(rtd);
			*flags |= FLAG_RENDER;
			break;
		case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
		case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
			if (db_cycle_reading_font(button == SDL_CONTROLLER_BUTTON_DPAD_LEFT ? -1 : 1) == 0) {
				const char *family = db_get_reading_font();
				char message[80];
				if (family) {
					snprintf(rtd->reading_font, sizeof(rtd->reading_font), "%s", family);
					ErmReader_SaveSettings(rtd);
				}
				if (doc && db_is_reflowable(doc->doc)) {
					if (LayoutDocumentForViewport(rtd, display) == 0)
						snprintf(message, sizeof(message), "Font: %.68s",
							family ? family : "Default");
					else
						snprintf(message, sizeof(message), "Font change failed");
				} else {
					snprintf(message, sizeof(message), "Font: %.68s",
						family ? family : "Default");
				}
				/* Queue feedback after the live-document relayout and request a
				 * frame even when the document is fixed-layout. */
				ShowActionMessage(message);
				*flags |= FLAG_RENDER;
			}
			break;
		case SDL_CONTROLLER_BUTTON_DPAD_UP:
		case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
			if (doc) {
				int delta = button == SDL_CONTROLLER_BUTTON_DPAD_UP ? 1 : -1;
				rtd->reading_font_size += delta;
				if (rtd->reading_font_size < 8) rtd->reading_font_size = 8;
				if (rtd->reading_font_size > 32) rtd->reading_font_size = 32;
				if (db_is_reflowable(doc->doc)) {
					if (LayoutDocumentForViewport(rtd, display))
						*flags |= FLAG_QUIT;
					*flags |= FLAG_RENDER;
				}
				{
					char message[96];
					snprintf(message, sizeof(message), "Font size: %d pt", rtd->reading_font_size);
					ShowActionMessage(message);
				}
				ErmReader_SaveSettings(rtd);
			}
			break;
		case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
			rtd->right_to_left = !rtd->right_to_left;
			ShowActionMessage(rtd->right_to_left ? "Manga mode" : "Regular mode");
			if (doc)
			{
				if (rtd->side_by_side && doc->page_count > 1)
					doc->xoffset = doc->yoffset = 0;
				else
					SetLogicalPageStart(rtd, display);
			}
			ErmReader_SaveSettings(rtd);
			*flags |= FLAG_RENDER;
			break;
		case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
			rtd->side_by_side = !rtd->side_by_side;
			ShowActionMessage(rtd->side_by_side ? "Dual-page mode ON" : "Dual-page mode OFF");
			if (doc) {
				doc->xoffset = doc->yoffset = 0;
				if (LayoutDocumentForViewport(rtd, display))
					*flags |= FLAG_QUIT;
			}
			ErmReader_SaveSettings(rtd);
			*flags |= FLAG_RENDER;
			break;
		default:
			break;
	}
}
static SDL_GameController *OpenFirstController( void )
{
	int i;

	for (i = 0; i < SDL_NumJoysticks(); i++)
	{
		SDL_GameController *controller;

		if (!SDL_IsGameController( i ))
			continue;

		controller = SDL_GameControllerOpen( i );
		if (controller)
			return controller;
	}

	return NULL;
}

static bool DocumentStateEqual( const ErmReader_Document *a, const ErmReader_Document *b )
{
	return a->page_cur == b->page_cur && a->xoffset == b->xoffset
		&& a->yoffset == b->yoffset && a->rotation == b->rotation
		&& a->fit_method == b->fit_method
		&& a->finescale == b->finescale;
}

int	ErmReader_SDL_Main( ErmReader_RTD *rtd )
{
	SDL_GameController	*controller = NULL;
	SDL_Surface	*display;
	SDL_Event	event;
	unsigned short	flags = FLAG_RENDER;
	unsigned char	event_count;
	ErmReader_Document state_snapshot;
	bool state_dirty = false;
	Uint32 state_save_at = 0;
	int exit_status = 0;

	g_gui_font_size = rtd->gui_font_size >= 14 && rtd->gui_font_size <= 30
		? rtd->gui_font_size : 21;
	
	if (SDL_Init( SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER ))
	{
		fprintf( stderr, "SDL_Init failed: %s\n", SDL_GetError() );
		return ERMREADER_EXIT_SDL_INIT;
	}
	
	/* Open the first recognized SDL GameController at startup. */
	SDL_GameControllerEventState( SDL_ENABLE );
	controller = OpenFirstController();

	/* SDL2: window + renderer, drawing goes into an off-screen XRGB8888 framebuffer (see Present) */
	{
		Uint32	wflags = SDL_WINDOW_RESIZABLE;
		int	ww, wh, ow, oh;
		SDL_DisplayMode dm;

		g_display_rotation = rtd->display_rotation & 3;
		g_reader_rotation = ErmReader_IsDocValid(rtd) ? (rtd->doc->rotation & 3) : 0;
		if (rtd->flags & ERMREADER_FULLSCREEN)
			wflags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
		if (SDL_GetDesktopDisplayMode( 0, &dm ) == 0)
		{
			ww = dm.w;
			wh = dm.h;
		}
		else
		{
			ww = 640;
			wh = 480;
		}
		
		SDL_SetHint( SDL_HINT_RENDER_SCALE_QUALITY, "0" );
		g_window = SDL_CreateWindow( "ermReader - the document reader", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, ww, wh, wflags );
		g_renderer = g_window ? SDL_CreateRenderer( g_window, -1, 0 ) : NULL;
		if (g_renderer)
		{
			SDL_RendererInfo info;
			const char *video_driver = SDL_GetCurrentVideoDriver();
			fprintf( stderr, "SDL video driver: %s\n", video_driver ? video_driver : "(none)" );
			if (SDL_GetRendererInfo( g_renderer, &info ) == 0)
				fprintf( stderr, "SDL renderer: %s (flags=0x%08x, max texture=%dx%d)\n",
					info.name ? info.name : "(unknown)", info.flags, info.max_texture_width, info.max_texture_height );
			else
				fprintf( stderr, "SDL_GetRendererInfo failed: %s\n", SDL_GetError() );
		}
		if (!g_window || !g_renderer || SDL_GetRendererOutputSize( g_renderer, &ow, &oh ) ||
			CreateFramebuffer(((g_reader_rotation + g_display_rotation) & 1) ? oh : ow,
			((g_reader_rotation + g_display_rotation) & 1) ? ow : oh))
		{
			fprintf( stderr, "SDL display setup failed: %s\n", SDL_GetError() );
			if (controller) SDL_GameControllerClose( controller );
			SDL_Quit();
			return ERMREADER_EXIT_DISPLAY;
		}
		display = DrawSurface();
	}

	if (LayoutDocumentForViewport(rtd, display))
	{
		fprintf(stderr, "ermReader: initial document layout failed\n");
		if (controller) SDL_GameControllerClose(controller);
		DestroyFramebuffer();
		if (g_renderer) SDL_DestroyRenderer(g_renderer);
		if (g_window) SDL_DestroyWindow(g_window);
		SDL_Quit();
		return ERMREADER_EXIT_RENDER;
	}
	
	if (ErmReader_IsDocValid( rtd))
	{
		state_snapshot = *rtd->doc;
		g_page_indicator_page = rtd->doc->page_cur;
	}
	else
		memset( &state_snapshot, 0, sizeof( state_snapshot ) );
	
	do
	{
		if ((flags & FLAG_QUIT))
			break;
		if (ErmReader_IsDocValid( rtd) && !DocumentStateEqual( &state_snapshot, rtd->doc ))
		{
			state_snapshot = *rtd->doc;
			state_dirty = true;
			state_save_at = SDL_GetTicks() + 750;
		}
		/* Check deadlines on every loop, not only when the event queue becomes
		 * idle. Continuous SDL input must not starve state saving or navigation. */
		if (state_dirty && SDL_TICKS_PASSED( SDL_GetTicks(), state_save_at ))
		{
			if (ErmReader_IsDocValid( rtd))
				ErmReader_SaveDocumentState( rtd->doc );
			state_dirty = false;
		}
		if (g_zoom_button >= 0 && !g_select_button_held
			&& g_state == NORMAL && SDL_TICKS_PASSED(SDL_GetTicks(), g_zoom_next))
		{
			if (ApplyHeldZoom(rtd, display, (Uint8)g_zoom_button))
				flags |= FLAG_RENDER;
			g_zoom_repeated = true;
			g_zoom_next = SDL_GetTicks() + ZOOM_REPEAT_RATE_MS;
		}
		if (g_list_nav_dir && SDL_TICKS_PASSED(SDL_GetTicks(), g_list_nav_next))
		{
			if (g_state == NORMAL)
			{
				g_state = NormalInput(rtd, (Uint8)g_list_nav_button, &flags, 0);
				flags |= FLAG_OVERLAY;
			}
			else if (g_state == TOC)
			{
				TOCStepSel(g_list_nav_dir);
				flags |= FLAG_OVERLAY;
			}
			else if (g_state == HELP)
			{
				HelpStepSelection(g_list_nav_dir, display->h);
				flags |= FLAG_OVERLAY;
			}
			else if (g_state == MAIN_MENU)
			{
				g_main_menu_selection = (g_main_menu_selection + (g_list_nav_dir > 0 ? 1 : 2)) % 3;
				flags |= FLAG_OVERLAY;
			}
			else if (g_state == OPTIONS)
			{
				g_options_selection = (g_options_selection + (g_list_nav_dir > 0 ? 1 : 9)) % 10;
				flags |= FLAG_OVERLAY;
			}
			g_list_nav_next = SDL_GetTicks() + LIST_NAV_RATE_MS;
		}
		if (g_page_indicator_until && SDL_TICKS_PASSED(SDL_GetTicks(), g_page_indicator_until))		{
			g_page_indicator_until = 0;
			if (g_state == NORMAL) flags |= FLAG_OVERLAY;
		}
		if (g_action_message_until && SDL_TICKS_PASSED(SDL_GetTicks(), g_action_message_until))
		{
			g_action_message_until = 0;
			g_action_message[0] = '\0';
			if (g_state == NORMAL) flags |= FLAG_OVERLAY;
		}
		if (ErmReader_IsDocValid(rtd) && rtd->doc->page_cur != g_page_indicator_page)
		{
			g_page_indicator_page = rtd->doc->page_cur;
			g_page_indicator_pending = 1;
			flags |= FLAG_RENDER;
		}
		if (flags & (FLAG_RENDER | FLAG_OVERLAY))
		{
			bool render_content = (flags & FLAG_RENDER) != 0;
			bool render_overlay = render_content || (flags & FLAG_OVERLAY) != 0;
			int failed_page = rtd->doc ? rtd->doc->page_cur : 0;
			if (Render( rtd, &failed_page, render_content, render_overlay ))
			{
				if (!g_has_presented_frame && !g_rendered_content_this_frame)
				{
					if (rtd->side_by_side && rtd->doc->page_count > 1)
					{
						int lp, rp, lw, lh, rw, rh, vertical, group_end;
						double scale;
						group_end = rtd->doc->page_cur;
						if (GetLogicalSpreadMetrics(rtd, DrawSurface(), &scale,
							&lp, &rp, &lw, &lh, &rw, &rh, &vertical))
							group_end = lp > rp ? lp : rp;
						if (failed_page > group_end) group_end = failed_page;
						if (group_end + 1 < rtd->doc->page_count)
							rtd->doc->page_cur = group_end + 1;
						else if (group_end > 0)
							rtd->doc->page_cur = group_end - 1;
					}
					else if (failed_page + 1 < rtd->doc->page_count) rtd->doc->page_cur = failed_page + 1;
					else if (failed_page > 0) rtd->doc->page_cur = failed_page - 1;
					ErmReader_SaveDocumentState(rtd->doc);
					exit_status = ERMREADER_EXIT_RENDER;
					flags |= FLAG_QUIT;
					continue;
				}
				fprintf(stderr, "ermReader: page %d is incomplete; showing an error placeholder.\n", failed_page + 1);
			}
			/* Render may recreate the logical framebuffer after a reader rotation. */
			display = DrawSurface();
			g_has_presented_frame = true;
			flags &= (unsigned short)~(FLAG_RENDER | FLAG_OVERLAY);
		}
		
		event_count = 0;
		{
			Uint32 now = SDL_GetTicks();
			int timeout = -1;
			if (g_list_nav_dir)
				timeout = SDL_TICKS_PASSED(now, g_list_nav_next) ? 0 : (int)(g_list_nav_next - now);
			if (g_zoom_button >= 0 && !g_select_button_held && g_state == NORMAL)
			{
				int remaining = SDL_TICKS_PASSED(now, g_zoom_next) ? 0 : (int)(g_zoom_next - now);
				if (timeout < 0 || remaining < timeout) timeout = remaining;
			}
			if (state_dirty)
			{
				int remaining = SDL_TICKS_PASSED(now, state_save_at) ? 0 : (int)(state_save_at - now);
				if (timeout < 0 || remaining < timeout) timeout = remaining;
			}
			if (g_page_indicator_until)
			{
				int remaining = SDL_TICKS_PASSED(now, g_page_indicator_until) ? 0 : (int)(g_page_indicator_until - now);
				if (timeout < 0 || remaining < timeout) timeout = remaining;
			}
			if (g_action_message_until)
			{
				int remaining = SDL_TICKS_PASSED(now, g_action_message_until) ? 0 : (int)(g_action_message_until - now);
				if (timeout < 0 || remaining < timeout) timeout = remaining;
			}
			if (timeout >= 0)
			{
				if (!SDL_WaitEventTimeout(&event, timeout)) continue;
			}
			else if (!SDL_WaitEvent(&event))
		{
				fprintf( stderr, "ermReader: SDL event wait failed: %s\n", SDL_GetError() );
				exit_status = ERMREADER_EXIT_EVENT;
				flags |= FLAG_QUIT;
				continue;
			}
		}
		
		do
		{
			switch (event.type)
			{
				case SDL_QUIT: flags |= FLAG_QUIT; break;
				case SDL_CONTROLLERBUTTONDOWN:
				{
					Uint8 button = MapControllerButton(rtd, event.cbutton.button);
					if (button == SDL_CONTROLLER_BUTTON_BACK)
					{
						ListNavStop();
						StopHeldZoom();
						g_select_button_held = true; g_select_chord_used = false;
						break;
					}
					if (button == SDL_CONTROLLER_BUTTON_START)
					{
						if (g_select_button_held) g_select_chord_used = true;
						else if (g_state == NORMAL)
						{
							ListNavStop();
							StopHeldZoom();
							g_main_menu_selection = 0;
							g_state = MAIN_MENU;
							flags |= FLAG_OVERLAY;
						}
						else if (g_state == MAIN_MENU)
						{
							ListNavStop();
							g_state = NORMAL;
							flags |= FLAG_OVERLAY;
						}
						else if (g_state == OPTIONS)
						{
							ListNavStop();
							g_state = MAIN_MENU;
							flags |= FLAG_OVERLAY;
						}
						else if (g_state == TOC) g_state = TOCInput(rtd, button, &flags);
						else if (g_state == HELP) g_state = HelpInput(rtd, button, &flags);
						break;
					}
					if (button == SDL_CONTROLLER_BUTTON_GUIDE)
					{
						StopHeldZoom();
						if (g_state != NORMAL || g_toc_active || g_help_active)
						{ ListNavStop(); g_state = NORMAL; g_toc_active = g_help_active = false; flags |= FLAG_OVERLAY; }
						else CloseCurrentFile( rtd, &flags );
						break;
					}
					if (button == SDL_CONTROLLER_BUTTON_B && !g_select_button_held && g_state == NORMAL)
					{
						ListNavStop();
						flags |= FLAG_QUIT;
						break;
					}
					if (g_select_button_held)
					{
						if (button == SDL_CONTROLLER_BUTTON_B || button == SDL_CONTROLLER_BUTTON_X
							|| button == SDL_CONTROLLER_BUTTON_Y || button == SDL_CONTROLLER_BUTTON_DPAD_UP
							|| button == SDL_CONTROLLER_BUTTON_DPAD_DOWN
							|| button == SDL_CONTROLLER_BUTTON_DPAD_LEFT || button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT
							|| button == SDL_CONTROLLER_BUTTON_LEFTSHOULDER || button == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)
						{
							g_select_chord_used = true;
							if (g_state == NORMAL) SelectChord( rtd, button, &flags );
							else if (g_state == TOC) g_state = TOCInput( rtd, button, &flags );
							else if (g_state == HELP) g_state = HelpInput( rtd, button, &flags );
							else if (g_state == MAIN_MENU) g_state = MainMenuInput(rtd, button, &flags);
							else if (g_state == OPTIONS) g_state = OptionsInput(rtd, button, &flags);
						}
						else if (g_state == TOC) g_state = TOCInput( rtd, button, &flags );
						else if (g_state == HELP) g_state = HelpInput( rtd, button, &flags );
						else if (g_state == MAIN_MENU) g_state = MainMenuInput(rtd, button, &flags);
						else if (g_state == OPTIONS) g_state = OptionsInput(rtd, button, &flags);
						break;
					}
					if ((button == SDL_CONTROLLER_BUTTON_X || button == SDL_CONTROLLER_BUTTON_Y)
						&& g_state == NORMAL)
					{
						g_zoom_button = button;
						g_zoom_repeated = false;
						g_zoom_next = SDL_GetTicks() + ZOOM_REPEAT_DELAY_MS;
					}
					else if (g_state == TOC) g_state = TOCInput( rtd, button, &flags );
					else if (g_state == HELP) g_state = HelpInput( rtd, button, &flags );
					else if (g_state == MAIN_MENU)
					{
						g_state = MainMenuInput(rtd, button, &flags);
						if (IsDpadButton(button) && g_state == MAIN_MENU) ListNavStart(button);
					}
					else if (g_state == OPTIONS)
					{
						g_state = OptionsInput(rtd, button, &flags);
						if ((button == SDL_CONTROLLER_BUTTON_DPAD_UP
							|| button == SDL_CONTROLLER_BUTTON_DPAD_DOWN)
							&& g_state == OPTIONS) ListNavStart(button);
					}
					else if (g_state == NORMAL)
					{
						g_state = NormalInput( rtd, button, &flags, 1 );
						if (IsDpadButton(button)) ListNavStart(button);
					}
					break;
				}
				case SDL_CONTROLLERBUTTONUP:
				{
					Uint8 button = MapControllerButton(rtd, event.cbutton.button);
					if (button == SDL_CONTROLLER_BUTTON_BACK)
					{
						g_select_button_held = false;
						if (!g_select_chord_used)
						{
							g_state = OpenTOCPanel( rtd, &flags );
						}
						g_select_chord_used = false;
					}
					else if (button == g_list_nav_button)
						ListNavStop();
					else if ((button == SDL_CONTROLLER_BUTTON_X || button == SDL_CONTROLLER_BUTTON_Y)
						&& button == g_zoom_button)
					{
						if (!g_zoom_repeated && g_state == NORMAL
							&& ApplyHeldZoom(rtd, display, button))
							flags |= FLAG_RENDER;
						StopHeldZoom();
					}
					break;
				}
				case SDL_CONTROLLERAXISMOTION:
					if (event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)
					{
						bool left = event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT;
						bool *held = left ? &g_l2_held : &g_r2_held;
						bool down = event.caxis.value > 16000;
						if (down && !*held && !g_select_button_held && g_state == NORMAL && ErmReader_IsDocValid( rtd ))
						{
							int delta = LogicalShoulderPageDelta(rtd, left, 10);
							SkipPages(rtd->doc, rtd, delta, &flags);
						}
						*held = down;
					}
					break;
				case SDL_WINDOWEVENT:
					if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED)
					{
						int ow, oh, logical_w, logical_h;
						SDL_GetRendererOutputSize(g_renderer, &ow, &oh);
						logical_w = ((g_reader_rotation + g_display_rotation) & 1) ? oh : ow;
						logical_h = ((g_reader_rotation + g_display_rotation) & 1) ? ow : oh;
						if (logical_w != display->w || logical_h != display->h)
						{
							if (CreateFramebuffer(logical_w, logical_h))
							{
								fprintf( stderr, "ermReader: resize failed: %s\n", SDL_GetError() );
								exit_status = ERMREADER_EXIT_RESIZE;
								flags |= FLAG_QUIT;
								break;
							}
							display = DrawSurface();
							if (LayoutDocumentForViewport(rtd, display))
							{
								exit_status = ERMREADER_EXIT_RENDER;
								flags |= FLAG_QUIT;
								break;
							}
							
						}
						flags |= FLAG_RENDER;
					}
					else if (event.window.event == SDL_WINDOWEVENT_EXPOSED || event.window.event == SDL_WINDOWEVENT_RESTORED)
						flags |= FLAG_RENDER;
					break;
				default:
					/* Unrelated SDL events are ignored. */
					break;
			}

			event_count++;
			
		}	while (event_count && SDL_PollEvent( &event ));
		
	}	while (!(flags&FLAG_QUIT));
	
	ErmReader_SaveAllLastPages( rtd );
	if (controller) SDL_GameControllerClose( controller );
	DestroyFramebuffer();
	if (g_renderer)
		SDL_DestroyRenderer( g_renderer );
	if (g_window)
		SDL_DestroyWindow( g_window );
	SDL_FreeSurface(g_cached_ui_surface);
	g_cached_ui_surface = NULL;
	SDL_Quit();
	
	
	return exit_status;
}