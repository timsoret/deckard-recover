#include "../include/deckard_recover.h"
#include "recovery_engine.h"

#include <cstring>
#include <new>

struct DrPlan {
    std::unique_ptr<dr::PlanImpl> impl;
};

struct DrVirtualFile {
    std::unique_ptr<dr::VirtualFileImpl> impl;
};

extern "C" {

DR_API const char* dr_status_string(DrStatus status) {
    switch (status) {
        case DR_OK:                   return "OK";
        case DR_ERR_INVALID_ARG:      return "Invalid argument";
        case DR_ERR_IO:               return "I/O error";
        case DR_ERR_NOT_RECOVERABLE:  return "File is not recoverable";
        case DR_ERR_NEEDS_REFERENCE:  return "Matching reference file required";
        case DR_ERR_REF_INCOMPATIBLE: return "Reference file is invalid or incompatible";
        case DR_ERR_CANCELLED:        return "Operation cancelled";
        case DR_ERR_OUT_OF_MEMORY:    return "Out of memory";
        case DR_ERR_UNSUPPORTED:      return "Unsupported container or codec";
        case DR_ERR_INTERNAL:         return "Internal error";
        default:                      return "Unknown status";
    }
}

DR_API const char* dr_detect_simd_backend(void) {
    return dr::simdBackendName(true);
}

DR_API DrStatus dr_probe_file(const char* brokenPathUtf8, DrProbeResult* outResult) {
    if (!brokenPathUtf8 || !outResult) return DR_ERR_INVALID_ARG;
    try {
        return dr::probeFileImpl(brokenPathUtf8, *outResult);
    } catch (const std::bad_alloc&) {
        return DR_ERR_OUT_OF_MEMORY;
    } catch (...) {
        return DR_ERR_INTERNAL;
    }
}

DR_API DrStatus dr_find_reference(const char* brokenPathUtf8,
                                  const char* searchDirOrNull,
                                  DrRefCandidate* outCandidates,
                                  uint32_t maxCandidates,
                                  uint32_t* outCount) {
    if (!brokenPathUtf8 || !outCount) return DR_ERR_INVALID_ARG;
    if (maxCandidates > 0 && !outCandidates) return DR_ERR_INVALID_ARG;
    *outCount = 0;
    try {
        std::vector<DrRefCandidate> cands;
        DrStatus st = dr::findReferenceImpl(brokenPathUtf8, searchDirOrNull ? searchDirOrNull : "", cands);
        if (st != DR_OK) return st;
        uint32_t n = static_cast<uint32_t>(cands.size());
        if (n > maxCandidates) n = maxCandidates;
        for (uint32_t i = 0; i < n; ++i) {
            outCandidates[i] = cands[i];
        }
        *outCount = n;
        return DR_OK;
    } catch (const std::bad_alloc&) {
        return DR_ERR_OUT_OF_MEMORY;
    } catch (...) {
        return DR_ERR_INTERNAL;
    }
}

DR_API DrStatus dr_recover_plan(const char* brokenPathUtf8,
                                const DrRecoverOptions* options,
                                DrPlan** outPlan) {
    if (!brokenPathUtf8 || !outPlan) return DR_ERR_INVALID_ARG;
    *outPlan = nullptr;
    DrRecoverOptions localOpts{};
    if (options) {
        if (options->structSize != sizeof(DrRecoverOptions) ||
            options->abiVersion != DR_ABI_VERSION ||
            options->mode > DR_MODE_BLIND) {
            return DR_ERR_INVALID_ARG;
        }
        localOpts = *options;
    } else {
        dr_recover_options_init(&localOpts);
    }
    try {
        std::unique_ptr<dr::PlanImpl> impl;
        DrStatus st = dr::buildRecoveryPlanImpl(brokenPathUtf8, localOpts, impl);
        if (st != DR_OK) return st;
        auto* handle = new DrPlan{std::move(impl)};
        *outPlan = handle;
        return DR_OK;
    } catch (const std::bad_alloc&) {
        return DR_ERR_OUT_OF_MEMORY;
    } catch (...) {
        return DR_ERR_INTERNAL;
    }
}

DR_API DrStatus dr_plan_get_stats(const DrPlan* plan, DrPlanStats* outStats) {
    if (!plan || !plan->impl || !outStats) return DR_ERR_INVALID_ARG;
    *outStats = plan->impl->stats;
    return DR_OK;
}

DR_API void dr_plan_destroy(DrPlan* plan) {
    delete plan;
}

DR_API DrStatus dr_build_virtual_moov(const DrPlan* plan, DrVirtualFile** outVirtualFile) {
    if (!plan || !plan->impl || !outVirtualFile) return DR_ERR_INVALID_ARG;
    *outVirtualFile = nullptr;
    try {
        std::unique_ptr<dr::VirtualFileImpl> impl;
        DrStatus st = dr::buildVirtualFileImpl(*plan->impl, impl);
        if (st != DR_OK) return st;
        *outVirtualFile = new DrVirtualFile{std::move(impl)};
        return DR_OK;
    } catch (const std::bad_alloc&) {
        return DR_ERR_OUT_OF_MEMORY;
    } catch (...) {
        return DR_ERR_INTERNAL;
    }
}

DR_API uint64_t dr_virtual_file_size(const DrVirtualFile* vf) {
    if (!vf || !vf->impl) return 0;
    return vf->impl->totalSize;
}

DR_API DrStatus dr_virtual_get_segments(const DrVirtualFile* vf,
                                        const DrVirtualSegment** outSegments,
                                        uint32_t* outCount) {
    if (!vf || !vf->impl || !outSegments || !outCount) return DR_ERR_INVALID_ARG;
    *outSegments = vf->impl->segments.data();
    *outCount = static_cast<uint32_t>(vf->impl->segments.size());
    return DR_OK;
}

DR_API DrStatus dr_virtual_get_moov_bytes(const DrVirtualFile* vf,
                                          const uint8_t** outData,
                                          size_t* outSize) {
    if (!vf || !vf->impl || !outData || !outSize) return DR_ERR_INVALID_ARG;
    *outData = vf->impl->moovSnapshot.data();
    *outSize = vf->impl->moovSnapshot.size();
    return DR_OK;
}

DR_API DrStatus dr_virtual_read(const DrVirtualFile* vf,
                                uint64_t virtualOffset,
                                uint8_t* dst,
                                size_t len,
                                size_t* outBytesRead) {
    if (!vf || !vf->impl || !outBytesRead) return DR_ERR_INVALID_ARG;
    *outBytesRead = 0;
    try {
        return dr::readVirtualFileImpl(*vf->impl, virtualOffset, dst, len, *outBytesRead);
    } catch (const std::bad_alloc&) {
        return DR_ERR_OUT_OF_MEMORY;
    } catch (...) {
        return DR_ERR_INTERNAL;
    }
}

DR_API void dr_virtual_file_destroy(DrVirtualFile* vf) {
    delete vf;
}

DR_API DrStatus dr_write_repaired_file(const DrPlan* plan,
                                       const char* outputPathUtf8,
                                       DrProgressFn progressCb,
                                       void* progressUserData,
                                       volatile int32_t* cancelFlag) {
    if (!plan || !plan->impl || !outputPathUtf8) return DR_ERR_INVALID_ARG;
    try {
        return dr::writeRepairedFileImpl(*plan->impl, outputPathUtf8, progressCb, progressUserData, cancelFlag);
    } catch (const std::bad_alloc&) {
        return DR_ERR_OUT_OF_MEMORY;
    } catch (...) {
        return DR_ERR_INTERNAL;
    }
}

} // extern "C"
