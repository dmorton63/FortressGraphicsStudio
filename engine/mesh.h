#ifndef MESH_H
#define MESH_H

#include <stddef.h>
#include <stdint.h>

#define MESH_MAX 8
#define MESH_NAME_LEN 16
#define MESH_MAX_VERTICES 4096
#define MESH_MAX_FACES 4096

/* Vertices are normalized so the mesh is centered on the origin and its largest
 * half-extent is 1024 (a unit cube is +/-1024). */
struct mesh_vertex {
    int16_t x, y, z;
};

/* Triangles store v[3] == v[2]. */
struct mesh_face {
    uint16_t v[4];
};

struct mesh {
    char name[MESH_NAME_LEN];
    int vertex_count;
    int face_count;
    int half_height; /* half-extent along Y in the same units */
    const struct mesh_vertex *vertices;
    const struct mesh_face *faces;
};

/* Parses Wavefront OBJ text (v / f records). Returns mesh index or -1. */
int mesh_load_obj(const char *name, const char *text, size_t size);
int mesh_count(void);
const struct mesh *mesh_get(int index);
int mesh_find(const char *name);

/* Validate/replace the entire pool. Replacement copies geometry and is atomic on
 * validation failure; input may refer to the current pool. Not thread-safe. */
int mesh_validate_pool(const struct mesh *items, int count);
int mesh_replace_pool(const struct mesh *items, int count);

#endif
