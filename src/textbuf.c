#include "textbuf.h"
#include "utf8.h"
#include <ctype.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>

static void find_cursor_on_lines(const TextBuf *tb, const TextLine *lines, int nlines,
                                 int *row_out, int *col_out) {
    int target_line = nlines - 1;
    for (int i = 0; i < nlines; i++) {
        bool inclusive_end = (i == nlines - 1) || lines[i].has_nl;
        if ((tb->cursor >= lines[i].start_byte && tb->cursor < lines[i].end_byte) ||
            (inclusive_end && tb->cursor >= lines[i].start_byte &&
             tb->cursor <= lines[i].end_byte)) {
            target_line = i;
            break;
        }
    }

    int col = 0;
    int p = lines[target_line].start_byte;
    while (p < tb->cursor && p < lines[target_line].end_byte) {
        int blen = 1;
        col += utf8_decode_at(tb->buf, p, tb->len, NULL, &blen);
        p += blen;
    }

    if (row_out) *row_out = target_line;
    if (col_out) *col_out = col;
}

static void textbuf_sync_pref_col(TextBuf *tb, int field_w) {
    int r = 0, c = 0;
    textbuf_pos_to_rc(tb, field_w, &r, &c);
    (void)r;
    tb->pref_col = c;
}

void textbuf_init(TextBuf *tb, char *buf, int maxlen) {
    if (!tb || !buf || maxlen < 1) return;
    tb->buf = buf;
    tb->maxlen = maxlen;
    tb->buf[maxlen - 1] = '\0';
    tb->len = (int)strnlen(buf, (size_t)(maxlen - 1));
    tb->cursor = tb->len;
    tb->pref_col = 0;
}

int textbuf_layout_lines(const char *s, int len, int field_w,
                         TextLine *lines, int max_lines) {
    if (field_w < 1) field_w = 1;
    if (!lines || max_lines < 1) return 0;

    if (!s || len <= 0 || !s[0]) {
        lines[0].start_byte = 0;
        lines[0].end_byte   = 0;
        lines[0].width      = 0;
        lines[0].has_nl     = false;
        return 1;
    }

    int nlines = 0;
    int pos = 0;
    int line_start = 0;
    int col_used = 0;

    while (pos < len) {
        if (s[pos] == '\n') {
            if (nlines < max_lines - 1) {
                lines[nlines].start_byte = line_start;
                lines[nlines].end_byte   = pos;
                lines[nlines].width      = col_used;
                lines[nlines].has_nl     = true;
                nlines++;
                pos++;
                line_start = pos;
                col_used = 0;
                if (pos == len) {
                    /* Trailing '\n' creates an empty line below for the cursor */
                    lines[nlines].start_byte = pos;
                    lines[nlines].end_byte   = pos;
                    lines[nlines].width      = 0;
                    lines[nlines].has_nl     = false;
                    return nlines + 1;
                }
                continue;
            }
            pos++;
            continue;
        }

        int blen = 1;
        int wcw = utf8_decode_at(s, pos, len, NULL, &blen);

        if (col_used > 0 && col_used + wcw > field_w) {
            if (nlines < max_lines - 1) {
                lines[nlines].start_byte = line_start;
                lines[nlines].end_byte   = pos;
                lines[nlines].width      = col_used;
                lines[nlines].has_nl     = false;
                nlines++;
                line_start = pos;
                col_used = 0;
            } else {
                pos += blen;
                col_used += wcw;
                continue;
            }
        }
        col_used += wcw;
        pos += blen;
    }

    lines[nlines].start_byte = line_start;
    lines[nlines].end_byte   = len;
    lines[nlines].width      = col_used;
    lines[nlines].has_nl     = false;
    nlines++;
    return nlines;
}

void textbuf_pos_to_rc(const TextBuf *tb, int field_w, int *row_out, int *col_out) {
    TextLine lines[MAX_WRAP_LINES];
    int nlines = textbuf_layout_lines(tb->buf, tb->len, field_w, lines, MAX_WRAP_LINES);
    find_cursor_on_lines(tb, lines, nlines, row_out, col_out);
}

static int line_col_to_byte(const TextBuf *tb, const TextLine *ln,
                            bool is_last_line, int target_col) {
    bool inclusive_end = is_last_line || ln->has_nl;
    int limit = ln->end_byte;
    if (!inclusive_end && limit > ln->start_byte) {
        limit = utf8_prev_offset(tb->buf, ln->end_byte);
    }

    int pos = ln->start_byte;
    int col = 0;
    while (pos < limit) {
        int blen = 1;
        int wcw = utf8_decode_at(tb->buf, pos, tb->len, NULL, &blen);
        if (col + wcw > target_col) break;
        if (pos + blen > limit && !inclusive_end) {
            if (col < target_col) pos = limit;
            break;
        }
        col += wcw;
        pos += blen;
    }
    return pos;
}

bool textbuf_insert_bytes(TextBuf *tb, const char *bytes, int nbytes, int field_w) {
    if (!tb || !tb->buf || !bytes || nbytes <= 0) return false;
    if (nbytes >= tb->maxlen - tb->len) return false;

    memmove(tb->buf + tb->cursor + nbytes,
            tb->buf + tb->cursor,
            (size_t)(tb->len - tb->cursor + 1));
    memcpy(tb->buf + tb->cursor, bytes, (size_t)nbytes);
    tb->len += nbytes;
    tb->cursor += nbytes;
    textbuf_sync_pref_col(tb, field_w);
    return true;
}

bool textbuf_insert_newline(TextBuf *tb, int field_w) {
    return textbuf_insert_bytes(tb, "\n", 1, field_w);
}

bool textbuf_insert_paste(TextBuf *tb, const char *raw, int raw_len,
                          int field_w, bool allow_newline) {
    if (!tb || !tb->buf || !raw || raw_len <= 0) return false;
    int cap = tb->maxlen - 1 - tb->len;
    if (cap <= 0) return false;

    char *clean = malloc((size_t)cap + 1);
    if (!clean) return false;

    int i = 0;
    int out_len = 0;
    while (i < raw_len && out_len < cap) {
        unsigned char c = (unsigned char)raw[i];
        if (c == '\r') {
            if (i + 1 < raw_len && raw[i + 1] == '\n') i += 2;
            else                                       i += 1;
            clean[out_len++] = allow_newline ? '\n' : ' ';
        } else if (c == '\n') {
            i++;
            clean[out_len++] = allow_newline ? '\n' : ' ';
        } else if (c == '\t') {
            i++;
            for (int s = 0; s < 4 && out_len < cap; s++) {
                clean[out_len++] = ' ';
            }
        } else if (c < 32 || c == 127) {
            i++;
        } else if (c < 0x80) {
            clean[out_len++] = (char)c;
            i++;
        } else {
            mbstate_t st;
            memset(&st, 0, sizeof(st));
            wchar_t wc = 0;
            size_t rc = mbrtowc(&wc, raw + i, (size_t)(raw_len - i), &st);
            if (rc == (size_t)-1 || rc == (size_t)-2 || rc == 0) {
                i++;
                continue;
            }
            if (rc > (size_t)(cap - out_len)) {
                /* Stop cleanly at UTF-8 codepoint boundary */
                break;
            }
            memcpy(clean + out_len, raw + i, rc);
            out_len += (int)rc;
            i += (int)rc;
        }
    }

    bool ok = false;
    if (out_len > 0) {
        ok = textbuf_insert_bytes(tb, clean, out_len, field_w);
    }
    free(clean);
    return ok;
}

bool textbuf_insert_wchar(TextBuf *tb, wchar_t wc, int field_w) {
    if (wc == L'\0' || wc == L'\n' || wc == L'\r') return false;
    if (wc > 0 && wc < 0x80) {
        char ch = (char)wc;
        return textbuf_insert_bytes(tb, &ch, 1, field_w);
    }
    mbstate_t st;
    memset(&st, 0, sizeof(st));
    char mb[MB_LEN_MAX];
    size_t n = wcrtomb(mb, wc, &st);
    if (n == (size_t)-1 || n == 0) return false;
    return textbuf_insert_bytes(tb, mb, (int)n, field_w);
}

bool textbuf_backspace(TextBuf *tb, int field_w) {
    if (!tb || tb->cursor <= 0) return false;
    int prev = utf8_prev_offset(tb->buf, tb->cursor);
    int removed = tb->cursor - prev;
    memmove(tb->buf + prev,
            tb->buf + tb->cursor,
            (size_t)(tb->len - tb->cursor + 1));
    tb->len -= removed;
    tb->cursor = prev;
    textbuf_sync_pref_col(tb, field_w);
    return true;
}

bool textbuf_delete_at(TextBuf *tb, int field_w) {
    if (!tb || tb->cursor >= tb->len) return false;
    int next = utf8_next_offset(tb->buf, tb->cursor, tb->len);
    int removed = next - tb->cursor;
    memmove(tb->buf + tb->cursor,
            tb->buf + next,
            (size_t)(tb->len - next + 1));
    tb->len -= removed;
    textbuf_sync_pref_col(tb, field_w);
    return true;
}

bool textbuf_delete_word_back(TextBuf *tb, int field_w) {
    if (!tb || tb->cursor <= 0) return false;
    int p = tb->cursor;
    while (p > 0) {
        int prev = utf8_prev_offset(tb->buf, p);
        wchar_t wc = 0;
        int blen = 1;
        utf8_decode_at(tb->buf, prev, tb->len, &wc, &blen);
        if (!iswspace(wc)) break;
        p = prev;
    }
    while (p > 0) {
        int prev = utf8_prev_offset(tb->buf, p);
        wchar_t wc = 0;
        int blen = 1;
        utf8_decode_at(tb->buf, prev, tb->len, &wc, &blen);
        if (iswspace(wc)) break;
        p = prev;
    }
    int removed = tb->cursor - p;
    memmove(tb->buf + p, tb->buf + tb->cursor, (size_t)(tb->len - tb->cursor + 1));
    tb->len -= removed;
    tb->cursor = p;
    textbuf_sync_pref_col(tb, field_w);
    return true;
}

void textbuf_clear(TextBuf *tb) {
    if (!tb || !tb->buf) return;
    tb->buf[0] = '\0';
    tb->len = 0;
    tb->cursor = 0;
    tb->pref_col = 0;
}

void textbuf_move_left(TextBuf *tb, int field_w) {
    if (tb->cursor > 0) {
        tb->cursor = utf8_prev_offset(tb->buf, tb->cursor);
    }
    textbuf_sync_pref_col(tb, field_w);
}

void textbuf_move_right(TextBuf *tb, int field_w) {
    if (tb->cursor < tb->len) {
        tb->cursor = utf8_next_offset(tb->buf, tb->cursor, tb->len);
    }
    textbuf_sync_pref_col(tb, field_w);
}

void textbuf_move_up(TextBuf *tb, int field_w) {
    TextLine lines[MAX_WRAP_LINES];
    int nlines = textbuf_layout_lines(tb->buf, tb->len, field_w, lines, MAX_WRAP_LINES);
    int cur_row = 0, cur_col = 0;
    find_cursor_on_lines(tb, lines, nlines, &cur_row, &cur_col);

    if (cur_row <= 0) {
        tb->cursor = 0;
        tb->pref_col = 0;
        return;
    }

    int target_row = cur_row - 1;
    tb->cursor = line_col_to_byte(tb, &lines[target_row],
                                  target_row == nlines - 1, tb->pref_col);
}

void textbuf_move_down(TextBuf *tb, int field_w) {
    TextLine lines[MAX_WRAP_LINES];
    int nlines = textbuf_layout_lines(tb->buf, tb->len, field_w, lines, MAX_WRAP_LINES);
    int cur_row = 0, cur_col = 0;
    find_cursor_on_lines(tb, lines, nlines, &cur_row, &cur_col);

    if (cur_row >= nlines - 1) {
        tb->cursor = tb->len;
        find_cursor_on_lines(tb, lines, nlines, &cur_row, &tb->pref_col);
        return;
    }

    int target_row = cur_row + 1;
    tb->cursor = line_col_to_byte(tb, &lines[target_row],
                                  target_row == nlines - 1, tb->pref_col);
}

void textbuf_move_home(TextBuf *tb, int field_w) {
    TextLine lines[MAX_WRAP_LINES];
    int nlines = textbuf_layout_lines(tb->buf, tb->len, field_w, lines, MAX_WRAP_LINES);
    int cur_row = 0, cur_col = 0;
    find_cursor_on_lines(tb, lines, nlines, &cur_row, &cur_col);

    if (tb->cursor != lines[cur_row].start_byte) {
        tb->cursor = lines[cur_row].start_byte;
    } else {
        tb->cursor = 0;
    }
    find_cursor_on_lines(tb, lines, nlines, &cur_row, &tb->pref_col);
}

void textbuf_move_end(TextBuf *tb, int field_w) {
    TextLine lines[MAX_WRAP_LINES];
    int nlines = textbuf_layout_lines(tb->buf, tb->len, field_w, lines, MAX_WRAP_LINES);
    int cur_row = 0, cur_col = 0;
    find_cursor_on_lines(tb, lines, nlines, &cur_row, &cur_col);

    bool inclusive_end = (cur_row == nlines - 1) || lines[cur_row].has_nl;
    int line_end = lines[cur_row].end_byte;
    if (!inclusive_end && line_end > lines[cur_row].start_byte) {
        line_end = utf8_prev_offset(tb->buf, line_end);
    }

    if (tb->cursor != line_end) {
        tb->cursor = line_end;
    } else {
        tb->cursor = tb->len;
    }
    find_cursor_on_lines(tb, lines, nlines, &cur_row, &tb->pref_col);
}
