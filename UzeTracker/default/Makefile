###############################################################################
# Makefile for UzeTracker
###############################################################################

## General Flags
PROJECT = UzeTracker
GAME = UzeTracker
MCU = atmega644
TARGET = $(GAME).elf
CC = avr-gcc
INFO = ../gameinfo.properties
## packrom: the Uzebox tree's bin/ (built by the top-level make) if it is there,
## otherwise whatever packrom is on the PATH. Override with: make PACKROM=/path/to/packrom
UZEBIN_DIR = ../../../bin/
PACKROM ?= $(if $(wildcard $(UZEBIN_DIR)packrom),$(UZEBIN_DIR)packrom,packrom)

## Kernel settings
KERNEL_DIR = ../../../kernel
KERNEL_OPTIONS  = -DVIDEO_MODE=0 -DVIDEO_MODE_PATH=$(realpath ../customVideoMode80)
KERNEL_OPTIONS += -DSCREEN_TILES_H=80 -DSCREEN_TILES_V=25 -DFIRST_RENDER_LINE=28 -DFONT_TILE_INDEX=0
KERNEL_OPTIONS += -DSOUND_MIXER=1 -DSOUND_CHANNEL_5_ENABLE=0 -DINTRO_LOGO=0 -DNO_EEPROM_FORMAT=1
KERNEL_OPTIONS += -DUART=1 -DUART_RX_BUFFER_SIZE=64 -DUART_TX_BUFFER_SIZE=4
KERNEL_OPTIONS += -DCONTROLLERS_VSYNC_READ=0
## Patch command streams come from the application (SPI RAM) - kernel option added for this tracker
KERNEL_OPTIONS += -DPATCH_STREAM_CALLBACK=1 -DSONG_PLAYER=0
## UzeFS, two open files. FAT32=1 adds FAT32 support (+1KB flash; does not fit with all features yet)
FAT32 ?= 0
KERNEL_OPTIONS += -DUZEFS_FAT32=$(FAT32) -DUZEFS_MAX_FILES=2 -DUZEFS_ROOT_GROW=0 -DUZEFS_FSINFO=0 -DUZEFS_APPEND=0 -DUZEFS_SEEK_EXTEND=0 -DUZEFS_KEEP=1 -DUZEFS_INFO_NAME_ONLY=1

## Include Directories
INCLUDES = -I"$(KERNEL_DIR)" -I"../customVideoMode80"

## Options common to compile, link and assembly rules
COMMON = -mmcu=$(MCU)

## Compile options common for all C compilation units.
CFLAGS = $(COMMON)
CFLAGS += -Wall -gdwarf-2 -std=gnu99 -DF_CPU=28636360UL -Os -fsigned-char -ffunction-sections -fno-toplevel-reorder -mcall-prologues -flto
CFLAGS += -MD -MP -MT $(*F).o -MF dep/$(@F).d
CFLAGS += $(KERNEL_OPTIONS)

## Assembly specific flags
ASMFLAGS = $(COMMON)
ASMFLAGS += $(CFLAGS)
ASMFLAGS += -x assembler-with-cpp -Wa,-gdwarf2

## Linker flags
LDFLAGS = $(COMMON) -Os -flto -mcall-prologues
LDFLAGS += -Wl,-Map=$(GAME).map
LDFLAGS += -Wl,-gc-sections -Wl,--sort-section=alignment -T uzetracker.x

## Intel Hex file production flags
HEX_FLASH_FLAGS = -R .eeprom

HEX_EEPROM_FLAGS = -j .eeprom
HEX_EEPROM_FLAGS += --set-section-flags=.eeprom="alloc,load"
HEX_EEPROM_FLAGS += --change-section-lma .eeprom=0 --no-change-warnings

## Objects that must be built in order to link
OBJECTS  = uzeboxVideoEngineCore.o uzeboxCore.o uzeboxSoundEngine.o uzeboxSoundEngineCore.o uzeboxVideoEngine.o
OBJECTS += spiram.o uzefs.o uzefs_sd.o
OBJECTS += main.o ui.o kbd.o mouse.o midi.o song.o player.o export.o editor.o patched.o diskop.o

## Build
all: $(TARGET) $(GAME).hex $(GAME).lss $(GAME).uze size

## Compile Kernel files
uzeboxVideoEngineCore.o: $(KERNEL_DIR)/uzeboxVideoEngineCore.s
	$(CC) $(INCLUDES) $(ASMFLAGS) -c  $<

uzeboxSoundEngineCore.o: $(KERNEL_DIR)/uzeboxSoundEngineCore.s
	$(CC) $(INCLUDES) $(ASMFLAGS) -c  $<

uzeboxCore.o: $(KERNEL_DIR)/uzeboxCore.c
	$(CC) $(INCLUDES) $(CFLAGS) -c  $<

uzeboxSoundEngine.o: $(KERNEL_DIR)/uzeboxSoundEngine.c
	$(CC) $(INCLUDES) $(CFLAGS) -c  $<

uzeboxVideoEngine.o: $(KERNEL_DIR)/uzeboxVideoEngine.c
	$(CC) $(INCLUDES) $(CFLAGS) -c  $<

spiram.o: $(KERNEL_DIR)/spiram.s
	$(CC) $(INCLUDES) $(ASMFLAGS) -c  $<

uzefs.o: $(KERNEL_DIR)/uzefs/uzefs.c
	$(CC) $(INCLUDES) $(CFLAGS) -c  $<

uzefs_sd.o: $(KERNEL_DIR)/uzefs/uzefs_sd.c
	$(CC) $(INCLUDES) $(CFLAGS) -c  $<

## Compile game sources
%.o: ../%.c ../tracker.h
	$(CC) $(INCLUDES) $(CFLAGS) -c  $<

##Link
$(TARGET): $(OBJECTS)
	 $(CC) $(LDFLAGS) $(OBJECTS) $(LINKONLYOBJECTS) $(LIBDIRS) $(LIBS) -o $(TARGET)

%.hex: $(TARGET)
	avr-objcopy -O ihex $(HEX_FLASH_FLAGS)  $< $@

%.lss: $(TARGET)
	avr-objdump -h -S $< > $@

%.uze: $(TARGET)
	$(PACKROM) $(GAME).hex $@ $(INFO)

## Conditional setting based on whether avr-size supports -C
ifeq ($(shell avr-size --help | grep '\-C' >/dev/null && echo yes ),yes)
AVRSIZEFLAGS := -C --mcu=${MCU} ${TARGET}
else
AVRSIZEFLAGS := -A ${TARGET}
endif

size: ${TARGET}
	@echo
	@avr-size ${AVRSIZEFLAGS}

## Clean target
.PHONY: clean
clean:
	-rm -rf $(OBJECTS) $(GAME).* dep

## Other dependencies
-include $(shell mkdir dep 2>/dev/null) $(wildcard dep/*)
