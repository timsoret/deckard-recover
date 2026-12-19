#pragma once

#include "aac_parser.h"
#include "bitreader.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace dr {

struct BoxHeader {
    uint64_t offset = 0;
    uint64_t size = 0;
    uint64_t headerSize = 8;
    uint32_t type = 0;
    bool sizeZeroToEof = false;
    bool truncated = false;

    uint64_t payloadOffset() const noexcept { return offset + headerSize; }
    uint64_t endOffset() const noexcept { return offset + size; }
    uint64_t payloadSize() const noexcept { return size >= headerSize ? (size - headerSize) : 0; }
};

bool readBoxHeader(const uint8_t* data, uint64_t dataLen, uint64_t pos, uint64_t parentEnd, BoxHeader& out) noexcept;
std::vector<BoxHeader> listChildBoxes(const uint8_t* data, uint64_t dataLen, uint64_t start, uint64_t end);

// Parsed H.264 SPS / PPS fields needed for exact slice header & POC parsing.
struct H264SpsInfo {
    uint32_t spsId = 0;
    uint32_t profileIdc = 0;
    uint32_t chromaFormatIdc = 1;
    bool separateColourPlaneFlag = false;
    uint32_t log2MaxFrameNumMinus4 = 0;
    uint32_t picOrderCntType = 0;
    uint32_t log2MaxPicOrderCntLsbMinus4 = 0;
    bool deltaPicOrderAlwaysZeroFlag = false;
    bool frameMbsOnlyFlag = true;
    uint32_t width = 0;
    uint32_t height = 0;
    bool valid = false;
};

struct H264PpsInfo {
    uint32_t ppsId = 0;
    uint32_t spsId = 0;
    bool bottomFieldPicOrderInFramePresentFlag = false;
    bool redundantPicCntPresentFlag = false;
    bool valid = false;
};

// Parsed HEVC SPS / PPS fields needed for exact slice header & POC parsing.
struct HevcSpsInfo {
    uint32_t spsId = 0;
    uint32_t chromaFormatIdc = 1;
    bool separateColourPlaneFlag = false;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t bitDepthLuma = 8;
    uint32_t log2MaxPicOrderCntLsbMinus4 = 0;
    bool valid = false;
};

struct HevcPpsInfo {
    uint32_t ppsId = 0;
    uint32_t spsId = 0;
    bool dependentSliceSegmentsEnabledFlag = false;
    bool outputFlagPresentFlag = false;
    uint32_t numExtraSliceHeaderBits = 0;
    bool valid = false;
};

// Parsed AV1 Sequence Header fields needed for exact Temporal Unit & keyframe parsing.
struct Av1SeqInfo {
    uint8_t seqProfile = 0;
    bool reducedStillPictureHeader = false;
    bool frameIdNumbersPresentFlag = false;
    bool enableOrderHint = false;
    uint8_t orderHintBitsMinus1 = 0;
    bool valid = false;
};

// Automatic byte-invariant fingerprint learned from reference data/telemetry tracks (e.g. Sony rtmd).
struct DataTrackFingerprint {
    uint32_t fixedSize = 0;
    uint32_t checkLen = 0;       // <= 64 bytes
    uint8_t pattern[64] = {};
    uint8_t mask[64] = {};       // 0xFF where byte is constant across reference samples
    uint32_t constantBytes = 0;
    bool valid = false;
};

struct EditListEntry {
    uint64_t segmentDuration = 0;
    int64_t mediaTime = 0;
    int16_t mediaRateInt = 1;
    int16_t mediaRateFrac = 0;
};

struct RefTrackModel {
    uint32_t trackId = 0;
    uint32_t handlerType = 0;    // 'vide', 'soun', 'meta', 'tmcd', etc.
    uint32_t codecFourcc = 0;    // 'avc1', 'hvc1', 'av01', 'apch', 'mp4a', 'twos', 'rtmd', ...
    uint32_t timescale = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t sampleRate = 0;
    uint32_t channels = 0;
    uint32_t bitsPerSample = 0;
    uint32_t pcmBytesPerSample = 0; // channels * bitsPerSample / 8 for PCM tracks

    // Raw boxes preserved verbatim from reference for lossless re-muxing
    std::vector<uint8_t> rawTkhd;
    std::vector<uint8_t> rawMdhd;
    std::vector<uint8_t> rawHdlr;
    std::vector<uint8_t> rawMediaHdr; // vmhd / smhd / nmhd / gmhd
    std::vector<uint8_t> rawDinf;
    std::vector<uint8_t> rawStsd;
    std::vector<EditListEntry> refEdits;

    // Codec configuration
    uint8_t nalLengthSize = 4;
    std::unordered_map<uint32_t, H264SpsInfo> h264Sps;
    std::unordered_map<uint32_t, H264PpsInfo> h264Pps;
    std::unordered_map<uint32_t, HevcSpsInfo> hevcSps;
    std::unordered_map<uint32_t, HevcPpsInfo> hevcPps;
    Av1SeqInfo av1Seq;
    AacConfig aacConfig;
    uint8_t esdsObjectType = 0;
    uint32_t opusPreSkip = 0;
    uint8_t opusChannels = 0;
    uint8_t refOpusToc = 0;
    bool hasRefOpusToc = false;

    // Reference sample table statistics
    uint32_t dominantSampleDelta = 0;
    uint32_t constantSampleSize = 0;
    uint32_t minSampleSize = 0;
    uint32_t maxSampleSize = 0;
    double meanSampleSize = 0.0;
    uint32_t typicalSamplesPerChunk = 1;
    uint64_t firstSampleOffset = 0;
    uint64_t refSampleCount = 0;
    bool refHasCtts = false;
    bool refStartsWithAud = false;
    bool isPcm = false;
    bool isVideo = false;
    bool isAudio = false;
    bool isData = false;
    DataTrackFingerprint dataFingerprint;
};

struct RefContainerModel {
    std::vector<uint8_t> rawFtyp;
    uint32_t majorBrand = 0;
    std::vector<uint32_t> compatBrands;
    uint32_t mvhdTimescale = 1000;
    uint32_t mvhdNextTrackId = 2;
    std::vector<uint8_t> rawMvhd;
    std::vector<RefTrackModel> tracks;
    bool hasMvex = false;
    bool valid = false;
};

// Parse codec-specific parameter sets (used both from stsd and inline in mdat)
bool parseH264SpsRbsp(const uint8_t* nalBytes, size_t len, H264SpsInfo& out) noexcept;
bool parseH264PpsRbsp(const uint8_t* nalBytes, size_t len, H264PpsInfo& out) noexcept;
bool parseHevcSpsRbsp(const uint8_t* nalBytes, size_t len, HevcSpsInfo& out) noexcept;
bool parseHevcPpsRbsp(const uint8_t* nalBytes, size_t len, HevcPpsInfo& out) noexcept;
bool parseAv1SeqHeaderObu(const uint8_t* payload, size_t len, Av1SeqInfo& out) noexcept;

// Parse a complete healthy reference MP4/MOV file into a RefContainerModel.
bool parseReferenceContainer(const uint8_t* data, uint64_t size, RefContainerModel& out, std::string* err = nullptr);

// Synthesize a complete QuickTime ProRes RefContainerModel with ZERO reference file!
struct ProResFrameHeader {
    uint32_t frameSize = 0;
    uint16_t headerSize = 0;
    uint16_t width = 0;
    uint16_t height = 0;
    uint8_t chromaFormat = 2;      // 2=422, 3=444
    uint8_t interlaceMode = 0;     // 0=progressive, 1=TFF, 2=BFF
    uint8_t aspectRatioCode = 0;
    uint8_t frameRateCode = 0;
    uint8_t colorPrimaries = 1;
    uint8_t transferChars = 1;
    uint8_t matrixCoeffs = 1;
    uint8_t alphaChannelType = 0;
    char creatorId[5] = {};
    bool valid = false;
};

bool parseProResFrameHeader(const uint8_t* data, size_t avail, ProResFrameHeader& out) noexcept;
RefContainerModel buildBlindProResModel(const ProResFrameHeader& hdr,
                                        uint32_t inferredFourcc,
                                        uint32_t timescale,
                                        uint32_t frameDelta);

// Recovered sample description for moov synthesis
struct RecoveredSample {
    uint64_t offset = 0;   // Byte offset in source broken file
    uint32_t size = 0;     // Byte size of sample (or total chunk bytes for PCM chunks)
    uint32_t sampleCount = 1; // >1 only for coalesced PCM chunks (size == sampleCount * pcmBytesPerSample)
    uint32_t duration = 0; // Sample delta in track timescale (0 = use dominantSampleDelta)
    int64_t poc = 0;
    uint32_t cttsOffset = 0;
    bool isKeyframe = false;
    bool isIdr = false;
};

struct RecoveredTrack {
    RefTrackModel model;
    std::vector<RecoveredSample> samples;
    uint64_t totalSampleCount = 0;
    uint64_t totalBytes = 0;
    uint64_t keyframeCount = 0;
    uint64_t totalDurationTicks = 0;
    uint32_t elstMediaTime = 0;
    bool hasCtts = false;
};

// Build a complete ISO BMFF / QuickTime `moov` box for recovered tracks.
// Every sample's final file offset is computed as: (sample.offset - sourcePayloadBase) + destPayloadBase.
// Returns the serialized `moov` box bytes and sets outUsedCo64.
std::vector<uint8_t> serializeMoovBox(const RefContainerModel& ref,
                                      const std::vector<RecoveredTrack>& tracks,
                                      uint64_t sourcePayloadBase,
                                      uint64_t destPayloadBase,
                                      bool forceCo64,
                                      bool& outUsedCo64);

// Synthesize a standard `ftyp` box when source has none (e.g. headerless Sony .RSV)
std::vector<uint8_t> buildDefaultFtypBox(uint32_t majorBrand, const std::vector<uint32_t>& compatBrands);

// Fragmented MP4 (fMP4) recovery plan structures
struct TrexDefaults {
    uint32_t trackId = 0;
    uint32_t defaultSampleDescriptionIndex = 1;
    uint32_t defaultSampleDuration = 0;
    uint32_t defaultSampleSize = 0;
    uint32_t defaultSampleFlags = 0;
};

struct RecoveredFragment {
    uint64_t moofOffset = 0;
    uint64_t moofSize = 0;
    uint64_t mdatOffset = 0;
    uint64_t mdatPayloadOffset = 0;
    uint64_t mdatPayloadSize = 0;
    bool trimmed = false;
    std::vector<uint8_t> replacementMoof; // Non-empty only when final fragment was trimmed
    std::vector<uint8_t> replacementMdatHeader; // 8 or 16 bytes when trimmed
};

struct FragmentedRecoveryResult {
    std::vector<uint8_t> ftypBytes;
    std::vector<uint8_t> moovBytes; // Patched mvhd/tkhd durations
    std::vector<RecoveredFragment> fragments;
    std::vector<RecoveredTrack> trackSummaries; // For DrPlanStats reporting
    uint64_t totalRecoveredPayloadBytes = 0;
    double totalDurationSec = 0.0;
    bool valid = false;
};

bool recoverFragmentedMp4(const uint8_t* data,
                          uint64_t fileSize,
                          uint64_t effectiveEnd,
                          FragmentedRecoveryResult& out,
                          std::string* err = nullptr);

} // namespace dr
