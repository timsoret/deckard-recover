#pragma once

#include "../include/deckard_recover.h"
#include "bmff.h"
#include "scanners.h"

#include <memory>
#include <string>
#include <vector>

namespace dr {

struct PlanImpl {
    std::string sourcePathUtf8;
    std::string referencePathUtf8;
    DrPlanStats stats{};
    DrProbeResult probe{};

    bool isFragmented = false;
    bool preferCo64 = false;

    // Standard recovery payload
    RefContainerModel containerModel;
    std::vector<RecoveredTrack> tracks;
    uint64_t sourcePayloadBase = 0;
    uint64_t sourcePayloadEnd = 0;

    // Fragmented MP4 recovery payload
    FragmentedRecoveryResult fragResult;
};

struct VirtualFileImpl {
    std::string sourcePathUtf8;
    MappedFile sourceMap;
    std::vector<std::vector<uint8_t>> memBuffers; // Owns memory for DR_VSEG_MEMORY segments
    std::vector<uint8_t> moovSnapshot;            // Direct moov box copy for dr_virtual_get_moov_bytes
    std::vector<DrVirtualSegment> segments;
    uint64_t totalSize = 0;
};

DrStatus probeFileImpl(const std::string& pathUtf8, DrProbeResult& out);

DrStatus findReferenceImpl(const std::string& brokenPathUtf8,
                           const std::string& searchDirUtf8,
                           std::vector<DrRefCandidate>& outCandidates);

DrStatus buildRecoveryPlanImpl(const std::string& brokenPathUtf8,
                               const DrRecoverOptions& opts,
                               std::unique_ptr<PlanImpl>& outPlan);

DrStatus buildVirtualFileImpl(const PlanImpl& plan,
                              std::unique_ptr<VirtualFileImpl>& outVf);

DrStatus readVirtualFileImpl(const VirtualFileImpl& vf,
                             uint64_t virtualOffset,
                             uint8_t* dst,
                             size_t len,
                             size_t& outBytesRead);

DrStatus writeRepairedFileImpl(const PlanImpl& plan,
                               const std::string& outputPathUtf8,
                               DrProgressFn progressCb,
                               void* progressUserData,
                               volatile int32_t* cancelFlag);

} // namespace dr
