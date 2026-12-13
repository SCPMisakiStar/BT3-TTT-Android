// Builds a tiny synthetic ISO9660 image (no game data) and checks listing, reads across sectors and exe classification.
#include "../../runtime/vfs/iso_vfs.h"
#include <cstdio>
#include <fcntl.h>
#include <cstdlib>

static void rec(std::vector<uint8_t>& d, uint32_t lba, uint32_t size, bool dir, const std::string& name) {
    size_t base = d.size(); uint8_t ln = name.size(); uint8_t len = 33 + ln + ((33 + ln) & 1);
    d.resize(base + len, 0); uint8_t* r = &d[base]; r[0] = len; r[25] = dir ? 2 : 0; r[32] = ln;
    for (int i = 0; i < 4; i++) { r[2 + i] = lba >> (8 * i); r[10 + i] = size >> (8 * i); }
    std::memcpy(r + 33, name.data(), ln);
}
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)
int main() {
    const int S = 2048; std::vector<uint8_t> img(30 * S, 0);
    uint8_t* pvd = &img[16 * S]; pvd[0] = 1; std::memcpy(pvd + 1, "CD001", 5);
    uint8_t* root = pvd + 156; root[0] = 34; root[2] = 20; root[10] = S & 255; root[11] = S >> 8; root[25] = 2; root[32] = 1;
    std::vector<uint8_t> rd; rec(rd, 20, S, true, std::string("\0", 1)); rec(rd, 20, S, true, std::string("\1", 1));
    rec(rd, 21, S, true, "PSP_GAME"); rec(rd, 22, 5000, false, "BIG.BIN;1"); std::memcpy(&img[20 * S], rd.data(), rd.size());
    std::vector<uint8_t> sd; rec(sd, 21, S, true, std::string("\0", 1)); rec(sd, 20, S, true, std::string("\1", 1)); rec(sd, 25, 8, false, "EBOOT.BIN;1");
    std::memcpy(&img[21 * S], sd.data(), sd.size());
    for (int i = 0; i < 5000; i++) img[22 * S + i] = i * 7;
    std::memcpy(&img[25 * S], "~PSPxxxx", 8);
    char tmpl[] = "/tmp/isoXXXXXX"; int fd = mkstemp(tmpl); CHECK(fd >= 0); CHECK(write(fd, img.data(), img.size()) == ssize_t(img.size())); unlink(tmpl);
    vfs::IsoVolume v(fd, 2); std::string err; CHECK(v.open(&err));
    const vfs::Entry* b = v.find("big.bin"); CHECK(b && b->size == 5000);
    uint8_t buf[300]; CHECK(v.read(*b, 2000, buf, 300) == 300);          // crosses a sector boundary
    for (int i = 0; i < 300; i++) CHECK(buf[i] == uint8_t((2000 + i) * 7));
    CHECK(v.read(*b, 4990, buf, 300) == 10);                              // clipped at EOF
    const vfs::Entry* e = v.find("PSP_GAME/eboot.bin"); CHECK(e);
    CHECK(v.classify(*e) == vfs::ExeKind::EncryptedPSP);
    CHECK(!v.find("nope"));
    vfs::ExeReport rep = vfs::detect_executable(v);   // the synthetic disc has no SYSDIR executable
    CHECK(!rep.processable && rep.path.empty());
    std::printf("iso_vfs_test OK\n"); return 0;
}
