###########################################################

ifeq (,$(PLATFORM))
PLATFORM=$(UNION_PLATFORM)
endif

ifeq (,$(PLATFORM))
	$(error please specify PLATFORM, eg. PLATFORM=trimui make)
endif

ifeq (,$(CROSS_COMPILE))
	$(error missing CROSS_COMPILE for this toolchain)
endif

###########################################################

include ../../$(PLATFORM)/platform/makefile.env
SDL?=SDL

###########################################################

TARGET = scraper
INCDIR = -I. -I../common/ -I../../$(PLATFORM)/platform/
SOURCE = $(TARGET).c screenscraper.c ../common/utils.c ../common/http.c

PYTHON ?= python3
GEN_HEADER = gen_credentials_header.py

CC = $(CROSS_COMPILE)gcc
CFLAGS  += $(OPT)
CFLAGS  += $(INCDIR) -DPLATFORM=\"$(PLATFORM)\" -std=gnu99
ifeq ($(UNAME_S),Linux)
# The shared toolchain flags pull in SDL_image/SDL_ttf/GLES for the UI apps;
# a CLI only needs the libraries it actually references.
LDFLAGS := -Wl,--as-needed $(LDFLAGS)
endif
ifneq ($(PLATFORM), desktop)
LDFLAGS += -Wl,-rpath,/mnt/SDCARD/.system/$(PLATFORM)/lib
endif
LDFLAGS += -lz -lcrypto

PRODUCT= build/$(PLATFORM)/$(TARGET).elf

.PHONY: all credentials clean

all: credentials
	mkdir -p build/$(PLATFORM)
	$(CC) $(SOURCE) -o $(PRODUCT) $(CFLAGS) $(LDFLAGS)

# The credentials file is gitignored. Generating a header keeps the values
# out of the compiler command line and therefore out of build logs.
credentials:
	$(PYTHON) $(GEN_HEADER)

clean:
	rm -f $(PRODUCT) sc_builtin.h
