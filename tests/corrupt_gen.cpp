// Realistic MP4/MOV/RSV crash & corruption generator for deckard-recover verification.
// Never modifies source files; writes corrupted copies to an explicit output path.

#include "../src/bmff.h"
#include "../src/scanners.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

void writeBytes(std::ofstream& out, const uint8_t* ptr, uint64_t len) {
    const uint64_t chunk = 4ULL * 1024ULL * 1024ULL;
    uint64_t off = 0;
    while (off < len) {
        uint64_t n = std::min<uint64_t>(chunk, len - off);
        out.write(reinterpret_cast<const char*>(ptr + off), static_cast<std::streamsize>(n));
        off += n;
    }
}

void writeZeroPad(std::ofstream& out, uint64_t len) {
    std::vector<uint8_t> zeros(1024 * 1024, 0);
    uint64_t rem = len;
    while (rem > 0) {
        uint64_t n = std::min<uint64_t>(zeros.size(), rem);
        out.write(reinterpret_cast<const char*>(zeros.data()), static_cast<std::streamsize>(n));
        rem -= n;
    }
}

void fillDeterministicGarbage(std::vector<uint8_t>& buf, uint64_t seed) {
    uint64_t x = seed ? seed : 0x9E3779B97F4A7C15ULL;
    for (size_t i = 0; i < buf.size(); ++i) {
        x ^= x >> 12;
        x ^= x << 25;
        x ^= x >> 27;
        uint8_t b = static_cast<uint8_t>((x * 2685821657736338717ULL) >> 56);
        // Avoid accidental 0x00 0x00 sequences to ensure genuinely unaligned garbage
        if (b == 0) b = 0xA5;
        buf[i] = b;
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "Usage: corrupt_gen <mode> <input-healthy-mp4> <output-broken-file> [--ratio 0.72] [--garbage-kb 16]\n"
                  << "Modes:\n"
                  << "  hard-eof-zero     Strip moov, set mdat size=0, cut mid-packet at ratio\n"
                  << "  hard-eof-badsize  Strip moov, set mdat size=0xFFFFFFFF, cut mid-packet at ratio\n"
                  << "  rsv-zero-tail     Strip moov, cut at ratio, zero-fill tail (Sony RSV / FAT32 crash)\n"
                  << "  headerless-raw    Strip ftyp + mdat header + moov, keep raw payload to ratio\n"
                  << "  bad-sector        Strip moov, cut at ratio, inject garbage sector inside mdat\n"
                  << "  partial-moov      Keep mdat, append only first 35% of moov box\n"
                  << "  fmp4-trunc        Truncate fragmented MP4 inside a late moof+mdat fragment\n"
                  << "  fmp4-zero-tail    Truncate fragmented MP4 inside a fragment and zero-fill tail\n";
        return 1;
    }

    std::string mode = argv[1];
    std::string inPath = argv[2];
    std::string outPath = argv[3];
    double ratio = 0.72;
    uint64_t garbageBytes = 16384;

    for (int i = 4; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--ratio" && i + 1 < argc) ratio = std::atof(argv[++i]);
        else if (a == "--garbage-kb" && i + 1 < argc) garbageBytes = static_cast<uint64_t>(std::atoi(argv[++i])) * 1024ULL;
    }
    ratio = std::clamp(ratio, 0.15, 0.98);

    dr::MappedFile mf;
    std::string err;
    if (!mf.open(inPath, &err)) {
        std::cerr << "Open failed: " << err << "\n";
        return 1;
    }
    const uint8_t* data = mf.data();
    const uint64_t fsize = mf.size();
    auto top = dr::listChildBoxes(data, fsize, 0, fsize);

    dr::BoxHeader mdatBox{};
    dr::BoxHeader moovBox{};
    bool hasMdat = false, hasMoov = false;
    for (const auto& b : top) {
        if (b.type == dr::makeFourCC('m','d','a','t') && b.payloadSize() >= mdatBox.payloadSize()) {
            mdatBox = b;
            hasMdat = true;
        } else if (b.type == dr::makeFourCC('m','o','o','v')) {
            moovBox = b;
            hasMoov = true;
        }
    }

    std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
    if (!out) {
        std::cerr << "Cannot create output file: " << outPath << "\n";
        return 1;
    }

    if (mode == "fmp4-trunc" || mode == "fmp4-zero-tail") {
        // Find all moof+mdat pairs and truncate inside the second-to-last or last fragment's mdat!
        std::vector<std::pair<dr::BoxHeader, dr::BoxHeader>> frags;
        for (size_t i = 0; i + 1 < top.size(); ++i) {
            if (top[i].type == dr::makeFourCC('m','o','o','f') &&
                top[i + 1].type == dr::makeFourCC('m','d','a','t')) {
                frags.push_back({top[i], top[i + 1]});
            }
        }
        if (frags.empty()) {
            std::cerr << "Input is not a fragmented MP4\n";
            return 1;
        }
        size_t cutIdx = std::min<size_t>(frags.size() - 1, static_cast<size_t>(static_cast<double>(frags.size()) * ratio));
        const auto& targetMdat = frags[cutIdx].second;
        // Cut 55% into targetMdat's payload (mid-packet inside final fragment!)
        uint64_t cutPos = targetMdat.payloadOffset() + static_cast<uint64_t>(static_cast<double>(targetMdat.payloadSize()) * 0.55);
        writeBytes(out, data, cutPos);
        if (mode == "fmp4-zero-tail") {
            writeZeroPad(out, fsize > cutPos ? (fsize - cutPos) : (1024 * 1024));
        }
        std::cout << "Generated " << mode << " cut@" << cutPos << " (fragment " << (cutIdx + 1) << "/" << frags.size() << ")\n";
        return 0;
    }

    if (!hasMdat) {
        std::cerr << "Input has no mdat box\n";
        return 1;
    }

    // Ensure cut hits a realistic mid-packet offset (not aligned to any box)
    uint64_t payloadCutLen = static_cast<uint64_t>(static_cast<double>(mdatBox.payloadSize()) * ratio);
    if (payloadCutLen > 64) payloadCutLen = (payloadCutLen & ~3ULL) + 1;

    if (mode == "headerless-raw") {
        writeBytes(out, data + mdatBox.payloadOffset(), payloadCutLen);
        std::cout << "Generated headerless-raw: " << payloadCutLen << " bytes\n";
        return 0;
    }

    if (mode == "partial-moov") {
        if (!hasMoov) {
            std::cerr << "Input has no moov box for partial-moov mode\n";
            return 1;
        }
        // Write everything before moov (ftyp + mdat), then only 35% of moov!
        if (moovBox.offset > mdatBox.offset) {
            writeBytes(out, data, moovBox.offset);
            uint64_t partialLen = std::max<uint64_t>(32, static_cast<uint64_t>(static_cast<double>(moovBox.size) * 0.35));
            writeBytes(out, data + moovBox.offset, partialLen);
        } else {
            // Fast-start source (moov before mdat): emit ftyp + mdat + 35% of moov at EOF
            for (const auto& b : top) {
                if (b.type == dr::makeFourCC('f','t','y','p')) {
                    writeBytes(out, data + b.offset, b.size);
                    break;
                }
            }
            writeBytes(out, data + mdatBox.offset, mdatBox.size);
            uint64_t partialLen = std::max<uint64_t>(32, static_cast<uint64_t>(static_cast<double>(moovBox.size) * 0.35));
            writeBytes(out, data + moovBox.offset, partialLen);
        }
        std::cout << "Generated partial-moov\n";
        return 0;
    }

    // Write pre-mdat prefix (ftyp/uuid/free, skipping moov if fast-start source!)
    for (const auto& b : top) {
        if (b.offset >= mdatBox.offset) break;
        if (b.type == dr::makeFourCC('m','o','o','v')) continue;
        writeBytes(out, data + b.offset, b.size);
    }

    // Write corrupted mdat header
    std::vector<uint8_t> mdatHdr;
    if (mode == "hard-eof-zero" || mode == "rsv-zero-tail" || mode == "bad-sector") {
        dr::writeBE32(mdatHdr, 0u); // size == 0 (unfinalized camera mdat!)
        dr::writeBE32(mdatHdr, dr::makeFourCC('m','d','a','t'));
    } else if (mode == "hard-eof-badsize") {
        dr::writeBE32(mdatHdr, 0xFFFFFFFFu); // invalid giant size past EOF
        dr::writeBE32(mdatHdr, dr::makeFourCC('m','d','a','t'));
    } else {
        std::cerr << "Unknown mode: " << mode << "\n";
        return 1;
    }
    writeBytes(out, mdatHdr.data(), mdatHdr.size());

    if (mode == "bad-sector") {
        uint64_t injectOff = static_cast<uint64_t>(static_cast<double>(payloadCutLen) * 0.42);
        std::vector<uint8_t> garbage(static_cast<size_t>(garbageBytes));
        fillDeterministicGarbage(garbage, 0xDEADBEEF12345678ULL);
        writeBytes(out, data + mdatBox.payloadOffset(), injectOff);
        writeBytes(out, garbage.data(), garbage.size());
        writeBytes(out, data + mdatBox.payloadOffset() + injectOff, payloadCutLen - injectOff);
        std::cout << "Generated bad-sector: payload=" << payloadCutLen << " + " << garbageBytes
                  << "B garbage injected @" << injectOff << "\n";
        return 0;
    }

    writeBytes(out, data + mdatBox.payloadOffset(), payloadCutLen);
    if (mode == "rsv-zero-tail") {
        uint64_t padLen = std::max<uint64_t>(4ULL * 1024ULL * 1024ULL,
                                             (fsize > payloadCutLen) ? (fsize - payloadCutLen) : (4ULL * 1024ULL * 1024ULL));
        writeZeroPad(out, padLen);
        std::cout << "Generated rsv-zero-tail: payload=" << payloadCutLen << " + " << padLen << "B zero tail\n";
    } else {
        std::cout << "Generated " << mode << ": payload=" << payloadCutLen << " bytes\n";
    }
    return 0;
}
