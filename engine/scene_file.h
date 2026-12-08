#ifndef SCENE_FILE_H
#define SCENE_FILE_H

#include <stddef.h>
#include "scene.h"

/* Version 4 (also reads versions 1-3): "FSCN", u32 version, total length and CRC-32 of the payload,
 * followed by little-endian 32-bit scene fields, sparse material/object slots,
 * and mesh records with little-endian 16-bit vertices and indices. Names have
 * fixed widths from scene.h/mesh.h, including a terminating NUL. No native
 * structure layout, renderer picking data, or animation frame is stored.
 * Version 2 appends spotlight mode, full cone angle and shadow toggle for each
 * used light after the meshes. Version 1 lights load as shadow-casting point lights.
 * Version 3 appends light alpha values. Version 4 appends additional materials
 * and parent/override metadata. Older files load with full light alpha and base materials.
 *
 * Positions are limited to +/-100000, scale 5..300, stretch 10..1000,
 * rotations 0..255, spin -16..16, camera pitch -21..61, distance 210..1639.
 * Mesh coordinates and half-heights are limited to normalized +/-1024 and
 * 0..1024 respectively. Material slots must be nonempty and contiguous.
 */
#define SCENE_FILE_MAX_SIZE 65536u

/* Zero size means the scene or current mesh pool cannot be serialized.
 * Encode returns 1 on success, setting *written when non-NULL. Source and
 * destination must not overlap. Decode rejects trailing data and replaces
 * both the scene and mesh pool only on success. These APIs are not reentrant. */
size_t scene_file_size(const struct scene *scene);
int scene_file_encode(const struct scene *scene, void *buffer, size_t capacity, size_t *written);
int scene_file_decode(struct scene *scene, const void *buffer, size_t size);

#endif
