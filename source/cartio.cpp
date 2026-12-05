// Cart file I/O (see cartio.h).
#include "cartio.h"
#include "cart.h"
#include "logger.h"
#include "lodepng.h"

#include <map>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>

#ifdef __PSP__
#include <pspkernel.h>
#include "../platform/psp/source/cardfile.h"
static uint64_t now_us() { return sceKernelGetSystemTimeWide(); }
#else
#include <chrono>
static uint64_t now_us() {
    return (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
#endif

namespace {

const size_t FILE_CAP = 256 << 10;      // printh / serial files stop growing at 256 KB (kept in RAM)
const char SIDE_MAGIC[8] = { 'F', '0', '8', 'R', 'O', 'M', '1', '\n' };

struct OutFile {
    std::string data;
    bool loaded = false;   // data holds the whole file (read once before the first append)
    bool dirty = false;
    bool capped = false;
};
std::map<std::string, OutFile> files;
std::map<std::string, uint32_t> romHash;   // cart path -> hash of the cart's own ROM (before the sidecar)
std::string clip;
uint64_t lastFlush;

uint32_t fnv1a(const uint8_t* p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

bool readFile(const std::string& path, std::string& out) {
#ifdef __PSP__
    int plen = 0;   // a deferred write is newer than the file on the card
    if (const char* pd = card_pending_data(path.c_str(), &plen)) { out.assign(pd, plen); return true; }
#endif
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    fclose(f);
    return true;
}

void writeFile(const std::string& path, const std::string& data) {
#ifdef __PSP__
    card_write_file(path.c_str(), data.data(), (int)data.size());   // card lock, .new + rename, deferred if asleep
#else
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return;
    fwrite(data.data(), 1, data.size(), f);
    fclose(f);
#endif
}

OutFile& openOut(const std::string& path, bool overwrite) {
    OutFile& o = files[path];
    if (overwrite) { o.data.clear(); o.loaded = true; o.capped = false; }
    else if (!o.loaded) {
        std::string old;
        if (readFile(path, old)) o.data = old + o.data;
        o.loaded = true;
    }
    return o;
}

void append(const std::string& path, const char* p, size_t n, bool overwrite) {
    OutFile& o = openOut(path, overwrite);
    if (o.data.size() + n > FILE_CAP) {
        if (!o.capped) Logger_Write("cartio: %s reached %u bytes, further output dropped\n", path.c_str(), (unsigned)FILE_CAP);
        o.capped = true;
        o.dirty = true;
        return;
    }
    o.data.append(p, n);
    o.dirty = true;
}

std::string joinPath(const std::string& dir, const std::string& name) {
    if (dir.empty()) return name;
    return dir.back() == '/' ? dir + name : dir + "/" + name;
}

} // namespace

std::string cartio_safe_name(const std::string& name) {
    size_t s = name.find_last_of("/\\:");
    std::string n = s == std::string::npos ? name : name.substr(s + 1);
    if (n == "." || n == "..") n.clear();
    return n;
}

void cartio_apply_sidecar(const std::string& cartPath, CartRomData* rom) {
    uint32_t h = fnv1a(rom->data, sizeof rom->data);
    romHash[cartPath] = h;
    std::string side;
    auto it = files.find(cartPath + ".cstore");
    if (it != files.end()) side = it->second.data;          // written this session, maybe not yet flushed
    else if (!readFile(cartPath + ".cstore", side)) return;
    if (side.size() != 12 + sizeof rom->data || memcmp(side.data(), SIDE_MAGIC, 8)) {
        Logger_Write("cartio: %s.cstore ignored (bad size/magic)\n", cartPath.c_str());
        return;
    }
    uint32_t sh;
    memcpy(&sh, side.data() + 8, 4);
    if (sh != h) {
        Logger_Write("cartio: %s.cstore ignored (written for another version of the cart)\n", cartPath.c_str());
        return;
    }
    memcpy(rom->data, side.data() + 12, sizeof rom->data);
    Logger_Write("cartio: %s.cstore applied\n", cartPath.c_str());
}

void cartio_rom_changed(const std::string& cartPath, const CartRomData* rom) {
    auto h = romHash.find(cartPath);
    if (h == romHash.end()) return;   // never loaded from a file (bios cart, cart from memory): RAM only
    OutFile& o = files[cartPath + ".cstore"];
    o.data.assign(SIDE_MAGIC, 8);
    o.data.append((const char*)&h->second, 4);
    o.data.append((const char*)rom->data, sizeof rom->data);
    o.loaded = o.dirty = true;
}

void cartio_printh_file(const std::string& dir, const std::string& name, const std::string& str, bool overwrite) {
    std::string n = cartio_safe_name(name);
    if (n.empty()) return;
    if (n.find('.') == std::string::npos) n += ".p8l";
    std::string line = str + "\n";
    append(joinPath(dir, n), line.data(), line.size(), overwrite);
}

void cartio_set_clip(const std::string& s) { clip = s.size() > 65536 ? s.substr(0, 65536) : s; }
const std::string& cartio_get_clip() { return clip; }

void cartio_append_raw(const std::string& dir, const std::string& name, const char* data, size_t len) {
    append(joinPath(dir, cartio_safe_name(name)), data, len, false);
}

bool cartio_ls(const std::string& dir, const std::string& sub, std::vector<std::string>& out) {
    std::string path = dir;
    if (!sub.empty()) {
        // relative to the cart's folder only
        if (sub.find("..") != std::string::npos || sub.find(':') != std::string::npos || sub[0] == '/') return false;
        path = joinPath(dir, sub);
    }
    DIR* d = opendir(path.c_str());
    if (!d) return false;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        if (e->d_name[0] == '.') continue;
        std::string n = e->d_name;
        if (n.size() > 7 && n.compare(n.size() - 7, 7, ".cstore") == 0) continue;   // our sidecars
        if (n.size() > 4 && n.compare(n.size() - 4, 4, ".new") == 0) continue;
        struct stat st;
        bool isDir = stat(joinPath(path, n).c_str(), &st) == 0 && S_ISDIR(st.st_mode);
        out.push_back(isDir ? n + "/" : n);
    }
    closedir(d);
    std::sort(out.begin(), out.end());
    return true;
}

void cartio_write_png(const std::string& dir, const std::string& name, const uint8_t* rgba, int w, int h) {
    unsigned char* png = nullptr;
    size_t size = 0;
    if (lodepng_encode32(&png, &size, rgba, w, h) || !png) { free(png); return; }
    OutFile& o = files[joinPath(dir, cartio_safe_name(name))];
    o.data.assign((const char*)png, size);
    o.loaded = o.dirty = true;
    free(png);
    cartio_flush(true);
}

void cartio_flush(bool force) {
    uint64_t t = now_us();
    if (!force && t - lastFlush < 1000000) return;
    lastFlush = t;
    for (auto& kv : files) {
        if (!kv.second.dirty) continue;
        kv.second.dirty = false;
        writeFile(kv.first, kv.second.data);
    }
}
