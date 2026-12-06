/*
 * Windows host for Fortress Studio: a Win32 window that runs the portable engine.
 * Implements engine/platform.h and engine/input.h with Win32 messages and GDI.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <mmsystem.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "gfx.h"
#include "input.h"
#include "mesh.h"
#include "platform.h"
#include "scene.h"
#include "ui.h"
#include "util.h"
#include "ai.h"

#define DEFAULT_W 1280
#define DEFAULT_H 800
#define MIN_W 1100
#define MIN_H 720
#define MAX_W 1920
#define MAX_H 1200
#define KEY_QUEUE 64

static HWND window;
static int running = 1;
static int studio_ready;
static int pixel_scale = 1;
static int view_w;
static int view_h;
static uint32_t *front_buffer;
static BITMAPINFO bitmap_info;
static char exe_dir[MAX_PATH];
static FILE *log_file;
static struct scene studio_scene;

static struct mouse_state mouse;
static int key_queue[KEY_QUEUE];
static int key_head;
static int key_tail;
static int wheel_remainder;

/* ---------- Platform services ---------- */

void klog(const char *fmt, ...)
{
    char line[256];
    va_list args;
    va_start(args, fmt);
    k_vformat(line, sizeof(line), fmt, args);
    va_end(args);
    if (log_file != NULL) {
        fputs(line, log_file);
        fputc('\n', log_file);
        fflush(log_file);
    }
    OutputDebugStringA(line);
    OutputDebugStringA("\n");
}

const char *platform_name(void)
{
    return "Windows";
}

uint64_t platform_free_memory(void)
{
    MEMORYSTATUSEX status;
    status.dwLength = sizeof(status);
    return GlobalMemoryStatusEx(&status) ? status.ullAvailPhys : 0;
}

const char *platform_quit_label(void)
{
    return "Exit";
}

const char *platform_restart_label(void)
{
    return "Restart Studio";
}

void platform_quit(void)
{
    klog("APP exit requested");
    running = 0;
    PostQuitMessage(0);
}

void platform_restart(void)
{
    char path[MAX_PATH];
    STARTUPINFOA startup;
    PROCESS_INFORMATION process;
    klog("APP restart requested");
    GetModuleFileNameA(NULL, path, sizeof(path));
    ZeroMemory(&startup, sizeof(startup));
    startup.cb = sizeof(startup);
    if (CreateProcessA(path, NULL, NULL, NULL, FALSE, 0, NULL, exe_dir, &startup, &process)) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    } else {
        klog("APP restart failed: error %u", (unsigned int)GetLastError());
    }
    platform_quit();
}

int platform_native_cursor(void)
{
    return 1;
}

/* ---------- Input ---------- */

const struct mouse_state *input_mouse(void)
{
    return &mouse;
}

int input_next_key(void)
{
    if (key_head == key_tail) return KEY_NONE;
    int key = key_queue[key_tail];
    key_tail = (key_tail + 1) % KEY_QUEUE;
    return key;
}

void input_end_frame(void)
{
    mouse.dx = 0;
    mouse.dy = 0;
    mouse.wheel = 0;
    mouse.left_pressed = 0;
    mouse.left_released = 0;
}

static void push_key(int key)
{
    int next = (key_head + 1) % KEY_QUEUE;
    if (next == key_tail) return;
    key_queue[key_head] = key;
    key_head = next;
}

static void mouse_moved(LPARAM lparam)
{
    int x = GET_X_LPARAM(lparam) / pixel_scale;
    int y = GET_Y_LPARAM(lparam) / pixel_scale;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= view_w) x = view_w - 1;
    if (y >= view_h) y = view_h - 1;
    mouse.dx += x - mouse.x;
    mouse.dy += y - mouse.y;
    mouse.x = x;
    mouse.y = y;
}

/* ---------- Framebuffer ---------- */

static void resize_framebuffer(int client_w, int client_h)
{
    int w = client_w / pixel_scale;
    int h = client_h / pixel_scale;
    if (w < 1 || h < 1) return;
    if (w > MAX_W) w = MAX_W;
    if (h > MAX_H) h = MAX_H;
    if (w == view_w && h == view_h && front_buffer != NULL) return;

    uint32_t *buffer = realloc(front_buffer, (size_t)w * (size_t)h * sizeof(uint32_t));
    if (buffer == NULL) return;
    front_buffer = buffer;
    view_w = w;
    view_h = h;
    gfx_init(front_buffer, (uint32_t)w, (uint32_t)h, (uint64_t)w * 4);

    ZeroMemory(&bitmap_info, sizeof(bitmap_info));
    bitmap_info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmap_info.bmiHeader.biWidth = w;
    bitmap_info.bmiHeader.biHeight = -h; /* top-down rows */
    bitmap_info.bmiHeader.biPlanes = 1;
    bitmap_info.bmiHeader.biBitCount = 32;
    bitmap_info.bmiHeader.biCompression = BI_RGB;

    if (studio_ready) ui_resize();
    klog("WINDOW %dx%d logical, scale %d", w, h, pixel_scale);
}

static void blit(HDC dc)
{
    RECT client;
    GetClientRect(window, &client);
    int out_w = view_w * pixel_scale;
    int out_h = view_h * pixel_scale;
    SetStretchBltMode(dc, COLORONCOLOR);
    StretchDIBits(dc, 0, 0, out_w, out_h, 0, 0, view_w, view_h, front_buffer, &bitmap_info,
                  DIB_RGB_COLORS, SRCCOPY);
    /* Clear any strip the integer scale leaves uncovered. */
    if (client.right > out_w) PatBlt(dc, out_w, 0, client.right - out_w, client.bottom, BLACKNESS);
    if (client.bottom > out_h) PatBlt(dc, 0, out_h, out_w, client.bottom - out_h, BLACKNESS);
}

/* ---------- Window ---------- */

static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_SIZE:
        if (wparam != SIZE_MINIMIZED) resize_framebuffer(LOWORD(lparam), HIWORD(lparam));
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *info = (MINMAXINFO *)lparam;
        RECT r = {0, 0, MIN_W * pixel_scale, MIN_H * pixel_scale};
        AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
        info->ptMinTrackSize.x = r.right - r.left;
        info->ptMinTrackSize.y = r.bottom - r.top;
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        if (front_buffer != NULL) blit(dc);
        EndPaint(hwnd, &paint);
        return 0;
    }
    case WM_MOUSEMOVE:
        mouse_moved(lparam);
        return 0;
    case WM_LBUTTONDOWN:
        mouse_moved(lparam);
        mouse.left = 1;
        mouse.left_pressed = 1;
        SetCapture(hwnd);
        return 0;
    case WM_LBUTTONUP:
        mouse_moved(lparam);
        mouse.left = 0;
        mouse.left_released = 1;
        if (!mouse.right) ReleaseCapture();
        return 0;
    case WM_RBUTTONDOWN:
        mouse.right = 1;
        SetCapture(hwnd);
        return 0;
    case WM_RBUTTONUP:
        mouse.right = 0;
        if (!mouse.left) ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED:
        if (mouse.left) {
            mouse.left_released = 1;
            mouse.left_pressed = 0;
        }
        mouse.left = mouse.right = 0;
        return 0;
    case WM_KILLFOCUS:
        if (mouse.left) mouse.left_released = 1;
        mouse.left = mouse.right = mouse.left_pressed = 0;
        mouse.dx = mouse.dy = mouse.wheel = 0;
        wheel_remainder = 0;
        key_tail = key_head;
        if (GetCapture() == hwnd) ReleaseCapture();
        return 0;
    case WM_MOUSEWHEEL: {
        POINT point = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        ScreenToClient(hwnd, &point);
        mouse_moved(MAKELPARAM(point.x, point.y));
        wheel_remainder += GET_WHEEL_DELTA_WPARAM(wparam);
        mouse.wheel += wheel_remainder / WHEEL_DELTA;
        wheel_remainder %= WHEEL_DELTA;
        return 0;
    }
    case WM_KEYDOWN:
        switch (wparam) {
        case VK_UP: push_key(KEY_UP); return 0;
        case VK_DOWN: push_key(KEY_DOWN); return 0;
        case VK_LEFT: push_key(KEY_LEFT); return 0;
        case VK_RIGHT: push_key(KEY_RIGHT); return 0;
        case VK_DELETE: push_key(KEY_DELETE); return 0;
        case VK_F1: push_key(KEY_F1); return 0;
        default: break;
        }
        break;
    case WM_CHAR:
        if (wparam == '\r') push_key(KEY_ENTER);
        else if (wparam == 8 || wparam == '\t' || wparam == 27) push_key((int)wparam);
        else if (wparam >= 32 && wparam < 127) push_key((int)wparam);
        return 0;
    case WM_DESTROY:
        running = 0;
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcA(hwnd, message, wparam, lparam);
}

static void choose_scale(int *client_w, int *client_h)
{
    HDC screen = GetDC(NULL);
    int dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(NULL, screen);
    RECT work;
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0);
    int work_w = work.right - work.left;
    int work_h = work.bottom - work.top - 40;

    pixel_scale = (dpi + 48) / 96;
    if (pixel_scale < 1) pixel_scale = 1;
    while (pixel_scale > 1 && (DEFAULT_W * pixel_scale > work_w || DEFAULT_H * pixel_scale > work_h)) {
        pixel_scale--;
    }
    *client_w = DEFAULT_W * pixel_scale;
    *client_h = DEFAULT_H * pixel_scale;
    if (*client_w > work_w) *client_w = work_w;
    if (*client_h > work_h) *client_h = work_h;
    klog("DISPLAY dpi %d, work area %dx%d, pixel scale %d", dpi, work_w, work_h, pixel_scale);
}

/* ---------- Startup ---------- */

static void find_exe_dir(void)
{
    GetModuleFileNameA(NULL, exe_dir, sizeof(exe_dir));
    char *slash = strrchr(exe_dir, '\\');
    if (slash != NULL) *slash = '\0';
}

static void open_log(void)
{
    char path[MAX_PATH + 16];
    snprintf(path, sizeof(path), "%s\\studio.log", exe_dir);
    log_file = fopen(path, "w");
}

/* Loads every assets\*.obj next to the executable as a mesh named after the file. */
static void load_mesh_assets(void)
{
    char pattern[MAX_PATH + 32];
    WIN32_FIND_DATAA found;
    snprintf(pattern, sizeof(pattern), "%s\\assets\\*.obj", exe_dir);
    HANDLE search = FindFirstFileA(pattern, &found);
    if (search == INVALID_HANDLE_VALUE) {
        klog("ASSETS none found in %s\\assets", exe_dir);
        return;
    }
    do {
        char path[MAX_PATH * 2];
        snprintf(path, sizeof(path), "%s\\assets\\%s", exe_dir, found.cFileName);
        FILE *file = fopen(path, "rb");
        if (file == NULL) continue;
        fseek(file, 0, SEEK_END);
        long size = ftell(file);
        fseek(file, 0, SEEK_SET);
        char *text = size > 0 ? malloc((size_t)size) : NULL;
        if (text != NULL && fread(text, 1, (size_t)size, file) == (size_t)size) {
            char name[MESH_NAME_LEN];
            size_t len = strlen(found.cFileName) - 4;
            if (len > sizeof(name) - 1) len = sizeof(name) - 1;
            for (size_t i = 0; i < len; i++) name[i] = k_tolower(found.cFileName[i]);
            name[len] = '\0';
            mesh_load_obj(name, text, (size_t)size);
        }
        free(text);
        fclose(file);
    } while (FindNextFileA(search, &found));
    FindClose(search);
}

static void pump_messages(void)
{
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) running = 0;
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command_line, int show)
{
    (void)previous;
    (void)command_line;
    SetProcessDPIAware();
    find_exe_dir();
    open_log();
    klog("==== Fortress Studio (Windows) ====");

    WNDCLASSA wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = window_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.lpszClassName = "FortressStudio";
    RegisterClassA(&wc);

    int client_w, client_h;
    choose_scale(&client_w, &client_h);
    RECT r = {0, 0, client_w, client_h};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    window = CreateWindowExA(0, wc.lpszClassName, "Fortress Studio", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                             CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, instance, NULL);
    if (window == NULL) {
        MessageBoxA(NULL, "Could not create the main window.", "Fortress Studio", MB_ICONERROR);
        return 1;
    }

    GetClientRect(window, &r);
    resize_framebuffer(r.right, r.bottom);
    load_mesh_assets();
    scene_reset(&studio_scene);
    ui_init(&studio_scene);
    studio_ready = 1;
    win32_ai_init(window);
    ShowWindow(window, show);

    timeBeginPeriod(1);
    LARGE_INTEGER frequency, now, next;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&next);
    const LONGLONG frame_ticks = frequency.QuadPart / 60;

    while (running) {
        pump_messages();
        if (!running) break;
        if (!IsIconic(window)) {
            ui_update();
            if (!running) break;
            ui_draw();
            gfx_present();
            HDC dc = GetDC(window);
            blit(dc);
            ReleaseDC(window, dc);
        }
        input_end_frame();

        next.QuadPart += frame_ticks;
        QueryPerformanceCounter(&now);
        if (now.QuadPart > next.QuadPart + frame_ticks) next = now;
        LONGLONG wait = next.QuadPart - now.QuadPart;
        if (wait > 0) Sleep((DWORD)(wait * 1000 / frequency.QuadPart));
    }

    timeEndPeriod(1);
    klog("APP closed");
    if (log_file != NULL) fclose(log_file);
    return 0;
}
