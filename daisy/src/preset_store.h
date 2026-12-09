// Presets: 10 named slots in QSPI flash, each holding every preset parameter (params.h IsPresetParam: every saveable
// parameter, the control layout included, but preset_glide), recalled as MIDI writes (param_store.h) by the preset
// parameter, Program Change, the FS2 tap and FS2 + FS1 (host_session.cpp). Host-portable (no libDaisy), so
// tests/preset_store_test.cpp covers it.
//
// Layout: preset N (1-10) has two 4 KB copies, A at kBase + (2 (N - 1)) x 4 KB and B right after it (QSPI 0x903E0000 -
// 0x903F3FFF): past the largest BOOT_SRAM image and below the saved values (saved_store.h), so a firmware update, which
// erases only the image's sectors, leaves them alone. A copy is a 20-byte header (magic "BTPR", format version,
// sequence number, payload length, CRC-32 of the payload; uint32 little-endian) and the payload. Format 1's payload
// (1153 bytes): the name's length in bytes, the name (UTF-8, at most kNameChars code points in kNameBytes bytes, zero
// padded; ValidName), then a saved_store.h payload (Encode: a bitmap of the stored ids and a float32 per id).
//
// Versions: bump kFormatVersion and keep the old version's case in Decode whenever the payload layout or a stored
// value's meaning changes. Appending parameters needs no bump: the bitmap marks the stored ids, a missing id recalls
// its params.h default (Apply), and Clamp absorbs range retunes. A copy whose version this firmware does not know
// (written by newer firmware) is unreadable: never recalled, overwritten only by a save or a clear. The link's preset
// export and import (link.h 1B PRESET DATA, 0F PRESET WRITE) carry the same format number: a meaning change also adds
// the old format's case to link.h DecodePresetBody, so exported files stay importable.
//
// Copies: a write goes to the copy not holding the newest valid one, so a failed write leaves the previous preset
// readable; the valid copy with the higher sequence number wins.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "param_store.h"
#include "params.h"
#include "saved_store.h"

namespace btpreset {

constexpr int kPresets = 10;
constexpr size_t kNameChars = 24, kNameBytes = 96;
constexpr uint32_t kFormatVersion = 1;
constexpr uint32_t kMagic = 0x52505442;  // "BTPR"
constexpr uint32_t kHeaderBytes = 20;    // magic, format version, seq, payload length, crc32 (uint32 LE)
constexpr uint32_t kBase = 0x3E0000;     // QSPI chip offset of preset 1 copy A
constexpr uint32_t kSlotBytes = 0x1000;  // one copy, erased as a whole
// The chip offset of preset index + 1's copy (0 A, 1 B).
constexpr uint32_t Offset(int index, int copy) { return kBase + uint32_t(2 * index + copy) * kSlotBytes; }
constexpr uint32_t kPayloadBytesV1 = 1 + kNameBytes + btsave::kPayloadBytes;  // 1153: name length, name, btsave payload
constexpr uint32_t kPayloadBytes = kPayloadBytesV1;  // what this firmware writes
static_assert(kBase >= 0x40000 + 512 * 1024, "the presets lie past the largest BOOT_SRAM image");
static_assert(Offset(kPresets, 0) <= btsave::kSlotOffset[0], "the presets lie below the saved values");
static_assert(kHeaderBytes + kPayloadBytes <= kSlotBytes, "a copy holds header and payload");

// A slot's state (link.h 19 PRESET's status byte).
enum class Status : uint8_t {
    kEmpty = 0,       // no valid copy
    kStored = 1,      // this firmware's format
    kOlder = 2,       // an older format, recalled through Decode's migration
    kUnreadable = 3,  // another format (newer firmware) or a malformed payload: never recalled
};

struct Preset {
    uint8_t nameLen = 0;  // bytes
    uint8_t name[kNameBytes] = {};
    btsave::Saved values;  // has[id] only for IsPresetParam ids
};

// p[0..n) is a preset name: well-formed UTF-8 (lead bytes 00-7F, C2-DF, E0-EF, F0-F4, each with its continuation
// bytes 80-BF; overlong 3- and 4-byte forms and surrogates are not checked), at most kNameBytes bytes and kNameChars
// code points, no control character (below 0x20, 0x7F).
inline bool ValidName(const uint8_t* p, size_t n) {
    if (n > kNameBytes) return false;
    size_t chars = 0;
    for (size_t i = 0; i < n; ++chars) {
        const uint8_t b = p[i];
        size_t more;  // continuation bytes after the lead byte b
        if (b < 0x80) {
            if (b < 0x20 || b == 0x7F) return false;
            more = 0;
        } else if (b >= 0xC2 && b <= 0xDF) {
            more = 1;
        } else if (b >= 0xE0 && b <= 0xEF) {
            more = 2;
        } else if (b >= 0xF0 && b <= 0xF4) {
            more = 3;
        } else {
            return false;  // a continuation byte, C0, C1, F5-FF
        }
        if (i + 1 + more > n) return false;
        for (size_t k = 1; k <= more; ++k)
            if ((p[i + k] & 0xC0) != 0x80) return false;
        i += 1 + more;
    }
    return chars <= kNameChars;
}

// A copy with kMagic, a payload length that fits and the payload's CRC; seq and version from its header. The version
// is not checked (Decode).
inline bool Valid(const uint8_t* copy, uint32_t& seq, uint32_t& version) {
    const uint32_t len = btsave::GetLe32(copy + 12);
    if (btsave::GetLe32(copy) != kMagic || len > kSlotBytes - kHeaderBytes) return false;
    if (btsave::GetLe32(copy + 16) != btsave::Crc32(copy + kHeaderBytes, len)) return false;
    version = btsave::GetLe32(copy + 4);
    seq = btsave::GetLe32(copy + 8);
    return true;
}

// The copy (0 or 1) holding the newest valid preset, with its sequence number and version: the higher sequence number
// when both are valid; -1 for none (seq and version untouched).
inline int Newest(const uint8_t* a, const uint8_t* b, uint32_t& seq, uint32_t& version) {
    uint32_t sa = 0, sb = 0, va = 0, vb = 0;
    const bool oka = Valid(a, sa, va), okb = Valid(b, sb, vb);
    const int c = oka && okb ? (sb > sa ? 1 : 0) : oka ? 0 : okb ? 1 : -1;
    if (c >= 0) {
        seq = c == 1 ? sb : sa;
        version = c == 1 ? vb : va;
    }
    return c;
}

// p as a kFormatVersion copy with sequence number seq into out (kHeaderBytes + kPayloadBytes bytes).
inline void Build(uint8_t* out, uint32_t seq, const Preset& p) {
    uint8_t* payload = out + kHeaderBytes;
    payload[0] = p.nameLen;
    std::memset(payload + 1, 0, kNameBytes);
    std::memcpy(payload + 1, p.name, p.nameLen <= kNameBytes ? p.nameLen : kNameBytes);
    btsave::Encode(p.values, payload + 1 + kNameBytes);
    btsave::PutLe32(out, kMagic);
    btsave::PutLe32(out + 4, kFormatVersion);
    btsave::PutLe32(out + 8, seq);
    btsave::PutLe32(out + 12, kPayloadBytes);
    btsave::PutLe32(out + 16, btsave::Crc32(payload, kPayloadBytes));
}

// A Valid copy into out: kStored (this format), kOlder (an older one, migrated) or kUnreadable (a version this
// firmware does not know, or a malformed payload; out is then unspecified). Only IsPresetParam ids are kept.
inline Status Decode(const uint8_t* copy, Preset& out) {
    const uint32_t version = btsave::GetLe32(copy + 4);
    const uint32_t len = btsave::GetLe32(copy + 12);
    const uint8_t* payload = copy + kHeaderBytes;
    switch (version) {
        case 1: {
            if (len != kPayloadBytesV1 || payload[0] > kNameBytes || !ValidName(payload + 1, payload[0]))
                return Status::kUnreadable;
            out.nameLen = payload[0];
            std::memset(out.name, 0, kNameBytes);
            std::memcpy(out.name, payload + 1, out.nameLen);
            btsave::Decode(payload + 1 + kNameBytes, btsave::kPayloadBytes, out.values);
            break;
        }
        default: return Status::kUnreadable;
    }
    for (uint8_t id = 0; id < btparam::kParamCount; ++id)
        if (!btparam::IsPresetParam(id)) out.values.has[id] = false;
    return version == kFormatVersion ? Status::kStored : Status::kOlder;
}

// Every preset parameter's current value into out.values (the name is untouched).
inline void Capture(const btparam::Store& s, Preset& out) {
    for (uint8_t id = 0; id < btparam::kParamCount; ++id) {
        out.values.has[id] = btparam::IsPresetParam(id);
        out.values.value[id] = out.values.has[id] ? s.Value(id) : 0.0f;
    }
}

// A recall: a MIDI write (Store::SetFromMidi, held against controls) of every preset parameter, its value or, when the
// preset lacks it, its params.h default. The link sources (Space macros) first, so a link target the preset holds is
// written after its source and held against it; then the others in id order.
inline void Apply(btparam::Store& s, const btsave::Saved& v, const float controls[btparam::kControls]) {
    for (int pass = 0; pass < 2; ++pass) {
        for (uint8_t id = 0; id < btparam::kParamCount; ++id) {
            if (!btparam::IsPresetParam(id) || btparam::IsLinkSource(id) != (pass == 0)) continue;
            s.SetFromMidi(id, v.has[id] ? v.value[id] : btparam::kParams[id].def, controls);
        }
    }
}

// A recall with preset_glide: every preset parameter but the enums whose value the recall changes moves from its old
// value to the preset's, linearly in time along its taper's 0..1 scale (ToNorm/FromNorm), over the glide time. A
// parameter leaves its glide once anything else writes it (Step sees a value it did not write). Main loop only.
class Glide {
public:
    // Apply(s, v, controls), then, with glideMs > 0, puts each changed continuous parameter back at its old value to
    // glide from there (a recall during a glide starts from the values it reached).
    void Recall(btparam::Store& s, const btsave::Saved& v, const float controls[btparam::kControls], uint32_t nowMs,
                float glideMs) {
        for (uint8_t id = 0; id < btparam::kParamCount; ++id) from_[id] = s.Value(id);
        Apply(s, v, controls);
        active_ = false;
        for (uint8_t id = 0; id < btparam::kParamCount; ++id) {
            on_[id] = glideMs > 0.0f && btparam::IsPresetParam(id) &&
                      btparam::kParams[id].taper != btparam::Taper::kEnum && s.Value(id) != from_[id];
            if (!on_[id]) continue;
            to_[id] = s.Value(id);
            s.SetGlide(id, from_[id]);
            last_[id] = s.Value(id);
            active_ = true;
        }
        startMs_ = nowMs;
        ms_ = glideMs;
    }

    // Every main-loop pass: the gliding parameters at their value for nowMs; the glide ends at its time.
    void Step(btparam::Store& s, uint32_t nowMs) {
        if (!active_) return;
        const float elapsed = float(nowMs - startMs_) / ms_;
        const float t = elapsed < 1.0f ? elapsed : 1.0f;
        for (uint8_t id = 0; id < btparam::kParamCount; ++id) {
            if (!on_[id]) continue;
            if (s.Value(id) != last_[id]) {  // written by a knob, a switch, MIDI or a recall since
                on_[id] = false;
                continue;
            }
            const btparam::ParamDef& d = btparam::kParams[id];
            const float a = btparam::ToNorm(d, from_[id]);
            const float v = t >= 1.0f ? to_[id] : btparam::FromNorm(d, a + t * (btparam::ToNorm(d, to_[id]) - a));
            s.SetGlide(id, v);
            last_[id] = s.Value(id);
        }
        if (t >= 1.0f) active_ = false;
    }

    bool Active() const { return active_; }

private:
    float from_[btparam::kParamCount] = {}, to_[btparam::kParamCount] = {}, last_[btparam::kParamCount] = {};
    bool on_[btparam::kParamCount] = {};
    bool active_ = false;
    uint32_t startMs_ = 0;
    float ms_ = 0.0f;
};

}  // namespace btpreset
