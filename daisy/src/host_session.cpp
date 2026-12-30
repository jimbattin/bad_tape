// host_session.h.
#include "host_session.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "board.h"
#include "firmware.h"
#include "link.h"
#include "midi.h"
#include "params.h"
#include "preset_store.h"
#include "saved_store.h"
#include "spsc_ring.h"
#include "usb_link.h"

using namespace daisy;
using btparam::kParamCount;
using btparam::kParams;

namespace bthost {
namespace {

btparam::Store* gStore = nullptr;
QSPIHandle* gQspi = nullptr;
void (*gReadControls)(float c[btparam::kControls]) = nullptr;
void (*gOnHello)() = nullptr;
void (*gOnCue)(btctl::Cue, int) = nullptr;

// Incoming: host messages (the longest: a PRESET WRITE with every id a payload holds, btlink::kMaxPresetWrite; a SAVE
// of every saveable id or a PRESET SAVE/NAME with the longest name are shorter), MIDI parsing.
constexpr size_t kHostInBytes = 6 + btlink::kMaxPresetWrite;
btlink::SysExAssembler<kHostInBytes> gHostIn;
static_assert(kHostInBytes >= 6 + 2 * btparam::kSaveableCount && kHostInBytes >= 7 + 2 * btpreset::kNameBytes,
              "every host message fits");
btmidi::ChannelParser gChannel;
btmidi::NrpnDecoder gNrpn;
btmidi::ChannelParser gMidiInChannel;  // MIDI IN's own parser and NRPN state: its stream is independent of USB's
btmidi::NrpnDecoder gMidiInNrpn;

// Ids waiting for a VALUE reply (GET/SET) until there is send room.
SpscRing<uint8_t, 64> gReplies;  // a full ring drops the reply
bool gSendIdentity = false;      // an Identity Reply waits for send room
int gDumpNext = -1;              // next id a DUMP sends, kParamCount = DUMP END next, -1 = no dump

// The saved power-up values (saved_store.h), the WATCH stream and the replies the editor waits for.
btsave::Saved gSaved;
int gSavedSlot = -1;  // the slot of the newest saved values, -1 = none
uint32_t gSavedSeq = 0;
uint8_t gSlotBuf[btsave::kHeaderBytes + btsave::kPayloadBytes];
bool gWatch = false;              // WATCH on: changed values are streamed
uint16_t gSentCode[kParamCount];  // the code of each parameter last sent to the host (btlink::kNoCode: none)
bool gSendSaved[kParamCount];     // a SAVED reply waits for send room
int gStoreResult = -1;            // a STORE reply with this status waits for send room, -1 = none
bool gSendSavedEnd = false;       // a SAVED END reply waits for send room
uint32_t gLastWatch = 0;

// The presets (preset_store.h): each slot's newest copy as of the last scan or write.
struct PresetSlot {
    int copy = -1;  // 0 A, 1 B, -1 none
    uint32_t seq = 0;
    uint32_t version = 0;
    btpreset::Status status = btpreset::Status::kEmpty;
};
PresetSlot gPresets[btpreset::kPresets];
bool gSendPreset[btpreset::kPresets];      // a PRESET reply waits for send room
bool gSendPresetData[btpreset::kPresets];  // a PRESET DATA reply waits for send room
bool gSendPresetsEnd = false;              // a PRESETS END reply waits for send room
btpreset::Preset gScratch;             // decode/capture buffer
uint8_t gPresetBuf[btpreset::kHeaderBytes + btpreset::kPayloadBytes];
btpreset::Glide gGlide;

const uint8_t* slotData(int s) { return reinterpret_cast<const uint8_t*>(btsave::kQspiBase + btsave::kSlotOffset[s]); }
// Preset index i (0-9)'s copy c, memory-mapped.
const uint8_t* presetData(int i, int c) {
    return reinterpret_cast<const uint8_t*>(btsave::kQspiBase + btpreset::Offset(i, c));
}
bool readable(btpreset::Status s) { return s == btpreset::Status::kStored || s == btpreset::Status::kOlder; }

// Erases the 4 KB sector at chip offset off, writes bytes of data there and verifies them through the memory-mapped
// QSPI. The engine keeps running (nothing it runs lives in QSPI).
bool writeSector(uint32_t off, uint8_t* data, uint32_t bytes) {
    const bool ok = gQspi->Erase(off, off + 0x1000) == QSPIHandle::Result::OK &&
                    gQspi->Write(off, bytes, data) == QSPIHandle::Result::OK;
    SCB_InvalidateDCache_by_Addr(reinterpret_cast<uint32_t*>(btsave::kQspiBase + off), 0x1000);
    return ok && std::memcmp(reinterpret_cast<const uint8_t*>(btsave::kQspiBase + off), data, bytes) == 0;
}

// Writes next to the slot not holding the newest saved values; true when the slot reads back exactly, and then next
// are the saved values.
bool writeSaved(const btsave::Saved& next) {
    const uint32_t t0 = System::GetNow();
    const int target = gSavedSlot == 0 ? 1 : 0;
    uint8_t payload[btsave::kPayloadBytes];
    btsave::Encode(next, payload);
    btsave::Build(gSlotBuf, gSavedSeq + 1, payload);
    uint32_t written = 0;
    const bool ok = writeSector(btsave::kSlotOffset[target], gSlotBuf, btsave::kHeaderBytes + btsave::kPayloadBytes) &&
                    btsave::Valid(slotData(target), written) && written == gSavedSeq + 1;
    if (!ok) {
        btusb::Log("saved write failed");
        return false;
    }
    gSaved = next;
    gSavedSlot = target;
    gSavedSeq = written;
    btusb::Log("saved slot %c seq %lu %lu ms", char('A' + target), (unsigned long)written,
               (unsigned long)(System::GetNow() - t0));
    return true;
}

// Preset index i's newest copy and status from flash.
void scanPreset(int i) {
    PresetSlot& p = gPresets[i];
    p = PresetSlot{};
    uint32_t seq = 0, version = 0;
    const int c = btpreset::Newest(presetData(i, 0), presetData(i, 1), seq, version);
    if (c < 0) return;
    p.copy = c;
    p.seq = seq;
    p.version = version;
    p.status = btpreset::Decode(presetData(i, c), gScratch);
}

// Writes p as preset index i to the copy not holding its newest; true when it reads back exactly.
bool writePreset(int i, const btpreset::Preset& p) {
    const uint32_t t0 = System::GetNow();
    PresetSlot& s = gPresets[i];
    const int target = s.copy == 0 ? 1 : 0;
    btpreset::Build(gPresetBuf, s.seq + 1, p);
    if (!writeSector(btpreset::Offset(i, target), gPresetBuf, btpreset::kHeaderBytes + btpreset::kPayloadBytes)) {
        btusb::Log("preset %d write failed", i + 1);
        return false;
    }
    s = PresetSlot{target, s.seq + 1, btpreset::kFormatVersion, btpreset::Status::kStored};
    btusb::Log("preset %d saved slot %c seq %lu %lu ms", i + 1, char('A' + target), (unsigned long)s.seq,
               (unsigned long)(System::GetNow() - t0));
    return true;
}

// Erases both copies of preset index i; true when neither reads back valid.
bool clearPreset(int i) {
    const uint32_t off = btpreset::Offset(i, 0);
    const bool erased = gQspi->Erase(off, off + 2 * btpreset::kSlotBytes) == QSPIHandle::Result::OK;
    SCB_InvalidateDCache_by_Addr(reinterpret_cast<uint32_t*>(btsave::kQspiBase + off), int32_t(2 * btpreset::kSlotBytes));
    uint32_t seq = 0, version = 0;
    const bool ok = erased && !btpreset::Valid(presetData(i, 0), seq, version) &&
                    !btpreset::Valid(presetData(i, 1), seq, version);
    if (!ok) {
        btusb::Log("preset %d clear failed", i + 1);
        return false;
    }
    gPresets[i] = PresetSlot{};
    btusb::Log("preset %d cleared", i + 1);
    return true;
}

// Once a preset recall or its glide has landed: the next WATCH check sends every value that differs from the one last
// sent, also by the few codes WatchDue absorbs as jitter (the glide's last step).
void resendChanged() {
    for (uint8_t id = 0; id < kParamCount; ++id)
        if (gSentCode[id] != btparam::ToCode(kParams[id], gStore->Value(id))) gSentCode[id] = btlink::kNoCode;
}

// Selects preset n (0 none, 1-10): a stored or older-format preset is recalled (with preset_glide's glide); an empty or
// unreadable one is only selected. Every selection path ends here.
void selectPreset(int n) {
    float c[btparam::kControls];
    gReadControls(c);
    if (n <= 0) {
        gStore->SetFromMidi(btparam::kPreset, 0.0f, c);
        btusb::Log("preset none");
        return;
    }
    const PresetSlot& p = gPresets[n - 1];
    const btpreset::Status s = readable(p.status) ? btpreset::Decode(presetData(n - 1, p.copy), gScratch) : p.status;
    if (readable(s)) {
        const float glide = gStore->Value(btparam::kPresetGlide);
        gGlide.Recall(*gStore, gScratch.values, c, System::GetNow(), glide);
        gStore->SetFromMidi(btparam::kPreset, float(n), c);
        if (!gGlide.Active()) resendChanged();
        if (glide > 0.0f)
            btusb::Log("preset %d recall glide %d ms", n, int(std::lround(glide)));
        else
            btusb::Log("preset %d recall", n);
        gOnCue(btctl::Cue::kRecall, n);
        return;
    }
    gStore->SetFromMidi(btparam::kPreset, float(n), c);
    if (s == btpreset::Status::kEmpty)
        btusb::Log("preset %d empty, selected", n);
    else
        btusb::Log("preset %d unreadable (format %lu)", n, (unsigned long)p.version);
}

// A MIDI or SysEx write: held against its knob or pedal (param_store.h) and logged with the stored value. A write of
// preset selects (and recalls) a preset instead.
void applyMidi(uint8_t id, float v) {
    if (id == btparam::kPreset) {
        selectPreset(int(btparam::Clamp(kParams[id], v)));
        return;
    }
    float c[btparam::kControls];
    gReadControls(c);
    const float stored = gStore->SetFromMidi(id, v, c);
    char num[16];
    btlink::FormatNumber(num, sizeof num, stored);
    btusb::Log("midi %s = %s %s", kParams[id].name, num, kParams[id].unit);
}

// Program Change (USB: any channel; MIDI IN: midi_in_channel): 0-9 select preset 1-10.
void handleProgram(uint8_t program) {
    if (program < btpreset::kPresets)
        selectPreset(program + 1);
    else
        btusb::Log("midi program %d ignored", program);
}

// SAVE (save = true) or CLEAR of the ids; the replies are queued for sendReplies.
void handleSave(bool save, const uint8_t* ids, size_t count) {
    bool valid = count > 0;
    for (size_t i = 0; i < count; ++i) valid = valid && btparam::IsSaveable(ids[i]);
    if (!valid) {
        btusb::Log("link: bad save message %02X", save ? btlink::kSave : btlink::kClear);
        gStoreResult = btlink::kStoreBadRequest;
        return;
    }
    btsave::Saved next = gSaved;
    for (size_t i = 0; i < count; ++i) {
        next.has[ids[i]] = save;
        next.value[ids[i]] = save ? gStore->Value(ids[i]) : 0.0f;
    }
    bool changed = false;
    for (uint8_t id = 0; id < kParamCount; ++id)
        changed = changed || next.has[id] != gSaved.has[id] || (next.has[id] && next.value[id] != gSaved.value[id]);
    if (changed && !writeSaved(next)) {
        gStoreResult = btlink::kStoreFailed;
        return;
    }
    for (size_t i = 0; i < count; ++i) gSendSaved[ids[i]] = true;
    gStoreResult = btlink::kStoreOk;
}

// PRESET SAVE, NAME or CLEAR (cmd) with payload p of bytes bytes; the replies are queued for sendReplies.
void handlePreset(int cmd, const uint8_t* p, size_t bytes) {
    const int slot = bytes >= 1 ? p[0] : 0;
    uint8_t name[btpreset::kNameBytes];
    int nameLen = 0;
    bool valid = slot >= 1 && slot <= btpreset::kPresets;
    if (valid && cmd == btlink::kPresetClear) {
        valid = bytes == 1;
    } else if (valid) {
        nameLen = btlink::DecodeBytes(p + 1, bytes - 1, name, sizeof name);
        valid = nameLen >= 0 && btpreset::ValidName(name, size_t(nameLen)) &&
                (cmd != btlink::kPresetName || readable(gPresets[slot - 1].status));
    }
    if (!valid) {
        btusb::Log("link: bad preset message %02X", cmd);
        gStoreResult = btlink::kStoreBadRequest;
        return;
    }
    const int i = slot - 1;
    bool ok = true;
    if (cmd == btlink::kPresetClear) {
        if (gPresets[i].status != btpreset::Status::kEmpty) ok = clearPreset(i);
    } else {
        if (cmd == btlink::kPresetSave)
            btpreset::Capture(*gStore, gScratch);
        else
            ok = readable(btpreset::Decode(presetData(i, gPresets[i].copy), gScratch));
        gScratch.nameLen = uint8_t(nameLen);
        std::memset(gScratch.name, 0, sizeof gScratch.name);
        std::memcpy(gScratch.name, name, size_t(nameLen));
        ok = ok && writePreset(i, gScratch);
        if (ok && cmd == btlink::kPresetSave) {
            float c[btparam::kControls];
            gReadControls(c);
            gStore->SetFromMidi(btparam::kPreset, float(slot), c);  // selected, not recalled: it holds the values now
            gOnCue(btctl::Cue::kSaved, 0);
        }
    }
    gSendPreset[i] = true;
    gStoreResult = ok ? btlink::kStoreOk : btlink::kStoreFailed;
}

// PRESET WRITE with payload p of bytes bytes: the body (btlink::DecodePresetBody) into the slot, neither selected nor
// recalled; the replies are queued for sendReplies.
void handlePresetWrite(const uint8_t* p, size_t bytes) {
    const int slot = bytes >= 1 ? p[0] : 0;
    if (slot < 1 || slot > btpreset::kPresets || !btlink::DecodePresetBody(p + 1, bytes - 1, gScratch)) {
        btusb::Log("link: bad preset message %02X", btlink::kPresetWrite);
        gStoreResult = btlink::kStoreBadRequest;
        return;
    }
    const bool ok = writePreset(slot - 1, gScratch);
    if (ok) gOnCue(btctl::Cue::kSaved, 0);
    gSendPreset[slot - 1] = true;
    gStoreResult = ok ? btlink::kStoreOk : btlink::kStoreFailed;
}

// One complete SysEx message from the host.
void handleHost(const uint8_t* m, size_t n) {
    if (btlink::IsIdentityRequest(m, n)) {
        gSendIdentity = true;
        return;
    }
    if (btlink::IsDfuRequest(m, n)) btusb::EnterDfu();
    const int cmd = btlink::PedalCommand(m, n);
    if (cmd < 0) return;
    if (cmd == btlink::kHello && n == 6) {
        gOnHello();
    } else if (cmd == btlink::kGet || cmd == btlink::kSet || cmd == btlink::kDump) {
        const size_t want = cmd == btlink::kGet ? 8 : cmd == btlink::kSet ? 10 : 6;
        if (n != want || (cmd != btlink::kDump && btlink::GetU14(m + 5) >= kParamCount)) {
            btusb::Log("link: bad param message %02X", cmd);
        } else if (cmd == btlink::kDump) {
            gDumpNext = 0;
        } else {
            const uint8_t id = uint8_t(btlink::GetU14(m + 5));
            if (cmd == btlink::kSet) applyMidi(id, btparam::FromCode(kParams[id], uint16_t(btlink::GetU14(m + 7))));
            gReplies.push(id);
        }
    } else if (cmd == btlink::kWatch) {
        if (n == 7 && m[5] <= 1) {
            gWatch = m[5] == 1;
            if (gWatch)
                for (uint8_t id = 0; id < kParamCount; ++id)
                    gSentCode[id] = btparam::ToCode(kParams[id], gStore->Value(id));
        } else {
            btusb::Log("link: bad watch message");
        }
    } else if (cmd == btlink::kSave || cmd == btlink::kClear) {
        uint8_t ids[btparam::kSaveableCount];
        const size_t bytes = n - 6;  // PedalCommand: n >= 6
        // More ids than saveable parameters cannot be valid (and would not fit ids): a bad request.
        const size_t count = bytes / 2 > size_t(btparam::kSaveableCount) ? 0 : btlink::DecodeIds(m + 5, bytes, ids);
        handleSave(cmd == btlink::kSave, ids, count);
    } else if (cmd == btlink::kSavedQuery && n == 6) {
        for (uint8_t id = 0; id < kParamCount; ++id) gSendSaved[id] = btparam::IsSaveable(id);
        gSendSavedEnd = true;
    } else if (cmd == btlink::kPresetsQuery && n == 6) {
        for (bool& s : gSendPreset) s = true;
        gSendPresetsEnd = true;
    } else if (cmd == btlink::kPresetSave || cmd == btlink::kPresetName || cmd == btlink::kPresetClear) {
        handlePreset(cmd, m + 5, n - 6);
    } else if (cmd == btlink::kPresetGet) {
        if (n == 7 && m[5] >= 1 && m[5] <= btpreset::kPresets)
            gSendPresetData[m[5] - 1] = true;
        else
            btusb::Log("link: bad preset message %02X", cmd);
    } else if (cmd == btlink::kPresetWrite) {
        handlePresetWrite(m + 5, n - 6);
    } else {
        btusb::Log("link: unknown command %02X", cmd);
    }
}

// One Control Change (USB: any channel; MIDI IN: midi_in_channel): NRPN data entry for any parameter, or a parameter's
// own CC (CC 20, 16 and 21: the Space of the algorithm reverb_down, reverb_mid and reverb_up select). nrpn: the NRPN
// state of the stream c came from.
void handleCc(const btmidi::Cc& c, btmidi::NrpnDecoder& nrpn) {
    uint16_t number, code;
    if (nrpn.Feed(c, number, code)) {
        if (number >= kParamCount) return;  // number = the parameter id (MSB id >> 7, LSB id & 0x7F)
        const uint8_t id = uint8_t(number);
        applyMidi(id, btparam::FromCode(kParams[id], code));
        return;
    }
    const auto verb = [](btctl::Algo a) {
        return btctl::PositionVerb(a, uint8_t(gStore->Value(btparam::PositionParam(a))));
    };
    const int id = btparam::FindByCc(c.number, verb(btctl::Algo::kDown), verb(btctl::Algo::kMid), verb(btctl::Algo::kUp));
    if (id < 0) return;
    applyMidi(uint8_t(id), btparam::FromCc(kParams[id], c.value));
}

// 19 PRESET for preset index i: its status, format version and name (stored or older only, read from flash).
bool appendPreset(btlink::TxBuffer& t, int i) {
    const PresetSlot& p = gPresets[i];
    const bool named = readable(p.status) && readable(btpreset::Decode(presetData(i, p.copy), gScratch));
    const uint16_t version = uint16_t(std::min<uint32_t>(p.version, btparam::kCodeMax));
    return t.AppendPreset(uint8_t(i + 1), uint8_t(p.status), version, gScratch.name, named ? gScratch.nameLen : 0);
}

// 1B PRESET DATA for preset index i: its status and, stored or older, its contents read from flash (migrated).
bool appendPresetData(btlink::TxBuffer& t, int i) {
    const PresetSlot& p = gPresets[i];
    const btpreset::Status s = readable(p.status) ? btpreset::Decode(presetData(i, p.copy), gScratch) : p.status;
    return t.AppendPresetData(uint8_t(i + 1), uint8_t(s), readable(s) ? &gScratch : nullptr);
}

// VALUE replies, saved values, presets, preset contents and the dump, appended while they fit; the rest waits for the
// next pass. Each VALUE carries the value at send time.
void sendReplies() {
    btlink::TxBuffer& t = btusb::Tx();
    while (const uint8_t* id = gReplies.front()) {
        const uint16_t code = btparam::ToCode(kParams[*id], gStore->Value(*id));
        if (!t.AppendValue(*id, code)) break;
        gSentCode[*id] = code;
        uint8_t done;
        gReplies.pop(done);
    }
    // SAVED per flagged id, then PRESET per flagged slot, then STORE, then SAVED END and PRESETS END: the editor sees
    // the saved values and presets before the status.
    uint8_t id = 0;
    for (; id < kParamCount; ++id) {
        if (!gSendSaved[id]) continue;
        const btparam::ParamDef& d = kParams[id];
        const bool has = gSaved.has[id];
        if (!t.AppendSaved(id, has, btparam::ToCode(d, has ? gSaved.value[id] : d.def))) break;
        gSendSaved[id] = false;
    }
    if (id == kParamCount) {
        int i = 0;
        for (; i < btpreset::kPresets; ++i) {
            if (!gSendPreset[i]) continue;
            if (!appendPreset(t, i)) break;
            gSendPreset[i] = false;
        }
        if (i == btpreset::kPresets) {
            if (gStoreResult >= 0 && t.AppendStore(uint8_t(gStoreResult))) gStoreResult = -1;
            if (gStoreResult < 0 && gSendSavedEnd) {
                if (t.AppendSavedEnd(uint16_t(btparam::kSaveableCount))) gSendSavedEnd = false;
            }
            if (gStoreResult < 0 && gSendPresetsEnd && t.AppendPresetsEnd(btpreset::kPresets)) gSendPresetsEnd = false;
        }
    }
    for (int i = 0; i < btpreset::kPresets; ++i) {
        if (!gSendPresetData[i]) continue;
        if (!appendPresetData(t, i)) return;
        gSendPresetData[i] = false;
    }
    while (gDumpNext >= 0 && gDumpNext < kParamCount) {
        const btparam::ParamDef& d = kParams[gDumpNext];
        if (!t.AppendParamInfo(d, btparam::ToCode(d, gStore->Value(d.id)))) return;
        ++gDumpNext;
    }
    if (gDumpNext == kParamCount && t.AppendDumpEnd(kParamCount)) gDumpNext = -1;
}

// The WATCH stream: a VALUE for every parameter whose code moved since the last one sent, while send room lasts.
void sendWatch() {
    btlink::TxBuffer& t = btusb::Tx();
    for (uint8_t id = 0; id < kParamCount; ++id) {
        const btparam::ParamDef& d = kParams[id];
        const uint16_t code = btparam::ToCode(d, gStore->Value(id));
        if (!btlink::WatchDue(d, gSentCode[id], code)) continue;
        if (!t.AppendValue(id, code)) break;
        gSentCode[id] = code;
    }
}

}  // namespace

void Init(btparam::Store& store, QSPIHandle& qspi, void (*readControls)(float c[btparam::kControls]),
          void (*onHello)(), void (*onCue)(btctl::Cue cue, int count)) {
    gStore = &store;
    gQspi = &qspi;
    gReadControls = readControls;
    gOnHello = onHello;
    gOnCue = onCue;
    for (uint16_t& c : gSentCode) c = btlink::kNoCode;
}

[[gnu::cold]] void LoadSaved() {
    uint32_t seq = 0;
    const int s = btsave::Newest(slotData(0), slotData(1), seq);
    if (s < 0) {
        btusb::Log("saved empty");
        return;
    }
    btsave::Decode(slotData(s) + btsave::kHeaderBytes, btsave::PayloadLength(slotData(s)), gSaved);
    gSavedSlot = s;
    gSavedSeq = seq;
    for (uint8_t id = 0; id < kParamCount; ++id)
        if (gSaved.has[id]) gStore->Load(id, gSaved.value[id]);
    btusb::Log("saved slot %c seq %lu: %d params", char('A' + s), (unsigned long)seq, gSaved.Count());
}

[[gnu::cold]] void LoadPresets() {
    int stored = 0, unreadable = 0;
    for (int i = 0; i < btpreset::kPresets; ++i) {
        scanPreset(i);
        stored += readable(gPresets[i].status);
        unreadable += gPresets[i].status == btpreset::Status::kUnreadable;
    }
    if (unreadable > 0)
        btusb::Log("presets %d stored %d unreadable", stored, unreadable);
    else
        btusb::Log("presets %d stored", stored);
}

void Feed(uint8_t byte) {
    if (gHostIn.Feed(byte)) handleHost(gHostIn.data(), gHostIn.size());
    btmidi::Cc cc;
    btmidi::Program pc;
    switch (gChannel.Feed(byte, cc, pc)) {
        case btmidi::Parsed::kCc: handleCc(cc, gNrpn); break;
        case btmidi::Parsed::kProgram: handleProgram(pc.number); break;
        case btmidi::Parsed::kNone: break;
    }
}

void FeedMidiIn(uint8_t byte) {
    btmidi::Cc cc;
    btmidi::Program pc;
    const btmidi::Parsed parsed = gMidiInChannel.Feed(byte, cc, pc);
    if (parsed == btmidi::Parsed::kNone) return;
    const uint8_t channel = parsed == btmidi::Parsed::kCc ? cc.channel : pc.channel;
    if (!btmidi::ChannelMatches(uint8_t(gStore->Value(btparam::kMidiInChannel)), channel)) return;
    if (parsed == btmidi::Parsed::kCc)
        handleCc(cc, gMidiInNrpn);
    else
        handleProgram(pc.number);
}

void NextPreset() {
    const int n = int(std::lround(gStore->Value(btparam::kPreset)));
    for (int k = 1; k <= btpreset::kPresets; ++k) {
        const int slot = (n + k - 1) % btpreset::kPresets + 1;  // n+1 ... 10, then 1 ... n
        if (!readable(gPresets[slot - 1].status)) continue;
        selectPreset(slot);
        return;
    }
    btusb::Log("preset next: none stored");
    gOnCue(btctl::Cue::kFailed, 0);
}

void SaveSelectedPreset() {
    const int n = int(std::lround(gStore->Value(btparam::kPreset)));
    int target = n >= 1 ? n - 1 : -1;
    for (int i = 0; target < 0 && i < btpreset::kPresets; ++i)
        if (gPresets[i].status == btpreset::Status::kEmpty) target = i;
    if (target < 0) {
        btusb::Log("preset save: no empty slot");
        gOnCue(btctl::Cue::kFailed, 0);
        return;
    }
    const PresetSlot& p = gPresets[target];
    if (!readable(p.status) || !readable(btpreset::Decode(presetData(target, p.copy), gScratch))) gScratch.nameLen = 0;
    btpreset::Capture(*gStore, gScratch);
    if (!writePreset(target, gScratch)) {
        gOnCue(btctl::Cue::kFailed, 0);
        return;
    }
    float c[btparam::kControls];
    gReadControls(c);
    gStore->SetFromMidi(btparam::kPreset, float(target + 1), c);
    gSendPreset[target] = true;
    gOnCue(btctl::Cue::kSaved, 0);
}

void StepGlide(uint32_t nowMs) {
    if (!gGlide.Active()) return;
    gGlide.Step(*gStore, nowMs);
    if (!gGlide.Active()) resendChanged();
}

void Send(uint32_t nowMs) {
    if (gSendIdentity && btusb::Tx().AppendIdentity(btboard::kBoardId, btfw::kBuildId)) gSendIdentity = false;
    sendReplies();
    if (gWatch && nowMs - gLastWatch >= 20) {
        gLastWatch = nowMs;
        sendWatch();
    }
}

}  // namespace bthost
