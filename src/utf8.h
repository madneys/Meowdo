#ifndef MEOWDO_UTF8_H
#define MEOWDO_UTF8_H

#include "types.h"
#include <stdint.h>
#include <wchar.h>

typedef struct {
    uint16_t start;
    uint16_t len;
} Utf8Span;

/* Detect whether current locale environment uses UTF-8 */
bool utf8_detect_locale(void);

/* Decode one multibyte char starting at s[pos] (with total buffer length len).
 * Sets *byte_len (>=1) and returns visual display width (>=0). */
int  utf8_decode_at(const char *s, int pos, int len, wchar_t *wc_out, int *byte_len);

/* Byte offset of the previous UTF-8 codepoint before pos (clamped to 0) */
int  utf8_prev_offset(const char *s, int pos);

/* Byte offset after the UTF-8 codepoint at pos (clamped to len) */
int  utf8_next_offset(const char *s, int pos, int len);

/* Total terminal display columns occupied by UTF-8 string s */
int  utf8_display_width(const char *s);

/* Safely copy single-line UTF-8 prefix of src into dst fitting max_width cols
 * (converting newlines/tabs to spaces so single-line rows never break layout). */
int  utf8_trunc_to_width(const char *src, char *dst, int dst_size, int max_width);

/* Word-wrap UTF-8 string s into visual line spans fitting max_width display cols,
 * honoring explicit '\n' line breaks & blank lines. */
int  utf8_wrap_spans(const char *s, int max_width, Utf8Span *spans, int max_spans);

/* Convert UTF-8 string to lowercase into dst (size dst_size) */
void utf8_lowercase(const char *src, char *dst, size_t dst_size);

/* Case-insensitive substring search */
bool utf8_contains_ci(const char *haystack, const char *needle);

/* Sanitize pipe '|' and control chars in-place (for tags/single-line fields) */
void utf8_sanitize_pipes(char *s);

/* Escape/unescape text fields for flat-file storage (preserves '\n' as \n and '\' as \\) */
void utf8_escape_field(const char *src, char *dst, size_t dst_size);
void utf8_unescape_field(const char *src, char *dst, size_t dst_size);

#endif /* MEOWDO_UTF8_H */
