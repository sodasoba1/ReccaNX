# Nintendo Switch build for the Recca C++ port (devkitPro/devkitA64, libnx,
# switch-sdl2).  Based on the switchbrew switch-examples SDL2 Makefile
# template.  Run from this directory with DEVKITPRO set:
#
#   export DEVKITPRO=/opt/devkitpro
#   export PATH=$DEVKITPRO/tools/bin:$DEVKITPRO/portlibs/switch/bin:$PATH
#   make
#
# Output: recca.nro without the game's code.  tools/package_kit.py puts it into the kit.
#---------------------------------------------------------------------------------
.SUFFIXES:
#---------------------------------------------------------------------------------

ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITPRO)/libnx/switch_rules

TARGET      := recca
BUILD       := build
SOURCES     := . ../runtime ../audio ../video ../platform
DATA        :=
INCLUDES    := ..
APP_TITLE   := Recca NX
APP_AUTHOR  := Recca NX kit
APP_VERSION := 1.2.0

#---------------------------------------------------------------------------------
# options for code generation
#---------------------------------------------------------------------------------
ARCH    := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE

CFLAGS  := -g -Wall -O3 -ffunction-sections $(ARCH) $(DEFINES)
CFLAGS  += -D__SWITCH__ -DRECCA_MORE_FORMATS $(INCLUDE) $(shell sdl2-config --cflags)

# hbloader gives the main thread a fixed 1 MiB stack, so large locals crash the
# NRO at run time.  Fail the build instead.
CXXFLAGS := $(CFLAGS) -std=c++17 -fno-rtti -fno-exceptions \
            -Werror=frame-larger-than=32768

# Room for the game's code; the kit reports how much of it is used.
# Keep the folders of the PC that builds this out of the program.
CFLAGS += -ffile-prefix-map=$(abspath $(TOPDIR)/../..)/=
CXXFLAGS += -ffile-prefix-map=$(abspath $(TOPDIR)/../..)/=

ASFLAGS := -g $(ARCH) -Wa,--defsym,RECCA_GAME_AREA_SIZE=0x400000
LDFLAGS  = -specs=$(DEVKITPRO)/libnx/switch.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)
# driver_report.cpp measures these calls of the graphics driver.
MEASURED := nvGpuChannelKickoff nwindowDequeueBuffer bqQueueBuffer nvFenceWait nvMapCreate \
            nvMapClose nvAddressSpaceMap nvAddressSpaceUnmap
LDFLAGS += $(foreach name,$(MEASURED),-Wl,--wrap=$(name))

# What the game's code calls in the port.  Nothing else refers to some of these.
FOR_GAME := _ZNK5recca7Machine4peekEt _ZN5recca7Machine3brkEt \
            _ZN5recca7Machine15leave_interruptEv _ZN5recca7Machine17stop_or_interruptEv \
            _ZN5recca7Machine13advance_linesEv _ZN5recca7Machine7read_ioEt \
            _ZN5recca7Machine8write_ioEth _ZN5recca19trap_unknown_targetEhtt
LDFLAGS += $(foreach name,$(FOR_GAME),-Wl,-u,$(name))

LIBS    := -lvorbisfile -lvorbis -lFLAC -logg -lmodplug -lGLESv2 $(shell sdl2-config --libs)

#---------------------------------------------------------------------------------
# directories containing libraries: top level containing include and lib
#---------------------------------------------------------------------------------
LIBDIRS := $(PORTLIBS) $(LIBNX)

#---------------------------------------------------------------------------------
ifneq ($(BUILD),$(notdir $(CURDIR)))
#---------------------------------------------------------------------------------

export OUTPUT := $(CURDIR)/$(TARGET)
export TOPDIR := $(CURDIR)

export VPATH := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
                $(foreach dir,$(DATA),$(CURDIR)/$(dir))

export DEPSDIR := $(CURDIR)/$(BUILD)

CFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES := $(filter-out desktop_main.cpp,$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp))))
SFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
BINFILES := $(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

ifeq ($(strip $(CPPFILES)),)
export LD := $(CC)
else
export LD := $(CXX)
endif

export OFILES_BIN := $(addsuffix .o,$(BINFILES))
export OFILES_SRC := $(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)
export OFILES     := $(OFILES_BIN) $(OFILES_SRC)
export HFILES_BIN := $(addsuffix .h,$(subst .,_,$(BINFILES)))

export INCLUDE := $(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
                  $(foreach dir,$(LIBDIRS),-I$(dir)/include) \
                  -I$(CURDIR)/$(BUILD)

export LIBPATHS := $(foreach dir,$(LIBDIRS),-L$(dir)/lib)

ifeq ($(strip $(CONFIG_JSON)),)
	jsons := $(wildcard *.json)
ifneq (,$(findstring $(TARGET).json,$(jsons)))
		export APP_JSON := $(TOPDIR)/$(TARGET).json
	else
		ifneq (,$(findstring config.json,$(jsons)))
			export APP_JSON := $(TOPDIR)/config.json
		endif
	endif
else
	export APP_JSON := $(TOPDIR)/$(CONFIG_JSON)
endif

ifeq ($(strip $(ICON)),)
	icons := $(wildcard *.jpg)
	ifneq (,$(findstring $(TARGET).jpg,$(icons)))
		export APP_ICON := $(TOPDIR)/$(TARGET).jpg
	else
		ifneq (,$(findstring icon.jpg,$(icons)))
			export APP_ICON := $(TOPDIR)/icon.jpg
		endif
	endif
else
	export APP_ICON := $(TOPDIR)/$(ICON)
endif

ifeq ($(strip $(NO_ICON)),)
	export NROFLAGS += --icon=$(APP_ICON)
endif

ifeq ($(strip $(NO_NACP)),)
	export NROFLAGS += --nacp=$(CURDIR)/$(TARGET).nacp
endif

ifneq ($(APP_TITLEID),)
	export NACPFLAGS += --titleid=$(APP_TITLEID)
endif

.PHONY: $(BUILD) clean all

all: $(BUILD)

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@echo clean ...
ifeq ($(strip $(APP_JSON)),)
	@rm -fr $(BUILD) $(TARGET).nro $(TARGET).nacp $(TARGET).elf
else
	@rm -fr $(BUILD) $(TARGET).nsp $(TARGET).nso $(TARGET).npdm $(TARGET).elf
endif

#---------------------------------------------------------------------------------
else
.PHONY: all

DEPENDS := $(OFILES:.o=.d)

all: $(OUTPUT).nro

$(OUTPUT).nro: $(OUTPUT).elf $(OUTPUT).nacp
$(OUTPUT).elf: $(OFILES)
$(OFILES_SRC): $(HFILES_BIN)

-include $(DEPENDS)
#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------------
