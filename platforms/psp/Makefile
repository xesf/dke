# PlayStation Portable, with the pspdev SDK's build.mak. Use `make psp` from
# the repository root; it writes build/psp/DKE/EBOOT.PBP.

ROOT    := ../..
OUT     := $(ROOT)/build/psp
SRC     := src/libsys/platforms/psp.c $(sort $(patsubst $(ROOT)/%,%,$(wildcard \
           $(addprefix $(ROOT)/src/,*.c levels/*.c menu/*.c libsys/*.c libsys/audio/*.c libsys/graphics/*.c))))

TARGET  = $(OUT)/dke
OBJS    = $(patsubst src/%.c,$(OUT)/obj/%.o,$(SRC))
INCDIR  = $(ROOT)/src $(ROOT)/src/libsys
# -G0: the SDK's objects and ours do not share a small-data area.
# -fsigned-char, -fwrapv: the engine is from x86.
CFLAGS  = -O2 -G0 -std=gnu99 -fsigned-char -fwrapv -fno-strict-aliasing -w -DDKE_SLOW_FPU $(PSP_DEFS)
ASFLAGS = $(CFLAGS)
LIBS    = -lpspgu -lpspge -lpspdisplay -lpspctrl -lpspaudio -lpsppower -lm

EXTRA_TARGETS    = EBOOT
PSP_EBOOT_TITLE  = Dark Earth
PSP_EBOOT_ICON   = ICON0.PNG
PSP_LARGE_MEMORY = 1

PSPSDK := $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

$(OUT)/obj/%.o: $(ROOT)/src/%.c $(wildcard $(ROOT)/src/*.h $(ROOT)/src/*/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(addprefix -I,$(INCDIR)) -c $< -o $@

.PHONY: EBOOT
EBOOT: $(TARGET).elf
	@mkdir -p $(OUT)/DKE
	$(STRIP) $(TARGET).elf -o $(OUT)/dke_strip.elf
	$(MKSFO) -d MEMSIZE=1 '$(PSP_EBOOT_TITLE)' $(OUT)/PARAM.SFO
	$(PACK_PBP) $(OUT)/DKE/EBOOT.PBP $(OUT)/PARAM.SFO $(PSP_EBOOT_ICON) NULL NULL NULL NULL $(OUT)/dke_strip.elf NULL
