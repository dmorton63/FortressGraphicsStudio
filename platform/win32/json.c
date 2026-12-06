#include "json.h"
#include <string.h>

struct parser {
    struct json_doc *doc;
    size_t pos;
};

static void blanks(struct parser *p)
{
    const char *s = p->doc->text;
    while (s[p->pos] == ' ' || s[p->pos] == '\t' || s[p->pos] == '\r' || s[p->pos] == '\n') p->pos++;
}

static int hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int string_end(struct parser *p)
{
    const char *s = p->doc->text;
    if (s[p->pos++] != '"') return 0;
    while (s[p->pos] && s[p->pos] != '"') {
        unsigned char c = (unsigned char)s[p->pos++];
        if (c < 32) return 0;
        if (c == '\\') {
            c = (unsigned char)s[p->pos++];
            if (c == 'u') {
                for (int i = 0; i < 4; i++) {
                    if (hex(s[p->pos]) < 0) return 0;
                    p->pos++;
                }
            } else if (!c || !strchr("\"\\/bfnrt", c)) return 0;
        }
    }
    if (s[p->pos] != '"') return 0;
    p->pos++;
    return 1;
}

static int value(struct parser *p, int depth)
{
    if (depth > 16 || p->doc->count == JSON_MAX_TOKENS) return -1;
    blanks(p);
    int index = p->doc->count++;
    struct json_token *t = &p->doc->tokens[index];
    t->start = p->pos;
    t->count = 0;
    const char *s = p->doc->text;
    char c = s[p->pos];
    if (c == '{' || c == '[') {
        t->kind = c == '{' ? JSON_OBJECT : JSON_ARRAY;
        char close = c == '{' ? '}' : ']';
        p->pos++;
        blanks(p);
        if (s[p->pos] != close) {
            for (;;) {
                if (c == '{') {
                    blanks(p);
                    if (s[p->pos] != '"' || value(p, depth + 1) < 0) return -1;
                    blanks(p);
                    if (s[p->pos++] != ':') return -1;
                }
                if (value(p, depth + 1) < 0) return -1;
                t->count++;
                blanks(p);
                if (s[p->pos] != ',') break;
                p->pos++;
            }
        }
        if (s[p->pos] != close) return -1;
        p->pos++;
    } else if (c == '"') {
        t->kind = JSON_STRING;
        if (!string_end(p)) return -1;
    } else {
        t->kind = JSON_VALUE;
        if (c == 't' && strncmp(s + p->pos, "true", 4) == 0) p->pos += 4;
        else if (c == 'f' && strncmp(s + p->pos, "false", 5) == 0) p->pos += 5;
        else if (c == 'n' && strncmp(s + p->pos, "null", 4) == 0) p->pos += 4;
        else {
            if (c == '-') p->pos++;
            if (s[p->pos] == '0') p->pos++;
            else {
                if (s[p->pos] < '1' || s[p->pos] > '9') return -1;
                while (s[p->pos] >= '0' && s[p->pos] <= '9') p->pos++;
            }
            if (s[p->pos] == '.') {
                p->pos++;
                if (s[p->pos] < '0' || s[p->pos] > '9') return -1;
                while (s[p->pos] >= '0' && s[p->pos] <= '9') p->pos++;
            }
            if (s[p->pos] == 'e' || s[p->pos] == 'E') {
                p->pos++;
                if (s[p->pos] == '+' || s[p->pos] == '-') p->pos++;
                if (s[p->pos] < '0' || s[p->pos] > '9') return -1;
                while (s[p->pos] >= '0' && s[p->pos] <= '9') p->pos++;
            }
        }
    }
    t->end = p->pos;
    t->next = p->doc->count;
    return index;
}

int json_parse(struct json_doc *doc, const char *text)
{
    doc->text = text;
    doc->count = 0;
    struct parser p = {doc, 0};
    if (value(&p, 0) != 0) return 0;
    blanks(&p);
    return text[p.pos] == '\0';
}

int json_string(const struct json_doc *doc, int token, char *out, size_t size)
{
    if (token < 0 || token >= doc->count || doc->tokens[token].kind != JSON_STRING || !size) return 0;
    const struct json_token *t = &doc->tokens[token];
    size_t used = 0;
    for (size_t p = t->start + 1; p < t->end - 1; p++) {
        unsigned char c = (unsigned char)doc->text[p];
        if (c == '\\') {
            c = (unsigned char)doc->text[++p];
            if (c == 'u') {
                unsigned int code = 0;
                for (int i = 0; i < 4; i++) code = code * 16 + (unsigned int)hex(doc->text[++p]);
                if (code >= 0xd800 && code <= 0xdfff) return 0;
                if (!code) return 0;
                if (code >= 128) {
                    /* The editor uses an ASCII bitmap font. */
                    c = '?';
                } else c = (unsigned char)code;
            } else {
                const char *esc = "\"\\/bfnrt";
                const char decoded[] = {'"', '\\', '/', '\b', '\f', '\n', '\r', '\t'};
                c = (unsigned char)decoded[strchr(esc, c) - esc];
            }
        } else if (c >= 128) {
            if ((c & 0xc0) == 0x80) continue;
            c = '?';
        }
        if (used + 1 >= size) return 0;
        out[used++] = (char)c;
    }
    out[used] = '\0';
    return 1;
}

int json_field(const struct json_doc *doc, int object, const char *name)
{
    if (object < 0 || object >= doc->count || doc->tokens[object].kind != JSON_OBJECT) return -1;
    int found = -1;
    for (int i = object + 1; i < doc->tokens[object].next;) {
        char key[128];
        if (!json_string(doc, i, key, sizeof(key))) return -1;
        int v = i + 1;
        if (strcmp(key, name) == 0) {
            if (found >= 0) return -1;
            found = v;
        }
        i = doc->tokens[v].next;
    }
    return found;
}

int json_quote(const char *text, char *out, size_t size)
{
    static const char digits[] = "0123456789abcdef";
    if (size < 3) return 0;
    size_t used = 0;
    out[used++] = '"';
    for (; *text; text++) {
        unsigned char c = (unsigned char)*text;
        size_t need = c < 32 ? 6 : c == '"' || c == '\\' ? 2 : 1;
        if (used + need + 2 > size) return 0;
        if (c < 32) {
            memcpy(out + used, "\\u00", 4);
            used += 4;
            out[used++] = digits[c >> 4];
            out[used++] = digits[c & 15];
        } else {
            if (need == 2) out[used++] = '\\';
            out[used++] = (char)c;
        }
    }
    out[used++] = '"';
    out[used] = '\0';
    return 1;
}
