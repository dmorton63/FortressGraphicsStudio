#ifndef AI_PROTOCOL_H
#define AI_PROTOCOL_H

#include "platform.h"
#include "mesh.h"

struct ai_mesh_names {
    int count;
    char names[MESH_MAX][MESH_NAME_LEN];
};

/* Validates the structured model reply and its bounded editor command allowlist. */
int ai_parse_reply(const char *json, const struct ai_mesh_names *meshes, struct ai_response *response);

#endif
