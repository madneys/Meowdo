#include "ui.h"
#include "calendar.h"
#include "date_utils.h"
#include "planner.h"
#include "utf8.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <term.h>
#include <termios.h>
#include <unistd.h>
#include <wchar.h>

/* ── bongo art: braille (UTF-8) ── */
static const char *BONGO_UTF8[BC_H] = {
    "\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa2\x80\xe2\xa3\xbf\xe2\xa1\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80",
    "\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa2\x80\xe2\xa3\xbe\xe2\xa3\xbf\xe2\xa1\x87\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa2\x80\xe2\xa3\xbc\xe2\xa1\x87",
    "\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa3\xb8\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa1\x87\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa3\xb4\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa0\x83",
    "\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa2\xa0\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa3\x87\xe2\xa0\x80\xe2\xa0\x80\xe2\xa2\x80\xe2\xa3\xbe\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa0\x80",
    "\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa3\xb4\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa3\xb7\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa1\x9f\xe2\xa0\x80",
    "\xe2\xa0\x80\xe2\xa0\x80\xe2\xa2\xb0\xe2\xa1\xbf\xe2\xa0\x89\xe2\xa0\x80\xe2\xa1\x9c\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa1\xbf\xe2\xa0\xbf\xe2\xa2\xbf\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa0\x83\xe2\xa0\x80",
    "\xe2\xa0\x92\xe2\xa0\x92\xe2\xa0\xb8\xe2\xa3\xbf\xe2\xa3\x84\xe2\xa1\x98\xe2\xa3\x83\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa1\x9f\xe2\xa2\xb0\xe2\xa0\x83\xe2\xa0\x80\xe2\xa2\xb9\xe2\xa3\xbf\xe2\xa1\x87\xe2\xa0\x80",
    "\xe2\xa0\x9a\xe2\xa0\x89\xe2\xa0\x80\xe2\xa0\x88\xe2\xa0\xbb\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa3\xbf\xe2\xa3\xae\xe2\xa3\xa4\xe2\xa3\xa4\xe2\xa3\xbf\xe2\xa1\x9f\xe2\xa0\x81\xe2\xa0\x80",
    "\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x88\xe2\xa0\x99\xe2\xa0\x9b\xe2\xa0\x9b\xe2\xa0\x9b\xe2\xa0\x9b\xe2\xa0\x9b\xe2\xa0\x81\xe2\xa0\x80\xe2\xa0\x92\xe2\xa0\xa4",
    "\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x80\xe2\xa0\x91\xe2\xa0\x80\xe2\xa0\x80",
};

/* ── bongo art: ASCII fallback ── */
static const char *BONGO_ASCII[BC_H] = {
    "    .       .    ",
    "    |\\_---_/|    ",
    "   /   o_o   \\   ",
    "   |    U    |   ",
    "   \\  ._I_.  /   ",
    "    `-_____-'    ",
    "                 ",
    "                 ",
    "                 ",
    "                 "
};

static const char **g_bongo = BONGO_ASCII;
static SCREEN      *g_screen = NULL;
static UiWindows   *g_ctx_wins = NULL;
static AppState    *g_ctx_app  = NULL;

enum {
    VROW_DIV_DAILY_MONTH = -1,
    VROW_DIV_DATE        = -2,
    VROW_DIV_MONTH       = -3,
    VROW_DIV_NOTES       = -4
};

#define SLICE_SINGLE_LINE 0xFFFFU
#define MAX_NOTE_LINES    256
_Static_assert(MAX_LINE <= 65535, "Utf8Span stores 16-bit byte offsets");
#define DETAIL_RESERVE_ROWS 5

/* Compact 8-byte visual row descriptor (zero per-frame heap allocations) */
typedef struct {
    int16_t  kind_or_idx; /* >= 0: index into app->vis[]; < 0: VROW_DIV_* */
    int16_t  sub_idx;     /* divider ref_idx, or wrapped line index (0..N-1) */
    uint16_t byte_off;    /* start byte in item text when expanded */
    uint16_t byte_len;    /* slice byte length, or SLICE_SINGLE_LINE */
} VRow;

#define MAX_VROWS (MAX_VIS * 3 + 16)
static VRow s_vrows[MAX_VROWS];

static int tag_color_pair(const AppState *app, const char *tag) {
    if (!tag || !tag[0] || strcmp(tag, "none") == 0) return C_PEND;
    static const int cols[8] = {
        C_TAG1, C_TAG2, C_TAG3, C_TAG4, C_TAG5, C_TAG6, C_TAG7, C_TAG8
    };
    int explicit = planner_tag_color_get(app, tag);
    if (explicit >= 1 && explicit <= 8) return cols[explicit - 1];

    unsigned h = 0;
    for (const char *p = tag; *p; p++) h = h * 31 + (unsigned char)*p;
    return cols[h % 8];
}

static const char *bongo_mood_text(int pend, int total, int overdue) {
    if (overdue > 0)            return "  nya! overdue tasks waiting! ";
    if (pend == 0 && total > 0) return "  purrfect!! all done~ ";
    if (pend == 0)              return "  add a task nya~ ";
    if (pend == 1)              return "  one more! you got it! ";
    if (pend <= 3)              return "  almost there, meow~ ";
    if (pend <= 7)              return "  *meow meow! productive nya~* ";
    return                             "  !!so many tasks hiss! ";
}

static void init_color_pairs(void) {
    init_pair(C_BORDER,  COLOR_CYAN,    -1);
    init_pair(C_TOPBAR,  COLOR_BLACK,   COLOR_MAGENTA);
    init_pair(C_SEL,     COLOR_BLACK,   COLOR_CYAN);
    init_pair(C_DONE,    COLOR_WHITE,   -1);
    init_pair(C_PEND,    COLOR_YELLOW,  -1);
    init_pair(C_BONGO,   COLOR_MAGENTA, -1);
    init_pair(C_SBAR,    COLOR_BLACK,   COLOR_BLUE);
    init_pair(C_HDR,     COLOR_CYAN,    -1);
    init_pair(C_GREEN,   COLOR_GREEN,   -1);
    init_pair(C_PIN,     COLOR_RED,     -1);
    init_pair(C_TAG1,    COLOR_GREEN,   -1);
    init_pair(C_TAG2,    COLOR_YELLOW,  -1);
    init_pair(C_TAG3,    COLOR_CYAN,    -1);
    init_pair(C_TAG4,    COLOR_MAGENTA, -1);
    init_pair(C_TAG5,    COLOR_RED,     -1);
    init_pair(C_TAG6,    COLOR_BLUE,    -1);
    init_pair(C_TAG7,    COLOR_WHITE,   -1);
    init_pair(C_TAG8,    COLOR_GREEN,   COLOR_BLUE);
    init_pair(C_SEARCH,  COLOR_BLACK,   COLOR_YELLOW);
    init_pair(C_OVERDUE, COLOR_WHITE,   COLOR_RED);
    init_pair(C_TITLE,   COLOR_BLACK,   COLOR_CYAN);
    init_pair(C_TAB_ACT, COLOR_BLACK,   COLOR_CYAN);
    init_pair(C_TAB_IN,  COLOR_BLACK,   COLOR_MAGENTA);
    init_pair(C_CELEB2,  COLOR_BLACK,   COLOR_GREEN);
}

bool ui_init_curses(bool utf8_ok) {
    /* Reject unknown terminals before ncurses allocates a partial screen.
     * initscr() also exits the process on failure, bypassing our cleanup. */
    int status;
    if (setupterm(NULL, STDOUT_FILENO, &status) != OK) return false;
    del_curterm(cur_term);

    g_screen = newterm(NULL, stdout, stdin);
    if (!g_screen) return false;
    if (!has_colors()) {
        endwin();
        delscreen(g_screen);
        g_screen = NULL;
        return false;
    }

    g_bongo = utf8_ok ? BONGO_UTF8 : BONGO_ASCII;
    set_escdelay(25);
    cbreak();
    noecho();
    nonl();
    {
        struct termios tio;
        if (tcgetattr(STDIN_FILENO, &tio) == 0) {
#ifdef _POSIX_VDISABLE
            /* Disable VLNEXT so Ctrl+V (0x16) is delivered immediately on first press */
            tio.c_cc[VLNEXT] = _POSIX_VDISABLE;
#endif
            /* Keep Ctrl+S/Ctrl+Q and Ctrl+C/Ctrl+Z/Ctrl+\ from freezing or
             * killing the full-screen session; the app handles Ctrl+C itself. */
            tio.c_iflag &= ~(IXON | IXOFF);
            tio.c_lflag &= ~ISIG;
            tcsetattr(STDIN_FILENO, TCSANOW, &tio);
            def_prog_mode();
        }
    }
    curs_set(0);
    keypad(stdscr, TRUE);
    /* Enable modifyOtherKeys level 1 (Ctrl+Enter) and Bracketed Paste */
    fputs("\033[>4;1m\033[?2004h", stdout);
    fflush(stdout);
#ifdef NCURSES_VERSION
    define_key("\033[A",         KEY_UP);
    define_key("\033[B",         KEY_DOWN);
    define_key("\033[C",         KEY_RIGHT);
    define_key("\033[D",         KEY_LEFT);
    define_key("\033[H",         KEY_HOME);
    define_key("\033[F",         KEY_END);
    define_key("\033[27;5;13~",  KEY_CTRL_ENTER);
    define_key("\033[13;5u",     KEY_CTRL_ENTER);
    define_key("\033[27;6;13~",  KEY_CTRL_ENTER);
    define_key("\033[13;6u",     KEY_CTRL_ENTER);
    define_key("\033[27;2;13~",  KEY_CTRL_ENTER);
    define_key("\033[13;2u",     KEY_CTRL_ENTER);
    define_key("\033\r",         KEY_CTRL_ENTER);
    define_key("\033\n",         KEY_CTRL_ENTER);
    define_key("\033[27;5;118~", KEY_CTRL_V);
    define_key("\033[118;5u",    KEY_CTRL_V);
    define_key("\033[27;5;86~",  KEY_CTRL_V);
    define_key("\033[86;5u",     KEY_CTRL_V);
    define_key("\033[200~",      KEY_BRACKET_PASTE_START);
    define_key("\033[201~",      KEY_BRACKET_PASTE_END);
#endif
    start_color();
    use_default_colors();
    init_color_pairs();
    werase(stdscr);
    wrefresh(stdscr);
    return true;
}

void ui_shutdown_curses(void) {
    if (!g_screen) return;
    g_ctx_wins = NULL;
    g_ctx_app  = NULL;
    fputs("\033[?2004l\033[>4;0m", stdout);
    fflush(stdout);
    endwin();
    delscreen(g_screen);
    g_screen = NULL;
}

static int run_clipboard_cmd(const char *const argv[], char *out, size_t out_size) {
    if (!argv || !argv[0] || !out || out_size < 2) return -1;

    int pipefd[2];
    if (pipe(pipefd) != 0) return -1;

    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }

    if (pid == 0) {
        close(pipefd[0]);
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > 2) close(devnull);
        }
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[1]);
        signal(SIGPIPE, SIG_DFL);
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }

    close(pipefd[1]);
    int fl = fcntl(pipefd[0], F_GETFL, 0);
    if (fl >= 0) fcntl(pipefd[0], F_SETFL, fl | O_NONBLOCK);

    size_t total = 0;
    bool filled = false;
    int elapsed_ms = 0;
    const int max_ms = 500;

    while (elapsed_ms < max_ms) {
        struct pollfd pfd = { .fd = pipefd[0], .events = POLLIN, .revents = 0 };
        int pr = poll(&pfd, 1, 50);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pr == 0) {
            elapsed_ms += 50;
            continue;
        }
        if (pfd.revents & POLLIN) {
            ssize_t nr = read(pipefd[0], out + total, out_size - 1 - total);
            if (nr > 0) {
                total += (size_t)nr;
                if (total >= out_size - 1) {
                    filled = true;
                    break;
                }
            } else if (nr == 0) {
                break;
            } else if (errno != EAGAIN && errno != EINTR) {
                break;
            }
        } else if (pfd.revents & (POLLHUP | POLLERR | POLLNVAL)) {
            break;
        }
    }
    close(pipefd[0]);
    out[total] = '\0';

    int status = 0;
    pid_t wp = 0;
    for (int wait_try = 0; wait_try < 10; wait_try++) {
        wp = waitpid(pid, &status, WNOHANG);
        if (wp == pid || wp < 0) break;
        struct pollfd dummy = { .fd = -1, .events = 0, .revents = 0 };
        poll(&dummy, 0, 10);
    }
    if (wp == 0) {
        kill(pid, SIGKILL);
        waitpid(pid, &status, 0);
        if (total == 0) return -1;
    }

    if (filled && total > 0) return (int)total;
    if (wp == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        return (int)total;
    }
    return -1;
}

int ui_read_clipboard(char *out, size_t out_size) {
    if (!out || out_size < 2) return 0;
    out[0] = '\0';

    static const char *const cmd_wl_text[] = { "wl-paste", "--no-newline", "--type", "text", NULL };
    static const char *const cmd_wl_any[]  = { "wl-paste", "--no-newline", NULL };
    static const char *const cmd_xclip[]   = { "xclip", "-selection", "clipboard", "-o", NULL };
    static const char *const cmd_xsel[]    = { "xsel", "--clipboard", "--output", NULL };
    static const char *const cmd_pbpaste[] = { "pbpaste", NULL };

    const char *wl = getenv("WAYLAND_DISPLAY");
    int n = -1;
    if (wl && wl[0]) {
        n = run_clipboard_cmd(cmd_wl_text, out, out_size);
        if (n < 0) n = run_clipboard_cmd(cmd_wl_any, out, out_size);
        if (n >= 0) return n;
    }

    const char *disp = getenv("DISPLAY");
    if (disp && disp[0]) {
        n = run_clipboard_cmd(cmd_xclip, out, out_size);
        if (n >= 0) return n;
        n = run_clipboard_cmd(cmd_xsel, out, out_size);
        if (n >= 0) return n;
    }

    if (!wl || !wl[0]) {
        n = run_clipboard_cmd(cmd_wl_text, out, out_size);
        if (n >= 0) return n;
    }
    n = run_clipboard_cmd(cmd_pbpaste, out, out_size);
    return (n > 0) ? n : 0;
}

int ui_read_bracketed_paste(WINDOW *win, char *out, size_t out_size) {
    if (!win || !out || out_size < 2) return 0;
    out[0] = '\0';

    size_t total = 0;
    wtimeout(win, 80);
    while (1) {
        wint_t wch = 0;
        int rc = wget_wch(win, &wch);
        if (rc == ERR) break;
        if (rc == KEY_CODE_YES) {
            if (wch == KEY_BRACKET_PASTE_END) break;
            if ((wch == KEY_ENTER || wch == KEY_CTRL_ENTER) && total + 1 < out_size) {
                out[total++] = '\n';
            }
            continue;
        }
        if (rc == OK && wch != 0) {
            mbstate_t st;
            memset(&st, 0, sizeof(st));
            char mb[MB_LEN_MAX];
            size_t nb = wcrtomb(mb, (wchar_t)wch, &st);
            if (nb != (size_t)-1 && nb > 0 && total + nb < out_size) {
                memcpy(out + total, mb, nb);
                total += nb;
            }
        }
    }
    wtimeout(win, -1);
    out[total] = '\0';
    return (int)total;
}

void ui_set_context(UiWindows *w, AppState *app) {
    g_ctx_wins = w;
    g_ctx_app  = app;
}

Layout ui_detect_layout(int rows, int cols) {
    if (rows < MIN_ROWS || cols < MIN_COLS_COMPACT) return LAYOUT_TOOSMALL;
    if (cols < MIN_COLS_FULL)                       return LAYOUT_COMPACT;
    return LAYOUT_FULL;
}

int ui_left_pane_width(int cols) {
    int lw = cols * 58 / 100;
    if (lw < 24) lw = 24;
    return lw;
}

void ui_free_windows(UiWindows *w) {
    if (w->top)  { delwin(w->top);  w->top  = NULL; }
    if (w->left) { delwin(w->left); w->left = NULL; }
    if (w->rite) { delwin(w->rite); w->rite = NULL; }
    if (w->sbar) { delwin(w->sbar); w->sbar = NULL; }
    if (w->cel)  { delwin(w->cel);  w->cel  = NULL; }
}

bool ui_alloc_windows(UiWindows *w, int rows, int cols, Layout layout) {
    ui_free_windows(w);
    int ch = rows - 2;
    if (ch < 1) ch = 1;
    int lw = ui_left_pane_width(cols);
    int rw = cols - lw;

    w->top  = newwin(1,  cols, 0,        0);
    w->sbar = newwin(1,  cols, rows - 1, 0);
    w->left = newwin(ch, layout == LAYOUT_FULL ? lw : cols, 1, 0);
    if (layout == LAYOUT_FULL) w->rite = newwin(ch, rw, 1, lw);
    if (!w->top || !w->sbar || !w->left || (layout == LAYOUT_FULL && !w->rite)) {
        ui_free_windows(w);
        return false;
    }
    return true;
}

void ui_draw_toosmall(int rows, int cols) {
    werase(stdscr);
    attron(COLOR_PAIR(C_TOPBAR) | A_BOLD);
    for (int r = 0; r < rows; r++) mvhline(r, 0, ' ', cols);

    static const char *message[] = {
        "=^..^=",
        "terminal too small~",
        "please resize and bring me some coffee nya!"
    };
    int n = 3;
    int sy = rows / 2 - n / 2;
    if (sy < 0) sy = 0;
    for (int i = 0; i < n && sy + i < rows; i++) {
        int slen = (int)strlen(message[i]);
        int sx = (cols - slen) / 2;
        if (sx < 0) sx = 0;
        mvprintw(sy + i, sx, "%s", message[i]);
    }
    attroff(COLOR_PAIR(C_TOPBAR) | A_BOLD);
    refresh();
    werase(stdscr);
}

static void ui_draw_top_bar(WINDOW *w, int cols, const AppState *app) {
    if (!w) return;
    werase(w);
    wattron(w, COLOR_PAIR(C_TOPBAR) | A_BOLD);
    mvwprintw(w, 0, 0, "%*s", cols, "");
    mvwprintw(w, 0, 1, " =^..^= meowdo ");

    int cx = 17;
    static const char *tab_names[VIEW_COUNT] = {
        "1:Daily", "2:Days", "3:Month", "4:Todos", "5:Rules"
    };
    if (cols >= 74) {
        for (int v = 0; v < VIEW_COUNT; v++) {
            bool active = ((int)app->view == v);
            int attr = active ? (COLOR_PAIR(C_TAB_ACT) | A_BOLD)
                              : (COLOR_PAIR(C_TAB_IN));
            wattron(w, attr);
            mvwprintw(w, 0, cx, " %s ", tab_names[v]);
            wattroff(w, attr);
            cx += (int)strlen(tab_names[v]) + 3;
        }
        wattron(w, COLOR_PAIR(C_TOPBAR) | A_BOLD);
    }

    if (app->filter_tag[0] && cx + 10 < cols) {
        wattron(w, COLOR_PAIR(C_SEARCH) | A_BOLD);
        mvwprintw(w, 0, cx, " #%s ", app->filter_tag);
        cx += (int)strlen(app->filter_tag) + 4;
        wattron(w, COLOR_PAIR(C_TOPBAR) | A_BOLD);
    }
    if (app->search[0] && cx + 10 < cols) {
        wattron(w, COLOR_PAIR(C_SEARCH) | A_BOLD);
        mvwprintw(w, 0, cx, " /%s/ ", app->search);
        wattron(w, COLOR_PAIR(C_TOPBAR) | A_BOLD);
    }

    time_t now = time(NULL);
    struct tm tb;
    struct tm *tm = localtime_r(&now, &tb);
    if (tm && cols > 36) {
        char ts[32];
        strftime(ts, sizeof(ts), "%H:%M  %a %d %b", tm);
        int tx = cols - (int)strlen(ts) - 2;
        if (tx > cx) mvwprintw(w, 0, tx, "%s", ts);
    }
    wattroff(w, COLOR_PAIR(C_TOPBAR) | A_BOLD);
    wnoutrefresh(w);
}

static void ui_draw_status_bar(WINDOW *w, int cols, const AppState *app) {
    if (!w) return;
    werase(w);
    wattron(w, COLOR_PAIR(C_SBAR) | A_BOLD);
    mvwprintw(w, 0, 0, "%*s", cols, "");

    if (cols > 104) {
        mvwprintw(w, 0, 1,
                  " h/l:tab  c:cal  n:new  e:edit  z/Z:notes/expand  Spc:done  p:pin  t:tag  d:del  /:find/date  ?:help  q:quit");
    } else if (cols > 68) {
        mvwprintw(w, 0, 1,
                  " h/l:tab  c:cal  n:new  e:edit  z/Z:notes  Spc:done  d:del  ?:help  q:quit");
    } else {
        mvwprintw(w, 0, 1, " h/l c n e z/Z Spc d ? q");
    }

    if (app->smsg[0] && app->smsg_ttl > 0) {
        int slen = (int)strlen(app->smsg);
        if (cols - slen - 2 > 2) {
            wattron(w, COLOR_PAIR(C_GREEN) | A_BOLD);
            mvwprintw(w, 0, cols - slen - 2, "%s", app->smsg);
            wattroff(w, COLOR_PAIR(C_GREEN) | A_BOLD);
        }
    }
    wattroff(w, COLOR_PAIR(C_SBAR) | A_BOLD);
    wnoutrefresh(w);
}

static void ui_draw_progress_bar(WINDOW *w, int y, int x, int width,
                                 int done, int total) {
    if (!w || total <= 0 || width < 4) return;
    int filled = (width * done) / total;
    int pct = (done * 100) / total;

    wattron(w, COLOR_PAIR(C_GREEN) | A_BOLD);
    mvwprintw(w, y, x, "[");
    for (int i = 0; i < width; i++) {
        if (i < filled) {
            wattron(w, COLOR_PAIR(C_GREEN) | A_BOLD);
            waddch(w, '#');
        } else {
            wattron(w, COLOR_PAIR(C_DONE) | A_DIM);
            waddch(w, '-');
        }
    }
    wattron(w, COLOR_PAIR(C_GREEN) | A_BOLD);
    wprintw(w, "] %d%%  %d/%d", pct, done, total);
    wattroff(w, COLOR_PAIR(C_GREEN) | A_BOLD | A_DIM);
}

static void ui_format_pane_title(const AppState *app, char *buf, size_t size) {
    Date today = date_today();
    switch (app->view) {
    case VIEW_DAILY: {
        char pretty[40];
        date_format_pretty(today, pretty, sizeof(pretty));
        snprintf(buf, size, "[ DAILY GOALS: %s ]", pretty);
        break;
    }
    case VIEW_DAYS:
        snprintf(buf, size, "[ SCHEDULE BY DAYS (/:jump to date) ]");
        break;
    case VIEW_MONTHLY:
        snprintf(buf, size, "[ MONTHLY GOALS ]");
        break;
    case VIEW_GENERAL:
        snprintf(buf, size, "[ GENERAL TODOS ]");
        break;
    case VIEW_RULES:
        snprintf(buf, size, "[ RECURRING RULES ]");
        break;
    default:
        snprintf(buf, size, "[ MEOWDO ]");
        break;
    }
}

/* Compute exact horizontal column where an item's text begins */
static int calc_item_text_x(const AppState *app, const VisItem *vi, int lw) {
    int tx = 2;
    bool is_note = planner_vis_is_note(app, vi);
    const char *tag = planner_vis_tag(app, vi);

    if (vi->kind == VIS_RULE) {
        tx += 7;
        if (lw > tx + 16) tx += 12;
    } else if (is_note) {
        tx += 6;
        if (app->view == VIEW_DAYS && lw > tx + 16) {
            char sd[16];
            date_format_short(vi->date, sd, sizeof(sd));
            tx += (int)strlen(sd) + 3;
        } else if (app->view == VIEW_MONTHLY && lw > tx + 16) {
            tx += 9;
        }
    } else {
        tx += 6;
        if (planner_vis_overdue(app, vi) && vi->kind == VIS_DATED && lw > tx + 14) {
            char od[16];
            date_format_short(app->dated[vi->index].origin_date, od, sizeof(od));
            tx += (int)strlen(od) + 2;
        }
    }

    if (tag[0] && strcmp(tag, "none") != 0 && lw > tx + 14) {
        tx += 8;
    }
    return tx;
}

static int build_visual_rows(const AppState *app, int lw, VRow *out, int max_out,
                             int *sel_first_out, int *sel_last_out) {
    int n = 0;
    int sel_first = 0, sel_last = 0;
    bool grouped_notes = (app->view == VIEW_DAYS ||
                          app->view == VIEW_MONTHLY);

    for (int i = 0; i < app->vis_count && n < max_out; i++) {
        const VisItem *vi = &app->vis[i];
        bool is_note = planner_vis_is_note(app, vi);
        bool prev_note = (i > 0) ? planner_vis_is_note(app, &app->vis[i - 1]) : false;

        bool first_month = (app->view == VIEW_DAILY) && vi->is_month_extra &&
                           (i == 0 || !app->vis[i - 1].is_month_extra);
        bool new_day = (app->view == VIEW_DAYS) &&
                       ((i == 0) || !date_eq(vi->date, app->vis[i - 1].date));
        bool new_mo = (app->view == VIEW_MONTHLY) &&
                      ((i == 0) ||
                       vi->date.year != app->vis[i - 1].date.year ||
                       vi->date.month != app->vis[i - 1].date.month);

        if (first_month && n < max_out - 1) {
            out[n].kind_or_idx = VROW_DIV_DAILY_MONTH;
            out[n].sub_idx     = (int16_t)i;
            out[n].byte_off    = 0;
            out[n].byte_len    = 0;
            n++;
        } else if (new_day && n < max_out - 1) {
            out[n].kind_or_idx = VROW_DIV_DATE;
            out[n].sub_idx     = (int16_t)i;
            out[n].byte_off    = 0;
            out[n].byte_len    = 0;
            n++;
        } else if (new_mo && n < max_out - 1) {
            out[n].kind_or_idx = VROW_DIV_MONTH;
            out[n].sub_idx     = (int16_t)i;
            out[n].byte_off    = 0;
            out[n].byte_len    = 0;
            n++;
        } else if (is_note && !grouped_notes && !prev_note && n < max_out - 1) {
            out[n].kind_or_idx = VROW_DIV_NOTES;
            out[n].sub_idx     = (int16_t)i;
            out[n].byte_off    = 0;
            out[n].byte_len    = 0;
            n++;
        }

        if (is_note && app->expand_notes[app->view]) {
            int tx = calc_item_text_x(app, vi, lw);
            int avail = lw - tx - 2;
            if (avail < 1) avail = 1;

            Utf8Span spans[MAX_NOTE_LINES];
            int nspans = utf8_wrap_spans(planner_vis_text(app, vi),
                                         avail, spans, MAX_NOTE_LINES);
            if (i == app->sel) sel_first = n;
            for (int ln = 0; ln < nspans && n < max_out; ln++) {
                out[n].kind_or_idx = (int16_t)i;
                out[n].sub_idx     = (int16_t)ln;
                out[n].byte_off    = spans[ln].start;
                out[n].byte_len    = spans[ln].len;
                if (i == app->sel) sel_last = n;
                n++;
            }
        } else {
            if (i == app->sel) { sel_first = n; sel_last = n; }
            out[n].kind_or_idx = (int16_t)i;
            out[n].sub_idx     = 0;
            out[n].byte_off    = 0;
            out[n].byte_len    = SLICE_SINGLE_LINE;
            n++;
        }
    }

    if (sel_first_out) *sel_first_out = sel_first;
    if (sel_last_out)  *sel_last_out  = sel_last;
    return n;
}

static void format_divider_label(const AppState *app, const VRow *vr,
                                 char *buf, size_t size) {
    Date today = date_today();
    if (vr->kind_or_idx == VROW_DIV_NOTES) {
        snprintf(buf, size, "NOTES (z:hide  Z:%s)",
                 app->expand_notes[app->view] ? "collapse" : "expand");
        return;
    }

    Date d = app->vis[vr->sub_idx].date;
    if (vr->kind_or_idx == VROW_DIV_DAILY_MONTH) {
        snprintf(buf, size, "MONTHLY GOALS (%s %04d)",
                 date_month_short(today.month), today.year);
    } else if (vr->kind_or_idx == VROW_DIV_DATE) {
        char pretty[40];
        date_format_pretty(d, pretty, sizeof(pretty));
        if (date_eq(d, today)) snprintf(buf, size, "%s - TODAY", pretty);
        else                   snprintf(buf, size, "%s", pretty);
    } else {
        snprintf(buf, size, "%s %04d", date_month_name(d.month), d.year);
    }
}

static void ui_draw_divider_row(WINDOW *w, int row, int lw, const char *label,
                                bool is_notes, bool is_week_boundary) {
    int line_cp = is_notes ? C_BONGO : (is_week_boundary ? C_PIN : C_BORDER);
    wattrset(w, A_NORMAL);
    mvwprintw(w, row, 1, "%*s", lw - 2, "");
    wattron(w, COLOR_PAIR(line_cp) | (is_week_boundary ? A_BOLD : A_DIM));
    mvwhline(w, row, 2, ACS_HLINE, lw - 4);
    wattroff(w, COLOR_PAIR(line_cp) | (is_week_boundary ? A_BOLD : A_DIM));

    if (label && label[0] && lw > 12) {
        int cp = is_notes ? C_BONGO : (is_week_boundary ? C_PIN : C_HDR);
        wattron(w, COLOR_PAIR(cp) | A_BOLD);
        mvwprintw(w, row, 4, " %.*s ", lw - 10, label);
        wattroff(w, COLOR_PAIR(cp) | A_BOLD);
    }
}

static void ui_draw_task_row(WINDOW *w, int row, int lw,
                             const AppState *app, const VRow *vr) {
    int vi_idx = vr->kind_or_idx;
    const VisItem *vi = &app->vis[vi_idx];
    bool is_sel     = (vi_idx == app->sel);
    bool is_note    = planner_vis_is_note(app, vi);
    bool done       = planner_vis_done(app, vi);
    bool pinned     = planner_vis_pinned(app, vi);
    bool overdue    = planner_vis_overdue(app, vi);
    const char *tag = planner_vis_tag(app, vi);
    const char *txt = planner_vis_text(app, vi);

    wattrset(w, A_NORMAL);
    mvwprintw(w, row, 1, "%*s", lw - 2, "");
    if (is_sel) {
        wattron(w, COLOR_PAIR(C_SEL) | A_BOLD);
        mvwprintw(w, row, 1, "%*s", lw - 2, "");
    }

    int tx = 2;
    if (vr->sub_idx > 0) {
        /* Wrapped continuation line of an expanded note: indent cleanly to text column */
        tx = calc_item_text_x(app, vi, lw);
    } else if (vi->kind == VIS_RULE) {
        const RecurrenceRule *r = &app->rules[vi->index];
        int cattr = is_sel ? (COLOR_PAIR(C_SEL) | A_BOLD)
                           : (r->enabled ? (COLOR_PAIR(C_GREEN) | A_BOLD)
                                         : (COLOR_PAIR(C_DONE) | A_DIM));
        wattron(w, cattr);
        mvwprintw(w, row, tx, "%c[%s]", r->pinned ? '*' : ' ', r->enabled ? "ON " : "OFF");
        wattroff(w, cattr);
        tx += 7;

        char badges[16];
        planner_format_rule_badges(r, badges, sizeof(badges));
        if (lw > tx + 8) {
            int battr = is_sel ? (COLOR_PAIR(C_SEL) | A_BOLD)
                               : (COLOR_PAIR(C_PIN) | A_BOLD);
            wattron(w, battr);
            mvwprintw(w, row, tx, "%-6.6s", badges);
            wattroff(w, battr);
            tx += 7;

            if (lw > tx + 13) {
                char sched[64];
                planner_format_rule_sched(r, sched, sizeof(sched));
                char *paren = strstr(sched, " (");
                if (paren) *paren = '\0';
                int sattr = is_sel ? (COLOR_PAIR(C_SEL) | A_BOLD)
                                   : (COLOR_PAIR(r->is_note ? C_BONGO : C_HDR) | A_BOLD);
                wattron(w, sattr);
                mvwprintw(w, row, tx, "%-11.11s ", sched);
                wattroff(w, sattr);
                tx += 12;
            }
        }
    } else if (is_note) {
        int nattr = is_sel ? (COLOR_PAIR(C_SEL) | A_BOLD)
                           : (COLOR_PAIR(C_BONGO) | A_BOLD);
        wattron(w, nattr);
        mvwprintw(w, row, tx, "%c [-]", pinned ? '*' : ' ');
        wattroff(w, nattr);
        tx += 6;

        if (app->view == VIEW_DAYS && lw > tx + 16) {
            char sd[16];
            date_format_short(vi->date, sd, sizeof(sd));
            int battr = is_sel ? (COLOR_PAIR(C_SEL) | A_BOLD) : (COLOR_PAIR(C_HDR) | A_BOLD);
            wattron(w, battr);
            mvwprintw(w, row, tx, "[%s]", sd);
            wattroff(w, battr);
            tx += (int)strlen(sd) + 3;
        } else if (app->view == VIEW_MONTHLY && lw > tx + 16) {
            int battr = is_sel ? (COLOR_PAIR(C_SEL) | A_BOLD) : (COLOR_PAIR(C_HDR) | A_BOLD);
            wattron(w, battr);
            mvwprintw(w, row, tx, "[%s %02d]", date_month_short(vi->date.month),
                      vi->date.year % 100);
            wattroff(w, battr);
            tx += 9;
        }
    } else {
        char lead = ' ';
        if (overdue)                                    lead = '!';
        else if (pinned && !done)                       lead = '*';
        else if (vi->kind == VIS_VIRTUAL_DATED ||
                 vi->kind == VIS_VIRTUAL_MONTHLY)       lead = '~';

        char box_ch = done ? 'x' : ' ';
        int cattr;
        if (is_sel)       cattr = COLOR_PAIR(C_SEL) | A_BOLD;
        else if (done)    cattr = COLOR_PAIR(C_DONE) | A_DIM;
        else if (overdue) cattr = COLOR_PAIR(C_PIN) | A_BOLD;
        else if (pinned)  cattr = COLOR_PAIR(C_PIN) | A_BOLD;
        else              cattr = COLOR_PAIR(C_PEND) | A_BOLD;

        wattron(w, cattr);
        mvwprintw(w, row, tx, "%c [%c]", lead, box_ch);
        wattroff(w, cattr);
        tx += 6;

        if (overdue && vi->kind == VIS_DATED && lw > tx + 14) {
            char od[16];
            date_format_short(app->dated[vi->index].origin_date, od, sizeof(od));
            int battr = is_sel ? (COLOR_PAIR(C_SEL) | A_BOLD)
                               : (COLOR_PAIR(C_OVERDUE) | A_BOLD);
            wattron(w, battr);
            mvwprintw(w, row, tx, "!%s", od);
            wattroff(w, battr);
            tx += (int)strlen(od) + 2;
        }
    }

    if (vr->sub_idx == 0 && tag[0] && strcmp(tag, "none") != 0 && lw > tx + 14) {
        int tc = tag_color_pair(app, tag);
        int tattr = is_sel ? (COLOR_PAIR(C_SEL) | A_BOLD) : (COLOR_PAIR(tc) | A_BOLD);
        wattron(w, tattr);
        mvwprintw(w, row, tx, "#%-6.6s ", tag);
        wattroff(w, tattr);
        tx += 8;
    }

    int avail = lw - tx - 2;
    if (avail < 1) avail = 1;

    int txt_attr;
    if (is_sel)        txt_attr = COLOR_PAIR(C_SEL) | A_BOLD;
    else if (is_note)  txt_attr = COLOR_PAIR(C_BONGO);
    else if (done)     txt_attr = COLOR_PAIR(C_DONE) | A_DIM;
    else if (overdue)  txt_attr = COLOR_PAIR(C_PIN) | A_BOLD;
    else if (pinned)   txt_attr = COLOR_PAIR(C_PIN);
    else               txt_attr = COLOR_PAIR(C_PEND);

    char clipped[MAX_LINE];
    int w_used = 0;
    if (vr->byte_len == SLICE_SINGLE_LINE) {
        w_used = utf8_trunc_to_width(txt, clipped, sizeof(clipped), avail);
    } else {
        size_t copy_n = vr->byte_len;
        if (copy_n >= sizeof(clipped)) copy_n = sizeof(clipped) - 1;
        memcpy(clipped, txt + vr->byte_off, copy_n);
        clipped[copy_n] = '\0';
        w_used = utf8_display_width(clipped);
    }

    wattron(w, txt_attr);
    mvwaddstr(w, row, tx, clipped);
    for (int p = w_used; p < avail; p++) waddch(w, ' ');
    wattroff(w, txt_attr);
    wattrset(w, A_NORMAL);
}

static void ui_draw_left_pane(WINDOW *w, int h, int lw, AppState *app) {
    if (!w) return;
    werase(w);
    wattron(w, COLOR_PAIR(C_BORDER) | A_BOLD);
    box(w, 0, 0);
    wattroff(w, COLOR_PAIR(C_BORDER) | A_BOLD);

    char title[80];
    ui_format_pane_title(app, title, sizeof(title));
    wattron(w, COLOR_PAIR(C_HDR) | A_BOLD);
    mvwprintw(w, 0, 2, "%.*s", lw - 14, title);
    wattroff(w, COLOR_PAIR(C_HDR) | A_BOLD);

    char right_badge[36];
    if (app->stat_overdue > 0) {
        snprintf(right_badge, sizeof(right_badge), " %d left (%d!) ",
                 app->stat_pend, app->stat_overdue);
    } else {
        snprintf(right_badge, sizeof(right_badge), " %d left ", app->stat_pend);
    }
    int rlen = (int)strlen(right_badge);
    if (lw > rlen + (int)strlen(title) + 4) {
        int bcol = app->stat_overdue > 0 ? C_OVERDUE : C_PIN;
        wattron(w, COLOR_PAIR(bcol) | A_BOLD);
        mvwprintw(w, 0, lw - rlen - 2, "%s", right_badge);
        wattroff(w, COLOR_PAIR(bcol) | A_BOLD);
    }

    int pbw = lw - 22;
    if (pbw >= 4 && app->stat_total > 0) {
        ui_draw_progress_bar(w, 1, 2, pbw, app->stat_done, app->stat_total);
    } else if (lw > 24) {
        wattron(w, A_DIM);
        mvwprintw(w, 1, 2, "No tasks in this view yet~");
        wattroff(w, A_DIM);
    }

    if (lw > 32) {
        wattron(w, A_DIM);
        if (app->view == VIEW_RULES) {
            mvwprintw(w, 2, 2, " [st] schedule    #tag    recurring task/note");
        } else {
            mvwprintw(w, 2, 2, "  [/] #tag    item   (c:cal  n:new  e:edit  z/Z:notes)");
        }
        wattroff(w, A_DIM);
    }

    wattron(w, COLOR_PAIR(C_BORDER) | A_DIM);
    mvwhline(w, 3, 1, ACS_HLINE, lw - 2);
    wattroff(w, COLOR_PAIR(C_BORDER) | A_DIM);

    wattron(w, COLOR_PAIR(C_BONGO));
    if (app->hidden_note_count > 0) {
        mvwprintw(w, 4, 2, "%.*s (%d note%s hidden - z:show, Z:expand)",
                  lw - 42,
                  (app->view == VIEW_DAYS) ? "j/k, PgUp/PgDn:scroll  /:jump date"
                                           : "h/l:tabs  n:new  e:edit",
                  app->hidden_note_count,
                  app->hidden_note_count == 1 ? "" : "s");
    } else if (app->view == VIEW_DAILY) {
        mvwprintw(w, 4, 2, "%.*s", lw - 4,
                  "Today's list  (h/l:tabs  c:calendar  n:new  z:hide  Z:expand/collapse)");
    } else if (app->view == VIEW_DAYS) {
        mvwprintw(w, 4, 2, "%.*s", lw - 4,
                  "Schedule by days: j/k, PgUp/PgDn, /:jump date, Spc:done ahead, z/Z:notes");
    } else if (app->view == VIEW_MONTHLY) {
        mvwprintw(w, 4, 2, "%.*s", lw - 4,
                  "Monthly goals: j/k, PgUp/PgDn, Spc:complete ahead, z/Z:notes");
    } else if (app->view == VIEW_GENERAL) {
        mvwprintw(w, 4, 2, "%.*s", lw - 4,
                  "Undated todos & notes  (n:new  e:edit  p:pin  t:tag  z/Z:notes)");
    } else {
        mvwprintw(w, 4, 2, "%.*s", lw - 4,
                  "n:new rule  e:edit text & schedule  Spc:ON/OFF  z/Z:notes");
    }
    wattroff(w, COLOR_PAIR(C_BONGO));

    int area = h - LIST_Y0 - 1;
    if (area < 1) area = 1;

    if (app->vis_count == 0) {
        wattron(w, COLOR_PAIR(C_BONGO) | A_DIM);
        int ey = h / 2;
        if (app->search[0] || app->filter_tag[0]) {
            mvwprintw(w, ey, 3, "  no matches~ press Esc to clear filters");
        } else if (app->hidden_note_count > 0) {
            mvwprintw(w, ey, 3, "  no tasks here (%d note%s hidden — press z or Z to show)",
                      app->hidden_note_count, app->hidden_note_count == 1 ? "" : "s");
        } else {
            mvwprintw(w, ey,     3, "  nothing here yet! press n to add (or c for calendar) :3");
            mvwprintw(w, ey + 1, 3, "  use h/l or Left/Right arrows to switch tabs~");
        }
        wattroff(w, COLOR_PAIR(C_BONGO) | A_DIM);
        wnoutrefresh(w);
        return;
    }

    int sel_first = 0, sel_last = 0;
    int vrow_count = build_visual_rows(app, lw, s_vrows, MAX_VROWS, &sel_first, &sel_last);

    int want_top = sel_first;
    if (sel_first > 0 && s_vrows[sel_first - 1].kind_or_idx < 0) {
        want_top = sel_first - 1;
    }
    if (sel_last >= app->list_top + area) {
        app->list_top = sel_last - area + 1;
    }
    if (want_top < app->list_top) {
        app->list_top = want_top;
    }
    if (app->list_top < 0) app->list_top = 0;

    if (app->list_top > 0) {
        wattron(w, COLOR_PAIR(C_SEARCH) | A_BOLD);
        mvwprintw(w, LIST_Y0 - 1, lw - 5, "(^)");
        wattroff(w, COLOR_PAIR(C_SEARCH) | A_BOLD);
    }
    if (app->list_top + area < vrow_count) {
        wattron(w, COLOR_PAIR(C_SEARCH) | A_BOLD);
        mvwprintw(w, h - 1, lw - 5, "(v)");
        wattroff(w, COLOR_PAIR(C_SEARCH) | A_BOLD);
    }

    for (int i = 0; i < area; i++) {
        int vr = app->list_top + i;
        int row = LIST_Y0 + i;
        if (vr >= vrow_count) {
            mvwprintw(w, row, 1, "%*s", lw - 2, "");
            continue;
        }
        if (s_vrows[vr].kind_or_idx < 0) {
            char label[64];
            format_divider_label(app, &s_vrows[vr], label, sizeof(label));
            bool week_boundary = false;
            if (s_vrows[vr].kind_or_idx == VROW_DIV_DATE) {
                Date d = app->vis[s_vrows[vr].sub_idx].date;
                week_boundary = (date_weekday(d) == 0);
            }
            ui_draw_divider_row(w, row, lw, label,
                                s_vrows[vr].kind_or_idx == VROW_DIV_NOTES,
                                week_boundary);
        } else {
            ui_draw_task_row(w, row, lw, app, &s_vrows[vr]);
        }
    }

    wnoutrefresh(w);
}

static int ui_draw_selected_detail(WINDOW *w, int ty, int h, int ca,
                                   const AppState *app) {
    if (app->vis_count <= 0 || app->sel >= app->vis_count || ty >= h - 3) return ty;

    const VisItem *vi = &app->vis[app->sel];
    bool is_note = planner_vis_is_note(app, vi);

    wattron(w, COLOR_PAIR(C_BORDER) | A_DIM);
    mvwhline(w, ty++, 2, ACS_HLINE, ca);
    wattroff(w, COLOR_PAIR(C_BORDER) | A_DIM);

    wattron(w, COLOR_PAIR(is_note ? C_BONGO : C_HDR) | A_BOLD);
    mvwprintw(w, ty++, 2, is_note ? "[ SELECTED NOTE ]" : "[ SELECTED ]");
    wattroff(w, COLOR_PAIR(is_note ? C_BONGO : C_HDR) | A_BOLD);

    const char *src = planner_vis_text(app, vi);
    int limit = ca - 2;
    if (limit < 4) limit = 4;

    Utf8Span spans[MAX_NOTE_LINES];
    int nspans = utf8_wrap_spans(src, limit, spans, MAX_NOTE_LINES);
    int slen = (int)strlen(src);
    int drawn = 0;
    for (int i = 0; i < nspans && ty < h - 3; i++, drawn++) {
        int off = (int)spans[i].start;
        int n = (int)spans[i].len;
        if (off < 0 || off > slen) continue;
        if (n > slen - off) n = slen - off;

        wattron(w, COLOR_PAIR(is_note ? C_BONGO : C_PEND) | A_BOLD);
        mvwprintw(w, ty++, 3, "%.*s", n, src + off);
        wattroff(w, COLOR_PAIR(is_note ? C_BONGO : C_PEND) | A_BOLD);
    }

    bool clipped = (drawn < nspans);
    if (!clipped && nspans > 0) {
        int end = (int)spans[nspans - 1].start + spans[nspans - 1].len;
        clipped = (end < slen);
    }

    if (clipped && ty < h - 2) {
        wattron(w, A_DIM);
        mvwprintw(w, ty++, 3, "%.*s", ca - 2, "... Enter: read all");
        wattroff(w, A_DIM);
        return ty;
    }

    if (vi->kind == VIS_DATED && ty < h - 2) {
        const DatedTask *t = &app->dated[vi->index];
        if (t->carried_over && !t->done && !t->is_note) {
            char obuf[24];
            date_format_pretty(t->origin_date, obuf, sizeof(obuf));
            wattron(w, COLOR_PAIR(C_PIN) | A_BOLD);
            mvwprintw(w, ty++, 3, "! Carried from %.*s", ca - 18, obuf);
            wattroff(w, COLOR_PAIR(C_PIN) | A_BOLD);
        } else if (t->done && date_cmp(t->scheduled_date, date_today()) > 0) {
            wattron(w, COLOR_PAIR(C_GREEN) | A_BOLD);
            mvwprintw(w, ty++, 3, "v Completed in advance!");
            wattroff(w, COLOR_PAIR(C_GREEN) | A_BOLD);
        }
    } else if (vi->kind == VIS_RULE && ty < h - 2) {
        char sbuf[64];
        planner_format_rule_sched(&app->rules[vi->index], sbuf, sizeof(sbuf));
        wattron(w, COLOR_PAIR(C_GREEN));
        mvwprintw(w, ty++, 3, "Schedule: %s%s", sbuf,
                  app->rules[vi->index].is_note ? " (Note)" : "");
        wattroff(w, COLOR_PAIR(C_GREEN));

        char ebuf[32];
        planner_format_rule_end(&app->rules[vi->index], ebuf, sizeof(ebuf));
        if (ebuf[0] && ty < h - 2) {
            const char *edisp = strncmp(ebuf, "until ", 6) == 0 ? ebuf + 6 : ebuf;
            wattron(w, COLOR_PAIR(C_PIN) | A_BOLD);
            mvwprintw(w, ty++, 3, "Ends: %.*s", ca - 9, edisp);
            wattroff(w, COLOR_PAIR(C_PIN) | A_BOLD);
        }
    }
    return ty;
}

static void ui_draw_right_pane(WINDOW *w, int h, int rw, const AppState *app) {
    if (!w) return;
    werase(w);
    wattron(w, COLOR_PAIR(C_BORDER) | A_DIM);
    box(w, 0, 0);
    wattroff(w, COLOR_PAIR(C_BORDER) | A_DIM);

    int ww = getmaxx(w);
    int bx = ww - 20;
    bool has_cat = (bx >= 1 && rw >= 22);
    if (has_cat) {
        wattron(w, COLOR_PAIR(C_BONGO) | A_BOLD);
        for (int i = 0; i < BC_H && i + 1 < h - 2; i++) {
            mvwprintw(w, i + 1, bx, "%s", g_bongo[i]);
        }
        wattroff(w, COLOR_PAIR(C_BONGO) | A_BOLD);
    }

    int ca = has_cat ? bx - 3 : ww - 4;
    if (ca < 6) {
        wnoutrefresh(w);
        return;
    }

    wattron(w, COLOR_PAIR(C_HDR) | A_BOLD);
    mvwprintw(w, 0, 2, "[ MEOWDO ]");
    wattroff(w, COLOR_PAIR(C_HDR) | A_BOLD);

    int ty = 2;
    wattron(w, COLOR_PAIR(C_PEND) | A_BOLD);
    mvwprintw(w, ty++, 2, " * pending : %d", app->stat_pend);
    wattroff(w, COLOR_PAIR(C_PEND) | A_BOLD);

    wattron(w, COLOR_PAIR(C_GREEN) | A_BOLD);
    mvwprintw(w, ty++, 2, " x done    : %d", app->stat_done);
    wattroff(w, COLOR_PAIR(C_GREEN) | A_BOLD);

    if (app->stat_overdue > 0) {
        wattron(w, COLOR_PAIR(C_PIN) | A_BOLD);
        mvwprintw(w, ty++, 2, " ! overdue : %d", app->stat_overdue);
        wattroff(w, COLOR_PAIR(C_PIN) | A_BOLD);
    } else {
        wattron(w, COLOR_PAIR(C_PIN) | A_BOLD);
        mvwprintw(w, ty++, 2, " ^ pinned  : %d", app->stat_pin);
        wattroff(w, COLOR_PAIR(C_PIN) | A_BOLD);
    }

    wattron(w, A_DIM);
    mvwprintw(w, ty++, 2, " # total   : %d", app->stat_total);
    wattroff(w, A_DIM);

    int cal_y = has_cat ? (BC_H + 1) : (ty + 1);
    bool wants_detail = false;
    if (app->vis_count > 0 && app->sel >= 0 && app->sel < app->vis_count) {
        const VisItem *sel = &app->vis[app->sel];
        wants_detail = planner_vis_is_note(app, sel) ||
                       strchr(planner_vis_text(app, sel), '\n') != NULL;
    }
    int reserve = wants_detail ? DETAIL_RESERVE_ROWS : 0;
    if (ww - 4 >= 27 && cal_y + 8 + reserve < h - 2) {
        wattron(w, COLOR_PAIR(C_BORDER) | A_DIM);
        mvwhline(w, cal_y++, 2, ACS_HLINE, ww - 4);
        wattroff(w, COLOR_PAIR(C_BORDER) | A_DIM);
        cal_y += calendar_draw_display(w, cal_y, 2, ww - 4, app);
        ty = cal_y;
    }

    if (app->utag_n > 0 && ty + 3 + reserve < h - 3) {
        wattron(w, COLOR_PAIR(C_BORDER) | A_DIM);
        mvwhline(w, ty++, 2, ACS_HLINE, ww - 4);
        wattroff(w, COLOR_PAIR(C_BORDER) | A_DIM);

        wattron(w, COLOR_PAIR(C_HDR) | A_BOLD);
        mvwprintw(w, ty++, 2, "[ TAGS (1-6) ]");
        wattroff(w, COLOR_PAIR(C_HDR) | A_BOLD);

        for (int i = 0; i < app->utag_n && i < 6 && ty < h - 5 - reserve; i++) {
            int tc = tag_color_pair(app, app->utags[i]);
            bool active = (app->filter_tag[0] && strcmp(app->utags[i], app->filter_tag) == 0);
            int tattr = active ? (COLOR_PAIR(C_SEL) | A_BOLD)
                               : (COLOR_PAIR(tc) | A_DIM);
            wattron(w, tattr);
            mvwprintw(w, ty++, 2, " %d %c #%-8.8s %2d",
                      i + 1, active ? '>' : ' ', app->utags[i], app->utag_counts[i]);
            wattroff(w, tattr);
        }
    }

    ui_draw_selected_detail(w, ty, h, ww - 4, app);

    const char *mood = bongo_mood_text(app->stat_pend, app->stat_total, app->stat_overdue);
    int mlen = (int)strlen(mood);
    int mx = ww - mlen - 1;
    if (mx < 1) mx = 1;
    wattron(w, COLOR_PAIR(C_BONGO) | A_BOLD);
    mvwprintw(w, h - 1, mx, "%.*s", ww - 2, mood);
    wattroff(w, COLOR_PAIR(C_BONGO) | A_BOLD);

    wnoutrefresh(w);
}

static void ui_draw_celebrate_pane(WINDOW *cel, int ch, int cols, int frame) {
    if (!cel || ch < 2 || cols < 10) return;

    int cp = (frame % 2) ? COLOR_PAIR(C_TOPBAR) : COLOR_PAIR(C_CELEB2);
    wattron(cel, cp | A_BOLD);
    for (int r = 0; r < ch; r++) {
        mvwhline(cel, r, 0, ' ', cols);
    }

    static const char *message[] = {
        "  =^..^=  =^..^=  =^..^=  ",
        "                           ",
        "   *  DAILY DONE!!  *  ",
        "    purrfect!! nya nya~    ",
        "                           ",
        "  =^..^=  =^..^=  =^..^=  "
    };
    int n = 6;
    int sy = ch / 2 - n / 2;
    if (sy < 0) sy = 0;
    int sx = (cols - 27) / 2;
    if (sx < 0) sx = 0;
    for (int i = 0; i < n && sy + i < ch; i++) {
        mvwprintw(cel, sy + i, sx, "%s", message[i]);
    }
    wattroff(cel, cp | A_BOLD);
    wnoutrefresh(cel);
}

static void ui_sync_background_size(void) {
    if (!g_ctx_wins || !g_ctx_app) return;

    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    Layout layout = ui_detect_layout(rows, cols);
    if (layout == LAYOUT_TOOSMALL) return;

    WINDOW *sb = g_ctx_wins->sbar;
    int sy = -1, sx = -1, sh = 0, sw = 0;
    if (sb) {
        getbegyx(sb, sy, sx);
        getmaxyx(sb, sh, sw);
    }

    bool need = !sb || sy != rows - 1 || sx != 0 || sh != 1 || sw != cols;
    if (layout == LAYOUT_FULL && !g_ctx_wins->rite) need = true;
    if (layout != LAYOUT_FULL && g_ctx_wins->rite) need = true;
    if (need) ui_alloc_windows(g_ctx_wins, rows, cols, layout);
}

void ui_repaint_background(void) {
    ui_sync_background_size();

    clearok(stdscr, TRUE);
    werase(stdscr);
    wnoutrefresh(stdscr);
    if (g_ctx_wins && g_ctx_app) {
        int rows = 0, cols = 0;
        getmaxyx(stdscr, rows, cols);
        Layout layout = ui_detect_layout(rows, cols);
        if (layout != LAYOUT_TOOSMALL && g_ctx_wins->top) {
            int ch = rows - 2;
            if (ch < 1) ch = 1;
            int lw = (layout == LAYOUT_FULL) ? ui_left_pane_width(cols) : cols;
            int rw = cols - lw;
            ui_draw_top_bar(g_ctx_wins->top, cols, g_ctx_app);
            ui_draw_left_pane(g_ctx_wins->left, ch, lw, g_ctx_app);
            if (layout == LAYOUT_FULL && g_ctx_wins->rite) {
                ui_draw_right_pane(g_ctx_wins->rite, ch, rw, g_ctx_app);
            }
            ui_draw_status_bar(g_ctx_wins->sbar, cols, g_ctx_app);
        }
    }
    doupdate();
}

void ui_render_frame(UiWindows *w, AppState *app, int rows, int cols, Layout layout) {
    int ch = rows - 2;
    if (ch < 1) ch = 1;

    if (app->celebrate > 0 && !w->cel) {
        w->cel = newwin(ch, cols, 1, 0);
        if (!w->cel) app->celebrate = 0;
    }
    if (app->celebrate > 0) {
        ui_draw_top_bar(w->top, cols, app);
        ui_draw_celebrate_pane(w->cel, ch, cols, app->celebrate);
        ui_draw_status_bar(w->sbar, cols, app);
        doupdate();
        return;
    }

    if (w->cel) {
        delwin(w->cel);
        w->cel = NULL;
        werase(stdscr);
        wnoutrefresh(stdscr);
    }

    int lw = (layout == LAYOUT_FULL) ? ui_left_pane_width(cols) : cols;
    int rw = cols - lw;

    ui_draw_top_bar(w->top, cols, app);
    ui_draw_left_pane(w->left, ch, lw, app);
    if (layout == LAYOUT_FULL && w->rite) {
        ui_draw_right_pane(w->rite, ch, rw, app);
    }
    ui_draw_status_bar(w->sbar, cols, app);
    doupdate();
}
