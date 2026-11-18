// SPDX-License-Identifier: GPL-3.0-only
#include "formats/bmp_exe.hpp"

#include <algorithm>

namespace bmp {

bool ExePack::patch(size_t at, uint8_t value) {
    if (at >= image.size()) return false;
    if (image[at] == value) return true;
    const int32_t s = source[at];
    if (s < 0) return false;
    packed[size_t(s)] = value;
    for (size_t k = 0; k < image.size(); ++k)  // one packed byte can feed several places of the image (the verbatim start and a copy command)
        if (source[k] == s) image[k] = value;
    return true;
}

ExePack unpack_exe(const Bytes& exe) {
    if (exe.size() < 0x1c || exe[0] != 'M' || exe[1] != 'Z') throw em::FormatError("EXE: MZ-Kennung fehlt");
    const size_t last_page = em::le16(exe, 2), pages = em::le16(exe, 4), header = size_t(em::le16(exe, 8)) * 16, cs = em::le16(exe, 0x16);
    size_t file_size = pages * 512;
    if (last_page) file_size = file_size > 512 - last_page ? file_size - (512 - last_page) : 0;
    file_size = std::min(file_size, exe.size());
    if (header >= file_size) throw em::FormatError("EXE: Kopf größer als die Datei");
    const size_t eh = cs * 16;
    if (header + eh + 18 > exe.size()) throw em::FormatError("EXE: EXEPACK-Kopf fehlt");
    auto sig = [&](size_t o) { return exe[header + eh + o] == 'R' && exe[header + eh + o + 1] == 'B'; };
    if (!sig(14) && !sig(16)) throw em::FormatError("EXE: keine EXEPACK-Kennung 'RB'");
    const size_t dest_len = size_t(em::le16(exe, header + eh + 12)) * 16;
    if (dest_len < eh) throw em::FormatError("EXE: EXEPACK-Ziel kleiner als die Quelle");
    ExePack r;
    r.packed = exe;
    r.header = header;
    r.image.assign(dest_len, 0);
    r.source.assign(dest_len, -1);
    for (size_t i = 0; i < eh; ++i) {  // the first part of the packed image is the start of the unpacked image
        r.image[i] = exe[header + i];
        r.source[i] = int32_t(header + i);
    }
    size_t src = eh, dst = dest_len;
    while (src > 0 && exe[header + src - 1] == 0xff) --src;
    for (;;) {
        if (src < 3) throw em::FormatError("EXE: EXEPACK-Datenstrom beschädigt");
        const uint8_t op = exe[header + src - 1];
        const size_t count = size_t(exe[header + src - 3]) | size_t(exe[header + src - 2]) << 8;
        src -= 3;
        const uint8_t kind = op & 0xfe;
        if (kind == 0xb0) {
            if (src < 1 || dst < count) throw em::FormatError("EXE: EXEPACK-Datenstrom beschädigt");
            const uint8_t fill = exe[header + src - 1];
            --src;
            for (size_t k = 0; k < count; ++k) {
                r.image[dst - 1 - k] = fill;
                r.source[dst - 1 - k] = -1;
            }
            dst -= count;
        } else if (kind == 0xb2) {
            if (src < count || dst < count) throw em::FormatError("EXE: EXEPACK-Datenstrom beschädigt");
            for (size_t k = 0; k < count; ++k) {
                r.image[dst - count + k] = exe[header + src - count + k];
                r.source[dst - count + k] = int32_t(header + src - count + k);
            }
            src -= count;
            dst -= count;
        } else {
            throw em::FormatError("EXE: unbekannter EXEPACK-Befehl");
        }
        if (op & 1) break;
    }
    return r;
}

} // namespace bmp
