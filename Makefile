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

.PHONY: all debug test test-ui test-sanitize clean

all: meowdo

meowdo: $(SRCS) $(wildcard src/*.h)
	$(CC) $(CFLAGS) -o $@ $(SRCS) $(LIBS)

debug: CFLAGS += -g
debug: meowdo

test: tests/test_core.c $(CORE_SRCS)
	$(CC) $(CFLAGS) -g -o tests/test_core tests/test_core.c $(CORE_SRCS)
	./tests/test_core

test-ui: tests/test_ui.c $(filter-out src/main.c,$(SRCS))
	$(CC) $(CFLAGS) -g -o tests/test_ui $^ $(LIBS)
	LINES=24 COLUMNS=100 ./tests/test_ui </dev/null >/dev/null

# Keep the test executables out of ASan's reserved shadow memory on Linux.
test-sanitize: CFLAGS += -O1 -fno-pie -no-pie -fno-omit-frame-pointer \
                         -fsanitize=address,undefined -fno-sanitize-recover=all
test-sanitize: export ASAN_OPTIONS = detect_leaks=1
test-sanitize: test test-ui

clean:
	rm -f meowdo tests/test_core tests/test_ui *.o src/*.o
