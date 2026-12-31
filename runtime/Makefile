# Builds the `wavy` runtime and the two programs that start the system.
all: $(OUT)/wavy $(OUT)/wavy-session $(OUT)/wavy-clock
OUT ?= build
OPT ?= -O3 -march=x86-64-v2
CFLAGS += $(OPT) -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-implicit-fallthrough -Wno-missing-field-initializers -Wno-misleading-indentation -Wno-format-truncation -Wno-stringop-overflow -Wno-array-bounds \
	-D_GNU_SOURCE -fstack-protector-strong -fPIE $(shell pkg-config --cflags freetype2 harfbuzz)
SRC = $(wildcard lang/*.c gfx/*.c sys/*.c) main.c
LDMODE ?= -pie
PKG = pkg-config $(if $(findstring static,$(LDMODE)),--static)
OBJ = $(SRC:%.c=$(OUT)/%.o)
$(OUT)/wavy: $(OBJ)
	$(CC) $(LDMODE) -Wl,-z,relro,-z,now -o $@ $(OBJ) $(shell $(PKG) --libs freetype2 harfbuzz) $(LIBS) -lm -lpthread
$(OUT)/wavy-session: session.c wifi.c wifi.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -static-pie -Wl,-z,relro,-z,now -o $@ session.c wifi.c
$(OUT)/wavy-clock: clock.c
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -static-pie -Wl,-z,relro,-z,now -o $@ clock.c
$(OUT)/%.o: %.c lang/wavy.h gfx/gfx.h sys/term.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@
