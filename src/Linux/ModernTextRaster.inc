/* stb_truetype counterpart of the GDI rasterizer in ModernText.c. */
#include <dirent.h>
#include <stdio.h>
#include <sys/stat.h>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "../ThirdParty/stb/stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

typedef struct HwTextFace { bool32 tried, ready; float squeeze; unsigned char *data; stbtt_fontinfo info; } HwTextFace;
static HwTextFace hwTextFaces[2]; /* regular, heavy */

static bool32 hwTextFaceLoad(HwTextFace *face, const char *path)
{
    size_t size;
    int offset;
    unsigned char *data = path != NULL && path[0] != '\0' ? (unsigned char *)SDL_LoadFile(path, &size) : NULL;
    if (data == NULL) return FALSE;
    offset = size > 12 ? stbtt_GetFontOffsetForIndex(data, 0) : -1;
    if (offset < 0 || !stbtt_InitFont(&face->info, data, offset))
    {
        SDL_free(data);
        return FALSE;
    }
    /* Layouts are sized for a semi-condensed face: narrow wider fonts to an
       average letter advance of half an em. */
    {
        int letter, advance, bearing, total = 0;
        float average;
        for (letter = 'A'; letter <= 'z'; letter == 'Z' ? (letter = 'a') : letter++)
        {
            stbtt_GetCodepointHMetrics(&face->info, letter, &advance, &bearing);
            total += advance;
        }
        average = (float)total / 52.0f * stbtt_ScaleForMappingEmToPixels(&face->info, 1.0f);
        face->squeeze = average > 0.5f ? 0.5f / average : 1.0f;
        if (face->squeeze < 0.8f) face->squeeze = 0.8f;
    }
    face->data = data;
    face->ready = TRUE;
    return TRUE;
}

/* Finds a named font file below the usual font roots. */
static bool32 hwTextFaceSearch(HwTextFace *face, const char *directory, const char *name, int depth)
{
    DIR *handle = opendir(directory);
    struct dirent *entry;
    bool32 found = FALSE;
    if (handle == NULL) return FALSE;
    while (!found && (entry = readdir(handle)) != NULL)
    {
        char path[2048];
        struct stat info;
        if (entry->d_name[0] == '.') continue;
        if (snprintf(path, sizeof(path), "%s/%s", directory, entry->d_name) >= (int)sizeof(path)) continue;
        if (strcmp(entry->d_name, name) == 0) found = hwTextFaceLoad(face, path);
        else if (depth > 0 && stat(path, &info) == 0 && S_ISDIR(info.st_mode))
            found = hwTextFaceSearch(face, path, name, depth - 1);
    }
    closedir(handle);
    return found;
}

static HwTextFace *hwTextFace(const char *sourceFont)
{
    /* Semi-condensed sans faces closest to the Windows interface font. */
    static const char *names[2][6] = {
        {"DejaVuSansCondensed.ttf", "OpenSans-CondensedRegular.ttf", "LiberationSansNarrow-Regular.ttf",
         "DejaVuSans.ttf", "LiberationSans-Regular.ttf", "NotoSans-Regular.ttf"},
        {"DejaVuSansCondensed-Bold.ttf", "OpenSans-CondensedBold.ttf", "LiberationSansNarrow-Bold.ttf",
         "DejaVuSans-Bold.ttf", "LiberationSans-Bold.ttf", "NotoSans-Bold.ttf"}};
    int heavy = hwTextHeavyFont(sourceFont) ? 1 : 0;
    HwTextFace *face = &hwTextFaces[heavy];
    if (!face->tried)
    {
        char user[1024] = "";
        unsigned i;
        const char *home = getenv("HOME");
        face->tried = TRUE;
        if (home != NULL) snprintf(user, sizeof(user), "%s/.local/share/fonts", home);
        if (!hwTextFaceLoad(face, getenv(heavy ? "OPENHW_FONT_BOLD" : "OPENHW_FONT")))
            for (i = 0; i < 6 && !face->ready; i++)
                if (!hwTextFaceSearch(face, "/usr/share/fonts", names[heavy][i], 4) &&
                    !hwTextFaceSearch(face, "/usr/local/share/fonts", names[heavy][i], 4) && user[0] != '\0')
                    hwTextFaceSearch(face, user, names[heavy][i], 4);
        if (!face->ready)
            fprintf(stderr, "[ModernText] No interface font found; set OPENHW_FONT to a .ttf file.\n");
    }
    if (!face->ready && heavy) return hwTextFace("");
    return face->ready ? face : NULL;
}

/* UTF-8 with the same single-byte (Windows-1252 style) fallback. */
static int hwTextNextCodepoint(const unsigned char **cursor)
{
    const unsigned char *p = *cursor;
    int extra = p[0] >= 0xf0 ? 3 : p[0] >= 0xe0 ? 2 : p[0] >= 0xc2 ? 1 : 0, i, value = p[0];
    if (extra)
    {
        value &= 0x3f >> extra;
        for (i = 1; i <= extra && (p[i] & 0xc0) == 0x80; i++) value = value << 6 | (p[i] & 0x3f);
        if (i <= extra) { extra = 0; value = p[0]; }
    }
    *cursor = p + 1 + extra;
    return value;
}

static bool32 hwTextRasterize(const char *sourceFont, sdword pixelHeight, const char *text,
                              bool32 uploadTexture, sdword *outWidth, sdword *outHeight, udword *outTexture)
{
    HwTextFace *face;
    const unsigned char *cursor;
    unsigned char *rgba;
    sdword width, height;
    int ascent, descent, lineGap, pass, baseline, previous = 0;
    float scale, scaleX, pen = 0.0f;

    if (outWidth != NULL) *outWidth = 0;
    if (outHeight != NULL) *outHeight = pixelHeight;
    if (outTexture != NULL) *outTexture = 0;
    if (text == NULL || text[0] == '\0') return TRUE;
    face = hwTextFace(sourceFont);
    if (face == NULL) return FALSE;
    if (pixelHeight < 8) pixelHeight = 8;
    scale = stbtt_ScaleForMappingEmToPixels(&face->info, (float)pixelHeight);
    scaleX = scale * face->squeeze;
    stbtt_GetFontVMetrics(&face->info, &ascent, &descent, &lineGap);
    baseline = (int)ceilf((float)ascent * scale);

    for (cursor = (const unsigned char *)text; *cursor;)
    {
        int advance, bearing, code = hwTextNextCodepoint(&cursor);
        stbtt_GetCodepointHMetrics(&face->info, code, &advance, &bearing);
        if (previous) pen += scaleX * (float)stbtt_GetCodepointKernAdvance(&face->info, previous, code);
        pen += scaleX * (float)advance;
        previous = code;
    }
    width = (sdword)ceilf(pen);
    if (width < 1) width = 1;
    height = baseline + (int)ceilf((float)-descent * scale) + 2;
    if (height < pixelHeight + 4) height = pixelHeight + 4;
    if (outWidth != NULL) *outWidth = width;
    if (outHeight != NULL) *outHeight = height;
    if (!uploadTexture) return TRUE;
    if (outTexture == NULL) return FALSE;

    rgba = (unsigned char *)malloc((size_t)width * (size_t)height * 4u);
    if (rgba == NULL) return FALSE;
    for (pass = 0; pass < width * height; pass++)
    {
        rgba[pass * 4] = rgba[pass * 4 + 1] = rgba[pass * 4 + 2] = 255;
        rgba[pass * 4 + 3] = 0;
    }
    pen = 0.0f;
    previous = 0;
    for (cursor = (const unsigned char *)text; *cursor;)
    {
        int advance, bearing, w, h, left, top, x, y, code = hwTextNextCodepoint(&cursor);
        unsigned char *glyph;
        stbtt_GetCodepointHMetrics(&face->info, code, &advance, &bearing);
        if (previous) pen += scaleX * (float)stbtt_GetCodepointKernAdvance(&face->info, previous, code);
        glyph = stbtt_GetCodepointBitmapSubpixel(&face->info, scaleX, scale, pen - floorf(pen), 0.0f,
                                                 code, &w, &h, &left, &top);
        left += (int)floorf(pen);
        for (y = 0; glyph != NULL && y < h; y++)
            for (x = 0; x < w; x++)
            {
                int px = left + x, py = baseline + top + y;
                unsigned char *alpha;
                if (px < 0 || py < 0 || px >= width || py >= height) continue;
                alpha = &rgba[((size_t)py * (size_t)width + (size_t)px) * 4u + 3u];
                if (glyph[y * w + x] > *alpha) *alpha = glyph[y * w + x];
            }
        if (glyph != NULL) stbtt_FreeBitmap(glyph, NULL);
        pen += scaleX * (float)advance;
        previous = code;
    }

    glGenTextures(1, (GLuint *)outTexture);
    if (*outTexture != 0)
    {
        glBindTexture(GL_TEXTURE_2D, *outTexture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    }
    free(rgba);
    return *outTexture != 0;
}
