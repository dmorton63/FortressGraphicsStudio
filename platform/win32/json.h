#ifndef STUDIO_JSON_H
#define STUDIO_JSON_H

#include <stddef.h>

#define JSON_MAX_TOKENS 1024
enum json_kind { JSON_OBJECT, JSON_ARRAY, JSON_STRING, JSON_VALUE };
struct json_token {
    enum json_kind kind;
    size_t start, end;
    int next;
    int count;
};
struct json_doc {
    const char *text;
    struct json_token tokens[JSON_MAX_TOKENS];
    int count;
};

int json_parse(struct json_doc *doc, const char *text);
int json_field(const struct json_doc *doc, int object, const char *name);
int json_string(const struct json_doc *doc, int token, char *out, size_t size);
int json_quote(const char *text, char *out, size_t size);

#endif
