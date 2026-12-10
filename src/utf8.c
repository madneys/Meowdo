#include "utf8.h"
#include <ctype.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>

bool utf8_detect_locale(void) {
    const char *vars[] = { "LC_ALL", "LC_CTYPE", "LANG", NULL };
    for (int i = 0; vars[i]; i++) {
        const char *v = getenv(vars[i]);
        if (!v || !*v) continue;
        char buf[64];
        int j = 0;
        for (; v[j] && j < (int)sizeof(buf) - 1; j++) {
            buf[j] = (char)tolower((unsigned char)v[j]);
        }
        buf[j] = '\0';
        if (strstr(buf, "utf")) return true;
    }
    return false;
}

int utf8_decode_at(const char *s, int pos, int len, wchar_t *wc_out, int *byte_len) {
    if (!s || pos < 0 || pos >= len || !s[pos]) {
        if (wc_out) *wc_out = L'\0';
        if (byte_len) *byte_len = 0;
        return 0;
    }

    unsigned char ch = (unsigned char)s[pos];
    if (ch < 0x80) {
        if (wc_out) *wc_out = (wchar_t)ch;
        if (byte_len) *byte_len = 1;
        return (ch >= 32 && ch != 127) ? 1 : 0;
    }

    mbstate_t st;
    memset(&st, 0, sizeof(st));
    wchar_t wc = 0;
    size_t rem = (size_t)(len - pos);
    size_t rc = mbrtowc(&wc, s + pos, rem, &st);

    if (rc == (size_t)-1 || rc == (size_t)-2 || rc == 0) {
        if (wc_out) *wc_out = (wchar_t)ch;
        if (byte_len) *byte_len = 1;
        return 1;
    }

    int w = wcwidth(wc);
    if (w < 0) w = 0;
    if (wc_out) *wc_out = wc;
    if (byte_len) *byte_len = (int)rc;
    return w;
}

int utf8_prev_offset(const char *s, int pos) {
    if (!s || pos <= 0) return 0;
    int p = pos - 1;
    while (p > 0 && (((unsigned char)s[p] & 0xC0) == 0x80)) {
        p--;
    }
    return p;
}

int utf8_next_offset(const char *s, int pos, int len) {
    if (!s || pos < 0) return 0;
    if (pos >= len) return len;
    int blen = 1;
    utf8_decode_at(s, pos, len, NULL, &blen);
    if (blen < 1) blen = 1;
    int next = pos + blen;
    return (next > len) ? len : next;
}

int utf8_display_width(const char *s) {
    if (!s || !*s) return 0;
    int len = (int)strlen(s);
    int pos = 0;
    int width = 0;
    while (pos < len) {
        int blen = 1;
        width += utf8_decode_at(s, pos, len, NULL, &blen);
        pos += blen;
    }
    return width;
}

int utf8_trunc_to_width(const char *src, char *dst, int dst_size, int max_width) {
    if (!dst || dst_size <= 0) return 0;
    if (!src || max_width <= 0) {
        dst[0] = '\0';
        return 0;
    }

    int src_len = (int)strlen(src);
    int pos = 0;
    int w_used = 0;
    int out_bytes = 0;

    while (pos < src_len && out_bytes < dst_size - 1) {
        char ch = src[pos];
        if (ch == '\n' || ch == '\r' || ch == '\t') {
            if (w_used + 1 > max_width) break;
            dst[out_bytes++] = ' ';
            pos++;
            w_used++;
            continue;
        }

        int blen = 1;
        int wcw = utf8_decode_at(src, pos, src_len, NULL, &blen);
        if (w_used + wcw > max_width) break;
        if (out_bytes + blen >= dst_size) break;
        memcpy(dst + out_bytes, src + pos, (size_t)blen);
        out_bytes += blen;
        pos += blen;
        w_used += wcw;
    }
    dst[out_bytes] = '\0';
    return w_used;
}

int utf8_wrap_spans(const char *s, int max_width, Utf8Span *spans, int max_spans) {
    if (!spans || max_spans < 1) return 0;
    if (max_width < 1) max_width = 1;
    if (!s || !s[0]) {
        spans[0].start = 0;
        spans[0].len   = 0;
        return 1;
    }

    int slen = (int)strlen(s);
    int nspans = 0;
    int pos = 0;
    int line_start = 0;
    int col = 0;
    int last_space = -1;
    bool soft_wrapped = false;

    while (pos < slen) {
        /* Explicit newline (from Ctrl+Enter): emit line immediately (including blank lines) */
        if (s[pos] == '\n') {
            spans[nspans].start = (uint16_t)line_start;
            spans[nspans].len   = (uint16_t)(pos - line_start);
            nspans++;
            pos++;
            line_start = pos;
            col = 0;
            last_space = -1;
            soft_wrapped = false;
            if (nspans >= max_spans) return nspans;
            if (pos == slen) {
                /* Trailing '\n' produces an empty trailing line */
                spans[nspans].start = (uint16_t)pos;
                spans[nspans].len   = 0;
                return nspans + 1;
            }
            continue;
        }

        /* Only strip leading spaces caused by automatic soft word-wrap, NOT explicit indents! */
        if (col == 0 && soft_wrapped && s[pos] == ' ') {
            pos++;
            line_start = pos;
            continue;
        }

        int blen = 1;
        int wcw = utf8_decode_at(s, pos, slen, NULL, &blen);
        if (s[pos] == ' ') {
            last_space = pos;
        }

        if (col > 0 && col + wcw > max_width) {
            if (nspans >= max_spans - 1) {
                spans[nspans].start = (uint16_t)line_start;
                spans[nspans].len   = (uint16_t)(pos - line_start);
                return nspans + 1;
            }
            if (last_space > line_start) {
                spans[nspans].start = (uint16_t)line_start;
                spans[nspans].len   = (uint16_t)(last_space - line_start);
                nspans++;
                pos = last_space + 1;
                line_start = pos;
                col = 0;
                last_space = -1;
                soft_wrapped = true;
                continue;
            }
            spans[nspans].start = (uint16_t)line_start;
            spans[nspans].len   = (uint16_t)(pos - line_start);
            nspans++;
            line_start = pos;
            col = 0;
            last_space = -1;
            soft_wrapped = true;
        }

        col += wcw;
        pos += blen;
    }

    if (line_start < slen || nspans == 0) {
        spans[nspans].start = (uint16_t)line_start;
        spans[nspans].len   = (uint16_t)(slen - line_start);
        nspans++;
    }
    return nspans;
}

void utf8_lowercase(const char *src, char *dst, size_t dst_size) {
    if (!dst || dst_size == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    int src_len = (int)strlen(src);
    int pos = 0;
    size_t out_pos = 0;

    while (pos < src_len && out_pos + MB_CUR_MAX + 1 < dst_size) {
        unsigned char ch = (unsigned char)src[pos];
        if (ch < 0x80) {
            dst[out_pos++] = (char)tolower(ch);
            pos++;
            continue;
        }
        wchar_t wc = 0;
        int blen = 1;
        utf8_decode_at(src, pos, src_len, &wc, &blen);
        wchar_t lwc = towlower(wc);

        mbstate_t st;
        memset(&st, 0, sizeof(st));
        char mb[MB_LEN_MAX];
        size_t n = wcrtomb(mb, lwc, &st);
        if (n == (size_t)-1 || n == 0) {
            dst[out_pos++] = (char)tolower(ch);
        } else if (out_pos + n < dst_size) {
            memcpy(dst + out_pos, mb, n);
            out_pos += n;
        }
        pos += blen;
    }
    dst[out_pos] = '\0';
}

bool utf8_contains_ci(const char *haystack, const char *needle) {
    if (!needle || !needle[0]) return true;
    if (!haystack) return false;
    char hlow[MAX_LINE * 2];
    char nlow[MAX_LINE * 2];
    utf8_lowercase(haystack, hlow, sizeof(hlow));
    utf8_lowercase(needle, nlow, sizeof(nlow));
    return strstr(hlow, nlow) != NULL;
}

void utf8_sanitize_pipes(char *s) {
    if (!s) return;
    for (char *p = s; *p; p++) {
        if (*p == '|') *p = '/';
        else if (*p == '\n' || *p == '\r' || *p == '\t') *p = ' ';
    }
}

void utf8_escape_field(const char *src, char *dst, size_t dst_size) {
    if (!dst || dst_size == 0) return;
    if (!src) { dst[0] = '\0'; return; }

    size_t j = 0;
    for (size_t i = 0; src[i] && j + 1 < dst_size; i++) {
        char c = src[i];
        if (c == '|') {
            dst[j++] = '/';
        } else if (c == '\r' || c == '\t') {
            dst[j++] = ' ';
        } else if (c == '\n') {
            if (j + 2 >= dst_size) break;
            dst[j++] = '\\';
            dst[j++] = 'n';
        } else if (c == '\\') {
            if (j + 2 >= dst_size) break;
            dst[j++] = '\\';
            dst[j++] = '\\';
        } else {
            dst[j++] = c;
        }
    }
    dst[j] = '\0';
}

void utf8_unescape_field(const char *src, char *dst, size_t dst_size) {
    if (!dst || dst_size == 0) return;
    if (!src) { dst[0] = '\0'; return; }

    size_t j = 0;
    for (size_t i = 0; src[i] && j + 1 < dst_size; i++) {
        if (src[i] == '\\' && src[i + 1] == 'n') {
            dst[j++] = '\n';
            i++;
        } else if (src[i] == '\\' && src[i + 1] == '\\') {
            dst[j++] = '\\';
            i++;
        } else {
            dst[j++] = src[i];
        }
    }
    dst[j] = '\0';
}
