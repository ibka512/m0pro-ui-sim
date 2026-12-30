CC      := /usr/bin/clang
CFLAGS  := -std=c11 -O2 -Wall -Wextra -Werror -DM0_ENABLE_DEMO_DATA=1 $(shell /opt/homebrew/bin/sdl2-config --cflags)
LDFLAGS := $(shell /opt/homebrew/bin/sdl2-config --libs) -lz -lm \
           -framework CoreText -framework CoreGraphics -framework CoreFoundation -framework ImageIO

TARGET        := build/m0pro-sim
TARGET_EN     := build/m0pro-sim-en
LINUX_CHECK   := build/m0pro-linux-check
LINUX_CHECK_EN:= build/m0pro-linux-check-en
MIPS_TARGET   := build/m0pro-ui-mipsel
MIPS_TARGET_EN:= build/m0pro-ui-mipsel-en

CORE_SRCS     := src/m0_spring.c src/m0_theme.c src/m0_lyrics_tag.c src/m0_gfx.c src/m0_ui.c
SRCS          := $(CORE_SRCS) src/platform_mac_font.c src/main_sdl.c
LINUX_SRCS    := $(CORE_SRCS) src/platform_ft_font.c src/platform_linux_m0pro.c
HEADERS       := src/m0_platform.h src/m0_i18n.h src/m0_spring.h src/m0_theme.h src/m0_lyrics_tag.h src/m0_gfx.h src/m0_ui.h src/m0_reader_books.h

FT_CFLAGS     := $(shell pkg-config --cflags freetype2 2>/dev/null)
FT_LDFLAGS    := $(shell pkg-config --libs freetype2 2>/dev/null)

# Cross-compile defaults (matches stock M0 Pro ELF32 LE MIPS32r2 O32 hard-float, glibc 2.16).
# Override e.g.: make mipsel MIPS_CC="mipsel-linux-gnu-gcc"
MIPS_CC       ?= zig cc
MIPS_TARGET_F ?= -target mipsel-linux-gnueabihf.2.16 -mcpu=mips32r2
MIPS_SYSROOT  ?= ./sysroot
MIPS_FT_INC   := $(if $(FT_CFLAGS),$(FT_CFLAGS),-I/opt/homebrew/opt/freetype/include/freetype2)
MIPS_CFLAGS   := $(MIPS_TARGET_F) -std=c11 -O2 -Wall -Wextra -Werror -D_POSIX_C_SOURCE=200809L -DM0_NO_PNG -DM0_ENABLE_DEMO_DATA=0 $(MIPS_FT_INC)
MIPS_LDFLAGS  := -L$(MIPS_SYSROOT)/usr/lib -Wl,--allow-shlib-undefined -lfreetype -lm -lpthread -ldl

.PHONY: all sim-en clean dump linux-check linux-check-en mipsel mipsel-en package-dryrun

all: $(TARGET)

$(TARGET): $(SRCS) $(HEADERS)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SRCS) -o $(TARGET) $(LDFLAGS)

sim-en: $(TARGET_EN)

$(TARGET_EN): $(SRCS) $(HEADERS)
	@mkdir -p build
	$(CC) $(CFLAGS) -DM0_LANG_EN=1 $(SRCS) -o $(TARGET_EN) $(LDFLAGS)

$(LINUX_CHECK): $(LINUX_SRCS) $(HEADERS)
	@mkdir -p build
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -DM0_PLATFORM_DRYRUN -DM0_ENABLE_DEMO_DATA=0 $(FT_CFLAGS) $(LINUX_SRCS) -o $(LINUX_CHECK) $(FT_LDFLAGS) -lz -lm -lpthread -ldl

linux-check: $(LINUX_CHECK)

$(LINUX_CHECK_EN): $(LINUX_SRCS) $(HEADERS)
	@mkdir -p build
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -DM0_PLATFORM_DRYRUN -DM0_ENABLE_DEMO_DATA=0 -DM0_LANG_EN=1 $(FT_CFLAGS) $(LINUX_SRCS) -o $(LINUX_CHECK_EN) $(FT_LDFLAGS) -lz -lm -lpthread -ldl

linux-check-en: $(LINUX_CHECK_EN)

mipsel: $(LINUX_SRCS) $(HEADERS)
	@command -v $(firstword $(MIPS_CC)) >/dev/null 2>&1 || { \
		echo "ERROR: MIPS cross-compiler '$(firstword $(MIPS_CC))' not found on PATH."; \
		echo "Install e.g. 'zig' or a mipsel-linux-gnu / mipsel-linux-muslsf toolchain, then retry:"; \
		echo "  make mipsel MIPS_CC='zig cc -target mipsel-linux-musl'"; \
		exit 127; \
	}
	@mkdir -p build
	$(MIPS_CC) $(MIPS_CFLAGS) $(LINUX_SRCS) -o $(MIPS_TARGET) $(MIPS_LDFLAGS)
	@file $(MIPS_TARGET)

mipsel-en: $(LINUX_SRCS) $(HEADERS)
	@command -v $(firstword $(MIPS_CC)) >/dev/null 2>&1 || { \
		echo "ERROR: MIPS cross-compiler '$(firstword $(MIPS_CC))' not found on PATH."; \
		exit 127; \
	}
	@mkdir -p build
	$(MIPS_CC) $(MIPS_CFLAGS) -DM0_LANG_EN=1 $(LINUX_SRCS) -o $(MIPS_TARGET_EN) $(MIPS_LDFLAGS)
	@file $(MIPS_TARGET_EN)

package-dryrun:
	@sh scripts/package-m0pro.sh --dry-run

dump: $(TARGET)
	./$(TARGET) --dump-frames ../out/stills

clean:
	rm -rf build
