PLATFORM_SOURCES := app/linux/main.c
PLATFORM_CPPFLAGS = $(shell $(PKG_CONFIG) --cflags sdl2 glesv2 freetype2)
PLATFORM_LDLIBS = $(shell $(PKG_CONFIG) --libs sdl2 glesv2 freetype2)
