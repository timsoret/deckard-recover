#pragma once

#include "bmff.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace dr {

// 64-bit cross-platform read-only memory-mapped file (handles >4 GB cleanly).
class MappedFile {
public:
    MappedFile() = default;
    ~MappedFile();

    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;
    MappedFile(MappedFile&& other) noexcept;
    MappedFile& operator=(MappedFile&& other) noexcept;

    bool open(const std::string& pathUtf8, std::string* err = nullptr);
    void close() noexcept;

    const uint8_t* data() const noexcept { return data_; }
    uint64_t size() const noexcept { return size_; }
    bool isOpen() const noexcept { return opened_; }

private:
    const uint8_t* data_ = nullptr;
    uint64_t size_ = 0;
    bool opened_ = false;
#if defined(_WIN32)
    void* fileHandle_ = nullptr;
    void* mapHandle_ = nullptr;
#else
    int fd_ = -1;
#endif
};

// Runtime CPUID SIMD detection
bool cpuHasAvx2() noexcept;
const char* simdBackendName(bool allowSimd) noexcept;

// Atomic cancel query and Windows SEH in-page I/O fault guards
bool isCancelRequested(volatile int32_t* cancelFlag) noexcept;
bool safeMemcpyFromMapped(void* dst, const void* src, size_t len) noexcept;
bool callWithInPageErrorGuard(void (*fn)(void*), void* ctx) noexcept;

// High-speed SIMD-accelerated (AVX2 + scalar fallback) memory scanners
uint64_t simdFindFourCC(const uint8_t* data, uint64_t len, uint64_t startOffset, uint32_t fourccBE, bool useSimd) noexcept;
uint64_t simdFindLastNonZero(const uint8_t* data, uint64_t len, bool useSimd) noexcept;
uint64_t simdFindBytePair(const uint8_t* data, uint64_t len, uint64_t startOffset, uint8_t b0, uint8_t b1, bool useSimd) noexcept;

// Parsed single video/audio/data packet result
struct ParsedPacket {
    uint32_t size = 0;
    int32_t poc = 0;
    int32_t pocLsb = 0;
    uint32_t maxPocLsb = 0;
    uint32_t frameNum = 0;
    uint8_t nalRefIdc = 0;
    uint8_t hevcNalType = 0;
    uint8_t hevcTemporalId = 0;
    uint8_t pocType = 0;
    bool isKeyframe = false;
    bool isIdr = false;
    bool valid = false;
};

// Individual codec packet parsers (exposed for live reference probing & unit tests)
bool parseH264AccessUnit(const uint8_t* data, uint64_t end, uint64_t pos, RefTrackModel& trk, ParsedPacket& out);
bool parseHevcAccessUnit(const uint8_t* data, uint64_t end, uint64_t pos, RefTrackModel& trk, ParsedPacket& out);
bool parseAv1TemporalUnit(const uint8_t* data, uint64_t end, uint64_t pos, RefTrackModel& trk, ParsedPacket& out) noexcept;
bool parseProResPacket(const uint8_t* data, uint64_t end, uint64_t pos, ParsedPacket& out, ProResFrameHeader* outHdr = nullptr) noexcept;
bool parseAc3Packet(const uint8_t* data, uint64_t end, uint64_t pos, ParsedPacket& out) noexcept;
bool parseMp3Packet(const uint8_t* data, uint64_t end, uint64_t pos, ParsedPacket& out) noexcept;
bool matchDataTrackPacket(const uint8_t* data, uint64_t end, uint64_t pos, const RefTrackModel& trk, ParsedPacket& out) noexcept;

// Progress callback invoked periodically during mdat scan
using ScanProgressFn = std::function<void(uint64_t bytesProcessed, uint64_t totalBytes)>;

struct ScanResult {
    std::vector<RecoveredTrack> tracks;
    uint64_t scannedBytes = 0;
    uint64_t recoveredPayloadBytes = 0;
    uint64_t skippedGarbageBytes = 0;
    uint32_t badSectorCount = 0;
    bool cancelled = false;
    bool ok = false;
    std::string error;
};

// Reference-guided full mdat scanner (handles H.264, HEVC, AV1, ProRes, AAC, Opus, AC-3, MP3, PCM, telemetry)
ScanResult scanMdatWithReference(const uint8_t* data,
                                 uint64_t fileSize,
                                 uint64_t mdatPayloadStart,
                                 uint64_t effectiveEnd,
                                 uint64_t lastNonZeroEnd,
                                 const RefContainerModel& refModel,
                                 bool keepDataTracks,
                                 bool useSimd,
                                 uint64_t maxBadSectorSkipBytes,
                                 const ScanProgressFn& progressCb,
                                 volatile int32_t* cancelFlag);

// Blind zero-reference Apple ProRes AVX2 scanner
ScanResult scanMdatBlindProRes(const uint8_t* data,
                               uint64_t fileSize,
                               uint64_t mdatPayloadStart,
                               uint64_t effectiveEnd,
                               bool useSimd,
                               RefContainerModel& outSynthesizedModel,
                               const ScanProgressFn& progressCb,
                               volatile int32_t* cancelFlag);

// Fast bounded probe (~64 KB) scoring how well a reference container matches a broken mdat
uint32_t probeReferenceAgainstMdat(const uint8_t* data,
                                   uint64_t fileSize,
                                   uint64_t effectiveEnd,
                                   uint64_t mdatPayloadStart,
                                   const RefContainerModel& refModel);

// Recompute exact B-frame CTTS and ELST media_time from parsed POC values
void computeVideoCttsAndElst(RecoveredTrack& track);

} // namespace dr
