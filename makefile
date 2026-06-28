# ----------------------------
# Makefile Options
# ----------------------------

NAME = EXPANSE
ICON = icon.png
DESCRIPTION = "Expanse"
COMPRESSED = NO
ARCHIVED = NO

CFLAGS = -Wall -Wextra -Oz
CXXFLAGS = -Wall -Wextra -Oz

# ----------------------------

include $(shell cedev-config --makefile)
