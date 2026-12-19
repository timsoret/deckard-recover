#include "aac_parser.h"
#include "aac_iso_tables.h"
#include "bitreader.h"

#include <array>
#include <cstring>
#include <vector>

namespace dr {
namespace {

struct HuffDecoded {
    uint8_t signBits;
    uint8_t escCount;
    bool valid;
};

// Fast hybrid 8-bit L1 LUT + compact binary trie Huffman decoder.
struct HuffTable {
    struct Node {
        int16_t child[2] = {-1, -1};
        uint8_t signBits = 0;
        uint8_t escCount = 0;
        bool isLeaf = false;
    };

    struct L1Entry {
        uint8_t bits;     // 1..8 if complete in L1, 0 if trie continuation needed
        uint8_t signBits;
        uint8_t escCount;
        int16_t nodeIdx;  // continuation node when bits == 0
    };

    std::array<L1Entry, 256> l1{};
    std::vector<Node> nodes;

    void build(const aac_iso::HuffEntry* entries, size_t count) {
        nodes.clear();
        nodes.reserve(count * 2 + 2);
        nodes.push_back(Node{}); // root = 0

        for (size_t i = 0; i < count; ++i) {
            const auto& e = entries[i];
            int16_t cur = 0;
            for (int b = static_cast<int>(e.bits) - 1; b >= 0; --b) {
                uint32_t bit = (e.code >> b) & 1u;
                if (nodes[cur].child[bit] < 0) {
                    int16_t next = static_cast<int16_t>(nodes.size());
                    nodes.push_back(Node{});
                    nodes[cur].child[bit] = next;
                }
                cur = nodes[cur].child[bit];
            }
            nodes[cur].isLeaf = true;
            nodes[cur].signBits = e.signBits;
            nodes[cur].escCount = e.escCount;
        }

        // Populate 8-bit L1 table for O(1) fast path on short codes.
        for (uint32_t pat = 0; pat < 256; ++pat) {
            int16_t cur = 0;
            uint8_t consumed = 0;
            bool leaf = false;
            for (int b = 7; b >= 0; --b) {
                uint32_t bit = (pat >> b) & 1u;
                int16_t next = nodes[cur].child[bit];
                if (next < 0) {
                    cur = -1;
                    break;
                }
                cur = next;
                ++consumed;
                if (nodes[cur].isLeaf) {
                    leaf = true;
                    break;
                }
            }
            if (leaf) {
                l1[pat] = L1Entry{consumed, nodes[cur].signBits, nodes[cur].escCount, -1};
            } else {
                l1[pat] = L1Entry{0, 0, 0, cur};
            }
        }
    }

    inline HuffDecoded decode(BitReader& br) const noexcept {
        if (br.bitsLeft() >= 8) {
            uint32_t peek = br.peekBits(8);
            const auto& e = l1[peek];
            if (e.bits != 0) {
                br.skipBits(e.bits);
                return HuffDecoded{e.signBits, e.escCount, true};
            }
            if (e.nodeIdx < 0) {
                return HuffDecoded{0, 0, false};
            }
            br.skipBits(8);
            int16_t cur = e.nodeIdx;
            while (cur >= 0) {
                uint32_t bit = br.readBit();
                if (!br.ok()) return HuffDecoded{0, 0, false};
                cur = nodes[cur].child[bit];
                if (cur < 0) return HuffDecoded{0, 0, false};
                if (nodes[cur].isLeaf) {
                    return HuffDecoded{nodes[cur].signBits, nodes[cur].escCount, true};
                }
            }
            return HuffDecoded{0, 0, false};
        }

        // Tail slow path (< 8 bits left in buffer)
        int16_t cur = 0;
        while (cur >= 0) {
            uint32_t bit = br.readBit();
            if (!br.ok()) return HuffDecoded{0, 0, false};
            cur = nodes[cur].child[bit];
            if (cur < 0) return HuffDecoded{0, 0, false};
            if (nodes[cur].isLeaf) {
                return HuffDecoded{nodes[cur].signBits, nodes[cur].escCount, true};
            }
        }
        return HuffDecoded{0, 0, false};
    }
};

struct AacHuffBank {
    HuffTable sf;
    HuffTable cb[12]; // 1..11 used

    AacHuffBank() {
        sf.build(aac_iso::kHuff_sf, std::size(aac_iso::kHuff_sf));
        cb[1].build(aac_iso::kHuff_cb1, std::size(aac_iso::kHuff_cb1));
        cb[2].build(aac_iso::kHuff_cb2, std::size(aac_iso::kHuff_cb2));
        cb[3].build(aac_iso::kHuff_cb3, std::size(aac_iso::kHuff_cb3));
        cb[4].build(aac_iso::kHuff_cb4, std::size(aac_iso::kHuff_cb4));
        cb[5].build(aac_iso::kHuff_cb5, std::size(aac_iso::kHuff_cb5));
        cb[6].build(aac_iso::kHuff_cb6, std::size(aac_iso::kHuff_cb6));
        cb[7].build(aac_iso::kHuff_cb7, std::size(aac_iso::kHuff_cb7));
        cb[8].build(aac_iso::kHuff_cb8, std::size(aac_iso::kHuff_cb8));
        cb[9].build(aac_iso::kHuff_cb9, std::size(aac_iso::kHuff_cb9));
        cb[10].build(aac_iso::kHuff_cb10, std::size(aac_iso::kHuff_cb10));
        cb[11].build(aac_iso::kHuff_cb11, std::size(aac_iso::kHuff_cb11));
    }
};

const AacHuffBank& getHuffBank() {
    static const AacHuffBank bank;
    return bank;
}

uint8_t mapSampleRateToIndex(uint32_t sr) noexcept {
    if (sr >= 92017) return 0;
    if (sr >= 75132) return 1;
    if (sr >= 55426) return 2;
    if (sr >= 46009) return 3;
    if (sr >= 37566) return 4;
    if (sr >= 27713) return 5;
    if (sr >= 23004) return 6;
    if (sr >= 18783) return 7;
    if (sr >= 13856) return 8;
    if (sr >= 11502) return 9;
    if (sr >= 9391) return 10;
    return 11;
}

uint8_t expectedChannelsFromConfig(uint8_t chCfg) noexcept {
    switch (chCfg) {
        case 1: return 1;
        case 2: return 2;
        case 3: return 3;
        case 4: return 4;
        case 5: return 5;
        case 6: return 6;
        case 7: return 8;
        default: return 0;
    }
}

struct IcsInfo {
    uint8_t windowSequence = 0;
    uint8_t windowShape = 0;
    uint8_t maxSfb = 0;
    uint8_t numWindowGroups = 1;
    uint8_t groupLen[8] = {1, 0, 0, 0, 0, 0, 0, 0};
};

bool parseIcsInfo(BitReader& br, const AacConfig& cfg, IcsInfo& ics) noexcept {
    if (br.readBit() != 0) return false; // ics_reserved_bit must be 0
    ics.windowSequence = static_cast<uint8_t>(br.readBits(2));
    ics.windowShape = static_cast<uint8_t>(br.readBit());
    if (!br.ok()) return false;

    uint8_t srIdx = cfg.sampleRateIndex;
    if (srIdx >= 12) return false;

    if (ics.windowSequence == 2) { // EIGHT_SHORT_SEQUENCE
        ics.maxSfb = static_cast<uint8_t>(br.readBits(4));
        uint8_t grouping = static_cast<uint8_t>(br.readBits(7));
        if (!br.ok()) return false;
        if (ics.maxSfb > aac_iso::kSwbShortCount[srIdx]) return false;

        ics.numWindowGroups = 1;
        ics.groupLen[0] = 1;
        for (int i = 0; i < 7; ++i) {
            if ((grouping >> (6 - i)) & 1u) {
                ++ics.groupLen[ics.numWindowGroups - 1];
            } else {
                ics.groupLen[ics.numWindowGroups] = 1;
                ++ics.numWindowGroups;
            }
        }
    } else {
        ics.maxSfb = static_cast<uint8_t>(br.readBits(6));
        uint32_t predictorPresent = br.readBit();
        if (!br.ok()) return false;
        if (ics.maxSfb > aac_iso::kSwbLongCount[srIdx]) return false;
        if (predictorPresent != 0) return false; // Not permitted in AAC-LC
        ics.numWindowGroups = 1;
        ics.groupLen[0] = 1;
    }
    return true;
}

bool parseIndividualChannelStream(BitReader& br,
                                  const AacConfig& cfg,
                                  const AacHuffBank& bank,
                                  bool commonWindow,
                                  const IcsInfo* sharedIcs) noexcept {
    br.skipBits(8); // global_gain
    if (!br.ok()) return false;

    IcsInfo localIcs{};
    const IcsInfo* ics = sharedIcs;
    if (!commonWindow) {
        if (!parseIcsInfo(br, cfg, localIcs)) return false;
        ics = &localIcs;
    }

    // 1. section_data()
    uint8_t sfbCb[8][64];
    const uint32_t sectBits = (ics->windowSequence == 2) ? 3u : 5u;
    const uint32_t sectEsc = (1u << sectBits) - 1u;

    for (uint8_t g = 0; g < ics->numWindowGroups; ++g) {
        uint8_t k = 0;
        while (k < ics->maxSfb) {
            uint8_t cb = static_cast<uint8_t>(br.readBits(4));
            if (!br.ok() || cb == 12) return false; // 12 is reserved
            uint32_t sectLen = 0;
            uint32_t incr = 0;
            do {
                incr = br.readBits(sectBits);
                if (!br.ok()) return false;
                sectLen += incr;
                if (k + sectLen > ics->maxSfb) return false;
            } while (incr == sectEsc);
            if (sectLen == 0) return false;
            for (uint32_t s = 0; s < sectLen; ++s) {
                sfbCb[g][k + s] = cb;
            }
            k = static_cast<uint8_t>(k + sectLen);
        }
    }

    // 2. scale_factor_data()
    bool noisePcmFlag = true;
    for (uint8_t g = 0; g < ics->numWindowGroups; ++g) {
        for (uint8_t sfb = 0; sfb < ics->maxSfb; ++sfb) {
            uint8_t cb = sfbCb[g][sfb];
            if (cb == 0) continue;
            if (cb == 13) { // NOISE_HCB (PNS)
                if (noisePcmFlag) {
                    noisePcmFlag = false;
                    br.skipBits(9);
                    if (!br.ok()) return false;
                } else {
                    if (!bank.sf.decode(br).valid) return false;
                }
            } else {
                // cb in 1..11, 14, 15 all consume one hcod_sf codeword
                if (!bank.sf.decode(br).valid) return false;
            }
        }
    }

    // 3. pulse_data()
    if (br.readBit()) {
        if (ics->windowSequence == 2) return false; // disallowed in short windows
        uint32_t numPulse = br.readBits(2);
        uint32_t pulseStartSfb = br.readBits(6);
        if (!br.ok() || pulseStartSfb >= aac_iso::kSwbLongCount[cfg.sampleRateIndex]) return false;
        br.skipBits((numPulse + 1u) * 9u);
        if (!br.ok()) return false;
    }

    // 4. tns_data()
    if (br.readBit()) {
        const bool isShort = (ics->windowSequence == 2);
        const uint32_t numWindows = isShort ? 8u : 1u;
        const uint32_t nFiltBits = isShort ? 1u : 2u;
        const uint32_t lenBits = isShort ? 4u : 6u;
        const uint32_t orderBits = isShort ? 3u : 5u;

        for (uint32_t w = 0; w < numWindows; ++w) {
            uint32_t nFilt = br.readBits(nFiltBits);
            if (!br.ok()) return false;
            if (nFilt == 0) continue;
            uint32_t coefRes = br.readBit();
            for (uint32_t f = 0; f < nFilt; ++f) {
                br.skipBits(lenBits);
                uint32_t order = br.readBits(orderBits);
                if (!br.ok() || order > 20u) return false;
                if (order > 0) {
                    br.skipBits(1); // direction
                    uint32_t coefCompress = br.readBit();
                    uint32_t coefBits = (coefRes ? 4u : 3u) - coefCompress;
                    br.skipBits(order * coefBits);
                    if (!br.ok()) return false;
                }
            }
        }
    }

    // 5. gain_control_data()
    if (br.readBit()) {
        return false; // SSR gain control is not valid in AAC-LC
    }
    if (!br.ok()) return false;

    // 6. spectral_data()
    const uint16_t* swbOffsets = (ics->windowSequence == 2)
        ? (aac_iso::kSwbShortData + aac_iso::kSwbShortOffset[cfg.sampleRateIndex])
        : (aac_iso::kSwbLongData + aac_iso::kSwbLongOffset[cfg.sampleRateIndex]);

    // Per ISO/IEC 14496-3 Table 4.50, grouped short windows interleave by
    // scalefactor band: each (g, sfb) holds (swbWidth * groupLen[g]) consecutive
    // spectral coefficients coded with sfbCb[g][sfb].
    for (uint8_t g = 0; g < ics->numWindowGroups; ++g) {
        const uint32_t grpLen = ics->groupLen[g];
        for (uint8_t sfb = 0; sfb < ics->maxSfb; ++sfb) {
            uint8_t cb = sfbCb[g][sfb];
            if (cb == 0 || cb >= 13) continue;
            const uint32_t step = (cb <= 4) ? 4u : 2u;
            const uint32_t totalCoeffs = static_cast<uint32_t>(swbOffsets[sfb + 1] - swbOffsets[sfb]) * grpLen;
            const uint32_t tupleCount = totalCoeffs / step;
            const HuffTable& ht = bank.cb[cb];

            for (uint32_t t = 0; t < tupleCount; ++t) {
                HuffDecoded d = ht.decode(br);
                if (!d.valid) return false;
                if (d.signBits) {
                    br.skipBits(d.signBits);
                    if (!br.ok()) return false;
                }
                for (uint8_t e = 0; e < d.escCount; ++e) {
                    uint32_t n = 0;
                    while (br.readBit() == 1u) {
                        ++n;
                        if (n > 20u || !br.ok()) return false;
                    }
                    br.skipBits(n + 4u);
                    if (!br.ok()) return false;
                }
            }
        }
    }

    return br.ok();
}

bool parseProgramConfigElement(BitReader& br) noexcept {
    br.skipBits(4 + 2 + 4); // tag, object_type, sf_index
    uint32_t numFront = br.readBits(4);
    uint32_t numSide = br.readBits(4);
    uint32_t numBack = br.readBits(4);
    uint32_t numLfe = br.readBits(2);
    uint32_t numAssocData = br.readBits(3);
    uint32_t numValidCc = br.readBits(4);
    if (br.readBit()) br.skipBits(4); // mono_mixdown
    if (br.readBit()) br.skipBits(4); // stereo_mixdown
    if (br.readBit()) br.skipBits(3); // matrix_mixdown
    br.skipBits((numFront + numSide + numBack) * 5u);
    br.skipBits(numLfe * 4u);
    br.skipBits(numAssocData * 4u);
    br.skipBits(numValidCc * 5u);
    br.byteAlign();
    uint32_t commentBytes = br.readBits(8);
    br.skipBits(commentBytes * 8u);
    return br.ok();
}

} // namespace

AacConfig parseAacAudioSpecificConfig(const uint8_t* data, size_t len) noexcept {
    AacConfig cfg{};
    if (!data || len < 2) return cfg;

    BitReader br(data, len);
    uint32_t aot = br.readBits(5);
    if (aot == 31) aot = 32 + br.readBits(6);
    uint32_t srIdx = br.readBits(4);
    uint32_t sr = 0;
    if (srIdx == 15) {
        sr = br.readBits(24);
        srIdx = mapSampleRateToIndex(sr);
    } else if (srIdx < 12) {
        sr = aac_iso::kSampleRates[srIdx];
    } else {
        return cfg;
    }
    uint32_t chCfg = br.readBits(4);
    uint32_t frameLenFlag = 0;
    if (br.bitsLeft() >= 1) {
        frameLenFlag = br.readBit();
    }
    if (!br.ok()) return cfg;

    cfg.audioObjectType = static_cast<uint8_t>(aot);
    cfg.sampleRateIndex = static_cast<uint8_t>(srIdx);
    cfg.sampleRate = sr;
    cfg.channelConfig = static_cast<uint8_t>(chCfg);
    cfg.frameLengthFlag = static_cast<uint8_t>(frameLenFlag);
    // Support AAC-LC (2) and HE-AAC v1/v2 (5, 29) whose base frame is AAC-LC.
    cfg.valid = (aot == 2 || aot == 5 || aot == 29) && (srIdx < 12) && (frameLenFlag == 0);
    return cfg;
}

bool parseAacRawDataBlock(const AacConfig& cfg,
                          const uint8_t* data,
                          size_t maxLen,
                          size_t& outPacketBytes,
                          uint8_t* outDecodedChannels) {
    outPacketBytes = 0;
    if (!cfg.valid || !data || maxLen < 2) return false;

    const auto& bank = getHuffBank();
    // Bound single AAC packet scan to 8192 bytes (max AAC-LC 8ch frame is < 6144 B).
    const size_t scanLimit = maxLen < 8192u ? maxLen : 8192u;
    BitReader br(data, scanLimit);

    uint8_t decodedChannels = 0;
    uint32_t elements = 0;
    bool sawEnd = false;

    while (!br.eof() && elements < 32u) {
        uint32_t idSynEle = br.readBits(3);
        if (!br.ok()) return false;
        ++elements;

        switch (idSynEle) {
            case 0: { // ID_SCE
                br.skipBits(4); // element_instance_tag
                if (!parseIndividualChannelStream(br, cfg, bank, false, nullptr)) return false;
                decodedChannels += 1;
                break;
            }
            case 1: { // ID_CPE
                br.skipBits(4); // element_instance_tag
                uint32_t commonWindow = br.readBit();
                if (!br.ok()) return false;
                IcsInfo sharedIcs{};
                if (commonWindow) {
                    if (!parseIcsInfo(br, cfg, sharedIcs)) return false;
                    uint32_t msMaskPresent = br.readBits(2);
                    if (!br.ok() || msMaskPresent == 3) return false;
                    if (msMaskPresent == 1) {
                        br.skipBits(static_cast<size_t>(sharedIcs.numWindowGroups) * sharedIcs.maxSfb);
                        if (!br.ok()) return false;
                    }
                }
                if (!parseIndividualChannelStream(br, cfg, bank, commonWindow != 0, commonWindow ? &sharedIcs : nullptr)) {
                    return false;
                }
                if (!parseIndividualChannelStream(br, cfg, bank, commonWindow != 0, commonWindow ? &sharedIcs : nullptr)) {
                    return false;
                }
                decodedChannels += 2;
                break;
            }
            case 3: { // ID_LFE
                br.skipBits(4);
                if (!parseIndividualChannelStream(br, cfg, bank, false, nullptr)) return false;
                decodedChannels += 1;
                break;
            }
            case 4: { // ID_DSE
                br.skipBits(4);
                uint32_t alignFlag = br.readBit();
                uint32_t cnt = br.readBits(8);
                if (cnt == 255) cnt += br.readBits(8);
                if (!br.ok()) return false;
                if (alignFlag) br.byteAlign();
                br.skipBits(static_cast<size_t>(cnt) * 8u);
                if (!br.ok()) return false;
                break;
            }
            case 5: { // ID_PCE
                if (!parseProgramConfigElement(br)) return false;
                break;
            }
            case 6: { // ID_FIL
                uint32_t cnt = br.readBits(4);
                if (cnt == 15) cnt = (cnt + br.readBits(8)) - 1u;
                if (!br.ok()) return false;
                br.skipBits(static_cast<size_t>(cnt) * 8u);
                if (!br.ok()) return false;
                break;
            }
            case 7: { // ID_END
                br.byteAlign();
                sawEnd = true;
                break;
            }
            default:
                // ID_CCE (2) not supported in standard AAC-LC streams
                return false;
        }
        if (sawEnd) break;
    }

    if (!sawEnd || !br.ok()) return false;
    const uint8_t expected = expectedChannelsFromConfig(cfg.channelConfig);
    if (expected != 0 && decodedChannels != expected) return false;
    if (decodedChannels == 0) return false;

    const size_t bytesUsed = br.bitPos() >> 3;
    if (bytesUsed < 2 || bytesUsed > maxLen) return false;

    outPacketBytes = bytesUsed;
    if (outDecodedChannels) *outDecodedChannels = decodedChannels;
    return true;
}

} // namespace dr
