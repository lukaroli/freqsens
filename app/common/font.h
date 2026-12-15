#ifndef FREQSENS_APP_FONT_H
#define FREQSENS_APP_FONT_H

#include <stdbool.h>
#include <GLES2/gl2.h>

typedef struct {
    float left, top, width, height, advance;
    float u0, v0, u1, v1;
} font_glyph;

typedef struct {
    GLuint texture;
    font_glyph glyphs[95];
} font_atlas;

bool font_atlas_create(font_atlas *font, const char *path);
void font_atlas_destroy(font_atlas *font);
const font_glyph *font_atlas_glyph(const font_atlas *font, unsigned char character);
float font_atlas_width(const font_atlas *font, const char *text, float size);

#endif
