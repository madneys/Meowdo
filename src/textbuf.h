#ifndef MEOWDO_TEXTBUF_H
#define MEOWDO_TEXTBUF_H

#include "types.h"
#include <wchar.h>

#define MAX_WRAP_LINES 512

typedef struct {
    int  start_byte;
    int  end_byte;
    int  width;
    bool has_nl; /* true if terminated by an explicit '\n' at s[end_byte] */
} TextLine;

typedef struct {
    char *buf;
    int   maxlen;
    int   len;
    int   cursor;       /* byte offset in buf: 0 <= cursor <= len */
    int   pref_col;     /* remembered visual column for Up/Down arrows */
} TextBuf;

/* Initialize TextBuf around an existing char buffer (places cursor at end) */
void textbuf_init(TextBuf *tb, char *buf, int maxlen);

/* Insert UTF-8 bytes, a single wide character, an explicit '\n', or pasted text */
bool textbuf_insert_bytes(TextBuf *tb, const char *bytes, int nbytes, int field_w);
bool textbuf_insert_wchar(TextBuf *tb, wchar_t wc, int field_w);
bool textbuf_insert_newline(TextBuf *tb, int field_w);
bool textbuf_insert_paste(TextBuf *tb, const char *raw, int raw_len,
                          int field_w, bool allow_newline);

/* Delete before cursor (Backspace), at cursor (Delete), previous word, or clear */
bool textbuf_backspace(TextBuf *tb, int field_w);
bool textbuf_delete_at(TextBuf *tb, int field_w);
bool textbuf_delete_word_back(TextBuf *tb, int field_w);
void textbuf_clear(TextBuf *tb);

/* Compute wrapped visual lines (honoring explicit '\n') for display width field_w */
int  textbuf_layout_lines(const char *s, int len, int field_w,
                          TextLine *lines, int max_lines);

/* Map byte offset -> (visual line index, visual column offset) */
void textbuf_pos_to_rc(const TextBuf *tb, int field_w, int *row_out, int *col_out);

/* Cursor movement operations (arrows, Home/End) */
void textbuf_move_left(TextBuf *tb, int field_w);
void textbuf_move_right(TextBuf *tb, int field_w);
void textbuf_move_up(TextBuf *tb, int field_w);
void textbuf_move_down(TextBuf *tb, int field_w);
void textbuf_move_home(TextBuf *tb, int field_w);
void textbuf_move_end(TextBuf *tb, int field_w);

#endif /* MEOWDO_TEXTBUF_H */
