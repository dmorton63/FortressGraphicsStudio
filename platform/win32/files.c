#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "platform.h"
#include "mesh.h"
#include "scene.h"
#include "scene_file.h"
#include "util.h"

#define OBJ_FILE_LIMIT (16u * 1024u * 1024u)

static int choose_file(enum platform_file_action action, wchar_t *path, char *message, size_t size)
{
    OPENFILENAMEW dialog;
    ZeroMemory(&dialog, sizeof(dialog));
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = GetActiveWindow();
    dialog.lpstrFile = path;
    dialog.nMaxFile = MAX_PATH;
    dialog.lpstrFilter = action == PLATFORM_IMPORT_MESH ?
        L"Wavefront OBJ (*.obj)\0*.obj\0\0" : L"Fortress Scene (*.fscene)\0*.fscene\0\0";
    dialog.lpstrDefExt = action == PLATFORM_IMPORT_MESH ? L"obj" : L"fscene";
    dialog.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST |
                   (action == PLATFORM_SAVE_SCENE ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (GetCapture() == dialog.hwndOwner) ReleaseCapture();
    BOOL chosen = action == PLATFORM_SAVE_SCENE ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog);
    if (chosen) return 1;
    DWORD error = CommDlgExtendedError();
    if (!error) return 0;
    snprintf(message, size, "File dialog failed (error %lu).", (unsigned long)error);
    return -1;
}

static void *read_file(const wchar_t *path, size_t limit, size_t *length, char *message, size_t size)
{
    FILE *file = _wfopen(path, L"rb");
    if (!file) {
        k_strcpy(message, "Could not open the selected file.", size);
        return NULL;
    }
    void *data = NULL;
    if (fseek(file, 0, SEEK_END) != 0) goto failure;
    long bytes = ftell(file);
    if (bytes <= 0 || (size_t)bytes > limit) {
        k_strcpy(message, "File is empty or exceeds the supported size limit.", size);
        fclose(file);
        return NULL;
    }
    if (fseek(file, 0, SEEK_SET) != 0) goto failure;
    data = malloc((size_t)bytes);
    if (!data) {
        k_strcpy(message, "Not enough memory to read the selected file.", size);
        fclose(file);
        return NULL;
    }
    if (fread(data, 1, (size_t)bytes, file) != (size_t)bytes) goto failure;
    if (fclose(file) != 0) {
        k_strcpy(message, "Could not finish reading the selected file.", size);
        free(data);
        return NULL;
    }
    *length = (size_t)bytes;
    return data;
failure:
    k_strcpy(message, "Could not read the selected file.", size);
    free(data);
    fclose(file);
    return NULL;
}

static int save_file(const wchar_t *path, const struct scene *scene, char *message, size_t size)
{
    size_t length = scene_file_size(scene), written = 0;
    if (!length) {
        k_strcpy(message, "Scene has unsupported values; cannot save.", size);
        return -1;
    }
    void *data = malloc(length);
    if (!data) {
        k_strcpy(message, "Not enough memory to save the scene.", size);
        return -1;
    }
    if (!scene_file_encode(scene, data, length, &written) || written != length) {
        free(data);
        k_strcpy(message, "Could not encode the scene.", size);
        return -1;
    }
    wchar_t directory[MAX_PATH], temp[MAX_PATH];
    wcscpy(directory, path);
    wchar_t *slash = wcsrchr(directory, L'\\');
    if (!slash) {
        free(data);
        k_strcpy(message, "Save requires an absolute file path.", size);
        return -1;
    }
    slash[1] = L'\0';
    if (!GetTempFileNameW(directory, L"FST", 0, temp)) {
        free(data);
        k_strcpy(message, "Could not create a temporary scene file.", size);
        return -1;
    }
    HANDLE file = CreateFileW(temp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD bytes = 0;
    int ok = file != INVALID_HANDLE_VALUE &&
             WriteFile(file, data, (DWORD)length, &bytes, NULL) && bytes == length &&
             FlushFileBuffers(file);
    if (file != INVALID_HANDLE_VALUE && !CloseHandle(file)) ok = 0;
    free(data);
    if (ok) ok = MoveFileExW(temp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok) {
        DWORD error = GetLastError();
        if (!DeleteFileW(temp)) klog("FILE temporary cleanup failed: %u", (unsigned int)GetLastError());
        snprintf(message, size, "Could not save scene (Windows error %lu); previous file preserved.", (unsigned long)error);
        return -1;
    }
    k_strcpy(message, "Scene saved (including mesh geometry).", size);
    return 1;
}

static int import_mesh(const wchar_t *path, struct scene *scene, char *message, size_t size)
{
    if (scene_count(scene) == SCENE_MAX_OBJECTS) {
        k_strcpy(message, "Scene is full; delete an object before importing.", size);
        return -1;
    }
    size_t length;
    void *data = read_file(path, OBJ_FILE_LIMIT, &length, message, size);
    if (!data) return -1;
    const wchar_t *base = wcsrchr(path, L'\\');
    base = base ? base + 1 : path;
    const wchar_t *dot = wcsrchr(base, L'.');
    size_t base_length = dot ? (size_t)(dot - base) : wcslen(base);
    char name[MESH_NAME_LEN];
    size_t n = 0;
    while (n < base_length && n < sizeof(name) - 1) {
        wchar_t c = base[n];
        int valid = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
                    (c >= L'0' && c <= L'9') || c == L'_' || c == L'-' || c == L'.';
        name[n] = valid ? k_tolower((char)c) : '_';
        n++;
    }
    name[n] = '\0';
    if (!name[0]) k_strcpy(name, "imported", sizeof(name));
    if (mesh_find(name) >= 0) {
        free(data);
        k_strcpy(message, "A mesh with that name already exists; rename the OBJ file.", size);
        return -1;
    }
    int mesh = mesh_load_obj(name, data, length);
    free(data);
    if (mesh < 0) {
        k_strcpy(message, "Invalid OBJ or mesh capacity exceeded (8 meshes, 4096 vertices/faces total).", size);
        return -1;
    }
    int material = 0;
    struct scene_object *selected = scene_selected(scene);
    if (selected) material = selected->material;
    if (scene_add_mesh(scene, mesh, material) < 0) {
        k_strcpy(message, "Mesh loaded, but could not add an object.", size);
        return -1;
    }
    snprintf(message, size, "Imported mesh '%s' and added it to the scene.", name);
    return 1;
}

int platform_scene_file(enum platform_file_action action, struct scene *scene,
                        char *message, size_t size)
{
    wchar_t path[MAX_PATH] = {0};
    int result = choose_file(action, path, message, size);
    if (result <= 0) {
        if (result < 0) klog("FILE %s", message);
        return result;
    }
    if (action == PLATFORM_SAVE_SCENE) {
        result = save_file(path, scene, message, size);
    } else if (action == PLATFORM_IMPORT_MESH) {
        result = import_mesh(path, scene, message, size);
    } else {
        size_t length;
        void *data = read_file(path, SCENE_FILE_MAX_SIZE, &length, message, size);
        if (!data) result = -1;
        else {
            result = scene_file_decode(scene, data, length) ? 1 : -1;
            free(data);
            k_strcpy(message, result > 0 ? "Scene opened." : "Invalid or damaged scene file; current scene unchanged.", size);
        }
    }
    klog("FILE %s", message);
    return result;
}
