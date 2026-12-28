# Retro Adhoc Core Test: a small separate app (title RADC00001) that proves
# user core modules on the console before they join Retro Adhoc.
#   make -C usercores/host CORES="/path/a.suprx /path/b.suprx"   (bundled cores)
VITASDK ?= /usr/local/vitasdk
P := $(VITASDK)/bin/arm-vita-eabi-
CC := $(P)gcc
CXX := $(P)g++
B := build
PK := ../../playerkit
V2D := ../../snes/frontend/third_party/vita2d
RETRO := ../../gpsp/libretro/libretro-common/include
CORES ?=

CPU := -marm -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard
INC := -I../include -I$(RETRO) -I$(PK)/src -I$(PK)/vita -I$(V2D)/include
CXXFLAGS := $(CPU) -O2 -g -std=gnu++14 -fno-rtti -fno-exceptions -fno-strict-aliasing -D__vita__ $(INC)
CFLAGS := $(CPU) -O2 -g -w -DVITA2D_NO_PGF -D__vita__ -I$(V2D)/include

OBJS := $(B)/main.o $(B)/pk_gfx_vita.o $(addprefix $(B)/,pk_text.o pk_glyphs.o pk_font_data.o pk_i18n.o) \
        $(addprefix $(B)/,vita2d.o vita2d_draw.o vita2d_texture.o utils.o)
SHADERS := $(wildcard $(V2D)/shader/*_gxp.o)
LIBS := -lSceGxm_stub -lSceDisplay_stub -lSceSysmodule_stub -lSceCommonDialog_stub -lSceCtrl_stub -lSceAppMgr_stub -lSceAppUtil_stub -lSceRtc_stub \
        -lSceAudio_stub -lScePower_stub -lSceSysmem_stub -lSceLibKernel_stub -lm

all: $(B)/RetroAdhocCoreTest.vpk

$(B)/main.o: main.cpp ../include/rac_abi.h
	@mkdir -p $(B)
	$(CXX) $(CXXFLAGS) -Wall -c -o $@ $<
$(B)/pk_gfx_vita.o: $(PK)/vita/pk_gfx_vita.cpp
	@mkdir -p $(B)
	$(CXX) $(CXXFLAGS) -w -c -o $@ $<
$(B)/%.o: $(PK)/src/%.cpp
	@mkdir -p $(B)
	$(CXX) $(CXXFLAGS) -w -c -o $@ $<
$(B)/%.o: $(V2D)/source/%.c
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -c -o $@ $<

$(B)/app.elf: $(OBJS)
	$(CXX) $(CPU) -Wl,-q -Wl,-u,_newlib_heap_size_user -Wl,-u,sceUserMainThreadStackSize -o $@ $(OBJS) $(SHADERS) $(LIBS)

# not "safe" (-s): loading a module from ux0: needs unsafe homebrew
$(B)/eboot.bin: $(B)/app.elf
	$(VITASDK)/bin/vita-elf-create $< $(B)/app.velf
	$(VITASDK)/bin/vita-make-fself -c $(B)/app.velf $@

$(B)/RetroAdhocCoreTest.vpk: $(B)/eboot.bin $(CORES)
	$(VITASDK)/bin/vita-mksfoex -s TITLE_ID=RADC00001 -d ATTRIBUTE2=12 "Retro Adhoc Core Test" $(B)/param.sfo
	$(VITASDK)/bin/vita-pack-vpk -s $(B)/param.sfo -b $(B)/eboot.bin $(foreach c,$(CORES),-a $(c)=cores/$(notdir $(c))) $@

clean:
	rm -rf $(B)
.PHONY: all clean
