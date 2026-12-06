#include "ai_protocol.h"
#include "json.h"
#include <stdlib.h>
#include <string.h>

static int number(const char *text, int lo, int hi)
{
    char *end;
    long n = strtol(text, &end, 10);
    return *text && !*end && n >= lo && n <= hi;
}

static int command_allowed(const char *text, const struct ai_mesh_names *meshes)
{
    char copy[80];
    if (strlen(text) >= sizeof(copy)) return 0;
    strcpy(copy, text);
    char *words[6];
    int count = 0;
    char *p = copy;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        if (count == 6) return 0;
        words[count++] = p;
        while (*p && *p != ' ') {
            if ((unsigned char)*p < 33 || (unsigned char)*p > 126) return 0;
            p++;
        }
        if (*p) *p++ = '\0';
    }
    if (!count) return 0;
    const char *v = words[0];
    if (!strcmp(v, "delete") || !strcmp(v, "duplicate")) return count == 1;
    if (!strcmp(v, "create")) {
        if (count != 2) return 0;
        if (!strcmp(words[1], "cube") || !strcmp(words[1], "sphere") ||
            !strcmp(words[1], "empty") || !strcmp(words[1], "light")) return 1;
        for (int i = 0; i < meshes->count; i++)
            if (!strcmp(words[1], meshes->names[i])) return 1;
        return 0;
    }
    if (!strcmp(v, "select") || !strcmp(v, "material")) {
        return count == 2 && strlen(words[1]) < 24;
    }
    if (!strcmp(v, "move")) {
        return count == 4 && number(words[1], -10000, 10000) &&
               number(words[2], -10000, 10000) && number(words[3], -10000, 10000);
    }
    if (!strcmp(v, "grid") || !strcmp(v, "animate") || !strcmp(v, "shadows")) {
        return count == 2 && (!strcmp(words[1], "on") || !strcmp(words[1], "off"));
    }
    if (!strcmp(v, "light")) {
        return count == 2 && (!strcmp(words[1], "point") || !strcmp(words[1], "spot"));
    }
    if (!strcmp(v, "rotate") || !strcmp(v, "stretch")) {
        return count == 3 && strlen(words[1]) == 1 && strchr("xyz", words[1][0]) &&
               number(words[2], !strcmp(v, "rotate") ? -360 : 10,
                               !strcmp(v, "rotate") ? 360 : 1000);
    }
    if (count != 2) return 0;
    if (!strcmp(v, "scale")) return number(words[1], 5, 300);
    if (!strcmp(v, "spin")) return number(words[1], -16, 16);
    if (!strcmp(v, "roughness") || !strcmp(v, "metallic")) return number(words[1], 0, 100);
    if (!strcmp(v, "intensity")) return number(words[1], 0, 300);
    if (!strcmp(v, "cone")) return number(words[1], 10, 160);
    return 0;
}

int ai_parse_reply(const char *json, const struct ai_mesh_names *meshes, struct ai_response *response)
{
    struct json_doc doc;
    struct ai_response parsed = {{0}, {0}};
    if (!meshes || meshes->count < 0 || meshes->count > MESH_MAX) return 0;
    if (!json_parse(&doc, json) || doc.tokens[0].kind != JSON_OBJECT ||
        !json_string(&doc, json_field(&doc, 0, "answer"), parsed.message, sizeof(parsed.message)) ||
        !parsed.message[0]) return 0;
    int commands = json_field(&doc, 0, "commands");
    if (commands < 0 || doc.tokens[commands].kind != JSON_ARRAY || doc.tokens[commands].count > 16) return 0;
    size_t used = 0;
    for (int i = commands + 1; i < doc.tokens[commands].next; i = doc.tokens[i].next) {
        char line[80];
        if (!json_string(&doc, i, line, sizeof(line)) || !command_allowed(line, meshes)) return 0;
        size_t len = strlen(line);
        if (used + len + 2 > sizeof(parsed.commands)) return 0;
        memcpy(parsed.commands + used, line, len);
        used += len;
        parsed.commands[used++] = '\n';
    }
    parsed.commands[used] = '\0';
    *response = parsed;
    return 1;
}
