// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Document logic of the BMH desktop ("Schreibtisch") layout editor. A layout is 54 records of 16 bytes
// (M3.MEN, STANDARD.MEN, user .MEN files, or one of the five manager slots of a savegame, block accd8).
// Records are a doubly linked list in drawing order (head = record 0, byte 5 = first, +5 next, +6
// previous, 0xFF = not on the desk). Format notes: OpenBMH docs/formats/M3MEN.md. No user interface.
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "formats/binary.hpp"

namespace eddi {

class BmhSaveDoc;

constexpr int kDeskRecords = 54, kDeskRecordSize = 16, kDeskBytes = kDeskRecords * kDeskRecordSize;
constexpr int kDeskWidth = 320, kDeskHeight = 240;

struct DeskItem {
    int index = 0;      // record number 1..53
    int x = 0, y = 0;   // top-left corner on the 320 x 240 screen
    int w = 0, h = 0;
    int kind = 0;       // 0..29 buttons, 50..72 drawers
    bool on_desk = false;
    bool hidden = false;  // bit 12 of x
    bool open = false;    // drawer open (+13 bit 7)
    int folder = 0;       // +13 bits 0..6: id of the folder the item was put into
    bool is_icon() const { return kind < 50; }
};

enum class Align { Left, CenterH, Right, Top, CenterV, Bottom };
enum class Distribute { Horizontal, Vertical };

class DeskLayout {
public:
    DeskLayout() { raw_.fill(0); }
    // Accepts exactly 864 bytes; throws FormatError for a broken chain (cycle, index out of range)
    static DeskLayout from_bytes(const em::Bytes& b);
    em::Bytes bytes() const { return em::Bytes(raw_.begin(), raw_.end()); }
    bool operator==(const DeskLayout& o) const { return raw_ == o.raw_; }

    DeskItem item(int index) const;           // 1..53
    std::vector<int> order() const;           // record numbers on the desk, back to front
    static std::string kind_name(int kind);   // German name of a button or drawer

    // Editing (all clamp into the screen). Return false if nothing could change.
    bool set_pos(int index, int x, int y);
    bool set_size(int index, int w, int h);   // drawers only; buttons are always 32 x 25
    // Icons that are not on the desk lie in a folder (record +13, bits 0..6 = folder 0..2). Moving an icon into a
    // folder or back changes the child count of the folder drawers, whose size the game derives from it.
    bool set_location(int index, int location);    // -1 = desk, 0..2 = folder (icons 1..30 only)
    int folder_count(int folder) const;
    void set_folder_sizes(const std::array<uint8_t, 13>& widths, const std::array<uint8_t, 13>& heights) { fw_ = widths; fh_ = heights; sizes_ = true; }
    bool set_on_desk(int index, bool on);     // off = removed from the drawing chain, on = added in front
    bool bring_to_front(int index);
    bool send_to_back(int index);
    bool align(const std::vector<int>& items, Align mode);
    bool distribute(const std::vector<int>& items, Distribute mode);  // equal gaps between the outer items
    bool mirror(const std::vector<int>& items);  // left/right inside the screen

private:
    std::array<uint8_t, kDeskBytes> raw_{};
    uint8_t* rec(int i) { return raw_.data() + i * kDeskRecordSize; }
    const uint8_t* rec(int i) const { return raw_.data() + i * kDeskRecordSize; }
    void relink(const std::vector<int>& order);
    std::array<uint8_t, 13> fw_{}, fh_{};
    bool sizes_ = false;
    void apply_folder_sizes();
};

// The document: one layout from a file or a savegame slot, with undo/redo and a dirty flag.
class BmhDesktopDoc {
public:
    explicit BmhDesktopDoc(const std::filesystem::path& game_folder) : folder_(game_folder) {}

    std::vector<std::string> files() const;   // names of the *.MEN files in the game folder
    bool open_file(const std::string& name);
    bool open_slot(BmhSaveDoc* save, int slot);   // slot 0..4 of the savegame
    bool is_open() const { return open_; }
    const std::string& source() const { return source_; }

    const DeskLayout& layout() const { return layout_; }
    bool dirty() const { return dirty_; }
    unsigned revision() const { return revision_; }
    const std::string& status() const { return status_; }

    // Every change below is one undo step.
    bool set_pos(int index, int x, int y);
    bool move_group(const std::vector<int>& items, int dx, int dy);
    bool set_size(int index, int w, int h);
    bool set_location(int index, int location);
    void set_folder_sizes(const std::array<uint8_t, 13>& widths, const std::array<uint8_t, 13>& heights);
    bool set_on_desk(int index, bool on);
    bool bring_to_front(int index);
    bool send_to_back(int index);
    bool align(const std::vector<int>& items, Align mode);
    bool distribute(const std::vector<int>& items, Distribute mode);
    bool mirror(const std::vector<int>& items);
    // For dragging: call begin_change() once, then apply_* any number of times without extra undo steps
    void begin_change();
    bool apply_move(const std::vector<int>& items, int dx, int dy, const DeskLayout& base);
    void end_change();   // drops the undo step of begin_change() if nothing changed
    bool undo();
    bool redo();
    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }

    bool save();    // file: .MEN with .bak; slot: written into the savegame document (save it there)
    bool save_as(const std::string& name);  // new .MEN file in the game folder
    void revert();

private:
    std::filesystem::path folder_;
    DeskLayout layout_, original_;
    std::vector<DeskLayout> undo_, redo_;
    std::array<uint8_t, 13> fw_{}, fh_{};
    bool sizes_ = false;
    std::string source_, file_;
    BmhSaveDoc* save_ = nullptr;
    int slot_ = -1;
    bool open_ = false, dirty_ = false;
    unsigned revision_ = 0;
    std::string status_;

    bool commit(DeskLayout next);
    void touch() { dirty_ = true; revision_++; }
};

} // namespace eddi
