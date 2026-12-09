# LV2 and Lilv public API headers

Unmodified headers extracted from Ubuntu Noble distribution packages:
- liblilv-dev 0.24.22-1build1: include/lilv/lilv.h (https://gitlab.com/lv2/lilv)
- lv2-dev 1.18.10-2build1: include/lv2/core/lv2.h, include/lv2/urid/urid.h, include/lv2/options/options.h, include/lv2/buf-size/buf-size.h, include/lv2/parameters/parameters.h, include/lv2/atom/atom.h, include/lv2/state/state.h (https://gitlab.com/lv2/lv2)

ISC; retained copyright notices and license. No Lilv implementation or
third-party plugin binary is included. Linux loads the user-installed
liblilv-0.so.0 at runtime through the existing runtime loader.

SHA-256:
b7aeb8856345253a0475af78189f4a390c599eb2609e3083d7013162bde0d2c2  include/lilv/lilv.h
802568ed0e3882a27172e4503cfee74936bc3f8252467b26d32a7d2dbb372689  include/lv2/core/lv2.h
62f7424bc0a4dc2716291ec9d305771bce2ce26edf765d57de9eedba48db2f78  include/lv2/urid/urid.h
ec348cc6f412981680dabd911fbb20fee747e0229dc04ed79835cbcc58a3e4a0  include/lv2/options/options.h
c09d44fe9d7409f7853f2488515f7c76257d418cbbe891a185f7f94a9bfc63c2  include/lv2/buf-size/buf-size.h
f92d1a0d9ce65a05579574c067f802b52b0555b452eeab267d1eb03a90add985  include/lv2/parameters/parameters.h
e050eeeff7fb5713a2bd2fba6a2778daba50a7a03b7473dadecd801ce84c4ad1  include/lv2/atom/atom.h
87dee848b3f4b131b792eba7753695e6d4594a2275562892789359e772b15012  include/lv2/state/state.h
