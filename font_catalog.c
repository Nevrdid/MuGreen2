/* ermReader external reading-font catalogue. SPDX-License-Identifier: AGPL-3.0-only */
#define _XOPEN_SOURCE 700
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <limits.h>
#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

typedef struct { char *family, *path; int weight, italic; } FontFace;
static FontFace *faces;
static size_t count;

static unsigned rd16(const unsigned char *p) { return ((unsigned)p[0] << 8) | p[1]; }
static uint32_t rd32(const unsigned char *p) { return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3]; }

static char *decode_utf16(const unsigned char *p, size_t n)
{
    char *s = malloc(n * 2 + 1);
    size_t i = 0, o = 0;
    if (!s) return NULL;
    while (i + 1 < n) {
        uint32_t c = rd16(p + i); i += 2;
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n) {
            uint32_t lo = rd16(p + i);
            if (lo >= 0xDC00 && lo <= 0xDFFF) { c = 0x10000 + ((c - 0xD800) << 10) + lo - 0xDC00; i += 2; }
            else c = 0xFFFD;
        } else if (c >= 0xDC00 && c <= 0xDFFF) c = 0xFFFD;
        if (c < 0x80) s[o++] = (char)c;
        else if (c < 0x800) { s[o++] = (char)(0xC0 | (c >> 6)); s[o++] = (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { s[o++] = (char)(0xE0 | (c >> 12)); s[o++] = (char)(0x80 | ((c >> 6) & 63)); s[o++] = (char)(0x80 | (c & 63)); }
        else { s[o++] = (char)(0xF0 | (c >> 18)); s[o++] = (char)(0x80 | ((c >> 12) & 63)); s[o++] = (char)(0x80 | ((c >> 6) & 63)); s[o++] = (char)(0x80 | (c & 63)); }
    }
    s[o] = 0;
    return s;
}

static int read_at(FILE *fp, uint32_t offset, void *buffer, size_t size)
{
    if (offset > (uint32_t)LONG_MAX || fseek(fp, (long)offset, SEEK_SET))
        return -1;
    return fread(buffer, 1, size, fp) == size ? 0 : -1;
}

static char *read_family(const char *path, int *weight, int *italic)
{
    FILE *fp = fopen(path, "rb");
    unsigned char header[12], os2[64], *directory = NULL, *name = NULL;
    long len;
    uint32_t name_off = 0, name_len = 0, os2_off = 0, os2_len = 0;
    unsigned tables, i, records, strings;
    char *family = NULL;

    if (!fp) return NULL;
    if (fseek(fp, 0, SEEK_END) || (len = ftell(fp)) < 12
        || len > 64 * 1024 * 1024 || read_at(fp, 0, header, sizeof(header)))
        goto done;
    tables = rd16(header + 4);
    if (tables > 256 || 12u + tables * 16u > (uint32_t)len)
        goto done;
    if (tables) {
        directory = malloc((size_t)tables * 16);
        if (!directory || read_at(fp, 12, directory, (size_t)tables * 16))
            goto done;
    }
    for (i = 0; i < tables; i++) {
        const unsigned char *t = directory + i * 16;
        uint32_t off = rd32(t + 8), size = rd32(t + 12);
        if (off > (uint32_t)len || size > (uint32_t)len - off)
            continue;
        if (!memcmp(t, "name", 4)) { name_off = off; name_len = size; }
        else if (!memcmp(t, "OS/2", 4)) { os2_off = off; os2_len = size; }
    }
    if (!name_off || name_len < 6 || name_len > (uint32_t)len)
        goto done;
    name = malloc(name_len);
    if (!name || read_at(fp, name_off, name, name_len))
        goto done;
    records = rd16(name + 2);
    strings = rd16(name + 4);
    if (records > 4096 || 6u + records * 12u > name_len || strings > name_len)
        goto done;
    for (i = 0; i < records; i++) {
        const unsigned char *r = name + 6 + i * 12;
        unsigned platform = rd16(r), lang = rd16(r + 4), id = rd16(r + 6);
        unsigned size = rd16(r + 8), off = rd16(r + 10);
        char *candidate = NULL;
        if (id != 16 && id != 1) continue;
        if (off > name_len - strings || size > name_len - strings - off)
            continue;
        if (platform == 0 || platform == 3)
            candidate = decode_utf16(name + strings + off, size);
        else if (platform == 1) {
            size_t k;
            candidate = malloc(size + 1);
            if (candidate) {
                for (k = 0; k < size; k++)
                    candidate[k] = name[strings + off + k] >= 32
                        && name[strings + off + k] < 127
                        ? name[strings + off + k] : ' ';
                candidate[size] = 0;
            }
        }
        if (!candidate || !*candidate) { free(candidate); continue; }
        if (id == 16 && (platform == 0 || platform == 3)
            && (lang == 0x0409 || lang == 0)) {
            free(family);
            family = candidate;
            break;
        }
        if (!family) family = candidate;
        else free(candidate);
    }
    if (family) {
        *weight = 400;
        *italic = 0;
        if (os2_len >= sizeof(os2) && read_at(fp, os2_off, os2, sizeof(os2)) == 0) {
            unsigned w = rd16(os2 + 4), fs = rd16(os2 + 62);
            if (w >= 100 && w <= 900) *weight = (int)w;
            if (fs & 1) *italic = 1;
        }
    }
done:
    free(name);
    free(directory);
    fclose(fp);
    return family;
}
static int add_file(const char *path)
{
    int weight = 400, italic = 0;
    char *family = read_family(path, &weight, &italic);
    char *stored_path;
    FontFace *next;

    if (!family)
        return 0;
    stored_path = strdup(path);
    if (!stored_path) {
        free(family);
        return -1;
    }
    next = realloc(faces, (count + 1) * sizeof(*faces));
    if (!next) {
        free(family);
        free(stored_path);
        return -1;
    }
    faces = next;
    faces[count].family = family;
    faces[count].path = stored_path;
    faces[count].weight = weight;
    faces[count].italic = italic;
    count++;
    return 0;
}

static int scan_directory(const char *dir, int depth)
{
    DIR *d;
    struct dirent *entry;
    if (depth > 8 || !(d = opendir(dir))) return 0;
    while ((entry = readdir(d)) != NULL) {
        char path[PATH_MAX];
        struct stat st;
        size_t n;
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        if (snprintf(path, sizeof(path), "%s/%s", dir, entry->d_name) >= (int)sizeof(path)) continue;
        if (lstat(path, &st)) continue;
        if (S_ISDIR(st.st_mode)) { if (scan_directory(path, depth + 1)) { closedir(d); return -1; } continue; }
        if (!S_ISREG(st.st_mode) || access(path, R_OK)) continue;
        n = strlen(entry->d_name);
        if (n < 4 || (strcasecmp(entry->d_name + n - 4, ".ttf") && strcasecmp(entry->d_name + n - 4, ".otf"))) continue;
        if (add_file(path)) { closedir(d); return -1; }
    }
    closedir(d);
    return 0;
}

static int compare_faces(const void *left, const void *right)
{
    const FontFace *a = left, *b = right;
    int c = strcasecmp(a->family, b->family);
    if (c) return c;
    if (a->weight != b->weight) return a->weight - b->weight;
    return a->italic - b->italic;
}

int ermreader_font_catalog_scan(const char *directory)
{
    size_t i;
    for (i = 0; i < count; i++) { free(faces[i].family); free(faces[i].path); }
    free(faces); faces = NULL; count = 0;
    if (directory && scan_directory(directory, 0)) return -1;
    qsort(faces, count, sizeof(*faces), compare_faces);
    return 0;
}
size_t ermreader_font_catalog_count(void) { return count; }
const char *ermreader_font_catalog_family(size_t i) { return i < count ? faces[i].family : NULL; }
const char *ermreader_font_catalog_path(size_t i) { return i < count ? faces[i].path : NULL; }
int ermreader_font_catalog_weight(size_t i) { return i < count ? faces[i].weight : 400; }
int ermreader_font_catalog_italic(size_t i) { return i < count ? faces[i].italic : 0; }
int ermreader_font_catalog_has_family(const char *name)
{
    size_t i;
    if (!name) return 0;
    for (i = 0; i < count; i++) if (!strcasecmp(name, faces[i].family)) return 1;
    return 0;
}
