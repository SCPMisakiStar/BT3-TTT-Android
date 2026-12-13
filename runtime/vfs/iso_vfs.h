// Engine 2.0 VFS: read-only ISO9660 volume over a file descriptor (a SAF fd on Android). No extraction, block reads, small LRU cache.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <list>
#include <map>
#include <mutex>
#include <string>
#include <unistd.h>
#include <unordered_map>
#include <vector>

namespace vfs {

struct Entry { uint32_t lba = 0; uint32_t size = 0; bool dir = false; };

enum class ExeKind { Unknown, PlainElf, EncryptedPSP, Pbp };

class IsoVolume {
public:
    static constexpr uint32_t kSector = 2048;
    explicit IsoVolume(int fd, size_t cache_sectors = 256) : fd_(fd), cap_(cache_sectors) {}

    bool open(std::string* err = nullptr) {
        uint8_t pvd[kSector];
        if (!read_sector(16, pvd) || std::memcmp(pvd + 1, "CD001", 5) != 0) { if (err) *err = "not an ISO 9660 volume"; return false; }
        const uint8_t* root = pvd + 156;
        return walk(u32(root + 2), u32(root + 10), "", err);
    }

    // paths are case-insensitive, '/' separated, without the ";1" version suffix
    const Entry* find(std::string path) const {
        auto it = index_.find(norm(path)); return it == index_.end() ? nullptr : &it->second;
    }
    const std::map<std::string, Entry>& entries() const { return index_; }

    // returns bytes read (0 on error / past the end)
    size_t read(const Entry& e, uint64_t offset, void* out, size_t len) {
        if (e.dir || offset >= e.size) return 0;
        if (len > e.size - offset) len = static_cast<size_t>(e.size - offset);
        auto* dst = static_cast<uint8_t*>(out); size_t done = 0;
        while (done < len) {
            uint64_t pos = offset + done; uint32_t sec = e.lba + static_cast<uint32_t>(pos / kSector); size_t in = pos % kSector;
            uint8_t s[kSector]; if (!cached(sec, s)) break;
            size_t n = std::min<size_t>(kSector - in, len - done);
            std::memcpy(dst + done, s + in, n); done += n;
        }
        return done;
    }

    // Classify the main executable by its magic. The engine never decrypts anything: EncryptedPSP is reported and refused upstream.
    ExeKind classify(const Entry& e) {
        uint8_t m[4] = {0}; if (read(e, 0, m, 4) < 4) return ExeKind::Unknown;
        if (!std::memcmp(m, "\x7f" "ELF", 4)) return ExeKind::PlainElf;
        if (!std::memcmp(m, "~PSP", 4)) return ExeKind::EncryptedPSP;
        if (!std::memcmp(m, "\0PBP", 4)) return ExeKind::Pbp;
        return ExeKind::Unknown;
    }

private:
    static uint32_t u32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24; }
    static std::string norm(std::string s) {
        std::string o; for (char c : s) { if (c == '\\') c = '/'; o += (c >= 'a' && c <= 'z') ? char(c - 32) : c; }
        while (!o.empty() && o[0] == '/') o.erase(0, 1);
        return o;
    }
    bool read_sector(uint32_t lba, uint8_t* out) { return pread(fd_, out, kSector, off_t(lba) * kSector) == ssize_t(kSector); }
    bool cached(uint32_t lba, uint8_t* out) {   // copies under the lock: concurrent readers are safe
        std::lock_guard<std::mutex> g(mu_);
        auto it = map_.find(lba);
        if (it != map_.end()) { lru_.splice(lru_.begin(), lru_, it->second); std::memcpy(out, it->second->data.data(), kSector); return true; }
        Block b; b.lba = lba; b.data.resize(kSector);
        if (!read_sector(lba, b.data.data())) return false;
        std::memcpy(out, b.data.data(), kSector);
        lru_.push_front(std::move(b)); map_[lba] = lru_.begin();
        if (lru_.size() > cap_) { map_.erase(lru_.back().lba); lru_.pop_back(); }
        return true;
    }
    bool walk(uint32_t lba, uint32_t size, const std::string& prefix, std::string* err) {
        if (size > (64u << 20)) { if (err) *err = "directory too large"; return false; }
        std::vector<uint8_t> d(size);
        for (uint32_t o = 0; o < size; o += kSector) { uint8_t s[kSector]; if (!read_sector(lba + o / kSector, s)) { if (err) *err = "read error in directory"; return false; } std::memcpy(&d[o], s, std::min<uint32_t>(kSector, size - o)); }
        uint32_t p = 0;
        while (p < size) {
            uint8_t n = d[p];
            if (n == 0) { p = (p / kSector + 1) * kSector; continue; }
            if (p + n > size || n < 34) break;
            const uint8_t* r = &d[p]; p += n;
            uint8_t ln = r[32]; if (33u + ln > n) continue;
            if (ln == 1 && (r[33] == 0 || r[33] == 1)) continue;
            std::string name(reinterpret_cast<const char*>(r + 33), ln);
            size_t semi = name.find(';'); if (semi != std::string::npos) name.resize(semi);
            Entry e; e.lba = u32(r + 2); e.size = u32(r + 10); e.dir = r[25] & 2;
            std::string full = prefix.empty() ? norm(name) : prefix + "/" + norm(name);
            index_[full] = e;
            if (e.dir && !walk(e.lba, e.size, full, err)) return false;
        }
        return true;
    }
    struct Block { uint32_t lba; std::vector<uint8_t> data; };
    int fd_; size_t cap_; std::mutex mu_;
    std::list<Block> lru_; std::unordered_map<uint32_t, std::list<Block>::iterator> map_;
    std::map<std::string, Entry> index_;
};

// Looks for the game executable inside PSP_GAME/SYSDIR and reports what the engine can do with it. Nothing is read beyond 4 magic bytes.
struct ExeReport { std::string path; ExeKind kind = ExeKind::Unknown; bool processable = false; std::string message; };
inline ExeReport detect_executable(IsoVolume& v) {
    static const char* candidates[] = {"PSP_GAME/SYSDIR/EBOOT.OLD", "PSP_GAME/SYSDIR/EBOOT.BIN", "PSP_GAME/SYSDIR/BOOT.BIN"};
    ExeReport r; bool found = false;
    for (const char* c : candidates) {
        const Entry* e = v.find(c); if (!e) continue;
        found = true; ExeKind k = v.classify(*e);
        if (k == ExeKind::PlainElf) { r.path = c; r.kind = k; r.processable = true; r.message = "plain executable found"; return r; }
        if (r.path.empty()) { r.path = c; r.kind = k; }
    }
    if (!found) r.message = "no executable found in PSP_GAME/SYSDIR";
    else if (r.kind == ExeKind::EncryptedPSP) r.message = "the executable on this disc is encrypted (~PSP); DragonLR does not decrypt, so this ISO is not supported";
    else r.message = "the executable has an unrecognised format";
    return r;
}

}  // namespace vfs
