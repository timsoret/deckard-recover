#ifndef DECKARD_RECOVER_H
#define DECKARD_RECOVER_H

/*
 * deckard-recover: Clean-room MIT-licensed truncated MP4/MOV/RSV recovery engine.
 *
 * Strictly POD / C-linkage ABI (v1) designed for standalone embedding and for
 * Deckard Player's upcoming DECKARD_PLUGIN_CAP_MEDIA_RECOVERY plugin interface.
 * Zero STL, zero external runtime dependencies, zero allocator sharing across
 * DLL boundaries.
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
  #if defined(DECKARD_RECOVER_BUILD_DLL)
    #define DR_API __declspec(dllexport)
  #elif defined(DECKARD_RECOVER_USE_DLL)
    #define DR_API __declspec(dllimport)
  #else
    #define DR_API
  #endif
#else
  #if defined(DECKARD_RECOVER_BUILD_DLL) || defined(DECKARD_RECOVER_USE_DLL)
    #define DR_API __attribute__((visibility("default")))
  #else
    #define DR_API
  #endif
#endif

#define DR_ABI_VERSION 1u
#define DR_MAX_TRACKS 16u
#define DR_MAX_VIRTUAL_SEGMENTS 64u

typedef enum DrStatus {
    DR_OK                    =  0,
    DR_ERR_INVALID_ARG       = -1,
    DR_ERR_IO                = -2,
    DR_ERR_NOT_RECOVERABLE   = -3,
    DR_ERR_NEEDS_REFERENCE   = -4,
    DR_ERR_REF_INCOMPATIBLE  = -5,
    DR_ERR_CANCELLED         = -6,
    DR_ERR_OUT_OF_MEMORY     = -7,
    DR_ERR_UNSUPPORTED       = -8,
    DR_ERR_INTERNAL          = -9
} DrStatus;

typedef enum DrContainerIssueBits {
    DR_ISSUE_NONE                 = 0u,
    DR_ISSUE_MISSING_MOOV         = 1u << 0,
    DR_ISSUE_TRUNCATED_MOOV       = 1u << 1,
    DR_ISSUE_MISSING_FTYP         = 1u << 2,
    DR_ISSUE_BAD_MDAT_SIZE        = 1u << 3,
    DR_ISSUE_ZERO_FILLED_TAIL     = 1u << 4,
    DR_ISSUE_FRAGMENTED_INCOMPLETE = 1u << 5,
    DR_ISSUE_MIDSTREAM_CORRUPTION = 1u << 6,
    DR_ISSUE_ALREADY_HEALTHY      = 1u << 7
} DrContainerIssueBits;

typedef enum DrRecoveryMode {
    DR_MODE_AUTO           = 0u, /* Blind if ProRes/fMP4, else ref/auto-ref */
    DR_MODE_REFERENCE      = 1u, /* Use explicit referencePathUtf8 */
    DR_MODE_AUTO_REFERENCE = 2u, /* Scan sibling directory for best reference */
    DR_MODE_BLIND          = 3u  /* Zero-reference recovery (ProRes / fMP4) */
} DrRecoveryMode;

typedef struct DrProbeResult {
    uint32_t structSize;            /* sizeof(DrProbeResult) */
    uint32_t abiVersion;            /* DR_ABI_VERSION */
    uint64_t fileSize;
    uint64_t mdatOffset;
    uint64_t mdatPayloadOffset;
    uint64_t mdatDeclaredEnd;
    uint64_t mdatEffectiveEnd;
    uint64_t zeroTailBytes;
    uint32_t issueFlags;            /* Bitmask of DrContainerIssueBits */
    uint32_t isRecoverable;         /* 1 if engine can attempt recovery */
    uint32_t canRecoverBlind;       /* 1 if zero-reference blind recovery supported */
    uint32_t needsReference;        /* 1 if reference file is required */
    uint32_t isFragmented;          /* 1 if fragmented MP4 (mvex/moof) */
    uint32_t moofCount;             /* Complete moof boxes discovered */
    uint32_t proresWidth;           /* Non-zero if ProRes icpf detected */
    uint32_t proresHeight;
    char majorBrand[5];             /* Null-terminated 4CC or empty */
    char detectedProresFourcc[5];   /* e.g. "apch", "apcn", "ap4h" */
    char summary[256];              /* Plain-English diagnostic summary */
} DrProbeResult;

typedef struct DrRefCandidate {
    uint32_t structSize;            /* sizeof(DrRefCandidate) */
    int32_t score;                  /* 0..1000 ranking score */
    uint64_t fileSize;
    uint32_t trackCount;
    uint32_t probedPackets;         /* Valid packets matched during live mdat probe */
    char majorBrand[5];
    char videoCodec[5];
    char audioCodec[5];
    char pathUtf8[512];
    char reason[128];
} DrRefCandidate;

typedef void (*DrProgressFn)(void* userData,
                             double fraction,
                             uint64_t bytesProcessed,
                             uint64_t totalBytes,
                             const char* stageUtf8);

typedef struct DrRecoverOptions {
    uint32_t structSize;            /* sizeof(DrRecoverOptions) */
    uint32_t abiVersion;            /* DR_ABI_VERSION */
    uint32_t mode;                  /* DrRecoveryMode */
    uint32_t preferCo64;            /* 1 = always emit 64-bit co64; 0 = auto (>4GB) */
    uint32_t keepDataTracks;        /* 1 = preserve data/telemetry tracks (e.g. rtmd) */
    uint32_t disableSimd;           /* 1 = force scalar path (for benchmarking/tests) */
    uint64_t maxBadSectorSkipBytes; /* 0 = default (16 MiB) */
    const char* referencePathUtf8;  /* Optional explicit reference path */
    const char* searchDirUtf8;      /* Optional directory override for auto-ref */
    DrProgressFn progressCb;        /* Optional progress callback */
    void* progressUserData;
    volatile int32_t* cancelFlag;   /* Optional atomic cancel flag (non-zero cancels) */
} DrRecoverOptions;

typedef struct DrTrackSummary {
    uint32_t trackId;
    uint32_t timescale;
    uint32_t width;
    uint32_t height;
    uint32_t sampleRate;
    uint32_t channels;
    uint32_t bitsPerSample;
    uint32_t hasBFrames;
    uint64_t sampleCount;
    uint64_t keyframeCount;
    uint64_t totalBytes;
    double durationSec;
    char handlerType[5];            /* "vide", "soun", "meta", "tmcd", etc. */
    char codecFourcc[5];            /* "avc1", "hvc1", "av01", "apch", "mp4a", "twos", etc. */
} DrTrackSummary;

typedef struct DrPlanStats {
    uint32_t structSize;            /* sizeof(DrPlanStats) */
    uint32_t abiVersion;            /* DR_ABI_VERSION */
    uint32_t modeUsed;              /* Actual DrRecoveryMode used */
    uint32_t issueFlags;            /* Detected issues (including midstream corruption) */
    uint32_t trackCount;
    uint32_t badSectorCount;
    uint32_t isFragmentedPlan;      /* 1 if recovered via fMP4 fragment trimmer */
    uint32_t usedCo64;
    uint64_t inputFileSize;
    uint64_t scannedBytes;
    uint64_t recoveredPayloadBytes;
    uint64_t skippedGarbageBytes;
    uint64_t zeroTailBytes;
    double durationSec;
    double recoveryTimeMs;
    double throughputMBps;
    char simdBackend[16];           /* "AVX2" or "Scalar" */
    char referenceUsedUtf8[512];
    char errorMessage[256];
    DrTrackSummary tracks[DR_MAX_TRACKS];
} DrPlanStats;

typedef enum DrVirtualSegmentKind {
    DR_VSEG_MEMORY = 0u,            /* Bytes served from in-memory buffer */
    DR_VSEG_FILE   = 1u             /* Bytes served zero-copy from source file */
} DrVirtualSegmentKind;

typedef struct DrVirtualSegment {
    uint32_t kind;                  /* DrVirtualSegmentKind */
    uint32_t reserved;
    uint64_t virtualOffset;         /* Byte offset in synthesized virtual MP4 */
    uint64_t length;                /* Byte length of segment */
    uint64_t sourceFileOffset;      /* Valid when kind == DR_VSEG_FILE */
    const uint8_t* memoryPtr;       /* Valid when kind == DR_VSEG_MEMORY */
} DrVirtualSegment;

/* Opaque handles */
typedef struct DrPlan DrPlan;
typedef struct DrVirtualFile DrVirtualFile;

/* Helper to initialize options with safe defaults */
static inline void dr_recover_options_init(DrRecoverOptions* opts) {
    if (!opts) return;
    opts->structSize = (uint32_t)sizeof(DrRecoverOptions);
    opts->abiVersion = DR_ABI_VERSION;
    opts->mode = DR_MODE_AUTO;
    opts->preferCo64 = 0u;
    opts->keepDataTracks = 1u;
    opts->disableSimd = 0u;
    opts->maxBadSectorSkipBytes = 16u * 1024u * 1024u;
    opts->referencePathUtf8 = NULL;
    opts->searchDirUtf8 = NULL;
    opts->progressCb = NULL;
    opts->progressUserData = NULL;
    opts->cancelFlag = NULL;
}

/* Status code to plain-English string */
DR_API const char* dr_status_string(DrStatus status);

/* Runtime SIMD detection query ("AVX2" or "Scalar") */
DR_API const char* dr_detect_simd_backend(void);

/* Probe a broken or healthy MP4/MOV/RSV file without copying any data */
DR_API DrStatus dr_probe_file(const char* brokenPathUtf8,
                              DrProbeResult* outResult);

/* Scan sibling directory and rank healthy reference files matching brokenPathUtf8 */
DR_API DrStatus dr_find_reference(const char* brokenPathUtf8,
                                  const char* searchDirOrNull,
                                  DrRefCandidate* outCandidates,
                                  uint32_t maxCandidates,
                                  uint32_t* outCount);

/* Analyze broken file and compute full recovery plan (zero bytes written to disk) */
DR_API DrStatus dr_recover_plan(const char* brokenPathUtf8,
                                const DrRecoverOptions* options,
                                DrPlan** outPlan);

/* Retrieve detailed statistics and track table from a recovery plan */
DR_API DrStatus dr_plan_get_stats(const DrPlan* plan,
                                  DrPlanStats* outStats);

/* Destroy a recovery plan and free all associated memory */
DR_API void dr_plan_destroy(DrPlan* plan);

/*
 * Build an in-memory fast-start virtual MP4/MOV view (moov before mdat) so a
 * media player can open, preview, and scrub a multi-gigabyte broken recording
 * immediately with ZERO bytes copied to disk.
 */
DR_API DrStatus dr_build_virtual_moov(const DrPlan* plan,
                                      DrVirtualFile** outVirtualFile);

/* Total virtual file size in bytes */
DR_API uint64_t dr_virtual_file_size(const DrVirtualFile* vf);

/* Inspect raw segment map (MEMORY prefix/moov segments + FILE zero-copy mdat segments) */
DR_API DrStatus dr_virtual_get_segments(const DrVirtualFile* vf,
                                        const DrVirtualSegment** outSegments,
                                        uint32_t* outCount);

/* Direct pointer to synthesized moov box bytes inside the virtual file */
DR_API DrStatus dr_virtual_get_moov_bytes(const DrVirtualFile* vf,
                                          const uint8_t** outData,
                                          size_t* outSize);

/*
 * Random-access read from the virtual MP4/MOV file at any 64-bit virtualOffset.
 * Seamlessly serves synthesized headers/moov from RAM and media payloads directly
 * from the source file on disk (ideal backend for custom AVIOContext).
 */
DR_API DrStatus dr_virtual_read(const DrVirtualFile* vf,
                                uint64_t virtualOffset,
                                uint8_t* dst,
                                size_t len,
                                size_t* outBytesRead);

/* Destroy a virtual file handle */
DR_API void dr_virtual_file_destroy(DrVirtualFile* vf);

/*
 * Lossless non-destructive repaired-file exporter.
 * Writes fast-start MP4/MOV with 64-bit co64 support without modifying the broken input.
 */
DR_API DrStatus dr_write_repaired_file(const DrPlan* plan,
                                       const char* outputPathUtf8,
                                       DrProgressFn progressCb,
                                       void* progressUserData,
                                       volatile int32_t* cancelFlag);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* DECKARD_RECOVER_H */
