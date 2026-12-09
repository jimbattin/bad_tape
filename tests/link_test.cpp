// daisy/src/link.h: the wire contract host tools parse (Identity Reply, PedalCommand) and the host-message reassembly.
#include "link.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace btlink;

namespace {

// The MIDI bytes of a TxBuffer's USB-MIDI packets (CIN 4: 3 bytes; CIN 5/6/7: 1/2/3 bytes, SysEx end).
std::vector<uint8_t> Unpack(const TxBuffer& t) {
    std::vector<uint8_t> out;
    for (size_t i = 0; i + 4 <= t.size(); i += 4) {
        const uint8_t cin = t.data()[i] & 0x0F;
        const size_t n = cin == 4 ? 3 : cin >= 5 && cin <= 7 ? cin - 4 : 0;
        for (size_t j = 0; j < n; ++j) out.push_back(t.data()[i + 1 + j]);
    }
    return out;
}

std::vector<uint8_t> IdentityPrefix(uint8_t board) {
    return {0xF0, 0x7E, 0x7F, 0x06, 0x02, 0x7D, 0x62, 0x00, board, 0x00, 0x00, 0x00, 0x00, 0x00};
}

}  // namespace

TEST(Identity, ReplyBytes) {
    TxBuffer t;
    ASSERT_TRUE(t.AppendIdentity(1, "abc1234+dirty"));
    std::vector<uint8_t> want = IdentityPrefix(1);
    for (char c : std::string("abc1234+dirty")) want.push_back(uint8_t(c));
    want.push_back(0xF7);
    EXPECT_EQ(Unpack(t), want);
    EXPECT_EQ(t.data()[t.size() - 4] & 0x0F, 5);  // 28 bytes: the last packet carries F7 alone
}

TEST(Identity, EmptyBuildIdIsUnknown) {
    TxBuffer t;
    ASSERT_TRUE(t.AppendIdentity(1, ""));
    std::vector<uint8_t> want = IdentityPrefix(1);
    for (char c : std::string("unknown")) want.push_back(uint8_t(c));
    want.push_back(0xF7);
    EXPECT_EQ(Unpack(t), want);
}

TEST(PedalCommand, OwnFrameOnly) {
    const uint8_t own[] = {0xF0, 0x7D, 0x62, 0x02, 0x06, 0xF7};
    const uint8_t version01[] = {0xF0, 0x7D, 0x62, 0x01, 0x06, 0xF7};
    const uint8_t otherDevice[] = {0xF0, 0x7D, 0x70, 0x02, 0x06, 0xF7};
    const uint8_t otherHeader[] = {0xF0, 0x7D, 0x43, 0x53, 0x08, 0xF7};
    EXPECT_EQ(PedalCommand(own, sizeof own), 0x06);
    EXPECT_EQ(PedalCommand(version01, sizeof version01), -1);
    EXPECT_EQ(PedalCommand(otherDevice, sizeof otherDevice), -1);
    EXPECT_EQ(PedalCommand(otherHeader, sizeof otherHeader), -1);
}

TEST(IsDfuRequest, AnyVersion) {
    const uint8_t v01[] = {0xF0, 0x7D, 0x62, 0x01, 0x06, 0xF7};
    const uint8_t v02[] = {0xF0, 0x7D, 0x62, 0x02, 0x06, 0xF7};
    const uint8_t v03[] = {0xF0, 0x7D, 0x62, 0x03, 0x06, 0xF7};
    const uint8_t otherDevice[] = {0xF0, 0x7D, 0x70, 0x02, 0x06, 0xF7};
    const uint8_t hello[] = {0xF0, 0x7D, 0x62, 0x02, 0x01, 0xF7};
    const uint8_t payload[] = {0xF0, 0x7D, 0x62, 0x02, 0x06, 0x00, 0xF7};
    EXPECT_TRUE(IsDfuRequest(v01, sizeof v01));
    EXPECT_TRUE(IsDfuRequest(v02, sizeof v02));
    EXPECT_TRUE(IsDfuRequest(v03, sizeof v03));
    EXPECT_FALSE(IsDfuRequest(otherDevice, sizeof otherDevice));
    EXPECT_FALSE(IsDfuRequest(hello, sizeof hello));
    EXPECT_FALSE(IsDfuRequest(payload, sizeof payload));
}

TEST(SysExAssembler, SkipsRealtimeInsideMessage) {
    SysExAssembler<64> a;
    const uint8_t in[] = {0xF0, 0x7D, 0x62, 0xF8, 0x02, 0x06, 0xF7};
    bool done = false;
    for (uint8_t b : in) done = a.Feed(b);
    ASSERT_TRUE(done);
    const std::vector<uint8_t> want = {0xF0, 0x7D, 0x62, 0x02, 0x06, 0xF7};
    EXPECT_EQ(std::vector<uint8_t>(a.data(), a.data() + a.size()), want);
}

TEST(SysExAssembler, StatusByteDropsMessage) {
    SysExAssembler<64> a;
    const uint8_t in[] = {0xF0, 0x7D, 0x62, 0x90, 0x01, 0x06, 0xF7};
    for (uint8_t b : in) EXPECT_FALSE(a.Feed(b));
}

TEST(Log, TruncatedToMaxLog) {
    TxBuffer t;
    const std::string text(200, 'x');
    ASSERT_TRUE(t.AppendLog(text.c_str()));
    const std::vector<uint8_t> bytes = Unpack(t);
    ASSERT_EQ(bytes.size(), 5 + kMaxLog + 1);
    EXPECT_EQ(bytes[4], kLog);
    EXPECT_EQ(bytes.back(), 0xF7);
}

TEST(Params, ValueBytes) {
    TxBuffer t;
    ASSERT_TRUE(t.AppendValue(5, 8192));
    EXPECT_EQ(Unpack(t), (std::vector<uint8_t>{0xF0, 0x7D, 0x62, 0x02, 0x13, 0x00, 0x05, 0x40, 0x00, 0xF7}));
}

TEST(Params, DumpEndBytes) {
    TxBuffer t;
    ASSERT_TRUE(t.AppendDumpEnd(300));
    EXPECT_EQ(Unpack(t), (std::vector<uint8_t>{0xF0, 0x7D, 0x62, 0x02, 0x15, 0x02, 0x2C, 0xF7}));
}

TEST(Saved, DecodeIds) {
    uint8_t ids[2];
    const uint8_t two[] = {0x00, 0x09, 0x00, 0x4A};
    ASSERT_EQ(DecodeIds(two, sizeof two, ids), 2u);
    EXPECT_EQ(ids[0], 9);
    EXPECT_EQ(ids[1], 74);
    const uint8_t odd[] = {0x00, 0x09, 0x00};
    EXPECT_EQ(DecodeIds(odd, sizeof odd, ids), 0u);
    const uint8_t past[] = {0x01, 0x7F};  // id 255
    EXPECT_EQ(DecodeIds(past, sizeof past, ids), 0u);
}

// Every entry fits one message; the text is name|unit|min|max with min and max as %g prints them (usb_log.py parses
// it).
TEST(Params, ParamInfoForEveryEntry) {
    for (const btparam::ParamDef& d : btparam::kParams) {
        SCOPED_TRACE(d.name);
        TxBuffer t;
        ASSERT_TRUE(t.AppendParamInfo(d, 1234));
        const std::vector<uint8_t> b = Unpack(t);
        ASSERT_GE(b.size(), 6u + 10u);
        EXPECT_EQ(b[4], kParam);
        EXPECT_EQ(b[5] << 7 | b[6], d.id);
        EXPECT_EQ(b[13], 1234 >> 7);
        EXPECT_EQ(b[14], 1234 & 0x7F);
        char want[128];
        snprintf(want, sizeof want, "%s|%s|%g|%g", d.name, d.unit, double(d.min), double(d.max));
        EXPECT_EQ(std::string(b.begin() + 15, b.end() - 1), want);
    }
}

TEST(FormatNumber, MatchesPrintfG) {
    for (float v : {0.0f, 1.0f, -100.0f, 0.2f, 0.707f, 141.42136f, 20000.0f, -0.5f, 1234.5f, 99.99999f, 0.001f}) {
        char got[16], want[32];
        FormatNumber(got, sizeof got, v);
        snprintf(want, sizeof want, "%g", double(v));
        EXPECT_STREQ(got, want) << v;
    }
}

TEST(Saved, SavedBytes) {
    TxBuffer t;
    ASSERT_TRUE(t.AppendSaved(9, true, 0x1234));
    EXPECT_EQ(Unpack(t), (std::vector<uint8_t>{0xF0, 0x7D, 0x62, 0x02, 0x16, 0x00, 0x09, 0x01, 0x24, 0x34, 0xF7}));
}

TEST(Saved, StoreBytes) {
    TxBuffer t;
    ASSERT_TRUE(t.AppendStore(btlink::kStoreFailed));
    EXPECT_EQ(Unpack(t), (std::vector<uint8_t>{0xF0, 0x7D, 0x62, 0x02, 0x17, 0x01, 0xF7}));
}

TEST(Saved, SavedEndBytes) {
    TxBuffer t;
    ASSERT_TRUE(t.AppendSavedEnd(96));
    EXPECT_EQ(Unpack(t), (std::vector<uint8_t>{0xF0, 0x7D, 0x62, 0x02, 0x18, 0x00, 0x60, 0xF7}));
}

// The vector editor/src/protocol.test.ts parses: preset 3, stored, format 1, named "A☃" (41 E2 98 83).
TEST(Presets, PresetBytes) {
    TxBuffer t;
    const uint8_t name[] = {0x41, 0xE2, 0x98, 0x83};
    ASSERT_TRUE(t.AppendPreset(3, 1, 1, name, sizeof name));
    EXPECT_EQ(Unpack(t), (std::vector<uint8_t>{0xF0, 0x7D, 0x62, 0x02, 0x19, 0x03, 0x01, 0x00, 0x01, 0x00, 0x41, 0x01,
                                               0x62, 0x01, 0x18, 0x01, 0x03, 0xF7}));
}

TEST(Presets, LongestNameFits) {
    TxBuffer t;
    uint8_t name[btpreset::kNameBytes + 1] = {};
    ASSERT_TRUE(t.AppendPreset(10, 1, 1, name, btpreset::kNameBytes));
    EXPECT_EQ(Unpack(t).size(), 6 + 4 + 2 * btpreset::kNameBytes);
    EXPECT_FALSE(t.AppendPreset(10, 1, 1, name, btpreset::kNameBytes + 1));
}

TEST(Presets, PresetsEndBytes) {
    TxBuffer t;
    ASSERT_TRUE(t.AppendPresetsEnd(10));
    EXPECT_EQ(Unpack(t), (std::vector<uint8_t>{0xF0, 0x7D, 0x62, 0x02, 0x1A, 0x00, 0x0A, 0xF7}));
}

namespace {

// The vector editor/src/protocol.test.ts parses: preset 2, stored, format 1, named "A☃", delay_mix 50 % and
// delay_time 350 ms.
btpreset::Preset SmallPreset() {
    btpreset::Preset p;
    const uint8_t name[] = {0x41, 0xE2, 0x98, 0x83};
    p.nameLen = sizeof name;
    std::memcpy(p.name, name, sizeof name);
    p.values.has[btparam::kDelayMix] = true;
    p.values.value[btparam::kDelayMix] = 50.0f;
    p.values.has[btparam::kDelayTime] = true;
    p.values.value[btparam::kDelayTime] = 350.0f;
    return p;
}
const std::vector<uint8_t> kSmallPresetData = {
    0xF0, 0x7D, 0x62, 0x02, 0x1B, 0x02, 0x01,                          // PRESET DATA, slot 2, stored
    0x00, 0x01, 0x04, 0x00, 0x41, 0x01, 0x62, 0x01, 0x18, 0x01, 0x03,  // format 1, name "A☃"
    0x00, 0x04, 0x04, 0x12, 0x20, 0x00, 0x00,                          // delay_mix 50.0f (0x42480000)
    0x00, 0x06, 0x04, 0x1D, 0x3C, 0x00, 0x00,                          // delay_time 350.0f (0x43AF0000)
    0xF7};

// Every preset parameter at a value of its range that a 14-bit code cannot carry exactly, and the longest name: 24
// four-byte characters (🎸, F0 9F 8E B8) in 96 bytes.
btpreset::Preset FullPreset() {
    btpreset::Preset p;
    p.nameLen = btpreset::kNameBytes;
    for (size_t i = 0; i < btpreset::kNameBytes; i += 4) std::memcpy(p.name + i, "\xF0\x9F\x8E\xB8", 4);
    for (uint8_t id = 0; id < btparam::kParamCount; ++id) {
        if (!btparam::IsPresetParam(id)) continue;
        const btparam::ParamDef& d = btparam::kParams[id];
        p.values.has[id] = true;
        p.values.value[id] = btparam::Clamp(d, d.min + (d.max - d.min) * 0.3141593f);
    }
    return p;
}

// A PRESET DATA's body (after <slot> <status>) as a PRESET WRITE's.
std::vector<uint8_t> BodyOf(const std::vector<uint8_t>& data) { return {data.begin() + 7, data.end() - 1}; }

}  // namespace

TEST(Presets, PresetDataBytes) {
    TxBuffer t;
    const btpreset::Preset p = SmallPreset();
    ASSERT_TRUE(t.AppendPresetData(2, 1, &p));
    EXPECT_EQ(Unpack(t), kSmallPresetData);
}

TEST(Presets, PresetDataWithoutBody) {
    TxBuffer t;
    ASSERT_TRUE(t.AppendPresetData(5, 0, nullptr));
    EXPECT_EQ(Unpack(t), (std::vector<uint8_t>{0xF0, 0x7D, 0x62, 0x02, 0x1B, 0x05, 0x00, 0xF7}));
}

// Every preset parameter and the longest name, after log lines: it fits and decodes to the exact values.
TEST(Presets, FullPresetRoundTrip) {
    TxBuffer t;
    for (int i = 0; i < 4; ++i) ASSERT_TRUE(t.AppendLog(std::string(kMaxLog, 'L').c_str()));
    const size_t before = Unpack(t).size();
    const btpreset::Preset p = FullPreset();
    ASSERT_TRUE(t.AppendPresetData(10, 1, &p));
    const std::vector<uint8_t> all = Unpack(t);
    const std::vector<uint8_t> data(all.begin() + long(before), all.end());
    ASSERT_EQ(data[4], kPresetData);
    const std::vector<uint8_t> body = BodyOf(data);
    btpreset::Preset out;
    ASSERT_TRUE(DecodePresetBody(body.data(), body.size(), out));
    EXPECT_EQ(out.nameLen, p.nameLen);
    EXPECT_EQ(std::memcmp(out.name, p.name, sizeof p.name), 0);
    for (uint8_t id = 0; id < btparam::kParamCount; ++id) {
        EXPECT_EQ(out.values.has[id], p.values.has[id]) << int(id);
        if (p.values.has[id]) {
            EXPECT_EQ(out.values.value[id], p.values.value[id]) << int(id);  // bit-exact
        }
    }
}

TEST(Presets, F32RoundTrip) {
    for (float v : {0.0f, -0.0f, 1.0f, -1.0f, 0.3141593f, 1e-38f, 3.4e38f, -123.456f}) {
        uint8_t b[5];
        PutF32(b, v);
        for (uint8_t x : b) EXPECT_LT(x, 0x80);
        float got;
        ASSERT_TRUE(GetF32(b, got));
        EXPECT_EQ(std::memcmp(&got, &v, sizeof v), 0) << v;
    }
    const uint8_t wide[] = {0x10, 0, 0, 0, 0};
    float got;
    EXPECT_FALSE(GetF32(wide, got));
}

TEST(Presets, DecodeBodyRejectsMalformed) {
    const std::vector<uint8_t> good = BodyOf(kSmallPresetData);
    btpreset::Preset out;
    ASSERT_TRUE(DecodePresetBody(good.data(), good.size(), out));
    const auto rejects = [&](std::vector<uint8_t> b) { return !DecodePresetBody(b.data(), b.size(), out); };
    std::vector<uint8_t> b = good;
    b[1] = 0;  // format 0
    EXPECT_TRUE(rejects(b));
    b = good;
    b[1] = 2;  // a newer format
    EXPECT_TRUE(rejects(b));
    b = good;
    b[2] = 5;  // the name length disagrees with the rest
    EXPECT_TRUE(rejects(b));
    b = good;
    b[4] = 0x0A;  // a control character in the name
    EXPECT_TRUE(rejects(b));
    b = good;
    b[13] = 0x10;  // a value of more than 32 bits
    EXPECT_TRUE(rejects(b));
    b = good;
    b.pop_back();  // a truncated entry
    EXPECT_TRUE(rejects(b));
    EXPECT_TRUE(rejects({0x00, 0x01}));
    b = {0x00, 0x01, uint8_t(btpreset::kNameBytes + 1)};  // a name longer than kNameBytes
    for (size_t i = 0; i <= btpreset::kNameBytes; ++i) b.insert(b.end(), {0x00, 'a'});
    EXPECT_TRUE(rejects(b));
}

// A newer firmware's export: unknown ids, non-preset ids and non-finite values are skipped, values clamped, the
// parameters it lacks absent (they recall their defaults).
TEST(Presets, DecodeBodySkipsAndClamps) {
    std::vector<uint8_t> b = {0x00, 0x01, 0x00};  // format 1, no name
    const auto entry = [&](unsigned id, float v) {
        uint8_t e[kPresetEntryBytes];
        PutU14(e, id);
        PutF32(e + 2, v);
        b.insert(b.end(), e, e + kPresetEntryBytes);
    };
    entry(btparam::kDelayTime, 5000.0f);  // above its 2000 ms maximum
    entry(btparam::kReverbAlgo, 1.4f);    // an enum: rounded
    entry(btparam::kBypass, 1.0f);        // not a preset parameter
    entry(btparam::kPresetGlide, 500.0f);
    entry(250, 1.0f);   // past this firmware's table
    entry(9999, 1.0f);  // past any id
    entry(btparam::kDelayMix, std::nanf(""));
    btpreset::Preset out;
    ASSERT_TRUE(DecodePresetBody(b.data(), b.size(), out));
    EXPECT_EQ(out.nameLen, 0);
    EXPECT_TRUE(out.values.has[btparam::kDelayTime]);
    EXPECT_EQ(out.values.value[btparam::kDelayTime], 2000.0f);
    EXPECT_TRUE(out.values.has[btparam::kReverbAlgo]);
    EXPECT_EQ(out.values.value[btparam::kReverbAlgo], 1.0f);
    EXPECT_EQ(out.values.Count(), 2);
}

TEST(Presets, DecodeBytes) {
    uint8_t out[4];
    const uint8_t odd[] = {0x00, 0x41, 0x01};
    EXPECT_EQ(DecodeBytes(odd, sizeof odd, out, sizeof out), -1);
    const uint8_t big[] = {0x02, 0x00};
    EXPECT_EQ(DecodeBytes(big, sizeof big, out, sizeof out), -1);
    const uint8_t five[] = {0, 1, 0, 2, 0, 3, 0, 4, 0, 5};
    EXPECT_EQ(DecodeBytes(five, sizeof five, out, sizeof out), -1);
    const uint8_t ok[] = {0x00, 0x41, 0x01, 0x62, 0x01, 0x18, 0x01, 0x03};
    ASSERT_EQ(DecodeBytes(ok, sizeof ok, out, sizeof out), 4);
    EXPECT_EQ(out[0], 0x41);
    EXPECT_EQ(out[1], 0xE2);
    EXPECT_EQ(out[2], 0x98);
    EXPECT_EQ(out[3], 0x83);
    EXPECT_EQ(DecodeBytes(ok, 0, out, sizeof out), 0);
}

TEST(Watch, DueOnlyPastTheDeadbandOrAtTheEnds) {
    const btparam::ParamDef& time = btparam::kParams[btparam::kDelayTime];
    EXPECT_FALSE(WatchDue(time, 100, 100));
    EXPECT_FALSE(WatchDue(time, 100, 107));  // knob jitter
    EXPECT_TRUE(WatchDue(time, 100, 108));
    EXPECT_TRUE(WatchDue(time, 108, 100));
    EXPECT_TRUE(WatchDue(time, kNoCode, 100));
    EXPECT_TRUE(WatchDue(time, 5, 0));  // the ends are always exact
    EXPECT_TRUE(WatchDue(time, 16380, btparam::kCodeMax));
    EXPECT_TRUE(WatchDue(btparam::kParams[btparam::kDelayMode], 8191, 8192));  // an enum: any change
}
