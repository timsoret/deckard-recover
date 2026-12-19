#!/usr/bin/env bash
# Cross-platform CI verification suite for deckard-recover (Linux & macOS).
# Generates deterministic synthetic fixtures inside /tmp, exercises all crash
# modes, verifies pure C11 shared-library ABI + zero-copy virtual moov piping,
# and proves bit-exact ffmpeg framemd5 recovery parity.

set -euo pipefail

BUILD_DIR="${1:-build}"
CLI="${BUILD_DIR}/deckard-recover"
CORRUPT="${BUILD_DIR}/corrupt_gen"
C_ABI="${BUILD_DIR}/c_abi_test"
SEC_TEST="${BUILD_DIR}/test_security"

if [[ ! -x "${CLI}" ]]; then
    echo "ERROR: deckard-recover binary not found at ${CLI}" >&2
    exit 1
fi
if [[ ! -x "${CORRUPT}" ]]; then
    echo "ERROR: corrupt_gen binary not found at ${CORRUPT}" >&2
    exit 1
fi
if [[ ! -x "${C_ABI}" ]]; then
    echo "ERROR: c_abi_test binary not found at ${C_ABI}" >&2
    exit 1
fi
if [[ ! -x "${SEC_TEST}" ]]; then
    echo "ERROR: test_security binary not found at ${SEC_TEST}" >&2
    exit 1
fi
command -v ffmpeg >/dev/null 2>&1 || { echo "ERROR: ffmpeg is required" >&2; exit 1; }
command -v python3 >/dev/null 2>&1 || { echo "ERROR: python3 is required" >&2; exit 1; }

TMP_DIR="$(mktemp -d /tmp/deckard-recover-ci.XXXXXX)"
trap 'rm -rf "${TMP_DIR}"' EXIT

echo "=== deckard-recover CI Verification Suite ==="
echo "Build dir: ${BUILD_DIR}"
echo "Temp dir:  ${TMP_DIR}"
"${CLI}" --help >/dev/null

echo "--- Running negative security regression suite (SEC-392 to SEC-399) ---"
"${SEC_TEST}"

# Helper: strict ffmpeg framemd5 parity check against original source
verify_framemd5() {
    local test_name="$1"
    local orig_path="$2"
    local fixed_path="$3"
    local map_mode="$4"    # single | multi | video_only
    local cmp_mode="$5"    # exact | badsector | nop_pts

    local err_log="${TMP_DIR}/ffmpeg_err.log"
    local orig_md5="${TMP_DIR}/orig.md5"
    local fix_md5="${TMP_DIR}/fix.md5"
    rm -f "${err_log}" "${orig_md5}" "${fix_md5}"

    local -a map_args=()
    if [[ "${map_mode}" == "multi" ]]; then
        map_args=(-map 0:v:0 -map 0:a:0 -map 0:a:1)
    elif [[ "${map_mode}" == "video_only" ]]; then
        map_args=(-map 0:v:0)
    else
        map_args=(-map 0:v:0 -map "0:a:0?")
    fi

    if ! ffmpeg -v error -y -i "${fixed_path}" "${map_args[@]}" -f framemd5 "${fix_md5}" 2>"${err_log}"; then
        echo "[FAIL] ${test_name}: ffmpeg decode failed on repaired file:" >&2
        cat "${err_log}" >&2
        exit 1
    fi

    if [[ "${cmp_mode}" != "badsector" && -s "${err_log}" ]]; then
        echo "[FAIL] ${test_name}: ffmpeg emitted decode errors on repaired file:" >&2
        cat "${err_log}" >&2
        exit 1
    fi

    if ! ffmpeg -v error -y -i "${orig_path}" "${map_args[@]}" -f framemd5 "${orig_md5}"; then
        echo "[FAIL] ${test_name}: ffmpeg decode failed on original fixture" >&2
        exit 1
    fi

    local result
    result="$(python3 - "${orig_md5}" "${fix_md5}" "${cmp_mode}" <<'PY'
import sys

def load(path):
    streams = {}
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            if line.startswith("#") or not line.strip():
                continue
            parts = [x.strip() for x in line.split(",")]
            si = int(parts[0])
            streams.setdefault(si, []).append((int(parts[2]), parts[5]))
    return streams

orig = load(sys.argv[1])
fix = load(sys.argv[2])
mode = sys.argv[3]

if len(fix.get(0, [])) < 10:
    print(f"FAIL|too few decoded video frames: {len(fix.get(0, []))}")
    sys.exit(2)

report = []
ok = True
for si in sorted(fix.keys()):
    fo = orig.get(si, [])
    ff = fix.get(si, [])
    if mode == "badsector":
        orig_hashes = set(h for _, h in fo)
        prefix = 0
        for a, b in zip(fo, ff):
            if a[1] == b[1]:
                prefix += 1
            else:
                break
        matched_any = sum(1 for _, h in ff if h in orig_hashes)
        pct = 100.0 * matched_any / max(1, len(ff))
        report.append(f"s{si}:prefix={prefix},matched={matched_any}/{len(ff)}({pct:.1f}%)")
        if si == 0 and (prefix < 10 or matched_any < int(len(ff) * 0.65) or matched_any <= prefix + 5):
            ok = False
    else:
        n_all = min(len(fo), len(ff))
        pix_prefix = 0
        pts_prefix = 0
        for i in range(n_all):
            if fo[i][1] == ff[i][1]:
                pix_prefix += 1
                if fo[i][0] == ff[i][0]:
                    pts_prefix += 1
            else:
                break
        tol = 4 if si == 0 else 2
        if si > 0:
            req = max(1, n_all - tol)
            if pix_prefix < req:
                ok = False
            report.append(f"s{si}:{pix_prefix}/{n_all}(pts={pts_prefix}/{n_all})")
        else:
            req = max(1, len(ff) - tol)
            if pix_prefix < req:
                ok = False
            if mode == "exact" and pts_prefix < req:
                ok = False
            report.append(f"s{si}:{pix_prefix}/{len(ff)}(pts={pts_prefix}/{len(ff)})")

print(("PASS|" if ok else "FAIL|") + " ".join(report))
sys.exit(0 if ok else 2)
PY
)"
    echo "[PASS] ${test_name} | ${result}"
}

echo "--- Generating deterministic synthetic fixtures in ${TMP_DIR} ---"
SRC_H264="${TMP_DIR}/src_h264_aac.mp4"
SRC_MULTI="${TMP_DIR}/src_h264_multi.mp4"
SRC_HEVC="${TMP_DIR}/src_hevc_aac.mp4"
SRC_PRORES="${TMP_DIR}/src_prores.mov"
SRC_FMP4="${TMP_DIR}/src_fmp4.mp4"

# 1. H.264 (B-frames, GOP=12) + stereo AAC
ffmpeg -v error -y \
    -f lavfi -i "testsrc2=size=640x360:rate=24:duration=4" \
    -f lavfi -i "sine=frequency=440:sample_rate=48000:duration=4" \
    -filter_complex "[1:a]pan=stereo|c0=c0|c1=c0[a0]" \
    -map 0:v:0 -map "[a0]" \
    -c:v libx264 -pix_fmt yuv420p -preset ultrafast -bf 2 -g 12 \
    -c:a aac -b:a 128k \
    "${SRC_H264}"

# 2. Multi-track OBS-style H.264 + 2 independent stereo AAC tracks
ffmpeg -v error -y \
    -f lavfi -i "testsrc2=size=640x360:rate=24:duration=4" \
    -f lavfi -i "sine=frequency=440:sample_rate=48000:duration=4" \
    -f lavfi -i "sine=frequency=660:sample_rate=48000:duration=4" \
    -filter_complex "[1:a]pan=stereo|c0=c0|c1=c0[a0];[2:a]pan=stereo|c0=c0|c1=c0[a1]" \
    -map 0:v:0 -map "[a0]" -map "[a1]" \
    -c:v libx264 -pix_fmt yuv420p -preset ultrafast -bf 2 -g 24 \
    -c:a:0 aac -b:a:0 128k -c:a:1 aac -b:a:1 96k \
    "${SRC_MULTI}"

# 3. HEVC with B-frames + B-pyramid + stereo AAC
ffmpeg -v error -y \
    -f lavfi -i "testsrc2=size=640x360:rate=24:duration=4" \
    -f lavfi -i "sine=frequency=520:sample_rate=48000:duration=4" \
    -filter_complex "[1:a]pan=stereo|c0=c0|c1=c0[a0]" \
    -map 0:v:0 -map "[a0]" \
    -c:v libx265 -pix_fmt yuv420p -preset ultrafast \
    -x265-params "keyint=24:bframes=3:b-pyramid=1:log-level=error" \
    -c:a aac -b:a 128k \
    "${SRC_HEVC}"

# 4. Apple ProRes 422 HQ (.mov, 24000/1001 fps for blind zero-ref PTS parity)
ffmpeg -v error -y \
    -f lavfi -i "testsrc2=size=640x360:rate=24000/1001:duration=3" \
    -c:v prores_ks -profile:v 3 -pix_fmt yuv422p10le -an \
    "${SRC_PRORES}"

# 5. Fragmented MP4 (H.264 + AAC, 4 fragments)
ffmpeg -v error -y \
    -f lavfi -i "testsrc2=size=640x360:rate=24:duration=4" \
    -f lavfi -i "sine=frequency=440:sample_rate=48000:duration=4" \
    -filter_complex "[1:a]pan=stereo|c0=c0|c1=c0[a0]" \
    -map 0:v:0 -map "[a0]" \
    -c:v libx264 -pix_fmt yuv420p -preset ultrafast -g 24 -keyint_min 24 -sc_threshold 0 \
    -c:a aac -b:a 128k \
    -movflags "frag_keyframe+empty_moov+default_base_moof" \
    "${SRC_FMP4}"

echo "--- Running recovery verification suite ---"

# T0: Clean-room ISO 14496-3 AAC-LC self-test
"${CLI}" aac-selftest "${SRC_H264}"
echo "[PASS] T0 AAC-LC ISO 14496-3 self-test"

# T1: Hard EOF truncation (mdat size=0) on H.264 + AAC
"${CORRUPT}" hard-eof-zero "${SRC_H264}" "${TMP_DIR}/t1_broken.mp4" --ratio 0.75 >/dev/null
"${CLI}" recover "${TMP_DIR}/t1_broken.mp4" --ref "${SRC_H264}" -o "${TMP_DIR}/t1_fixed.mp4" >/dev/null
verify_framemd5 "T1 Hard EOF (mdat=0) H.264+AAC" "${SRC_H264}" "${TMP_DIR}/t1_fixed.mp4" single exact

# T2: Hard EOF bad mdat size (0xFFFFFFFF) on multi-track H.264 + 2x AAC
"${CORRUPT}" hard-eof-badsize "${SRC_MULTI}" "${TMP_DIR}/t2_broken.mp4" --ratio 0.78 >/dev/null
"${CLI}" recover "${TMP_DIR}/t2_broken.mp4" --ref "${SRC_MULTI}" -o "${TMP_DIR}/t2_fixed.mp4" >/dev/null
verify_framemd5 "T2 Multi-Track H.264 + 2x AAC" "${SRC_MULTI}" "${TMP_DIR}/t2_fixed.mp4" multi exact

# T3: Zero-filled tail (RSV / FAT32 crash) on HEVC B-frames + AAC
"${CORRUPT}" rsv-zero-tail "${SRC_HEVC}" "${TMP_DIR}/t3_broken.rsv" --ratio 0.78 >/dev/null
"${CLI}" recover "${TMP_DIR}/t3_broken.rsv" --ref "${SRC_HEVC}" -o "${TMP_DIR}/t3_fixed.mp4" >/dev/null
verify_framemd5 "T3 Zero-Tail RSV HEVC B-Frames+AAC" "${SRC_HEVC}" "${TMP_DIR}/t3_fixed.mp4" single exact

# T4: Headerless raw mdat dump (no ftyp, no mdat header)
"${CORRUPT}" headerless-raw "${SRC_H264}" "${TMP_DIR}/t4_raw.rsv" --ratio 0.75 >/dev/null
"${CLI}" recover "${TMP_DIR}/t4_raw.rsv" --ref "${SRC_H264}" -o "${TMP_DIR}/t4_fixed.mp4" >/dev/null
verify_framemd5 "T4 Headerless Raw mdat" "${SRC_H264}" "${TMP_DIR}/t4_fixed.mp4" single exact

# T5: Truncated partial moov at EOF
"${CORRUPT}" partial-moov "${SRC_H264}" "${TMP_DIR}/t5_partial_moov.mp4" >/dev/null
"${CLI}" recover "${TMP_DIR}/t5_partial_moov.mp4" --ref "${SRC_H264}" -o "${TMP_DIR}/t5_fixed.mp4" >/dev/null
verify_framemd5 "T5 Partial Truncated moov" "${SRC_H264}" "${TMP_DIR}/t5_fixed.mp4" single exact

# T6: Mid-stream bad-sector garbage injection + SIMD resync
"${CORRUPT}" bad-sector "${SRC_H264}" "${TMP_DIR}/t6_badsec.mp4" --ratio 0.85 --garbage-kb 8 >/dev/null
"${CLI}" recover "${TMP_DIR}/t6_badsec.mp4" --ref "${SRC_H264}" -o "${TMP_DIR}/t6_fixed.mp4" >/dev/null
verify_framemd5 "T6 Bad-Sector Garbage Resync" "${SRC_H264}" "${TMP_DIR}/t6_fixed.mp4" single badsector

# T7: Blind zero-reference Apple ProRes MOV
"${CORRUPT}" hard-eof-zero "${SRC_PRORES}" "${TMP_DIR}/t7_prores_broken.mov" --ratio 0.75 >/dev/null
PROBE_OUT="$("${CLI}" probe "${TMP_DIR}/t7_prores_broken.mov")"
if [[ "${PROBE_OUT}" != *"Blind recovery:   yes"* ]]; then
    echo "[FAIL] T7 probe did not detect blind ProRes recovery" >&2
    echo "${PROBE_OUT}" >&2
    exit 1
fi
"${CLI}" recover "${TMP_DIR}/t7_prores_broken.mov" --blind -o "${TMP_DIR}/t7_fixed.mov" >/dev/null
verify_framemd5 "T7 Blind Zero-Ref Apple ProRes MOV" "${SRC_PRORES}" "${TMP_DIR}/t7_fixed.mov" video_only exact

# T8: Blind zero-reference Fragmented MP4 incomplete final fragment
"${CORRUPT}" fmp4-trunc "${SRC_FMP4}" "${TMP_DIR}/t8_fmp4_broken.mp4" --ratio 0.70 >/dev/null
"${CLI}" recover "${TMP_DIR}/t8_fmp4_broken.mp4" --blind -o "${TMP_DIR}/t8_fixed.mp4" >/dev/null
verify_framemd5 "T8 Blind Zero-Ref Fragmented MP4" "${SRC_FMP4}" "${TMP_DIR}/t8_fixed.mp4" single exact

# T9: Auto-sibling reference matcher
AUTO_DIR="${TMP_DIR}/auto_ref"
mkdir -p "${AUTO_DIR}"
cp "${SRC_H264}"  "${AUTO_DIR}/distractor_h264.mp4"
cp "${SRC_MULTI}" "${AUTO_DIR}/distractor_multi.mp4"
cp "${SRC_HEVC}"  "${AUTO_DIR}/CLIP_0041.mp4"
"${CORRUPT}" rsv-zero-tail "${SRC_HEVC}" "${AUTO_DIR}/CLIP_0042.rsv" --ratio 0.75 >/dev/null
"${CLI}" find-ref "${AUTO_DIR}/CLIP_0042.rsv" >/dev/null
AUTO_OUT="$("${CLI}" recover "${AUTO_DIR}/CLIP_0042.rsv" --auto-ref -o "${TMP_DIR}/t9_fixed.mp4")"
if [[ "${AUTO_OUT}" != *"CLIP_0041.mp4"* ]]; then
    echo "[FAIL] T9 auto-ref did not select CLIP_0041.mp4" >&2
    echo "${AUTO_OUT}" >&2
    exit 1
fi
verify_framemd5 "T9 Auto-Sibling Reference Matcher" "${SRC_HEVC}" "${TMP_DIR}/t9_fixed.mp4" single exact

# T10: Pure C11 Shared Library ABI + Virtual In-Memory moov zero-copy stream parity
"${C_ABI}"
"${C_ABI}" "${TMP_DIR}/t3_broken.rsv" "${SRC_HEVC}"
"${C_ABI}" "${TMP_DIR}/t7_prores_broken.mov"
VMOOV_OUT="$("${CLI}" recover "${TMP_DIR}/t3_broken.rsv" --ref "${SRC_HEVC}" --virtual-moov-test)"
if [[ "${VMOOV_OUT}" != *"Virtual MOOV read verification: PASS"* ]]; then
    echo "[FAIL] T10 virtual moov test failed" >&2
    exit 1
fi
"${CLI}" recover "${TMP_DIR}/t3_broken.rsv" --ref "${SRC_HEVC}" --virtual-stream \
    | ffmpeg -v error -y -i pipe:0 -map 0:v:0 -map 0:a:0 -f framemd5 "${TMP_DIR}/t10_virtual.md5"
ffmpeg -v error -y -i "${TMP_DIR}/t3_fixed.mp4" -map 0:v:0 -map 0:a:0 -f framemd5 "${TMP_DIR}/t10_disk.md5"
python3 - "${TMP_DIR}/t10_virtual.md5" "${TMP_DIR}/t10_disk.md5" <<'PY'
import hashlib, sys
h1 = hashlib.sha256(open(sys.argv[1], "rb").read()).hexdigest()
h2 = hashlib.sha256(open(sys.argv[2], "rb").read()).hexdigest()
if h1 != h2:
    print(f"Virtual stream framemd5 SHA256 mismatch: {h1} != {h2}", file=sys.stderr)
    sys.exit(1)
print(f"[PASS] T10 C ABI + Virtual MOOV Zero-Copy Pipe | SHA256={h1[:16]}... identical to disk")
PY

# T11: Scalar fallback + forced 64-bit co64 parity
"${CLI}" recover "${TMP_DIR}/t3_broken.rsv" --ref "${SRC_HEVC}" --scalar --co64 -o "${TMP_DIR}/t11_scalar_co64.mp4" >/dev/null
verify_framemd5 "T11 Scalar Fallback + Forced co64" "${SRC_HEVC}" "${TMP_DIR}/t11_scalar_co64.mp4" single exact

echo "=== ALL SECURITY + 12 CI RECOVERY TESTS PASSED ==="
