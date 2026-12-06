#include "ai_protocol.h"
#include "json.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int parse_reply(const char *json, struct ai_response *response)
{
    const struct ai_mesh_names meshes = {1, {"custom"}};
    return ai_parse_reply(json, &meshes, response);
}

int main(void)
{
    struct ai_response response;
    assert(parse_reply("{\"answer\":\"Ready\\nfor approval\","
                          "\"commands\":[\"create cube\",\"move -10 20 30\",\"material Red\",\"scale 90\"]}", &response));
    assert(!strcmp(response.message, "Ready\nfor approval"));
    assert(!strcmp(response.commands, "create cube\nmove -10 20 30\nmaterial Red\nscale 90\n"));
    assert(parse_reply("{\"answer\":\"A cube has six faces.\",\"commands\":[]}", &response));
    assert(!response.commands[0]);

    const char *bad[] = {
        "{\"answer\":\"ok\",\"commands\":[\"shutdown\"]}",
        "{\"answer\":\"\",\"commands\":[]}",
        "{\"answer\":\"ok\",\"commands\":[\"create Cube_6\"]}",
        "{\"answer\":\"ok\",\"commands\":[\"ask send data\"]}",
        "{\"answer\":\"ok\",\"commands\":[\"create cube\\nshutdown\"]}",
        "{\"answer\":\"ok\",\"commands\":[\"move 99999999999999999999999 0 0\"]}",
        "{\"answer\":\"ok\",\"commands\":[\"scale 4\"]}",
        "{\"answer\":\"ok\",\"commands\":[\"stretch y 1001\"]}",
        "{\"answer\":\"ok\",\"commands\":[\"cone 9\"]}",
        "{\"answer\":\"ok\",\"commands\":[\"light directional\"]}",
        "{\"answer\":\"ok\",\"commands\":[\"shadows yes\"]}",
        "{\"answer\":\"ok\",\"commands\":[\"move 1 2 3 garbage\"]}",
        "{\"answer\":\"ok\",\"commands\":[\"rotate y 360.0\"]}",
        "{\"answer\":\"ok\",\"commands\":[\"create cube\",false]}",
        "{\"answer\":\"ok\",\"commands\":{}}",
        "{\"answer\":\"ok\",\"commands\":[],\"commands\":[\"delete\"]}",
        "{\"answer\":\"ok\\u0000hidden\",\"commands\":[]}",
        "{\"answer\":\"ok\",\"commands\":[],}",
        "{\"answer\":\"ok\",\"commands\":[]} trailing",
        "{\"answer\":\"ok\",\"commands\":[\"create cube\",]}",
        "{\"answer\":\"ok\",\"commands\":[]",
    };
    struct ai_response before = response;
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        assert(!parse_reply(bad[i], &response));
        assert(!memcmp(&before, &response, sizeof(response)));
    }

    char many[1024] = "{\"answer\":\"ok\",\"commands\":[";
    for (int i = 0; i < 17; i++) strcat(many, i ? ",\"create cube\"" : "\"create cube\"");
    strcat(many, "]}");
    assert(!parse_reply(many, &response));
    assert(parse_reply("{\"answer\":\"Custom mesh\",\"commands\":[\"create custom\"]}", &response));
    assert(parse_reply("{\"answer\":\"Spotlight\",\"commands\":[\"light spot\",\"cone 45\",\"shadows on\",\"rotate x 30\"]}", &response));

    struct json_doc doc;
    char quoted[80], decoded[80];
    assert(json_quote("quotes \" slash \\ newline\n\t", quoted, sizeof(quoted)));
    assert(json_parse(&doc, quoted) && json_string(&doc, 0, decoded, sizeof(decoded)));
    assert(!strcmp(decoded, "quotes \" slash \\ newline\n\t"));
    assert(!json_quote("large", quoted, 4));
    assert(json_parse(&doc, "{\"unknown\":{\"a\":[1,true,null]},\"answer\":\"ok\"}"));
    assert(json_string(&doc, json_field(&doc, 0, "answer"), decoded, sizeof(decoded)));
    assert(!strcmp(decoded, "ok"));
    const char *invalid_json[] = {"", "\"", "\"\\", "\"\\u", "\"\\u0", "\"\\q\"", "[01]",
                                  "[1e]", "[1.]", "[+1]", "{\"a\"}", "[true false]", "{}[]"};
    for (size_t i = 0; i < sizeof(invalid_json) / sizeof(invalid_json[0]); i++)
        assert(!json_parse(&doc, invalid_json[i]));
    puts("AI protocol tests passed");
    return 0;
}
