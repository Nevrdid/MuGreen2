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

#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "ermreader.h"

#ifndef ERMREADER_VERSION
#define ERMREADER_VERSION "unknown"
#endif


const char	*help_text =
"Usage:\n"
"    ermReader [<options>] <document file>\n"
"\n"
"The following options are available:\n"
"    -fit=<mode>                 initial fit: none, width, height or page\n"
"    -step=<fraction>            scroll step as a fraction of the viewport (default: 0.9)\n"
"    -zoomstep=<fraction>        zoom increment as a fraction (default: 1/5)\n"
"    -rotation=<degrees>         initial reader rotation: 0, 90, 180 or 270\n"
"    -display-rotation=<degrees> rotate the complete display: 0, 90, 180 or 270\n"
"    -rtl                        start in right-to-left reading order\n"
"    -ltr                        start in left-to-right reading order\n"
"    -controller-layout=<mode>   face buttons: xbox (default) or nintendo\n"
"    -face-button-rotation[=bool]     rotate face-button actions with the reader (default: false; bare option means true)\n"
"    -fullscreen                 to startup in fullscreen mode\n"
"    -no-fullscreen              to startup in window mode\n"
"    -cache=<MB>                 MuPDF store size in MiB (default: 32)\n"
"    -font=<name|file>           reading font family, built-in alias, or TTF/OTF path\n"
"    -font-dir=<directory>       external font library (default: <data directory>/fonts)\n"
"    -list-fonts                 list built-in and discovered reading fonts\n"
"    -export=<file.png>          render one page to a PNG and exit (no display needed)\n"
"    -export-page=<N>            page to export, 1-based (default: 1)\n"
"    -export-size=<W>x<H>        fit the page inside this box (default: 320x320)\n"
"    -page-count                 print the number of pages and exit (no display needed)\n"
"    -help                       shows this help\n"
"    -version                    displays version information\n"
"\n"
"Environment variables:\n"
"    ERMREADER_DATA_DIR           application settings and reading-state directory\n"
"    ERMREADER_USER_CSS           optional HTML/EPUB/TXT stylesheet (including @font-face rules)\n"
"    ERMREADER_FONT_DIR           external font library (overridden by -font-dir)\n"
"\n"
"Use the README for build and usage documentation.\n";


void	PrintHelp()
{
	puts( help_text );
	return;
}

void	PrintVersion()
{
	printf( "ermReader - the document reader\nversion: %s\nlicense: GNU AGPL-3.0-only\n", ERMREADER_VERSION );
	return;
}

double	ReadFraction( char *str )
{
	double	res;
	long	tmp;
	char	*str2;
	
	res = strtol( str, &str2, 10 );
	if (!*str2)
		return res;
	
	if (*str2 != '/')
		return 0;
	
	str2++;
	tmp = strtol( str2, &str2, 10 );
	if (!tmp || *str2)
		return 0;
	
	res /= tmp;
	return res;
}

static void PrintFonts(void) { db_print_fonts(); }

static int OpenExitCode( db_open_result result )
{
	switch (result)
	{
		case DB_OPEN_NOT_FOUND: return ERMREADER_EXIT_FILE_NOT_FOUND;
		case DB_OPEN_NOT_READABLE: return ERMREADER_EXIT_FILE_UNREADABLE;
		case DB_OPEN_INVALID_DOCUMENT:
		case DB_OPEN_NOT_REGULAR: return ERMREADER_EXIT_INVALID_DOCUMENT;
		case DB_OPEN_PASSWORD_REQUIRED: return ERMREADER_EXIT_PASSWORD_REQUIRED;
		case DB_OPEN_INVALID_ARGUMENT:
		case DB_OPEN_NO_MEMORY:
		case DB_OPEN_BACKEND_ERROR:
		case DB_OPEN_IO_ERROR:
		default: return ERMREADER_EXIT_OPEN_ERROR;
	}
}

/* Headless: print the number of pages on stdout and exit. No SDL, settings,
 * or reading state are touched. */
static int PrintPageCount( const char *document )
{
	db_doc *doc = NULL;
	char message[512], log_message[1024];
	db_open_result result = db_open( document, &doc, message, sizeof( message ) );

	if (result != DB_OPEN_OK)
	{
		snprintf( log_message, sizeof( log_message ), "Cannot open '%s': %s",
			document, message[0] ? message : "unknown error" );
		ErmReader_LogMessage( log_message );
		fprintf( stderr, "ermReader: %s\n", log_message );
		return OpenExitCode( result );
	}
	printf( "%d\n", db_page_count( doc ) );
	db_close( doc );
	return 0;
}

/* Headless mode: render one page to an image file. No SDL, settings, or
 * reading state are touched. `page` is 1-based. */
static int ExportImage( const char *document, const char *out, int page, int max_w, int max_h )
{
	db_doc *doc = NULL;
	char message[512], log_message[1024];
	db_open_result result = db_open( document, &doc, message, sizeof( message ) );
	int rc;

	if (result != DB_OPEN_OK)
	{
		snprintf( log_message, sizeof( log_message ), "Cannot open '%s': %s",
			document, message[0] ? message : "unknown error" );
		rc = OpenExitCode( result );
	}
	else if (page > db_page_count( doc ))
	{
		snprintf( log_message, sizeof( log_message ), "'%s' has %d page(s); page %d was requested",
			document, db_page_count( doc ), page );
		rc = ERMREADER_EXIT_USAGE;
	}
	else
	{
		int r = db_export_image( doc, page - 1, max_w, max_h, out );
		if (r == DB_EXPORT_OK)
		{
			db_close( doc );
			return 0;
		}
		snprintf( log_message, sizeof( log_message ), "Cannot export page %d of '%s' to '%s': %s",
			page, document, out, db_error_message( doc ) );
		rc = r == DB_EXPORT_WRITE_FAILED ? ERMREADER_EXIT_EXPORT : ERMREADER_EXIT_RENDER;
	}
	if (doc)
		db_close( doc );
	ErmReader_LogMessage( log_message );
	fprintf( stderr, "ermReader: %s\n", log_message );
	return rc;
}

int	main( int argc, char *argv[] )
{
	ErmReader_RTD	rtd;
	char	*opt;
	int i, err = 0, document_count = 0;
	bool page_count_only = false, list_fonts = false;
	const char *reading_font = NULL, *font_dir = NULL;
	size_t mupdf_store_bytes = 32u << 20;
	char *document_file = NULL;
	const char *export_path = NULL;
	int export_page = 1, export_w = 320, export_h = 320;
	bool export_opts_set = false, export_options_present = false;
	
	rtd.flags = 0;
	rtd.doc = NULL;
	rtd.c_background.r = 0xFF;
	rtd.c_background.g = 0xFF;
	rtd.c_background.b = 0xFF;
	rtd.c_background.a = 0xFF;
	rtd.fit_method = WIDTH;
	rtd.step = 0.9;
	rtd.zoomstep = 1.2;	/* ~20% per zoom click */
	rtd.side_by_side = 0;
	rtd.toc_panel_width = 60;
	rtd.help_panel_width = 60;
	rtd.gui_font_size = 21;
	rtd.reading_font_size = 12;
	rtd.reading_font[0] = '\0';
	rtd.spread_vertical = false;
	rtd.cover_page_offset = false;
	rtd.xbox_layout = true;
	rtd.face_buttons_rotate = false;
	rtd.night = false;
	rtd.right_to_left = false;
	rtd.startup_rotation = 0;
	rtd.startup_rotation_set = false;
	rtd.fit_method_set = false;
	rtd.display_rotation = 0;
	for (i = 1; i < argc; i++)
	{
		const char *arg;
		if (argv[i][0] != '-')
			continue;
		arg = argv[i][1] == '-' ? &argv[i][2] : &argv[i][1];
		if (!strncmp( arg, "export=", 7 )
			|| !strncmp( arg, "export-page=", 12 )
			|| !strncmp( arg, "export-size=", 12 )
			|| !strcmp( arg, "page-count" )
			|| !strcmp( arg, "list-fonts" ))
			export_options_present = true;
	}
	if (!export_options_present)
		ErmReader_LoadSettings( &rtd );
	
	for (i = 1; i < argc; i++)
	{
		if (argv[i][0] != '-')
			continue;
		
		opt = argv[i][1] == '-' ? &argv[i][2] : &argv[i][1];
		if (!strcmp( opt, "h" ) || !strcmp( opt, "help" ))
		{
			PrintHelp();
			return 0;
		}
		else if (!strcmp( opt, "v" ) || !strcmp( opt, "version" ))
		{
			PrintVersion();
			return 0;
		}
		else if (!strncmp( opt, "fit=", 4 ))
		{
			opt += 4;
			if (!strcmp( opt, "width" ))
				rtd.fit_method = WIDTH;
			else if (!strcmp( opt, "height" ))
				rtd.fit_method = HEIGHT;
			else if (!strcmp( opt, "page" ))
				rtd.fit_method = PAGE;
			else if (!strcmp( opt, "none" ))
				rtd.fit_method = NATURAL;
			else
				err = -1;
			if (!err)
				rtd.fit_method_set = true;
		}
		else if (!strncmp( opt, "rotation=", 9 ))
		{
			opt += 9;
			if (!strcmp( opt, "0" ))
				rtd.startup_rotation = 0;
			else if (!strcmp( opt, "90" ))
				rtd.startup_rotation = 1;
			else if (!strcmp( opt, "180" ))
				rtd.startup_rotation = 2;
			else if (!strcmp( opt, "270" ))
				rtd.startup_rotation = 3;
			else
				err = -1;
			if (!err)
				rtd.startup_rotation_set = true;
		}
		else if (!strncmp( opt, "display-rotation=", 17 ))
		{
			opt += 17;
			if (!strcmp( opt, "0" ))
				rtd.display_rotation = 0;
			else if (!strcmp( opt, "90" ))
				rtd.display_rotation = 1;
			else if (!strcmp( opt, "180" ))
				rtd.display_rotation = 2;
			else if (!strcmp( opt, "270" ))
				rtd.display_rotation = 3;
			else
				err = -1;
		}
		else if (!strcmp( opt, "rtl" ))
			rtd.right_to_left = true;
		else if (!strcmp( opt, "ltr" ))
			rtd.right_to_left = false;
		else if (!strncmp( opt, "face-button-rotation", 20 )
			&& (opt[20] == '\0' || opt[20] == '='))
		{
			const char *value = opt[20] == '=' ? opt + 21 : "true";
			if (!strcmp( value, "true" ) || !strcmp( value, "1" ))
				rtd.face_buttons_rotate = true;
			else if (!strcmp( value, "false" ) || !strcmp( value, "0" ))
				rtd.face_buttons_rotate = false;
			else
				err = -1;
		}
		else if (!strncmp( opt, "controller-layout=", 18 ))
		{
			opt += 18;
			if (!strcmp( opt, "nintendo" ))
				rtd.xbox_layout = false;
			else if (!strcmp( opt, "xbox" ))
				rtd.xbox_layout = true;
			else
				err = -1;
		}
		else if (!strncmp( opt, "step=", 5 ))
		{
			opt += 5;
			rtd.step = ReadFraction( opt );
			if (rtd.step <= 0 || rtd.step > 1)
				err = -1;
		}
		else if (!strncmp( opt, "zoomstep=", 9 ))
		{
			opt += 9;
			rtd.zoomstep = ReadFraction( opt );
			if (rtd.zoomstep <= 0)
				err = -1;
			
			rtd.zoomstep += 1;
		}
		else if (!strncmp( opt, "cache=", 6 ))
		{
			char *end;
			unsigned long mb;
			opt += 6;
			mb = strtoul( opt, &end, 10 );
			if (*end || mb < 1 || mb > 1024)
				err = -1;
			else
				mupdf_store_bytes = (size_t)mb << 20;
		}
		else if (!strcmp( opt, "page-count" ))
			page_count_only = true;
		else if (!strcmp( opt, "list-fonts" ))
			list_fonts = true;
		else if (!strncmp( opt, "font-dir=", 9 ))
		{
			opt += 9;
			if (!*opt) err = -1; else font_dir = opt;
		}
		else if (!strncmp( opt, "font=", 5 ))
		{
			opt += 5;
			if (!*opt)
				err = -1;
			else
				reading_font = opt;
		}
		else if (!strncmp( opt, "export=", 7 ))
		{
			opt += 7;
			if (!*opt)
				err = -1;
			else
				export_path = opt;
		}
		else if (!strncmp( opt, "export-page=", 12 ))
		{
			char *end;
			long n;
			opt += 12;
			n = strtol( opt, &end, 10 );
			if (end == opt || *end || n < 1 || n > 1000000)
				err = -1;
			else
				export_page = (int)n;
			export_opts_set = true;
		}
		else if (!strncmp( opt, "export-size=", 12 ))
		{
			int w, h;
			char tail;
			opt += 12;
			if (sscanf( opt, "%dx%d%c", &w, &h, &tail ) != 2
				|| w < 16 || h < 16 || w > 4096 || h > 4096)
				err = -1;
			else
			{
				export_w = w;
				export_h = h;
			}
			export_opts_set = true;
		}
		else if (!strcmp( opt, "fullscreen" ))
			rtd.flags |= ERMREADER_FULLSCREEN;
		else if (!strcmp( opt, "no-fullscreen" ))
			rtd.flags &= ~ERMREADER_FULLSCREEN;
		else
			err = -1;
		
		if (err)
		{
			fprintf( stderr, "ermReader: invalid option or value: %s\n", argv[i] );
			PrintHelp();
			return ERMREADER_EXIT_USAGE;
		}
	}
	
	if (list_fonts || reading_font)
	{
		if (db_configure_font_dir(font_dir))
		{
			const char *bad_dir = font_dir ? font_dir : getenv("ERMREADER_FONT_DIR");
			fprintf(stderr, "ermReader: cannot use font directory: %s\n",
				bad_dir ? bad_dir : "<data directory>/fonts");
			return ERMREADER_EXIT_USAGE;
		}
	}

	if (list_fonts)
	{
		if (db_scan_font_catalog())
		{
			fprintf(stderr, "ermReader: cannot scan the font directory.\n");
			return ERMREADER_EXIT_USAGE;
		}
		PrintFonts();
		return 0;
	}

	for (i = 1; i < argc; i++)
		if (argv[i][0] != '-')
		{
			document_file = argv[i];
			document_count++;
		}

	if (document_count != 1)
	{
		fprintf( stderr, "ermReader: please provide exactly one document file.\n\n" );
		PrintHelp();
		return ERMREADER_EXIT_USAGE;
	}
	if (page_count_only && export_path)
	{
		fprintf( stderr, "ermReader: -page-count cannot be combined with -export.\n" );
		return ERMREADER_EXIT_USAGE;
	}
	if (!export_path && export_opts_set)
	{
		fprintf( stderr, "ermReader: -export-page and -export-size need -export=<file>.\n" );
		return ERMREADER_EXIT_USAGE;
	}
	if (db_configure_font( reading_font ? reading_font : (rtd.reading_font[0] ? rtd.reading_font : NULL) ))
	{
		fprintf( stderr, "ermReader: invalid or unreadable font: %s\n", reading_font ? reading_font : (rtd.reading_font[0] ? rtd.reading_font : "") );
		return ERMREADER_EXIT_USAGE;
	}
	db_configure( mupdf_store_bytes, -1 );
	if (page_count_only)
		return PrintPageCount( document_file );
	if (export_path)
		return ExportImage( document_file, export_path, export_page, export_w, export_h );
	{
		char open_error[512];
		db_open_result result = ErmReader_Open( &rtd, document_file, open_error, sizeof( open_error ) );
		if (result != DB_OPEN_OK)
		{
			int exit_code;
			exit_code = OpenExitCode( result );
			{
				char log_message[1024];
				snprintf( log_message, sizeof( log_message ), "Cannot open '%s': %s",
					document_file, open_error[0] ? open_error : "unknown error" );
				ErmReader_LogMessage( log_message );
				fprintf( stderr, "ermReader: %s\n", log_message );
			}
			return exit_code;
		}
	}

	return ErmReader_SDL_Main( &rtd );
}
