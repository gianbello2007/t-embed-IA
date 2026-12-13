# Generates the MicroPython embed package used by lib/micropython.
# Do not run directly: tools/runtimes/fetch.sh pins the version and copies
# the result into lib/micropython.
#
# MICROPYTHON_TOP: a MicroPython checkout.  Run from a directory that holds
# a copy of lib/micropython/mpconfigport.h.

ifeq ($(MICROPYTHON_TOP),)
$(error MICROPYTHON_TOP is not set)
endif

# extmod modules enabled in mpconfigport.h: their QSTRs and module
# registrations must be generated too.
TEMBED_EXTMOD = modbinascii.c modheapq.c modjson.c modrandom.c modre.c
SRC_QSTR += $(addprefix $(MICROPYTHON_TOP)/extmod/,$(TEMBED_EXTMOD))

include $(MICROPYTHON_TOP)/ports/embed/embed.mk
