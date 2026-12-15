PLATFORM_SOURCES := app/linux/main.c

CMAKE ?= cmake
SDL3_RELEASE := SDL3-3.4.22
SDL3_ARCHIVE := app/lib/$(SDL3_RELEASE).tar.gz
SDL3_ROOT := $(BUILD_DIR)/app/lib
SDL3_SOURCE := $(SDL3_ROOT)/$(SDL3_RELEASE)
SDL3_BUILD := $(SDL3_SOURCE)-build
SDL3_PREFIX := $(abspath $(SDL3_SOURCE)-install)
SDL3_LIBRARY := $(SDL3_PREFIX)/lib/libSDL3.a
SDL3_PC := $(SDL3_PREFIX)/lib/pkgconfig/sdl3.pc
SDL3_LICENSE := $(BUILD_DIR)/app/linux/assets/SDL3-LICENSE.txt

ifneq ($(TARGET_TRIPLE),)
export PKG_CONFIG_LIBDIR ?= /usr/lib/$(TARGET_TRIPLE)/pkgconfig:/usr/share/pkgconfig
SDL3_CROSS_ARGS := -DCMAKE_SYSTEM_NAME=Linux \
	-DCMAKE_SYSTEM_PROCESSOR=$(firstword $(subst -, ,$(TARGET_TRIPLE))) \
	-DCMAKE_C_COMPILER_TARGET=$(TARGET_TRIPLE)
endif

SDL3_PKG_CONFIG = $(if $(PKG_CONFIG_LIBDIR),PKG_CONFIG_LIBDIR="$(PKG_CONFIG_LIBDIR)") $(PKG_CONFIG)
PLATFORM_LIBRARIES := $(SDL3_LIBRARY)
PLATFORM_ASSETS := $(SDL3_LICENSE)
PLATFORM_CPPFLAGS = -I$(SDL3_PREFIX)/include $(shell $(SDL3_PKG_CONFIG) --cflags glesv2 freetype2)
PLATFORM_LDLIBS = $(filter-out -lSDL3,$(shell $(SDL3_PKG_CONFIG) --static --libs "$(SDL3_PC)")) \
	$(shell $(SDL3_PKG_CONFIG) --libs glesv2 freetype2)

$(BUILD_DIR)/app/linux/main.o: $(SDL3_LIBRARY)

$(SDL3_SOURCE)/.extracted: $(SDL3_ARCHIVE) $(SDL3_ARCHIVE).sha256
	cd app/lib && sha256sum -c "$(notdir $(SDL3_ARCHIVE)).sha256"
	@mkdir -p "$(SDL3_ROOT)"
	tar -xzf "$(SDL3_ARCHIVE)" -C "$(SDL3_ROOT)"
	@touch "$@"

$(SDL3_LIBRARY): $(SDL3_SOURCE)/.extracted $(BUILD_DIR)/.options app/linux/build.mk
	CC="$(CC)" $(CMAKE) --fresh -S "$(SDL3_SOURCE)" -B "$(SDL3_BUILD)" -G Ninja \
		$(SDL3_CROSS_ARGS) -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$(SDL3_PREFIX)" \
		-DCMAKE_INSTALL_LIBDIR=lib -DPKG_CONFIG_EXECUTABLE="$(PKG_CONFIG)" \
		-DSDL_STATIC=ON -DSDL_SHARED=OFF -DSDL_TEST_LIBRARY=OFF
	$(CMAKE) --build "$(SDL3_BUILD)"
	$(CMAKE) --install "$(SDL3_BUILD)"
	@touch "$@"

$(SDL3_LICENSE): $(SDL3_SOURCE)/.extracted
	@mkdir -p "$(@D)"
	cp "$(SDL3_SOURCE)/LICENSE.txt" "$@"
