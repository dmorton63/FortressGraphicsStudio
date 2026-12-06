#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static wchar_t chosen_path[MAX_PATH];
static int cancel_dialog;
static BOOL WINAPI choose_for_test(LPOPENFILENAMEW dialog)
{
    if (cancel_dialog) return FALSE;
    wcscpy(dialog->lpstrFile, chosen_path);
    return TRUE;
}

#define GetOpenFileNameW choose_for_test
#define GetSaveFileNameW choose_for_test
#include "../platform/win32/files.c"

void klog(const char *fmt, ...) { (void)fmt; }

int main(void)
{
    wchar_t temp[MAX_PATH], directory[MAX_PATH], scene_path[MAX_PATH], obj_path[MAX_PATH];
    assert(GetTempPathW(MAX_PATH, temp));
    assert(GetTempFileNameW(temp, L"FST", 0, directory));
    assert(DeleteFileW(directory) && CreateDirectoryW(directory, NULL));
    assert(swprintf(scene_path, MAX_PATH, L"%ls\\test.fscene", directory) > 0);
    assert(swprintf(obj_path, MAX_PATH, L"%ls\\m\u00e9sh.v1.obj", directory) > 0);
    struct scene scene, before;
    char message[128];
    scene_reset(&scene);
    scene.animate = 0;
    strcpy(scene.materials[0].name, "Custom");
    scene.materials[0].base_color = 0xabcdef;
    scene.objects[0].x = -321;
    scene.camera_distance = 1234;
    before = scene;
    wcscpy(chosen_path, scene_path);
    assert(platform_scene_file(PLATFORM_SAVE_SCENE, &scene, message, sizeof(message)) == 1);
    scene_reset(&scene);
    assert(platform_scene_file(PLATFORM_OPEN_SCENE, &scene, message, sizeof(message)) == 1);
    assert(!memcmp(&scene, &before, sizeof(scene)));

    wcscpy(chosen_path, obj_path);
    FILE *obj = _wfopen(obj_path, L"wb");
    assert(obj);
    assert(fputs("v -1 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n", obj) >= 0);
    assert(fclose(obj) == 0);
    int objects = scene_count(&scene);
    assert(platform_scene_file(PLATFORM_IMPORT_MESH, &scene, message, sizeof(message)) == 1);
    assert(scene_count(&scene) == objects + 1 && mesh_count() == 1);
    assert(scene_selected(&scene)->kind == OBJECT_MESH && mesh_find("m_sh.v1") == 0);
    assert(platform_scene_file(PLATFORM_IMPORT_MESH, &scene, message, sizeof(message)) == -1);
    assert(scene_count(&scene) == objects + 1 && mesh_count() == 1);

    wcscpy(chosen_path, scene_path);
    assert(platform_scene_file(PLATFORM_SAVE_SCENE, &scene, message, sizeof(message)) == 1);
    before = scene;
    assert(mesh_replace_pool(NULL, 0));
    scene_reset(&scene);
    assert(platform_scene_file(PLATFORM_OPEN_SCENE, &scene, message, sizeof(message)) == 1);
    assert(!memcmp(&scene, &before, sizeof(scene)) && mesh_count() == 1);

    cancel_dialog = 1;
    assert(platform_scene_file(PLATFORM_OPEN_SCENE, &scene, message, sizeof(message)) == 0);
    assert(!memcmp(&scene, &before, sizeof(scene)));
    cancel_dialog = 0;
    FILE *bad = _wfopen(scene_path, L"r+b");
    assert(bad && fputc('X', bad) != EOF && fclose(bad) == 0);
    assert(platform_scene_file(PLATFORM_OPEN_SCENE, &scene, message, sizeof(message)) == -1);
    assert(!memcmp(&scene, &before, sizeof(scene)) && mesh_count() == 1);
    assert(DeleteFileW(scene_path) && DeleteFileW(obj_path) && RemoveDirectoryW(directory));
    puts("Windows file operations passed (Unicode import, save/open, cancel, corrupt file)");
    return 0;
}
