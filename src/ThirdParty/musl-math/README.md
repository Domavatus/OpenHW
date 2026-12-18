Math functions from musl 1.2.5 (https://musl.libc.org/, MIT, see COPYRIGHT).

All participants of an online match must compute identical results, but each
platform's C library rounds `sin`, `pow` and similar functions differently.
`src/Game/Deterministic.h` routes the game's calls here on every platform.

`log10.c` and `scalbn.c` include `libm.h`; the other `.c` files are unmodified.
`libm.h` drops long double support and prefixes
all symbols, and the `*_data.h` files include `libm.h` instead of `<features.h>`.
Compile without contraction into FMA and without fast-math.
