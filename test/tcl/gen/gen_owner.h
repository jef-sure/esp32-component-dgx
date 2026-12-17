#pragma once
/* the owner of gen/owner.tcmd */
#include <stdint.h>

typedef struct
{
    int32_t image;
    int32_t params[4];
    float   x, y;
} gen_actor_t;
