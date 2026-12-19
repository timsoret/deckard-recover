#include "bmff.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace dr {

bool readBoxHeader(const uint8_t* data, uint64_t dataLen, uint64_t pos, uint64_t parentEnd, BoxHeader& out) noexcept {
    out = BoxHeader{};
    const uint64_t limit = std::min(parentEnd, dataLen);
    if (!data || pos > limit || (limit - pos) < 8) return false;
    const uint64_t avail = limit - pos;
    uint32_t sz32 = readBE32(data + pos);
    uint32_t typ = readBE32(data + pos + 4);
    out.offset = pos;
    out.type = typ;
    if (sz32 == 1) {
        if (avail < 16) return false;
        uint64_t sz64 = readBE64(data + pos + 8);
        out.headerSize = 16;
        if (sz64 < 16) return false;
        if (sz64 > avail) {
            out.truncated = true;
            out.size = avail;
        } else {
            out.size = sz64;
        }
    } else if (sz32 == 0) {
        out.headerSize = 8;
        out.size = avail;
        out.sizeZeroToEof = true;
    } else {
        if (sz32 < 8) return false;
        out.headerSize = 8;
        if (static_cast<uint64_t>(sz32) > avail) {
            out.truncated = true;
            out.size = avail;
        } else {
            out.size = sz32;
        }
    }
    return true;
}

std::vector<BoxHeader> listChildBoxes(const uint8_t* data, uint64_t dataLen, uint64_t start, uint64_t end) {
    constexpr size_t kMaxChildBoxes = 65536u;
    std::vector<BoxHeader> boxes;
    uint64_t pos = start;
    uint64_t limit = std::min(end, dataLen);
    while (pos <= limit && (limit - pos) >= 8 && boxes.size() < kMaxChildBoxes) {
        BoxHeader bh;
        if (!readBoxHeader(data, dataLen, pos, limit, bh)) break;
        boxes.push_back(bh);
        if (bh.size < bh.headerSize || bh.size > (limit - pos)) break;
        pos += bh.size;
        if (bh.sizeZeroToEof) break;
    }
    return boxes;
}

namespace {

void skipH264ScalingList(BitReader& br, int sizeOfScalingList) noexcept {
    int lastScale = 8;
    int nextScale = 8;
    for (int j = 0; j < sizeOfScalingList; ++j) {
        if (nextScale != 0) {
            int deltaScale = br.readSE();
            nextScale = static_cast<int>((static_cast<int64_t>(lastScale) + deltaScale + 256) & 255);
        }
        lastScale = (nextScale == 0) ? lastScale : nextScale;
    }
}

void skipHevcProfileTierLevel(BitReader& br, bool profilePresent, uint32_t maxSubLayersMinus1) noexcept {
    if (profilePresent) {
        br.skipBits(2 + 1 + 5 + 32 + 1 + 1 + 1 + 1 + 43 + 1); // 88 bits
    }
    br.skipBits(8); // general_level_idc
    uint8_t subLayerProfilePresent[8] = {};
    uint8_t subLayerLevelPresent[8] = {};
    for (uint32_t i = 0; i < maxSubLayersMinus1 && i < 8; ++i) {
        subLayerProfilePresent[i] = static_cast<uint8_t>(br.readBit());
        subLayerLevelPresent[i] = static_cast<uint8_t>(br.readBit());
    }
    if (maxSubLayersMinus1 > 0) {
        for (uint32_t i = maxSubLayersMinus1; i < 8; ++i) {
            br.skipBits(2);
        }
    }
    for (uint32_t i = 0; i < maxSubLayersMinus1 && i < 8; ++i) {
        if (subLayerProfilePresent[i]) br.skipBits(88);
        if (subLayerLevelPresent[i]) br.skipBits(8);
    }
}

bool isPcmFourCC(uint32_t fcc, uint32_t& defaultBits) noexcept {
    switch (fcc) {
        case makeFourCC('t','w','o','s'):
        case makeFourCC('s','o','w','t'):
            defaultBits = 16;
            return true;
        case makeFourCC('r','a','w',' '):
            defaultBits = 8;
            return true;
        case makeFourCC('i','n','2','4'):
            defaultBits = 24;
            return true;
        case makeFourCC('i','n','3','2'):
        case makeFourCC('f','l','3','2'):
            defaultBits = 32;
            return true;
        case makeFourCC('f','l','6','4'):
            defaultBits = 64;
            return true;
        case makeFourCC('l','p','c','m'):
            defaultBits = 16;
            return true;
        default:
            return false;
    }
}

// Parse MPEG-4 Descriptor length (variable-length 7-bit encoding in esds).
bool readMp4DescrLength(const uint8_t* data, size_t len, size_t& pos, uint32_t& outLen) noexcept {
    uint32_t val = 0;
    for (int i = 0; i < 4; ++i) {
        if (pos >= len) return false;
        uint8_t b = data[pos++];
        val = (val << 7) | (b & 0x7Fu);
        if ((b & 0x80u) == 0) {
            outLen = val;
            return true;
        }
    }
    outLen = val;
    return true;
}

void parseEsdsPayload(const uint8_t* payload, size_t len, RefTrackModel& track) noexcept {
    if (len < 6) return;
    // Skip FullBox version(1) + flags(3)
    size_t pos = 4;
    while (pos < len) {
        uint8_t tag = payload[pos++];
        uint32_t dlen = 0;
        if (!readMp4DescrLength(payload, len, pos, dlen)) break;
        if (dlen > len - pos) dlen = static_cast<uint32_t>(len - pos);

        if (tag == 0x03) { // ES_DescrTag
            if (dlen < 3 || (len - pos) < 3) break;
            uint8_t flags = payload[pos + 2];
            pos += 3;
            if (flags & 0x80) {
                if ((len - pos) < 2) break;
                pos += 2; // streamDependenceFlag
            }
            if (flags & 0x40) {
                if (pos >= len) break;
                size_t urlLen = static_cast<size_t>(payload[pos]) + 1u;
                if (urlLen > (len - pos)) break;
                pos += urlLen;
            }
            if (flags & 0x20) {
                if ((len - pos) < 2) break;
                pos += 2; // OCRstreamFlag
            }
            // Continue into nested descriptors
        } else if (tag == 0x04) { // DecoderConfigDescrTag
            if (dlen < 13 || (len - pos) < 13) break;
            track.esdsObjectType = payload[pos];
            pos += 13; // objectType(1) + streamType(1) + bufSize(3) + maxBitrate(4) + avgBitrate(4)
            // Continue into DecoderSpecificInfo
        } else if (tag == 0x05) { // DecSpecificInfoTag
            if (dlen >= 2 && track.esdsObjectType == 0x40) {
                track.aacConfig = parseAacAudioSpecificConfig(payload + pos, dlen);
                if (track.aacConfig.valid) {
                    if (track.sampleRate == 0) track.sampleRate = track.aacConfig.sampleRate;
                    if (track.channels == 0 && track.aacConfig.channelConfig > 0) {
                        static constexpr uint8_t kChMap[8] = {0, 1, 2, 3, 4, 5, 6, 8};
                        if (track.aacConfig.channelConfig < 8) {
                            track.channels = kChMap[track.aacConfig.channelConfig];
                        }
                    }
                }
            }
            pos += dlen;
        } else {
            pos += dlen;
        }
    }
}

void parseAvcC(const uint8_t* payload, size_t len, RefTrackModel& track) {
    if (len < 7) return;
    track.nalLengthSize = static_cast<uint8_t>((payload[4] & 0x03u) + 1u);
    uint8_t numSps = payload[5] & 0x1Fu;
    size_t pos = 6;
    for (uint8_t i = 0; i < numSps && (len - pos) >= 2; ++i) {
        uint16_t spsLen = readBE16(payload + pos);
        pos += 2;
        if (spsLen > (len - pos)) return;
        H264SpsInfo sps;
        if (parseH264SpsRbsp(payload + pos, spsLen, sps)) {
            track.h264Sps[sps.spsId] = sps;
        }
        pos += spsLen;
    }
    if (pos >= len) return;
    uint8_t numPps = payload[pos++];
    for (uint8_t i = 0; i < numPps && (len - pos) >= 2; ++i) {
        uint16_t ppsLen = readBE16(payload + pos);
        pos += 2;
        if (ppsLen > (len - pos)) return;
        H264PpsInfo pps;
        if (parseH264PpsRbsp(payload + pos, ppsLen, pps)) {
            track.h264Pps[pps.ppsId] = pps;
        }
        pos += ppsLen;
    }
}

void parseHvcC(const uint8_t* payload, size_t len, RefTrackModel& track) {
    if (len < 23) return;
    track.nalLengthSize = static_cast<uint8_t>((payload[21] & 0x03u) + 1u);
    uint8_t numArrays = payload[22];
    size_t pos = 23;
    for (uint8_t a = 0; a < numArrays && (len - pos) >= 3; ++a) {
        uint8_t nalType = payload[pos] & 0x3Fu;
        uint16_t numNalus = readBE16(payload + pos + 1);
        pos += 3;
        for (uint16_t n = 0; n < numNalus && (len - pos) >= 2; ++n) {
            uint16_t naluLen = readBE16(payload + pos);
            pos += 2;
            if (naluLen > (len - pos)) return;
            if (nalType == 33) { // SPS
                HevcSpsInfo sps;
                if (parseHevcSpsRbsp(payload + pos, naluLen, sps)) {
                    track.hevcSps[sps.spsId] = sps;
                }
            } else if (nalType == 34) { // PPS
                HevcPpsInfo pps;
                if (parseHevcPpsRbsp(payload + pos, naluLen, pps)) {
                    track.hevcPps[pps.ppsId] = pps;
                }
            }
            pos += naluLen;
        }
    }
}

void parseAv1C(const uint8_t* payload, size_t len, RefTrackModel& track) {
    if (len < 4) return;
    // Config OBUs start at byte 4
    size_t pos = 4;
    while (pos < len) {
        uint8_t hdr = payload[pos++];
        if (hdr & 0x80u) break;
        uint8_t obuType = (hdr >> 3) & 0x0Fu;
        bool hasExt = (hdr & 0x04u) != 0;
        bool hasSize = (hdr & 0x02u) != 0;
        if (hasExt) {
            if (pos >= len) break;
            ++pos;
        }
        uint64_t obuSize = len - pos;
        if (hasSize) {
            size_t lebBytes = 0;
            if (!readLeb128(payload + pos, len - pos, obuSize, lebBytes)) break;
            pos += lebBytes;
        }
        if (obuSize > (len - pos)) break;
        if (obuType == 1) { // OBU_SEQUENCE_HEADER
            parseAv1SeqHeaderObu(payload + pos, static_cast<size_t>(obuSize), track.av1Seq);
        }
        pos += static_cast<size_t>(obuSize);
    }
}

void parseStsdCodecConfig(const uint8_t* stsdData, uint64_t stsdSize, RefTrackModel& track) {
    // stsd FullBox: 8-byte header + 4-byte version/flags + 4-byte entry_count = 16 bytes
    if (stsdSize < 24) return;
    BoxHeader entry;
    if (!readBoxHeader(stsdData, stsdSize, 16, stsdSize, entry)) return;
    track.codecFourcc = entry.type;

    const uint8_t* ep = stsdData + entry.payloadOffset();
    const uint64_t epLen = entry.payloadSize();

    uint32_t defaultPcmBits = 0;
    if (isPcmFourCC(track.codecFourcc, defaultPcmBits)) {
        track.isPcm = true;
        track.bitsPerSample = defaultPcmBits;
    }

    if (track.handlerType == makeFourCC('v','i','d','e')) {
        track.isVideo = true;
        // VisualSampleEntry payload: 78 bytes before child boxes (6 reserved + 2 idx + 16 + 2 w + 2 h + 4 + 4 + 4 + 2 + 32 + 2 + 2)
        if (epLen >= 28) {
            uint16_t w = readBE16(ep + 24);
            uint16_t h = readBE16(ep + 26);
            if (w > 0 && h > 0) {
                track.width = w;
                track.height = h;
            }
        }
        if (epLen > 78) {
            auto children = listChildBoxes(stsdData, stsdSize, entry.payloadOffset() + 78, entry.endOffset());
            for (const auto& ch : children) {
                if (ch.type == makeFourCC('a','v','c','C')) {
                    parseAvcC(stsdData + ch.payloadOffset(), static_cast<size_t>(ch.payloadSize()), track);
                } else if (ch.type == makeFourCC('h','v','c','C')) {
                    parseHvcC(stsdData + ch.payloadOffset(), static_cast<size_t>(ch.payloadSize()), track);
                } else if (ch.type == makeFourCC('a','v','1','C')) {
                    parseAv1C(stsdData + ch.payloadOffset(), static_cast<size_t>(ch.payloadSize()), track);
                }
            }
        }
    } else if (track.handlerType == makeFourCC('s','o','u','n')) {
        track.isAudio = true;
        // AudioSampleEntry payload:
        // offset 8: version (uint16 BE)
        // offset 16: channelCount (uint16 BE)
        // offset 18: sampleSize (uint16 BE)
        // offset 24: sampleRate (uint32 BE 16.16 fixed point)
        // Child boxes start at: v0 -> +28, v1 -> +44 (+16 QT v1), v2 -> +64 (+36 QT v2)
        uint64_t childStart = 28;
        if (epLen >= 28) {
            uint16_t ver = readBE16(ep + 8);
            uint16_t ch = readBE16(ep + 16);
            uint16_t bps = readBE16(ep + 18);
            uint32_t srFixed = readBE32(ep + 24);
            if (ch > 0) track.channels = ch;
            if (bps > 0 && track.bitsPerSample == 0) track.bitsPerSample = bps;
            if (srFixed > 0) track.sampleRate = srFixed >> 16;

            if (ver == 1 && epLen >= 44) {
                childStart = 44;
                uint32_t bytesPerFrame = readBE32(ep + 36);
                if (track.isPcm && bytesPerFrame > 0 && bytesPerFrame <= 64) {
                    track.pcmBytesPerSample = bytesPerFrame;
                }
            } else if (ver == 2 && epLen >= 64) {
                childStart = 64;
                uint64_t srDoubleBits = readBE64(ep + 32);
                double srD = 0.0;
                std::memcpy(&srD, &srDoubleBits, sizeof(double));
                if (srD >= 4000.0 && srD <= 384000.0) {
                    track.sampleRate = static_cast<uint32_t>(std::llround(srD));
                }
                uint32_t ch2 = readBE32(ep + 40);
                uint32_t bps2 = readBE32(ep + 48);
                uint32_t bpf2 = readBE32(ep + 56);
                if (ch2 > 0 && ch2 <= 32) track.channels = ch2;
                if (bps2 > 0 && bps2 <= 64) track.bitsPerSample = bps2;
                if (track.isPcm && bpf2 > 0 && bpf2 <= 64) track.pcmBytesPerSample = bpf2;
            }
        }

        if (track.isPcm && track.pcmBytesPerSample == 0 && track.channels > 0 && track.bitsPerSample > 0) {
            track.pcmBytesPerSample = track.channels * (track.bitsPerSample / 8u);
        }

        if (epLen > childStart) {
            auto children = listChildBoxes(stsdData, stsdSize, entry.payloadOffset() + childStart, entry.endOffset());
            for (const auto& ch : children) {
                if (ch.type == makeFourCC('e','s','d','s')) {
                    parseEsdsPayload(stsdData + ch.payloadOffset(), static_cast<size_t>(ch.payloadSize()), track);
                } else if (ch.type == makeFourCC('w','a','v','e')) {
                    // QuickTime wraps esds inside a `wave` box
                    auto waveChildren = listChildBoxes(stsdData, stsdSize, ch.payloadOffset(), ch.endOffset());
                    for (const auto& wch : waveChildren) {
                        if (wch.type == makeFourCC('e','s','d','s')) {
                            parseEsdsPayload(stsdData + wch.payloadOffset(), static_cast<size_t>(wch.payloadSize()), track);
                        }
                    }
                } else if (ch.type == makeFourCC('d','O','p','s')) {
                    const uint8_t* dp = stsdData + ch.payloadOffset();
                    size_t dpLen = static_cast<size_t>(ch.payloadSize());
                    if (dpLen >= 11) {
                        track.opusChannels = dp[1];
                        track.opusPreSkip = readBE16(dp + 2);
                        uint32_t inSr = readBE32(dp + 4);
                        if (track.channels == 0) track.channels = track.opusChannels;
                        if (track.sampleRate == 0) track.sampleRate = inSr ? inSr : 48000;
                    }
                }
            }
        }
    } else {
        track.isData = true;
    }
}

void buildDataTrackFingerprint(const uint8_t* fileData,
                               uint64_t fileSize,
                               const std::vector<uint64_t>& sampleOffsets,
                               const std::vector<uint32_t>& sampleSizes,
                               RefTrackModel& track) noexcept {
    if (sampleOffsets.empty() || sampleSizes.empty()) return;
    uint32_t firstSize = sampleSizes[0];
    if (firstSize < 8 || firstSize > 65536) return;

    // Special-case Sony XAVC RTMD (fixed-size packet with 16-bit header len + SMPTE 298M KLV UL 06 0E 2B 34)
    // so recovery works even when the reference file was recorded on a different day/timecode!
    if (track.codecFourcc == makeFourCC('r','t','m','d') && firstSize >= 36 &&
        sampleOffsets[0] <= fileSize && (fileSize - sampleOffsets[0]) >= 36u) {
        const uint64_t availAtFirst = fileSize - sampleOffsets[0];
        const uint8_t* p = fileData + sampleOffsets[0];
        uint16_t hdrLen = readBE16(p);
        const uint32_t needBytes = static_cast<uint32_t>(hdrLen) + 4u;
        if (hdrLen >= 16u && needBytes <= 64u && needBytes <= firstSize &&
            static_cast<uint64_t>(needBytes) <= availAtFirst &&
            p[hdrLen] == 0x06 && p[hdrLen + 1] == 0x0E && p[hdrLen + 2] == 0x2B && p[hdrLen + 3] == 0x34) {
            track.dataFingerprint.fixedSize = firstSize;
            track.dataFingerprint.checkLen = needBytes;
            std::memset(track.dataFingerprint.pattern, 0, sizeof(track.dataFingerprint.pattern));
            std::memset(track.dataFingerprint.mask, 0, sizeof(track.dataFingerprint.mask));
            // Header length (bytes 0..1), version (2..3), and SMPTE KLV UL (hdrLen..hdrLen+3)
            for (int b = 0; b < 4; ++b) {
                track.dataFingerprint.pattern[b] = p[b];
                track.dataFingerprint.mask[b] = 0xFF;
            }
            for (int b = 0; b < 4; ++b) {
                track.dataFingerprint.pattern[hdrLen + b] = p[hdrLen + b];
                track.dataFingerprint.mask[hdrLen + b] = 0xFF;
            }
            track.dataFingerprint.constantBytes = 8;
            track.dataFingerprint.valid = true;
            return;
        }
    }

    // Check if fixed size
    bool fixed = (track.constantSampleSize > 0);
    if (!fixed) {
        fixed = true;
        for (size_t i = 1; i < std::min<size_t>(sampleSizes.size(), 16); ++i) {
            if (sampleSizes[i] != firstSize) { fixed = false; break; }
        }
    }
    if (!fixed) return;

    uint32_t checkLen = std::min<uint32_t>(firstSize, 64u);
    uint8_t pat[64] = {};
    uint8_t mask[64];
    std::memset(mask, 0xFF, checkLen);

    size_t sampled = 0;
    for (size_t i = 0; i < sampleOffsets.size() && sampled < 32; ++i) {
        uint64_t off = sampleOffsets[i];
        if (off > fileSize || checkLen > (fileSize - off)) continue;
        if (sampled == 0) {
            std::memcpy(pat, fileData + off, checkLen);
        } else {
            for (uint32_t b = 0; b < checkLen; ++b) {
                if (fileData[off + b] != pat[b]) {
                    mask[b] = 0;
                }
            }
        }
        ++sampled;
    }

    if (sampled == 0) return;
    uint32_t constCount = 0;
    uint32_t nonZeroConst = 0;
    for (uint32_t b = 0; b < checkLen; ++b) {
        if (mask[b] == 0xFF) {
            ++constCount;
            if (pat[b] != 0) ++nonZeroConst;
        }
    }
    // Require at least 4 invariant bytes (with >= 2 non-zero) to avoid accidental matches
    if (constCount >= 4 && nonZeroConst >= 2) {
        track.dataFingerprint.fixedSize = firstSize;
        track.dataFingerprint.checkLen = checkLen;
        std::memcpy(track.dataFingerprint.pattern, pat, checkLen);
        std::memcpy(track.dataFingerprint.mask, mask, checkLen);
        track.dataFingerprint.constantBytes = constCount;
        track.dataFingerprint.valid = true;
    }
}

} // namespace

bool parseH264SpsRbsp(const uint8_t* nalBytes, size_t len, H264SpsInfo& out) noexcept {
    out = H264SpsInfo{};
    if (!nalBytes || len < 4) return false;
    if ((nalBytes[0] & 0x1Fu) != 7) return false;

    uint8_t rbsp[256];
    size_t rbspLen = unescapeEbsp(nalBytes + 1, len - 1, rbsp, sizeof(rbsp));
    if (rbspLen < 3) return false;

    BitReader br(rbsp, rbspLen);
    out.profileIdc = br.readBits(8);
    br.skipBits(8); // constraint flags
    br.skipBits(8); // level_idc
    out.spsId = br.readUE();
    if (!br.ok() || out.spsId >= 32) return false;

    out.chromaFormatIdc = 1;
    out.separateColourPlaneFlag = false;
    if (out.profileIdc == 100 || out.profileIdc == 110 || out.profileIdc == 122 ||
        out.profileIdc == 244 || out.profileIdc == 44 || out.profileIdc == 83 ||
        out.profileIdc == 86 || out.profileIdc == 118 || out.profileIdc == 128 ||
        out.profileIdc == 138 || out.profileIdc == 139 || out.profileIdc == 134) {
        out.chromaFormatIdc = br.readUE();
        if (out.chromaFormatIdc == 3) {
            out.separateColourPlaneFlag = (br.readBit() != 0);
        }
        br.readUE(); // bit_depth_luma_minus8
        br.readUE(); // bit_depth_chroma_minus8
        br.skipBits(1); // qpprime_y_zero_transform_bypass_flag
        if (br.readBit()) { // seq_scaling_matrix_present_flag
            int count = (out.chromaFormatIdc != 3) ? 8 : 12;
            for (int i = 0; i < count; ++i) {
                if (br.readBit()) {
                    skipH264ScalingList(br, i < 6 ? 16 : 64);
                }
            }
        }
    }

    out.log2MaxFrameNumMinus4 = br.readUE();
    out.picOrderCntType = br.readUE();
    if (!br.ok() || out.log2MaxFrameNumMinus4 > 12 || out.picOrderCntType > 2) return false;

    if (out.picOrderCntType == 0) {
        out.log2MaxPicOrderCntLsbMinus4 = br.readUE();
        if (out.log2MaxPicOrderCntLsbMinus4 > 12) return false;
    } else if (out.picOrderCntType == 1) {
        out.deltaPicOrderAlwaysZeroFlag = (br.readBit() != 0);
        br.readSE(); // offset_for_non_ref_pic
        br.readSE(); // offset_for_top_to_bottom_field
        uint32_t numRefInCycle = br.readUE();
        if (numRefInCycle > 256) return false;
        for (uint32_t i = 0; i < numRefInCycle; ++i) {
            br.readSE();
        }
    }

    br.readUE(); // max_num_ref_frames
    br.skipBits(1); // gaps_in_frame_num_value_allowed_flag
    uint32_t picWidthMbsMinus1 = br.readUE();
    uint32_t picHeightMapUnitsMinus1 = br.readUE();
    out.frameMbsOnlyFlag = (br.readBit() != 0);
    if (!br.ok() || picWidthMbsMinus1 >= 2048u || picHeightMapUnitsMinus1 >= 2048u) return false;

    out.width = (picWidthMbsMinus1 + 1u) * 16u;
    out.height = (2u - (out.frameMbsOnlyFlag ? 1u : 0u)) * (picHeightMapUnitsMinus1 + 1u) * 16u;
    out.valid = true;
    return true;
}

bool parseH264PpsRbsp(const uint8_t* nalBytes, size_t len, H264PpsInfo& out) noexcept {
    out = H264PpsInfo{};
    if (!nalBytes || len < 2) return false;
    if ((nalBytes[0] & 0x1Fu) != 8) return false;

    uint8_t rbsp[64];
    size_t rbspLen = unescapeEbsp(nalBytes + 1, len - 1, rbsp, sizeof(rbsp));
    if (rbspLen < 1) return false;

    BitReader br(rbsp, rbspLen);
    out.ppsId = br.readUE();
    out.spsId = br.readUE();
    br.skipBits(1); // entropy_coding_mode_flag
    out.bottomFieldPicOrderInFramePresentFlag = (br.readBit() != 0);
    if (!br.ok() || out.ppsId >= 256 || out.spsId >= 32) return false;

    uint32_t numSliceGroupsMinus1 = br.readUE();
    if (numSliceGroupsMinus1 == 0) {
        br.readUE(); // num_ref_idx_l0_default_active_minus1
        br.readUE(); // num_ref_idx_l1_default_active_minus1
        br.skipBits(1 + 2); // weighted_pred_flag + weighted_bipred_idc
        br.readSE(); // pic_init_qp_minus26
        br.readSE(); // pic_init_qs_minus26
        br.readSE(); // chroma_qp_index_offset
        br.skipBits(2); // deblocking + constrained_intra
        out.redundantPicCntPresentFlag = (br.readBit() != 0);
    }
    out.valid = br.ok();
    return out.valid;
}

bool parseHevcSpsRbsp(const uint8_t* nalBytes, size_t len, HevcSpsInfo& out) noexcept {
    out = HevcSpsInfo{};
    if (!nalBytes || len < 4) return false;
    uint8_t nalType = (nalBytes[0] >> 1) & 0x3Fu;
    if (nalType != 33) return false;

    uint8_t rbsp[256];
    size_t rbspLen = unescapeEbsp(nalBytes + 2, len - 2, rbsp, sizeof(rbsp));
    if (rbspLen < 12) return false;

    BitReader br(rbsp, rbspLen);
    br.skipBits(4); // sps_video_parameter_set_id
    uint32_t maxSubLayersMinus1 = br.readBits(3);
    br.skipBits(1); // sps_temporal_id_nesting_flag
    skipHevcProfileTierLevel(br, true, maxSubLayersMinus1);
    out.spsId = br.readUE();
    out.chromaFormatIdc = br.readUE();
    if (!br.ok() || out.spsId >= 16 || out.chromaFormatIdc > 3) return false;
    if (out.chromaFormatIdc == 3) {
        out.separateColourPlaneFlag = (br.readBit() != 0);
    }
    out.width = br.readUE();
    out.height = br.readUE();
    if (br.readBit()) { // conformance_window_flag
        br.readUE(); br.readUE(); br.readUE(); br.readUE();
    }
    out.bitDepthLuma = br.readUE() + 8u;
    br.readUE(); // bit_depth_chroma_minus8
    out.log2MaxPicOrderCntLsbMinus4 = br.readUE();
    if (!br.ok() || out.log2MaxPicOrderCntLsbMinus4 > 12) return false;
    out.valid = true;
    return true;
}

bool parseHevcPpsRbsp(const uint8_t* nalBytes, size_t len, HevcPpsInfo& out) noexcept {
    out = HevcPpsInfo{};
    if (!nalBytes || len < 3) return false;
    uint8_t nalType = (nalBytes[0] >> 1) & 0x3Fu;
    if (nalType != 34) return false;

    uint8_t rbsp[64];
    size_t rbspLen = unescapeEbsp(nalBytes + 2, len - 2, rbsp, sizeof(rbsp));
    if (rbspLen < 2) return false;

    BitReader br(rbsp, rbspLen);
    out.ppsId = br.readUE();
    out.spsId = br.readUE();
    out.dependentSliceSegmentsEnabledFlag = (br.readBit() != 0);
    out.outputFlagPresentFlag = (br.readBit() != 0);
    out.numExtraSliceHeaderBits = br.readBits(3);
    if (!br.ok() || out.ppsId >= 64 || out.spsId >= 16) return false;
    out.valid = true;
    return true;
}

bool parseAv1SeqHeaderObu(const uint8_t* payload, size_t len, Av1SeqInfo& out) noexcept {
    out = Av1SeqInfo{};
    if (!payload || len < 4) return false;
    BitReader br(payload, len);
    out.seqProfile = static_cast<uint8_t>(br.readBits(3));
    br.skipBits(1); // still_picture
    out.reducedStillPictureHeader = (br.readBit() != 0);
    if (!br.ok()) return false;

    if (out.reducedStillPictureHeader) {
        out.valid = true;
        return true;
    }

    bool timingInfoPresent = (br.readBit() != 0);
    bool decoderModelInfoPresent = false;
    uint32_t bufferDelayLengthMinus1 = 0;
    if (timingInfoPresent) {
        br.skipBits(32 + 32); // num_units_in_display_tick + time_scale
        if (br.readBit()) { // equal_picture_interval
            // uvlc()
            uint32_t leadingZeros = 0;
            while (leadingZeros < 32 && br.readBit() == 0) ++leadingZeros;
            if (leadingZeros < 32) br.skipBits(leadingZeros);
        }
        decoderModelInfoPresent = (br.readBit() != 0);
        if (decoderModelInfoPresent) {
            bufferDelayLengthMinus1 = br.readBits(5);
            br.skipBits(32 + 5 + 5);
        }
    }
    bool initialDisplayDelayPresent = (br.readBit() != 0);
    uint32_t opCntMinus1 = br.readBits(5);
    for (uint32_t i = 0; i <= opCntMinus1; ++i) {
        br.skipBits(12); // operating_point_idc
        uint32_t seqLevelIdx = br.readBits(5);
        if (seqLevelIdx > 7) br.skipBits(1); // seq_tier
        if (decoderModelInfoPresent) {
            if (br.readBit()) {
                br.skipBits((bufferDelayLengthMinus1 + 1) * 2 + 1);
            }
        }
        if (initialDisplayDelayPresent) {
            if (br.readBit()) br.skipBits(4);
        }
    }
    uint32_t frameWidthBitsMinus1 = br.readBits(4);
    uint32_t frameHeightBitsMinus1 = br.readBits(4);
    br.skipBits((frameWidthBitsMinus1 + 1) + (frameHeightBitsMinus1 + 1));
    out.frameIdNumbersPresentFlag = (br.readBit() != 0);
    if (out.frameIdNumbersPresentFlag) {
        br.skipBits(4 + 3);
    }
    br.skipBits(7); // use_128x128..enable_dual_filter
    out.enableOrderHint = (br.readBit() != 0);
    if (out.enableOrderHint) br.skipBits(2);
    if (!br.readBit()) br.skipBits(1); // seq_choose_screen_content_tools
    if (!br.readBit()) br.skipBits(1); // seq_choose_integer_mv
    if (out.enableOrderHint) {
        out.orderHintBitsMinus1 = static_cast<uint8_t>(br.readBits(3));
    }
    if (!br.ok()) return false;
    out.valid = true;
    return true;
}

bool parseReferenceContainer(const uint8_t* data, uint64_t size, RefContainerModel& out, std::string* err) {
    constexpr uint64_t kMaxMoovBytes = 128ULL * 1024ULL * 1024ULL;
    constexpr uint64_t kMaxMetaBoxBytes = 16ULL * 1024ULL * 1024ULL;
    constexpr uint64_t kMaxHeaderBoxBytes = 1ULL * 1024ULL * 1024ULL;
    constexpr size_t kMaxTracks = 64u;
    constexpr size_t kMaxCompatBrands = 256u;

    out = RefContainerModel{};
    if (!data || size < 16) {
        if (err) *err = "Reference file is empty or too small";
        return false;
    }

    auto topBoxes = listChildBoxes(data, size, 0, size);
    bool foundMoov = false;

    for (const auto& box : topBoxes) {
        if (box.type == makeFourCC('f','t','y','p') && !box.truncated) {
            if (box.size > kMaxMetaBoxBytes) continue;
            out.rawFtyp.assign(data + box.offset, data + box.endOffset());
            if (box.payloadSize() >= 4) {
                out.majorBrand = readBE32(data + box.payloadOffset());
            }
            for (uint64_t off = box.payloadOffset() + 8;
                 off <= box.endOffset() && (box.endOffset() - off) >= 4 && out.compatBrands.size() < kMaxCompatBrands;
                 off += 4) {
                out.compatBrands.push_back(readBE32(data + off));
            }
        } else if (box.type == makeFourCC('m','o','o','v')) {
            if (box.truncated) {
                if (err) *err = "Reference file moov box is truncated";
                return false;
            }
            if (box.size > kMaxMoovBytes) {
                if (err) *err = "Reference file moov box exceeds maximum safe size (128 MiB)";
                return false;
            }
            foundMoov = true;
            auto moovChildren = listChildBoxes(data, size, box.payloadOffset(), box.endOffset());
            for (const auto& mc : moovChildren) {
                if (mc.type == makeFourCC('m','v','h','d')) {
                    if (mc.size <= kMaxHeaderBoxBytes) {
                        out.rawMvhd.assign(data + mc.offset, data + mc.endOffset());
                    }
                    const uint8_t* mp = data + mc.payloadOffset();
                    uint64_t mLen = mc.payloadSize();
                    if (mLen >= 20) {
                        uint8_t ver = mp[0];
                        if (ver == 0 && mLen >= 100) {
                            out.mvhdTimescale = readBE32(mp + 12);
                            out.mvhdNextTrackId = readBE32(mp + 96);
                        } else if (ver == 1 && mLen >= 112) {
                            out.mvhdTimescale = readBE32(mp + 20);
                            out.mvhdNextTrackId = readBE32(mp + 108);
                        }
                    }
                } else if (mc.type == makeFourCC('m','v','e','x')) {
                    out.hasMvex = true;
                } else if (mc.type == makeFourCC('t','r','a','k')) {
                    if (out.tracks.size() >= kMaxTracks) continue;
                    RefTrackModel trk{};
                    auto trakChildren = listChildBoxes(data, size, mc.payloadOffset(), mc.endOffset());
                    for (const auto& tc : trakChildren) {
                        if (tc.type == makeFourCC('t','k','h','d')) {
                            if (tc.size <= kMaxHeaderBoxBytes) {
                                trk.rawTkhd.assign(data + tc.offset, data + tc.endOffset());
                            }
                            const uint8_t* tp = data + tc.payloadOffset();
                            uint64_t tLen = tc.payloadSize();
                            if (tLen >= 84) {
                                uint8_t ver = tp[0];
                                if (ver == 0 && tLen >= 84) {
                                    trk.trackId = readBE32(tp + 12);
                                    trk.width = readBE32(tp + 76) >> 16;
                                    trk.height = readBE32(tp + 80) >> 16;
                                } else if (ver == 1 && tLen >= 96) {
                                    trk.trackId = readBE32(tp + 20);
                                    trk.width = readBE32(tp + 88) >> 16;
                                    trk.height = readBE32(tp + 92) >> 16;
                                }
                            }
                        } else if (tc.type == makeFourCC('e','d','t','s')) {
                            auto edtsChildren = listChildBoxes(data, size, tc.payloadOffset(), tc.endOffset());
                            for (const auto& ec : edtsChildren) {
                                if (ec.type == makeFourCC('e','l','s','t') && ec.payloadSize() >= 8) {
                                    const uint8_t* ep = data + ec.payloadOffset();
                                    uint8_t ver = ep[0];
                                    uint32_t cnt = readBE32(ep + 4);
                                    const uint64_t entrySize = (ver == 1) ? 20ULL : 12ULL;
                                    const uint64_t maxEntries = std::min<uint64_t>({
                                        static_cast<uint64_t>(cnt),
                                        (ec.payloadSize() - 8ULL) / entrySize,
                                        65536ULL
                                    });
                                    size_t pos = 8;
                                    for (uint64_t i = 0; i < maxEntries; ++i) {
                                        EditListEntry e{};
                                        if (ver == 1) {
                                            e.segmentDuration = readBE64(ep + pos);
                                            e.mediaTime = static_cast<int64_t>(readBE64(ep + pos + 8));
                                            e.mediaRateInt = static_cast<int16_t>(readBE16(ep + pos + 16));
                                            e.mediaRateFrac = static_cast<int16_t>(readBE16(ep + pos + 18));
                                            pos += 20;
                                        } else {
                                            e.segmentDuration = readBE32(ep + pos);
                                            e.mediaTime = static_cast<int32_t>(readBE32(ep + pos + 4));
                                            e.mediaRateInt = static_cast<int16_t>(readBE16(ep + pos + 8));
                                            e.mediaRateFrac = static_cast<int16_t>(readBE16(ep + pos + 10));
                                            pos += 12;
                                        }
                                        trk.refEdits.push_back(e);
                                    }
                                }
                            }
                        } else if (tc.type == makeFourCC('m','d','i','a')) {
                            auto mdiaChildren = listChildBoxes(data, size, tc.payloadOffset(), tc.endOffset());
                            for (const auto& mdc : mdiaChildren) {
                                if (mdc.type == makeFourCC('m','d','h','d')) {
                                    if (mdc.size <= kMaxHeaderBoxBytes) {
                                        trk.rawMdhd.assign(data + mdc.offset, data + mdc.endOffset());
                                    }
                                    const uint8_t* mp = data + mdc.payloadOffset();
                                    uint64_t mLen = mdc.payloadSize();
                                    if (mLen >= 20) {
                                        uint8_t ver = mp[0];
                                        if (ver == 0) trk.timescale = readBE32(mp + 12);
                                        else if (ver == 1 && mLen >= 28) trk.timescale = readBE32(mp + 20);
                                    }
                                } else if (mdc.type == makeFourCC('h','d','l','r')) {
                                    if (mdc.size <= kMaxHeaderBoxBytes) {
                                        trk.rawHdlr.assign(data + mdc.offset, data + mdc.endOffset());
                                    }
                                    if (mdc.payloadSize() >= 12) {
                                        trk.handlerType = readBE32(data + mdc.payloadOffset() + 8);
                                    }
                                } else if (mdc.type == makeFourCC('m','i','n','f')) {
                                    auto minfChildren = listChildBoxes(data, size, mdc.payloadOffset(), mdc.endOffset());
                                    for (const auto& mfc : minfChildren) {
                                        if (mfc.type == makeFourCC('v','m','h','d') ||
                                            mfc.type == makeFourCC('s','m','h','d') ||
                                            mfc.type == makeFourCC('n','m','h','d') ||
                                            mfc.type == makeFourCC('g','m','h','d')) {
                                            if (mfc.size <= kMaxHeaderBoxBytes) {
                                                trk.rawMediaHdr.assign(data + mfc.offset, data + mfc.endOffset());
                                            }
                                        } else if (mfc.type == makeFourCC('d','i','n','f')) {
                                            if (mfc.size <= kMaxHeaderBoxBytes) {
                                                trk.rawDinf.assign(data + mfc.offset, data + mfc.endOffset());
                                            }
                                        } else if (mfc.type == makeFourCC('s','t','b','l')) {
                                            // Parse stsd first, then stts/ctts/stsc/stsz/stco/co64
                                            auto stblChildren = listChildBoxes(data, size, mfc.payloadOffset(), mfc.endOffset());
                                            std::vector<uint64_t> chunkOffsets;
                                            struct StscEnt { uint32_t firstChunk; uint32_t samplesPerChunk; };
                                            std::vector<StscEnt> stscEntries;
                                            std::vector<uint32_t> sampleSizes;

                                            for (const auto& sc : stblChildren) {
                                                if (sc.type == makeFourCC('s','t','s','d')) {
                                                    if (sc.size > kMaxMetaBoxBytes) continue;
                                                    trk.rawStsd.assign(data + sc.offset, data + sc.endOffset());
                                                    parseStsdCodecConfig(trk.rawStsd.data(), trk.rawStsd.size(), trk);
                                                }
                                            }
                                            for (const auto& sc : stblChildren) {
                                                const uint8_t* sp = data + sc.payloadOffset();
                                                uint64_t sLen = sc.payloadSize();
                                                if (sc.type == makeFourCC('s','t','t','s') && sLen >= 8) {
                                                    uint32_t cnt = readBE32(sp + 4);
                                                    std::map<uint32_t, uint64_t> deltaHist;
                                                    for (uint32_t i = 0; i < cnt && 8 + (i + 1) * 8ULL <= sLen; ++i) {
                                                        size_t off = 8 + static_cast<size_t>(i) * 8;
                                                        uint32_t scnt = readBE32(sp + off);
                                                        uint32_t sdel = readBE32(sp + off + 4);
                                                        if (sdel > 0) deltaHist[sdel] += scnt;
                                                    }
                                                    uint64_t bestCnt = 0;
                                                    for (const auto& kv : deltaHist) {
                                                        if (kv.second > bestCnt) {
                                                            bestCnt = kv.second;
                                                            trk.dominantSampleDelta = kv.first;
                                                        }
                                                    }
                                                } else if (sc.type == makeFourCC('c','t','t','s') && sLen >= 8) {
                                                    uint32_t cnt = readBE32(sp + 4);
                                                    if (cnt > 0) trk.refHasCtts = true;
                                                } else if (sc.type == makeFourCC('s','t','s','z') && sLen >= 12) {
                                                    uint32_t constSz = readBE32(sp + 4);
                                                    uint32_t cnt = readBE32(sp + 8);
                                                    trk.constantSampleSize = constSz;
                                                    trk.refSampleCount = cnt;
                                                    if (constSz > 0) {
                                                        trk.minSampleSize = constSz;
                                                        trk.maxSampleSize = constSz;
                                                        trk.meanSampleSize = static_cast<double>(constSz);
                                                        if (trk.isPcm && trk.pcmBytesPerSample == 0) {
                                                            trk.pcmBytesPerSample = constSz;
                                                        }
                                                    } else if (cnt > 0) {
                                                        uint32_t mn = UINT32_MAX, mx = 0;
                                                        double sum = 0.0;
                                                        uint32_t lim = static_cast<uint32_t>(std::min<uint64_t>(cnt, (sLen - 12) / 4));
                                                        sampleSizes.reserve(std::min<uint32_t>(lim, 64));
                                                        for (uint32_t i = 0; i < lim; ++i) {
                                                            uint32_t sz = readBE32(sp + 12 + static_cast<size_t>(i) * 4);
                                                            if (sz < mn) mn = sz;
                                                            if (sz > mx) mx = sz;
                                                            sum += sz;
                                                            if (i < 64) sampleSizes.push_back(sz);
                                                        }
                                                        trk.minSampleSize = mn == UINT32_MAX ? 0 : mn;
                                                        trk.maxSampleSize = mx;
                                                        trk.meanSampleSize = lim ? (sum / lim) : 0.0;
                                                    }
                                                } else if (sc.type == makeFourCC('s','t','s','c') && sLen >= 8) {
                                                    uint32_t cnt = readBE32(sp + 4);
                                                    for (uint32_t i = 0; i < cnt && 8 + (i + 1) * 12ULL <= sLen; ++i) {
                                                        size_t off = 8 + static_cast<size_t>(i) * 12;
                                                        uint32_t fc = readBE32(sp + off);
                                                        uint32_t spc = readBE32(sp + off + 4);
                                                        stscEntries.push_back({fc, spc});
                                                    }
                                                    if (!stscEntries.empty()) {
                                                        trk.typicalSamplesPerChunk = stscEntries[0].samplesPerChunk;
                                                    }
                                                } else if (sc.type == makeFourCC('s','t','c','o') && sLen >= 8) {
                                                    uint32_t cnt = readBE32(sp + 4);
                                                    uint32_t lim = static_cast<uint32_t>(std::min<uint64_t>(cnt, (sLen - 8) / 4));
                                                    if (lim > 0) trk.firstSampleOffset = readBE32(sp + 8);
                                                    uint32_t step = std::max<uint32_t>(1u, lim / 32u);
                                                    for (uint32_t i = 0; i < lim && chunkOffsets.size() < 32; i += step) {
                                                        chunkOffsets.push_back(readBE32(sp + 8 + static_cast<size_t>(i) * 4));
                                                    }
                                                } else if (sc.type == makeFourCC('c','o','6','4') && sLen >= 8) {
                                                    uint32_t cnt = readBE32(sp + 4);
                                                    uint32_t lim = static_cast<uint32_t>(std::min<uint64_t>(cnt, (sLen - 8) / 8));
                                                    if (lim > 0) trk.firstSampleOffset = readBE64(sp + 8);
                                                    uint32_t step = std::max<uint32_t>(1u, lim / 32u);
                                                    for (uint32_t i = 0; i < lim && chunkOffsets.size() < 32; i += step) {
                                                        chunkOffsets.push_back(readBE64(sp + 8 + static_cast<size_t>(i) * 8));
                                                    }
                                                }
                                            }

                                            // Learn data-track fingerprint or Opus reference TOC directly from reference mdat
                                            if (trk.isData && !chunkOffsets.empty()) {
                                                std::vector<uint64_t> sOffs;
                                                std::vector<uint32_t> sSizes;
                                                uint32_t spc = stscEntries.empty() ? 1u : stscEntries[0].samplesPerChunk;
                                                for (size_t c = 0; c < chunkOffsets.size() && sOffs.size() < 16; ++c) {
                                                    uint64_t off = chunkOffsets[c];
                                                    for (uint32_t k = 0; k < spc && sOffs.size() < 16; ++k) {
                                                        uint32_t ssz = trk.constantSampleSize ? trk.constantSampleSize
                                                            : (sOffs.size() < sampleSizes.size() ? sampleSizes[sOffs.size()] : 0);
                                                        if (ssz == 0 || off > size || ssz > (size - off)) break;
                                                        sOffs.push_back(off);
                                                        sSizes.push_back(ssz);
                                                        off += ssz;
                                                    }
                                                }
                                                buildDataTrackFingerprint(data, size, sOffs, sSizes, trk);
                                            } else if (trk.codecFourcc == makeFourCC('O','p','u','s') && !chunkOffsets.empty()) {
                                                if (chunkOffsets[0] < size) {
                                                    trk.refOpusToc = data[chunkOffsets[0]];
                                                    trk.hasRefOpusToc = true;
                                                }
                                            } else if (trk.isVideo && !chunkOffsets.empty()) {
                                                // Detect whether the camera/encoder prefixes every video frame with an AUD NAL
                                                const uint8_t nls = trk.nalLengthSize ? trk.nalLengthSize : 4u;
                                                bool isH264 = (trk.codecFourcc == makeFourCC('a','v','c','1') || trk.codecFourcc == makeFourCC('a','v','c','3'));
                                                bool isHevc = (trk.codecFourcc == makeFourCC('h','v','c','1') || trk.codecFourcc == makeFourCC('h','e','v','1'));
                                                if (isH264 || isHevc) {
                                                    uint32_t checked = 0, audHits = 0;
                                                    for (size_t c = 0; c < std::min<size_t>(chunkOffsets.size(), 8); ++c) {
                                                        uint64_t off = chunkOffsets[c];
                                                        if (off > size || (size - off) < static_cast<uint64_t>(nls) + 2u) continue;
                                                        uint32_t nlen = 0;
                                                        if (nls == 4) nlen = readBE32(data + off);
                                                        else if (nls == 3) nlen = (static_cast<uint32_t>(data[off]) << 16) |
                                                                                  (static_cast<uint32_t>(data[off + 1]) << 8) |
                                                                                  data[off + 2];
                                                        else if (nls == 2) nlen = readBE16(data + off);
                                                        else nlen = data[off];
                                                        uint8_t b0 = data[off + nls];
                                                        ++checked;
                                                        if (isH264 && nlen == 2 && (b0 & 0x1Fu) == 9) ++audHits;
                                                        if (isHevc && nlen == 3 && ((b0 >> 1) & 0x3Fu) == 35) ++audHits;
                                                    }
                                                    if (checked > 0 && audHits == checked) {
                                                        trk.refStartsWithAud = true;
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Fallback dominant sample delta if reference was fragmented (empty stts)
                    if (trk.dominantSampleDelta == 0) {
                        if (trk.codecFourcc == makeFourCC('m','p','4','a')) trk.dominantSampleDelta = 1024;
                        else if (trk.codecFourcc == makeFourCC('O','p','u','s')) trk.dominantSampleDelta = 960;
                        else if (trk.isPcm) trk.dominantSampleDelta = 1;
                        else if (trk.timescale > 0) trk.dominantSampleDelta = std::max<uint32_t>(1, trk.timescale / 30);
                    }

                    if (trk.trackId != 0 && trk.handlerType != 0) {
                        out.tracks.push_back(std::move(trk));
                    }
                }
            }
        }
    }

    if (!foundMoov || out.tracks.empty()) {
        if (err) *err = "Reference file has no valid moov or tracks";
        return false;
    }

    if (out.rawFtyp.empty()) {
        out.rawFtyp = buildDefaultFtypBox(makeFourCC('i','s','o','m'),
                                          {makeFourCC('i','s','o','m'), makeFourCC('i','s','o','2'), makeFourCC('m','p','4','1')});
    }
    out.valid = true;
    return true;
}

bool parseProResFrameHeader(const uint8_t* data, size_t avail, ProResFrameHeader& out) noexcept {
    out = ProResFrameHeader{};
    if (!data || avail < 28) return false;
    if (readBE32(data + 4) != makeFourCC('i','c','p','f')) return false;

    uint32_t fsz = readBE32(data);
    uint16_t hsz = readBE16(data + 8);
    uint16_t ver = readBE16(data + 10);
    uint16_t w = readBE16(data + 16);
    uint16_t h = readBE16(data + 18);

    // Validate SMPTE RDD 36 ProRes frame header invariants
    if (fsz < 256u || fsz > 128u * 1024u * 1024u) return false;
    if (hsz < 20u || hsz > 512u || hsz >= fsz) return false;
    if (ver > 1u) return false;
    if (w < 16u || w > 16384u || h < 16u || h > 16384u) return false;

    uint8_t b20 = data[20];
    uint8_t chroma = (b20 >> 6) & 0x03u;
    uint8_t interlace = (b20 >> 2) & 0x03u;
    if (chroma != 2u && chroma != 3u) return false; // 4:2:2 or 4:4:4 only in ProRes
    if (interlace > 2u) return false;

    out.frameSize = fsz;
    out.headerSize = hsz;
    out.width = w;
    out.height = h;
    out.chromaFormat = chroma;
    out.interlaceMode = interlace;
    out.aspectRatioCode = (data[21] >> 4) & 0x0Fu;
    out.frameRateCode = data[21] & 0x0Fu;
    out.colorPrimaries = data[22];
    out.transferChars = data[23];
    out.matrixCoeffs = data[24];
    out.alphaChannelType = data[25] & 0x0Fu;
    std::memcpy(out.creatorId, data + 12, 4);
    out.creatorId[4] = '\0';
    out.valid = true;
    return true;
}

std::vector<uint8_t> buildDefaultFtypBox(uint32_t majorBrand, const std::vector<uint32_t>& compatBrands) {
    std::vector<uint8_t> buf;
    uint32_t sz = static_cast<uint32_t>(16 + compatBrands.size() * 4);
    buf.reserve(sz);
    writeBE32(buf, sz);
    writeBE32(buf, makeFourCC('f','t','y','p'));
    writeBE32(buf, majorBrand);
    writeBE32(buf, majorBrand == makeFourCC('q','t',' ',' ') ? 0x00000200u : 512u);
    for (uint32_t b : compatBrands) writeBE32(buf, b);
    return buf;
}

namespace {

std::vector<uint8_t> makeBox(uint32_t type, const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> out;
    const uint64_t total8 = 8ULL + static_cast<uint64_t>(payload.size());
    if (total8 > 0xFFFFFFFFULL) {
        out.reserve(16 + payload.size());
        writeBE32(out, 1u);
        writeBE32(out, type);
        writeBE64(out, 16ULL + static_cast<uint64_t>(payload.size()));
    } else {
        out.reserve(static_cast<size_t>(total8));
        writeBE32(out, static_cast<uint32_t>(total8));
        writeBE32(out, type);
    }
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

void appendBox(std::vector<uint8_t>& dst, uint32_t type, const std::vector<uint8_t>& payload) {
    const uint64_t total8 = 8ULL + static_cast<uint64_t>(payload.size());
    if (total8 > 0xFFFFFFFFULL) {
        writeBE32(dst, 1u);
        writeBE32(dst, type);
        writeBE64(dst, 16ULL + static_cast<uint64_t>(payload.size()));
    } else {
        writeBE32(dst, static_cast<uint32_t>(total8));
        writeBE32(dst, type);
    }
    dst.insert(dst.end(), payload.begin(), payload.end());
}

void writeIdentityMatrix(std::vector<uint8_t>& out) {
    writeBE32(out, 0x00010000u); writeBE32(out, 0); writeBE32(out, 0);
    writeBE32(out, 0); writeBE32(out, 0x00010000u); writeBE32(out, 0);
    writeBE32(out, 0); writeBE32(out, 0); writeBE32(out, 0x40000000u);
}

} // namespace

RefContainerModel buildBlindProResModel(const ProResFrameHeader& hdr,
                                        uint32_t inferredFourcc,
                                        uint32_t timescale,
                                        uint32_t frameDelta) {
    RefContainerModel m{};
    m.majorBrand = makeFourCC('q','t',' ',' ');
    m.compatBrands = {makeFourCC('q','t',' ',' ')};
    m.rawFtyp = buildDefaultFtypBox(m.majorBrand, m.compatBrands);
    m.mvhdTimescale = timescale;
    m.mvhdNextTrackId = 2;

    RefTrackModel trk{};
    trk.trackId = 1;
    trk.handlerType = makeFourCC('v','i','d','e');
    trk.codecFourcc = inferredFourcc;
    trk.timescale = timescale;
    trk.width = hdr.width;
    trk.height = hdr.height;
    trk.dominantSampleDelta = frameDelta;
    trk.isVideo = true;

    // Synthesize hdlr ("vide")
    {
        std::vector<uint8_t> p;
        writeBE32(p, 0); // ver/flags
        writeBE32(p, makeFourCC('m','h','l','r'));
        writeBE32(p, makeFourCC('v','i','d','e'));
        writeBE32(p, 0); writeBE32(p, 0); writeBE32(p, 0);
        const char* nm = "VideoHandler";
        p.insert(p.end(), nm, nm + std::strlen(nm) + 1);
        trk.rawHdlr = makeBox(makeFourCC('h','d','l','r'), p);
    }

    // Synthesize vmhd
    {
        std::vector<uint8_t> p(12, 0);
        p[3] = 1; // flags = 1
        trk.rawMediaHdr = makeBox(makeFourCC('v','m','h','d'), p);
    }

    // Synthesize dinf -> dref -> url (self-contained)
    {
        std::vector<uint8_t> url(4, 0);
        url[3] = 1; // flags = 1 (self-contained)
        std::vector<uint8_t> dref;
        writeBE32(dref, 0); // ver/flags
        writeBE32(dref, 1); // entry_count
        appendBox(dref, makeFourCC('u','r','l',' '), url);
        std::vector<uint8_t> dinfPayload;
        appendBox(dinfPayload, makeFourCC('d','r','e','f'), dref);
        trk.rawDinf = makeBox(makeFourCC('d','i','n','f'), dinfPayload);
    }

    // Synthesize QuickTime VisualSampleEntry stsd for ProRes with colr + pasp + fiel
    {
        std::vector<uint8_t> vse;
        vse.resize(78, 0);
        // data_reference_index = 1 at offset 6
        vse[7] = 1;
        // vendor = 'appl' at offset 12
        vse[12] = 'a'; vse[13] = 'p'; vse[14] = 'p'; vse[15] = 'l';
        // spatial quality = 512 at offset 20
        vse[22] = 0x02; vse[23] = 0x00;
        // width, height at 24..27
        vse[24] = static_cast<uint8_t>(hdr.width >> 8);
        vse[25] = static_cast<uint8_t>(hdr.width & 0xFF);
        vse[26] = static_cast<uint8_t>(hdr.height >> 8);
        vse[27] = static_cast<uint8_t>(hdr.height & 0xFF);
        // horiz/vert resolution = 72 dpi (0x00480000) at 28..35
        vse[29] = 0x48;
        vse[33] = 0x48;
        // frame_count = 1 at 40..41
        vse[41] = 1;
        // compressorname Pascal string at 42..73
        const char* cname = "Apple ProRes 422 HQ";
        if (inferredFourcc == makeFourCC('a','p','c','n')) cname = "Apple ProRes 422";
        else if (inferredFourcc == makeFourCC('a','p','c','s')) cname = "Apple ProRes 422 LT";
        else if (inferredFourcc == makeFourCC('a','p','c','o')) cname = "Apple ProRes 422 Proxy";
        else if (inferredFourcc == makeFourCC('a','p','4','h')) cname = "Apple ProRes 4444";
        else if (inferredFourcc == makeFourCC('a','p','4','x')) cname = "Apple ProRes 4444 XQ";
        size_t clen = std::min<size_t>(std::strlen(cname), 31);
        vse[42] = static_cast<uint8_t>(clen);
        std::memcpy(vse.data() + 43, cname, clen);
        // depth = 24 (or 32 if alpha) at 74..75
        uint16_t depth = (hdr.alphaChannelType != 0) ? 32u : 24u;
        vse[74] = 0; vse[75] = static_cast<uint8_t>(depth);
        // pre_defined = -1 (0xFFFF) at 76..77
        vse[76] = 0xFF; vse[77] = 0xFF;

        // colr box ('nclc')
        {
            std::vector<uint8_t> colr;
            writeBE32(colr, makeFourCC('n','c','l','c'));
            writeBE16(colr, hdr.colorPrimaries ? hdr.colorPrimaries : 1);
            writeBE16(colr, hdr.transferChars ? hdr.transferChars : 1);
            writeBE16(colr, hdr.matrixCoeffs ? hdr.matrixCoeffs : 1);
            appendBox(vse, makeFourCC('c','o','l','r'), colr);
        }
        // pasp box (1:1)
        {
            std::vector<uint8_t> pasp;
            writeBE32(pasp, 1);
            writeBE32(pasp, 1);
            appendBox(vse, makeFourCC('p','a','s','p'), pasp);
        }
        // fiel box
        {
            std::vector<uint8_t> fiel;
            if (hdr.interlaceMode == 0) {
                fiel.push_back(1); fiel.push_back(0);
            } else {
                fiel.push_back(2);
                fiel.push_back(hdr.interlaceMode == 1 ? 9 : 14);
            }
            appendBox(vse, makeFourCC('f','i','e','l'), fiel);
        }

        std::vector<uint8_t> stsdPayload;
        writeBE32(stsdPayload, 0); // ver/flags
        writeBE32(stsdPayload, 1); // entry_count
        appendBox(stsdPayload, inferredFourcc, vse);
        trk.rawStsd = makeBox(makeFourCC('s','t','s','d'), stsdPayload);
    }

    m.tracks.push_back(std::move(trk));
    m.valid = true;
    return m;
}

std::vector<uint8_t> serializeMoovBox(const RefContainerModel& ref,
                                      const std::vector<RecoveredTrack>& tracks,
                                      uint64_t sourcePayloadBase,
                                      uint64_t destPayloadBase,
                                      bool forceCo64,
                                      bool& outUsedCo64) {
    uint32_t movieTimescale = ref.mvhdTimescale ? ref.mvhdTimescale : 1000u;
    uint64_t maxMovieDuration = 0;

    // Determine whether 64-bit co64 is required
    bool needCo64 = forceCo64;
    for (const auto& t : tracks) {
        if (t.samples.empty()) continue;
        uint64_t trackDurMovie = (t.model.timescale > 0)
            ? static_cast<uint64_t>(std::llround(
                (static_cast<double>(t.totalDurationTicks) / static_cast<double>(t.model.timescale)) * movieTimescale))
            : 0;
        if (trackDurMovie > maxMovieDuration) maxMovieDuration = trackDurMovie;

        if (!needCo64) {
            for (const auto& s : t.samples) {
                uint64_t rel = (s.offset >= sourcePayloadBase) ? (s.offset - sourcePayloadBase) : 0;
                if (destPayloadBase + rel > 0xFFFFFFFFULL) {
                    needCo64 = true;
                    break;
                }
            }
        }
    }
    outUsedCo64 = needCo64;

    std::vector<uint8_t> moovPayload;
    moovPayload.reserve(4096);

    // 1. mvhd
    {
        std::vector<uint8_t> p;
        bool useV1 = (maxMovieDuration > 0xFFFFFFFFULL);
        p.push_back(useV1 ? 1 : 0);
        p.push_back(0); p.push_back(0); p.push_back(0);
        if (useV1) {
            writeBE64(p, 0); // creation_time
            writeBE64(p, 0); // modification_time
            writeBE32(p, movieTimescale);
            writeBE64(p, maxMovieDuration);
        } else {
            writeBE32(p, 0);
            writeBE32(p, 0);
            writeBE32(p, movieTimescale);
            writeBE32(p, static_cast<uint32_t>(maxMovieDuration));
        }
        writeBE32(p, 0x00010000u); // rate 1.0
        writeBE16(p, 0x0100u);     // volume 1.0
        writeBE16(p, 0);           // reserved
        writeBE32(p, 0); writeBE32(p, 0);
        writeIdentityMatrix(p);
        for (int i = 0; i < 6; ++i) writeBE32(p, 0); // pre_defined
        uint32_t nextId = ref.mvhdNextTrackId;
        for (const auto& t : tracks) {
            if (t.model.trackId >= nextId) nextId = t.model.trackId + 1;
        }
        writeBE32(p, nextId ? nextId : 2u);
        appendBox(moovPayload, makeFourCC('m','v','h','d'), p);
    }

    // 2. trak per recovered track
    for (const auto& t : tracks) {
        if (t.samples.empty()) continue;

        uint32_t trkTimescale = t.model.timescale ? t.model.timescale : 1000u;
        uint64_t trackDurMovie = static_cast<uint64_t>(std::llround(
            (static_cast<double>(t.totalDurationTicks) / static_cast<double>(trkTimescale)) * movieTimescale));

        std::vector<uint8_t> trakPayload;

        // 2a. tkhd
        {
            std::vector<uint8_t> p;
            bool useV1 = (trackDurMovie > 0xFFFFFFFFULL);
            p.push_back(useV1 ? 1 : 0);
            p.push_back(0); p.push_back(0); p.push_back(0x03); // track_enabled | track_in_movie
            if (useV1) {
                writeBE64(p, 0);
                writeBE64(p, 0);
                writeBE32(p, t.model.trackId);
                writeBE32(p, 0);
                writeBE64(p, trackDurMovie);
            } else {
                writeBE32(p, 0);
                writeBE32(p, 0);
                writeBE32(p, t.model.trackId);
                writeBE32(p, 0);
                writeBE32(p, static_cast<uint32_t>(trackDurMovie));
            }
            writeBE32(p, 0); writeBE32(p, 0); // reserved
            writeBE16(p, 0); // layer
            writeBE16(p, t.model.isAudio ? 1u : 0u); // alternate_group
            writeBE16(p, t.model.isAudio ? 0x0100u : 0u); // volume
            writeBE16(p, 0);
            // Preserve reference tkhd matrix if present (e.g., rotation matrix on phone footage!)
            bool wroteMatrix = false;
            if (!t.model.rawTkhd.empty()) {
                BoxHeader tkhdHdr{};
                if (readBoxHeader(t.model.rawTkhd.data(), t.model.rawTkhd.size(), 0, t.model.rawTkhd.size(), tkhdHdr) &&
                    tkhdHdr.payloadSize() >= 76) {
                    const uint64_t pOff = tkhdHdr.payloadOffset();
                    uint8_t rver = t.model.rawTkhd[static_cast<size_t>(pOff)];
                    uint64_t matOff = pOff + 4ULL + (rver == 1 ? 48ULL : 36ULL);
                    if (matOff <= t.model.rawTkhd.size() && (t.model.rawTkhd.size() - matOff) >= 36ULL) {
                        const auto matBegin = t.model.rawTkhd.begin() + static_cast<std::ptrdiff_t>(matOff);
                        p.insert(p.end(), matBegin, matBegin + 36);
                        wroteMatrix = true;
                    }
                }
            }
            if (!wroteMatrix) {
                writeIdentityMatrix(p);
            }
            writeBE32(p, t.model.width << 16);
            writeBE32(p, t.model.height << 16);
            appendBox(trakPayload, makeFourCC('t','k','h','d'), p);
        }

        // 2b. edts / elst (needed when B-frame composition shift elstMediaTime > 0, or matching reference)
        if (t.elstMediaTime > 0 || !t.model.refEdits.empty()) {
            std::vector<uint8_t> elst;
            bool useV1 = (trackDurMovie > 0xFFFFFFFFULL);
            elst.push_back(useV1 ? 1 : 0);
            elst.push_back(0); elst.push_back(0); elst.push_back(0);
            writeBE32(elst, 1); // 1 entry
            int64_t mediaTime = static_cast<int64_t>(t.elstMediaTime);
            // If no computed B-frame shift, preserve reference non-negative small edit mediaTime (e.g. AAC priming)
            if (mediaTime == 0 && !t.model.refEdits.empty() && t.model.refEdits[0].mediaTime > 0 && t.model.refEdits[0].mediaTime < 8192) {
                if (!t.model.isVideo) mediaTime = t.model.refEdits[0].mediaTime;
            }
            if (useV1) {
                writeBE64(elst, trackDurMovie);
                writeBE64(elst, static_cast<uint64_t>(mediaTime));
                writeBE16(elst, 1);
                writeBE16(elst, 0);
            } else {
                writeBE32(elst, static_cast<uint32_t>(trackDurMovie));
                writeBE32(elst, static_cast<uint32_t>(static_cast<int32_t>(mediaTime)));
                writeBE16(elst, 1);
                writeBE16(elst, 0);
            }
            std::vector<uint8_t> edtsPayload;
            appendBox(edtsPayload, makeFourCC('e','l','s','t'), elst);
            appendBox(trakPayload, makeFourCC('e','d','t','s'), edtsPayload);
        }

        // 2c. mdia
        std::vector<uint8_t> mdiaPayload;
        {
            // mdhd
            std::vector<uint8_t> p;
            bool useV1 = (t.totalDurationTicks > 0xFFFFFFFFULL);
            p.push_back(useV1 ? 1 : 0);
            p.push_back(0); p.push_back(0); p.push_back(0);
            if (useV1) {
                writeBE64(p, 0);
                writeBE64(p, 0);
                writeBE32(p, trkTimescale);
                writeBE64(p, t.totalDurationTicks);
            } else {
                writeBE32(p, 0);
                writeBE32(p, 0);
                writeBE32(p, trkTimescale);
                writeBE32(p, static_cast<uint32_t>(t.totalDurationTicks));
            }
            writeBE16(p, 0x55C4u); // 'und'
            writeBE16(p, 0);
            appendBox(mdiaPayload, makeFourCC('m','d','h','d'), p);
        }

        // hdlr (verbatim from ref)
        if (!t.model.rawHdlr.empty()) {
            mdiaPayload.insert(mdiaPayload.end(), t.model.rawHdlr.begin(), t.model.rawHdlr.end());
        } else {
            std::vector<uint8_t> p(21, 0);
            patchBE32(p, 8, t.model.handlerType);
            appendBox(mdiaPayload, makeFourCC('h','d','l','r'), p);
        }

        // minf
        std::vector<uint8_t> minfPayload;
        if (!t.model.rawMediaHdr.empty()) {
            minfPayload.insert(minfPayload.end(), t.model.rawMediaHdr.begin(), t.model.rawMediaHdr.end());
        } else if (t.model.isVideo) {
            std::vector<uint8_t> p(12, 0); p[3] = 1;
            appendBox(minfPayload, makeFourCC('v','m','h','d'), p);
        } else if (t.model.isAudio) {
            std::vector<uint8_t> p(8, 0);
            appendBox(minfPayload, makeFourCC('s','m','h','d'), p);
        } else {
            std::vector<uint8_t> p(4, 0);
            appendBox(minfPayload, makeFourCC('n','m','h','d'), p);
        }

        if (!t.model.rawDinf.empty()) {
            minfPayload.insert(minfPayload.end(), t.model.rawDinf.begin(), t.model.rawDinf.end());
        } else {
            std::vector<uint8_t> url(4, 0); url[3] = 1;
            std::vector<uint8_t> dref;
            writeBE32(dref, 0); writeBE32(dref, 1);
            appendBox(dref, makeFourCC('u','r','l',' '), url);
            std::vector<uint8_t> dinf;
            appendBox(dinf, makeFourCC('d','r','e','f'), dref);
            appendBox(minfPayload, makeFourCC('d','i','n','f'), dinf);
        }

        // stbl
        std::vector<uint8_t> stblPayload;
        stblPayload.insert(stblPayload.end(), t.model.rawStsd.begin(), t.model.rawStsd.end());

        // stts (run-length encoded)
        {
            std::vector<std::pair<uint32_t, uint32_t>> runs;
            uint32_t defDelta = t.model.dominantSampleDelta ? t.model.dominantSampleDelta : 1u;
            for (const auto& s : t.samples) {
                uint32_t cnt = s.sampleCount ? s.sampleCount : 1u;
                uint32_t d = s.duration ? s.duration : defDelta;
                if (!runs.empty() && runs.back().second == d && runs.back().first <= UINT32_MAX - cnt) {
                    runs.back().first += cnt;
                } else {
                    runs.push_back({cnt, d});
                }
            }
            std::vector<uint8_t> p;
            p.reserve(8 + runs.size() * 8);
            writeBE32(p, 0);
            writeBE32(p, static_cast<uint32_t>(runs.size()));
            for (const auto& r : runs) {
                writeBE32(p, r.first);
                writeBE32(p, r.second);
            }
            appendBox(stblPayload, makeFourCC('s','t','t','s'), p);
        }

        // ctts (if B-frame reordering detected)
        if (t.hasCtts) {
            std::vector<std::pair<uint32_t, uint32_t>> runs;
            for (const auto& s : t.samples) {
                uint32_t c = s.cttsOffset;
                if (!runs.empty() && runs.back().second == c && runs.back().first < UINT32_MAX) {
                    runs.back().first += 1;
                } else {
                    runs.push_back({1, c});
                }
            }
            std::vector<uint8_t> p;
            p.reserve(8 + runs.size() * 8);
            writeBE32(p, 0); // version 0 (unsigned)
            writeBE32(p, static_cast<uint32_t>(runs.size()));
            for (const auto& r : runs) {
                writeBE32(p, r.first);
                writeBE32(p, r.second);
            }
            appendBox(stblPayload, makeFourCC('c','t','t','s'), p);
        }

        // stss (for inter-coded video tracks)
        if (t.model.isVideo && t.keyframeCount > 0 && t.keyframeCount < t.totalSampleCount) {
            std::vector<uint8_t> p;
            p.reserve(8 + static_cast<size_t>(t.keyframeCount) * 4);
            writeBE32(p, 0);
            writeBE32(p, static_cast<uint32_t>(t.keyframeCount));
            uint32_t sampleIdx = 1;
            for (const auto& s : t.samples) {
                if (s.isKeyframe) writeBE32(p, sampleIdx);
                sampleIdx += s.sampleCount ? s.sampleCount : 1u;
            }
            appendBox(stblPayload, makeFourCC('s','t','s','s'), p);
        }

        // Coalesce contiguous samples into chunks for compact stsc + stco/co64!
        struct ChunkInfo {
            uint64_t offset;
            uint32_t sampleCount;
        };
        std::vector<ChunkInfo> chunks;
        chunks.reserve(t.samples.size());
        uint64_t expectedNextOff = UINT64_MAX;
        for (const auto& s : t.samples) {
            uint32_t sc = s.sampleCount ? s.sampleCount : 1u;
            if (!chunks.empty() && s.offset == expectedNextOff && chunks.back().sampleCount <= UINT32_MAX - sc) {
                chunks.back().sampleCount += sc;
            } else {
                chunks.push_back({s.offset, sc});
            }
            expectedNextOff = s.offset + s.size;
        }

        // stsc (run-length encoded by samplesPerChunk)
        {
            struct StscRow { uint32_t firstChunk; uint32_t spc; uint32_t sdi; };
            std::vector<StscRow> rows;
            for (size_t i = 0; i < chunks.size(); ++i) {
                if (rows.empty() || rows.back().spc != chunks[i].sampleCount) {
                    rows.push_back({static_cast<uint32_t>(i + 1), chunks[i].sampleCount, 1u});
                }
            }
            std::vector<uint8_t> p;
            p.reserve(8 + rows.size() * 12);
            writeBE32(p, 0);
            writeBE32(p, static_cast<uint32_t>(rows.size()));
            for (const auto& r : rows) {
                writeBE32(p, r.firstChunk);
                writeBE32(p, r.spc);
                writeBE32(p, r.sdi);
            }
            appendBox(stblPayload, makeFourCC('s','t','s','c'), p);
        }

        // stsz
        {
            bool uniformSize = false;
            uint32_t constSz = 0;
            if (t.model.isPcm && t.model.pcmBytesPerSample > 0) {
                uniformSize = true;
                constSz = t.model.pcmBytesPerSample;
            } else if (!t.samples.empty()) {
                uniformSize = true;
                constSz = t.samples[0].size;
                for (const auto& s : t.samples) {
                    if (s.sampleCount != 1 || s.size != constSz) { uniformSize = false; break; }
                }
            }

            std::vector<uint8_t> p;
            if (uniformSize && constSz > 0) {
                p.reserve(12);
                writeBE32(p, 0);
                writeBE32(p, constSz);
                writeBE32(p, static_cast<uint32_t>(t.totalSampleCount));
            } else {
                p.reserve(12 + t.samples.size() * 4);
                writeBE32(p, 0);
                writeBE32(p, 0);
                writeBE32(p, static_cast<uint32_t>(t.totalSampleCount));
                for (const auto& s : t.samples) {
                    writeBE32(p, s.size);
                }
            }
            appendBox(stblPayload, makeFourCC('s','t','s','z'), p);
        }

        // stco or co64
        {
            std::vector<uint8_t> p;
            p.reserve(8 + chunks.size() * (needCo64 ? 8 : 4));
            writeBE32(p, 0);
            writeBE32(p, static_cast<uint32_t>(chunks.size()));
            for (const auto& c : chunks) {
                uint64_t rel = (c.offset >= sourcePayloadBase) ? (c.offset - sourcePayloadBase) : 0;
                uint64_t finalOff = destPayloadBase + rel;
                if (needCo64) writeBE64(p, finalOff);
                else writeBE32(p, static_cast<uint32_t>(finalOff));
            }
            appendBox(stblPayload, needCo64 ? makeFourCC('c','o','6','4') : makeFourCC('s','t','c','o'), p);
        }

        appendBox(minfPayload, makeFourCC('s','t','b','l'), stblPayload);
        appendBox(mdiaPayload, makeFourCC('m','i','n','f'), minfPayload);
        appendBox(trakPayload, makeFourCC('m','d','i','a'), mdiaPayload);
        appendBox(moovPayload, makeFourCC('t','r','a','k'), trakPayload);
    }

    return makeBox(makeFourCC('m','o','o','v'), moovPayload);
}

// ---------------------------------------------------------------------------
// Fragmented MP4 (fMP4) blind crash recovery
// ---------------------------------------------------------------------------
namespace {

struct ParsedTrun {
    uint64_t trunBoxOffset = 0;
    uint64_t trunBoxSize = 0;
    uint64_t trunHeaderSize = 8;
    uint32_t flags = 0;
    uint32_t sampleCount = 0;
    uint32_t keptCount = 0;
    int32_t dataOffset = 0;
    bool hasDataOffset = false;
    bool hasFirstFlags = false;
    uint32_t firstFlags = 0;
    std::vector<uint32_t> durations;
    std::vector<uint32_t> sizes;
    std::vector<uint32_t> sampleFlags;
    std::vector<uint32_t> cto;
};

struct ParsedTraf {
    uint64_t offset = 0;
    uint64_t size = 0;
    uint64_t headerSize = 8;
    uint32_t trackId = 0;
    uint32_t defaultDuration = 0;
    uint32_t defaultSize = 0;
    uint32_t defaultFlags = 0;
    bool hasBaseDataOffset = false;
    uint64_t baseDataOffset = 0;
    std::vector<ParsedTrun> truns;
};

bool checkedAddSignedOffset(uint64_t base, int32_t delta, uint64_t& out) noexcept {
    if (delta >= 0) {
        uint64_t u = static_cast<uint64_t>(delta);
        if (u > UINT64_MAX - base) return false;
        out = base + u;
        return true;
    }
    uint64_t mag = static_cast<uint64_t>(-(static_cast<int64_t>(delta)));
    if (mag > base) return false;
    out = base - mag;
    return true;
}

bool parseMoofBox(const uint8_t* data,
                  uint64_t dataLen,
                  const BoxHeader& moofBox,
                  const std::unordered_map<uint32_t, TrexDefaults>& trexMap,
                  std::vector<ParsedTraf>& outTrafs) {
    constexpr uint32_t kMaxSamplesPerMoof = 4000000u;
    constexpr uint32_t kMaxZeroSizeSamples = 65536u;

    outTrafs.clear();
    uint32_t totalMoofSamples = 0;
    auto children = listChildBoxes(data, dataLen, moofBox.payloadOffset(), moofBox.endOffset());
    for (const auto& ch : children) {
        if (ch.type != makeFourCC('t','r','a','f') || ch.truncated) continue;
        ParsedTraf traf{};
        traf.offset = ch.offset;
        traf.size = ch.size;
        traf.headerSize = ch.headerSize;
        auto trafChildren = listChildBoxes(data, dataLen, ch.payloadOffset(), ch.endOffset());
        for (const auto& tc : trafChildren) {
            if (tc.truncated) continue;
            const uint8_t* p = data + tc.payloadOffset();
            uint64_t plen = tc.payloadSize();
            if (tc.type == makeFourCC('t','f','h','d') && plen >= 8) {
                uint32_t flags = (static_cast<uint32_t>(p[1]) << 16) | (static_cast<uint32_t>(p[2]) << 8) | p[3];
                traf.trackId = readBE32(p + 4);
                auto it = trexMap.find(traf.trackId);
                if (it != trexMap.end()) {
                    traf.defaultDuration = it->second.defaultSampleDuration;
                    traf.defaultSize = it->second.defaultSampleSize;
                    traf.defaultFlags = it->second.defaultSampleFlags;
                }
                size_t pos = 8;
                if (flags & 0x000001u) { if (8 <= plen - pos) { traf.hasBaseDataOffset = true; traf.baseDataOffset = readBE64(p + pos); pos += 8; } else break; }
                if (flags & 0x000002u) { if (4 <= plen - pos) pos += 4; else break; } // sample_description_index
                if (flags & 0x000008u) { if (4 <= plen - pos) { traf.defaultDuration = readBE32(p + pos); pos += 4; } else break; }
                if (flags & 0x000010u) { if (4 <= plen - pos) { traf.defaultSize = readBE32(p + pos); pos += 4; } else break; }
                if (flags & 0x000020u) { if (4 <= plen - pos) { traf.defaultFlags = readBE32(p + pos); pos += 4; } else break; }
            } else if (tc.type == makeFourCC('t','r','u','n') && plen >= 8) {
                ParsedTrun tr{};
                tr.trunBoxOffset = tc.offset;
                tr.trunBoxSize = tc.size;
                tr.trunHeaderSize = tc.headerSize;
                tr.flags = (static_cast<uint32_t>(p[1]) << 16) | (static_cast<uint32_t>(p[2]) << 8) | p[3];
                tr.sampleCount = readBE32(p + 4);
                size_t pos = 8;
                if (tr.flags & 0x000001u) {
                    if (4 > plen - pos) return false;
                    tr.hasDataOffset = true;
                    tr.dataOffset = static_cast<int32_t>(readBE32(p + pos));
                    pos += 4;
                }
                if (tr.flags & 0x000004u) {
                    if (4 > plen - pos) return false;
                    tr.hasFirstFlags = true;
                    tr.firstFlags = readBE32(p + pos);
                    pos += 4;
                }
                bool hasDur = (tr.flags & 0x000100u) != 0;
                bool hasSz  = (tr.flags & 0x000200u) != 0;
                bool hasFlg = (tr.flags & 0x000400u) != 0;
                bool hasCto = (tr.flags & 0x000800u) != 0;
                uint64_t perSample = (hasDur ? 4ULL : 0ULL) + (hasSz ? 4ULL : 0ULL) +
                                     (hasFlg ? 4ULL : 0ULL) + (hasCto ? 4ULL : 0ULL);
                if (perSample > 0) {
                    if (static_cast<uint64_t>(tr.sampleCount) > (plen - pos) / perSample) {
                        return false;
                    }
                } else {
                    if (traf.defaultSize > 0) {
                        if (static_cast<uint64_t>(tr.sampleCount) > dataLen / traf.defaultSize) {
                            return false;
                        }
                    } else if (tr.sampleCount > kMaxZeroSizeSamples) {
                        return false;
                    }
                }
                if (tr.sampleCount > (kMaxSamplesPerMoof - totalMoofSamples)) {
                    return false;
                }
                totalMoofSamples += tr.sampleCount;

                tr.durations.reserve(tr.sampleCount);
                tr.sizes.reserve(tr.sampleCount);
                tr.sampleFlags.reserve(tr.sampleCount);
                tr.cto.reserve(tr.sampleCount);
                for (uint32_t i = 0; i < tr.sampleCount; ++i) {
                    uint32_t d = hasDur ? readBE32(p + pos) : traf.defaultDuration;
                    if (hasDur) pos += 4;
                    uint32_t s = hasSz ? readBE32(p + pos) : traf.defaultSize;
                    if (hasSz) pos += 4;
                    uint32_t fl = hasFlg ? readBE32(p + pos) : ((i == 0 && tr.hasFirstFlags) ? tr.firstFlags : traf.defaultFlags);
                    if (hasFlg) pos += 4;
                    uint32_t c = hasCto ? readBE32(p + pos) : 0;
                    if (hasCto) pos += 4;
                    tr.durations.push_back(d);
                    tr.sizes.push_back(s);
                    tr.sampleFlags.push_back(fl);
                    tr.cto.push_back(c);
                }
                traf.truns.push_back(std::move(tr));
            }
        }
        if (traf.trackId != 0) outTrafs.push_back(std::move(traf));
    }
    return !outTrafs.empty();
}

} // namespace

bool recoverFragmentedMp4(const uint8_t* data,
                          uint64_t fileSize,
                          uint64_t effectiveEnd,
                          FragmentedRecoveryResult& out,
                          std::string* err) {
    constexpr uint64_t kMaxFtypBytes = 16ULL * 1024ULL * 1024ULL;
    constexpr uint64_t kMaxMoovBytes = 128ULL * 1024ULL * 1024ULL;

    out = FragmentedRecoveryResult{};
    effectiveEnd = std::min(effectiveEnd, fileSize);
    if (!data || fileSize < 32) return false;

    RefContainerModel refModel;
    if (!parseReferenceContainer(data, fileSize, refModel, err)) return false;

    // Parse trex defaults from moov->mvex
    std::unordered_map<uint32_t, TrexDefaults> trexMap;
    auto topBoxes = listChildBoxes(data, fileSize, 0, fileSize);
    bool foundMoov = false;
    for (const auto& b : topBoxes) {
        if (b.type == makeFourCC('f','t','y','p') && !b.truncated && b.size <= kMaxFtypBytes) {
            out.ftypBytes.assign(data + b.offset, data + b.endOffset());
        } else if (b.type == makeFourCC('m','o','o','v') && !b.truncated && b.size <= kMaxMoovBytes) {
            foundMoov = true;
            out.moovBytes.assign(data + b.offset, data + b.endOffset());
            auto mc = listChildBoxes(data, fileSize, b.payloadOffset(), b.endOffset());
            for (const auto& c : mc) {
                if (c.type == makeFourCC('m','v','e','x')) {
                    auto mvxc = listChildBoxes(data, fileSize, c.payloadOffset(), c.endOffset());
                    for (const auto& tx : mvxc) {
                        if (tx.type == makeFourCC('t','r','e','x') && tx.payloadSize() >= 24) {
                            const uint8_t* tp = data + tx.payloadOffset();
                            TrexDefaults td{};
                            td.trackId = readBE32(tp + 4);
                            td.defaultSampleDescriptionIndex = readBE32(tp + 8);
                            td.defaultSampleDuration = readBE32(tp + 12);
                            td.defaultSampleSize = readBE32(tp + 16);
                            td.defaultSampleFlags = readBE32(tp + 20);
                            trexMap[td.trackId] = td;
                        }
                    }
                }
            }
        }
    }
    if (!foundMoov) {
        if (err) *err = "Fragmented MP4 missing initial moov box";
        return false;
    }

    // Prepare summary tracks
    std::unordered_map<uint32_t, size_t> trackIdToIdx;
    for (size_t i = 0; i < refModel.tracks.size(); ++i) {
        RecoveredTrack rt{};
        rt.model = refModel.tracks[i];
        trackIdToIdx[rt.model.trackId] = i;
        out.trackSummaries.push_back(std::move(rt));
    }

    // Walk moof + mdat pairs
    for (size_t i = 0; i < topBoxes.size(); ++i) {
        const auto& b = topBoxes[i];
        if (b.type != makeFourCC('m','o','o','f')) continue;
        if (b.truncated || b.endOffset() > effectiveEnd) break; // Incomplete final moof -> stop cleanly!

        // Expect paired mdat right after moof
        if (i + 1 >= topBoxes.size() || topBoxes[i + 1].type != makeFourCC('m','d','a','t')) continue;
        const auto& mdat = topBoxes[i + 1];
        if (mdat.payloadOffset() >= effectiveEnd) break;

        std::vector<ParsedTraf> trafs;
        if (!parseMoofBox(data, fileSize, b, trexMap, trafs)) break;

        uint64_t availEnd = std::min(mdat.endOffset(), effectiveEnd);

        bool allSamplesFit = !mdat.truncated && (mdat.endOffset() <= effectiveEnd);
        if (allSamplesFit) {
            // Double check declared trun bytes fit inside mdat without wrapping
            for (const auto& trf : trafs) {
                uint64_t base = trf.hasBaseDataOffset ? trf.baseDataOffset : b.offset;
                for (const auto& tr : trf.truns) {
                    uint64_t cur = mdat.payloadOffset();
                    if (tr.hasDataOffset && !checkedAddSignedOffset(base, tr.dataOffset, cur)) {
                        allSamplesFit = false;
                        break;
                    }
                    if (cur < mdat.payloadOffset() || cur > availEnd) {
                        allSamplesFit = false;
                        break;
                    }
                    for (uint32_t sz : tr.sizes) {
                        if (sz > availEnd - cur) {
                            allSamplesFit = false;
                            break;
                        }
                        cur += sz;
                    }
                    if (!allSamplesFit) break;
                }
                if (!allSamplesFit) break;
            }
        }

        if (allSamplesFit) {
            RecoveredFragment rf{};
            rf.moofOffset = b.offset;
            rf.moofSize = b.size;
            rf.mdatOffset = mdat.offset;
            rf.mdatPayloadOffset = mdat.payloadOffset();
            rf.mdatPayloadSize = mdat.payloadSize();
            rf.trimmed = false;
            out.totalRecoveredPayloadBytes += mdat.payloadSize();

            for (const auto& trf : trafs) {
                auto it = trackIdToIdx.find(trf.trackId);
                if (it == trackIdToIdx.end()) continue;
                auto& ts = out.trackSummaries[it->second];
                for (const auto& tr : trf.truns) {
                    for (uint32_t s = 0; s < tr.sampleCount; ++s) {
                        ts.totalSampleCount += 1;
                        ts.totalBytes += tr.sizes[s];
                        ts.totalDurationTicks += tr.durations[s];
                        if ((tr.sampleFlags[s] & 0x00010000u) == 0 && ts.model.isVideo) {
                            ts.keyframeCount += 1;
                        }
                    }
                }
            }
            out.fragments.push_back(std::move(rf));
        } else {
            // Truncated final fragment: trim each trun to surviving complete samples within availEnd!
            uint64_t maxSampleEnd = mdat.payloadOffset();
            bool anyKept = false;

            for (auto& trf : trafs) {
                uint64_t base = trf.hasBaseDataOffset ? trf.baseDataOffset : b.offset;
                for (auto& tr : trf.truns) {
                    uint64_t cur = mdat.payloadOffset();
                    if (tr.hasDataOffset && !checkedAddSignedOffset(base, tr.dataOffset, cur)) {
                        tr.keptCount = 0;
                        continue;
                    }
                    if (cur < mdat.payloadOffset() || cur > availEnd) {
                        tr.keptCount = 0;
                        continue;
                    }
                    uint32_t kept = 0;
                    for (uint32_t s = 0; s < tr.sampleCount; ++s) {
                        if (tr.sizes[s] <= availEnd - cur) {
                            cur += tr.sizes[s];
                            if (cur > maxSampleEnd) maxSampleEnd = cur;
                            ++kept;
                        } else {
                            break;
                        }
                    }
                    tr.keptCount = kept;
                    if (kept > 0) anyKept = true;
                }
            }

            if (anyKept && maxSampleEnd > mdat.payloadOffset()) {
                uint64_t newMdatPayloadSize = maxSampleEnd - mdat.payloadOffset();
                uint64_t newMdatHeaderSize = (newMdatPayloadSize > 0xFFFFFFFFULL - 8ULL) ? 16ULL : 8ULL;

                std::vector<uint8_t> newMoofPayload;
                struct PatchLoc { size_t offsetInMoofPayload; int64_t origOffsetFromMdatPayload; };
                std::vector<PatchLoc> patches;

                auto moofChildren = listChildBoxes(data, fileSize, b.payloadOffset(), b.endOffset());
                for (const auto& mc : moofChildren) {
                    if (mc.type != makeFourCC('t','r','a','f')) {
                        newMoofPayload.insert(newMoofPayload.end(), data + mc.offset, data + mc.endOffset());
                        continue;
                    }
                    const ParsedTraf* matchedTraf = nullptr;
                    for (const auto& trf : trafs) {
                        if (trf.offset == mc.offset) {
                            matchedTraf = &trf;
                            break;
                        }
                    }
                    if (!matchedTraf) continue;
                    const auto& trf = *matchedTraf;
                    uint64_t base = trf.hasBaseDataOffset ? trf.baseDataOffset : b.offset;

                    std::vector<uint8_t> newTrafPayload;
                    auto trafChildren = listChildBoxes(data, fileSize, trf.offset + trf.headerSize, trf.offset + trf.size);
                    bool trafHasSamples = false;
                    std::vector<PatchLoc> localPatches;

                    for (const auto& tc : trafChildren) {
                        if (tc.type != makeFourCC('t','r','u','n')) {
                            newTrafPayload.insert(newTrafPayload.end(), data + tc.offset, data + tc.endOffset());
                            continue;
                        }
                        const ParsedTrun* matchedTrun = nullptr;
                        for (const auto& trCand : trf.truns) {
                            if (trCand.trunBoxOffset == tc.offset) {
                                matchedTrun = &trCand;
                                break;
                            }
                        }
                        if (!matchedTrun) continue;
                        const auto& tr = *matchedTrun;
                        const uint32_t kept = tr.keptCount;
                        if (kept > 0) trafHasSamples = true;

                        std::vector<uint8_t> newTrunPayload;
                        uint8_t trunVer = (tr.trunBoxOffset + tr.trunHeaderSize < fileSize)
                            ? data[tr.trunBoxOffset + tr.trunHeaderSize] : 0u;
                        newTrunPayload.push_back(trunVer);
                        newTrunPayload.push_back(static_cast<uint8_t>((tr.flags >> 16) & 0xFF));
                        newTrunPayload.push_back(static_cast<uint8_t>((tr.flags >> 8) & 0xFF));
                        newTrunPayload.push_back(static_cast<uint8_t>(tr.flags & 0xFF));
                        writeBE32(newTrunPayload, kept);

                        size_t dataOffRelInTrunPayload = 0;
                        bool recordPatch = false;
                        int64_t relFromMdatPayload = 0;
                        if (tr.hasDataOffset) {
                            uint64_t origSampleStart = mdat.payloadOffset();
                            if (checkedAddSignedOffset(base, tr.dataOffset, origSampleStart) &&
                                origSampleStart >= mdat.payloadOffset() &&
                                (origSampleStart - mdat.payloadOffset()) <= static_cast<uint64_t>(INT64_MAX)) {
                                relFromMdatPayload = static_cast<int64_t>(origSampleStart - mdat.payloadOffset());
                                dataOffRelInTrunPayload = newTrunPayload.size();
                                recordPatch = true;
                            }
                            writeBE32(newTrunPayload, 0);
                        }
                        if (tr.hasFirstFlags) writeBE32(newTrunPayload, tr.firstFlags);
                        bool hasDur = (tr.flags & 0x000100u) != 0;
                        bool hasSz  = (tr.flags & 0x000200u) != 0;
                        bool hasFlg = (tr.flags & 0x000400u) != 0;
                        bool hasCto = (tr.flags & 0x000800u) != 0;
                        for (uint32_t s = 0; s < kept; ++s) {
                            if (hasDur) writeBE32(newTrunPayload, tr.durations[s]);
                            if (hasSz)  writeBE32(newTrunPayload, tr.sizes[s]);
                            if (hasFlg) writeBE32(newTrunPayload, tr.sampleFlags[s]);
                            if (hasCto) writeBE32(newTrunPayload, tr.cto[s]);
                        }

                        size_t trunHdrSz = (8ULL + static_cast<uint64_t>(newTrunPayload.size()) > 0xFFFFFFFFULL) ? 16u : 8u;
                        if (recordPatch) {
                            localPatches.push_back({newTrafPayload.size() + trunHdrSz + dataOffRelInTrunPayload, relFromMdatPayload});
                        }
                        appendBox(newTrafPayload, makeFourCC('t','r','u','n'), newTrunPayload);

                        auto it = trackIdToIdx.find(trf.trackId);
                        if (it != trackIdToIdx.end()) {
                            auto& ts = out.trackSummaries[it->second];
                            for (uint32_t s = 0; s < kept; ++s) {
                                ts.totalSampleCount += 1;
                                ts.totalBytes += tr.sizes[s];
                                ts.totalDurationTicks += tr.durations[s];
                                if ((tr.sampleFlags[s] & 0x00010000u) == 0 && ts.model.isVideo) {
                                    ts.keyframeCount += 1;
                                }
                            }
                        }
                    }

                    if (trafHasSamples) {
                        size_t trafHdrSz = (8ULL + static_cast<uint64_t>(newTrafPayload.size()) > 0xFFFFFFFFULL) ? 16u : 8u;
                        size_t trafBase = newMoofPayload.size() + trafHdrSz;
                        for (const auto& lp : localPatches) {
                            patches.push_back({trafBase + lp.offsetInMoofPayload, lp.origOffsetFromMdatPayload});
                        }
                        appendBox(newMoofPayload, makeFourCC('t','r','a','f'), newTrafPayload);
                    }
                }

                std::vector<uint8_t> newMoof = makeBox(makeFourCC('m','o','o','f'), newMoofPayload);
                size_t moofHdrSz = (8ULL + static_cast<uint64_t>(newMoofPayload.size()) > 0xFFFFFFFFULL) ? 16u : 8u;
                bool patchOk = (newMoof.size() <= 0x7FFFFFFFULL);
                for (const auto& pl : patches) {
                    if (!patchOk) break;
                    int64_t newDataOff64 = static_cast<int64_t>(newMoof.size() + newMdatHeaderSize) + pl.origOffsetFromMdatPayload;
                    if (newDataOff64 < INT32_MIN || newDataOff64 > INT32_MAX) {
                        patchOk = false;
                        break;
                    }
                    int32_t newDataOff = static_cast<int32_t>(newDataOff64);
                    size_t absPos = moofHdrSz + pl.offsetInMoofPayload;
                    if (absPos <= newMoof.size() && (newMoof.size() - absPos) >= 4) {
                        patchBE32(newMoof, absPos, static_cast<uint32_t>(newDataOff));
                    }
                }

                if (patchOk) {
                    RecoveredFragment rf{};
                    rf.moofOffset = b.offset;
                    rf.moofSize = newMoof.size();
                    rf.mdatOffset = mdat.offset;
                    rf.mdatPayloadOffset = mdat.payloadOffset();
                    rf.mdatPayloadSize = newMdatPayloadSize;
                    rf.trimmed = true;
                    rf.replacementMoof = std::move(newMoof);
                    if (newMdatHeaderSize == 8) {
                        writeBE32(rf.replacementMdatHeader, static_cast<uint32_t>(8 + newMdatPayloadSize));
                        writeBE32(rf.replacementMdatHeader, makeFourCC('m','d','a','t'));
                    } else {
                        writeBE32(rf.replacementMdatHeader, 1);
                        writeBE32(rf.replacementMdatHeader, makeFourCC('m','d','a','t'));
                        writeBE64(rf.replacementMdatHeader, 16 + newMdatPayloadSize);
                    }
                    out.totalRecoveredPayloadBytes += newMdatPayloadSize;
                    out.fragments.push_back(std::move(rf));
                }
            }
            break; // Stop after truncated final fragment
        }
    }

    if (out.fragments.empty()) {
        if (err) *err = "No recoverable fragments found in fragmented MP4";
        return false;
    }

    // Compute total duration
    for (const auto& ts : out.trackSummaries) {
        if (ts.model.timescale > 0) {
            double d = static_cast<double>(ts.totalDurationTicks) / static_cast<double>(ts.model.timescale);
            if (d > out.totalDurationSec) out.totalDurationSec = d;
        }
    }

    out.valid = true;
    return true;
}

} // namespace dr
