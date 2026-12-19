#include "recovery_engine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>

#if defined(_WIN32)
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#else
  #include <cerrno>
  #include <fcntl.h>
  #include <sys/stat.h>
  #include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace dr {
namespace {

void copyStrTrunc(char* dst, size_t cap, const std::string& src) noexcept {
    if (!dst || cap == 0) return;
    size_t n = std::min(cap - 1, src.size());
    if (n > 0) std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

#if defined(_WIN32)
std::wstring utf8ToWidePath(const std::string& utf8) {
    if (utf8.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring w(static_cast<size_t>(needed), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), w.data(), needed) <= 0) {
        return {};
    }
    return w;
}

std::string wideToUtf8Path(const std::wstring& w) {
    if (w.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string s(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), needed, nullptr, nullptr);
    return s;
}

fs::path makeFsPath(const std::string& utf8) {
    return fs::path(utf8ToWidePath(utf8));
}

std::string fsPathToUtf8(const fs::path& p) {
    return wideToUtf8Path(p.wstring());
}

bool isSameUnderlyingFile(const std::string& pathA, const std::string& pathB) noexcept {
    if (pathA.empty() || pathB.empty()) return false;
    std::wstring wa = utf8ToWidePath(pathA);
    std::wstring wb = utf8ToWidePath(pathB);
    if (wa.empty() || wb.empty()) return false;

    HANDLE ha = CreateFileW(wa.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (ha == INVALID_HANDLE_VALUE) return false;
    HANDLE hb = CreateFileW(wb.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (hb == INVALID_HANDLE_VALUE) {
        CloseHandle(ha);
        return false;
    }
    BY_HANDLE_FILE_INFORMATION ia{};
    BY_HANDLE_FILE_INFORMATION ib{};
    bool same = false;
    if (GetFileInformationByHandle(ha, &ia) && GetFileInformationByHandle(hb, &ib)) {
        same = (ia.dwVolumeSerialNumber == ib.dwVolumeSerialNumber &&
                ia.nFileIndexHigh == ib.nFileIndexHigh &&
                ia.nFileIndexLow == ib.nFileIndexLow);
    }
    CloseHandle(hb);
    CloseHandle(ha);
    return same;
}

bool isTargetSymlinkOrDir(const std::string& pathUtf8) noexcept {
    std::wstring w = utf8ToWidePath(pathUtf8);
    if (w.empty()) return true;
    DWORD attrs = GetFileAttributesW(w.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return false;
    return (attrs & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) != 0;
}
#else
fs::path makeFsPath(const std::string& utf8) {
    return fs::path(utf8);
}

std::string fsPathToUtf8(const fs::path& p) {
    return p.string();
}

bool isSameUnderlyingFile(const std::string& pathA, const std::string& pathB) noexcept {
    if (pathA.empty() || pathB.empty()) return false;
    struct stat sa{};
    struct stat sb{};
    if (::stat(pathA.c_str(), &sa) != 0 || ::stat(pathB.c_str(), &sb) != 0) return false;
    return (sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino);
}

bool isTargetSymlinkOrDir(const std::string& pathUtf8) noexcept {
    if (pathUtf8.empty()) return true;
    struct stat lst{};
    if (::lstat(pathUtf8.c_str(), &lst) != 0) return false;
    return S_ISLNK(lst.st_mode) || S_ISDIR(lst.st_mode);
}
#endif

// Runs a callable over memory-mapped data under Windows SEH EXCEPTION_IN_PAGE_ERROR protection,
// while preserving C++ exceptions (e.g. std::bad_alloc) cleanly across the guard boundary.
template <typename Fn>
bool runGuardedMapOp(Fn&& fn) {
    struct Ctx {
        Fn* f;
        std::exception_ptr eptr;
    };
    Ctx ctx{&fn, nullptr};
    auto thunk = [](void* raw) {
        auto* c = static_cast<Ctx*>(raw);
        try {
            (*c->f)();
        } catch (...) {
            c->eptr = std::current_exception();
        }
    };
    if (!callWithInPageErrorGuard(thunk, &ctx)) {
        return false;
    }
    if (ctx.eptr) {
        std::rethrow_exception(ctx.eptr);
    }
    return true;
}

std::string toLowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

bool isCandidateVideoExtension(const std::string& extLower) {
    return extLower == ".mp4" || extLower == ".mov" || extLower == ".m4v" ||
           extLower == ".qt"  || extLower == ".3gp" || extLower == ".m4a";
}

int32_t scoreStemSimilarity(const std::string& a, const std::string& b) {
    std::string la = toLowerAscii(a);
    std::string lb = toLowerAscii(b);
    size_t common = 0;
    size_t minLen = std::min(la.size(), lb.size());
    while (common < minLen && la[common] == lb[common]) ++common;
    if (common == 0) return 0;
    double ratio = static_cast<double>(common) / static_cast<double>(std::max<size_t>(la.size(), lb.size()));
    int32_t pts = static_cast<int32_t>(ratio * 120.0);
    // Bonus for classic camera sequence numbering (e.g., C0115 vs C0114, DJI_0042 vs DJI_0041)
    if (la.size() == lb.size() && common >= 2) pts += 30;
    return std::min<int32_t>(pts, 150);
}

uint32_t inferProResFourCCFromHeader(const ProResFrameHeader& hdr) noexcept {
    if (hdr.chromaFormat == 3) return makeFourCC('a','p','4','h');
    double bpp = (static_cast<double>(hdr.frameSize) * 8.0) /
                 (static_cast<double>(hdr.width) * static_cast<double>(hdr.height));
    if (bpp > 1.75) return makeFourCC('a','p','c','h');
    if (bpp > 1.15) return makeFourCC('a','p','c','n');
    if (bpp > 0.72) return makeFourCC('a','p','c','s');
    return makeFourCC('a','p','c','o');
}

void populateTrackSummaries(const std::vector<RecoveredTrack>& tracks, DrPlanStats& stats) {
    stats.trackCount = 0;
    stats.durationSec = 0.0;
    for (const auto& t : tracks) {
        if (t.totalSampleCount == 0 && t.samples.empty()) continue;
        if (stats.trackCount >= DR_MAX_TRACKS) break;
        auto& dst = stats.tracks[stats.trackCount++];
        std::memset(&dst, 0, sizeof(dst));
        dst.trackId = t.model.trackId;
        dst.timescale = t.model.timescale;
        dst.width = t.model.width;
        dst.height = t.model.height;
        dst.sampleRate = t.model.sampleRate;
        dst.channels = t.model.channels;
        dst.bitsPerSample = t.model.bitsPerSample;
        dst.hasBFrames = t.hasCtts ? 1u : 0u;
        dst.sampleCount = t.totalSampleCount;
        dst.keyframeCount = t.keyframeCount;
        dst.totalBytes = t.totalBytes;
        dst.durationSec = (t.model.timescale > 0)
            ? (static_cast<double>(t.totalDurationTicks) / static_cast<double>(t.model.timescale))
            : 0.0;
        if (dst.durationSec > stats.durationSec) stats.durationSec = dst.durationSec;
        fourccToStr(t.model.handlerType, dst.handlerType);
        fourccToStr(t.model.codecFourcc, dst.codecFourcc);
    }
}

} // namespace

DrStatus probeMappedFileImpl(const MappedFile& mf, DrProbeResult& out) {
    std::memset(&out, 0, sizeof(out));
    out.structSize = static_cast<uint32_t>(sizeof(DrProbeResult));
    out.abiVersion = DR_ABI_VERSION;

    const uint8_t* data = mf.data();
    const uint64_t fsize = mf.size();
    out.fileSize = fsize;
    if (!data || fsize < 32) {
        copyStrTrunc(out.summary, sizeof(out.summary), "File is too small to contain media data");
        return DR_ERR_NOT_RECOVERABLE;
    }

    DrStatus status = DR_OK;
    bool ioOk = runGuardedMapOp([&]() {
        bool hasFtyp = false;
        bool hasMoov = false;
        bool moovTruncated = false;
        bool hasMvex = false;
        bool hasMdat = false;
        bool badMdatSize = false;
        uint64_t firstMoovOffset = UINT64_MAX;
        uint64_t largestMdatPayloadSize = 0;
        BoxHeader bestMdat{};
        uint32_t moofCount = 0;
        bool fragIncomplete = false;

        // Walk top-level boxes cleanly (bounded)
        constexpr uint32_t kMaxTopBoxes = 65536u;
        uint64_t pos = 0;
        uint32_t boxCount = 0;
        while (pos <= fsize && (fsize - pos) >= 8 && boxCount < kMaxTopBoxes) {
            BoxHeader bh{};
            if (!readBoxHeader(data, fsize, pos, fsize, bh)) break;
            ++boxCount;

            // Validate plausible 4CC (headerless raw mdat dumps have random bytes at offset 0!)
            bool knownBox = (
                bh.type == makeFourCC('f','t','y','p') || bh.type == makeFourCC('m','o','o','v') ||
                bh.type == makeFourCC('m','d','a','t') || bh.type == makeFourCC('f','r','e','e') ||
                bh.type == makeFourCC('s','k','i','p') || bh.type == makeFourCC('w','i','d','e') ||
                bh.type == makeFourCC('u','u','i','d') || bh.type == makeFourCC('m','e','t','a') ||
                bh.type == makeFourCC('m','o','o','f') || bh.type == makeFourCC('s','t','y','p') ||
                bh.type == makeFourCC('s','i','d','x') || bh.type == makeFourCC('m','f','r','a') ||
                bh.type == makeFourCC('p','n','o','t') || bh.type == makeFourCC('r','e','p','i') ||
                bh.type == makeFourCC('p','d','i','n')
            );
            if (!knownBox) {
                break;
            }

            if (bh.type == makeFourCC('f','t','y','p') && !bh.truncated) {
                hasFtyp = true;
                if (bh.payloadSize() >= 4) {
                    fourccToStr(readBE32(data + bh.payloadOffset()), out.majorBrand);
                }
            } else if (bh.type == makeFourCC('m','o','o','v')) {
                if (firstMoovOffset == UINT64_MAX) firstMoovOffset = bh.offset;
                if (bh.truncated) {
                    moovTruncated = true;
                } else {
                    hasMoov = true;
                    auto mc = listChildBoxes(data, fsize, bh.payloadOffset(), bh.endOffset());
                    for (const auto& c : mc) {
                        if (c.type == makeFourCC('m','v','e','x')) hasMvex = true;
                    }
                }
            } else if (bh.type == makeFourCC('m','d','a','t')) {
                hasMdat = true;
                if (bh.sizeZeroToEof || bh.truncated) {
                    badMdatSize = true;
                    if (hasMvex && moofCount > 0) fragIncomplete = true;
                }
                if (bh.payloadSize() >= largestMdatPayloadSize) {
                    largestMdatPayloadSize = bh.payloadSize();
                    bestMdat = bh;
                }
            } else if (bh.type == makeFourCC('m','o','o','f')) {
                if (bh.truncated) {
                    fragIncomplete = true;
                } else {
                    ++moofCount;
                }
            }

            if (bh.size < bh.headerSize || bh.size > (fsize - pos)) break;
            pos += bh.size;
            if (bh.sizeZeroToEof) break;
        }

        // Determine mdat payload bounds
        if (hasMdat) {
            out.mdatOffset = bestMdat.offset;
            out.mdatPayloadOffset = bestMdat.payloadOffset();
            out.mdatDeclaredEnd = bestMdat.endOffset();
        } else {
            out.mdatOffset = 0;
            out.mdatPayloadOffset = 0;
            out.mdatDeclaredEnd = fsize;
        }

        // If a truncated moov appeared right after mdat, stop mdat before the partial moov!
        uint64_t mdatRawEnd = out.mdatDeclaredEnd;
        if (moovTruncated && firstMoovOffset > out.mdatPayloadOffset && firstMoovOffset < mdatRawEnd) {
            mdatRawEnd = firstMoovOffset;
        }
        if (mdatRawEnd > fsize) mdatRawEnd = fsize;

        // Fast AVX2 backward zero-tail scan (detects Sony .RSV / FAT32 / exFAT pre-allocated zero tails!)
        uint64_t lastNonZero = simdFindLastNonZero(data, mdatRawEnd, true);
        if (lastNonZero < mdatRawEnd) {
            out.zeroTailBytes = mdatRawEnd - lastNonZero;
        }
        bool hasZeroTail = (out.zeroTailBytes >= 4096u);
        if (hasZeroTail) {
            out.mdatEffectiveEnd = std::min(mdatRawEnd, lastNonZero + std::min<uint64_t>(mdatRawEnd - lastNonZero, 65536ULL));
        } else {
            out.mdatEffectiveEnd = mdatRawEnd;
        }

        // Check fragmented MP4 zero-tail in final mdat
        if (hasMvex && moofCount > 0 && hasZeroTail) {
            fragIncomplete = true;
        }
        if (hasMvex && moofCount > 0 && !fragIncomplete) {
            FragmentedRecoveryResult checkFrag{};
            if (recoverFragmentedMp4(data, fsize, out.mdatEffectiveEnd, checkFrag)) {
                for (const auto& rf : checkFrag.fragments) {
                    if (rf.trimmed) { fragIncomplete = true; break; }
                }
                if (checkFrag.fragments.size() < moofCount) fragIncomplete = true;
            }
        }

        // Set issue flags
        uint32_t issues = DR_ISSUE_NONE;
        if (!hasFtyp) issues |= DR_ISSUE_MISSING_FTYP;
        if (moovTruncated) issues |= DR_ISSUE_TRUNCATED_MOOV;
        else if (!hasMoov) issues |= DR_ISSUE_MISSING_MOOV;
        if (badMdatSize) issues |= DR_ISSUE_BAD_MDAT_SIZE;
        if (hasZeroTail) issues |= DR_ISSUE_ZERO_FILLED_TAIL;
        if (fragIncomplete) issues |= DR_ISSUE_FRAGMENTED_INCOMPLETE;

        out.isFragmented = (hasMvex && moofCount > 0) ? 1u : 0u;
        out.moofCount = moofCount;

        if (issues == DR_ISSUE_NONE && hasMoov) {
            issues = DR_ISSUE_ALREADY_HEALTHY;
        }
        out.issueFlags = issues;

        // Detect Apple ProRes (`icpf`) inside the first 16 MiB of mdat for Blind Zero-Reference Recovery!
        if (!out.isFragmented && out.mdatPayloadOffset <= out.mdatEffectiveEnd &&
            (out.mdatEffectiveEnd - out.mdatPayloadOffset) >= 28) {
            uint64_t probeLim = out.mdatPayloadOffset +
                                std::min<uint64_t>(out.mdatEffectiveEnd - out.mdatPayloadOffset, 16ULL * 1024ULL * 1024ULL);
            uint64_t hit = simdFindFourCC(data, probeLim, out.mdatPayloadOffset + 4, makeFourCC('i','c','p','f'), true);
            if (hit != UINT64_MAX && hit >= 4) {
                uint64_t framePos = hit - 4;
                ProResFrameHeader hdr{};
                if (parseProResFrameHeader(data + framePos, static_cast<size_t>(std::min<uint64_t>(out.mdatEffectiveEnd - framePos, 256)), hdr)) {
                    out.proresWidth = hdr.width;
                    out.proresHeight = hdr.height;
                    fourccToStr(inferProResFourCCFromHeader(hdr), out.detectedProresFourcc);
                    out.canRecoverBlind = 1u;
                }
            }
        }

        if (out.isFragmented && moofCount > 0) {
            out.canRecoverBlind = 1u;
        }

        out.isRecoverable = ((out.mdatPayloadOffset <= out.mdatEffectiveEnd && (out.mdatEffectiveEnd - out.mdatPayloadOffset) > 64) ||
                             (out.isFragmented && moofCount > 0)) ? 1u : 0u;
        out.needsReference = (out.isRecoverable && !out.canRecoverBlind && !(issues & DR_ISSUE_ALREADY_HEALTHY)) ? 1u : 0u;

        // Plain-English diagnostic summary (zero em dashes)
        std::string sum;
        if (issues & DR_ISSUE_ALREADY_HEALTHY) {
            sum = "Healthy container: complete moov box found";
        } else if (out.isFragmented) {
            sum = "Fragmented MP4 with incomplete tail (" + std::to_string(moofCount) + " moof boxes, blind recovery ready)";
        } else if (out.proresWidth > 0) {
            sum = std::string("Truncated Apple ProRes (") + out.detectedProresFourcc + " " +
                  std::to_string(out.proresWidth) + "x" + std::to_string(out.proresHeight) +
                  ", blind zero-reference recovery ready)";
        } else {
            sum = "Truncated container:";
            if (issues & DR_ISSUE_MISSING_FTYP) sum += " missing ftyp (raw mdat),";
            if (issues & DR_ISSUE_TRUNCATED_MOOV) sum += " partial truncated moov,";
            else if (issues & DR_ISSUE_MISSING_MOOV) sum += " missing moov,";
            if (issues & DR_ISSUE_BAD_MDAT_SIZE) sum += " invalid mdat size,";
            if (issues & DR_ISSUE_ZERO_FILLED_TAIL) {
                sum += " " + std::to_string(out.zeroTailBytes / 1024) + " KiB zero-filled tail,";
            }
            if (!sum.empty() && sum.back() == ',') sum.pop_back();
            sum += " (reference file needed)";
        }
        copyStrTrunc(out.summary, sizeof(out.summary), sum);
        status = DR_OK;
    });

    if (!ioOk) {
        copyStrTrunc(out.summary, sizeof(out.summary), "I/O page error reading source file");
        return DR_ERR_IO;
    }
    return status;
}

DrStatus probeFileImpl(const std::string& pathUtf8, DrProbeResult& out) {
    std::memset(&out, 0, sizeof(out));
    out.structSize = static_cast<uint32_t>(sizeof(DrProbeResult));
    out.abiVersion = DR_ABI_VERSION;

    MappedFile mf;
    std::string err;
    if (!mf.open(pathUtf8, &err)) {
        copyStrTrunc(out.summary, sizeof(out.summary), err);
        return DR_ERR_IO;
    }
    return probeMappedFileImpl(mf, out);
}

DrStatus findReferenceImpl(const std::string& brokenPathUtf8,
                           const std::string& searchDirUtf8,
                           std::vector<DrRefCandidate>& outCandidates) {
    constexpr size_t kMaxCandidates = 256u;
    constexpr size_t kMaxScannedEntries = 2048u;

    outCandidates.clear();
    MappedFile brokenMap;
    if (!brokenMap.open(brokenPathUtf8)) return DR_ERR_IO;

    DrProbeResult brokenProbe{};
    DrStatus pst = probeMappedFileImpl(brokenMap, brokenProbe);
    if (pst != DR_OK) return pst;

    fs::path brokenFs = makeFsPath(brokenPathUtf8);
    if (brokenFs.empty()) return DR_ERR_INVALID_ARG;
    fs::path dirFs = searchDirUtf8.empty() ? brokenFs.parent_path() : makeFsPath(searchDirUtf8);
    if (dirFs.empty()) dirFs = fs::current_path();

    std::error_code ec;
    if (!fs::exists(dirFs, ec) || !fs::is_directory(dirFs, ec)) {
        return DR_ERR_IO;
    }

    auto brokenWriteTime = fs::last_write_time(brokenFs, ec);
    bool haveBrokenTime = !ec;
    std::string brokenStem = fsPathToUtf8(brokenFs.stem());
    fs::path brokenCanon = fs::weakly_canonical(brokenFs, ec);

    size_t entriesInspected = 0;
    for (const auto& entry : fs::directory_iterator(dirFs, ec)) {
        if (++entriesInspected > kMaxScannedEntries || outCandidates.size() >= kMaxCandidates) break;
        if (entry.is_symlink(ec) || ec) continue;
        if (!entry.is_regular_file(ec) || ec) continue;
        fs::path candPath = entry.path();
        std::string ext = toLowerAscii(fsPathToUtf8(candPath.extension()));
        if (!isCandidateVideoExtension(ext)) continue;

        fs::path candCanon = fs::weakly_canonical(candPath, ec);
        if (!brokenCanon.empty() && candCanon == brokenCanon) continue;

        std::string candUtf8 = fsPathToUtf8(candPath);
        if (candUtf8.empty() || isSameUnderlyingFile(candUtf8, brokenPathUtf8)) continue;

        MappedFile candMap;
        if (!candMap.open(candUtf8) || candMap.size() < 128) continue;

        RefContainerModel refModel{};
        bool parsedRef = false;
        if (!runGuardedMapOp([&]() {
                parsedRef = parseReferenceContainer(candMap.data(), candMap.size(), refModel);
            })) {
            continue;
        }
        if (!parsedRef) continue;
        if (refModel.hasMvex && !refModel.tracks.empty() && refModel.tracks[0].refSampleCount == 0) {
            continue;
        }

        int32_t score = 0;
        std::string reason;

        // 1. Major brand match
        char candBrand[5] = {};
        fourccToStr(refModel.majorBrand, candBrand);
        if (brokenProbe.majorBrand[0] != '\0' && std::strcmp(candBrand, brokenProbe.majorBrand) == 0) {
            score += 250;
            reason += "brand match; ";
        }

        // 2. Filename similarity
        int32_t stemPts = scoreStemSimilarity(brokenStem, fsPathToUtf8(candPath.stem()));
        score += stemPts;
        if (stemPts >= 60) reason += "similar filename; ";

        // 3. Timestamp proximity
        if (haveBrokenTime) {
            auto candTime = fs::last_write_time(candPath, ec);
            if (!ec) {
                auto diff = (candTime > brokenWriteTime) ? (candTime - brokenWriteTime) : (brokenWriteTime - candTime);
                auto mins = std::chrono::duration_cast<std::chrono::minutes>(diff).count();
                if (mins <= 60) { score += 60; reason += "same session; "; }
                else if (mins <= 24 * 60) { score += 40; reason += "same day; "; }
                else if (mins <= 7 * 24 * 60) { score += 20; }
            }
        }

        // 4. Live bitstream verification probe against broken mdat!
        uint32_t probeHits = 0;
        if (!runGuardedMapOp([&]() {
                probeHits = probeReferenceAgainstMdat(
                    brokenMap.data(), brokenMap.size(), brokenProbe.mdatEffectiveEnd, brokenProbe.mdatPayloadOffset, refModel);
            })) {
            return DR_ERR_IO;
        }
        if (probeHits >= 12) {
            score += 500;
            reason += "live bitstream verified";
        } else if (probeHits >= 3) {
            score += 300;
            reason += "partial bitstream verified";
        } else {
            score -= 400;
            reason += "bitstream mismatch";
        }
        score = std::clamp<int32_t>(score, 0, 1000);

        DrRefCandidate cand{};
        cand.structSize = static_cast<uint32_t>(sizeof(DrRefCandidate));
        cand.score = score;
        cand.fileSize = candMap.size();
        cand.trackCount = static_cast<uint32_t>(refModel.tracks.size());
        cand.probedPackets = probeHits;
        std::memcpy(cand.majorBrand, candBrand, 5);
        for (const auto& t : refModel.tracks) {
            if (t.isVideo && cand.videoCodec[0] == '\0') fourccToStr(t.codecFourcc, cand.videoCodec);
            if (t.isAudio && cand.audioCodec[0] == '\0') fourccToStr(t.codecFourcc, cand.audioCodec);
        }
        copyStrTrunc(cand.pathUtf8, sizeof(cand.pathUtf8), candUtf8);
        copyStrTrunc(cand.reason, sizeof(cand.reason), reason);
        outCandidates.push_back(cand);
    }

    std::sort(outCandidates.begin(), outCandidates.end(), [](const DrRefCandidate& a, const DrRefCandidate& b) {
        if (a.score != b.score) return a.score > b.score;
        return a.probedPackets > b.probedPackets;
    });

    return DR_OK;
}

DrStatus buildRecoveryPlanImpl(const std::string& brokenPathUtf8,
                               const DrRecoverOptions& opts,
                               std::unique_ptr<PlanImpl>& outPlan) {
    outPlan.reset();
    auto t0 = std::chrono::steady_clock::now();

    auto plan = std::make_unique<PlanImpl>();
    plan->sourcePathUtf8 = brokenPathUtf8;
    plan->preferCo64 = (opts.preferCo64 != 0);

    // Open broken file ONCE to avoid TOCTOU mismatch between probe and scan
    MappedFile brokenMap;
    std::string ioErr;
    if (!brokenMap.open(brokenPathUtf8, &ioErr)) return DR_ERR_IO;

    DrStatus pst = probeMappedFileImpl(brokenMap, plan->probe);
    if (pst != DR_OK) return pst;

    const bool useSimd = (opts.disableSimd == 0);
    constexpr uint64_t kMaxBadSectorSkipCap = 256ULL * 1024ULL * 1024ULL;
    const uint64_t maxSkip = std::min<uint64_t>(
        opts.maxBadSectorSkipBytes ? opts.maxBadSectorSkipBytes : (16ULL * 1024ULL * 1024ULL),
        kMaxBadSectorSkipCap);

    plan->stats.structSize = static_cast<uint32_t>(sizeof(DrPlanStats));
    plan->stats.abiVersion = DR_ABI_VERSION;
    plan->stats.inputFileSize = brokenMap.size();
    plan->stats.zeroTailBytes = plan->probe.zeroTailBytes;
    plan->stats.issueFlags = plan->probe.issueFlags;
    copyStrTrunc(plan->stats.simdBackend, sizeof(plan->stats.simdBackend), simdBackendName(useSimd));

    auto wrapProgress = [&](const char* stage) -> ScanProgressFn {
        if (!opts.progressCb) return nullptr;
        return [cb = opts.progressCb, ud = opts.progressUserData, stage](uint64_t done, uint64_t total) {
            double frac = total > 0 ? std::clamp(static_cast<double>(done) / static_cast<double>(total), 0.0, 1.0) : 1.0;
            cb(ud, frac, done, total, stage);
        };
    };

    const bool hasExplicitRef = (opts.referencePathUtf8 && opts.referencePathUtf8[0] != '\0');
    uint32_t mode = opts.mode;

    // Path 1: Blind Fragmented MP4 recovery
    if (plan->probe.isFragmented && (mode == DR_MODE_AUTO || mode == DR_MODE_BLIND)) {
        std::string ferr;
        bool fragOk = false;
        if (!runGuardedMapOp([&]() {
                fragOk = recoverFragmentedMp4(brokenMap.data(), brokenMap.size(), plan->probe.mdatEffectiveEnd, plan->fragResult, &ferr);
            })) {
            return DR_ERR_IO;
        }
        if (!fragOk) {
            copyStrTrunc(plan->stats.errorMessage, sizeof(plan->stats.errorMessage), ferr);
            return DR_ERR_NOT_RECOVERABLE;
        }
        plan->isFragmented = true;
        plan->stats.isFragmentedPlan = 1u;
        plan->stats.modeUsed = DR_MODE_BLIND;
        plan->stats.scannedBytes = plan->probe.mdatEffectiveEnd;
        plan->stats.recoveredPayloadBytes = plan->fragResult.totalRecoveredPayloadBytes;
        populateTrackSummaries(plan->fragResult.trackSummaries, plan->stats);
    }
    // Path 2: Blind Apple ProRes recovery (zero reference!)
    else if ((mode == DR_MODE_BLIND) ||
             (mode == DR_MODE_AUTO && !hasExplicitRef && plan->probe.canRecoverBlind && plan->probe.proresWidth > 0)) {
        ScanResult sr{};
        if (!runGuardedMapOp([&]() {
                sr = scanMdatBlindProRes(
                    brokenMap.data(), brokenMap.size(),
                    plan->probe.mdatPayloadOffset, plan->probe.mdatEffectiveEnd,
                    useSimd, plan->containerModel, wrapProgress("Scanning ProRes frames"), opts.cancelFlag);
            })) {
            return DR_ERR_IO;
        }
        if (sr.cancelled) return DR_ERR_CANCELLED;
        if (!sr.ok) {
            copyStrTrunc(plan->stats.errorMessage, sizeof(plan->stats.errorMessage), sr.error);
            return DR_ERR_NOT_RECOVERABLE;
        }
        plan->sourcePayloadBase = plan->probe.mdatPayloadOffset;
        plan->sourcePayloadEnd = plan->probe.mdatEffectiveEnd;
        plan->tracks = std::move(sr.tracks);
        plan->stats.modeUsed = DR_MODE_BLIND;
        plan->stats.scannedBytes = sr.scannedBytes;
        plan->stats.recoveredPayloadBytes = sr.recoveredPayloadBytes;
        plan->stats.skippedGarbageBytes = sr.skippedGarbageBytes;
        plan->stats.badSectorCount = sr.badSectorCount;
        populateTrackSummaries(plan->tracks, plan->stats);
    }
    // Path 3: Reference-guided recovery (explicit or auto-sibling discovery)
    else {
        std::string refPath;
        if (hasExplicitRef && mode != DR_MODE_AUTO_REFERENCE) {
            refPath = opts.referencePathUtf8;
            plan->stats.modeUsed = DR_MODE_REFERENCE;
        } else {
            std::string searchDir = opts.searchDirUtf8 ? std::string(opts.searchDirUtf8) : std::string();
            std::vector<DrRefCandidate> cands;
            DrStatus fst = findReferenceImpl(brokenPathUtf8, searchDir, cands);
            if (fst != DR_OK || cands.empty() || cands[0].probedPackets == 0) {
                return DR_ERR_NEEDS_REFERENCE;
            }
            refPath = cands[0].pathUtf8;
            plan->stats.modeUsed = DR_MODE_AUTO_REFERENCE;
        }

        MappedFile refMap;
        std::string refErr;
        if (!refMap.open(refPath, &refErr)) return DR_ERR_IO;
        bool parsedRef = false;
        if (!runGuardedMapOp([&]() {
                parsedRef = parseReferenceContainer(refMap.data(), refMap.size(), plan->containerModel, &refErr);
            })) {
            return DR_ERR_IO;
        }
        if (!parsedRef) {
            return DR_ERR_REF_INCOMPATIBLE;
        }
        plan->referencePathUtf8 = refPath;
        copyStrTrunc(plan->stats.referenceUsedUtf8, sizeof(plan->stats.referenceUsedUtf8), refPath);

        ScanResult sr{};
        if (!runGuardedMapOp([&]() {
                uint64_t effEnd = std::min(plan->probe.mdatEffectiveEnd, brokenMap.size());
                uint64_t lastNonZeroEnd = simdFindLastNonZero(brokenMap.data(), effEnd, useSimd);
                sr = scanMdatWithReference(
                    brokenMap.data(), brokenMap.size(),
                    plan->probe.mdatPayloadOffset, effEnd, lastNonZeroEnd,
                    plan->containerModel, opts.keepDataTracks != 0, useSimd, maxSkip,
                    wrapProgress("Scanning media bitstream"), opts.cancelFlag);
            })) {
            return DR_ERR_IO;
        }
        if (sr.cancelled) return DR_ERR_CANCELLED;
        if (!sr.ok) {
            copyStrTrunc(plan->stats.errorMessage, sizeof(plan->stats.errorMessage), sr.error);
            return DR_ERR_NOT_RECOVERABLE;
        }
        plan->sourcePayloadBase = plan->probe.mdatPayloadOffset;
        plan->sourcePayloadEnd = std::min(plan->probe.mdatEffectiveEnd, brokenMap.size());
        plan->tracks = std::move(sr.tracks);
        plan->stats.scannedBytes = sr.scannedBytes;
        plan->stats.recoveredPayloadBytes = sr.recoveredPayloadBytes;
        plan->stats.skippedGarbageBytes = sr.skippedGarbageBytes;
        plan->stats.badSectorCount = sr.badSectorCount;
        if (sr.badSectorCount > 0) {
            plan->stats.issueFlags |= DR_ISSUE_MIDSTREAM_CORRUPTION;
        }
        populateTrackSummaries(plan->tracks, plan->stats);

        // Trim sourcePayloadEnd to exact max recovered sample end for compact output
        uint64_t maxEnd = plan->sourcePayloadBase;
        for (const auto& t : plan->tracks) {
            if (!t.samples.empty()) {
                const auto& last = t.samples.back();
                if (last.size <= brokenMap.size() && last.offset <= brokenMap.size() - last.size) {
                    uint64_t e = last.offset + last.size;
                    if (e > maxEnd) maxEnd = e;
                }
            }
        }
        if (maxEnd > plan->sourcePayloadBase && maxEnd <= plan->sourcePayloadEnd) {
            plan->sourcePayloadEnd = maxEnd;
        }
    }

    auto t1 = std::chrono::steady_clock::now();
    double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    plan->stats.recoveryTimeMs = ms;
    double mb = static_cast<double>(plan->stats.scannedBytes) / (1024.0 * 1024.0);
    plan->stats.throughputMBps = (ms > 0.001) ? (mb / (ms / 1000.0)) : 0.0;

    outPlan = std::move(plan);
    return DR_OK;
}

DrStatus buildVirtualFileImpl(const PlanImpl& plan, std::unique_ptr<VirtualFileImpl>& outVf) {
    outVf.reset();
    auto vf = std::make_unique<VirtualFileImpl>();
    vf->sourcePathUtf8 = plan.sourcePathUtf8;
    if (!vf->sourceMap.open(plan.sourcePathUtf8)) return DR_ERR_IO;

    uint64_t vCursor = 0;

    if (plan.isFragmented) {
        // Segment 0 (MEMORY): ftyp + moov
        std::vector<uint8_t> hdr;
        hdr.reserve(plan.fragResult.ftypBytes.size() + plan.fragResult.moovBytes.size());
        hdr.insert(hdr.end(), plan.fragResult.ftypBytes.begin(), plan.fragResult.ftypBytes.end());
        hdr.insert(hdr.end(), plan.fragResult.moovBytes.begin(), plan.fragResult.moovBytes.end());
        vf->moovSnapshot = plan.fragResult.moovBytes;

        vf->memBuffers.push_back(std::move(hdr));
        {
            DrVirtualSegment seg{};
            seg.kind = DR_VSEG_MEMORY;
            seg.virtualOffset = vCursor;
            seg.length = vf->memBuffers.back().size();
            seg.memoryPtr = vf->memBuffers.back().data();
            vf->segments.push_back(seg);
            vCursor += seg.length;
        }

        // Fragment segments (coalescing adjacent untrimmed source file ranges!)
        for (const auto& rf : plan.fragResult.fragments) {
            if (!rf.trimmed) {
                uint64_t fragStart = rf.moofOffset;
                uint64_t fragEnd = rf.mdatPayloadOffset + rf.mdatPayloadSize;
                uint64_t fragLen = fragEnd - fragStart;
                if (!vf->segments.empty() &&
                    vf->segments.back().kind == DR_VSEG_FILE &&
                    vf->segments.back().sourceFileOffset + vf->segments.back().length == fragStart) {
                    vf->segments.back().length += fragLen;
                } else {
                    DrVirtualSegment seg{};
                    seg.kind = DR_VSEG_FILE;
                    seg.virtualOffset = vCursor;
                    seg.length = fragLen;
                    seg.sourceFileOffset = fragStart;
                    vf->segments.push_back(seg);
                }
                vCursor += fragLen;
            } else {
                // Trimmed final fragment: replacement moof + replacement mdat header in RAM, then zero-copy surviving mdat payload!
                std::vector<uint8_t> trimHdr;
                trimHdr.reserve(rf.replacementMoof.size() + rf.replacementMdatHeader.size());
                trimHdr.insert(trimHdr.end(), rf.replacementMoof.begin(), rf.replacementMoof.end());
                trimHdr.insert(trimHdr.end(), rf.replacementMdatHeader.begin(), rf.replacementMdatHeader.end());
                vf->memBuffers.push_back(std::move(trimHdr));
                {
                    DrVirtualSegment seg{};
                    seg.kind = DR_VSEG_MEMORY;
                    seg.virtualOffset = vCursor;
                    seg.length = vf->memBuffers.back().size();
                    seg.memoryPtr = vf->memBuffers.back().data();
                    vf->segments.push_back(seg);
                    vCursor += seg.length;
                }
                {
                    DrVirtualSegment seg{};
                    seg.kind = DR_VSEG_FILE;
                    seg.virtualOffset = vCursor;
                    seg.length = rf.mdatPayloadSize;
                    seg.sourceFileOffset = rf.mdatPayloadOffset;
                    vf->segments.push_back(seg);
                    vCursor += seg.length;
                }
            }
        }
    } else {
        // Standard fast-start virtual MP4/MOV:
        // Segment 0 (MEMORY): [ftyp][moov (two-pass exact co64/stco)][16-byte largesize mdat header]
        // Segment 1 (FILE):   [sourcePayloadBase .. sourcePayloadEnd)
        const auto& ftyp = plan.containerModel.rawFtyp;
        const uint64_t payloadLen = (plan.sourcePayloadEnd > plan.sourcePayloadBase)
            ? (plan.sourcePayloadEnd - plan.sourcePayloadBase) : 0;
        const uint64_t mdatHeaderLen = 16ULL; // 64-bit largesize mdat header handles >4 GB seamlessly

        // Pass 1: Determine exact moov size and co64 requirement
        bool forceCo64 = plan.preferCo64 || (ftyp.size() + mdatHeaderLen + payloadLen + 16ULL * 1024ULL * 1024ULL > 0xFFFFFFFFULL);
        bool usedCo64 = false;
        std::vector<uint8_t> moovPass1 = serializeMoovBox(
            plan.containerModel, plan.tracks, plan.sourcePayloadBase, 0, forceCo64, usedCo64);

        // Pass 2: Serialize final moov with EXACT destPayloadBase = ftyp + moov + mdatHeaderLen!
        const uint64_t destPayloadBase = static_cast<uint64_t>(ftyp.size()) +
                                         static_cast<uint64_t>(moovPass1.size()) + mdatHeaderLen;
        std::vector<uint8_t> moovFinal = serializeMoovBox(
            plan.containerModel, plan.tracks, plan.sourcePayloadBase, destPayloadBase, usedCo64 || forceCo64, usedCo64);
        // Sanity: moovFinal.size() == moovPass1.size() because stco/co64 width is locked by usedCo64!
        if (moovFinal.size() != moovPass1.size()) {
            uint64_t dest2 = static_cast<uint64_t>(ftyp.size()) + static_cast<uint64_t>(moovFinal.size()) + mdatHeaderLen;
            moovFinal = serializeMoovBox(plan.containerModel, plan.tracks, plan.sourcePayloadBase, dest2, true, usedCo64);
        }

        vf->moovSnapshot = moovFinal;

        std::vector<uint8_t> prefix;
        prefix.reserve(ftyp.size() + moovFinal.size() + 16);
        prefix.insert(prefix.end(), ftyp.begin(), ftyp.end());
        prefix.insert(prefix.end(), moovFinal.begin(), moovFinal.end());
        writeBE32(prefix, 1u); // extended 64-bit largesize
        writeBE32(prefix, makeFourCC('m','d','a','t'));
        writeBE64(prefix, 16ULL + payloadLen);

        vf->memBuffers.push_back(std::move(prefix));
        {
            DrVirtualSegment seg{};
            seg.kind = DR_VSEG_MEMORY;
            seg.virtualOffset = 0;
            seg.length = vf->memBuffers.back().size();
            seg.memoryPtr = vf->memBuffers.back().data();
            vf->segments.push_back(seg);
            vCursor += seg.length;
        }
        if (payloadLen > 0) {
            DrVirtualSegment seg{};
            seg.kind = DR_VSEG_FILE;
            seg.virtualOffset = vCursor;
            seg.length = payloadLen;
            seg.sourceFileOffset = plan.sourcePayloadBase;
            vf->segments.push_back(seg);
            vCursor += payloadLen;
        }
    }

    vf->totalSize = vCursor;
    outVf = std::move(vf);
    return DR_OK;
}

DrStatus readVirtualFileImpl(const VirtualFileImpl& vf,
                             uint64_t virtualOffset,
                             uint8_t* dst,
                             size_t len,
                             size_t& outBytesRead) {
    outBytesRead = 0;
    if (!dst && len > 0) return DR_ERR_INVALID_ARG;
    if (virtualOffset >= vf.totalSize || len == 0) return DR_OK;

    uint64_t cur = virtualOffset;
    size_t rem = static_cast<size_t>(std::min<uint64_t>(len, vf.totalSize - virtualOffset));
    size_t written = 0;

    for (const auto& seg : vf.segments) {
        if (rem == 0) break;
        if (cur >= seg.virtualOffset + seg.length) continue;
        if (cur < seg.virtualOffset) break;

        uint64_t segOff = cur - seg.virtualOffset;
        size_t take = static_cast<size_t>(std::min<uint64_t>(rem, seg.length - segOff));

        if (seg.kind == DR_VSEG_MEMORY) {
            std::memcpy(dst + written, seg.memoryPtr + segOff, take);
        } else {
            if (seg.sourceFileOffset > vf.sourceMap.size() || segOff > vf.sourceMap.size() - seg.sourceFileOffset) {
                return DR_ERR_IO;
            }
            uint64_t srcOff = seg.sourceFileOffset + segOff;
            if (take > vf.sourceMap.size() - srcOff) {
                return DR_ERR_IO;
            }
            if (!safeMemcpyFromMapped(dst + written, vf.sourceMap.data() + srcOff, take)) {
                return DR_ERR_IO;
            }
        }
        written += take;
        cur += take;
        rem -= take;
    }

    outBytesRead = written;
    return DR_OK;
}

DrStatus writeRepairedFileImpl(const PlanImpl& plan,
                               const std::string& outputPathUtf8,
                               DrProgressFn progressCb,
                               void* progressUserData,
                               volatile int32_t* cancelFlag) {
    if (outputPathUtf8.empty()) return DR_ERR_INVALID_ARG;

    // Never allow destructive in-place overwrite of source or reference, nor writing through a symlink/directory.
    if (isTargetSymlinkOrDir(outputPathUtf8)) return DR_ERR_INVALID_ARG;
    if (isSameUnderlyingFile(outputPathUtf8, plan.sourcePathUtf8)) return DR_ERR_INVALID_ARG;
    if (!plan.referencePathUtf8.empty() && isSameUnderlyingFile(outputPathUtf8, plan.referencePathUtf8)) {
        return DR_ERR_INVALID_ARG;
    }

    std::unique_ptr<VirtualFileImpl> vf;
    DrStatus vst = buildVirtualFileImpl(plan, vf);
    if (vst != DR_OK) return vst;

    const uint64_t totalBytes = vf->totalSize;
    uint64_t writtenTotal = 0;
    constexpr size_t kStageBufSize = 1024u * 1024u;
    std::vector<uint8_t> stageBuf(kStageBufSize);

#if defined(_WIN32)
    std::wstring wout = utf8ToWidePath(outputPathUtf8);
    if (wout.empty()) return DR_ERR_INVALID_ARG;

    const DWORD pid = GetCurrentProcessId();
    std::wstring wtemp;
    HANDLE hf = INVALID_HANDLE_VALUE;
    for (uint32_t attempt = 0; attempt < 64u; ++attempt) {
        std::string tmpUtf8 = outputPathUtf8 + ".drtmp." + std::to_string(pid) + "." + std::to_string(attempt);
        wtemp = utf8ToWidePath(tmpUtf8);
        if (wtemp.empty()) return DR_ERR_INVALID_ARG;
        hf = CreateFileW(wtemp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                         FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (hf != INVALID_HANDLE_VALUE) break;
        if (GetLastError() != ERROR_FILE_EXISTS) return DR_ERR_IO;
    }
    if (hf == INVALID_HANDLE_VALUE) return DR_ERR_IO;

    auto writeRaw = [&](const uint8_t* ptr, size_t bytes) -> bool {
        size_t off = 0;
        while (off < bytes) {
            if (isCancelRequested(cancelFlag)) return false;
            DWORD toWrite = static_cast<DWORD>(bytes - off);
            DWORD didWrite = 0;
            if (!WriteFile(hf, ptr + off, toWrite, &didWrite, nullptr) || didWrite != toWrite) {
                return false;
            }
            off += didWrite;
            writtenTotal += didWrite;
            if (progressCb) {
                double frac = totalBytes > 0 ? static_cast<double>(writtenTotal) / static_cast<double>(totalBytes) : 1.0;
                progressCb(progressUserData, frac, writtenTotal, totalBytes, "Writing repaired file");
            }
        }
        return true;
    };

    bool ok = true;
    for (const auto& seg : vf->segments) {
        if (seg.kind == DR_VSEG_MEMORY) {
            uint64_t off = 0;
            while (off < seg.length) {
                size_t chunk = static_cast<size_t>(std::min<uint64_t>(kStageBufSize, seg.length - off));
                if (!writeRaw(seg.memoryPtr + off, chunk)) { ok = false; break; }
                off += chunk;
            }
        } else {
            if (seg.sourceFileOffset > vf->sourceMap.size() || seg.length > vf->sourceMap.size() - seg.sourceFileOffset) {
                ok = false;
            } else {
                uint64_t off = 0;
                while (off < seg.length) {
                    if (isCancelRequested(cancelFlag)) { ok = false; break; }
                    size_t chunk = static_cast<size_t>(std::min<uint64_t>(kStageBufSize, seg.length - off));
                    if (!safeMemcpyFromMapped(stageBuf.data(), vf->sourceMap.data() + seg.sourceFileOffset + off, chunk)) {
                        ok = false;
                        break;
                    }
                    if (!writeRaw(stageBuf.data(), chunk)) { ok = false; break; }
                    off += chunk;
                }
            }
        }
        if (!ok) break;
    }

    if (ok && !FlushFileBuffers(hf)) {
        ok = false;
    }
    CloseHandle(hf);

    if (isCancelRequested(cancelFlag)) {
        DeleteFileW(wtemp.c_str());
        return DR_ERR_CANCELLED;
    }
    if (!ok) {
        DeleteFileW(wtemp.c_str());
        return DR_ERR_IO;
    }

    // Re-check target immediately prior to atomic swap (never replace source/ref/symlink)
    if (isTargetSymlinkOrDir(outputPathUtf8) ||
        isSameUnderlyingFile(outputPathUtf8, plan.sourcePathUtf8) ||
        (!plan.referencePathUtf8.empty() && isSameUnderlyingFile(outputPathUtf8, plan.referencePathUtf8))) {
        DeleteFileW(wtemp.c_str());
        return DR_ERR_INVALID_ARG;
    }
    if (!MoveFileExW(wtemp.c_str(), wout.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(wtemp.c_str());
        return DR_ERR_IO;
    }
    return DR_OK;
#else
    const unsigned long pid = static_cast<unsigned long>(::getpid());
    std::string tempPath;
    int fd = -1;
    for (uint32_t attempt = 0; attempt < 64u; ++attempt) {
        tempPath = outputPathUtf8 + ".drtmp." + std::to_string(pid) + "." + std::to_string(attempt);
        fd = ::open(tempPath.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
        if (fd >= 0) break;
        if (errno != EEXIST) return DR_ERR_IO;
    }
    if (fd < 0) return DR_ERR_IO;

    auto writeRaw = [&](const uint8_t* ptr, size_t bytes) -> bool {
        size_t off = 0;
        while (off < bytes) {
            if (isCancelRequested(cancelFlag)) return false;
            ssize_t w = ::write(fd, ptr + off, bytes - off);
            if (w < 0) {
                if (errno == EINTR) continue;
                return false;
            }
            if (w == 0) return false;
            off += static_cast<size_t>(w);
            writtenTotal += static_cast<uint64_t>(w);
            if (progressCb) {
                double frac = totalBytes > 0 ? static_cast<double>(writtenTotal) / static_cast<double>(totalBytes) : 1.0;
                progressCb(progressUserData, frac, writtenTotal, totalBytes, "Writing repaired file");
            }
        }
        return true;
    };

    bool ok = true;
    for (const auto& seg : vf->segments) {
        if (seg.kind == DR_VSEG_MEMORY) {
            uint64_t off = 0;
            while (off < seg.length) {
                size_t chunk = static_cast<size_t>(std::min<uint64_t>(kStageBufSize, seg.length - off));
                if (!writeRaw(seg.memoryPtr + off, chunk)) { ok = false; break; }
                off += chunk;
            }
        } else {
            if (seg.sourceFileOffset > vf->sourceMap.size() || seg.length > vf->sourceMap.size() - seg.sourceFileOffset) {
                ok = false;
            } else {
                uint64_t off = 0;
                while (off < seg.length) {
                    if (isCancelRequested(cancelFlag)) { ok = false; break; }
                    size_t chunk = static_cast<size_t>(std::min<uint64_t>(kStageBufSize, seg.length - off));
                    std::memcpy(stageBuf.data(), vf->sourceMap.data() + seg.sourceFileOffset + off, chunk);
                    if (!writeRaw(stageBuf.data(), chunk)) { ok = false; break; }
                    off += chunk;
                }
            }
        }
        if (!ok) break;
    }

    if (ok && ::fsync(fd) != 0) {
        ok = false;
    }
    if (::close(fd) != 0) {
        ok = false;
    }

    if (isCancelRequested(cancelFlag)) {
        ::unlink(tempPath.c_str());
        return DR_ERR_CANCELLED;
    }
    if (!ok) {
        ::unlink(tempPath.c_str());
        return DR_ERR_IO;
    }

    if (isTargetSymlinkOrDir(outputPathUtf8) ||
        isSameUnderlyingFile(outputPathUtf8, plan.sourcePathUtf8) ||
        (!plan.referencePathUtf8.empty() && isSameUnderlyingFile(outputPathUtf8, plan.referencePathUtf8))) {
        ::unlink(tempPath.c_str());
        return DR_ERR_INVALID_ARG;
    }
    if (::rename(tempPath.c_str(), outputPathUtf8.c_str()) != 0) {
        ::unlink(tempPath.c_str());
        return DR_ERR_IO;
    }
    return DR_OK;
#endif
}

} // namespace dr
