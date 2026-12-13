# meowdo – a cute modular terminal planner & todo list

[![CI](https://github.com/madneys/Meowdo/actions/workflows/build.yml/badge.svg)](https://github.com/madneys/Meowdo/actions/workflows/build.yml)
[![License: GPL-3.0](https://img.shields.io/badge/License-GPL%203.0-blue.svg)](https://www.gnu.org/licenses/gpl-3.0)

> Fork of [Sycorlax/Meowdo](https://github.com/Sycorlax/Meowdo), originally created by **Sycorlax**.

`meowdo` is a keyboard-driven terminal todo list, daily planner, and note organizer with a bongo cat sidekick.
It features a modular C architecture, a full UTF-8 multiline popup editor with arrow-key cursor navigation, an interactive calendar with quick `/` date jumping, recurring task & note rules, automatic daily generation with overdue carryover, monthly goals, and advance completion of future tasks.

![meowdo screenshot](Meowdo.png)

## Features

- **5 Integrated Tabs (`h`/`l`, `←`/`→`, `Tab`, `F1`–`F5`)**:
  - **1:Daily (`F1`)** – Today's tasks, carried-over overdue tasks (`!`), active Monthly Goals separated by a horizontal line, and notes at the bottom under a `─── NOTES ───` divider.
  - **2:Days (`F2`)** – Continuous chronological schedule of dated and upcoming tasks—scroll with `j`/`k` (`↑`/`↓`) or `PgUp`/`PgDn`, jump to any date with `/`, and press `Space` to complete future tasks in advance. Notes stay under their date; the Monday divider line and date are highlighted in red at each week boundary.
  - **3:Month (`F3`)** – Monthly goals and notes grouped chronologically by month.
  - **4:Todos (`F4`)** – Classic simple undated todo list.
  - **5:Rules (`F5`)** – Recurring schedule rules with compact badges and optional inclusive end dates (`Space` enables/pauses and immediately syncs).
- **Tasks & Per-Tab Foldable/Expandable Notes (`z` / `Z`)**:
  - Choose `< Task >` or `< Note >` right inside the `n` / `e` dialog (supports simple, dated, monthly, and recurring notes).
  - `Days` and `Month` keep notes inside their day/month group; `Daily`, `Todos`, and `Rules` show their notes at the bottom under a `─── NOTES ───` divider. Notes support up to ~8 KB of UTF-8 text (4× the previous limit).
  - Press `z` to hide/show notes and `Z` (`Shift+z`) to expand/collapse full multi-line note text independently per tab (visible but collapsed by default on `Daily`, `Todos`, `Rules`; hidden & compact by default on `Days` and `Month`).
- **Scrollable Full-Text Reader (`Enter`)**:
  - Press `Enter` on the selected item to open a large read-only window with its complete text and metadata.
  - Scroll with `j`/`k`, arrows, `PgUp`/`PgDn`, `Space`, `g`/`G`; close with `q`, `Esc`, or `Enter` (touchpad/wheel scrolling also works).
- **Calendar & Quick Date Jump (`/`, `Tab`)**:
  - Sidebar calendar displays the active month with pending task counts next to each date (e.g. `23(2)`, `27(1)`).
  - Press `c` to open the interactive Calendar, press `Tab` to toggle **Month/Year mode** (`←`/`→` or `h`/`l` switches months, `↑`/`↓` or `k`/`j` switches years), and `/` (inside Calendar or `2:Days`) to jump directly to a date (`28`, `25.12`, `25.12.2026`, `2026-12-25`, `today`).
- **Even/Odd Week Schedules (`Days of Week`)**:
  - In the `Days of Week` repeat mode, set `Weeks: Any / Odd / Even` (`Tab` to the field, `←`/`→` or `Space` to change; the form shows this week's ISO number and parity).
  - Alternating timetables ("Physics on odd weeks, Art on even weeks") generate instances only on matching ISO weeks; `5:Rules` shows `[W][O]` / `[W][E]` badges for them.
- **Recurring Rules with End Dates & Compact Badges**:
  - Set `End rule` to `yes` and choose an inclusive `End date` in the `n` / `e` dialog for daily, weekday, day-of-month, day-of-year, and monthly rules. Turning it on defaults to 30 days from today; turning it off removes the limit.
  - Rules stop generating after their end date (a monthly rule includes its final month); shortening an end date removes future pending instances while completed history is kept.
  - `5:Rules` uses compact badges: `[D]` daily, `[W]` weekdays, `[MD]` day of month, `[Y]` day of year, `[M]` monthly, plus `[O]` / `[E]` for odd/even weeks. The full schedule and end date remain visible in the reader, editor, and (on wide terminals) the selected-detail pane.
- **Global Tag Colors**:
  - Choose a tag and its color (`none`, `green`, `yellow`, `cyan`, `magenta`, `red`, `blue`, `white`, `blue-on-green`) in the `n` / `e` dialog. Colors are stored per tag name in `tags.txt` and apply across Daily, Days, Month, Todos, and Rules.
  - In the `Tag` field, normal mode lets `h`/`l` cycle through existing tag names; press `i` or `a` to enter insert mode and type a new tag, and `Esc` to return to normal. The `[N]` / `[I]` marker shows the current mode.
  - Choosing `none` returns the tag to its automatic stable color. Existing data remains compatible; an absent `tags.txt` simply uses automatic colors.
- **Arrow-Navigable Multiline UTF-8 Editor (`Ctrl+Enter`, `Ctrl+V`)**:
  - Press `Ctrl+Enter` inside the editor to insert line breaks, blank lines, and indented paragraphs in notes/tasks, and `Ctrl+V` to paste multi-line UTF-8 text from the system clipboard (`Enter` saves).
  - Move freely across wrapped and multi-line text with `Left`, `Right`, `Up`, `Down`, `Home`, `End`, `Backspace`, `Delete`, `Ctrl+W`, and `Ctrl+U`.

## Dependencies

- `ncursesw` (wide-character ncurses development libraries)
- C compiler (`gcc` or `clang`)
- `make`

## Build & Run

```bash
make
./meowdo
```

Run the automated test suite:

```bash
make test
```

Run `make test-ui` for headless ncurses checks. On Linux with GCC or Clang and
the sanitizer runtimes installed, `make test-sanitize` runs both suites with
address, leak and undefined behavior checks. The UI tests use the `dumb` and
`xterm-256color` terminfo entries. Both suites use temporary planner data.

## Key Bindings

| Key | Action |
|-----|--------|
| `h` / `l`, `←` / `→`, `Tab` | Switch tabs (`1:Daily` ↔ `2:Days` ↔ `3:Month` ↔ `4:Todos` ↔ `5:Rules`; resets `#tag` filter) |
| `F1` … `F5` | Jump directly to `Daily` / `Days` / `Month` / `Todos` / `Rules` (resets `#tag` filter) |
| `c` | Open interactive Calendar (`Tab`: month/year mode via `←`/`→` & `↑`/`↓` or `hjkl`, `/`: date) |
| `j` / `↓`, `k` / `↑` | Navigate items up / down (`PgUp` / `PgDn`, `g` / `G`) |
| `n` / `e` | Create / Edit Task or Note + Schedule (tag: `h`/`l` pick, `i`/`a` type, `Esc` normal; tag color, optional end date for recurring rules; `Ctrl+Enter`: newline, `Ctrl+V`: paste, `Tab`: fields, `Enter`: save) |
| `Enter` | Open scrollable full-text reader for the selected item (`j`/`k`, arrows, `PgUp`/`PgDn`, `g`/`G`; `q`/`Esc`: close) |
| `z` / `Z` (`Shift+z`) | Hide/Show Notes / Expand/Collapse full multi-line Note text per tab |
| `Space` | Toggle done (ahead in `2:Days` / `3:Month`; `ON`/`OFF` in `5:Rules`) |
| `p` / `t` | Toggle pin / Set or clear `#tag` |
| `d` / `D` | Delete selected (confirm with `y`) / Delete all in current view (`y` only) |
| `/` | Search text (or jump to date `DD`, `DD.MM`, `YYYY-MM-DD` in `2:Days` & Calendar) |
| `1` … `6`, `0`, `Esc` | Filter by tag `1`–`6`, show all tags, clear search + tag filter |
| `?` / `q` | Show in-app keybindings help / Quit |

## Credits & License

- **Original project:** [Meowdo](https://github.com/Sycorlax/Meowdo) by **Sycorlax**
- **License:** [GPL-3.0](LICENSE) – see `LICENSE` file for details.
