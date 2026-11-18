// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bmh_desktop_doc.hpp"

#include <algorithm>
#include <cctype>
#include <set>

#include "core/safe_write.hpp"
#include "editor/bmh_save_doc.hpp"

namespace fs = std::filesystem;

namespace eddi {

// ---- DeskLayout -----------------------------------------------------------------------------------------

DeskLayout DeskLayout::from_bytes(const em::Bytes& b) {
    if (b.size() != size_t(kDeskBytes)) throw em::FormatError("Schreibtisch-Datei: genau 864 Bytes erwartet");
    DeskLayout l;
    std::copy(b.begin(), b.end(), l.raw_.begin());
    std::set<int> seen;
    int at = l.rec(0)[5];
    while (at != 0) {
        if (at < 1 || at >= kDeskRecords) throw em::FormatError("Schreibtisch-Datei: Eintrag außerhalb der Kette");
        if (!seen.insert(at).second) throw em::FormatError("Schreibtisch-Datei: Zeichenreihenfolge ist ein Kreis");
        at = l.rec(at)[5];
    }
    return l;
}

DeskItem DeskLayout::item(int index) const {
    const uint8_t* r = rec(index);
    DeskItem d;
    d.index = index;
    d.x = (r[0] | r[1] << 8) & 0x0FFF;
    d.hidden = (r[1] & 0x10) != 0;
    d.y = r[2];
    d.w = r[3];
    d.h = r[4];
    d.kind = r[12];
    d.on_desk = r[5] != 0xFF;
    d.open = (r[13] & 0x80) != 0;
    d.folder = r[13] & 0x7F;
    return d;
}

std::vector<int> DeskLayout::order() const {
    std::vector<int> out;
    int at = rec(0)[5];
    while (at != 0 && at < kDeskRecords && out.size() < size_t(kDeskRecords)) {
        out.push_back(at);
        at = rec(at)[5];
    }
    return out;
}

std::string DeskLayout::kind_name(int kind) {
    static const char* icons[30] = {"Tabellen", "Ligaspiele", "Stärken", "Aufstellung", "Erfolge", "Übrige Spiele", "Freundschaftsspiele", "Verlegen",
                                    "Kalender", "Tabellen Halle", "Laden", "Speichern", "Anstoß", "Toto", "Bank", "Trainingslager", "Training", "Transfer",
                                    "Taktik", "Einstellen", "Torschützen", "Werbung", "Stadion", "Statistik", "Umfeld", "Fairplay", "Highscore", "Verträge",
                                    "Bilanz", "Neuer Spieler"};
    if (kind >= 0 && kind < 30) return icons[kind];
    switch (kind) {
    case 50: return "Ordner 1";
    case 51: return "Ordner 2";
    case 52: return "Ordner 3";
    case 53: return "Kurvenansicht";
    case 55: return "Konto";
    case 56: return "Warnlampen";
    case 57: return "Fans";
    case 58: return "Kalender-Schublade";
    case 61: return "Stärke";
    case 64: return "Automatik";
    case 65: return "Nächster Wettbewerb";
    case 66: return "Vereinswappen";
    case 67: return "Gegner";
    case 68: return "Porträt";
    case 69: return "Managername";
    case 70: return "Vereinsname";
    case 72: return "MEN-Schaltfläche";
    }
    return "Schublade " + std::to_string(kind);
}

static int clampi(int v, int lo, int hi) { return std::max(lo, std::min(v, std::max(lo, hi))); }

bool DeskLayout::set_pos(int index, int x, int y) {
    if (index < 1 || index >= kDeskRecords) return false;
    DeskItem d = item(index);
    x = clampi(x, 0, kDeskWidth - d.w);
    y = clampi(y, 0, kDeskHeight - d.h);
    if (x == d.x && y == d.y) return false;
    uint8_t* r = rec(index);
    int raw = (r[0] | r[1] << 8) & 0xF000;
    raw |= x;
    r[0] = uint8_t(raw), r[1] = uint8_t(raw >> 8);
    r[2] = uint8_t(y);
    return true;
}

bool DeskLayout::set_size(int index, int w, int h) {
    if (index < 1 || index >= kDeskRecords) return false;
    DeskItem d = item(index);
    if (d.is_icon()) return false;
    w = clampi(w, 4, kDeskWidth);
    h = clampi(h, 4, kDeskHeight);
    if (w == d.w && h == d.h) return false;
    uint8_t* r = rec(index);
    r[3] = uint8_t(std::min(w, 255));
    r[4] = uint8_t(h);
    set_pos(index, d.x, d.y);  // keep inside the screen with the new size
    return true;
}

void DeskLayout::relink(const std::vector<int>& ord) {
    rec(0)[5] = uint8_t(ord.empty() ? 0 : ord.front());
    std::set<int> listed(ord.begin(), ord.end());
    for (size_t i = 0; i < ord.size(); ++i) {
        uint8_t* r = rec(ord[i]);
        r[5] = uint8_t(i + 1 < ord.size() ? ord[i + 1] : 0);
        r[6] = uint8_t(i > 0 ? ord[i - 1] : 0);
    }
    for (int i = 1; i < kDeskRecords; ++i)
        if (!listed.count(i)) rec(i)[5] = 0xFF;  // not on the desk (prev is left as it was)
}

bool DeskLayout::set_on_desk(int index, bool on) {
    if (index < 1 || index >= kDeskRecords) return false;
    std::vector<int> ord = order();
    auto it = std::find(ord.begin(), ord.end(), index);
    if (on) {
        if (it != ord.end() || item(index).w == 0 || item(index).h == 0) return false;
        ord.push_back(index);
    } else {
        if (it == ord.end()) return false;
        ord.erase(it);
    }
    relink(ord);
    return true;
}

int DeskLayout::folder_count(int folder) const {
    int n = 0;
    for (int i = 1; i <= 30; ++i) {
        const uint8_t* r = rec(i);
        if (r[5] == 0xFF && (r[1] & 0x10) == 0 && (r[13] & 0x7F) == folder) ++n;
    }
    return n;
}

void DeskLayout::apply_folder_sizes() {
    if (!sizes_) return;
    for (int i = 31; i < kDeskRecords; ++i) {
        int k = rec(i)[12] - 50;
        if (k < 0 || k > 2) continue;
        int n = std::min(12, folder_count(k));
        rec(i)[3] = fw_[size_t(n)];
        rec(i)[4] = fh_[size_t(n)];
        set_pos(i, item(i).x, item(i).y);
    }
}

bool DeskLayout::set_location(int index, int location) {
    if (index < 1 || index > 30 || location < -1 || location > 2) return false;
    DeskLayout before = *this;
    if (location < 0) {
        set_on_desk(index, true);
    } else {
        set_on_desk(index, false);
        rec(index)[13] = uint8_t((rec(index)[13] & 0x80) | location);
    }
    apply_folder_sizes();
    return !(*this == before);
}

bool DeskLayout::bring_to_front(int index) {
    std::vector<int> ord = order();
    auto it = std::find(ord.begin(), ord.end(), index);
    if (it == ord.end() || it + 1 == ord.end()) return false;
    ord.erase(it);
    ord.push_back(index);
    relink(ord);
    return true;
}

bool DeskLayout::send_to_back(int index) {
    std::vector<int> ord = order();
    auto it = std::find(ord.begin(), ord.end(), index);
    if (it == ord.end() || it == ord.begin()) return false;
    ord.erase(it);
    ord.insert(ord.begin(), index);
    relink(ord);
    return true;
}

bool DeskLayout::align(const std::vector<int>& items, Align mode) {
    if (items.size() < 2) return false;
    int l = 1 << 30, t = 1 << 30, r = -(1 << 30), b = -(1 << 30);
    for (int i : items) {
        DeskItem d = item(i);
        l = std::min(l, d.x), t = std::min(t, d.y), r = std::max(r, d.x + d.w), b = std::max(b, d.y + d.h);
    }
    bool changed = false;
    for (int i : items) {
        DeskItem d = item(i);
        int x = d.x, y = d.y;
        switch (mode) {
        case Align::Left: x = l; break;
        case Align::Right: x = r - d.w; break;
        case Align::CenterH: x = (l + r - d.w) / 2; break;
        case Align::Top: y = t; break;
        case Align::Bottom: y = b - d.h; break;
        case Align::CenterV: y = (t + b - d.h) / 2; break;
        }
        changed |= set_pos(i, x, y);
    }
    return changed;
}

bool DeskLayout::distribute(const std::vector<int>& items, Distribute mode) {
    if (items.size() < 3) return false;
    bool horiz = mode == Distribute::Horizontal;
    std::vector<DeskItem> v;
    for (int i : items) v.push_back(item(i));
    std::sort(v.begin(), v.end(), [&](const DeskItem& a, const DeskItem& b) { return horiz ? a.x < b.x : a.y < b.y; });
    int first = horiz ? v.front().x : v.front().y;
    int last = horiz ? v.back().x + v.back().w : v.back().y + v.back().h;
    int sum = 0;
    for (const auto& d : v) sum += horiz ? d.w : d.h;
    int n = int(v.size());
    int free_space = last - first - sum;
    bool changed = false;
    int pos = first;
    for (int k = 0; k < n; ++k) {
        const DeskItem& d = v[size_t(k)];
        // rounds the gaps so that the sum of all gaps is exact
        if (horiz) changed |= set_pos(d.index, pos, d.y);
        else changed |= set_pos(d.index, d.x, pos);
        int gap = free_space * (k + 1) / (n - 1) - free_space * k / (n - 1);
        pos += (horiz ? d.w : d.h) + gap;
    }
    return changed;
}

bool DeskLayout::mirror(const std::vector<int>& items) {
    bool changed = false;
    for (int i : items) {
        DeskItem d = item(i);
        changed |= set_pos(i, kDeskWidth - d.x - d.w, d.y);
    }
    return changed;
}

// ---- BmhDesktopDoc ----------------------------------------------------------------------------------------

std::vector<std::string> BmhDesktopDoc::files() const {
    std::vector<std::string> out;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(folder_, ec)) {
        if (!e.is_regular_file()) continue;
        std::string ext = e.path().extension().string();
        for (char& c : ext) c = char(std::toupper(static_cast<unsigned char>(c)));
        if (ext == ".MEN") out.push_back(e.path().filename().string());
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool BmhDesktopDoc::open_file(const std::string& name) {
    try {
        em::Bytes b = em::read_file(folder_ / name);
        layout_ = DeskLayout::from_bytes(b);
    } catch (const std::exception& e) {
        status_ = name + ": " + e.what();
        return false;
    }
    if (sizes_) layout_.set_folder_sizes(fw_, fh_);
    original_ = layout_;
    undo_.clear();
    redo_.clear();
    source_ = name;
    file_ = name;
    save_ = nullptr;
    slot_ = -1;
    open_ = true;
    dirty_ = false;
    revision_++;
    status_ = name + " geladen";
    return true;
}

bool BmhDesktopDoc::open_slot(BmhSaveDoc* save, int slot) {
    if (!save) {
        status_ = "Kein Savegame geöffnet";
        return false;
    }
    try {
        layout_ = DeskLayout::from_bytes(save->desktop_slot(slot));
    } catch (const std::exception& e) {
        status_ = std::string("Savegame: ") + e.what();
        return false;
    }
    if (sizes_) layout_.set_folder_sizes(fw_, fh_);
    original_ = layout_;
    undo_.clear();
    redo_.clear();
    source_ = "Savegame, Manager " + std::to_string(slot + 1);
    file_.clear();
    save_ = save;
    slot_ = slot;
    open_ = true;
    dirty_ = false;
    revision_++;
    status_ = source_ + " geladen";
    return true;
}

bool BmhDesktopDoc::commit(DeskLayout next) {
    if (next == layout_) return false;
    undo_.push_back(layout_);
    if (undo_.size() > 300) undo_.erase(undo_.begin());
    redo_.clear();
    layout_ = std::move(next);
    touch();
    return true;
}

#define EDIT(expr) \
    do { \
        DeskLayout n = layout_; \
        if (!(n.expr)) return false; \
        return commit(std::move(n)); \
    } while (0)

bool BmhDesktopDoc::set_pos(int index, int x, int y) { EDIT(set_pos(index, x, y)); }
bool BmhDesktopDoc::set_size(int index, int w, int h) { EDIT(set_size(index, w, h)); }
bool BmhDesktopDoc::set_on_desk(int index, bool on) { EDIT(set_on_desk(index, on)); }
bool BmhDesktopDoc::set_location(int index, int location) { EDIT(set_location(index, location)); }
void BmhDesktopDoc::set_folder_sizes(const std::array<uint8_t, 13>& w, const std::array<uint8_t, 13>& h) {
    fw_ = w;
    fh_ = h;
    sizes_ = true;
    layout_.set_folder_sizes(w, h);
    original_.set_folder_sizes(w, h);
}
bool BmhDesktopDoc::bring_to_front(int index) { EDIT(bring_to_front(index)); }
bool BmhDesktopDoc::send_to_back(int index) { EDIT(send_to_back(index)); }
bool BmhDesktopDoc::align(const std::vector<int>& items, Align mode) { EDIT(align(items, mode)); }
bool BmhDesktopDoc::distribute(const std::vector<int>& items, Distribute mode) { EDIT(distribute(items, mode)); }
bool BmhDesktopDoc::mirror(const std::vector<int>& items) { EDIT(mirror(items)); }

bool BmhDesktopDoc::move_group(const std::vector<int>& items, int dx, int dy) {
    DeskLayout n = layout_;
    bool changed = false;
    for (int i : items) {
        DeskItem d = n.item(i);
        changed |= n.set_pos(i, d.x + dx, d.y + dy);
    }
    return changed && commit(std::move(n));
}

void BmhDesktopDoc::begin_change() {
    undo_.push_back(layout_);
    if (undo_.size() > 300) undo_.erase(undo_.begin());
    redo_.clear();
}

void BmhDesktopDoc::end_change() {
    if (!undo_.empty() && undo_.back() == layout_) undo_.pop_back();
}

bool BmhDesktopDoc::apply_move(const std::vector<int>& items, int dx, int dy, const DeskLayout& base) {
    DeskLayout n = base;
    for (int i : items) {
        DeskItem d = n.item(i);
        n.set_pos(i, d.x + dx, d.y + dy);
    }
    if (n == layout_) return false;
    layout_ = std::move(n);
    touch();
    return true;
}

bool BmhDesktopDoc::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(layout_);
    layout_ = undo_.back();
    undo_.pop_back();
    touch();
    return true;
}

bool BmhDesktopDoc::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(layout_);
    layout_ = redo_.back();
    redo_.pop_back();
    touch();
    return true;
}

bool BmhDesktopDoc::save() {
    if (!open_) return true;
    try {
        if (slot_ >= 0) {
            if (!save_->set_desktop_slot(slot_, layout_.bytes())) throw std::runtime_error(save_->status());
        } else {
            safe_write(folder_ / file_, layout_.bytes());
        }
    } catch (const std::exception& e) {
        status_ = std::string("Speichern fehlgeschlagen: ") + e.what();
        return false;
    }
    original_ = layout_;
    dirty_ = false;
    revision_++;
    status_ = slot_ >= 0 ? source_ + " in das Savegame übernommen (Savegame speichern nicht vergessen)" : file_ + " gespeichert";
    return true;
}

bool BmhDesktopDoc::save_as(const std::string& name_in) {
    std::string name = name_in;
    if (name.empty() || name.find_first_of("\\/:*?\"<>|") != std::string::npos) {
        status_ = "Ungültiger Dateiname";
        return false;
    }
    std::string up = name;
    for (char& c : up) c = char(std::toupper(static_cast<unsigned char>(c)));
    if (up.size() < 4 || up.substr(up.size() - 4) != ".MEN") name += ".MEN";
    try {
        safe_write(folder_ / name, layout_.bytes());
    } catch (const std::exception& e) {
        status_ = std::string("Speichern fehlgeschlagen: ") + e.what();
        return false;
    }
    file_ = name;
    source_ = name;
    slot_ = -1;
    save_ = nullptr;
    original_ = layout_;
    dirty_ = false;
    revision_++;
    status_ = name + " gespeichert";
    return true;
}

void BmhDesktopDoc::revert() {
    if (!open_) return;
    layout_ = original_;
    undo_.clear();
    redo_.clear();
    dirty_ = false;
    revision_++;
}

} // namespace eddi
