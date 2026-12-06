#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#include "ai.h"
#include "ai_protocol.h"
#include "json.h"
#include "mesh.h"
#include "scene.h"
#include "util.h"

#define HTTP_LIMIT (128 * 1024)
#define MODEL_LIMIT 32

static HWND owner;
static HANDLE worker;
static int service_failed;
static int listing_models;
static char selected_model[128];
static char model_names[MODEL_LIMIT][128];
static int model_count;
static char request_body[16384];
static struct ai_response completed;
static char rejected_content[4096];
static struct ai_mesh_names request_meshes;

static int context_append(char *buffer, size_t capacity, size_t *used, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    int length = vsnprintf(buffer + *used, capacity - *used, fmt, args);
    va_end(args);
    if (length < 0 || (size_t)length >= capacity - *used) return 0;
    *used += (size_t)length;
    return 1;
}

void win32_ai_init(HWND window)
{
    owner = window;
}

static char *http_request(const wchar_t *method, const wchar_t *path, const char *body)
{
    char *result = NULL;
    HINTERNET session = WinHttpOpen(L"FortressStudio/0.1", WINHTTP_ACCESS_TYPE_NO_PROXY,
                                   WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    HINTERNET connection = NULL, request = NULL;
    DWORD status = 0, size = sizeof(status);
    if (!session) goto failure;
    if (!WinHttpSetTimeouts(session, 2000, 2000, 5000, 120000)) goto failure;
    connection = WinHttpConnect(session, L"127.0.0.1", 11434, 0);
    if (!connection) goto failure;
    request = WinHttpOpenRequest(connection, method, path, NULL, WINHTTP_NO_REFERER,
                                 WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
    if (!request) goto failure;
    DWORD disabled = WINHTTP_DISABLE_REDIRECTS;
    if (!WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof(disabled))) goto failure;
    DWORD length = body ? (DWORD)strlen(body) : 0;
    if (!WinHttpSendRequest(request, body ? L"Content-Type: application/json\r\n" : NULL,
                           body ? (DWORD)-1 : 0, (void *)body, length, length, 0) ||
        !WinHttpReceiveResponse(request, NULL) ||
        !WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) goto failure;
    if (status != 200) {
        snprintf(completed.message, sizeof(completed.message), "Ollama HTTP error %lu. Check the selected model and Ollama server.",
                 (unsigned long)status);
        goto cleanup;
    }
    result = malloc(HTTP_LIMIT + 1);
    if (!result) {
        strcpy(completed.message, "Not enough memory for the Ollama response.");
        goto cleanup;
    }
    DWORD used = 0;
    for (;;) {
        DWORD bytes = 0;
        if (used == HTTP_LIMIT) {
            char extra;
            if (!WinHttpReadData(request, &extra, 1, &bytes)) goto failure;
            if (bytes) {
                strcpy(completed.message, "Ollama response exceeds 128 KiB; nothing was applied.");
                free(result);
                result = NULL;
                goto cleanup;
            }
            break;
        }
        if (!WinHttpReadData(request, result + used, HTTP_LIMIT - used, &bytes)) goto failure;
        if (!bytes) break;
        used += bytes;
    }
    if (memchr(result, '\0', used)) {
        strcpy(completed.message, "Ollama returned invalid JSON containing a NUL byte.");
        free(result);
        result = NULL;
        goto cleanup;
    }
    result[used] = '\0';
    goto cleanup;
failure:
    snprintf(completed.message, sizeof(completed.message),
             "Cannot reach local Ollama (Windows error %lu). Start Ollama on Windows, then choose a model.",
             (unsigned long)GetLastError());
    free(result);
    result = NULL;
cleanup:
    if (request) WinHttpCloseHandle(request);
    if (connection) WinHttpCloseHandle(connection);
    if (session) WinHttpCloseHandle(session);
    return result;
}

static DWORD WINAPI run_request(void *unused)
{
    (void)unused;
    char *text = http_request(listing_models ? L"GET" : L"POST",
                              listing_models ? L"/api/tags" : L"/api/chat",
                              listing_models ? NULL : request_body);
    if (!text) return 0;
    struct json_doc doc;
    int valid = json_parse(&doc, text);
    if (listing_models) {
        int models = valid ? json_field(&doc, 0, "models") : -1;
        model_count = 0;
        if (models >= 0 && doc.tokens[models].kind == JSON_ARRAY &&
            doc.tokens[models].count <= MODEL_LIMIT) {
            valid = 1;
            for (int i = models + 1; i < doc.tokens[models].next; i = doc.tokens[i].next) {
                if (!json_string(&doc, json_field(&doc, i, "name"), model_names[model_count],
                                 sizeof(model_names[0])) || !model_names[model_count][0]) {
                    valid = 0;
                    break;
                }
                model_count++;
            }
        } else valid = 0;
        if (!valid) {
            model_count = 0;
            strcpy(completed.message, "Invalid Ollama model list, or more than 32 installed models.");
        } else if (!model_count) {
            strcpy(completed.message, "No Ollama models installed. Run 'ollama pull qwen2.5:7b' on Windows, then choose a model.");
        }
    } else {
        int message = valid ? json_field(&doc, 0, "message") : -1;
        char content[4096] = {0};
        if (message < 0 || !json_string(&doc, json_field(&doc, message, "content"), content, sizeof(content)) ||
            !ai_parse_reply(content, &request_meshes, &completed)) {
            strcpy(completed.message, "Ollama returned an invalid or unsupported proposal. Nothing was applied; try again.");
            completed.commands[0] = '\0';
            strcpy(rejected_content, content);
        }
    }
    free(text);
    return 0;
}

static int start(char *message, size_t size)
{
    memset(&completed, 0, sizeof(completed));
    rejected_content[0] = '\0';
    worker = CreateThread(NULL, 0, run_request, NULL, 0, NULL);
    if (!worker) {
        snprintf(message, size, "Could not start Ollama worker (Windows error %lu).", (unsigned long)GetLastError());
        klog("%s", message);
        return 0;
    }
    k_strcpy(message, listing_models ? "Loading installed Ollama models..." : "Asking Ollama; the editor stays responsive.", size);
    return 1;
}

int platform_ai_configure(char *message, size_t size)
{
    if (service_failed) {
        k_strcpy(message, "Ollama worker failed; restart Studio to reconnect.", size);
        return 0;
    }
    if (worker) {
        k_strcpy(message, "Ollama is already busy. Wait for the current request.", size);
        return 0;
    }
    listing_models = 1;
    model_count = 0;
    return start(message, size);
}

int platform_ai_request(const char *prompt, const struct scene *scene, char *message, size_t size)
{
    if (service_failed) {
        k_strcpy(message, "Ollama worker failed; restart Studio to reconnect.", size);
        return 0;
    }
    if (!prompt || !scene || !prompt[0] || strlen(prompt) > 1024) {
        k_strcpy(message, "Ollama needs a nonempty prompt of at most 1024 characters.", size);
        klog("%s", message);
        return 0;
    }
    if (worker || !selected_model[0]) {
        k_strcpy(message, worker ? "Ollama is already busy." : "Choose an installed model from AI > Choose Ollama Model first.", size);
        return 0;
    }
    char context[8192];
    size_t used = 0;
    if (!context_append(context, sizeof(context), &used, "Selected object index: %d. Scene objects:\n", scene->selected)) goto context_full;
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        const struct scene_object *o = &scene->objects[i];
        if (!o->used) continue;
        const struct material *mat = scene_object_material(scene, o);
        if (!context_append(context, sizeof(context), &used,
                         "%d: %s (%s) at %d,%d,%d scale %d material %s\n", i, o->name,
                         scene_kind_name(o), o->x, o->y, o->z, o->scale, mat ? mat->name : "none")) goto context_full;
        if (o->kind == OBJECT_LIGHT && !context_append(context, sizeof(context), &used,
            "Light type %s intensity %d cone %d tilt %d heading %d shadows %s\n",
            o->spotlight ? "spot" : "point", o->intensity, o->cone, o->pitch * 360 / 256,
            o->angle * 360 / 256, o->cast_shadows ? "on" : "off")) goto context_full;
    }
    if (!context_append(context, sizeof(context), &used, "Available materials:")) goto context_full;
    for (int i = 0; i < SCENE_MAX_MATERIALS; i++) {
        if (scene->materials[i].used && !context_append(context, sizeof(context), &used,
            " %s", scene->materials[i].name)) goto context_full;
    }
    if (!context_append(context, sizeof(context), &used, "\nAvailable meshes:")) goto context_full;
    request_meshes.count = mesh_count();
    for (int i = 0; i < request_meshes.count; i++) {
        k_strcpy(request_meshes.names[i], mesh_get(i)->name, sizeof(request_meshes.names[i]));
        if (!context_append(context, sizeof(context), &used, " %s", request_meshes.names[i])) goto context_full;
    }
    if (!context_append(context, sizeof(context), &used, "\nUser request: %s", prompt)) goto context_full;

    char quoted_context[12288], quoted_model[256];
    if (!json_quote(context, quoted_context, sizeof(quoted_context)) ||
        !json_quote(selected_model, quoted_model, sizeof(quoted_model))) {
        k_strcpy(message, "Scene context is too large for Ollama.", size);
        klog("%s", message);
        return 0;
    }
    static const char system[] =
        "You are Fortress Studio's local scene assistant. Return JSON with answer (ASCII, max 450 characters) "
        "and commands (at most 16 strings, each max 79 ASCII characters). Each string is ONE COMPLETE command, "
        "for example \"create cube\", not separate \"create\" and \"cube\" strings. Commands are proposals requiring user approval. "
        "Say what you propose, never claim it has already been done. "
        "No shell, scripts, files, URLs or power commands. Allowed commands only: create cube|sphere|empty|light|MESHNAME; "
        "select OBJECTNAME; move X Y Z (absolute, each -10000..10000); scale 5..300; spin -16..16; "
        "rotate x|y|z -360..360; stretch x|y|z 10..1000; material MATERIALNAME; roughness 0..100; metallic 0..100; "
        "intensity 0..300; light point|spot; cone 10..160; shadows on|off; delete; duplicate; grid on|off; animate on|off. "
        "Lights start as point lights. light spot enables aiming; rotate x tilts from straight down, rotate y changes heading. "
        "Use existing object/material/mesh names exactly. create selects the new object. "
        "When asked to create or add an object, propose create TYPE even if objects of that type already exist. "
        "create takes a lowercase TYPE, never an object name: create cube is valid, create Cube_6 is invalid. "
        "Do not predict the names of newly created objects or select them; create already selects them. "
        "Explicitly select before editing existing objects. Do not invent commands. No explanations in command strings. "
        "For questions answer normally and use an empty commands array.";
    char quoted_system[4096];
    if (!json_quote(system, quoted_system, sizeof(quoted_system))) {
        k_strcpy(message, "Could not encode the Ollama instructions.", size);
        klog("%s", message);
        return 0;
    }
    static const char command_pattern[] =
        "^(create [a-z0-9_.-]+|select [A-Za-z0-9_.-]+|material [A-Za-z0-9_.-]+|"
        "move -?[0-9]+ -?[0-9]+ -?[0-9]+|"
        "(scale|spin|roughness|metallic|intensity|cone) -?[0-9]+|light (point|spot)|"
        "(rotate|stretch) [xyz] -?[0-9]+|delete|duplicate|(grid|animate|shadows) (on|off))$";
    char quoted_pattern[1024];
    if (!json_quote(command_pattern, quoted_pattern, sizeof(quoted_pattern))) {
        k_strcpy(message, "Could not encode the Ollama command grammar.", size);
        klog("%s", message);
        return 0;
    }
    int length = snprintf(request_body, sizeof(request_body),
        "{\"model\":%s,\"stream\":false,\"format\":{\"type\":\"object\","
        "\"properties\":{\"answer\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":450},"
        "\"commands\":{\"type\":\"array\",\"maxItems\":16,\"items\":{\"type\":\"string\",\"maxLength\":79,\"pattern\":%s}}},"
        "\"required\":[\"answer\",\"commands\"],\"additionalProperties\":false},"
        "\"options\":{\"temperature\":0,\"num_predict\":1024},"
        "\"messages\":[{\"role\":\"system\",\"content\":%s},"
        "{\"role\":\"user\",\"content\":\"Propose a red cube at position 100 20 0\"},"
        "{\"role\":\"assistant\",\"content\":\"{\\\"answer\\\":\\\"Proposed a red cube. Approve to create it.\\\","
        "\\\"commands\\\":[\\\"create cube\\\",\\\"material Red\\\",\\\"move 100 20 0\\\"]}\"},"
        "{\"role\":\"user\",\"content\":%s}]}",
        quoted_model, quoted_pattern, quoted_system, quoted_context);
    if (length < 0 || (size_t)length >= sizeof(request_body)) {
        k_strcpy(message, "Ollama request is too large.", size);
        klog("%s", message);
        return 0;
    }
    listing_models = 0;
    return start(message, size);
context_full:
    k_strcpy(message, "Scene context is too large for Ollama.", size);
    klog("%s", message);
    return 0;
}

int platform_ai_poll(struct ai_response *response)
{
    if (!worker) return 0;
    DWORD state = WaitForSingleObject(worker, 0);
    if (state == WAIT_TIMEOUT) return 0;
    if (state != WAIT_OBJECT_0) {
        CloseHandle(worker);
        worker = NULL;
        service_failed = 1;
        memset(response, 0, sizeof(*response));
        strcpy(response->message, "Could not read the Ollama worker status. Restart Studio to reconnect.");
        klog("%s", response->message);
        return 1;
    }
    CloseHandle(worker);
    worker = NULL;
    if (listing_models && model_count) {
        HMENU menu = model_count > 1 ? CreatePopupMenu() : NULL;
        if (model_count > 1 && !menu) {
            strcpy(completed.message, "Could not create the Ollama model chooser.");
        } else {
            int choice = 1;
            if (menu) {
                for (int i = 0; i < model_count; i++)
                    AppendMenuA(menu, MF_STRING, (UINT_PTR)i + 1, model_names[i]);
                POINT point;
                GetCursorPos(&point);
                choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY,
                                        point.x, point.y, 0, owner, NULL);
                DestroyMenu(menu);
            }
            if (choice > 0 && choice <= model_count) {
                strcpy(selected_model, model_names[choice - 1]);
                snprintf(completed.message, sizeof(completed.message), "Ollama model: %s. Type 'ask <request>'.", selected_model);
            } else strcpy(completed.message, "Model selection cancelled.");
        }
    }
    *response = completed;
    klog("AI Ollama: %s", response->message);
    if (rejected_content[0]) klog("AI rejected proposal: %s", rejected_content);
    return 1;
}

const char *platform_ai_status(void)
{
    return service_failed ? "error" : worker ? "busy" : selected_model[0] ? "Ollama" : "offline";
}
