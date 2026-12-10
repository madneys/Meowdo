CC     = gcc
CFLAGS = -O2 -Wall -Wextra -Isrc

# Try ncursesw first (Debian/Ubuntu), fall back to ncurses (Arch/macOS)
LIBS = $(shell pkg-config --libs ncursesw 2>/dev/null || \
        pkg-config --libs ncurses  2>/dev/null || \
        echo -lncursesw)

CFLAGS += $(shell pkg-config --cflags ncursesw 2>/dev/null || \
           pkg-config --cflags ncurses  2>/dev/null || true)

CORE_SRCS = src/utf8.c \
            src/date_utils.c \
            src/textbuf.c \
            src/storage.c \
            src/planner.c

UI_SRCS   = src/editor.c \
            src/calendar.c \
            src/ui.c \
            src/actions.c \
            src/main.c

SRCS = $(CORE_SRCS) $(UI_SRCS)

.PHONY: all debug test clean

all: meowdo

meowdo: $(SRCS)
	$(CC) $(CFLAGS) -o $@ $(SRCS) $(LIBS)

debug: CFLAGS += -g
debug: meowdo

test: tests/test_core.c $(CORE_SRCS)
	$(CC) $(CFLAGS) -g -o tests/test_core tests/test_core.c $(CORE_SRCS)
	./tests/test_core

clean:
	rm -f meowdo tests/test_core *.o src/*.o
