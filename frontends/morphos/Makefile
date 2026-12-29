# ----------------------------------------------------------------------------
# MorphOS (MUI) target setup
# ----------------------------------------------------------------------------

CFLAGS += -noixemul -std=gnu99 -mcpu=750 -Dnsmorphos -D__MORPHOS_SHAREDLIBS
CFLAGS += -I$(GCCSDK_INSTALL_ENV)/include
# jpeg goes through jpeg.library
LDFLAGS := -noixemul -L$(GCCSDK_INSTALL_ENV)/lib $(patsubst -ljpeg,-ljpeg_shared,$(LDFLAGS)) -lauto -lm

# the MorphOS headers are noisy with these
COMMON_WARNFLAGS += -Wno-redundant-decls -Wno-cast-align -Wno-pointer-sign
CWARNFLAGS := $(filter-out -Wnested-externs,$(CWARNFLAGS))

EXETARGET := NetSurf

MESSAGES_FILTER := ami
MESSAGES_LANGUAGES := en de fr it nl
MESSAGES_TARGET := $(OBJROOT)/messages

# ----------------------------------------------------------------------------
# Source file setup
# ----------------------------------------------------------------------------

S_FRONTEND := raster.c iconv.c gui.c muiutil.c schedule.c bitmap.c font.c plotters.c \
	clipboard.c fetch.c file.c utf8.c viewclass.c iconclass.c images.c window.c \
	corewindow.c download.c prefs.c

# This is the final source build list
# Note this is deliberately *not* expanded here as common and image
#   are not yet available
SOURCES = $(S_COMMON) $(S_IMAGE) $(S_BROWSER) $(S_FRONTEND)

# ----------------------------------------------------------------------------
# Install target: a drawer that can be copied to a MorphOS system
# ----------------------------------------------------------------------------

MORPHOS_PKG_DIR ?= NetSurf-MorphOS
MORPHOS_RESOURCES := adblock.css default.css internal.css quirks.css \
	ca-bundle SearchEngines favicon.png netsurf.png icons
MORPHOS_LANGUAGES := $(notdir $(wildcard $(addprefix resources/,$(MESSAGES_LANGUAGES))))

install-morphos: $(EXETARGET) $(POSTEXES)
	$(VQ)echo " INSTALL: $(MORPHOS_PKG_DIR)"
	$(Q)$(MKDIR) -p $(MORPHOS_PKG_DIR)/Resources $(MORPHOS_PKG_DIR)/Conf
	$(Q)$(STRIP) -o $(MORPHOS_PKG_DIR)/NetSurf $(EXETARGET)
	$(Q)cp $(FRONTEND_SOURCE_DIR)/NetSurf.info $(MORPHOS_PKG_DIR)/
	$(Q)cp $(FRONTEND_SOURCE_DIR)/README $(MORPHOS_PKG_DIR)/ReadMe
	$(Q)cp COPYING $(MORPHOS_PKG_DIR)/
	$(Q)$(RM) -r $(MORPHOS_PKG_DIR)/Licences
	$(Q)$(MKDIR) -p $(MORPHOS_PKG_DIR)/Licences
	$(Q)cp $(GCCSDK_INSTALL_ENV)/share/licences/* $(MORPHOS_PKG_DIR)/Licences/
	$(Q)cp -rL $(addprefix resources/,$(MORPHOS_RESOURCES)) $(MORPHOS_PKG_DIR)/Resources/
	$(Q)cp -rL $(addprefix resources/,$(MORPHOS_LANGUAGES)) $(MORPHOS_PKG_DIR)/Resources/
	$(Q)for f in $(MESSAGES_TARGET)/*/Messages; do \
		d=$(MORPHOS_PKG_DIR)/Resources/$$(basename $$(dirname $$f)); \
		$(MKDIR) -p $$d && gzip -dc $$f > $$d/Messages || exit 1; done

package-morphos: install-morphos
	$(VQ)echo " PACKAGE: $(MORPHOS_PKG_DIR).tar.gz"
	$(Q)tar --owner=0 --group=0 -czf $(MORPHOS_PKG_DIR).tar.gz $(MORPHOS_PKG_DIR)
	$(VQ)echo " PACKAGE: $(MORPHOS_PKG_DIR).lha"
	$(Q)$(BUILD_CC) -O2 -Wall -o $(OBJROOT)/mklha $(FRONTEND_SOURCE_DIR)/crossbuild/mklha.c
	$(Q)$(RM) $(MORPHOS_PKG_DIR).lha
	$(Q)$(OBJROOT)/mklha $(MORPHOS_PKG_DIR).lha $(MORPHOS_PKG_DIR)
