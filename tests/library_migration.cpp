#include "app.h"
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
namespace fs = std::filesystem;
static void put(const fs::path &p, const char *s) { fs::create_directories(p.parent_path()); std::ofstream(p) << s; }
static std::string get(const fs::path &p) { std::ifstream f(p); return {std::istreambuf_iterator<char>(f), {}}; }
int main() {
    char tmp[] = "/tmp/q2-pico8-migration-XXXXXX";
    assert(mkdtemp(tmp));
    fs::path root(tmp), install=root/".emuhub/emus/pico8", library=root/"q2-pico8";
    setenv("Q2_PICO8_DATA", install.c_str(), 1);
    setenv("Q2_PICO8_LIBRARY", library.c_str(), 1);
    put(install/"carts/game.p8", "cart");
    put(install/"covers/game.p8.png", "cover");
    put(install/"cdata/nested/save", "save");
    put(install/"carts/conflict.p8", "old");
    put(library/"carts/conflict.p8", "new");
    app::prepare_library();
    assert(get(library/"carts/game.p8") == "cart");
    assert(get(library/"covers/game.p8.png") == "cover");
    assert(get(library/"cdata/nested/save") == "save");
    assert(get(library/"carts/conflict.p8") == "new");
    assert(get(install/"carts/game.p8") == "cart");
    put(library/"cdata/nested/save", "updated");
    app::prepare_library();
    assert(get(library/"cdata/nested/save") == "updated");
    fs::remove_all(install);
    assert(app::list_carts().size() == 2);
    assert(get(library/"cdata/nested/save") == "updated");
    fs::remove_all(root);
}
