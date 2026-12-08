#include "scene_file.h"
#include "mesh.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

void klog(const char *fmt, ...) { (void)fmt; }

static unsigned char file[SCENE_FILE_MAX_SIZE], bad[SCENE_FILE_MAX_SIZE];
static unsigned char snapshot[SCENE_FILE_MAX_SIZE], roundtrip[SCENE_FILE_MAX_SIZE];
static char large_obj[150000];

static void u32(unsigned char *p, uint32_t v)
{
    for (int i = 0; i < 4; i++) p[i] = (unsigned char)(v >> (8 * i));
}

static void fix_crc(unsigned char *p, size_t n)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = 16; i < n; i++) {
        crc ^= p[i];
        for (int j = 0; j < 8; j++)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    u32(p + 12, ~crc);
}

static void unchanged(const struct scene *scene, const struct scene *before,
                      size_t snapshot_size)
{
    size_t n = 0;
    assert(memcmp(scene, before, sizeof(*scene)) == 0);
    assert(scene_file_encode(scene, roundtrip, sizeof(roundtrip), &n));
    assert(n == snapshot_size && memcmp(snapshot, roundtrip, n) == 0);
}

static void reject_field(struct scene *scene, const struct scene *before, size_t n,
                         size_t offset, uint32_t value)
{
    memcpy(bad, file, n);
    u32(bad + offset, value);
    fix_crc(bad, n);
    assert(!scene_file_decode(scene, bad, n));
    unchanged(scene, before, n);
}

static void append(char *buf, size_t *n, const char *text)
{
    size_t len = strlen(text);
    assert(*n + len < sizeof(large_obj));
    memcpy(buf + *n, text, len);
    *n += len;
}

int main(void)
{
    static const char obj[] = "v -1 -0.5 0\nv 1 -0.5 0\nv 0 0.5 0\nf 1 2 3\n";
    static const char other[] = "v -1 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
    struct scene s, before;
    struct scene_object *o;
    size_t n, written;
    assert(mesh_load_obj("custom", obj, sizeof(obj) - 1) == 0);
    assert(mesh_load_obj("second", other, sizeof(other) - 1) == 1);
    memset(&s, 0, sizeof(s));
    s.materials[0] = (struct material){1, "Custom", 0x123456, 37, 91};
    s.materials[1] = (struct material){1, "Other", 0xabcdef, 100, 0};
    s.selected = 2; s.camera_yaw = 221; s.camera_pitch = -19;
    s.camera_distance = 1480; s.animate = 0; s.show_grid = 1; s.frame = 99;
    o = &s.objects[2];
    o->used = 1; o->kind = OBJECT_MESH; strcpy(o->name, "Model");
    o->x = -456; o->y = 120; o->z = 789; o->scale = 123;
    o->stretch[0] = 45; o->stretch[1] = 234; o->stretch[2] = 999;
    o->spin = -7; o->angle = 250; o->pitch = 33; o->roll = 144;
    o->material = 1; o->mesh = 0; o->screen_x = 500; o->visible = 1;
    o = &s.objects[7];
    o->used = 1; o->kind = OBJECT_LIGHT; strcpy(o->name, "Key");
    o->scale = 20; o->stretch[0] = o->stretch[1] = o->stretch[2] = 100;
    o->material = 0; o->mesh = -1; o->light_color = 0xabc123; o->intensity = 300;
    o->light_alpha = 128;
    o->spotlight = 1; o->cone = 45; o->cast_shadows = 0;

    n = scene_file_size(&s);
    assert(n && n <= SCENE_FILE_MAX_SIZE);
    assert(!scene_file_encode(&s, file, n - 1, &written) && written == 0);
    assert(scene_file_encode(&s, file, sizeof(file), &written) && written == n);
    assert(!memcmp(file, "FSCN\4\0\0\0", 8));

    /* Load must replace, not append to, the pool. */
    assert(mesh_replace_pool(0, 0));
    assert(mesh_load_obj("unrelated", other, sizeof(other) - 1) == 0);
    memset(&s, 0xa5, sizeof(s));
    assert(scene_file_decode(&s, file, n));
    assert(mesh_count() == 2 && !strcmp(mesh_get(0)->name, "custom"));
    assert(!strcmp(mesh_get(1)->name, "second"));
    assert(mesh_get(0)->vertex_count == 3 && mesh_get(0)->face_count == 1);
    assert(mesh_get(0)->vertices[0].x == -1024 && mesh_get(0)->half_height == 512);
    assert(mesh_get(0)->faces[0].v[1] == 2);
    assert(s.selected == 2 && s.camera_yaw == 221 && s.camera_pitch == -19 &&
           s.camera_distance == 1480 && !s.animate && s.show_grid);
    assert(s.objects[2].x == -456 && s.objects[2].stretch[1] == 234 &&
           s.objects[2].roll == 144 && s.objects[2].mesh == 0 &&
           s.objects[2].material == 1);
    assert(s.objects[7].light_color == 0xabc123 && s.objects[7].intensity == 300);
    assert(s.objects[7].light_alpha == 128);
    assert(s.objects[7].spotlight && s.objects[7].cone == 45 && !s.objects[7].cast_shadows);
    assert(s.materials[0].base_color == 0x123456 && s.materials[0].metallic == 91);
    assert(s.frame == 0 && s.objects[2].screen_x == 0 && !s.objects[2].visible);
    assert(scene_file_encode(&s, snapshot, sizeof(snapshot), &written) && written == n);
    assert(!memcmp(file, snapshot, n));
    before = s;
    size_t legacy = n - (4 + 2 * 8);
    memcpy(bad, file, legacy);
    u32(bad + 4, 3);
    u32(bad + 8, (uint32_t)legacy);
    fix_crc(bad, legacy);
    assert(scene_file_decode(&s, bad, legacy));
    assert(s.objects[7].light_alpha == 128 && !s.material_parent[0]);
    memcpy(bad, file, legacy - 4);
    u32(bad + 4, 2);
    u32(bad + 8, (uint32_t)legacy - 4);
    fix_crc(bad, legacy - 4);
    assert(scene_file_decode(&s, bad, legacy - 4));
    assert(s.objects[7].light_alpha == 255 && s.objects[7].spotlight && s.objects[7].cone == 45);
    memcpy(bad, file, legacy - 16);
    u32(bad + 4, 1);
    u32(bad + 8, (uint32_t)legacy - 16);
    fix_crc(bad, legacy - 16);
    assert(scene_file_decode(&s, bad, legacy - 16));
    assert(!s.objects[7].spotlight && s.objects[7].cone == 60 && s.objects[7].cast_shadows);
    assert(s.objects[7].light_alpha == 255);
    assert(scene_file_decode(&s, file, n));
    unchanged(&s, &before, n);

    for (size_t i = 0; i < n; i++) {
        assert(!scene_file_decode(&s, file, i));
        unchanged(&s, &before, n);
    }
    memcpy(bad, file, n); bad[n - 1] ^= 1;
    assert(!scene_file_decode(&s, bad, n)); unchanged(&s, &before, n);
    memcpy(bad, file, n); bad[4] = 5;
    assert(!scene_file_decode(&s, bad, n)); unchanged(&s, &before, n);
    memcpy(bad, file, n); bad[n] = 0;
    assert(!scene_file_decode(&s, bad, n + 1)); unchanged(&s, &before, n);

    /* Recalculate the checksum to exercise semantic validation independently. */
    reject_field(&s, &before, n, 16, 31);        /* selection */
    reject_field(&s, &before, n, 24, 200);       /* camera pitch */
    reject_field(&s, &before, n, 64, 101);       /* roughness */
    reject_field(&s, &before, n, 196, 99);       /* object kind */
    reject_field(&s, &before, n, 200, 100001);   /* position */
    reject_field(&s, &before, n, 244, 2);        /* material reference */
    reject_field(&s, &before, n, 248, 2);        /* mesh reference */
    reject_field(&s, &before, n, 464, MESH_MAX + 1);
    reject_field(&s, &before, n, 484, MESH_MAX_VERTICES + 1);
    reject_field(&s, &before, n, 492, 1025);     /* half-height */
    reject_field(&s, &before, n, legacy - 16, 2);
    reject_field(&s, &before, n, legacy - 12, 9);
    reject_field(&s, &before, n, legacy - 8, 2);
    reject_field(&s, &before, n, legacy - 4, 256);
    reject_field(&s, &before, n, legacy, SCENE_MAX_MATERIALS);
    reject_field(&s, &before, n, legacy + 4, 1); /* Self parent. */
    reject_field(&s, &before, n, legacy + 8, 8); /* Unknown override bit. */
    memcpy(bad, file, n); memset(bad + 172, 'X', SCENE_NAME_LEN); fix_crc(bad, n);
    assert(!scene_file_decode(&s, bad, n)); unchanged(&s, &before, n);
    memcpy(bad, file, n); bad[496] = 1; bad[497] = 4; fix_crc(bad, n);
    assert(!scene_file_decode(&s, bad, n)); unchanged(&s, &before, n);
    memcpy(bad, file, n); bad[514] = 3; bad[515] = 0; fix_crc(bad, n);
    assert(!scene_file_decode(&s, bad, n)); unchanged(&s, &before, n);

    {
        static const char *const malformed[] = {
            "v 9999999999999999999999999999999999 0 0\n",
            "v 1e9999999999999999999999999 0 0\n",
            "v 1e18 0 0\n", "v . 0 0\n", "v 1e 0 0\n",
            "v 0 0 0 garbage\n",
            "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\nf 99999999999999999999 2 3\n",
            "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\nf 1/999999999999999999999 2 3\n",
            "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\nf 1 2 x\n",
            "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\nf 1// 2 3\n",
        };
        for (size_t i = 0; i < sizeof(malformed) / sizeof(malformed[0]); i++) {
            assert(mesh_load_obj("bad", malformed[i], strlen(malformed[i])) == -1);
            unchanged(&s, &before, n);
        }
        size_t used = 0;
        for (int i = 0; i < MESH_MAX_VERTICES; i++) append(large_obj, &used, "v 0 0 0\n");
        append(large_obj, &used, "f 1 2 3\n");
        assert(mesh_load_obj("too-many-vertices", large_obj, used) == -1);
        unchanged(&s, &before, n);
        used = 0;
        append(large_obj, &used, "v 0 0 0\nv 1 0 0\nv 0 1 0\n");
        for (int i = 0; i < MESH_MAX_FACES; i++) append(large_obj, &used, "f 1 2 3\n");
        assert(mesh_load_obj("too-many-faces", large_obj, used) == -1);
        unchanged(&s, &before, n);
        assert(mesh_load_obj("after-failure", obj, sizeof(obj) - 1) == 2);
        assert(scene_file_decode(&s, file, n));
        unchanged(&s, &before, n);
        {
            static const char formats[] =
                "v -1 0 0 1 # weight\nv 1 0 0\nv 0 1 0\n"
                "f -3/1/1 -2//1 -1/2 # triangle\n";
            assert(mesh_load_obj("formats", formats, sizeof(formats) - 1) == 2);
            assert(scene_file_decode(&s, file, n));
            unchanged(&s, &before, n);
        }
    }

    /* Direct pool replacement is transactional and accepts aliases. */
    {
        struct mesh items[2] = {*mesh_get(1), *mesh_get(0)};
        struct mesh invalid = items[0];
        invalid.half_height = 1025;
        assert(!mesh_replace_pool(&invalid, 1));
        unchanged(&s, &before, n);
        assert(mesh_replace_pool(items, 2));
        assert(!strcmp(mesh_get(0)->name, "second") && !strcmp(mesh_get(1)->name, "custom"));
        assert(mesh_get(1)->vertices[0].x == -1024);
    }
    {
        static const char *const paths[] = {
            "assets/pyramid.obj", "assets/gem.obj", "assets/torus.obj"
        };
        static const char *const names[] = {"pyramid", "gem", "torus"};
        assert(mesh_replace_pool(0, 0));
        for (int i = 0; i < 3; i++) {
            FILE *f = fopen(paths[i], "rb");
            size_t len;
            assert(f);
            len = fread(large_obj, 1, sizeof(large_obj), f);
            assert(!ferror(f) && feof(f));
            fclose(f);
            assert(mesh_load_obj(names[i], large_obj, len) == i);
        }
        scene_reset(&s);
        int key = scene_find(&s, "Light_4");
        int fill = scene_find(&s, "Light_5");
        assert(key >= 0 && fill >= 0);
        s.objects[key].light_color = 0x123456;
        s.objects[key].light_alpha = 0;
        s.objects[fill].light_alpha = 173;
        assert(scene_file_encode(&s, file, sizeof(file), &n));
        assert(scene_file_decode(&s, file, n));
        assert(s.objects[key].light_color == 0x123456 && s.objects[key].light_alpha == 0);
        assert(s.objects[fill].light_alpha == 173);
        assert(mesh_count() == 3 && mesh_find("torus") == 2);
    }
    {
        scene_reset(&s);
        int base = scene_material_create(&s, 0, 0);
        int preset = scene_material_create(&s, base, 1);
        assert(base == 15 && preset == 16);
        assert(scene_material_create(&s, preset, 1) == -1);
        s.materials[base].base_color = 0x123456;
        s.materials[base].roughness = 77;
        s.materials[preset].metallic = 88;
        s.material_overrides[preset] = MATERIAL_OVERRIDE_METALLIC;
        s.objects[0].material = preset;
        struct material effective;
        scene_material_resolve(&s, preset, &effective);
        assert(effective.base_color == 0x123456 && effective.roughness == 77 && effective.metallic == 88);
        int duplicate = scene_material_duplicate(&s, preset);
        assert(duplicate == 17 && s.material_parent[duplicate] == base + 1 &&
               s.material_overrides[duplicate] == MATERIAL_OVERRIDE_METALLIC);
        assert(scene_file_encode(&s, file, sizeof(file), &n));
        before = s;
        memcpy(bad, file, n);
        u32(bad + n - 18 * 8 + base * 8, (uint32_t)preset + 1);
        fix_crc(bad, n);
        assert(!scene_file_decode(&s, bad, n));
        assert(!memcmp(&s, &before, sizeof(s)));
        s.materials[base].base_color = 0;
        assert(scene_file_decode(&s, file, n));
        assert(s.objects[0].material == preset && s.material_parent[preset] == base + 1);
        scene_material_resolve(&s, preset, &effective);
        assert(effective.base_color == 0x123456 && effective.roughness == 77 && effective.metallic == 88);
        s.materials[base].roughness = 12;
        scene_material_resolve(&s, duplicate, &effective);
        assert(effective.roughness == 12 && effective.metallic == 88);
        s.material_parent[base] = preset + 1;
        assert(scene_file_size(&s) == 0);
        s.material_parent[base] = 0;
        while (scene_material_count(&s) < SCENE_MAX_MATERIALS)
            assert(scene_material_create(&s, base, 0) >= 0);
        assert(scene_material_create(&s, base, 0) == -1);
        assert(scene_file_encode(&s, file, sizeof(file), &n));
        assert(scene_file_decode(&s, file, n));
        assert(scene_material_count(&s) == SCENE_MAX_MATERIALS);
    }
    puts("scene_file_test: ok");
    return 0;
}
