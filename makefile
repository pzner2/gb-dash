# ----------------------------
# GB Dash CE - makefile (CE C/C++ Toolchain v15.0)
# ----------------------------

NAME = GBDASH
DESCRIPTION = "GB Dash CE"
COMPRESSED = NO
ARCHIVED = NO

# -O2 = optimise for speed. The template default is -Oz (smallest size).
CFLAGS = -Wall -Wextra -O2
CXXFLAGS = -Wall -Wextra -O2

# ----------------------------

include $(shell cedev-config --makefile)
