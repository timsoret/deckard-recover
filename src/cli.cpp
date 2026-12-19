#include "../include/deckard_recover.h"
#include "aac_parser.h"
#include "bmff.h"
#include "scanners.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

#if defined(_WIN32)
  #include <fcntl.h>
  #include <io.h>
#endif

namespace {

void printUsage() {
    std::cout
        << "deckard-recover - Clean-room truncated MP4/MOV/RSV recovery engine (MIT)\n"
        << "SIMD backend: " << dr_detect_simd_backend() << "\n\n"
        << "Usage:\n"
        << "  deckard-recover probe <broken-file>\n"
        << "  deckard-recover find-ref <broken-file> [--dir <search-dir>]\n"
        << "  deckard-recover recover <broken-file> [options]\n"
        << "  deckard-recover aac-selftest <healthy-aac-mp4>\n\n"
        << "Recover options:\n"
        << "  -o, --output <path>       Write lossless repaired MP4/MOV to disk\n"
        << "  --ref <path>              Use explicit healthy reference file\n"
        << "  --auto-ref                Auto-match sibling reference in same directory\n"
        << "  --dir <path>              Search directory override for --auto-ref\n"
        << "  --blind                   Force zero-reference recovery (ProRes / fMP4)\n"
        << "  --co64                    Always emit 64-bit co64 chunk offsets\n"
        << "  --no-data                 Drop non-AV telemetry/data tracks (e.g. rtmd)\n"
        << "  --scalar                  Disable AVX2 SIMD (benchmark comparison)\n"
        << "  --virtual-moov-test       Build and verify zero-copy virtual moov in RAM\n"
        << "  --virtual-stream          Write virtual fast-start MP4 to stdout (pipe to ffmpeg)\n"
        << "  --bench <runs>            Benchmark plan + virtual moov median over N runs\n";
}

std::string formatIssues(uint32_t flags) {
    if (flags == DR_ISSUE_NONE) return "none";
    std::string out;
    auto add = [&](uint32_t bit, const char* name) {
        if (flags & bit) {
            if (!out.empty()) out += ", ";
            out += name;
        }
    };
    add(DR_ISSUE_ALREADY_HEALTHY, "already-healthy");
    add(DR_ISSUE_MISSING_MOOV, "missing-moov");
    add(DR_ISSUE_TRUNCATED_MOOV, "truncated-moov");
    add(DR_ISSUE_MISSING_FTYP, "missing-ftyp");
    add(DR_ISSUE_BAD_MDAT_SIZE, "bad-mdat-size");
    add(DR_ISSUE_ZERO_FILLED_TAIL, "zero-filled-tail");
    add(DR_ISSUE_FRAGMENTED_INCOMPLETE, "fragmented-incomplete");
    add(DR_ISSUE_MIDSTREAM_CORRUPTION, "midstream-corruption");
    return out;
}

int cmdProbe(const char* path) {
    DrProbeResult pr{};
    DrStatus st = dr_probe_file(path, &pr);
    if (st != DR_OK) {
        std::cerr << "Probe error: " << dr_status_string(st) << " (" << pr.summary << ")\n";
        return 1;
    }
    std::cout << "File:             " << path << "\n";
    std::cout << "Size:             " << pr.fileSize << " bytes\n";
    std::cout << "Major brand:      " << (pr.majorBrand[0] ? pr.majorBrand : "(none)") << "\n";
    std::cout << "mdat offset:      " << pr.mdatOffset << " (payload @" << pr.mdatPayloadOffset
              << " .. " << pr.mdatEffectiveEnd << ")\n";
    std::cout << "Zero tail:        " << pr.zeroTailBytes << " bytes\n";
    std::cout << "Issues:           " << formatIssues(pr.issueFlags) << "\n";
    std::cout << "Recoverable:      " << (pr.isRecoverable ? "yes" : "no") << "\n";
    std::cout << "Blind recovery:   " << (pr.canRecoverBlind ? "yes" : "no") << "\n";
    std::cout << "Needs reference:  " << (pr.needsReference ? "yes" : "no") << "\n";
    if (pr.isFragmented) {
        std::cout << "Fragmented MP4:   yes (" << pr.moofCount << " moof boxes)\n";
    }
    if (pr.proresWidth > 0) {
        std::cout << "Detected ProRes:  " << pr.detectedProresFourcc << " "
                  << pr.proresWidth << "x" << pr.proresHeight << "\n";
    }
    std::cout << "Summary:          " << pr.summary << "\n";
    return 0;
}

int cmdFindRef(const char* brokenPath, const char* searchDir) {
    std::vector<DrRefCandidate> cands(32);
    uint32_t count = 0;
    DrStatus st = dr_find_reference(brokenPath, searchDir, cands.data(), static_cast<uint32_t>(cands.size()), &count);
    if (st != DR_OK) {
        std::cerr << "find-ref error: " << dr_status_string(st) << "\n";
        return 1;
    }
    std::cout << "Found " << count << " healthy candidate(s):\n";
    for (uint32_t i = 0; i < count; ++i) {
        const auto& c = cands[i];
        std::cout << "  [" << (i + 1) << "] score=" << c.score
                  << " probed=" << c.probedPackets
                  << " brand=" << (c.majorBrand[0] ? c.majorBrand : "----")
                  << " vid=" << (c.videoCodec[0] ? c.videoCodec : "----")
                  << " aud=" << (c.audioCodec[0] ? c.audioCodec : "----")
                  << " | " << c.pathUtf8
                  << " (" << c.reason << ")\n";
    }
    return count > 0 ? 0 : 2;
}

int cmdAacSelfTest(const char* mp4Path) {
    dr::MappedFile mf;
    std::string err;
    if (!mf.open(mp4Path, &err)) {
        std::cerr << "Failed to open " << mp4Path << ": " << err << "\n";
        return 1;
    }
    dr::RefContainerModel model;
    if (!dr::parseReferenceContainer(mf.data(), mf.size(), model, &err)) {
        std::cerr << "Failed to parse MP4: " << err << "\n";
        return 1;
    }
    // Extract exact ground-truth AAC sample offsets & sizes from moov stbl
    auto top = dr::listChildBoxes(mf.data(), mf.size(), 0, mf.size());
    uint64_t totalChecked = 0;
    uint64_t exactMatched = 0;
    uint64_t mismatches = 0;

    for (const auto& b : top) {
        if (b.type != dr::makeFourCC('m','o','o','v')) continue;
        auto mc = dr::listChildBoxes(mf.data(), mf.size(), b.payloadOffset(), b.endOffset());
        size_t trkIdx = 0;
        for (const auto& tc : mc) {
            if (tc.type != dr::makeFourCC('t','r','a','k')) continue;
            if (trkIdx >= model.tracks.size()) break;
            const auto& tm = model.tracks[trkIdx++];
            if (tm.codecFourcc != dr::makeFourCC('m','p','4','a') || !tm.aacConfig.valid) continue;

            // Walk stbl
            std::vector<uint32_t> sizes;
            std::vector<uint64_t> chunkOffs;
            struct Stsc { uint32_t fc; uint32_t spc; };
            std::vector<Stsc> stsc;

            auto trkc = dr::listChildBoxes(mf.data(), mf.size(), tc.payloadOffset(), tc.endOffset());
            for (const auto& x : trkc) {
                if (x.type != dr::makeFourCC('m','d','i','a')) continue;
                for (const auto& y : dr::listChildBoxes(mf.data(), mf.size(), x.payloadOffset(), x.endOffset())) {
                    if (y.type != dr::makeFourCC('m','i','n','f')) continue;
                    for (const auto& z : dr::listChildBoxes(mf.data(), mf.size(), y.payloadOffset(), y.endOffset())) {
                        if (z.type != dr::makeFourCC('s','t','b','l')) continue;
                        for (const auto& s : dr::listChildBoxes(mf.data(), mf.size(), z.payloadOffset(), z.endOffset())) {
                            const uint8_t* p = mf.data() + s.payloadOffset();
                            const uint64_t plen = s.payloadSize();
                            if (s.type == dr::makeFourCC('s','t','s','z') && plen >= 12) {
                                constexpr uint32_t kMaxSelfTestSamples = 10000000u;
                                uint32_t csz = dr::readBE32(p + 4);
                                uint32_t cnt = dr::readBE32(p + 8);
                                uint64_t maxBySize = csz ? (mf.size() / csz) : ((plen - 12) / 4);
                                uint32_t lim = static_cast<uint32_t>(std::min<uint64_t>({
                                    static_cast<uint64_t>(cnt), maxBySize, static_cast<uint64_t>(kMaxSelfTestSamples)
                                }));
                                sizes.resize(lim);
                                for (uint32_t i = 0; i < lim; ++i) {
                                    sizes[i] = csz ? csz : dr::readBE32(p + 12 + static_cast<size_t>(i) * 4);
                                }
                            } else if (s.type == dr::makeFourCC('s','t','c','o') && plen >= 8) {
                                uint32_t cnt = dr::readBE32(p + 4);
                                uint32_t lim = static_cast<uint32_t>(std::min<uint64_t>(cnt, (plen - 8) / 4));
                                chunkOffs.resize(lim);
                                for (uint32_t i = 0; i < lim; ++i) {
                                    chunkOffs[i] = dr::readBE32(p + 8 + static_cast<size_t>(i) * 4);
                                }
                            } else if (s.type == dr::makeFourCC('c','o','6','4') && plen >= 8) {
                                uint32_t cnt = dr::readBE32(p + 4);
                                uint32_t lim = static_cast<uint32_t>(std::min<uint64_t>(cnt, (plen - 8) / 8));
                                chunkOffs.resize(lim);
                                for (uint32_t i = 0; i < lim; ++i) {
                                    chunkOffs[i] = dr::readBE64(p + 8 + static_cast<size_t>(i) * 8);
                                }
                            } else if (s.type == dr::makeFourCC('s','t','s','c') && plen >= 8) {
                                uint32_t cnt = dr::readBE32(p + 4);
                                for (uint32_t i = 0; i < cnt && 8 + (i + 1) * 12ULL <= plen; ++i) {
                                    size_t off = 8 + static_cast<size_t>(i) * 12;
                                    stsc.push_back({dr::readBE32(p + off), dr::readBE32(p + off + 4)});
                                }
                            }
                        }
                    }
                }
            }

            // Expand chunks -> samples and test parseAacRawDataBlock on EVERY packet!
            size_t sampleIdx = 0;
            for (size_t c = 0; c < chunkOffs.size() && sampleIdx < sizes.size(); ++c) {
                uint32_t chunkNum = static_cast<uint32_t>(c + 1);
                uint32_t spc = 1;
                for (const auto& r : stsc) {
                    if (r.fc <= chunkNum) spc = r.spc;
                    else break;
                }
                uint64_t off = chunkOffs[c];
                for (uint32_t k = 0; k < spc && sampleIdx < sizes.size(); ++k) {
                    uint32_t expectedSz = sizes[sampleIdx++];
                    if (off >= mf.size() || expectedSz == 0 || expectedSz > (mf.size() - off)) {
                        ++totalChecked;
                        ++mismatches;
                        break;
                    }
                    size_t parsedSz = 0;
                    bool ok = dr::parseAacRawDataBlock(tm.aacConfig, mf.data() + off,
                                                       static_cast<size_t>(mf.size() - off), parsedSz);
                    ++totalChecked;
                    if (ok && parsedSz == expectedSz) {
                        ++exactMatched;
                    } else {
                        ++mismatches;
                        if (mismatches <= 10) {
                            std::cerr << "  MISMATCH pkt #" << (sampleIdx - 1) << " @" << off
                                      << " expected=" << expectedSz << " parsed=" << parsedSz
                                      << " ok=" << ok << "\n";
                        }
                    }
                    off += expectedSz;
                }
            }
        }
    }

    std::cout << "AAC self-test on " << mp4Path << ": " << exactMatched << " / " << totalChecked
              << " exact bit-level length matches (" << mismatches << " mismatches)\n";
    return (totalChecked > 0 && mismatches == 0) ? 0 : 1;
}

void printStats(const DrPlanStats& st) {
    std::cout << "Recovery mode:    " << (st.modeUsed == DR_MODE_BLIND ? "blind" :
                                          st.modeUsed == DR_MODE_AUTO_REFERENCE ? "auto-reference" : "reference") << "\n";
    std::cout << "SIMD backend:     " << st.simdBackend << "\n";
    if (st.referenceUsedUtf8[0]) {
        std::cout << "Reference used:   " << st.referenceUsedUtf8 << "\n";
    }
    std::cout << "Input size:       " << st.inputFileSize << " bytes\n";
    std::cout << "Scanned:          " << st.scannedBytes << " bytes in "
              << std::fixed << std::setprecision(2) << st.recoveryTimeMs << " ms ("
              << st.throughputMBps << " MB/s)\n";
    std::cout << "Recovered media:  " << st.recoveredPayloadBytes << " bytes\n";
    std::cout << "Skipped garbage:  " << st.skippedGarbageBytes << " bytes (" << st.badSectorCount << " bad sectors)\n";
    std::cout << "Zero tail:        " << st.zeroTailBytes << " bytes\n";
    std::cout << "Duration:         " << std::fixed << std::setprecision(3) << st.durationSec << " s\n";
    std::cout << "Tracks (" << st.trackCount << "):\n";
    for (uint32_t i = 0; i < st.trackCount; ++i) {
        const auto& t = st.tracks[i];
        std::cout << "  #" << t.trackId << " [" << t.handlerType << "/" << t.codecFourcc << "]"
                  << " samples=" << t.sampleCount
                  << " keyframes=" << t.keyframeCount
                  << " bytes=" << t.totalBytes
                  << " dur=" << std::fixed << std::setprecision(3) << t.durationSec << "s";
        if (t.width > 0) std::cout << " " << t.width << "x" << t.height << (t.hasBFrames ? " (B-frames/ctts)" : "");
        if (t.sampleRate > 0) std::cout << " " << t.sampleRate << "Hz " << t.channels << "ch";
        std::cout << "\n";
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        printUsage();
        return 1;
    }

    std::string cmd = argv[1];
    if (cmd == "-h" || cmd == "--help") {
        printUsage();
        return 0;
    }

    if (cmd == "probe") {
        if (argc < 3) { std::cerr << "Missing file path\n"; return 1; }
        return cmdProbe(argv[2]);
    }

    if (cmd == "aac-selftest") {
        if (argc < 3) { std::cerr << "Missing MP4 path\n"; return 1; }
        return cmdAacSelfTest(argv[2]);
    }

    if (cmd == "find-ref") {
        if (argc < 3) { std::cerr << "Missing broken file path\n"; return 1; }
        const char* dir = nullptr;
        for (int i = 3; i < argc; ++i) {
            if (std::strcmp(argv[i], "--dir") == 0 && i + 1 < argc) dir = argv[++i];
        }
        return cmdFindRef(argv[2], dir);
    }

    if (cmd == "recover") {
        if (argc < 3) { std::cerr << "Missing broken file path\n"; return 1; }
        const char* brokenPath = argv[2];
        const char* outPath = nullptr;
        bool virtualTest = false;
        bool virtualStream = false;
        int benchRuns = 0;

        DrRecoverOptions opts{};
        dr_recover_options_init(&opts);

        for (int i = 3; i < argc; ++i) {
            std::string a = argv[i];
            if ((a == "-o" || a == "--output") && i + 1 < argc) {
                outPath = argv[++i];
            } else if (a == "--ref" && i + 1 < argc) {
                opts.referencePathUtf8 = argv[++i];
                opts.mode = DR_MODE_REFERENCE;
            } else if (a == "--auto-ref") {
                opts.mode = DR_MODE_AUTO_REFERENCE;
            } else if (a == "--dir" && i + 1 < argc) {
                opts.searchDirUtf8 = argv[++i];
            } else if (a == "--blind") {
                opts.mode = DR_MODE_BLIND;
            } else if (a == "--co64") {
                opts.preferCo64 = 1u;
            } else if (a == "--no-data") {
                opts.keepDataTracks = 0u;
            } else if (a == "--scalar") {
                opts.disableSimd = 1u;
            } else if (a == "--virtual-moov-test") {
                virtualTest = true;
            } else if (a == "--virtual-stream") {
                virtualStream = true;
            } else if (a == "--bench" && i + 1 < argc) {
                benchRuns = std::atoi(argv[++i]);
                if (benchRuns < 1) benchRuns = 1;
            } else {
                std::cerr << "Unknown argument: " << a << "\n";
                return 1;
            }
        }

        if (benchRuns > 0) {
            std::vector<double> timesMs;
            std::vector<double> mbps;
            DrPlanStats lastStats{};
            for (int r = 0; r < benchRuns; ++r) {
                DrPlan* plan = nullptr;
                DrStatus st = dr_recover_plan(brokenPath, &opts, &plan);
                if (st != DR_OK) {
                    std::cerr << "Benchmark failed: " << dr_status_string(st) << "\n";
                    return 1;
                }
                DrVirtualFile* vf = nullptr;
                st = dr_build_virtual_moov(plan, &vf);
                if (st != DR_OK) {
                    dr_plan_destroy(plan);
                    std::cerr << "Virtual moov build failed: " << dr_status_string(st) << "\n";
                    return 1;
                }
                if (dr_plan_get_stats(plan, &lastStats) != DR_OK) {
                    dr_virtual_file_destroy(vf);
                    dr_plan_destroy(plan);
                    std::cerr << "Failed to query plan stats\n";
                    return 1;
                }
                timesMs.push_back(lastStats.recoveryTimeMs);
                mbps.push_back(lastStats.throughputMBps);
                dr_virtual_file_destroy(vf);
                dr_plan_destroy(plan);
            }
            std::sort(timesMs.begin(), timesMs.end());
            std::sort(mbps.begin(), mbps.end());
            double medMs = timesMs[timesMs.size() / 2];
            double medMbps = mbps[mbps.size() / 2];
            std::cout << "BENCH runs=" << benchRuns
                      << " simd=" << lastStats.simdBackend
                      << " scanned_mb=" << std::fixed << std::setprecision(2)
                      << (static_cast<double>(lastStats.scannedBytes) / (1024.0 * 1024.0))
                      << " median_ms=" << medMs
                      << " median_mbps=" << medMbps << "\n";
            return 0;
        }

        DrPlan* plan = nullptr;
        DrStatus st = dr_recover_plan(brokenPath, &opts, &plan);
        if (st != DR_OK) {
            std::cerr << "Recovery failed: " << dr_status_string(st) << "\n";
            return 1;
        }

        DrPlanStats stats{};
        st = dr_plan_get_stats(plan, &stats);
        if (st != DR_OK) {
            dr_plan_destroy(plan);
            std::cerr << "Failed to query plan stats: " << dr_status_string(st) << "\n";
            return 1;
        }
        if (!virtualStream) {
            printStats(stats);
        }

        if (virtualStream) {
#if defined(_WIN32)
            _setmode(_fileno(stdout), _O_BINARY);
#endif
            DrVirtualFile* vf = nullptr;
            st = dr_build_virtual_moov(plan, &vf);
            if (st != DR_OK) {
                dr_plan_destroy(plan);
                std::cerr << "Virtual moov build failed: " << dr_status_string(st) << "\n";
                return 1;
            }
            uint64_t total = dr_virtual_file_size(vf);
            std::vector<uint8_t> buf(1024 * 1024);
            uint64_t off = 0;
            while (off < total) {
                size_t got = 0;
                st = dr_virtual_read(vf, off, buf.data(), buf.size(), &got);
                if (st != DR_OK || got == 0) break;
                if (std::fwrite(buf.data(), 1, got, stdout) != got) break;
                off += got;
            }
            std::fflush(stdout);
            dr_virtual_file_destroy(vf);
            dr_plan_destroy(plan);
            return (off == total) ? 0 : 1;
        }

        if (virtualTest) {
            DrVirtualFile* vf = nullptr;
            st = dr_build_virtual_moov(plan, &vf);
            if (st != DR_OK) {
                dr_plan_destroy(plan);
                std::cerr << "Virtual moov build failed: " << dr_status_string(st) << "\n";
                return 1;
            }
            const DrVirtualSegment* segs = nullptr;
            uint32_t segCount = 0;
            if (dr_virtual_get_segments(vf, &segs, &segCount) != DR_OK) {
                dr_virtual_file_destroy(vf);
                dr_plan_destroy(plan);
                std::cerr << "dr_virtual_get_segments failed\n";
                return 1;
            }
            const uint8_t* moovPtr = nullptr;
            size_t moovSize = 0;
            if (dr_virtual_get_moov_bytes(vf, &moovPtr, &moovSize) != DR_OK) {
                dr_virtual_file_destroy(vf);
                dr_plan_destroy(plan);
                std::cerr << "dr_virtual_get_moov_bytes failed\n";
                return 1;
            }
            uint64_t vSize = dr_virtual_file_size(vf);

            std::cout << "Virtual MOOV test: totalSize=" << vSize
                      << " bytes, moovSize=" << moovSize
                      << " bytes, segments=" << segCount << "\n";
            for (uint32_t i = 0; i < segCount; ++i) {
                std::cout << "  seg[" << i << "] " << (segs[i].kind == DR_VSEG_MEMORY ? "MEMORY" : "FILE  ")
                          << " vOff=" << segs[i].virtualOffset
                          << " len=" << segs[i].length;
                if (segs[i].kind == DR_VSEG_FILE) std::cout << " srcOff=" << segs[i].sourceFileOffset;
                std::cout << "\n";
            }

            // Exercise cross-boundary virtual reads (head, boundary straddle, tail)
            uint8_t probeBuf[128] = {};
            size_t nRead = 0;
            DrStatus r1 = dr_virtual_read(vf, 0, probeBuf, 16, &nRead);
            bool headOk = (r1 == DR_OK && nRead == 16 && std::memcmp(probeBuf + 4, "ftyp", 4) == 0);
            bool straddleOk = true;
            if (segCount >= 2 && segs[0].length >= 16 && vSize >= segs[0].length + 16) {
                DrStatus r2 = dr_virtual_read(vf, segs[0].length - 16, probeBuf, 32, &nRead);
                straddleOk = (r2 == DR_OK && nRead == 32);
            }
            bool tailOk = true;
            if (vSize >= 32) {
                DrStatus r3 = dr_virtual_read(vf, vSize - 32, probeBuf, 64, &nRead);
                tailOk = (r3 == DR_OK && nRead == 32);
            }
            dr_virtual_file_destroy(vf);
            if (!headOk || !straddleOk || !tailOk) {
                std::cerr << "Virtual MOOV read verification FAILED\n";
                dr_plan_destroy(plan);
                return 1;
            }
            std::cout << "Virtual MOOV read verification: PASS\n";
        }

        if (outPath) {
            st = dr_write_repaired_file(plan, outPath, nullptr, nullptr, nullptr);
            if (st != DR_OK) {
                std::cerr << "Write failed: " << dr_status_string(st) << "\n";
                dr_plan_destroy(plan);
                return 1;
            }
            std::cout << "Wrote repaired file: " << outPath << "\n";
        }

        dr_plan_destroy(plan);
        return 0;
    }

    std::cerr << "Unknown command: " << cmd << "\n";
    printUsage();
    return 1;
}
