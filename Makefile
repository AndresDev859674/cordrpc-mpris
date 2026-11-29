CC ?= cc
PKG_CONFIG ?= pkg-config
CFLAGS ?= -O2 -g
CPPFLAGS += -D_GNU_SOURCE $(shell $(PKG_CONFIG) --cflags libcjson dbus-1 libcurl)
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic
LDLIBS += $(shell $(PKG_CONFIG) --libs libcjson dbus-1 libcurl)

PREFIX ?= /usr/local
DESTDIR ?=

BIN := discordrp-mpris
SOURCES := src/main.c src/app.c src/config.c src/discord.c src/format.c \
           src/image.c src/log.c src/mpris.c src/toml.c src/util.c
OBJECTS := $(SOURCES:.c=.o)
TEST_SOURCES := src/config.c src/format.c src/log.c src/toml.c src/util.c
TEST_OBJECTS := $(TEST_SOURCES:.c=.o)
IPC_SOURCES := src/discord.c src/log.c src/util.c

.PHONY: all check install uninstall clean

all: $(BIN)

$(BIN): $(OBJECTS)
	$(CC) $(LDFLAGS) -o $@ $(OBJECTS) $(LDLIBS)

%.o: %.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

tests/test_core.o: tests/test_core.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

tests/test_core: tests/test_core.o $(TEST_OBJECTS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

tests/test_ipc.o: tests/test_ipc.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

tests/test_ipc: tests/test_ipc.o $(IPC_SOURCES:.c=.o)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

check: tests/test_core tests/test_ipc
	./tests/test_core
	./tests/test_ipc

install: $(BIN)
	install -d $(DESTDIR)$(PREFIX)/bin
	install -d $(DESTDIR)$(PREFIX)/share/discordrp-mpris
	install -d $(DESTDIR)$(PREFIX)/lib/systemd/user
	install -m 755 $(BIN) $(DESTDIR)$(PREFIX)/bin/$(BIN)
	install -m 644 config.toml $(DESTDIR)$(PREFIX)/share/discordrp-mpris/config.toml
	install -m 644 systemd/discordrp-mpris.service \
		$(DESTDIR)$(PREFIX)/lib/systemd/user/discordrp-mpris.service

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/$(BIN)
	rm -f $(DESTDIR)$(PREFIX)/share/discordrp-mpris/config.toml
	rm -f $(DESTDIR)$(PREFIX)/lib/systemd/user/discordrp-mpris.service

clean:
	rm -f $(OBJECTS) $(TEST_OBJECTS) tests/test_core.o tests/test_core \
		tests/test_ipc.o tests/test_ipc $(BIN)
