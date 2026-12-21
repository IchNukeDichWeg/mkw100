// mkw100 racers-1024: racers with the same vehicle and character share one kart archive.
//
// Every racer loads its own kart archive (ArchiveMgr::LoadKartArchive, one ArchivesHolder per
// racer) into the race scene's MEM2 archive heap, even when it is the file another racer already
// loaded: about 140 KB each. At 1024 racers that was 1003 kart archives, 148 MB, of only 12
// different files, and the struct heaps and the arena ran out while the race built its Lakitus
// (r1k-1024a). Past 255 racers a kart archive whose path and heap match one that is loaded is
// mounted from that copy instead.
//
// ArchiveFile (0x24 bytes): +0x4 EGG::Archive*, +0x8 the archive (decompressed), +0xC its size,
// +0x10 the heap it came from, +0x14..+0x1C the file as read (freed once decompressed), +0x20 the
// state (4 mounted). ArchiveFile::Load (0x80518E10) reads, decompresses and mounts it;
// EGG::Archive::Mount gives one EGG::Archive per archive address and counts its mounts at +0x14,
// which EGG::Archive::Unmount counts down. A shared file gets the loaded file's EGG::Archive (one
// mount more), archive, size and heap. Four functions free the archive at +0x8 when it is set:
// the destructor (0x80518CF4), ClearAll (0x80519240), Unmount (0x805192CC) and ClearArchive
// (0x80519370). Before them a file that still shares its archive with another lets go of it
// (+0x8..+0x10 set to 0), so only the last one frees it, whichever that is.
//
// What is recorded lives in a scene's heaps: before one is emptied or destroyed (race_heap.cpp:
// EGG::ExpHeap::FreeAll and destroy, MEMDestroyExpHeap) the files and archives in it are forgotten
// (KartShare_ForgetHeap). Kept, the next race (whose heaps the game builds at the same addresses)
// mounted race 1's archives, by then freed and reused: G3D's writes into them (resource flags of
// 1) broke heap headers and vtables of other objects, and race 2 of a 1024-racer Grand Prix crashed
// (r1k-gp1024h, r1k-gp1024n).
//
// The archive is read only once loaded (G3D binds a model's textures in place, the same way for
// every racer). Up to 255 racers nothing changes. ArchiveFile::Load has one native wrapper, in
// hud_speedometer.cpp, which calls KartShare_ArchiveFileLoad first.

#include "abi_bridge.h"
#include "guest_function_imports.h"
#include "guest_abi/wide_bytes.h"
#include "memory.h"
#include "runtime_log.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

constexpr uint32_t kFileArchive = 0x4;   // EGG::Archive*
constexpr uint32_t kFileBuffer = 0x8;    // the decompressed archive
constexpr uint32_t kFileSize = 0xC;
constexpr uint32_t kFileHeap = 0x10;     // EGG::Heap* it came from
constexpr uint32_t kFileRaw = 0x14;      // the file as read, its size and heap
constexpr uint32_t kFileRawSize = 0x18;
constexpr uint32_t kFileRawHeap = 0x1C;
constexpr uint32_t kFileState = 0x20;
constexpr uint32_t kStateCleared = 0;
constexpr uint32_t kStateMounted = 4;
constexpr uint32_t kArchiveMounts = 0x14;  // EGG::Archive
constexpr uint32_t kPathMax = 0x100;       // ArchivesHolder::LoadArchives builds it in 0x100 bytes
constexpr uint32_t kLogStep = 256;

std::mutex g_lock;
std::map<std::pair<std::string, uint32_t>, uint32_t> g_loaded;  // (path, heap) -> a file holding it
std::unordered_map<uint32_t, std::vector<uint32_t>> g_users;    // archive -> the files mounting it
uint32_t g_shared = 0;
uint64_t g_savedBytes = 0;

std::string GuestPath(uint32_t address) {
    std::string path;
    for (uint32_t i = 0; i < kPathMax; ++i) {
        const char c = char(Memory::Read8(address + i));
        if (c == 0) break;
        path.push_back(c);
    }
    return path;
}

// Kart archives: Race/Kart/<vehicle>-<character>..., and the CPU skins (base_skins.cpp) under
// mkw100/skins/.
bool KartPath(const std::string& path) {
    const size_t start = !path.empty() && path[0] == '/' ? 1 : 0;
    return path.compare(start, 10, "Race/Kart/") == 0 || path.compare(start, 13, "mkw100/skins/") == 0;
}

// g_lock held. Mounts the archive `owner` holds in `file` too.
bool Share(uint32_t file, uint32_t owner) {
    const uint32_t archive = Memory::Read32(owner + kFileArchive);
    const uint32_t buffer = Memory::Read32(owner + kFileBuffer);
    if (Memory::Read32(owner + kFileState) != kStateMounted || archive == 0 || buffer == 0) return false;
    const auto users = g_users.find(buffer);
    if (users == g_users.end() || std::find(users->second.begin(), users->second.end(), owner) == users->second.end()) {
        return false;
    }
    const uint32_t mounts = Memory::Read32(archive + kArchiveMounts);
    if (mounts == 0) return false;
    const uint32_t size = Memory::Read32(owner + kFileSize);
    Memory::Write32(archive + kArchiveMounts, mounts + 1);
    Memory::Write32(file + kFileArchive, archive);
    Memory::Write32(file + kFileBuffer, buffer);
    Memory::Write32(file + kFileSize, size);
    Memory::Write32(file + kFileHeap, Memory::Read32(owner + kFileHeap));
    Memory::Write32(file + kFileRaw, 0);
    Memory::Write32(file + kFileRawSize, 0);
    Memory::Write32(file + kFileRawHeap, 0);
    Memory::Write32(file + kFileState, kStateMounted);
    users->second.push_back(file);
    g_savedBytes += size;
    if (g_shared++ % kLogStep == 0) {
        RT_LOGF("kart-share", "%u kart archive loads shared so far, %u MiB not loaded again\n", g_shared,
                uint32_t(g_savedBytes >> 20));
    }
    return true;
}

// Before a function that frees the file's archive: a file that shares it with others lets go of
// it, and a path that named this file names one of the others.
void Release(uint32_t file) {
    if (file == 0) return;
    const uint32_t buffer = Memory::Read32(file + kFileBuffer);
    if (buffer == 0) return;
    std::lock_guard<std::mutex> lock(g_lock);
    const auto users = g_users.find(buffer);
    if (users == g_users.end()) return;
    std::vector<uint32_t>& list = users->second;
    const auto self = std::find(list.begin(), list.end(), file);
    if (self == list.end()) return;
    list.erase(self);
    for (auto it = g_loaded.begin(); it != g_loaded.end();) {
        if (it->second != file) {
            ++it;
        } else if (list.empty()) {
            it = g_loaded.erase(it);
        } else {
            it->second = list.front();
            ++it;
        }
    }
    if (list.empty()) {
        g_users.erase(users);  // the last one: the game frees the archive
        return;
    }
    Memory::Write32(file + kFileBuffer, 0);
    Memory::Write32(file + kFileSize, 0);
    Memory::Write32(file + kFileHeap, 0);
}

} // namespace

// ArchiveFile::Load(this, path, heap, compressed, align, fileHeap, ...), from its one wrapper
// (hud_speedometer.cpp). A kart archive past 255 racers is mounted from a loaded copy, or loaded
// and recorded, and the call returns true; any other load is left to the caller (false).
bool KartShare_ArchiveFileLoad(CpuContext* ctx) {
    const uint32_t file = ctx->gpr[3];
    const uint32_t heap = ctx->gpr[5];
    if (!WideBytes::Enabled() || Memory::Read32(file + kFileState) != kStateCleared) return false;
    std::pair<std::string, uint32_t> key{GuestPath(ctx->gpr[4]), heap};
    if (!KartPath(key.first)) return false;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        const auto loaded = g_loaded.find(key);
        if (loaded != g_loaded.end()) {
            if (Share(file, loaded->second)) {
                ctx->gpr[3] = Memory::Read32(file + kFileArchive);  // as Load returns from the mount
                return true;
            }
            g_loaded.erase(loaded);
        }
    }
    MKW_GUEST_NEXT(80518E10)(ctx);
    const uint32_t buffer = Memory::Read32(file + kFileBuffer);
    if (Memory::Read32(file + kFileState) != kStateMounted || buffer == 0) return true;
    std::lock_guard<std::mutex> lock(g_lock);
    g_loaded[key] = file;
    g_users[buffer] = {file};  // a new archive, whatever an old one at this address left behind
    return true;
}

// Before the heap spanning [start, end) is emptied or destroyed (race_heap.cpp): forget the files
// and archives in it.
void KartShare_ForgetHeap(uint32_t start, uint32_t end) {
    if (start >= end) return;
    const auto in = [&](uint32_t a) { return a >= start && a < end; };
    std::lock_guard<std::mutex> lock(g_lock);
    if (g_users.empty() && g_loaded.empty()) return;
    size_t forgot = 0;
    std::unordered_set<uint32_t> kept;
    for (auto it = g_users.begin(); it != g_users.end();) {
        if (in(it->first)) {
            forgot++;
            it = g_users.erase(it);
            continue;
        }
        auto& list = it->second;
        list.erase(std::remove_if(list.begin(), list.end(), in), list.end());
        if (list.empty()) {
            forgot++;
            it = g_users.erase(it);
            continue;
        }
        kept.insert(list.begin(), list.end());
        ++it;
    }
    for (auto it = g_loaded.begin(); it != g_loaded.end();) {
        if (in(it->second) || in(it->first.second) || kept.count(it->second) == 0) {
            it = g_loaded.erase(it);
        } else {
            ++it;
        }
    }
    static uint32_t logged = 0;
    if (forgot != 0 && logged++ < 8) {
        RT_LOGF("kart-share", "heap 0x%08X-0x%08X emptied: %zu shared kart archives forgotten\n", start, end, forgot);
    }
}

extern "C" void KartShare_ArchiveFileDtor_80518cf4(CpuContext* ctx) {
    Release(ctx->gpr[3]);
    MKW_GUEST_NEXT(80518CF4)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x80518CF4, KartShare_ArchiveFileDtor_80518cf4, "KartShare_ArchiveFileDtor_80518cf4");

extern "C" void KartShare_ArchiveFileClearAll_80519240(CpuContext* ctx) {
    Release(ctx->gpr[3]);
    MKW_GUEST_NEXT(80519240)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x80519240, KartShare_ArchiveFileClearAll_80519240, "KartShare_ArchiveFileClearAll_80519240");

extern "C" void KartShare_ArchiveFileUnmount_805192cc(CpuContext* ctx) {
    Release(ctx->gpr[3]);
    MKW_GUEST_NEXT(805192CC)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x805192CC, KartShare_ArchiveFileUnmount_805192cc, "KartShare_ArchiveFileUnmount_805192cc");

extern "C" void KartShare_ArchiveFileClearArchive_80519370(CpuContext* ctx) {
    Release(ctx->gpr[3]);
    MKW_GUEST_NEXT(80519370)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0x80519370, KartShare_ArchiveFileClearArchive_80519370, "KartShare_ArchiveFileClearArchive_80519370");
