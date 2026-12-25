# Builds the `wavy` runtime and the init program.
OUT ?= build
OPT ?= -O3 -march=x86-64-v2
CFLAGS += $(OPT) -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-implicit-fallthrough -Wno-missing-field-initializers -Wno-misleading-indentation -Wno-format-truncation -Wno-stringop-overflow -Wno-array-bounds \
	-D_GNU_SOURCE -fstack-protector-strong -fPIE $(shell pkg-config --cflags freetype2 harfbuzz)
SRC = $(wildcard lang/*.c gfx/*.c sys/*.c) main.c
OBJ = $(SRC:%.c=$(OUT)/%.o)
$(OUT)/wavy: $(OBJ)
	$(CC) -pie -Wl,-z,relro,-z,now -o $@ $(OBJ) $(shell pkg-config --libs freetype2 harfbuzz) -lm
$(OUT)/%.o: %.c lang/wavy.h gfx/gfx.h sys/term.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@
