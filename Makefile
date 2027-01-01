PREFIX  := /opt/devkitpro/devkitARM/bin/arm-none-eabi-
CC      := $(PREFIX)gcc
OBJCOPY := $(PREFIX)objcopy
GBAFIX  := /opt/devkitpro/tools/bin/gbafix

CFLAGS  := -mthumb-interwork -mthumb -O2 -Wall -Wextra -specs=gba.specs

.PHONY: all clean

all: game.gba

game.elf: main.c
	$(CC) $(CFLAGS) $< -o $@

game.gba: game.elf
	$(OBJCOPY) -O binary $< $@
	$(GBAFIX) $@

clean:
	rm -f game.elf game.gba
