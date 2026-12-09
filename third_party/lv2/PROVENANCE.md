# LV2 and Lilv public API headers

Unmodified headers extracted from Ubuntu Noble distribution packages:
- liblilv-dev 0.24.22-1build1: include/lilv/lilv.h (https://gitlab.com/lv2/lilv)
- lv2-dev 1.18.10-2build1: include/lv2/core/lv2.h, include/lv2/urid/urid.h (https://gitlab.com/lv2/lv2)

ISC; retained copyright notices and license. No Lilv implementation or
third-party plugin binary is included. Linux loads the user-installed
liblilv-0.so.0 at runtime through the existing runtime loader.

SHA-256:
b7aeb8856345253a0475af78189f4a390c599eb2609e3083d7013162bde0d2c2  include/lilv/lilv.h
802568ed0e3882a27172e4503cfee74936bc3f8252467b26d32a7d2dbb372689  include/lv2/core/lv2.h
62f7424bc0a4dc2716291ec9d305771bce2ce26edf765d57de9eedba48db2f78  include/lv2/urid/urid.h
