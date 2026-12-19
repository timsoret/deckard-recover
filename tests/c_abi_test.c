/*
 * Pure C11 ABI smoke and virtual-moov verification test for deckard_recover.
 * Links against the shared library (DECKARD_RECOVER_USE_DLL) to validate
 * symbol visibility, strict C header compatibility, and zero-copy virtual reads.
 */

#include "deckard_recover.h"

#include <stdio.h>
#include <string.h>

int main(int argc, char** argv) {
    const char* simd = dr_detect_simd_backend();
    if (!simd || simd[0] == '\0') {
        fprintf(stderr, "dr_detect_simd_backend returned empty string\n");
        return 1;
    }
    if (strcmp(dr_status_string(DR_OK), "OK") != 0) {
        fprintf(stderr, "dr_status_string(DR_OK) mismatch\n");
        return 1;
    }

    DrProbeResult probe;
    if (dr_probe_file(NULL, &probe) != DR_ERR_INVALID_ARG) {
        fprintf(stderr, "Expected DR_ERR_INVALID_ARG for NULL path\n");
        return 1;
    }
    if (dr_probe_file("__nonexistent_deckard_recover_test__.mp4", &probe) != DR_ERR_IO) {
        fprintf(stderr, "Expected DR_ERR_IO for missing file\n");
        return 1;
    }

    if (argc < 2) {
        printf("C ABI smoke OK (simd=%s)\n", simd);
        return 0;
    }

    const char* brokenPath = argv[1];
    const char* refPath = (argc >= 3) ? argv[2] : NULL;

    DrStatus st = dr_probe_file(brokenPath, &probe);
    if (st != DR_OK || probe.structSize != sizeof(DrProbeResult) || probe.abiVersion != DR_ABI_VERSION) {
        fprintf(stderr, "dr_probe_file failed: %s\n", dr_status_string(st));
        return 1;
    }

    DrRecoverOptions opts;
    dr_recover_options_init(&opts);
    if (refPath && refPath[0] != '\0') {
        opts.mode = DR_MODE_REFERENCE;
        opts.referencePathUtf8 = refPath;
    } else {
        opts.mode = DR_MODE_BLIND;
    }

    DrPlan* plan = NULL;
    st = dr_recover_plan(brokenPath, &opts, &plan);
    if (st != DR_OK || !plan) {
        fprintf(stderr, "dr_recover_plan failed: %s\n", dr_status_string(st));
        return 1;
    }

    DrPlanStats stats;
    st = dr_plan_get_stats(plan, &stats);
    if (st != DR_OK || stats.trackCount == 0 || stats.recoveredPayloadBytes == 0) {
        fprintf(stderr, "dr_plan_get_stats returned invalid stats\n");
        dr_plan_destroy(plan);
        return 1;
    }

    DrVirtualFile* vf = NULL;
    st = dr_build_virtual_moov(plan, &vf);
    if (st != DR_OK || !vf) {
        fprintf(stderr, "dr_build_virtual_moov failed: %s\n", dr_status_string(st));
        dr_plan_destroy(plan);
        return 1;
    }

    uint64_t vSize = dr_virtual_file_size(vf);
    const DrVirtualSegment* segs = NULL;
    uint32_t segCount = 0;
    const uint8_t* moovData = NULL;
    size_t moovSize = 0;

    if (dr_virtual_get_segments(vf, &segs, &segCount) != DR_OK || segCount == 0 || !segs) {
        fprintf(stderr, "dr_virtual_get_segments failed\n");
        dr_virtual_file_destroy(vf);
        dr_plan_destroy(plan);
        return 1;
    }
    if (dr_virtual_get_moov_bytes(vf, &moovData, &moovSize) != DR_OK || moovSize < 16 || !moovData) {
        fprintf(stderr, "dr_virtual_get_moov_bytes failed\n");
        dr_virtual_file_destroy(vf);
        dr_plan_destroy(plan);
        return 1;
    }
    if (memcmp(moovData + 4, "moov", 4) != 0) {
        fprintf(stderr, "Synthesized moov FourCC mismatch\n");
        dr_virtual_file_destroy(vf);
        dr_plan_destroy(plan);
        return 1;
    }

    uint8_t head[16];
    size_t got = 0;
    if (dr_virtual_read(vf, 0, head, sizeof(head), &got) != DR_OK || got != 16 ||
        memcmp(head + 4, "ftyp", 4) != 0) {
        fprintf(stderr, "dr_virtual_read head check failed\n");
        dr_virtual_file_destroy(vf);
        dr_plan_destroy(plan);
        return 1;
    }

    if (segCount >= 2 && segs[0].length >= 16 && vSize >= segs[0].length + 16) {
        uint8_t straddle[32];
        if (dr_virtual_read(vf, segs[0].length - 16, straddle, sizeof(straddle), &got) != DR_OK || got != 32) {
            fprintf(stderr, "dr_virtual_read straddle check failed\n");
            dr_virtual_file_destroy(vf);
            dr_plan_destroy(plan);
            return 1;
        }
    }

    printf("C ABI virtual moov OK (simd=%s, tracks=%u, moov=%zu B, virtualSize=%llu B, segments=%u)\n",
           simd, stats.trackCount, moovSize, (unsigned long long)vSize, segCount);

    dr_virtual_file_destroy(vf);
    dr_plan_destroy(plan);
    return 0;
}
