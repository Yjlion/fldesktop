# fldesktop's FLTK front end for NetSurf (TARGET=fltk): the core, these
# tables and the FLTK view as one shared library, libnsfl.so, which fl-netsurf
# (built by fldesktop's CMake, with the program's window around the views)
# links.
#
# SPDX-License-Identifier: GPL-2.0-only

FLTK_CONFIG ?= fltk-config
FLTK_CXXFLAGS := $(shell $(FLTK_CONFIG) --cxxflags)
FLTK_LDFLAGS := $(shell $(FLTK_CONFIG) --ldflags)

CFLAGS += -std=c99 -fPIC -Dfltk -Dnsfltk -g \
	  -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 -D_BSD_SOURCE \
	  -D_DEFAULT_SOURCE -D_NETBSD_SOURCE
CXXFLAGS += -std=c++17 -fPIC -g $(FLTK_CXXFLAGS)
# the core with a program around it: a shared library
LDFLAGS += -shared -Wl,-soname,libnsfl.so $(FLTK_LDFLAGS) -lstdc++ -lm

NSFL_RESOURCES_DIR := $(FRONTEND_RESOURCES_DIR)
MESSAGES_FILTER=gtk
MESSAGES_TARGET=$(NSFL_RESOURCES_DIR)

S_FRONTEND := gui.c schedule.c filetype.c view.cpp corewindow.cpp

SOURCES = $(S_COMMON) $(S_IMAGE) $(S_BROWSER) $(S_FRONTEND)
EXETARGET := libnsfl.so

# fl-netsurf's CMake installs the library and the resources
install-fltk:

package-fltk:
