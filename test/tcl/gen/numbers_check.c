/* The macros dgx_tclc -H makes of the constants of gen/numbers.tcmd have the values the scripts see */
#include <stdint.h>
#include <string.h>

#include "numbers.h"

_Static_assert(GN_STEP == 16, "0x10 is sixteen");
_Static_assert(GN_BACK == -32, "a negative constant");
_Static_assert(GN_LEAST == INT32_MIN, "the least integer of 32 bits");
_Static_assert(GN_DIR_FAR == 10, "a member of an enum of numbers");

int main(void)
{
    /* the floats as the scripts have them, of 32 bits, and the texts as written */
    float rate = 1000.0f / 3;
    return !(GN_HALF == 0.5f && GN_RATE == rate && GN_WHOLE == 2.0f && !strcmp(GN_TITLE, "say \"hi\"\\ there") && !strcmp(GN_PINS, "1 2 3"));
}
