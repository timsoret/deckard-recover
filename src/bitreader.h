#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace dr {

// Fast MSB-first bitstream reader over contiguous memory.
class BitReader {
public:
    BitReader(const uint8_t* data, size_t sizeBytes) noexcept
        : data_(data),
          sizeBits_(sizeBytes > (std::numeric_limits<size_t>::max() / 8u)
                        ? std::numeric_limits<size_t>::max()
                        : (sizeBytes * 8u)),
          bitPos_(0) {}

    size_t bitPos() const noexcept { return bitPos_; }
    size_t sizeBits() const noexcept { return sizeBits_; }
    size_t bitsLeft() const noexcept { return bitPos_ <= sizeBits_ ? (sizeBits_ - bitPos_) : 0; }
    bool eof() const noexcept { return bitPos_ >= sizeBits_; }
    bool ok() const noexcept { return !overflow_; }

    uint32_t readBits(uint32_t n) noexcept {
        if (n == 0) return 0;
        if (n > 32 || n > sizeBits_ - bitPos_) {
            overflow_ = true;
            bitPos_ = sizeBits_;
            return 0;
        }
        uint32_t val = 0;
        uint32_t rem = n;
        while (rem > 0) {
            size_t byteIdx = bitPos_ >> 3;
            uint32_t bitOff = static_cast<uint32_t>(bitPos_ & 7);
            uint32_t avail = 8u - bitOff;
            uint32_t take = rem < avail ? rem : avail;
            uint32_t shift = avail - take;
            uint32_t mask = (1u << take) - 1u;
            val = (val << take) | ((data_[byteIdx] >> shift) & mask);
            bitPos_ += take;
            rem -= take;
        }
        return val;
    }

    uint32_t peekBits(uint32_t n) const noexcept {
        if (n == 0 || n > 32) return 0;
        size_t pos = bitPos_;
        uint32_t val = 0;
        uint32_t rem = n;
        while (rem > 0) {
            if (pos >= sizeBits_) {
                val = (rem >= 32u) ? 0u : (val << rem);
                break;
            }
            size_t byteIdx = pos >> 3;
            uint32_t bitOff = static_cast<uint32_t>(pos & 7);
            uint32_t avail = 8u - bitOff;
            uint32_t take = rem < avail ? rem : avail;
            uint32_t shift = avail - take;
            uint32_t mask = (1u << take) - 1u;
            val = (val << take) | ((data_[byteIdx] >> shift) & mask);
            pos += take;
            rem -= take;
        }
        return val;
    }

    uint32_t readBit() noexcept {
        if (bitPos_ >= sizeBits_) {
            overflow_ = true;
            return 0;
        }
        uint32_t v = (data_[bitPos_ >> 3] >> (7u - (bitPos_ & 7u))) & 1u;
        ++bitPos_;
        return v;
    }

    void skipBits(size_t n) noexcept {
        if (n > sizeBits_ - bitPos_) {
            overflow_ = true;
            bitPos_ = sizeBits_;
            return;
        }
        bitPos_ += n;
    }

    void byteAlign() noexcept {
        size_t rem = bitPos_ & 7u;
        if (rem != 0) {
            skipBits(8u - rem);
        }
    }

    // Unsigned Exp-Golomb ue(v) per ITU-T H.264 / H.265.
    uint32_t readUE() noexcept {
        uint32_t zeros = 0;
        while (true) {
            uint32_t bit = readBit();
            if (overflow_) return 0;
            if (bit != 0) break;
            ++zeros;
            if (zeros > 31) {
                overflow_ = true;
                return 0;
            }
        }
        if (zeros == 0) return 0;
        uint32_t suffix = readBits(zeros);
        if (overflow_) return 0;
        return ((1u << zeros) - 1u) + suffix;
    }

    // Signed Exp-Golomb se(v) per ITU-T H.264 / H.265.
    int32_t readSE() noexcept {
        uint32_t code = readUE();
        if (overflow_) return 0;
        if (code == 0) return 0;
        int32_t mag = static_cast<int32_t>((code + 1u) >> 1);
        return (code & 1u) ? mag : -mag;
    }

private:
    const uint8_t* data_ = nullptr;
    size_t sizeBits_ = 0;
    size_t bitPos_ = 0;
    bool overflow_ = false;
};

// Remove H.264 / H.265 emulation prevention bytes (0x00 0x00 0x03 -> 0x00 0x00).
// Bounded by maxOutBytes so parsing a 1 MB slice header only touches ~64 bytes!
inline size_t unescapeEbsp(const uint8_t* src, size_t srcLen, uint8_t* dst, size_t maxOutBytes) noexcept {
    size_t out = 0;
    int zeros = 0;
    for (size_t i = 0; i < srcLen && out < maxOutBytes; ++i) {
        uint8_t b = src[i];
        if (zeros == 2 && b == 0x03 && (i + 1 < srcLen) && src[i + 1] <= 0x03) {
            zeros = 0;
            continue;
        }
        dst[out++] = b;
        if (b == 0x00) {
            ++zeros;
        } else {
            zeros = 0;
        }
    }
    return out;
}

// AV1 LEB128 unsigned integer reader (up to 8 bytes, value <= UINT32_MAX).
inline bool readLeb128(const uint8_t* data, size_t maxLen, uint64_t& outVal, size_t& outBytes) noexcept {
    uint64_t val = 0;
    for (size_t i = 0; i < 8 && i < maxLen; ++i) {
        uint8_t b = data[i];
        val |= static_cast<uint64_t>(b & 0x7Fu) << (i * 7u);
        if ((b & 0x80u) == 0) {
            outVal = val;
            outBytes = i + 1;
            return true;
        }
    }
    return false;
}

inline uint16_t readBE16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

inline uint32_t readBE32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

inline uint64_t readBE64(const uint8_t* p) noexcept {
    return (static_cast<uint64_t>(readBE32(p)) << 32) | readBE32(p + 4);
}

inline void writeBE16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(v & 0xFF));
}

inline void writeBE32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(v & 0xFF));
}

inline void writeBE64(std::vector<uint8_t>& out, uint64_t v) {
    writeBE32(out, static_cast<uint32_t>(v >> 32));
    writeBE32(out, static_cast<uint32_t>(v & 0xFFFFFFFFu));
}

inline void patchBE32(std::vector<uint8_t>& out, size_t offset, uint32_t v) noexcept {
    out[offset + 0] = static_cast<uint8_t>((v >> 24) & 0xFF);
    out[offset + 1] = static_cast<uint8_t>((v >> 16) & 0xFF);
    out[offset + 2] = static_cast<uint8_t>((v >> 8) & 0xFF);
    out[offset + 3] = static_cast<uint8_t>(v & 0xFF);
}

inline void patchBE64(std::vector<uint8_t>& out, size_t offset, uint64_t v) noexcept {
    patchBE32(out, offset, static_cast<uint32_t>(v >> 32));
    patchBE32(out, offset + 4, static_cast<uint32_t>(v & 0xFFFFFFFFu));
}

constexpr uint32_t makeFourCC(char a, char b, char c, char d) noexcept {
    return (static_cast<uint32_t>(static_cast<uint8_t>(a)) << 24) |
           (static_cast<uint32_t>(static_cast<uint8_t>(b)) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(c)) << 8) |
           static_cast<uint32_t>(static_cast<uint8_t>(d));
}

inline void fourccToStr(uint32_t fcc, char out[5]) noexcept {
    out[0] = static_cast<char>((fcc >> 24) & 0xFF);
    out[1] = static_cast<char>((fcc >> 16) & 0xFF);
    out[2] = static_cast<char>((fcc >> 8) & 0xFF);
    out[3] = static_cast<char>(fcc & 0xFF);
    out[4] = '\0';
}

} // namespace dr
