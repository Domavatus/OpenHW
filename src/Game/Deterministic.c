#include "Deterministic.h"
#include <string.h>

/* Bottom-up merge sort. The comparison may read global state, as with qsort. */
void hwStableSort(void *base, size_t count, size_t size, int (*compare)(const void *, const void *))
{
    unsigned char *source = base, *target, *buffer;
    size_t width, left, i, j, out;

    if (count < 2 || size == 0) return;
    buffer = malloc(count * size);
    if (buffer == NULL) abort();
    target = buffer;
    for (width = 1; width < count; width *= 2)
    {
        unsigned char *swap;
        for (left = 0; left < count; left += 2 * width)
        {
            size_t middle = left + width < count ? left + width : count;
            size_t right = middle + width < count ? middle + width : count;
            for (i = left, j = middle, out = left; out < right; ++out)
            {
                size_t *from = j >= right || (i < middle &&
                    compare(source + i * size, source + j * size) <= 0) ? &i : &j;
                memcpy(target + out * size, source + *from * size, size);
                ++*from;
            }
        }
        swap = source; source = target; target = swap;
    }
    if (source != base) memcpy(base, source, count * size);
    free(buffer);
}
