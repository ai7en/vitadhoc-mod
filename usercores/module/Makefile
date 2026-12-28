# Turns a libretro static library for the Vita into a core module.
#   make -C usercores/module NAME=2048 CORE_LIB=/path/2048_libretro_vita.a
# EXTRA_SRCS / EXTRA_INC: sources a static build leaves out for RetroArch to
# provide (libretro-common). LD_DRIVER=arm-vita-eabi-g++ for a C++ core.
VITASDK ?= /usr/local/vitasdk
P := $(VITASDK)/bin/arm-vita-eabi-
CC := $(P)gcc
LD_DRIVER ?= $(CC)
HEAP_MB ?= 64
B ?= build
NAME ?=
CORE_LIB ?=
EXTRA_SRCS ?=
EXTRA_INC ?=

ABI := $(dir $(lastword $(MAKEFILE_LIST)))../include
RETRO := $(dir $(lastword $(MAKEFILE_LIST)))../../gpsp/libretro/libretro-common/include
CFLAGS := -O2 -g -marm -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -D__vita__ -DVITA
LIBS := -lm -lSceLibKernel_stub -lSceSysmem_stub -lSceIofilemgr_stub -lSceNet_stub

all: $(B)/$(NAME).suprx

$(B)/$(NAME).suprx: $(CORE_LIB) $(EXTRA_SRCS) rac_module.c exports.yml $(ABI)/rac_abi.h
	@test -n "$(NAME)" -a -n "$(CORE_LIB)" || { echo "NAME= and CORE_LIB= are needed"; exit 1; }
	@mkdir -p $(B)/obj-$(NAME)
	$(CC) $(CFLAGS) -DRAC_HEAP_MB=$(HEAP_MB) -I$(ABI) -I$(RETRO) -c -o $(B)/obj-$(NAME)/rac_module.o rac_module.c
	set -e; for s in $(EXTRA_SRCS); do $(CC) $(CFLAGS) $(EXTRA_INC) -c -o $(B)/obj-$(NAME)/$$(basename $${s%.c}).o $$s; done
	$(LD_DRIVER) $(CFLAGS) -nostartfiles -Wl,-q -Wl,--wrap=__getreent -o $(B)/$(NAME).elf $(B)/obj-$(NAME)/*.o $(CORE_LIB) $(LIBS)
	$(VITASDK)/bin/vita-elf-create -e exports.yml $(B)/$(NAME).elf $(B)/$(NAME).velf
	$(VITASDK)/bin/vita-make-fself -c $(B)/$(NAME).velf $@

clean:
	rm -rf $(B)
.PHONY: all clean
