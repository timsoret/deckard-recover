// Security regression test suite for deckard-recover (SEC-392 through SEC-399).
// Verifies bounds safety, OOM bomb immunity, in-place overwrite refusal, and UB-free parsing.

#include "../include/deckard_recover.h"
#include "../src/bitreader.h"
#include "../src/bmff.h"
#include "../src/scanners.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

void appendBoxU32(std::vector<uint8_t>& dst, uint32_t type, const std::vector<uint8_t>& payload) {
    dr::writeBE32(dst, static_cast<uint32_t>(8 + payload.size()));
    dr::writeBE32(dst, type);
    dst.insert(dst.end(), payload.begin(), payload.end());
}

std::vector<uint8_t> makeBoxU32(uint32_t type, const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> out;
    appendBoxU32(out, type, payload);
    return out;
}

bool writeFileBytes(const fs::path& p, const std::vector<uint8_t>& data) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return f.good();
}

std::vector<uint8_t> readFileBytes(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

bool fail(const char* msg) {
    std::cerr << "[FAIL] " << msg << "\n";
    return false;
}

// SEC-392: 32-byte 64-bit largesize box with sz64 wraparound (UINT64_MAX & UINT64_MAX - 7)
bool testSec392Sz64Wrap(const fs::path& tmpDir) {
    std::vector<uint8_t> buf(32, 0);
    // Offset 0: valid 8-byte free box
    dr::patchBE32(buf, 0, 8u);
    dr::patchBE32(buf, 4, dr::makeFourCC('f','r','e','e'));
    // Offset 8: largesize box with sz64 = 0xFFFFFFFFFFFFFFF8ULL (pos + sz64 wraps to 0!)
    dr::patchBE32(buf, 8, 1u);
    dr::patchBE32(buf, 12, dr::makeFourCC('m','d','a','t'));
    dr::patchBE64(buf, 16, 0xFFFFFFFFFFFFFFF8ULL);

    dr::BoxHeader bh{};
    if (!dr::readBoxHeader(buf.data(), buf.size(), 8, buf.size(), bh)) {
        return fail("SEC-392: readBoxHeader failed on truncated largesize box");
    }
    if (!bh.truncated || bh.size != 24u) {
        return fail("SEC-392: sz64 wraparound not clamped cleanly");
    }

    // Also test UINT64_MAX at offset 0
    std::vector<uint8_t> buf2(32, 0);
    dr::patchBE32(buf2, 0, 1u);
    dr::patchBE32(buf2, 4, dr::makeFourCC('f','t','y','p'));
    dr::patchBE64(buf2, 8, 0xFFFFFFFFFFFFFFFFULL);
    if (!dr::readBoxHeader(buf2.data(), buf2.size(), 0, buf2.size(), bh) || !bh.truncated || bh.size != 32u) {
        return fail("SEC-392: sz64 UINT64_MAX at offset 0 not clamped");
    }

    auto boxes = dr::listChildBoxes(buf.data(), buf.size(), 0, buf.size());
    if (boxes.size() != 2u || !boxes[1].truncated || boxes[1].size != 24u) {
        return fail("SEC-392: listChildBoxes mishandled wraparound sz64");
    }

    dr::RefContainerModel ref{};
    if (dr::parseReferenceContainer(buf.data(), buf.size(), ref)) {
        return fail("SEC-392: parseReferenceContainer unexpectedly succeeded on wraparound box");
    }

    fs::path p = tmpDir / "sec392_wrap.mp4";
    if (!writeFileBytes(p, buf)) return fail("SEC-392: failed writing temp file");
    DrProbeResult pr{};
    DrStatus st = dr_probe_file(p.string().c_str(), &pr);
    if (st != DR_OK) return fail("SEC-392: dr_probe_file failed on 32-byte wraparound file");

    std::cout << "[PASS] SEC-392: 64-bit sz64 wraparound clamped safely\n";
    return true;
}

// SEC-394: 16-byte perSample==0 trun OOM bomb (sample_count = 0xFFFFFFFF)
bool testSec394TrunOomBomb(const fs::path& tmpDir) {
    // Build minimal fMP4: ftyp + moov(mvhd + mvex/trex + trak) + moof(mfhd + traf(tfhd + trun OOM bomb)) + mdat
    std::vector<uint8_t> file;

    // ftyp
    {
        std::vector<uint8_t> p;
        dr::writeBE32(p, dr::makeFourCC('i','s','o','m'));
        dr::writeBE32(p, 512u);
        dr::writeBE32(p, dr::makeFourCC('i','s','o','m'));
        appendBoxU32(file, dr::makeFourCC('f','t','y','p'), p);
    }

    // moov
    {
        std::vector<uint8_t> moov;
        // mvhd (v0, 100 bytes payload)
        std::vector<uint8_t> mvhd(100, 0);
        dr::patchBE32(mvhd, 12, 1000u);
        dr::patchBE32(mvhd, 96, 2u);
        appendBoxU32(moov, dr::makeFourCC('m','v','h','d'), mvhd);

        // mvex -> trex (track 1, defaultSampleSize = 0)
        std::vector<uint8_t> trex(24, 0);
        dr::patchBE32(trex, 4, 1u);
        dr::patchBE32(trex, 8, 1u);
        std::vector<uint8_t> mvex = makeBoxU32(dr::makeFourCC('t','r','e','x'), trex);
        appendBoxU32(moov, dr::makeFourCC('m','v','e','x'), mvex);

        // minimal trak (tkhd + mdia(mdhd + hdlr + minf(stbl(stsd))))
        std::vector<uint8_t> tkhd(84, 0);
        dr::patchBE32(tkhd, 12, 1u);
        std::vector<uint8_t> mdhd(24, 0);
        dr::patchBE32(mdhd, 12, 1000u);
        std::vector<uint8_t> hdlr(24, 0);
        dr::patchBE32(hdlr, 8, dr::makeFourCC('v','i','d','e'));
        std::vector<uint8_t> stsd(16, 0);
        std::vector<uint8_t> stbl = makeBoxU32(dr::makeFourCC('s','t','s','d'), stsd);
        std::vector<uint8_t> minf = makeBoxU32(dr::makeFourCC('s','t','b','l'), stbl);
        std::vector<uint8_t> mdia;
        appendBoxU32(mdia, dr::makeFourCC('m','d','h','d'), mdhd);
        appendBoxU32(mdia, dr::makeFourCC('h','d','l','r'), hdlr);
        appendBoxU32(mdia, dr::makeFourCC('m','i','n','f'), minf);
        std::vector<uint8_t> trak;
        appendBoxU32(trak, dr::makeFourCC('t','k','h','d'), tkhd);
        appendBoxU32(trak, dr::makeFourCC('m','d','i','a'), mdia);
        appendBoxU32(moov, dr::makeFourCC('t','r','a','k'), trak);

        appendBoxU32(file, dr::makeFourCC('m','o','o','v'), moov);
    }

    // moof with 16-byte trun OOM bomb (flags = 0 -> perSample = 0, sample_count = 0xFFFFFFFF)
    {
        std::vector<uint8_t> mfhd(8, 0);
        dr::patchBE32(mfhd, 4, 1u);

        std::vector<uint8_t> tfhd(8, 0);
        dr::patchBE32(tfhd, 4, 1u);

        std::vector<uint8_t> trun(8, 0); // 8-byte payload + 8-byte box hdr = 16-byte trun!
        dr::patchBE32(trun, 4, 0xFFFFFFFFu);

        std::vector<uint8_t> traf;
        appendBoxU32(traf, dr::makeFourCC('t','f','h','d'), tfhd);
        appendBoxU32(traf, dr::makeFourCC('t','r','u','n'), trun);

        std::vector<uint8_t> moof;
        appendBoxU32(moof, dr::makeFourCC('m','f','h','d'), mfhd);
        appendBoxU32(moof, dr::makeFourCC('t','r','a','f'), traf);
        appendBoxU32(file, dr::makeFourCC('m','o','o','f'), moof);
    }

    // mdat
    {
        std::vector<uint8_t> payload(16, 0x55);
        appendBoxU32(file, dr::makeFourCC('m','d','a','t'), payload);
    }

    dr::FragmentedRecoveryResult fragRes{};
    std::string err;
    if (dr::recoverFragmentedMp4(file.data(), file.size(), file.size(), fragRes, &err)) {
        return fail("SEC-394: recoverFragmentedMp4 should have rejected trun OOM bomb");
    }

    fs::path p = tmpDir / "sec394_oom_bomb.mp4";
    if (!writeFileBytes(p, file)) return fail("SEC-394: failed writing temp file");
    DrRecoverOptions opts{};
    dr_recover_options_init(&opts);
    opts.mode = DR_MODE_BLIND;
    DrPlan* plan = nullptr;
    DrStatus st = dr_recover_plan(p.string().c_str(), &opts, &plan);
    if (st == DR_OK || plan != nullptr) {
        if (plan) dr_plan_destroy(plan);
        return fail("SEC-394: dr_recover_plan unexpectedly succeeded on trun OOM bomb");
    }

    std::cout << "[PASS] SEC-394: 16-byte perSample==0 trun OOM bomb rejected cleanly\n";
    return true;
}

// SEC-393: rtmd track with hdrLen=60 pointing only 36 bytes before EOF
bool testSec393RtmdEofOob() {
    std::vector<uint8_t> file;

    // ftyp
    {
        std::vector<uint8_t> p;
        dr::writeBE32(p, dr::makeFourCC('m','p','4','2'));
        dr::writeBE32(p, 0u);
        appendBoxU32(file, dr::makeFourCC('f','t','y','p'), p);
    }

    // Build moov with rtmd track; stco offset will be patched to point 36 bytes before EOF!
    size_t stcoOffsetFieldPos = 0;
    {
        std::vector<uint8_t> moov;
        std::vector<uint8_t> mvhd(100, 0);
        dr::patchBE32(mvhd, 12, 1000u);
        dr::patchBE32(mvhd, 96, 2u);
        appendBoxU32(moov, dr::makeFourCC('m','v','h','d'), mvhd);

        std::vector<uint8_t> tkhd(84, 0);
        dr::patchBE32(tkhd, 12, 1u);
        std::vector<uint8_t> mdhd(24, 0);
        dr::patchBE32(mdhd, 12, 1000u);
        std::vector<uint8_t> hdlr(24, 0);
        dr::patchBE32(hdlr, 8, dr::makeFourCC('m','e','t','a'));

        // stsd with 1 entry of codecFourcc 'rtmd'
        std::vector<uint8_t> rtmdEntry(16, 0);
        std::vector<uint8_t> stsd;
        dr::writeBE32(stsd, 0u);
        dr::writeBE32(stsd, 1u);
        appendBoxU32(stsd, dr::makeFourCC('r','t','m','d'), rtmdEntry);

        // stsz: constantSampleSize = 64, count = 1
        std::vector<uint8_t> stsz;
        dr::writeBE32(stsz, 0u);
        dr::writeBE32(stsz, 64u);
        dr::writeBE32(stsz, 1u);

        // stsc: 1 entry (firstChunk=1, spc=1, sdi=1)
        std::vector<uint8_t> stsc;
        dr::writeBE32(stsc, 0u);
        dr::writeBE32(stsc, 1u);
        dr::writeBE32(stsc, 1u);
        dr::writeBE32(stsc, 1u);
        dr::writeBE32(stsc, 1u);

        // stco: 1 entry (placeholder offset patched below)
        std::vector<uint8_t> stco;
        dr::writeBE32(stco, 0u);
        dr::writeBE32(stco, 1u);
        dr::writeBE32(stco, 0u);

        std::vector<uint8_t> stbl;
        appendBoxU32(stbl, dr::makeFourCC('s','t','s','d'), stsd);
        appendBoxU32(stbl, dr::makeFourCC('s','t','s','z'), stsz);
        appendBoxU32(stbl, dr::makeFourCC('s','t','s','c'), stsc);
        size_t stcoInStbl = stbl.size();
        appendBoxU32(stbl, dr::makeFourCC('s','t','c','o'), stco);

        std::vector<uint8_t> minf;
        size_t stblInMinf = minf.size();
        appendBoxU32(minf, dr::makeFourCC('s','t','b','l'), stbl);

        std::vector<uint8_t> mdia;
        appendBoxU32(mdia, dr::makeFourCC('m','d','h','d'), mdhd);
        appendBoxU32(mdia, dr::makeFourCC('h','d','l','r'), hdlr);
        size_t minfInMdia = mdia.size();
        appendBoxU32(mdia, dr::makeFourCC('m','i','n','f'), minf);

        std::vector<uint8_t> trak;
        appendBoxU32(trak, dr::makeFourCC('t','k','h','d'), tkhd);
        size_t mdiaInTrak = trak.size();
        appendBoxU32(trak, dr::makeFourCC('m','d','i','a'), mdia);

        size_t trakInMoov = moov.size();
        appendBoxU32(moov, dr::makeFourCC('t','r','a','k'), trak);

        size_t moovInFile = file.size();
        appendBoxU32(file, dr::makeFourCC('m','o','o','v'), moov);

        // Exact offset of the single uint32 chunk offset inside stco:
        // moov(8) + trak(8) + mdia(8) + minf(8) + stbl(8) + stco(8) + ver/flags(4) + count(4)
        stcoOffsetFieldPos = moovInFile + 8 + trakInMoov + 8 + mdiaInTrak + 8 +
                             minfInMdia + 8 + stblInMinf + 8 + stcoInStbl + 8 + 8;
    }

    // Append 36 bytes at EOF starting with hdrLen = 60 (0x00, 0x3C) so hdrLen + 4 == 64 > 36!
    uint32_t sampleStart = static_cast<uint32_t>(file.size());
    dr::patchBE32(file, stcoOffsetFieldPos, sampleStart);
    std::vector<uint8_t> rtmdTail(36, 0x11);
    rtmdTail[0] = 0x00;
    rtmdTail[1] = 0x3C; // hdrLen = 60
    file.insert(file.end(), rtmdTail.begin(), rtmdTail.end());

    dr::RefContainerModel ref{};
    std::string err;
    if (!dr::parseReferenceContainer(file.data(), file.size(), ref, &err)) {
        return fail("SEC-393: parseReferenceContainer failed unexpectedly");
    }
    if (ref.tracks.size() != 1u || ref.tracks[0].dataFingerprint.valid) {
        return fail("SEC-393: rtmd fingerprint should be rejected when hdrLen+4 exceeds EOF");
    }

    std::cout << "[PASS] SEC-393: rtmd hdrLen=60 at EOF handled with zero OOB read\n";
    return true;
}

// SEC-396: Reject output == input AND output == ref without touching source/ref bytes
bool testSec396InPlaceOverwrite(const fs::path& tmpDir) {
    // Build a valid minimal truncated ProRes file (ftyp + mdat(size=0) + 1 synthetic valid 512-byte icpf frame)
    std::vector<uint8_t> broken;
    {
        std::vector<uint8_t> ftyp;
        dr::writeBE32(ftyp, dr::makeFourCC('q','t',' ',' '));
        dr::writeBE32(ftyp, 0x00000200u);
        dr::writeBE32(ftyp, dr::makeFourCC('q','t',' ',' '));
        appendBoxU32(broken, dr::makeFourCC('f','t','y','p'), ftyp);
    }
    dr::writeBE32(broken, 0u); // unfinalized mdat size=0
    dr::writeBE32(broken, dr::makeFourCC('m','d','a','t'));

    std::vector<uint8_t> frame(512, 0x42);
    dr::patchBE32(frame, 0, 512u);                             // frame_size
    dr::patchBE32(frame, 4, dr::makeFourCC('i','c','p','f'));  // icpf signature
    frame[8] = 0x00; frame[9] = 0x94;                          // header_size = 148
    frame[10] = 0x00; frame[11] = 0x00;                        // version = 0
    frame[12] = 'a'; frame[13] = 'p'; frame[14] = 'p'; frame[15] = 'l';
    frame[16] = 0x02; frame[17] = 0x80;                        // width = 640
    frame[18] = 0x01; frame[19] = 0x68;                        // height = 360
    frame[20] = 0x80;                                          // chroma=2 (4:2:2), interlace=0
    frame[21] = 0x11;                                          // aspect=1, frameRate=1 (23.976)
    frame[22] = 1; frame[23] = 1; frame[24] = 1;               // BT.709 color
    frame[25] = 0;                                             // alpha=0
    broken.insert(broken.end(), frame.begin(), frame.end());

    fs::path brokenPath = tmpDir / "sec396_broken.mov";
    fs::path okOutPath  = tmpDir / "sec396_repaired.mov";
    if (!writeFileBytes(brokenPath, broken)) return fail("SEC-396: failed writing broken.mov");
    const std::string brokenStr = brokenPath.string();
    const std::string okOutStr  = okOutPath.string();

    // 1. Blind plan + attempt destructive overwrite output == input
    DrRecoverOptions opts{};
    dr_recover_options_init(&opts);
    opts.mode = DR_MODE_BLIND;
    DrPlan* plan = nullptr;
    if (dr_recover_plan(brokenStr.c_str(), &opts, &plan) != DR_OK || !plan) {
        return fail("SEC-396: blind ProRes plan failed on synthetic frame");
    }

    DrStatus st = dr_write_repaired_file(plan, brokenStr.c_str(), nullptr, nullptr, nullptr);
    if (st != DR_ERR_INVALID_ARG) {
        dr_plan_destroy(plan);
        return fail("SEC-396: dr_write_repaired_file allowed output == input!");
    }
    if (readFileBytes(brokenPath) != broken) {
        dr_plan_destroy(plan);
        return fail("SEC-396: source file was modified after rejected in-place write!");
    }

    // 2. Write cleanly to distinct output path (also becomes healthy reference for step 3)
    st = dr_write_repaired_file(plan, okOutStr.c_str(), nullptr, nullptr, nullptr);
    dr_plan_destroy(plan);
    if (st != DR_OK) return fail("SEC-396: writing to distinct output path failed");

    // 3. Reference-mode plan + attempt destructive overwrite output == reference
    std::vector<uint8_t> refSnapshot = readFileBytes(okOutPath);
    dr_recover_options_init(&opts);
    opts.mode = DR_MODE_REFERENCE;
    opts.referencePathUtf8 = okOutStr.c_str();
    plan = nullptr;
    if (dr_recover_plan(brokenStr.c_str(), &opts, &plan) != DR_OK || !plan) {
        return fail("SEC-396: reference-mode plan failed");
    }
    st = dr_write_repaired_file(plan, okOutStr.c_str(), nullptr, nullptr, nullptr);
    dr_plan_destroy(plan);
    if (st != DR_ERR_INVALID_ARG) {
        return fail("SEC-396: dr_write_repaired_file allowed output == reference!");
    }
    if (readFileBytes(okOutPath) != refSnapshot) {
        return fail("SEC-396: reference file was modified after rejected in-place write!");
    }

    std::cout << "[PASS] SEC-396: output == input and output == ref rejected cleanly, atomic write OK\n";
    return true;
}

// SEC-398: BitReader peekBits(32) at EOF, readUE() at EOF, sizeBytes*8 overflow, invalid options->mode
bool testSec398BitReaderAndApiValidation(const fs::path& tmpDir) {
    const uint8_t bytes[4] = {0xAA, 0xBB, 0xCC, 0xDD};
    dr::BitReader br(bytes, sizeof(bytes));
    uint32_t all = br.readBits(32);
    if (all != 0xAABBCCDDu || !br.ok() || !br.eof()) {
        return fail("SEC-398: BitReader::readBits(32) mismatch");
    }

    // peekBits(32) at exact EOF (rem == 32): previously UB (`val <<= 32`)!
    uint32_t p32 = br.peekBits(32);
    if (p32 != 0u) return fail("SEC-398: peekBits(32) at EOF returned non-zero");

    // peekBits(32) with 1 bit remaining (rem == 31)
    dr::BitReader br1(bytes, 1);
    br1.skipBits(7);
    (void)br1.peekBits(32);

    // readUE() on empty buffer must fail (!ok())
    dr::BitReader brEmpty(bytes, 0);
    (void)brEmpty.readUE();
    if (brEmpty.ok()) return fail("SEC-398: readUE() at EOF did not set overflow flag");

    // readUE() on all-zero buffer must fail (!ok())
    const uint8_t zeros[2] = {0x00, 0x00};
    dr::BitReader brZeros(zeros, sizeof(zeros));
    (void)brZeros.readUE();
    if (brZeros.ok()) return fail("SEC-398: readUE() on truncated zero stream did not set overflow flag");

    // sizeBytes * 8 overflow saturation
    dr::BitReader brHuge(bytes, std::numeric_limits<size_t>::max());
    if (brHuge.sizeBits() != std::numeric_limits<size_t>::max()) {
        return fail("SEC-398: BitReader sizeBytes*8 overflow did not saturate");
    }

    // Invalid DrRecoverOptions::mode rejection in C API
    fs::path dummy = tmpDir / "sec398_dummy.mp4";
    writeFileBytes(dummy, std::vector<uint8_t>(64, 0));
    DrRecoverOptions badOpts{};
    dr_recover_options_init(&badOpts);
    badOpts.mode = 999u;
    DrPlan* plan = nullptr;
    if (dr_recover_plan(dummy.string().c_str(), &badOpts, &plan) != DR_ERR_INVALID_ARG || plan != nullptr) {
        if (plan) dr_plan_destroy(plan);
        return fail("SEC-398: dr_recover_plan accepted invalid mode=999");
    }

    std::cout << "[PASS] SEC-398: BitReader EOF/shift/overflow safety and C API mode validation OK\n";
    return true;
}

} // namespace

int main() {
    std::error_code ec;
    fs::path tmpDir = fs::temp_directory_path(ec) / "deckard_recover_sec_tests";
    fs::remove_all(tmpDir, ec);
    fs::create_directories(tmpDir, ec);

    bool ok = true;
    ok = testSec392Sz64Wrap(tmpDir) && ok;
    ok = testSec394TrunOomBomb(tmpDir) && ok;
    ok = testSec393RtmdEofOob() && ok;
    ok = testSec396InPlaceOverwrite(tmpDir) && ok;
    ok = testSec398BitReaderAndApiValidation(tmpDir) && ok;

    fs::remove_all(tmpDir, ec);

    if (!ok) {
        std::cerr << "SECURITY REGRESSION SUITE FAILED\n";
        return 1;
    }
    std::cout << "=== ALL 5 SECURITY REGRESSION TESTS PASSED ===\n";
    return 0;
}
