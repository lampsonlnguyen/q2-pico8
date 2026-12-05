/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "app.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace app {
namespace {
std::string exe_dir;
bool tail_is(const std::string &s, const char *tail) {
    size_t n = strlen(tail);
    if (s.size() <= n) return false;
    for (size_t i = 0; i < n; ++i) {
        char c = s[s.size() - n + i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != tail[i]) return false;
    }
    return true;
}
}

const std::string &data_dir() {
    static std::string dir;
    if (dir.empty()) {
        const char *env = getenv("Q2_PICO8_DATA");
        dir = env && *env ? env : (exe_dir.empty() || exe_dir == "." ? "/mnt/mmc/.pico8" : exe_dir);
    }
    return dir;
}
const std::string &library_dir() {
    static const std::string dir = [] {
        const char *env = getenv("Q2_PICO8_LIBRARY");
        if (env && *env) return std::string(env);
        const auto &data = data_dir();
        // Preserve isolated host test directories.
        if (data.compare(0, 9, "/mnt/mmc/") != 0) return data;
        return std::string("/mnt/mmc/.emuhub/q2-pico8");
    }();
    return dir;
}
std::string cart_dir() {
    const char *env = getenv("Q2_PICO8_ROMS");
    if (env && *env) return env;
    return library_dir() == "/mnt/mmc/.emuhub/q2-pico8" ? "/mnt/mmc/.emuhub/ROMs/pico8" : library_dir() + "/carts";
}
std::string art_dir() { return library_dir() + "/covers"; }

// Copy rather than remove legacy files until the new library is verified.
// Exclusive creation preserves existing files when both locations contain data.
static bool migrate_tree(const std::string &src, const std::string &dst) {
    if (src == dst) return true;
    DIR *d = opendir(src.c_str());
    if (!d) return errno == ENOENT;
    bool complete = true;
    if (mkdir(dst.c_str(), 0755) && errno != EEXIST) { closedir(d); return false; }
    while (auto *e = readdir(d)) {
        std::string name = e->d_name;
        if (name == "." || name == ".." || name == ".keep") continue;
        auto from = src + "/" + name, to = dst + "/" + name;
        struct stat st;
        if (lstat(from.c_str(), &st)) { complete = false; continue; }
        if (S_ISDIR(st.st_mode)) { if (!migrate_tree(from, to)) complete = false; continue; }
        if (!S_ISREG(st.st_mode)) continue;
        FILE *in = fopen(from.c_str(), "rb");
        if (!in) { complete = false; continue; }
        struct stat existing;
        if (!lstat(to.c_str(), &existing)) { fclose(in); continue; }
        // A partial copy must never masquerade as a completed save after power loss.
        auto tmp = to + ".migration-tmp";
        FILE *out = fopen(tmp.c_str(), "wb");
        if (!out) { fclose(in); complete = false; continue; }
        char buf[8192];
        size_t n;
        bool ok = true;
        while ((n = fread(buf, 1, sizeof buf, in)) != 0)
            if (fwrite(buf, 1, n, out) != n) { ok = false; break; }
        if (ferror(in)) ok = false;
        fclose(in);
        if (fflush(out) || fsync(fileno(out))) ok = false;
        if (fclose(out)) ok = false;
        if (ok && lstat(to.c_str(), &existing) != 0) ok = errno == ENOENT && rename(tmp.c_str(), to.c_str()) == 0;
        if (!ok) complete = false;
        unlink(tmp.c_str());
    }
    closedir(d);
    return complete;
}
void prepare_library() {
    if (library_dir() == "/mnt/mmc/.emuhub/q2-pico8") mkdir("/mnt/mmc/.emuhub", 0755);
    mkdir(library_dir().c_str(), 0755);
    // Library metadata belongs with the cartridges, not the executable.
    // Copy only known user files; do not import binaries or launcher manifests.
    for (const char *name : {"library.cfg", "recent.txt"}) {
        auto dst = library_dir() + "/" + name;
        auto copy_metadata = [&](const std::string &root) {
            if (root == library_dir()) return;
            struct stat st;
            if (!lstat(dst.c_str(), &st)) return;
            auto src = root + "/" + name;
            if (lstat(src.c_str(), &st) || !S_ISREG(st.st_mode)) return;
            FILE *in = fopen(src.c_str(), "rb");
            if (!in) return;
            auto tmp = dst + ".migration-tmp";
            FILE *out = fopen(tmp.c_str(), "wb");
            if (!out) { fclose(in); return; }
            char buf[8192]; size_t n; bool ok = true;
            while ((n = fread(buf, 1, sizeof buf, in)) != 0)
                if (fwrite(buf, 1, n, out) != n) { ok = false; break; }
            if (ferror(in)) ok = false;
            fclose(in);
            if (fflush(out) || fsync(fileno(out))) ok = false;
            if (fclose(out)) ok = false;
            if (ok && lstat(dst.c_str(), &st) != 0) rename(tmp.c_str(), dst.c_str());
            unlink(tmp.c_str());
        };
        copy_metadata(data_dir());
        if (data_dir().compare(0, 9, "/mnt/mmc/") == 0) {
            copy_metadata("/mnt/mmc/.pico8");
            copy_metadata("/mnt/mmc/.emuhub/emus/pico8");
        }
    }
    for (const char *name : {"covers", "cdata"}) {
        auto dst = library_dir() + "/" + name;
        mkdir(dst.c_str(), 0755);
        migrate_tree(data_dir() + "/" + name, dst);
        if (data_dir().compare(0, 9, "/mnt/mmc/") == 0)
            migrate_tree(std::string("/mnt/mmc/.pico8/") + name, dst);
        if (library_dir() == "/mnt/mmc/.emuhub/q2-pico8")
            migrate_tree(std::string("/mnt/mmc/.emuhub/emus/pico8/") + name, dst);
    }
    if (cart_dir() == "/mnt/mmc/.emuhub/ROMs/pico8") mkdir("/mnt/mmc/.emuhub/ROMs", 0755);
    mkdir(cart_dir().c_str(), 0755);
    const auto marker = library_dir() + "/.shared-carts-imported";
    if (cart_dir() == "/mnt/mmc/.emuhub/ROMs/pico8" && access(marker.c_str(), F_OK) != 0) {
        bool ok = true;
        for (const auto &root : {library_dir(), data_dir(), std::string("/mnt/mmc/.pico8"),
                                std::string("/mnt/mmc/.emuhub/emus/pico8")})
            if (!migrate_tree(root + "/carts", cart_dir())) ok = false;
        if (ok) write_lines(marker, {"1"});
    } else if (cart_dir() != "/mnt/mmc/.emuhub/ROMs/pico8") {
        migrate_tree(data_dir() + "/carts", cart_dir());
    }
}

void set_exe(const char *argv0) {
    char buf[512];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
    std::string path = n > 0 ? std::string(buf, (size_t)n) : std::string(argv0 ? argv0 : "");
    size_t slash = path.rfind('/');
    exe_dir = slash == std::string::npos ? "." : path.substr(0, slash);
}

std::string asset_dir() { return exe_dir.empty() ? data_dir() : exe_dir; }

std::string helper() {
    const char *env = getenv("Q2_PICO8_ITCH");
    if (env && *env) return env;
    return (exe_dir.empty() ? data_dir() : exe_dir) + "/q2-pico8-itch";
}

bool is_cart(const std::string &file) {
    return !file.empty() && file[0] != '.' && (tail_is(file, ".p8") || tail_is(file, ".p8.png"));
}

std::string title_of(const std::string &file) {
    std::string t = file;
    if (tail_is(t, ".p8.png")) t.resize(t.size() - 7);
    else if (tail_is(t, ".p8")) t.resize(t.size() - 3);
    size_t tag = t.rfind(" [itch ");
    if (tag != std::string::npos && !t.empty() && t.back() == ']') t.resize(tag);
    for (char &c : t) if (c == '_') c = ' ';
    return t.empty() ? file : t;
}

std::vector<std::string> list_carts() {
    std::vector<std::string> out;
    DIR *dir = opendir(cart_dir().c_str());
    if (!dir) return out;
    while (struct dirent *e = readdir(dir)) {
        std::string name = e->d_name;
        if (!is_cart(name)) continue;
        struct stat st;
        if (stat((cart_dir() + "/" + name).c_str(), &st) == 0 && S_ISREG(st.st_mode))
            out.push_back(name);
    }
    closedir(dir);
    return out;
}

std::vector<std::string> read_lines(const std::string &path, size_t limit) {
    std::vector<std::string> out;
    FILE *f = fopen(path.c_str(), "r");
    if (!f) return out;
    char line[512];
    while (out.size() < limit && fgets(line, sizeof line, f)) {
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        if (n) out.emplace_back(line);
    }
    fclose(f);
    return out;
}

bool write_lines(const std::string &path, const std::vector<std::string> &lines) {
    std::string tmp = path + ".tmp";
    FILE *f = fopen(tmp.c_str(), "w");
    if (!f) return false;
    for (const auto &l : lines) fprintf(f, "%s\n", l.c_str());
    bool ok = fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = fclose(f) == 0 && ok;
    return ok && rename(tmp.c_str(), path.c_str()) == 0;
}

}
