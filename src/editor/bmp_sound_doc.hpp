// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Sounds of Bundesliga Manager Professional: SOUND\DIGI.VOC (five Creative Voice Files one behind the other: whistle, goal, crowd loop, injury, missed
// chance) and the FM title music SOUND\BM2TITLE.CMF. Formats as documented in the (MIT licensed) port "bundesliga-manager-rs" (docs/re/voc.md, cmf.md).
// The game reads DIGI.VOC with the fixed slot lengths 7018, 16080, 29084, 22331, 15813 bytes (a table in BMMAIN.EXE), so a replaced sound is brought to the
// length and the sample rate of its slot: the file keeps its size and its block structure (the crowd keeps its repeat block). No user interface.
#include <filesystem>
#include <string>
#include <vector>

#include "formats/binary.hpp"

namespace eddi {

class BmpSoundDoc {
public:
    explicit BmpSoundDoc(const std::filesystem::path& game_folder) : dir_(game_folder / "SOUND") {}
    static constexpr size_t kVoices = 5;

    bool load();
    bool save();                         // writes the changed files (one-time .bak each); read back before the file is replaced
    bool dirty() const;
    // entries 0..4: the voices of DIGI.VOC, entry 5: the title music (CMF)
    size_t count() const { return (voc_ok_ ? kVoices : 0) + (cmf_ok_ ? 1 : 0); }
    std::string name(size_t i) const;
    bool is_music(size_t i) const { return i >= kVoices; }
    int rate(size_t i) const;            // Hz (voices)
    size_t samples(size_t i) const;      // voices: samples; music: bytes
    double seconds(size_t i) const;
    std::string info(size_t i) const;    // German one-line description
    bool changed(size_t i) const;

    em::Bytes voice_wav(size_t i) const;                       // the voice as a WAV file (8 bit unsigned mono)
    em::Bytes file_bytes(size_t i) const { return i >= kVoices ? cmf_ : voice_wav(i); }   // what an export writes
    bool replace_voice_from_wav(size_t i, const em::Bytes& wav);   // PCM 8/16 bit mono/stereo, any rate: resampled, trimmed or padded with silence
    bool replace_music(const em::Bytes& cmf);                   // a CTMF file
    void reset(size_t i);
    const std::string& status() const { return status_; }

private:
    struct Slot {
        size_t begin = 0, length = 0;   // inside voc_
        size_t data = 0, count = 0;     // sample bytes inside voc_
        int rate = 0;
    };
    std::filesystem::path dir_;
    em::Bytes voc_, voc_orig_, cmf_, cmf_orig_;
    Slot slot_[kVoices];
    bool voc_ok_ = false, cmf_ok_ = false;
    std::string status_;
    bool parse_voc();
};

// Reads a PCM WAV file (8/16 bit, 1/2 channels) into mono samples in -1..1 and its rate; false for other formats.
bool read_wav_pcm(const em::Bytes& wav, std::vector<float>& mono, int& rate);

} // namespace eddi
