#include "scanners.h"
#include "aac_parser.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <numeric>

#if defined(_WIN32)
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
  #include <intrin.h>
#else
  #include <fcntl.h>
  #include <sys/mman.h>
  #include <sys/stat.h>
  #include <unistd.h>
  #if defined(__x86_64__) || defined(_M_X64)
    #include <cpuid.h>
  #endif
#endif

#if defined(_M_X64) || defined(__x86_64__)
  #include <immintrin.h>
  #define DR_X86_64 1
#else
  #define DR_X86_64 0
#endif

namespace dr {

// ---------------------------------------------------------------------------
// 64-bit Cross-Platform Memory-Mapped File
// ---------------------------------------------------------------------------
MappedFile::~MappedFile() {
    close();
}

MappedFile::MappedFile(MappedFile&& other) noexcept
    : data_(other.data_), size_(other.size_), opened_(other.opened_)
#if defined(_WIN32)
    , fileHandle_(other.fileHandle_), mapHandle_(other.mapHandle_)
#else
    , fd_(other.fd_)
#endif
{
    other.data_ = nullptr;
    other.size_ = 0;
    other.opened_ = false;
#if defined(_WIN32)
    other.fileHandle_ = nullptr;
    other.mapHandle_ = nullptr;
#else
    other.fd_ = -1;
#endif
}

MappedFile& MappedFile::operator=(MappedFile&& other) noexcept {
    if (this != &other) {
        close();
        data_ = other.data_;
        size_ = other.size_;
        opened_ = other.opened_;
        other.data_ = nullptr;
        other.size_ = 0;
        other.opened_ = false;
#if defined(_WIN32)
        fileHandle_ = other.fileHandle_;
        mapHandle_ = other.mapHandle_;
        other.fileHandle_ = nullptr;
        other.mapHandle_ = nullptr;
#else
        fd_ = other.fd_;
        other.fd_ = -1;
#endif
    }
    return *this;
}

#if defined(_WIN32)
static std::wstring utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring w(static_cast<size_t>(needed), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), w.data(), needed) <= 0) {
        return {};
    }
    return w;
}
#endif

bool MappedFile::open(const std::string& pathUtf8, std::string* err) {
    close();
    if (pathUtf8.empty()) {
        if (err) *err = "Empty file path";
        return false;
    }

#if defined(_WIN32)
    std::wstring wpath = utf8ToWide(pathUtf8);
    if (wpath.empty()) {
        if (err) *err = "Invalid UTF-8 file path";
        return false;
    }
    HANDLE hf = CreateFileW(wpath.c_str(), GENERIC_READ, FILE_SHARE_READ,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (hf == INVALID_HANDLE_VALUE) {
        if (err) *err = "Failed to open file: " + pathUtf8;
        return false;
    }
    if (GetFileType(hf) != FILE_TYPE_DISK) {
        CloseHandle(hf);
        if (err) *err = "Not a regular disk file: " + pathUtf8;
        return false;
    }
    LARGE_INTEGER li{};
    if (!GetFileSizeEx(hf, &li) || li.QuadPart < 0 ||
        static_cast<uint64_t>(li.QuadPart) > static_cast<uint64_t>(std::numeric_limits<size_t>::max())) {
        CloseHandle(hf);
        if (err) *err = "Failed to query file size: " + pathUtf8;
        return false;
    }
    size_ = static_cast<uint64_t>(li.QuadPart);
    fileHandle_ = hf;
    if (size_ == 0) {
        opened_ = true;
        return true;
    }
    HANDLE hm = CreateFileMappingW(hf, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (!hm) {
        CloseHandle(hf);
        fileHandle_ = nullptr;
        if (err) *err = "CreateFileMappingW failed for: " + pathUtf8;
        return false;
    }
    void* view = MapViewOfFile(hm, FILE_MAP_READ, 0, 0, 0);
    if (!view) {
        CloseHandle(hm);
        CloseHandle(hf);
        fileHandle_ = nullptr;
        if (err) *err = "MapViewOfFile failed for: " + pathUtf8;
        return false;
    }
    mapHandle_ = hm;
    data_ = static_cast<const uint8_t*>(view);
    opened_ = true;
    return true;
#else
    int fd = ::open(pathUtf8.c_str(), O_RDONLY);
    if (fd < 0) {
        if (err) *err = "Failed to open file: " + pathUtf8;
        return false;
    }
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        static_cast<uint64_t>(st.st_size) > static_cast<uint64_t>(std::numeric_limits<size_t>::max())) {
        ::close(fd);
        if (err) *err = "fstat failed or not a regular file: " + pathUtf8;
        return false;
    }
    size_ = static_cast<uint64_t>(st.st_size);
    fd_ = fd;
    if (size_ == 0) {
        opened_ = true;
        return true;
    }
    void* view = ::mmap(nullptr, static_cast<size_t>(size_), PROT_READ, MAP_PRIVATE, fd, 0);
    if (view == MAP_FAILED) {
        ::close(fd);
        fd_ = -1;
        if (err) *err = "mmap failed";
        return false;
    }
    data_ = static_cast<const uint8_t*>(view);
    opened_ = true;
    return true;
#endif
}

void MappedFile::close() noexcept {
#if defined(_WIN32)
    if (data_) {
        UnmapViewOfFile(data_);
        data_ = nullptr;
    }
    if (mapHandle_) {
        CloseHandle(static_cast<HANDLE>(mapHandle_));
        mapHandle_ = nullptr;
    }
    if (fileHandle_) {
        CloseHandle(static_cast<HANDLE>(fileHandle_));
        fileHandle_ = nullptr;
    }
#else
    if (data_ && size_ > 0) {
        ::munmap(const_cast<uint8_t*>(data_), static_cast<size_t>(size_));
        data_ = nullptr;
    }
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
#endif
    size_ = 0;
    opened_ = false;
}

// ---------------------------------------------------------------------------
// Runtime CPUID + AVX2 SIMD Kernels (isolated non-inlined AVX2 functions)
// ---------------------------------------------------------------------------
bool cpuHasAvx2() noexcept {
    static const bool has = []() -> bool {
#if DR_X86_64
  #if defined(_MSC_VER)
        int info[4] = {};
        __cpuid(info, 0);
        if (info[0] < 7) return false;
        __cpuid(info, 1);
        bool osxsave = (info[2] & (1 << 27)) != 0;
        bool avx = (info[2] & (1 << 28)) != 0;
        if (!osxsave || !avx) return false;
        unsigned long long xcr0 = _xgetbv(0);
        if ((xcr0 & 0x6ULL) != 0x6ULL) return false;
        __cpuidex(info, 7, 0);
        return (info[1] & (1 << 5)) != 0;
  #else
        unsigned int eax = 0, ebx = 0, ecx = 0, edx = 0;
        if (!__get_cpuid(1, &eax, &ebx, &ecx, &edx)) return false;
        if (!(ecx & (1u << 27)) || !(ecx & (1u << 28))) return false;
        unsigned int xcr0_lo = 0, xcr0_hi = 0;
        __asm__ volatile("xgetbv" : "=a"(xcr0_lo), "=d"(xcr0_hi) : "c"(0));
        (void)xcr0_hi;
        if ((xcr0_lo & 0x6u) != 0x6u) return false;
        if (!__get_cpuid_count(7, 0, &eax, &ebx, &ecx, &edx)) return false;
        return (ebx & (1u << 5)) != 0;
  #endif
#else
        return false;
#endif
    }();
    return has;
}

const char* simdBackendName(bool allowSimd) noexcept {
    return (allowSimd && cpuHasAvx2()) ? "AVX2" : "Scalar";
}

bool isCancelRequested(volatile int32_t* cancelFlag) noexcept {
    if (!cancelFlag) return false;
#if defined(_MSC_VER)
    static_assert(sizeof(LONG) == sizeof(int32_t), "LONG must be 32-bit on Windows");
    return ReadAcquire(reinterpret_cast<const volatile LONG*>(cancelFlag)) != 0;
#else
    return __atomic_load_n(cancelFlag, __ATOMIC_ACQUIRE) != 0;
#endif
}

bool safeMemcpyFromMapped(void* dst, const void* src, size_t len) noexcept {
    if (len == 0) return true;
    if (!dst || !src) return false;
#if defined(_MSC_VER)
    __try {
        std::memcpy(dst, src, len);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
#else
    std::memcpy(dst, src, len);
    return true;
#endif
}

bool callWithInPageErrorGuard(void (*fn)(void*), void* ctx) noexcept {
    if (!fn) return false;
#if defined(_MSC_VER)
    __try {
        fn(ctx);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
#else
    fn(ctx);
    return true;
#endif
}

namespace {

#if DR_X86_64
inline uint32_t ctz32(uint32_t mask) noexcept {
#if defined(_MSC_VER) && !defined(__clang__)
    unsigned long idx = 0;
    _BitScanForward(&idx, mask);
    return static_cast<uint32_t>(idx);
#else
    return static_cast<uint32_t>(__builtin_ctz(mask));
#endif
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline, target("avx2")))
#elif defined(_MSC_VER)
__declspec(noinline)
#endif
uint64_t findFourCCAvx2(const uint8_t* data, uint64_t len, uint64_t startOffset, uint32_t fourccBE) noexcept {
    const uint8_t b0 = static_cast<uint8_t>((fourccBE >> 24) & 0xFF);
    const uint8_t b3 = static_cast<uint8_t>(fourccBE & 0xFF);
    const __m256i v0 = _mm256_set1_epi8(static_cast<char>(b0));
    const __m256i v3 = _mm256_set1_epi8(static_cast<char>(b3));

    uint64_t pos = startOffset;
    while (pos + 35 <= len) {
#if defined(_MSC_VER) && !defined(__clang__)
        __m256i c0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(data + pos));
        __m256i c3 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(data + pos + 3));
#else
        __m256i c0;
        __m256i c3;
        std::memcpy(&c0, data + pos, sizeof(c0));
        std::memcpy(&c3, data + pos + 3, sizeof(c3));
#endif
        __m256i eq = _mm256_and_si256(_mm256_cmpeq_epi8(c0, v0), _mm256_cmpeq_epi8(c3, v3));
        uint32_t mask = static_cast<uint32_t>(_mm256_movemask_epi8(eq));
        while (mask != 0) {
            uint32_t bit = ctz32(mask);
            uint64_t cand = pos + bit;
            if (readBE32(data + cand) == fourccBE) {
                return cand;
            }
            mask &= (mask - 1u);
        }
        pos += 32;
    }
    while (pos + 4 <= len) {
        if (readBE32(data + pos) == fourccBE) return pos;
        ++pos;
    }
    return UINT64_MAX;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline, target("avx2")))
#elif defined(_MSC_VER)
__declspec(noinline)
#endif
uint64_t findLastNonZeroAvx2(const uint8_t* data, uint64_t len) noexcept {
    uint64_t pos = len;
    while (pos >= 32) {
#if defined(_MSC_VER) && !defined(__clang__)
        __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(data + pos - 32));
#else
        __m256i v;
        std::memcpy(&v, data + pos - 32, sizeof(v));
#endif
        if (!_mm256_testz_si256(v, v)) {
            for (uint64_t i = pos; i > pos - 32; --i) {
                if (data[i - 1] != 0) return i;
            }
        }
        pos -= 32;
    }
    while (pos > 0) {
        if (data[pos - 1] != 0) return pos;
        --pos;
    }
    return 0;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline, target("avx2")))
#elif defined(_MSC_VER)
__declspec(noinline)
#endif
uint64_t findBytePairAvx2(const uint8_t* data, uint64_t len, uint64_t startOffset, uint8_t b0, uint8_t b1) noexcept {
    const __m256i v0 = _mm256_set1_epi8(static_cast<char>(b0));
    const __m256i v1 = _mm256_set1_epi8(static_cast<char>(b1));
    uint64_t pos = startOffset;
    while (pos + 33 <= len) {
#if defined(_MSC_VER) && !defined(__clang__)
        __m256i c0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(data + pos));
        __m256i c1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(data + pos + 1));
#else
        __m256i c0;
        __m256i c1;
        std::memcpy(&c0, data + pos, sizeof(c0));
        std::memcpy(&c1, data + pos + 1, sizeof(c1));
#endif
        __m256i eq = _mm256_and_si256(_mm256_cmpeq_epi8(c0, v0), _mm256_cmpeq_epi8(c1, v1));
        uint32_t mask = static_cast<uint32_t>(_mm256_movemask_epi8(eq));
        if (mask != 0) {
            return pos + ctz32(mask);
        }
        pos += 32;
    }
    while (pos + 2 <= len) {
        if (data[pos] == b0 && data[pos + 1] == b1) return pos;
        ++pos;
    }
    return UINT64_MAX;
}
#endif

} // namespace

uint64_t simdFindFourCC(const uint8_t* data, uint64_t len, uint64_t startOffset, uint32_t fourccBE, bool useSimd) noexcept {
    if (!data || len < 4 || startOffset > len - 4) return UINT64_MAX;
#if DR_X86_64
    if (useSimd && cpuHasAvx2()) {
        return findFourCCAvx2(data, len, startOffset, fourccBE);
    }
#else
    (void)useSimd;
#endif
    for (uint64_t p = startOffset; p + 4 <= len; ++p) {
        if (readBE32(data + p) == fourccBE) return p;
    }
    return UINT64_MAX;
}

uint64_t simdFindLastNonZero(const uint8_t* data, uint64_t len, bool useSimd) noexcept {
    if (!data || len == 0) return 0;
#if DR_X86_64
    if (useSimd && cpuHasAvx2()) {
        return findLastNonZeroAvx2(data, len);
    }
#else
    (void)useSimd;
#endif
    uint64_t pos = len;
    while (pos >= 8) {
        uint64_t w = 0;
        std::memcpy(&w, data + pos - 8, 8);
        if (w != 0) {
            for (uint64_t i = pos; i > pos - 8; --i) {
                if (data[i - 1] != 0) return i;
            }
        }
        pos -= 8;
    }
    while (pos > 0) {
        if (data[pos - 1] != 0) return pos;
        --pos;
    }
    return 0;
}

uint64_t simdFindBytePair(const uint8_t* data, uint64_t len, uint64_t startOffset, uint8_t b0, uint8_t b1, bool useSimd) noexcept {
    if (!data || len < 2 || startOffset > len - 2) return UINT64_MAX;
#if DR_X86_64
    if (useSimd && cpuHasAvx2()) {
        return findBytePairAvx2(data, len, startOffset, b0, b1);
    }
#else
    (void)useSimd;
#endif
    for (uint64_t p = startOffset; p + 2 <= len; ++p) {
        if (data[p] == b0 && data[p + 1] == b1) return p;
    }
    return UINT64_MAX;
}

// ---------------------------------------------------------------------------
// Native Bitstream Packet Walkers
// ---------------------------------------------------------------------------
namespace {

inline uint32_t readNalLen(const uint8_t* p, uint8_t nalLenSize) noexcept {
    switch (nalLenSize) {
        case 4: return readBE32(p);
        case 3: return (static_cast<uint32_t>(p[0]) << 16) | (static_cast<uint32_t>(p[1]) << 8) | p[2];
        case 2: return readBE16(p);
        case 1: return p[0];
        default: return readBE32(p);
    }
}

struct H264SliceMeta {
    uint32_t firstMb = 0;
    uint32_t sliceType = 0;
    uint32_t ppsId = 0;
    uint32_t frameNum = 0;
    uint32_t idrPicId = 0;
    uint32_t pocLsb = 0;
    uint32_t maxPocLsb = 0;
    uint8_t pocType = 0;
    bool fieldPic = false;
    bool bottomField = false;
    bool isIdr = false;
    uint8_t nalRefIdc = 0;
    bool valid = false;
};

bool parseH264SliceHeader(const uint8_t* nal,
                          size_t nalLen,
                          const RefTrackModel& trk,
                          const std::vector<H264SpsInfo>* stagedSps,
                          const std::vector<H264PpsInfo>* stagedPps,
                          H264SliceMeta& out) noexcept {
    out = H264SliceMeta{};
    if (nalLen < 2) return false;
    uint8_t hdr = nal[0];
    if (hdr & 0x80u) return false;
    uint8_t nalType = hdr & 0x1Fu;
    if (nalType < 1 || nalType > 5) return false;

    uint8_t rbsp[64];
    size_t rbspLen = unescapeEbsp(nal + 1, std::min<size_t>(nalLen - 1, 96), rbsp, sizeof(rbsp));
    if (rbspLen < 1) return false;

    BitReader br(rbsp, rbspLen);
    out.firstMb = br.readUE();
    out.sliceType = br.readUE();
    out.ppsId = br.readUE();
    if (!br.ok() || out.sliceType > 9u || out.ppsId >= 256u) return false;

    const H264PpsInfo* ppsPtr = nullptr;
    if (stagedPps) {
        for (const auto& p : *stagedPps) {
            if (p.ppsId == out.ppsId && p.valid) ppsPtr = &p;
        }
    }
    if (!ppsPtr) {
        auto pit = trk.h264Pps.find(out.ppsId);
        if (pit != trk.h264Pps.end() && pit->second.valid) ppsPtr = &pit->second;
    }
    if (!ppsPtr) return false;
    const auto& pps = *ppsPtr;

    const H264SpsInfo* spsPtr = nullptr;
    if (stagedSps) {
        for (const auto& s : *stagedSps) {
            if (s.spsId == pps.spsId && s.valid) spsPtr = &s;
        }
    }
    if (!spsPtr) {
        auto sit = trk.h264Sps.find(pps.spsId);
        if (sit != trk.h264Sps.end() && sit->second.valid) spsPtr = &sit->second;
    }
    if (!spsPtr) return false;
    const auto& sps = *spsPtr;

    // Validate first_mb_in_slice against picture macroblock budget (huge false-positive killer!)
    if (sps.width > 0 && sps.height > 0) {
        uint32_t maxMbs = ((sps.width + 15u) / 16u) * ((sps.height + 15u) / 16u);
        if (out.firstMb >= maxMbs) return false;
    }

    if (sps.separateColourPlaneFlag) br.skipBits(2);
    out.frameNum = br.readBits(sps.log2MaxFrameNumMinus4 + 4u);
    if (!sps.frameMbsOnlyFlag) {
        out.fieldPic = (br.readBit() != 0);
        if (out.fieldPic) out.bottomField = (br.readBit() != 0);
    }
    out.isIdr = (nalType == 5);
    out.nalRefIdc = (hdr >> 5) & 3u;
    if (out.isIdr) {
        out.idrPicId = br.readUE();
        if (out.idrPicId > 65535u) return false;
    }
    out.pocType = static_cast<uint8_t>(sps.picOrderCntType);
    if (sps.picOrderCntType == 0) {
        uint32_t bits = sps.log2MaxPicOrderCntLsbMinus4 + 4u;
        out.pocLsb = br.readBits(bits);
        out.maxPocLsb = 1u << bits;
    }
    if (!br.ok()) return false;
    out.valid = true;
    return true;
}

bool isNewH264Picture(const H264SliceMeta& prev, const H264SliceMeta& cur) noexcept {
    if (cur.firstMb == 0) return true;
    if (cur.frameNum != prev.frameNum) return true;
    if (cur.ppsId != prev.ppsId) return true;
    if (cur.fieldPic != prev.fieldPic) return true;
    if (cur.fieldPic && cur.bottomField != prev.bottomField) return true;
    if ((cur.nalRefIdc == 0) != (prev.nalRefIdc == 0)) return true;
    if (cur.isIdr != prev.isIdr) return true;
    if (cur.isIdr && cur.idrPicId != prev.idrPicId) return true;
    if (cur.pocType == 0 && prev.pocType == 0 && cur.pocLsb != prev.pocLsb) return true;
    return false;
}

} // namespace

bool parseH264AccessUnit(const uint8_t* data, uint64_t end, uint64_t pos, RefTrackModel& trk, ParsedPacket& out) {
    constexpr uint64_t kMaxPacketBytes = 64ULL * 1024ULL * 1024ULL;
    out = ParsedPacket{};
    if (!data || pos >= end) return false;
    const uint8_t nls = trk.nalLengthSize ? trk.nalLengthSize : 4u;
    const uint64_t startPos = pos;

    // Fast rejection when reference camera/encoder always prefixes every frame with AUD (e.g. Sony XAVC!)
    if (trk.refStartsWithAud) {
        if ((end - pos) < static_cast<uint64_t>(nls) + 2u) return false;
        uint32_t firstLen = readNalLen(data + pos, nls);
        if (firstLen != 2u || (data[pos + nls] & 0x9Fu) != 9u) return false;
    }

    bool hasVcl = false;
    bool hasNonVclBeforeVcl = false;
    H264SliceMeta firstSlice{};
    uint32_t nalCount = 0;
    const uint64_t maxAuBytes = trk.maxSampleSize > 0
        ? std::min<uint64_t>(kMaxPacketBytes,
                             std::max<uint64_t>(4ULL * 1024ULL * 1024ULL, static_cast<uint64_t>(trk.maxSampleSize) * 4ULL))
        : kMaxPacketBytes;

    // Stage inline SPS/PPS locally and commit ONLY if the full Access Unit succeeds (hasVcl == true).
    std::vector<H264SpsInfo> stagedSps;
    std::vector<H264PpsInfo> stagedPps;

    while (pos <= end && (end - pos) >= static_cast<uint64_t>(nls) + 1u && nalCount < 512u) {
        uint32_t nalLen = readNalLen(data + pos, nls);
        if (nalLen == 0 || nalLen > maxAuBytes || static_cast<uint64_t>(nls) + nalLen > (end - pos)) {
            break;
        }
        const uint8_t* nal = data + pos + nls;
        uint8_t hdr = nal[0];
        if (hdr & 0x80u) break; // forbidden_zero_bit must be 0
        uint8_t nalType = hdr & 0x1Fu;

        // Valid H.264 NAL types in MP4
        if (nalType == 0 || (nalType > 15 && nalType != 20)) {
            break;
        }

        if (nalType == 7) { // SPS
            if (hasVcl) break;
            H264SpsInfo sps;
            if (!parseH264SpsRbsp(nal, nalLen, sps)) break;
            // Reject implausible inline dimension mismatch if reference already gave us dimensions
            if (trk.width > 0 && trk.height > 0 &&
                (sps.width < trk.width / 2 || sps.width > trk.width * 2 ||
                 sps.height < trk.height / 2 || sps.height > trk.height * 2)) {
                break;
            }
            stagedSps.push_back(sps);
            hasNonVclBeforeVcl = true;
        } else if (nalType == 8) { // PPS
            if (hasVcl) break;
            H264PpsInfo pps;
            if (!parseH264PpsRbsp(nal, nalLen, pps)) break;
            stagedPps.push_back(pps);
            hasNonVclBeforeVcl = true;
        } else if (nalType == 9) { // AUD
            if (nalLen != 2) break; // AUD is always 2 bytes (0x09 + primary_pic_type)
            if (hasVcl || hasNonVclBeforeVcl) break;
            hasNonVclBeforeVcl = true;
        } else if (nalType == 6 || nalType == 14 || nalType == 15) { // SEI / Prefix
            if (hasVcl) break;
            hasNonVclBeforeVcl = true;
        } else if (nalType >= 1 && nalType <= 5) { // VCL slice
            H264SliceMeta sm{};
            bool okSlice = parseH264SliceHeader(
                nal, nalLen, trk,
                stagedSps.empty() ? nullptr : &stagedSps,
                stagedPps.empty() ? nullptr : &stagedPps,
                sm);
            if (!okSlice) break;
            if (hasVcl) {
                if (isNewH264Picture(firstSlice, sm)) break;
            } else {
                if (sm.firstMb != 0) break;
                firstSlice = sm;
                hasVcl = true;
            }
        } else if (nalType == 10 || nalType == 11 || nalType == 12) { // EOS, EOB, Filler
            if (!hasVcl && nalType != 12) break;
            pos += static_cast<uint64_t>(nls) + nalLen;
            ++nalCount;
            if (pos - startPos > maxAuBytes) return false;
            if (nalType == 10 || nalType == 11) break;
            continue;
        } else {
            break;
        }

        pos += static_cast<uint64_t>(nls) + nalLen;
        ++nalCount;
        if (pos - startPos > maxAuBytes) return false;
    }

    if (!hasVcl) return false;

    for (const auto& s : stagedSps) trk.h264Sps[s.spsId] = s;
    for (const auto& p : stagedPps) trk.h264Pps[p.ppsId] = p;

    out.size = static_cast<uint32_t>(pos - startPos);
    out.isIdr = firstSlice.isIdr;
    out.isKeyframe = firstSlice.isIdr;
    out.nalRefIdc = firstSlice.nalRefIdc;
    out.pocType = firstSlice.pocType;
    out.pocLsb = static_cast<int32_t>(firstSlice.pocLsb);
    out.maxPocLsb = firstSlice.maxPocLsb;
    out.frameNum = firstSlice.frameNum;
    out.valid = true;
    return true;
}

bool parseHevcAccessUnit(const uint8_t* data, uint64_t end, uint64_t pos, RefTrackModel& trk, ParsedPacket& out) {
    constexpr uint64_t kMaxPacketBytes = 64ULL * 1024ULL * 1024ULL;
    out = ParsedPacket{};
    if (!data || pos >= end) return false;
    const uint8_t nls = trk.nalLengthSize ? trk.nalLengthSize : 4u;
    const uint64_t startPos = pos;

    if (trk.refStartsWithAud) {
        if ((end - pos) < static_cast<uint64_t>(nls) + 3u) return false;
        uint32_t firstLen = readNalLen(data + pos, nls);
        if (firstLen != 3u || ((data[pos + nls] >> 1) & 0x3Fu) != 35u) return false;
    }

    bool hasVcl = false;
    bool hasPrefix = false;
    uint32_t nalCount = 0;
    const uint64_t maxAuBytes = trk.maxSampleSize > 0
        ? std::min<uint64_t>(kMaxPacketBytes,
                             std::max<uint64_t>(4ULL * 1024ULL * 1024ULL, static_cast<uint64_t>(trk.maxSampleSize) * 4ULL))
        : kMaxPacketBytes;

    std::vector<HevcSpsInfo> stagedSps;
    std::vector<HevcPpsInfo> stagedPps;

    while (pos <= end && (end - pos) >= static_cast<uint64_t>(nls) + 2u && nalCount < 512u) {
        uint32_t nalLen = readNalLen(data + pos, nls);
        if (nalLen < 2 || nalLen > maxAuBytes || static_cast<uint64_t>(nls) + nalLen > (end - pos)) break;

        const uint8_t* nal = data + pos + nls;
        uint8_t b0 = nal[0];
        uint8_t b1 = nal[1];
        if (b0 & 0x80u) break; // forbidden_zero_bit must be 0
        uint8_t nalType = (b0 >> 1) & 0x3Fu;
        uint8_t tidPlus1 = b1 & 0x07u;
        if (tidPlus1 == 0) break; // nuh_temporal_id_plus1 must be >= 1
        if (nalType > 40u) break;

        if (nalType == 32) { // VPS
            if (hasVcl) break;
            hasPrefix = true;
        } else if (nalType == 33) { // SPS
            if (hasVcl) break;
            HevcSpsInfo sps;
            if (!parseHevcSpsRbsp(nal, nalLen, sps)) break;
            if (trk.width > 0 && trk.height > 0 &&
                (sps.width < trk.width / 2 || sps.width > trk.width * 2 ||
                 sps.height < trk.height / 2 || sps.height > trk.height * 2)) {
                break;
            }
            stagedSps.push_back(sps);
            hasPrefix = true;
        } else if (nalType == 34) { // PPS
            if (hasVcl) break;
            HevcPpsInfo pps;
            if (!parseHevcPpsRbsp(nal, nalLen, pps)) break;
            stagedPps.push_back(pps);
            hasPrefix = true;
        } else if (nalType == 35) { // AUD
            if (nalLen != 3) break;
            if (hasVcl || hasPrefix) break;
            hasPrefix = true;
        } else if (nalType == 39) { // PREFIX_SEI
            if (hasVcl) break;
            hasPrefix = true;
        } else if (nalType == 40 || nalType == 38 || nalType == 36 || nalType == 37) { // SUFFIX_SEI / FD / EOS / EOB
            if (!hasVcl && nalType != 38) break;
            pos += static_cast<uint64_t>(nls) + nalLen;
            ++nalCount;
            if (pos - startPos > maxAuBytes) return false;
            if (nalType == 36 || nalType == 37) break;
            continue;
        } else if (nalType <= 31u) { // VCL slice segment
            uint8_t rbsp[64];
            size_t rbspLen = unescapeEbsp(nal + 2, std::min<size_t>(nalLen - 2, 96), rbsp, sizeof(rbsp));
            if (rbspLen < 1) break;
            BitReader br(rbsp, rbspLen);

            bool firstSlice = (br.readBit() != 0);
            if (nalType >= 16 && nalType <= 23) {
                br.skipBits(1); // no_output_of_prior_pics_flag
            }
            uint32_t ppsId = br.readUE();
            if (!br.ok() || ppsId >= 64u) break;

            const HevcPpsInfo* ppsPtr = nullptr;
            for (const auto& p : stagedPps) if (p.ppsId == ppsId) ppsPtr = &p;
            if (!ppsPtr) {
                auto pit = trk.hevcPps.find(ppsId);
                if (pit != trk.hevcPps.end() && pit->second.valid) ppsPtr = &pit->second;
            }
            if (!ppsPtr) break;

            const HevcSpsInfo* spsPtr = nullptr;
            for (const auto& s : stagedSps) if (s.spsId == ppsPtr->spsId) spsPtr = &s;
            if (!spsPtr) {
                auto sit = trk.hevcSps.find(ppsPtr->spsId);
                if (sit != trk.hevcSps.end() && sit->second.valid) spsPtr = &sit->second;
            }
            if (!spsPtr) break;

            if (hasVcl) {
                if (firstSlice) break; // Next picture begins here!
            } else {
                if (!firstSlice) break;
                if (ppsPtr->numExtraSliceHeaderBits > 0) br.skipBits(ppsPtr->numExtraSliceHeaderBits);
                uint32_t sliceType = br.readUE();
                if (!br.ok() || sliceType > 2u) break;
                if (ppsPtr->outputFlagPresentFlag) br.skipBits(1);
                if (spsPtr->separateColourPlaneFlag) br.skipBits(2);

                uint32_t pocBits = spsPtr->log2MaxPicOrderCntLsbMinus4 + 4u;
                uint32_t pocLsb = 0;
                if (nalType != 19 && nalType != 20) {
                    pocLsb = br.readBits(pocBits);
                    if (!br.ok()) break;
                }
                hasVcl = true;
                out.isIdr = (nalType == 19 || nalType == 20 || nalType == 16 || nalType == 17 || nalType == 18);
                out.isKeyframe = (nalType >= 16 && nalType <= 23);
                out.hevcNalType = nalType;
                out.hevcTemporalId = static_cast<uint8_t>(tidPlus1 - 1u);
                out.pocLsb = static_cast<int32_t>(pocLsb);
                out.maxPocLsb = 1u << pocBits;
            }
        } else {
            break;
        }

        pos += nls + nalLen;
        ++nalCount;
        if (pos - startPos > maxAuBytes) return false;
    }

    if (!hasVcl) return false;
    for (const auto& s : stagedSps) trk.hevcSps[s.spsId] = s;
    for (const auto& p : stagedPps) trk.hevcPps[p.ppsId] = p;
    out.size = static_cast<uint32_t>(pos - startPos);
    out.valid = true;
    return true;
}

bool parseAv1TemporalUnit(const uint8_t* data, uint64_t end, uint64_t pos, RefTrackModel& trk, ParsedPacket& out) noexcept {
    out = ParsedPacket{};
    const uint64_t startPos = pos;
    bool sawShownFrame = false;
    bool expectingTileGroups = false;
    bool hasKeyframe = false;
    uint32_t obuCount = 0;
    const uint64_t maxTuBytes = 32ULL * 1024ULL * 1024ULL;
    Av1SeqInfo activeSeq = trk.av1Seq;
    bool updatedSeq = false;

    while (pos < end && obuCount < 256u) {
        uint8_t hdr = data[pos];
        if (hdr & 0x80u) break; // obu_forbidden_bit must be 0
        uint8_t obuType = (hdr >> 3) & 0x0Fu;
        bool hasExt = (hdr & 0x04u) != 0;
        bool hasSize = (hdr & 0x02u) != 0;
        if (!hasSize) break; // ISO BMFF AV1 OBUs must set obu_has_size_field = 1
        if (obuType == 0 || (obuType >= 9 && obuType <= 14)) break;

        size_t hdrBytes = hasExt ? 2u : 1u;
        if (hdrBytes >= (end - pos)) break;
        uint64_t obuSize = 0;
        size_t lebBytes = 0;
        if (!readLeb128(data + pos + hdrBytes, static_cast<size_t>(std::min<uint64_t>(end - pos - hdrBytes, 8u)), obuSize, lebBytes)) break;
        if (obuSize > maxTuBytes || static_cast<uint64_t>(hdrBytes) + lebBytes > (end - pos) ||
            obuSize > (end - pos - hdrBytes - lebBytes)) break;

        const uint8_t* payload = data + pos + hdrBytes + lebBytes;
        const uint64_t totalObu = static_cast<uint64_t>(hdrBytes) + lebBytes + obuSize;

        if (obuType == 2) { // OBU_TEMPORAL_DELIMITER
            if (obuSize != 0) break;
            if (obuCount > 0) break; // Starts NEXT temporal unit
        } else if (obuType == 1) { // OBU_SEQUENCE_HEADER
            if (sawShownFrame) break;
            Av1SeqInfo seq{};
            if (!parseAv1SeqHeaderObu(payload, static_cast<size_t>(obuSize), seq)) break;
            activeSeq = seq;
            updatedSeq = true;
        } else if (obuType == 3 || obuType == 6) { // OBU_FRAME_HEADER or OBU_FRAME
            if (sawShownFrame) break; // Next temporal unit begins here!
            if (obuSize < 1) break;
            bool isShown = false;
            bool isKey = false;
            if (activeSeq.valid && activeSeq.reducedStillPictureHeader) {
                isShown = true;
                isKey = true;
            } else {
                BitReader br(payload, static_cast<size_t>(std::min<uint64_t>(obuSize, 16)));
                uint32_t showExisting = br.readBit();
                if (!br.ok()) break;
                if (showExisting) {
                    isShown = true;
                } else {
                    uint32_t frameType = br.readBits(2);
                    uint32_t showFrame = br.readBit();
                    if (!br.ok()) break;
                    isKey = (frameType == 0);
                    isShown = (showFrame != 0);
                }
            }
            if (isKey && isShown) hasKeyframe = true;
            if (isShown) {
                sawShownFrame = true;
                expectingTileGroups = (obuType == 3);
            }
            pos += totalObu;
            ++obuCount;
            if (pos - startPos > maxTuBytes) return false;
            if (sawShownFrame && !expectingTileGroups) {
                // OBU_FRAME (type 6) contains both header and tiles; check if trailing padding OBU follows
                if (pos < end && (((data[pos] >> 3) & 0x0Fu) == 15) && (data[pos] & 0x02u)) {
                    continue;
                }
                break;
            }
            continue;
        } else if (obuType == 4) { // OBU_TILE_GROUP
            if (obuCount == 0) break;
            pos += totalObu;
            ++obuCount;
            if (pos - startPos > maxTuBytes) return false;
            // Keep consuming consecutive tile groups for the same frame
            if (sawShownFrame && expectingTileGroups) {
                if (pos < end && (((data[pos] >> 3) & 0x0Fu) == 4)) continue;
                break;
            }
            continue;
        } else if (obuType == 5 || obuType == 15) { // OBU_METADATA or OBU_PADDING
            if (sawShownFrame && obuType == 5) break;
            pos += totalObu;
            ++obuCount;
            if (pos - startPos > maxTuBytes) return false;
            if (sawShownFrame && obuType == 15) break;
            continue;
        } else {
            break;
        }

        pos += totalObu;
        ++obuCount;
        if (pos - startPos > maxTuBytes) return false;
    }

    if (!sawShownFrame) return false;
    if (updatedSeq) trk.av1Seq = activeSeq;
    out.size = static_cast<uint32_t>(pos - startPos);
    out.isKeyframe = hasKeyframe;
    out.isIdr = hasKeyframe;
    out.valid = true;
    return true;
}

bool parseProResPacket(const uint8_t* data, uint64_t end, uint64_t pos, ParsedPacket& out, ProResFrameHeader* outHdr) noexcept {
    out = ParsedPacket{};
    if (pos + 28 > end) return false;
    ProResFrameHeader hdr{};
    if (!parseProResFrameHeader(data + pos, static_cast<size_t>(std::min<uint64_t>(end - pos, 256)), hdr)) {
        return false;
    }
    if (pos + hdr.frameSize > end) return false;
    out.size = hdr.frameSize;
    out.isKeyframe = true;
    out.isIdr = true;
    out.valid = true;
    if (outHdr) *outHdr = hdr;
    return true;
}

bool parseAc3Packet(const uint8_t* data, uint64_t end, uint64_t pos, ParsedPacket& out) noexcept {
    out = ParsedPacket{};
    if (pos + 6 > end) return false;
    if (data[pos] != 0x0Bu || data[pos + 1] != 0x77u) return false;
    uint8_t fscod = (data[pos + 4] >> 6) & 3u;
    uint8_t frmsizecod = data[pos + 4] & 0x3Fu;
    if (fscod >= 3u || frmsizecod >= 38u) return false;

    // ATSC A/52 Table 5.18 frame size in 16-bit words
    static constexpr uint16_t kAc3FrameWords[38][3] = {
        {64,69,96},{64,70,96},{80,87,120},{80,88,120},{96,104,144},{96,105,144},
        {112,121,168},{112,122,168},{128,139,192},{128,140,192},{160,174,240},{160,175,240},
        {192,208,288},{192,209,288},{224,243,336},{224,244,336},{256,278,384},{256,279,384},
        {320,348,480},{320,349,480},{384,417,576},{384,418,576},{448,487,672},{448,488,672},
        {512,557,768},{512,558,768},{640,696,960},{640,697,960},{768,835,1152},{768,836,1152},
        {896,975,1344},{896,976,1344},{1024,1114,1536},{1024,1115,1536},{1152,1253,1728},{1152,1254,1728},
        {1280,1393,1920},{1280,1394,1920}
    };
    uint32_t frameBytes = static_cast<uint32_t>(kAc3FrameWords[frmsizecod][fscod]) * 2u;
    if (pos + frameBytes > end) return false;
    out.size = frameBytes;
    out.isKeyframe = true;
    out.valid = true;
    return true;
}

bool parseMp3Packet(const uint8_t* data, uint64_t end, uint64_t pos, ParsedPacket& out) noexcept {
    out = ParsedPacket{};
    if (pos + 4 > end) return false;
    if (data[pos] != 0xFFu || (data[pos + 1] & 0xE0u) != 0xE0u) return false;
    uint8_t ver = (data[pos + 1] >> 3) & 3u;
    uint8_t layer = (data[pos + 1] >> 1) & 3u;
    uint8_t brIdx = (data[pos + 2] >> 4) & 0x0Fu;
    uint8_t srIdx = (data[pos + 2] >> 2) & 3u;
    uint8_t pad = (data[pos + 2] >> 1) & 1u;
    if (ver == 1 || layer != 1 || brIdx == 0 || brIdx == 15 || srIdx == 3) return false; // Layer III

    static constexpr uint32_t kBrV1L3[16] = {0,32,40,48,56,64,80,96,112,128,160,192,224,256,320,0};
    static constexpr uint32_t kBrV2L3[16] = {0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0};
    static constexpr uint32_t kSrV1[3] = {44100, 48000, 32000};
    static constexpr uint32_t kSrV2[3] = {22050, 24000, 16000};
    static constexpr uint32_t kSrV25[3] = {11025, 12000, 8000};

    uint32_t bitrate = ((ver == 3) ? kBrV1L3[brIdx] : kBrV2L3[brIdx]) * 1000u;
    uint32_t sr = (ver == 3) ? kSrV1[srIdx] : (ver == 2 ? kSrV2[srIdx] : kSrV25[srIdx]);
    uint32_t coeff = (ver == 3) ? 144u : 72u;
    uint32_t frameBytes = (coeff * bitrate) / sr + pad;
    if (frameBytes < 24 || pos + frameBytes > end) return false;
    out.size = frameBytes;
    out.isKeyframe = true;
    out.valid = true;
    return true;
}

bool matchDataTrackPacket(const uint8_t* data, uint64_t end, uint64_t pos, const RefTrackModel& trk, ParsedPacket& out) noexcept {
    out = ParsedPacket{};
    const auto& fp = trk.dataFingerprint;
    if (!fp.valid || fp.fixedSize == 0) return false;
    if (pos + fp.fixedSize > end) return false;
    for (uint32_t i = 0; i < fp.checkLen; ++i) {
        if (fp.mask[i] && data[pos + i] != fp.pattern[i]) return false;
    }
    out.size = fp.fixedSize;
    out.isKeyframe = true;
    out.valid = true;
    return true;
}

// ---------------------------------------------------------------------------
// POC -> Exact CTTS & ELST Solver (H.264 & HEVC B-frames + B-pyramids)
// ---------------------------------------------------------------------------
void computeVideoCttsAndElst(RecoveredTrack& track) {
    if (track.samples.empty() || !track.model.isVideo) return;
    const uint32_t fcc = track.model.codecFourcc;
    const bool isH264 = (fcc == makeFourCC('a','v','c','1') || fcc == makeFourCC('a','v','c','3'));
    const bool isHevc = (fcc == makeFourCC('h','v','c','1') || fcc == makeFourCC('h','e','v','1'));
    if (!isH264 && !isHevc) return;

    const size_t n = track.samples.size();

    // Sort within each IDR-bounded segment to derive exact display index per decode index
    std::vector<int64_t> dispIdx(n, 0);
    size_t segStart = 0;
    while (segStart < n) {
        size_t segEnd = segStart + 1;
        while (segEnd < n && !track.samples[segEnd].isIdr) {
            ++segEnd;
        }
        std::vector<size_t> order(segEnd - segStart);
        std::iota(order.begin(), order.end(), segStart);
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            return track.samples[a].poc < track.samples[b].poc;
        });
        for (size_t rank = 0; rank < order.size(); ++rank) {
            dispIdx[order[rank]] = static_cast<int64_t>(segStart + rank);
        }
        segStart = segEnd;
    }

    int64_t minShift = 0;
    bool anyReorder = false;
    for (size_t i = 0; i < n; ++i) {
        int64_t shift = dispIdx[i] - static_cast<int64_t>(i);
        if (shift != 0) anyReorder = true;
        if (shift < minShift) minShift = shift;
    }

    if (!anyReorder) {
        track.hasCtts = false;
        track.elstMediaTime = 0;
        return;
    }

    const uint32_t delta = track.model.dominantSampleDelta ? track.model.dominantSampleDelta : 1001u;
    track.hasCtts = true;
    track.elstMediaTime = static_cast<uint32_t>((-minShift) * static_cast<int64_t>(delta));
    for (size_t i = 0; i < n; ++i) {
        int64_t shift = dispIdx[i] - static_cast<int64_t>(i);
        track.samples[i].cttsOffset = static_cast<uint32_t>((shift - minShift) * static_cast<int64_t>(delta));
    }
}

// ---------------------------------------------------------------------------
// Unified Reference-Guided mdat Walker (Single + Multi-Track + PCM + Telemetry)
// ---------------------------------------------------------------------------
namespace {

bool isTrackSelfDelimiting(const RefTrackModel& m) noexcept {
    if (m.isVideo) return true;
    if (m.isData && m.dataFingerprint.valid) return true;
    if (m.isAudio) {
        if (m.codecFourcc == makeFourCC('m','p','4','a') && m.aacConfig.valid) return true;
        if (m.codecFourcc == makeFourCC('m','p','4','a') && (m.esdsObjectType == 0x69 || m.esdsObjectType == 0x6B)) return true;
        if (m.codecFourcc == makeFourCC('.','m','p','3')) return true;
        if (m.codecFourcc == makeFourCC('a','c','-','3')) return true;
    }
    return false;
}

bool tryParseSelfDelimitingTrack(const uint8_t* data,
                                 uint64_t end,
                                 uint64_t pos,
                                 RefTrackModel& trk,
                                 ParsedPacket& out) {
    if (!data || pos >= end) return false;
    const uint32_t fcc = trk.codecFourcc;
    if (trk.isVideo) {
        if (fcc == makeFourCC('a','v','c','1') || fcc == makeFourCC('a','v','c','3')) {
            return parseH264AccessUnit(data, end, pos, trk, out);
        }
        if (fcc == makeFourCC('h','v','c','1') || fcc == makeFourCC('h','e','v','1')) {
            return parseHevcAccessUnit(data, end, pos, trk, out);
        }
        if (fcc == makeFourCC('a','v','0','1')) {
            return parseAv1TemporalUnit(data, end, pos, trk, out);
        }
        if (fcc == makeFourCC('a','p','c','h') || fcc == makeFourCC('a','p','c','n') ||
            fcc == makeFourCC('a','p','c','s') || fcc == makeFourCC('a','p','c','o') ||
            fcc == makeFourCC('a','p','4','h') || fcc == makeFourCC('a','p','4','x')) {
            return parseProResPacket(data, end, pos, out);
        }
        return false;
    }
    if (trk.isData) {
        return matchDataTrackPacket(data, end, pos, trk, out);
    }
    if (trk.isAudio) {
        if (fcc == makeFourCC('m','p','4','a') && trk.aacConfig.valid) {
            size_t pktBytes = 0;
            if (parseAacRawDataBlock(trk.aacConfig, data + pos, static_cast<size_t>(std::min<uint64_t>(end - pos, 8192)), pktBytes) &&
                pktBytes > 0) {
                out = ParsedPacket{};
                out.size = static_cast<uint32_t>(pktBytes);
                out.isKeyframe = true;
                out.valid = true;
                return true;
            }
            return false;
        }
        if ((fcc == makeFourCC('m','p','4','a') && (trk.esdsObjectType == 0x69 || trk.esdsObjectType == 0x6B)) ||
            fcc == makeFourCC('.','m','p','3')) {
            return parseMp3Packet(data, end, pos, out);
        }
        if (fcc == makeFourCC('a','c','-','3')) {
            return parseAc3Packet(data, end, pos, out);
        }
    }
    return false;
}

bool matchAnySelfDelimiting(const uint8_t* data,
                            uint64_t end,
                            uint64_t pos,
                            std::vector<RecoveredTrack>& tracks,
                            int& outTrackIdx,
                            ParsedPacket& outPkt) {
    // Priority: Video first, then fingerprinted Data, then self-delimiting Audio
    for (int pass = 0; pass < 3; ++pass) {
        for (size_t i = 0; i < tracks.size(); ++i) {
            auto& m = tracks[i].model;
            if (pass == 0 && !m.isVideo) continue;
            if (pass == 1 && !m.isData) continue;
            if (pass == 2 && !m.isAudio) continue;
            if (!isTrackSelfDelimiting(m)) continue;
            ParsedPacket p{};
            if (tryParseSelfDelimitingTrack(data, end, pos, m, p) && p.size > 0) {
                outTrackIdx = static_cast<int>(i);
                outPkt = p;
                return true;
            }
        }
    }
    return false;
}

// Strict 2-packet chain confirmation for SIMD bad-sector resync & PCM gap ending!
// Never accept a single isolated match inside raw PCM or garbage bytes.
bool confirmSyncPoint(const uint8_t* data,
                      uint64_t end,
                      uint64_t syncPos,
                      std::vector<RecoveredTrack>& tracks,
                      bool requireNonAudioFirst) {
    int t1 = -1;
    ParsedPacket p1{};
    if (!matchAnySelfDelimiting(data, end, syncPos, tracks, t1, p1) || p1.size == 0) return false;
    if (requireNonAudioFirst && tracks[t1].model.isAudio) return false;
    if (p1.size > (end - syncPos)) return false;
    uint64_t nextPos = syncPos + p1.size;
    if (nextPos == end) return true;
    int t2 = -1;
    ParsedPacket p2{};
    if (matchAnySelfDelimiting(data, end, nextPos, tracks, t2, p2) && p2.size > 0) return true;
    return false;
}

// Fast SIMD-accelerated search for next confirmed sync point with cancel & work budget
uint64_t findNextSyncPoint(const uint8_t* data,
                           uint64_t end,
                           uint64_t startPos,
                           uint64_t maxSearchBytes,
                           std::vector<RecoveredTrack>& tracks,
                           bool requireNonAudioFirst,
                           bool useSimd,
                           volatile int32_t* cancelFlag) {
    constexpr uint32_t kMaxSyncCandidates = 250000u;
    if (!data || startPos >= end) return UINT64_MAX;
    const uint64_t searchEnd = startPos + std::min<uint64_t>(end - startPos, maxSearchBytes);
    uint32_t candidatesChecked = 0;

    // Collect hints: ProRes 'icpf', AVCC/HVCC 0x00 0x00 prefix, or fingerprinted data prefix
    bool hasProRes = false;
    bool hasAvccOrHvcc = false;
    bool hasDataFp = false;
    uint8_t fp0 = 0, fp1 = 0;
    for (const auto& t : tracks) {
        uint32_t f = t.model.codecFourcc;
        if (f == makeFourCC('a','p','c','h') || f == makeFourCC('a','p','c','n') ||
            f == makeFourCC('a','p','c','s') || f == makeFourCC('a','p','c','o') ||
            f == makeFourCC('a','p','4','h') || f == makeFourCC('a','p','4','x')) {
            hasProRes = true;
        }
        if (f == makeFourCC('a','v','c','1') || f == makeFourCC('a','v','c','3') ||
            f == makeFourCC('h','v','c','1') || f == makeFourCC('h','e','v','1')) {
            hasAvccOrHvcc = true;
        }
        if (t.model.isData && t.model.dataFingerprint.valid &&
            t.model.dataFingerprint.mask[0] && t.model.dataFingerprint.mask[1]) {
            hasDataFp = true;
            fp0 = t.model.dataFingerprint.pattern[0];
            fp1 = t.model.dataFingerprint.pattern[1];
        }
    }

    if (hasProRes && (searchEnd - startPos) >= 8) {
        uint64_t scan = startPos + 4;
        while (scan < searchEnd && candidatesChecked < kMaxSyncCandidates) {
            if ((candidatesChecked & 255u) == 0 && isCancelRequested(cancelFlag)) return UINT64_MAX;
            uint64_t hit = simdFindFourCC(data, searchEnd, scan, makeFourCC('i','c','p','f'), useSimd);
            if (hit == UINT64_MAX || hit < 4) break;
            uint64_t cand = hit - 4;
            ++candidatesChecked;
            if (cand >= startPos && confirmSyncPoint(data, end, cand, tracks, requireNonAudioFirst)) {
                return cand;
            }
            if (searchEnd - hit <= 4) break;
            scan = hit + 4;
        }
    }

    // Fast path for files with AVCC/HVCC + optional fingerprinted telemetry (e.g. Sony XAVC!)
    // Look for either data fingerprint pair OR 0x00 0x00 NAL length prefix via AVX2!
    if (hasAvccOrHvcc && requireNonAudioFirst) {
        uint64_t pos = startPos;
        while (pos <= searchEnd && (searchEnd - pos) >= 6 && candidatesChecked < kMaxSyncCandidates) {
            if ((candidatesChecked & 255u) == 0 && isCancelRequested(cancelFlag)) return UINT64_MAX;
            uint64_t h1 = simdFindBytePair(data, searchEnd, pos, 0x00, 0x00, useSimd);
            uint64_t h2 = hasDataFp ? simdFindBytePair(data, searchEnd, pos, fp0, fp1, useSimd) : UINT64_MAX;
            uint64_t hit = std::min(h1, h2);
            if (hit == UINT64_MAX || hit >= searchEnd) break;
            // Fast skip over contiguous zero-filled padding (4+ zero bytes cannot start a valid NAL or telemetry packet)
            if ((searchEnd - hit) >= 8 && readBE32(data + hit) == 0u) {
                uint64_t z = hit + 4;
                while ((searchEnd - z) >= 8) {
                    uint64_t w = 0;
                    std::memcpy(&w, data + z, 8);
                    if (w != 0) break;
                    z += 8;
                }
                while (z < searchEnd && data[z] == 0) ++z;
                // Step back up to 3 bytes so a valid 00 00 00 xx NAL length right after zeros is still tested
                pos = (z >= hit + 4) ? (z - 3) : (hit + 1);
                continue;
            }
            ++candidatesChecked;
            if (confirmSyncPoint(data, end, hit, tracks, requireNonAudioFirst)) {
                return hit;
            }
            pos = hit + 1;
        }
        return UINT64_MAX;
    }

    // General byte-by-byte / SIMD-assisted scan (handles AV1, AAC, AC-3, MP3, H.264, HEVC)
    for (uint64_t pos = startPos; pos <= searchEnd && (searchEnd - pos) >= 2 && candidatesChecked < kMaxSyncCandidates; ++pos) {
        if ((candidatesChecked & 255u) == 0 && isCancelRequested(cancelFlag)) return UINT64_MAX;
        // Quick skip over long zero runs
        if (data[pos] == 0 && (searchEnd - pos) >= 64) {
            uint64_t z = 0;
            while ((searchEnd - pos - z) >= 8) {
                uint64_t w = 0;
                std::memcpy(&w, data + pos + z, 8);
                if (w != 0) break;
                z += 8;
            }
            if (z >= 32) {
                pos += z - 4; // Keep up to 4 zeros in case a 4-byte NAL len starts right after zeros
                continue;
            }
        }
        ++candidatesChecked;
        if (confirmSyncPoint(data, end, pos, tracks, requireNonAudioFirst)) {
            return pos;
        }
    }
    return UINT64_MAX;
}

// Distinguish genuine uncompressed 16-bit PCM audio from uniform random bad-sector garbage.
// Uniform random 16-bit words have E[|s[i+1]-s[i]|] ~= 21845 and E[|s[i]|] ~= 16384,
// whereas real 44.1/48 kHz audio has strong sample-to-sample correlation.
bool looksLikeRandomGarbageNotPcm(const uint8_t* data, uint64_t len, uint32_t codecFourcc, uint32_t channels) noexcept {
    if (len < 256 || channels == 0 || channels > 8) return false;
    const bool isBe16 = (codecFourcc == makeFourCC('t','w','o','s'));
    const bool isLe16 = (codecFourcc == makeFourCC('s','o','w','t'));
    if (!isBe16 && !isLe16) return false;

    const uint32_t stride = channels * 2u;
    const uint64_t frames = std::min<uint64_t>(len / stride, 256u);
    if (frames < 32) return false;

    auto readS16 = [&](uint64_t off) noexcept -> int32_t {
        uint16_t u = isBe16
            ? static_cast<uint16_t>((static_cast<uint16_t>(data[off]) << 8) | data[off + 1])
            : static_cast<uint16_t>((static_cast<uint16_t>(data[off + 1]) << 8) | data[off]);
        return static_cast<int16_t>(u);
    };

    uint64_t sumAbs = 0;
    uint64_t sumDiff = 0;
    int32_t prev = readS16(0);
    for (uint64_t i = 1; i < frames; ++i) {
        int32_t cur = readS16(i * stride);
        sumAbs += static_cast<uint64_t>(std::abs(cur));
        sumDiff += static_cast<uint64_t>(std::abs(cur - prev));
        prev = cur;
    }
    double avgAbs = static_cast<double>(sumAbs) / static_cast<double>(frames - 1);
    double avgDiff = static_cast<double>(sumDiff) / static_cast<double>(frames - 1);
    // Uniform random: avgAbs ~ 16384, avgDiff ~ 21845 (ratio ~ 1.33)
    return (avgAbs > 12000.0 && avgDiff > 15500.0 && (avgDiff / (avgAbs + 1.0)) > 1.05);
}

} // namespace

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
                                 volatile int32_t* cancelFlag) {
    constexpr uint64_t kMaxAllowedSkipBytes = 256ULL * 1024ULL * 1024ULL;
    ScanResult res{};
    effectiveEnd = std::min(effectiveEnd, fileSize);
    lastNonZeroEnd = std::min(lastNonZeroEnd, effectiveEnd);
    maxBadSectorSkipBytes = std::min<uint64_t>(maxBadSectorSkipBytes, kMaxAllowedSkipBytes);
    if (!data || mdatPayloadStart >= effectiveEnd || !refModel.valid) {
        res.error = "Invalid mdat scan range or reference model";
        return res;
    }

    // Initialize tracks from reference model
    int pcmTrackIdx = -1;
    int opusTrackIdx = -1;
    for (const auto& rm : refModel.tracks) {
        if (rm.isData && !keepDataTracks) continue;
        RecoveredTrack rt{};
        rt.model = rm;
        if (rm.isPcm && pcmTrackIdx < 0) pcmTrackIdx = static_cast<int>(res.tracks.size());
        if (rm.codecFourcc == makeFourCC('O','p','u','s') && opusTrackIdx < 0) opusTrackIdx = static_cast<int>(res.tracks.size());
        res.tracks.push_back(std::move(rt));
    }
    if (res.tracks.empty()) {
        res.error = "No active tracks to recover";
        return res;
    }

    // Per-track POC state (64-bit) + multi-track DTS balance state
    struct TrackRuntime {
        int64_t prevPocMsb = 0;
        int64_t prevPocLsb = 0;
        double currentDtsSec = 0.0;
        uint32_t currentChunkRun = 0;
    };
    std::vector<TrackRuntime> runtime(res.tracks.size());
    int lastAudioTrackIdx = -1;

    // Helper to commit a parsed packet into a track
    auto commitPacket = [&](int trkIdx, uint64_t pktPos, const ParsedPacket& p) {
        auto& rt = res.tracks[trkIdx];
        auto& st = runtime[trkIdx];
        RecoveredSample s{};
        s.offset = pktPos;
        s.size = p.size;
        s.sampleCount = 1;
        s.duration = rt.model.dominantSampleDelta ? rt.model.dominantSampleDelta : 1u;
        s.isKeyframe = p.isKeyframe;
        s.isIdr = p.isIdr;

        // Compute exact 64-bit POC for H.264 / HEVC
        const uint32_t fcc = rt.model.codecFourcc;
        if (fcc == makeFourCC('a','v','c','1') || fcc == makeFourCC('a','v','c','3')) {
            if (p.pocType == 0 && p.maxPocLsb > 0) {
                int64_t maxLsb = static_cast<int64_t>(p.maxPocLsb);
                int64_t curLsb = static_cast<int64_t>(p.pocLsb);
                int64_t pocMsb = 0;
                if (p.isIdr) {
                    pocMsb = 0;
                    st.prevPocMsb = 0;
                    st.prevPocLsb = 0;
                } else {
                    if (curLsb < st.prevPocLsb && (st.prevPocLsb - curLsb) >= (maxLsb / 2)) {
                        pocMsb = st.prevPocMsb + maxLsb;
                    } else if (curLsb > st.prevPocLsb && (curLsb - st.prevPocLsb) > (maxLsb / 2)) {
                        pocMsb = st.prevPocMsb - maxLsb;
                    } else {
                        pocMsb = st.prevPocMsb;
                    }
                }
                s.poc = pocMsb + curLsb;
                if (p.nalRefIdc != 0) {
                    st.prevPocMsb = pocMsb;
                    st.prevPocLsb = curLsb;
                }
            } else {
                s.poc = static_cast<int64_t>(rt.samples.size());
            }
        } else if (fcc == makeFourCC('h','v','c','1') || fcc == makeFourCC('h','e','v','1')) {
            if (p.maxPocLsb > 0) {
                int64_t maxLsb = static_cast<int64_t>(p.maxPocLsb);
                int64_t curLsb = static_cast<int64_t>(p.pocLsb);
                int64_t pocMsb = 0;
                if (p.isIdr) {
                    pocMsb = 0;
                    st.prevPocMsb = 0;
                    st.prevPocLsb = 0;
                } else {
                    if (curLsb < st.prevPocLsb && (st.prevPocLsb - curLsb) >= (maxLsb / 2)) {
                        pocMsb = st.prevPocMsb + maxLsb;
                    } else if (curLsb > st.prevPocLsb && (curLsb - st.prevPocLsb) > (maxLsb / 2)) {
                        pocMsb = st.prevPocMsb - maxLsb;
                    } else {
                        pocMsb = st.prevPocMsb;
                    }
                }
                s.poc = pocMsb + curLsb;
                // ITU-T H.265 8.3.1: update prevTid0Pic only for Tid==0 non-RASL/RADL/SLNR pictures
                uint8_t nt = p.hevcNalType;
                bool isDiscardable = (nt == 0 || nt == 2 || nt == 4 || nt == 6 || nt == 7 ||
                                      nt == 8 || nt == 9 || nt == 10 || nt == 12 || nt == 14);
                if (p.hevcTemporalId == 0 && !isDiscardable) {
                    st.prevPocMsb = pocMsb;
                    st.prevPocLsb = curLsb;
                }
            } else {
                s.poc = static_cast<int64_t>(rt.samples.size());
            }
        }

        rt.samples.push_back(s);
        rt.totalSampleCount += 1;
        rt.totalBytes += p.size;
        rt.totalDurationTicks += s.duration;
        if (p.isKeyframe) rt.keyframeCount += 1;
        if (rt.model.timescale > 0) {
            st.currentDtsSec = static_cast<double>(rt.totalDurationTicks) / static_cast<double>(rt.model.timescale);
        }
        res.recoveredPayloadBytes += p.size;

        if (rt.model.isAudio) {
            if (lastAudioTrackIdx == trkIdx) {
                ++st.currentChunkRun;
            } else {
                if (lastAudioTrackIdx >= 0) runtime[lastAudioTrackIdx].currentChunkRun = 0;
                lastAudioTrackIdx = trkIdx;
                st.currentChunkRun = 1;
            }
        }
    };

    // Split any large PCM region cleanly into <= 2 GiB chunks so uint32_t sample size never wraps
    auto commitPcmRegion = [&](uint64_t startOff, uint64_t totalBytes, uint32_t bpf, uint32_t sr) {
        auto& pcmTrk = res.tracks[pcmTrackIdx];
        const uint64_t maxChunkBytes = (0x7FFFFFFFULL / bpf) * bpf;
        uint64_t rem = (totalBytes / bpf) * bpf;
        uint64_t curOff = startOff;
        while (rem >= bpf) {
            uint64_t piece = std::min(rem, maxChunkBytes);
            RecoveredSample s{};
            s.offset = curOff;
            s.size = static_cast<uint32_t>(piece);
            s.sampleCount = static_cast<uint32_t>(piece / bpf);
            s.duration = 1;
            s.isKeyframe = true;
            pcmTrk.samples.push_back(s);
            pcmTrk.totalSampleCount += s.sampleCount;
            pcmTrk.totalBytes += piece;
            pcmTrk.totalDurationTicks += s.sampleCount;
            res.recoveredPayloadBytes += piece;
            curOff += piece;
            rem -= piece;
        }
        if (sr > 0) {
            runtime[pcmTrackIdx].currentDtsSec = static_cast<double>(pcmTrk.totalDurationTicks) / static_cast<double>(sr);
        }
    };

    const uint64_t totalScanRange = effectiveEnd - mdatPayloadStart;
    uint64_t pos = mdatPayloadStart;
    uint64_t nextProgressReport = mdatPayloadStart + std::max<uint64_t>(totalScanRange / 32, 1024 * 1024);
    uint64_t iterCount = 0;

    while (pos < effectiveEnd) {
        if ((++iterCount & 255u) == 0) {
            if (isCancelRequested(cancelFlag)) {
                res.cancelled = true;
                return res;
            }
            if (progressCb && pos >= nextProgressReport) {
                progressCb(pos - mdatPayloadStart, totalScanRange);
                nextProgressReport = pos + std::max<uint64_t>(totalScanRange / 32, 1024 * 1024);
            }
        }

        // 1. Try Video tracks first, then Fingerprinted Data tracks
        bool matched = false;
        for (int pass = 0; pass < 2 && !matched; ++pass) {
            for (size_t i = 0; i < res.tracks.size(); ++i) {
                auto& m = res.tracks[i].model;
                if (pass == 0 && !m.isVideo) continue;
                if (pass == 1 && !m.isData) continue;
                if (!isTrackSelfDelimiting(m)) continue;
                ParsedPacket p{};
                if (tryParseSelfDelimitingTrack(data, effectiveEnd, pos, m, p) && p.size > 0 && p.size <= (effectiveEnd - pos)) {
                    commitPacket(static_cast<int>(i), pos, p);
                    pos += p.size;
                    matched = true;
                    break;
                }
            }
        }
        if (matched) continue;

        // 2. Try self-delimiting Audio tracks (supports multi-track OBS disambiguation!)
        {
            struct AudioCand { int idx; ParsedPacket pkt; };
            AudioCand cands[16];
            int candCount = 0;
            for (size_t i = 0; i < res.tracks.size() && candCount < 16; ++i) {
                auto& m = res.tracks[i].model;
                if (!m.isAudio || !isTrackSelfDelimiting(m)) continue;
                ParsedPacket p{};
                if (tryParseSelfDelimitingTrack(data, effectiveEnd, pos, m, p) && p.size > 0 && p.size <= (effectiveEnd - pos)) {
                    cands[candCount++] = {static_cast<int>(i), p};
                }
            }
            if (candCount > 0) {
                int best = 0;
                if (candCount > 1) {
                    // Check if we are mid-chunk on a multi-sample chunked audio track
                    bool keptChunk = false;
                    if (lastAudioTrackIdx >= 0) {
                        uint32_t typSpc = res.tracks[lastAudioTrackIdx].model.typicalSamplesPerChunk;
                        if (typSpc > 1 && runtime[lastAudioTrackIdx].currentChunkRun < typSpc) {
                            for (int c = 0; c < candCount; ++c) {
                                if (cands[c].idx == lastAudioTrackIdx) {
                                    best = c;
                                    keptChunk = true;
                                    break;
                                }
                            }
                        }
                    }
                    if (!keptChunk) {
                        // Min-DTS-First with reference firstSampleOffset tie-breaker!
                        for (int c = 1; c < candCount; ++c) {
                            double dCur = runtime[cands[c].idx].currentDtsSec;
                            double dBest = runtime[cands[best].idx].currentDtsSec;
                            if (dCur + 1e-6 < dBest) {
                                best = c;
                            } else if (std::abs(dCur - dBest) <= 1e-6) {
                                if (res.tracks[cands[c].idx].model.firstSampleOffset <
                                    res.tracks[cands[best].idx].model.firstSampleOffset) {
                                    best = c;
                                }
                            }
                        }
                    }
                }
                commitPacket(cands[best].idx, pos, cands[best].pkt);
                pos += cands[best].pkt.size;
                continue;
            }
        }

        // 3. Opus track (TOC-validated gap-to-next-sync packet sizing)
        if (opusTrackIdx >= 0) {
            auto& om = res.tracks[opusTrackIdx].model;
            uint8_t toc = data[pos];
            bool tocMatches = !om.hasRefOpusToc || ((toc & 0xFCu) == (om.refOpusToc & 0xFCu));
            if (tocMatches) {
                uint32_t maxOpus = static_cast<uint32_t>(
                    std::min<uint64_t>(65536ULL, std::max<uint64_t>(static_cast<uint64_t>(om.maxSampleSize) * 2ULL, 1500ULL)));
                uint32_t minOpus = std::max<uint32_t>(om.minSampleSize / 2u, 3u);
                if (minOpus < (effectiveEnd - pos)) {
                    uint64_t nextSync = findNextSyncPoint(
                        data, effectiveEnd, pos + minOpus, maxOpus, res.tracks, true, useSimd, cancelFlag);
                    if (isCancelRequested(cancelFlag)) { res.cancelled = true; return res; }
                    if (nextSync != UINT64_MAX && nextSync > pos && (nextSync - pos) <= maxOpus) {
                        ParsedPacket p{};
                        p.size = static_cast<uint32_t>(nextSync - pos);
                        p.isKeyframe = true;
                        p.valid = true;
                        commitPacket(opusTrackIdx, pos, p);
                        pos = nextSync;
                        continue;
                    }
                }
            }
        }

        // 4. O(1) stop when only trailing zero padding remains (e.g. FAT32/exFAT zero tail)
        if (pos >= lastNonZeroEnd) {
            break;
        }

        // 5. Unframed PCM Audio Track Gap Claiming (e.g. Sony XAVC `twos` 16-bit BE PCM!)
        if (pcmTrackIdx >= 0) {
            auto& pcmTrk = res.tracks[pcmTrackIdx];
            uint32_t bpf = pcmTrk.model.pcmBytesPerSample ? pcmTrk.model.pcmBytesPerSample : 4u;
            uint32_t sr = pcmTrk.model.sampleRate ? pcmTrk.model.sampleRate : 48000u;

            // Find next confirmed non-audio sync point (next video GOP or next rtmd chunk)
            uint64_t syncPos = UINT64_MAX;
            if (bpf < (effectiveEnd - pos)) {
                syncPos = findNextSyncPoint(
                    data, effectiveEnd, pos + bpf, maxBadSectorSkipBytes, res.tracks, true, useSimd, cancelFlag);
                if (isCancelRequested(cancelFlag)) { res.cancelled = true; return res; }
            }
            uint64_t gapEnd = (syncPos != UINT64_MAX) ? syncPos : std::min(effectiveEnd, lastNonZeroEnd);
            if (syncPos == UINT64_MAX && lastNonZeroEnd > pos) {
                // Allow rounding up to complete the final PCM sample if it ended in zero bytes
                uint64_t rem = (lastNonZeroEnd - pos) % bpf;
                if (rem != 0 && (bpf - rem) <= (effectiveEnd - lastNonZeroEnd)) {
                    gapEnd = lastNonZeroEnd + (bpf - rem);
                }
            }

            if (gapEnd > pos) {
                uint64_t gapBytes = gapEnd - pos;

                // Estimate expected PCM bytes from video duration lead (bounded against overflow)
                double maxVidSec = 0.0;
                for (size_t i = 0; i < res.tracks.size(); ++i) {
                    if (res.tracks[i].model.isVideo && runtime[i].currentDtsSec > maxVidSec) {
                        maxVidSec = runtime[i].currentDtsSec;
                    }
                }
                double pcmLeadSec = std::clamp(maxVidSec - runtime[pcmTrackIdx].currentDtsSec, 0.0, 3600.0);
                uint64_t expectedPcmBytes = static_cast<uint64_t>(std::llround(pcmLeadSec * static_cast<double>(sr))) * bpf;
                uint64_t refChunkBytes = static_cast<uint64_t>(pcmTrk.model.typicalSamplesPerChunk) * bpf;
                uint64_t maxCleanChunk = std::max<uint64_t>({
                    expectedPcmBytes * 2ULL + 65536ULL,
                    refChunkBytes * 2ULL + 65536ULL,
                    512ULL * 1024ULL
                });

                const bool isGarbage = looksLikeRandomGarbageNotPcm(data + pos, gapBytes, pcmTrk.model.codecFourcc,
                                                                    pcmTrk.model.channels ? pcmTrk.model.channels : 2u);

                if (isGarbage && syncPos != UINT64_MAX) {
                    res.skippedGarbageBytes += (syncPos - pos);
                    res.badSectorCount += 1;
                    pos = syncPos;
                    continue;
                } else if (isGarbage && syncPos == UINT64_MAX) {
                    // Partial truncated non-PCM packet at EOF (e.g. mid-frame crash) - stop cleanly
                    break;
                } else if (gapBytes <= maxCleanChunk && (gapBytes % bpf) == 0 && syncPos != UINT64_MAX) {
                    // Clean, exact PCM chunk!
                    commitPcmRegion(pos, gapBytes, bpf, sr);
                    pos = syncPos;
                    continue;
                } else if (syncPos == UINT64_MAX) {
                    // Check if EOF cut occurred mid-way through a video AUD or telemetry packet rather than PCM
                    bool looksLikeTruncatedVideo = (gapBytes >= 6 && data[pos] == 0 && data[pos + 1] == 0 &&
                                                    data[pos + 2] == 0 && data[pos + 3] == 2 && (data[pos + 4] & 0x1Fu) == 9);
                    if (looksLikeTruncatedVideo) break;
                    // EOF truncated mid-PCM chunk!
                    uint64_t claimBytes = (gapBytes / bpf) * bpf;
                    uint64_t slack = static_cast<uint64_t>(sr) * bpf;
                    if (expectedPcmBytes > 0 && expectedPcmBytes <= UINT64_MAX - slack &&
                        claimBytes > expectedPcmBytes + slack) {
                        claimBytes = (expectedPcmBytes / bpf) * bpf;
                    }
                    if (claimBytes >= bpf) {
                        commitPcmRegion(pos, claimBytes, bpf, sr);
                    }
                    break;
                } else {
                    // Bad sector garbage injected inside or right after PCM gap!
                    uint64_t claimBytes = 0;
                    if (expectedPcmBytes > 0 && expectedPcmBytes < gapBytes) {
                        claimBytes = (expectedPcmBytes / bpf) * bpf;
                        if (claimBytes >= bpf) {
                            commitPcmRegion(pos, claimBytes, bpf, sr);
                        }
                    }
                    res.skippedGarbageBytes += (syncPos - pos - claimBytes);
                    res.badSectorCount += 1;
                    pos = syncPos;
                    continue;
                }
            }
            break;
        }

        // 6. General Bad-Sector SIMD Resync (when no PCM track exists)
        if (effectiveEnd - pos <= 1) break;
        uint64_t syncPos = findNextSyncPoint(
            data, effectiveEnd, pos + 1, maxBadSectorSkipBytes, res.tracks, false, useSimd, cancelFlag);
        if (isCancelRequested(cancelFlag)) { res.cancelled = true; return res; }
        if (syncPos == UINT64_MAX) {
            // Reached unrecoverable tail / truncated final packet at EOF
            break;
        }
        res.skippedGarbageBytes += (syncPos - pos);
        res.badSectorCount += 1;
        pos = syncPos;
    }

    res.scannedBytes = (pos >= mdatPayloadStart) ? (pos - mdatPayloadStart) : 0;

    // Post-process video tracks: compute exact B-frame CTTS + ELST from POC
    bool anySamples = false;
    for (auto& t : res.tracks) {
        if (!t.samples.empty()) {
            anySamples = true;
            computeVideoCttsAndElst(t);
        }
    }

    if (progressCb) progressCb(totalScanRange, totalScanRange);
    if (!anySamples) {
        res.error = "No valid media packets found in mdat";
        return res;
    }
    res.ok = true;
    return res;
}

// ---------------------------------------------------------------------------
// Blind Zero-Reference Apple ProRes AVX2 Scanner
// ---------------------------------------------------------------------------
ScanResult scanMdatBlindProRes(const uint8_t* data,
                               uint64_t fileSize,
                               uint64_t mdatPayloadStart,
                               uint64_t effectiveEnd,
                               bool useSimd,
                               RefContainerModel& outSynthesizedModel,
                               const ScanProgressFn& progressCb,
                               volatile int32_t* cancelFlag) {
    ScanResult res{};
    effectiveEnd = std::min(effectiveEnd, fileSize);
    if (!data || mdatPayloadStart >= effectiveEnd) {
        res.error = "Invalid ProRes scan range";
        return res;
    }

    // Locate first valid ProRes `icpf` frame via AVX2
    uint64_t pos = mdatPayloadStart;
    ProResFrameHeader firstHdr{};
    std::vector<RecoveredSample> frames;
    uint64_t totalFrameBytes = 0;

    const uint64_t totalRange = effectiveEnd - mdatPayloadStart;
    uint64_t lastFrameEnd = mdatPayloadStart;
    bool haveFirst = false;

    while (pos <= effectiveEnd && (effectiveEnd - pos) >= 28) {
        if (isCancelRequested(cancelFlag)) {
            res.cancelled = true;
            return res;
        }

        // Fast jump path: immediately check if a ProRes frame starts right at `pos`!
        ParsedPacket pkt{};
        ProResFrameHeader hdr{};
        if (parseProResPacket(data, effectiveEnd, pos, pkt, &hdr) && pkt.size > 0 && pkt.size <= (effectiveEnd - pos)) {
            if (!haveFirst) {
                firstHdr = hdr;
                haveFirst = true;
            }
            // Reject mismatched dimensions (prevents random `icpf` false positives)
            if (hdr.width == firstHdr.width && hdr.height == firstHdr.height) {
                RecoveredSample s{};
                s.offset = pos;
                s.size = pkt.size;
                s.sampleCount = 1;
                s.isKeyframe = true;
                s.isIdr = true;
                frames.push_back(s);
                totalFrameBytes += pkt.size;
                if (haveFirst && frames.size() > 1 && pos > lastFrameEnd) {
                    res.skippedGarbageBytes += (pos - lastFrameEnd);
                }
                pos += pkt.size;
                lastFrameEnd = pos;
                continue;
            }
        }

        // Gap or non-ProRes bytes (interleaved audio or bad sector): use AVX2 `icpf` scan!
        if ((effectiveEnd - pos) < 8) break;
        uint64_t hit = simdFindFourCC(data, effectiveEnd, pos + 4, makeFourCC('i','c','p','f'), useSimd);
        if (hit == UINT64_MAX || hit < 4) break;
        uint64_t cand = hit - 4;
        if (cand <= pos) {
            if (effectiveEnd - hit <= 4) break;
            pos = hit + 4;
            continue;
        }
        if (parseProResPacket(data, effectiveEnd, cand, pkt, &hdr)) {
            if (!haveFirst || (hdr.width == firstHdr.width && hdr.height == firstHdr.height)) {
                pos = cand;
                continue;
            }
        }
        if (effectiveEnd - hit <= 4) break;
        pos = hit + 4;
    }

    if (frames.empty()) {
        res.error = "No valid Apple ProRes icpf frames detected";
        return res;
    }

    // Infer exact ProRes FourCC from chroma_format + alpha + average bits per pixel
    uint32_t inferredFourcc = makeFourCC('a','p','c','h');
    double avgBytes = static_cast<double>(totalFrameBytes) / static_cast<double>(frames.size());
    double bpp = (avgBytes * 8.0) / (static_cast<double>(firstHdr.width) * static_cast<double>(firstHdr.height));
    if (firstHdr.chromaFormat == 3) {
        inferredFourcc = (bpp > 4.2) ? makeFourCC('a','p','4','x') : makeFourCC('a','p','4','h');
    } else {
        if (bpp > 1.75) inferredFourcc = makeFourCC('a','p','c','h');      // 422 HQ
        else if (bpp > 1.15) inferredFourcc = makeFourCC('a','p','c','n'); // 422
        else if (bpp > 0.72) inferredFourcc = makeFourCC('a','p','c','s'); // 422 LT
        else inferredFourcc = makeFourCC('a','p','c','o');                 // 422 Proxy
    }

    // Map SMPTE RDD 36 frame_rate_code -> exact timescale & frame delta
    uint32_t timescale = 24000;
    uint32_t frameDelta = 1001;
    switch (firstHdr.frameRateCode) {
        case 1: timescale = 24000; frameDelta = 1001; break; // 23.976
        case 2: timescale = 24;    frameDelta = 1;    break; // 24
        case 3: timescale = 25;    frameDelta = 1;    break; // 25
        case 4: timescale = 30000; frameDelta = 1001; break; // 29.97
        case 5: timescale = 30;    frameDelta = 1;    break; // 30
        case 6: timescale = 50;    frameDelta = 1;    break; // 50
        case 7: timescale = 60000; frameDelta = 1001; break; // 59.94
        case 8: timescale = 60;    frameDelta = 1;    break; // 60
        default: timescale = 24000; frameDelta = 1001; break;
    }

    outSynthesizedModel = buildBlindProResModel(firstHdr, inferredFourcc, timescale, frameDelta);

    RecoveredTrack trk{};
    trk.model = outSynthesizedModel.tracks[0];
    for (auto& f : frames) f.duration = frameDelta;
    trk.samples = std::move(frames);
    trk.totalSampleCount = trk.samples.size();
    trk.totalBytes = totalFrameBytes;
    trk.keyframeCount = trk.totalSampleCount;
    trk.totalDurationTicks = trk.totalSampleCount * frameDelta;

    res.tracks.push_back(std::move(trk));
    res.scannedBytes = totalRange;
    res.recoveredPayloadBytes = totalFrameBytes;
    if (progressCb) progressCb(totalRange, totalRange);
    res.ok = true;
    return res;
}

uint32_t probeReferenceAgainstMdat(const uint8_t* data,
                                   uint64_t fileSize,
                                   uint64_t effectiveEnd,
                                   uint64_t mdatPayloadStart,
                                   const RefContainerModel& refModel) {
    effectiveEnd = std::min(effectiveEnd, fileSize);
    if (!data || !refModel.valid || mdatPayloadStart >= effectiveEnd) return 0;

    // Make mutable copy of track models so inline SPS/PPS don't mutate caller
    std::vector<RecoveredTrack> tracks;
    for (const auto& rm : refModel.tracks) {
        RecoveredTrack rt{};
        rt.model = rm;
        tracks.push_back(std::move(rt));
    }

    uint64_t probeEnd = mdatPayloadStart + std::min<uint64_t>(effectiveEnd - mdatPayloadStart, 4ULL * 1024ULL * 1024ULL);
    uint64_t pos = mdatPayloadStart;
    uint32_t matchedPackets = 0;
    uint32_t matchedVideo = 0;

    while (pos < probeEnd && matchedPackets < 16u) {
        int tIdx = -1;
        ParsedPacket p{};
        if (matchAnySelfDelimiting(data, probeEnd, pos, tracks, tIdx, p) && p.size > 0 && p.size <= (probeEnd - pos)) {
            ++matchedPackets;
            if (tracks[tIdx].model.isVideo) ++matchedVideo;
            pos += p.size;
        } else {
            // Allow skipping up to 64 KB at start (e.g. initial PCM or unknown metadata before first video)
            if (matchedPackets == 0 && pos == mdatPayloadStart && (probeEnd - pos) > 1) {
                uint64_t sync = findNextSyncPoint(data, probeEnd, pos + 1, 65536u, tracks, true, true, nullptr);
                if (sync != UINT64_MAX) {
                    pos = sync;
                    continue;
                }
            }
            break;
        }
    }

    // Weight video matches heavily (valid SPS/PPS IDs are extraordinarily specific!)
    return matchedPackets + matchedVideo * 4u;
}

} // namespace dr
