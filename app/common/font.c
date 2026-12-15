#include "font.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MULTIPLE_MASTERS_H

#include <stdlib.h>
#include <string.h>

enum { first_character = 32, last_character = 126, cell = 64, columns = 16, rows = 6 };
enum { atlas_width = columns * cell, atlas_height = rows * cell, font_pixels = 42 };

static bool pack_glyphs(font_atlas *font, FT_Face face, unsigned char *pixels)
{
    for (unsigned int character = first_character; character <= last_character; ++character) {
        if (FT_Load_Char(face, character, FT_LOAD_RENDER) != 0) {
            return false;
        }

        unsigned int index = character - first_character;
        unsigned int x = index % columns * cell + 1;
        unsigned int y = index / columns * cell + 1;
        FT_GlyphSlot slot = face->glyph;
        FT_Bitmap bitmap = slot->bitmap;
        if (bitmap.width >= cell - 1 || bitmap.rows >= cell - 1 ||
            (bitmap.width != 0 && bitmap.pixel_mode != FT_PIXEL_MODE_GRAY)) {
            return false;
        }
        for (unsigned int row = 0; row < bitmap.rows && bitmap.width != 0; ++row) {
            memcpy(pixels + (y + row) * atlas_width + x, bitmap.buffer + (long)row * bitmap.pitch,
                   bitmap.width);
        }
        font->glyphs[index] = (font_glyph){
            .left = (float)slot->bitmap_left / font_pixels,
            .top = (float)slot->bitmap_top / font_pixels,
            .width = (float)bitmap.width / font_pixels,
            .height = (float)bitmap.rows / font_pixels,
            .advance = (float)slot->advance.x / (64 * font_pixels),
            .u0 = (float)x / atlas_width,
            .v0 = (float)y / atlas_height,
            .u1 = (float)(x + bitmap.width) / atlas_width,
            .v1 = (float)(y + bitmap.rows) / atlas_height,
        };
    }
    return true;
}

bool font_atlas_create(font_atlas *font, const char *path)
{
    FT_Library library;
    if (FT_Init_FreeType(&library) != 0) {
        return false;
    }
    FT_Face face;
    if (FT_New_Face(library, path, 0, &face) != 0) {
        FT_Done_FreeType(library);
        return false;
    }

    // Manrope's variable weight axis gives small labels a little more contrast.
    FT_Fixed weight = 600L * 65536L;
    unsigned char *pixels = calloc(atlas_width * atlas_height, 1);
    bool ready = pixels != NULL && FT_Set_Var_Design_Coordinates(face, 1, &weight) == 0 &&
                 FT_Set_Pixel_Sizes(face, 0, font_pixels) == 0 && pack_glyphs(font, face, pixels);
    FT_Done_Face(face);
    FT_Done_FreeType(library);
    if (ready) {
        glGenTextures(1, &font->texture);
        glBindTexture(GL_TEXTURE_2D, font->texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, atlas_width, atlas_height, 0, GL_ALPHA,
                     GL_UNSIGNED_BYTE, pixels);
        ready = font->texture != 0 && glGetError() == GL_NO_ERROR;
    }
    free(pixels);
    return ready;
}

void font_atlas_destroy(font_atlas *font) { glDeleteTextures(1, &font->texture); }

const font_glyph *font_atlas_glyph(const font_atlas *font, unsigned char character)
{
    if (character < first_character || character > last_character) {
        character = '?';
    }
    return &font->glyphs[character - first_character];
}

float font_atlas_width(const font_atlas *font, const char *text, float size)
{
    float width = 0.0f;
    for (; *text != '\0'; ++text) {
        width += font_atlas_glyph(font, (unsigned char)*text)->advance;
    }
    return width * size;
}
