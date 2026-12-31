#---------------------------------------------------------------------------------
.SUFFIXES:
#---------------------------------------------------------------------------------

# GNU Make's $(notdir ...)/$(dir ...)/etc. are whitespace-list based, so this
# Makefile (like all devkitPro templates) cannot be invoked from a path
# containing a space -- $(notdir $(CURDIR)) silently returns garbage and the
# top-level/recursive-build detection below breaks. If this project's path
# has a space in it (e.g. under "My Stuff"), build via tools/build_cia.sh
# (Windows: subst's a temporary space-free drive letter around the build) or
# `subst Z: "<path to 3DS Files>"` by hand, then run make from Z:\.
ifeq ($(strip $(DEVKITARM)),)
$(error "Please set DEVKITARM in your environment. export DEVKITARM=<path to>devkitARM")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITARM)/3ds_rules

#---------------------------------------------------------------------------------
# Two editions come from the one source folder. MODEL picks which:
#   make cia                both (the default)
#   make cia MODEL=n3ds     the New 3DS's alone:  NFSHP2-3DS.cia and .3dsx
#   make cia MODEL=o3ds     the Old 3DS's alone:  NFSHP2-O3DS.cia
# The Old 3DS's has no .3dsx: one gets the 64 MB of the title that started it,
# and a race needs the 96 MB only a CIA can ask for.
# The Old 3DS's is compiled with NFS_O3DS=1 (source/edition.h), into its own
# object folder, so neither build ever links the other's objects.
#---------------------------------------------------------------------------------
MODEL	?=	all
ifeq ($(filter $(MODEL),all n3ds o3ds),)
$(error MODEL must be all, n3ds or o3ds, not "$(MODEL)")
endif

ifeq ($(MODEL),all)
.PHONY: all cia clean
# One after the other, whatever -j says: each has the whole -j to itself.
all cia clean:
	+@$(MAKE) --no-print-directory MODEL=n3ds $@
	+@$(MAKE) --no-print-directory MODEL=o3ds $@
else

#---------------------------------------------------------------------------------
# TARGET is the name of the output
# BUILD is the directory where object files & intermediate files will be placed
# SOURCES is a list of directories containing source code
# DATA is a list of directories containing data files
# INCLUDES is a list of directories containing header files
# ROMFS is the directory which contains the RomFS, relative to the Makefile
# APP_TITLE/APP_DESCRIPTION/APP_AUTHOR are stored in the SMDH file
#---------------------------------------------------------------------------------
ifeq ($(MODEL),o3ds)
TARGET		:=	NFSHP2-O3DS
BUILD		:=	build-o3ds
RSF		:=	meta/app-o3ds.rsf
EDITION		:=	-DNFS_O3DS=1
else
TARGET		:=	NFSHP2-3DS
BUILD		:=	build
RSF		:=	meta/app.rsf
EDITION		:=	-DNFS_O3DS=0
endif
SOURCES		:=	source
DATA		:=	data
INCLUDES	:=	include
# No ROMFS -- the CIA/.3dsx is engine-only and ships with zero game data.
# Real game assets live in an external directory on the SD card, pointed to
# by nfshp2_config.txt at runtime (see source/main.c).
ROMFS		:=

APP_TITLE		:= Need for Speed: Hot Pursuit 2$(if $(filter o3ds,$(MODEL)), (Old 3DS))
# No description of its own: the HOME Menu's bubble shows the title and the
# author.
APP_DESCRIPTION	:= $(APP_TITLE)
APP_AUTHOR		:= Octoblimp
# The title version, which FBI and the HOME Menu show: makerom's -ver packs
# it as major << 10 | minor << 4 | micro. A new version also makes the HOME
# Menu read the icon and titles again instead of its cached ones.
APP_VERSION_MAJOR	:= 1
APP_VERSION_MINOR	:= 0
APP_VERSION_MICRO	:= 9

# The HOME Menu banner (the logo as a spinning 3D badge), its sound (the
# game's siren) and the icon are made from the retail files by
# tools/make_banner.py, which tools/build_cia.ps1 runs into meta/hp2. They
# are the one retail-derived thing in git, so a checkout without the disc
# builds the same CIA. Without them the CIA gets the placeholder banner and
# silence.
ifneq ($(wildcard meta/hp2/banner.cgfx),)
BANNER_ART	:= -ci meta/hp2/banner.cgfx -a meta/hp2/banner.wav
ICON		:= meta/hp2/icon.png
else
BANNER_ART	:= -i meta/banner.png -a meta/silence.wav
endif
BANNER_ICON	:= $(if $(ICON),$(ICON),meta/icon.png)

#---------------------------------------------------------------------------------
# options for code generation
#---------------------------------------------------------------------------------
ARCH	:=	-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft

# -fno-strict-aliasing: the port reaches its lists' heads through their
# items' types, as the image does (CollisionBodyList, an 8-byte node, as a
# CollisionBody). Under strict aliasing GCC takes a write through an item
# for one that cannot touch a smaller head, and keeps the head it read
# before.
CFLAGS	:=	-g -Wall -O3 -mword-relocations \
			-ffunction-sections -fno-strict-aliasing \
			$(ARCH)

CFLAGS	+=	$(INCLUDE) -D__3DS__ $(EDITION)

CXXFLAGS	:= $(CFLAGS) -fno-rtti -fno-exceptions -std=gnu++11

ASFLAGS	:=	-g $(ARCH)
# NOTE: do not raise the .3dsx stack with -Wl,--defsym,__stacksize__=... here.
# 3dsxtool reads that literal out of the pool as a relocation source and dies
# with "Relocation to invalid address!". The .3dsx keeps libctru's 32KB default;
# meta/app.rsf's StackSize covers the CIA. What actually keeps both safe is that
# the frontend loader chain no longer needs ~35KB of stack -- see texpack.c's
# s_active[] comment and loadFngScreen()'s scratch below.
LDFLAGS	=	-specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map) \
			$(C3DWRAP)

# citro3d's uniform upload, skipped when nothing changed, its draws
# written in one go, and its clears of colour and depth made two fills
# (citro2d's C2D_TargetClear's too): see c3dwrap.c.
C3DWRAP	:=	-Wl,--wrap=C3D_UpdateUniforms \
			-Wl,--wrap=C3Di_LoadShaderUniforms \
			-Wl,--wrap=C3Di_DirtyUniforms \
			-Wl,--wrap=C3Di_EffectBind \
			-Wl,--wrap=C3D_BindProgram \
			-Wl,--wrap=C3D_DrawElements \
			-Wl,--wrap=C3D_DrawArrays \
			-Wl,--wrap=GPUCMD_Add \
			-Wl,--wrap=C3D_FrameBufClear

LIBS	:= -lcitro2d -lcitro3d -lctru -lm

#---------------------------------------------------------------------------------
# list of directories containing libraries, this must be the top level containing
# include and lib
#---------------------------------------------------------------------------------
LIBDIRS	:= $(CTRULIB) $(PORTLIBS)

#---------------------------------------------------------------------------------
# no real need to edit anything past this point unless you need to add additional
# rules for different file extensions
#---------------------------------------------------------------------------------
ifneq ($(BUILD),$(notdir $(CURDIR)))
#---------------------------------------------------------------------------------

export OUTPUT	:=	$(CURDIR)/$(TARGET)
export TOPDIR	:=	$(CURDIR)

export VPATH	:=	$(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
			$(foreach dir,$(DATA),$(CURDIR)/$(dir))

export DEPSDIR	:=	$(CURDIR)/$(BUILD)

CFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
SFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
BINFILES	:=	$(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))
# geolit.v.pica and geoflat.v.pica are linked into geosolid's shbin (see the
# shader rule).
PICAFILES	:=	$(filter-out geolit.v.pica geoflat.v.pica,\
			$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.v.pica))))

#---------------------------------------------------------------------------------
ifeq ($(strip $(CPPFILES)),)
#---------------------------------------------------------------------------------
	export LD	:=	$(CC)
#---------------------------------------------------------------------------------
else
#---------------------------------------------------------------------------------
	export LD	:=	$(CXX)
#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------

export OFILES_SOURCES 	:=	$(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)

export OFILES_BIN	:=	$(addsuffix .o,$(BINFILES)) $(PICAFILES:.v.pica=.shbin.o)

export OFILES := $(OFILES_BIN) $(OFILES_SOURCES)

export HFILES	:=	$(addsuffix .h,$(subst .,_,$(BINFILES))) $(PICAFILES:.v.pica=_shbin.h)

export INCLUDE	:=	$(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
			$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
			-I$(CURDIR)/$(BUILD)

export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)

export _3DSXDEPS	:=	$(if $(NO_SMDH),,$(OUTPUT).smdh)

ifeq ($(strip $(ICON)),)
	icons := $(wildcard *.png)
	ifneq (,$(findstring $(TARGET).png,$(icons)))
		export APP_ICON := $(TOPDIR)/$(TARGET).png
	else
		ifneq (,$(findstring icon.png,$(icons)))
			export APP_ICON := $(TOPDIR)/icon.png
		endif
	endif
else
	export APP_ICON := $(TOPDIR)/$(ICON)
endif

ifeq ($(strip $(NO_SMDH)),)
	export _3DSXFLAGS += --smdh=$(CURDIR)/$(TARGET).smdh
endif

ifneq ($(ROMFS),)
	export _3DSXFLAGS += --romfs=$(CURDIR)/$(ROMFS)
endif

.PHONY: all clean cia

#---------------------------------------------------------------------------------
all: $(BUILD) $(DEPSDIR)
	@$(MAKE) --no-print-directory -C "$(BUILD)" -f "$(CURDIR)/Makefile"

$(BUILD):
	@mkdir -p "$@"

ifneq ($(DEPSDIR),$(BUILD))
$(DEPSDIR):
	@mkdir -p "$@"
endif

#---------------------------------------------------------------------------------
# CIA packaging. makerom/bannertool aren't in devkitPro's package repos, so
# prebuilt binaries live in tools/3ds-bin. Requires
# meta/hp2/banner.cgfx, banner.wav and icon.png, or the placeholders
# meta/banner.png, meta/icon.png and meta/silence.wav (bannertool, see
# BANNER_ART above), plus meta/app.rsf (makerom).
#---------------------------------------------------------------------------------
MAKEROM		:= $(TOPDIR)/../tools/3ds-bin/makerom.exe
BANNERTOOL	:= $(TOPDIR)/../tools/3ds-bin/bannertool.exe

cia: all
	@"$(BANNERTOOL)" makebanner $(BANNER_ART) -o $(BUILD)/banner.bnr
	@"$(BANNERTOOL)" makesmdh -s "$(APP_TITLE)" -l "$(APP_DESCRIPTION)" -p "$(APP_AUTHOR)" -i $(BANNER_ICON) -o $(BUILD)/icon.icn
	@"$(MAKEROM)" -f cia -o "$(TARGET).cia" -DAPP_ENCRYPTED=false -target t \
		-ver $$(( ($(APP_VERSION_MAJOR) << 10) | ($(APP_VERSION_MINOR) << 4) | $(APP_VERSION_MICRO) )) \
		-elf "$(BUILD)/$(TARGET).elf" -icon $(BUILD)/icon.icn -banner $(BUILD)/banner.bnr \
		-rsf $(RSF)
	@echo built ... $(TARGET).cia

#---------------------------------------------------------------------------------
clean:
	@echo clean ...
	@rm -fr "$(BUILD)" "$(TARGET).3dsx" "$(OUTPUT).smdh" "$(TARGET).cia"

#---------------------------------------------------------------------------------
else
#---------------------------------------------------------------------------------
# main targets
#---------------------------------------------------------------------------------
# The link's output, which 3dsxtool and makerom turn into the .3dsx and the
# .cia. Nothing on the 3DS loads it, so it stays in build with the objects
# and only the .3dsx, .smdh and .cia land beside the Makefile.
ELFFILE	:=	$(CURDIR)/$(TARGET).elf

# The first target is what `all` makes: the Old 3DS's stops at the .elf.
ifeq ($(MODEL),o3ds)
.PHONY: elf
elf	:	$(ELFFILE)
endif

$(OUTPUT).3dsx	:	$(ELFFILE) $(_3DSXDEPS)
	$(SILENTCMD)3dsxtool $< $@ $(_3DSXFLAGS)
	$(SILENTMSG) built ... $(notdir $@)

$(OFILES_SOURCES) : $(HFILES)

# The race's own code: every automatic variable starts at zero. The consoles of
# a wireless race run it in step, and what an earlier call left on the stack is
# not the same on each of them.
SIM_OFILES	:=	$(filter ai% bel% car% cc% chopper% col% cop% driv% mell% nearby% phys% play% \
			psycho% pull% pursuit% race% rc% smoke% spike% susp% tire% topo% track% traffic% \
			tr% world%,$(filter-out cardamage% carrender% carsound% trackview% tiresound%,$(OFILES_SOURCES)))
$(SIM_OFILES)	:	CFLAGS += -ftrivial-auto-var-init=zero

$(ELFFILE)	:	$(OFILES)

#---------------------------------------------------------------------------------
# you need a rule like this for each extension you use as binary data
#---------------------------------------------------------------------------------
%.bin.o	%_bin.h :	%.bin
#---------------------------------------------------------------------------------
	@echo $(notdir $<)
	@$(bin2o)

#---------------------------------------------------------------------------------
# citro2d .bcfnt glyph atlas (see data/conduit.bcfnt, generated from the
# user-supplied Conduit ITC Medium Italic.otf via devkitPro's mkbcfnt).
#---------------------------------------------------------------------------------
%.bcfnt.o	%_bcfnt.h :	%.bcfnt
#---------------------------------------------------------------------------------
	@echo $(notdir $<)
	@$(bin2o)

#---------------------------------------------------------------------------------
# PICA200 shader compilation (picasso + bin2s), same pattern as devkitPro's
# own citro3d examples (graphics/gpu/*/Makefile) -- .v.pica compiles straight
# to .shbin.o + _shbin.h in one step, skipping an intermediate .shbin Make
# target (which conflicts with 3ds_rules' own %.shbin pattern rule and
# produces a bogus "circular dependency" from make).
#---------------------------------------------------------------------------------
define shader-as
	$(eval CURBIN := $*.shbin)
	echo "$(CURBIN).o: $< $1" > $(DEPSDIR)/$*.shbin.d
	echo "extern const u8" `(echo $(CURBIN) | tr . _)`"_end[];" > `(echo $(CURBIN) | tr . _)`.h
	echo "extern const u8" `(echo $(CURBIN) | tr . _)`"[];" >> `(echo $(CURBIN) | tr . _)`.h
	echo "extern const u32" `(echo $(CURBIN) | tr . _)`_size";" >> `(echo $(CURBIN) | tr . _)`.h
	picasso -o $(CURBIN) $1
	bin2s $(CURBIN) | $(AS) -o $*.shbin.o
endef

%.shbin.o %_shbin.h : %.v.pica
#---------------------------------------------------------------------------------
	@echo $(notdir $<)
	@$(call shader-as,$< $(filter-out $<,$(filter %.v.pica,$^)))

# geolit.v.pica and geoflat.v.pica link into geosolid's shbin, after it: one DVLP for all,
# so citro3d sends no shader code when the race switches between them, and
# picasso gives the uniforms they share the same registers.
# DVLE 0 is geosolid's, 1 geolit's, 2 geoflat's.
geosolid.shbin.o geosolid_shbin.h : geolit.v.pica geoflat.v.pica

-include $(DEPSDIR)/*.d

#---------------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------------
endif # MODEL
