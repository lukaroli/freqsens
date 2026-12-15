.DEFAULT_GOAL := all

PLATFORM ?= linux
BUILD_DIR ?= build
SIMD ?= 1
PKG_CONFIG ?= pkg-config
CFLAGS ?= -O3

CORE_SOURCES := src/demodulator/demodulator.c src/filterbank/filterbank.c
COMMON_SOURCES := app/common/font.c app/common/spectrogram.c app/common/view.c

-include app/$(PLATFORM)/build.mk

CORE_OBJECTS := $(CORE_SOURCES:%.c=$(BUILD_DIR)/%.o)
APP_OBJECTS := $(patsubst %.c,$(BUILD_DIR)/%.o,$(COMMON_SOURCES) $(PLATFORM_SOURCES))
CORE_LIBRARY := $(BUILD_DIR)/src/libfreqsens.a
APP_BINARY := $(BUILD_DIR)/app/$(PLATFORM)/freqsens
APP_ASSETS := $(addprefix $(BUILD_DIR)/app/$(PLATFORM)/assets/,Manrope.ttf Manrope-OFL.txt)
BUILD_OPTIONS := $(BUILD_DIR)/.options

ifeq ($(SIMD),1)
CORE_CPPFLAGS := -DFREQSENS_ENABLE_SIMD
CORE_CFLAGS := -fno-math-errno
endif

.PHONY: all app core clean FORCE

all: app
core: $(CORE_LIBRARY)

ifneq ($(strip $(PLATFORM_SOURCES)),)
app: $(APP_BINARY)

$(APP_BINARY): $(APP_OBJECTS) $(CORE_LIBRARY) | $(APP_ASSETS)
	$(CC) $(LDFLAGS) -o $@ $^ $(PLATFORM_LDLIBS) $(LDLIBS) -lm

$(BUILD_DIR)/app/$(PLATFORM)/assets/%: assets/%
	@mkdir -p $(@D)
	cp $< $@
else
app:
	@echo "No application target for PLATFORM=$(PLATFORM). Use 'make core' for the library." >&2
	@exit 1
endif

$(CORE_LIBRARY): $(CORE_OBJECTS)
	$(AR) rcs $@ $^

$(CORE_OBJECTS): private target_cppflags = $(CORE_CPPFLAGS)
$(CORE_OBJECTS): private target_cflags = $(CORE_CFLAGS)
$(APP_OBJECTS): private target_cppflags = -Isrc -Iapp/common $(PLATFORM_CPPFLAGS)

$(BUILD_DIR)/%.o: %.c $(BUILD_OPTIONS) Makefile $(wildcard app/$(PLATFORM)/build.mk)
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(target_cppflags) -std=c11 -Wall -Wextra -Wpedantic $(CFLAGS) $(target_cflags) -MMD -MP -c $< -o $@

$(BUILD_OPTIONS): FORCE
	@mkdir -p $(@D)
	@printf '%s\n' '$(CC)' '$(AR)' '$(PLATFORM)' '$(SIMD)' '$(CPPFLAGS)' '$(CFLAGS)' '$(LDFLAGS)' '$(LDLIBS)' '$(PKG_CONFIG)' > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

clean:
	rm -f $(CORE_OBJECTS) $(APP_OBJECTS) $(CORE_OBJECTS:.o=.d) $(APP_OBJECTS:.o=.d) $(CORE_LIBRARY) $(APP_BINARY) $(APP_ASSETS) $(BUILD_OPTIONS)

-include $(CORE_OBJECTS:.o=.d) $(APP_OBJECTS:.o=.d)
