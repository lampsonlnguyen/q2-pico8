/* SPDX-License-Identifier: GPL-3.0-or-later
 * Paths and small file helpers shared by the library screens. */
#ifndef Q2_APP_H
#define Q2_APP_H
#include <string>
#include <vector>

namespace app {
/* /mnt/mmc/.pico8 on the Q2 (Q2_PICO8_DATA overrides it for tests). */
const std::string &data_dir();
const std::string &library_dir();
void prepare_library();
std::string cart_dir();   /* shared ROMs/pico8 on device; isolated carts on host */
std::string art_dir();    /* persistent library_dir()/covers */
std::string asset_dir();  /* the install folder: the executable's, else data_dir() */
std::string helper();     /* q2-pico8-itch beside the executable */
void set_exe(const char *argv0);
/* "Celeste Classic [itch 42].p8.png" -> "Celeste Classic". */
std::string title_of(const std::string &file);
bool is_cart(const std::string &file);
std::vector<std::string> list_carts();
std::vector<std::string> read_lines(const std::string &path, size_t limit);
bool write_lines(const std::string &path, const std::vector<std::string> &lines);
}
#endif
