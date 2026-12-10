#include "types.h"
#include "actions.h"
#include "planner.h"
#include "ui.h"
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_version(void) {
    printf("meowdo version 2.0.0\n");
    printf("cute modular terminal planner & todo list :3\n");
    printf(" =^..^=  =^..^=  =^..^=\n");
}

static void print_help(void) {
    printf("meowdo  ---  a cute bongo cat daily planner & todo list  =^..^=\n\n");
    printf("Usage: meowdo [OPTIONS]\n\n");
    printf("Options:\n");
    printf("  --version, -v   Show version information\n");
    printf("  --help, -h      Show this help message\n\n");
    printf("Views & Calendar:\n");
    printf("  h / l, <- / ->  Switch 5 tabs: 1:Daily / 2:Days / 3:Month / 4:Todos / 5:Rules\n");
    printf("  Tab, F1 - F5    Cycle or jump to tab 1..5 (resets active #tag filter)\n");
    printf("  c               Open Calendar (Tab: month/year mode via arrows/hjkl, /:date)\n\n");
    printf("Tasks, Notes & Schedule Keys:\n");
    printf("  j/k, Up/Down    Navigate list (scroll through days in 2:Days!)\n");
    printf("  PgUp/PgDn, g/G  Scroll page up/down, jump top/bottom\n");
    printf("  n / e           Create / Edit Task or Note (Ctrl+Enter: newline, Ctrl+V: paste)\n");
    printf("  Days of Week    Repeat every week, or only odd/even ISO weeks (Tab to field)\n");
    printf("  z / Z           Hide/Show Notes / Expand/Collapse full Note text per tab\n");
    printf("  Enter           Read selected item (scrollable full-text reader)\n");
    printf("  Space           Toggle done (ahead in 2:Days & 3:Month; ON/OFF in 5:Rules)\n");
    printf("  p               Toggle pin\n");
    printf("  t               Set or clear tag\n");
    printf("  d / D           Delete selected (y to confirm) / Delete all in view (only y)\n");
    printf("  /               Search text (or jump to date DD.MM / YYYY-MM-DD in 2:Days)\n");
    printf("  1-6, 0, Esc     Filter by tag 1-6, show all, clear filters\n");
    printf("  ?               In-app keybindings reference\n");
    printf("  q               Quit\n");
}

static bool parse_cli_args(int argc, char *argv[]) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--version") == 0 || strcmp(argv[i], "-v") == 0) {
            print_version();
            return true;
        }
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_help();
            return true;
        }
        printf("Unknown option: %s\n", argv[i]);
        printf("Try 'meowdo --help' for more information.\n");
        return true;
    }
    return false;
}

int main(int argc, char *argv[]) {
    if (parse_cli_args(argc, argv)) {
        return 0;
    }

    setlocale(LC_ALL, "");

    AppState *app = calloc(1, sizeof(AppState));
    if (!app) {
        fprintf(stderr, "out of memory\n");
        return 1;
    }

    planner_app_init(app, NULL);

    if (!ui_init_curses(app->utf8_ok)) {
        free(app);
        fprintf(stderr, "error: color terminal required\n");
        return 1;
    }

    actions_run_loop(app);

    ui_shutdown_curses();
    free(app);
    printf("bye bye~ =^..^=\n");
    return 0;
}
