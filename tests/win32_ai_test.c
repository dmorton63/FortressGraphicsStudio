#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ai.h"
#include "platform.h"
#include "scene.h"
#include "util.h"

void klog(const char *fmt, ...)
{
    char line[4096];
    va_list args;
    va_start(args, fmt);
    k_vformat(line, sizeof(line), fmt, args);
    va_end(args);
    puts(line);
}

static struct ai_response wait_for_response(void)
{
    struct ai_response response;
    ULONGLONG start = GetTickCount64();
    while (!platform_ai_poll(&response)) {
        assert(GetTickCount64() - start < 150000);
        Sleep(20);
    }
    return response;
}

int main(void)
{
    struct scene scene, before;
    char message[128];
    win32_ai_init(NULL);
    assert(platform_ai_configure(message, sizeof(message)));
    struct ai_response response = wait_for_response();
    assert(!strcmp(platform_ai_status(), "Ollama"));
    scene_reset(&scene);
    before = scene;
    assert(platform_ai_request("Add one NEW additional red cube at position 100 20 0. Do not edit existing objects.",
                               &scene, message, sizeof(message)));
    assert(!platform_ai_request("second request", &scene, message, sizeof(message)));
    assert(!strcmp(platform_ai_status(), "busy"));
    response = wait_for_response();
    puts(response.message);
    puts(response.commands);
    assert(response.commands[0]);
    assert(strstr(response.commands, "create cube\n"));
    assert(!memcmp(&scene, &before, sizeof(scene)));
    assert(platform_ai_request("Select Light_4 and make it a spotlight with a 45 degree cone and shadows off.",
                               &scene, message, sizeof(message)));
    response = wait_for_response();
    puts(response.message);
    puts(response.commands);
    assert(strstr(response.commands, "light spot\n"));
    assert(strstr(response.commands, "cone 45\n"));
    assert(strstr(response.commands, "shadows off\n"));
    assert(!memcmp(&scene, &before, sizeof(scene)));
    puts("Real Windows Ollama integration passed (scene unchanged before approval)");
    return 0;
}
