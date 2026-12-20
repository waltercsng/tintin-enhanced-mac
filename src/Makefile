###############################################################################
#   This file is part of TinTin++                                             #
#                                                                             #
#   Copyright 2004-2019 Igor van den Hoven                                    #
#                                                                             #
#   TinTin++ is free software; you can redistribute it and/or modify          #
#   it under the terms of the GNU General Public License as published by      #
#   the Free Software Foundation; either version 3 of the License, or         #
#   (at your option) any later version.                                       #
#                                                                             #
#   This program is distributed in the hope that it will be useful,           #
#   but WITHOUT ANY WARRANTY; without even the implied warranty of            #
#   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the             #
#   GNU General Public License for more details.                              #
#                                                                             #
#                                                                             #
#   You should have received a copy of the GNU General Public License         #
#   along with TinTin++.  If not, see https://www.gnu.org/licenses.           #
###############################################################################

# macOS release build. config.h is the included Darwin configuration.
BREW ?= brew
PCRE_PREFIX ?= $(shell $(BREW) --prefix pcre)
TLS_PREFIX ?= $(shell $(BREW) --prefix gnutls)
CC = /usr/bin/clang
CXX = /usr/bin/clang++
CPPFLAGS += -D_GNU_SOURCE -DHAVE_CONFIG_H -I"$(PCRE_PREFIX)/include" -I"$(TLS_PREFIX)/include"
CFLAGS += -O3 -Wall -MMD -MP
CXXFLAGS += -std=c++17 -O2 -Wall -MMD -MP
LDFLAGS += -L"$(PCRE_PREFIX)/lib" -L"$(TLS_PREFIX)/lib"
LDLIBS = -lsqlite3 -lm -lgnutls -lpcre -lutil -lpthread -lz

OFILES = \
profiler.o tt_sync.o files.o help.o trigger.o input.o main.o misc.o net.o parse.o debug.o \
update.o history.o vt102.o terminal.o text.o memory.o math.o panels.o split.o \
system.o mapper.o tables.o buffer.o event.o tokenize.o chat.o utf8.o \
banner.o list.o forkpty.o utils.o line.o data.o variable.o msdp.o \
port.o scan.o telopt_client.o screen.o cursor.o nest.o show.o mccp.o \
telopt_server.o draw.o log.o path.o session.o class.o config.o ssl.o \
regex.o substitute.o daemon.o dict.o sort.o base.o string.o edit.o \
command.o shared.o

all: tt++

tt++: Makefile $(OFILES)
	$(CXX) $(LDFLAGS) -o $@ $(OFILES) $(LDLIBS)

%.o: %.c Makefile
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

shared.o: shared.cpp Makefile
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

-include $(OFILES:.o=.d)
