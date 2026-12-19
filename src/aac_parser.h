#pragma once

#include <cstddef>
#include <cstdint>

namespace dr {

struct AacConfig {
    uint8_t audioObjectType = 2;      // 2 = AAC-LC
    uint8_t sampleRateIndex = 3;      // 3 = 48000, 4 = 44100
    uint32_t sampleRate = 48000;
    uint8_t channelConfig = 2;        // 1 = mono, 2 = stereo, 6 = 5.1
    uint8_t frameLengthFlag = 0;      // 0 = 1024, 1 = 960
    bool valid = false;
};

// Parse ISO/IEC 14496-3 AudioSpecificConfig from MP4 esds DecoderSpecificInfo.
AacConfig parseAacAudioSpecificConfig(const uint8_t* data, size_t len) noexcept;

// Parse a single ISO/IEC 14496-3 AAC-LC raw_data_block starting at data[0..maxLen).
// On success returns true and writes the exact packet byte length into outPacketBytes
// and decoded channel count into outDecodedChannels.
// On syntax error or truncation returns false.
bool parseAacRawDataBlock(const AacConfig& cfg,
                          const uint8_t* data,
                          size_t maxLen,
                          size_t& outPacketBytes,
                          uint8_t* outDecodedChannels = nullptr);

} // namespace dr
