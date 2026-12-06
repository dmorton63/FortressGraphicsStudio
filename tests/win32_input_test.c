#define WinMain studio_win_main
#include "../platform/win32/main.c"
#undef WinMain
#include <assert.h>

int main(void)
{
    SetProcessDPIAware();
    WNDCLASSA wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = window_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "FortressInputTest";
    assert(RegisterClassA(&wc));
    window = CreateWindowA(wc.lpszClassName, "Input test", WS_OVERLAPPEDWINDOW,
                           100, 100, 1280, 800, NULL, NULL, wc.hInstance, NULL);
    assert(window);
    RECT client;
    assert(GetClientRect(window, &client));
    resize_framebuffer(client.right, client.bottom);
    POINT point = {400, 300};
    assert(ClientToScreen(window, &point));
    LPARAM pos = MAKELPARAM(point.x, point.y);
    window_proc(window, WM_MOUSEWHEEL, MAKEWPARAM(0, 60), pos);
    assert(mouse.wheel == 0 && mouse.x == 400 && mouse.y == 300);
    input_end_frame();
    window_proc(window, WM_MOUSEWHEEL, MAKEWPARAM(0, 60), pos);
    assert(mouse.wheel == 1);
    input_end_frame();
    window_proc(window, WM_MOUSEWHEEL, MAKEWPARAM(0, (WORD)-60), pos);
    assert(mouse.wheel == 0);
    input_end_frame();
    window_proc(window, WM_MOUSEWHEEL, MAKEWPARAM(0, (WORD)-60), pos);
    assert(mouse.wheel == -1);
    input_end_frame();
    pixel_scale = 2;
    resize_framebuffer(client.right, client.bottom);
    window_proc(window, WM_MOUSEWHEEL, MAKEWPARAM(0, 120), pos);
    assert(mouse.wheel == 1 && mouse.x == 200 && mouse.y == 150);
    input_end_frame();
    pixel_scale = 1;
    resize_framebuffer(client.right, client.bottom);

    window_proc(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(400, 300));
    window_proc(window, WM_LBUTTONUP, 0, MAKELPARAM(400, 300));
    assert(!mouse.left && mouse.left_pressed && mouse.left_released);
    input_end_frame();
    window_proc(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(400, 300));
    window_proc(window, WM_KILLFOCUS, 0, 0);
    assert(!mouse.left && !mouse.left_pressed && mouse.left_released);
    input_end_frame();
    window_proc(window, WM_MOUSEWHEEL, MAKEWPARAM(0, 60), pos);
    window_proc(window, WM_KILLFOCUS, 0, 0);
    window_proc(window, WM_MOUSEWHEEL, MAKEWPARAM(0, 60), pos);
    assert(mouse.wheel == 0);
    DestroyWindow(window);
    free(front_buffer);
    puts("Windows input tests passed (partial wheel deltas, fast clicks, focus loss)");
    return 0;
}
