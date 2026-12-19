# deckard-recover

Clean-room, MIT-licensed, zero-dependency C++20/SIMD engine for recovering truncated or corrupted MP4, MOV, and Sony RSV media files.

## Design Goals

- **Zero external runtime dependencies**: pure C++20 core with a strict POD C ABI (`include/deckard_recover.h`) ready for standalone CLI use or Deckard Player's `DECKARD_PLUGIN_CAP_MEDIA_RECOVERY` plugin interface.
- **Zero-copy instant preview**: `dr_build_virtual_moov()` synthesizes a fast-start `moov` header and segment table in RAM so a player can open and scrub a multi-gigabyte broken clip immediately without copying bytes to disk.
- **64-bit memory-mapped I/O + AVX2 SIMD**: maps >4 GB recordings cleanly (`co64` support) and dispatches runtime-checked AVX2 scanning kernels (with automatic scalar fallback) for ProRes `icpf` frames, container markers, bad-sector resync, and FAT32/exFAT zero-filled tails.
- **Native bitstream packet walkers**:
  - H.264 (`avc1`/`avc3`) AVCC NAL + Exp-Golomb slice header + POC-based `ctts`/`elst` B-frame reconstruction.
  - HEVC (`hvc1`/`hev1`, 8-bit and 10-bit Sony XAVC HS) HVCC NAL + slice header + POC-based `ctts`/`elst`.
  - Apple ProRes (`apch`/`apcn`/`apcs`/`apco`/`ap4h`/`ap4x`) with blind zero-reference QuickTime `moov` synthesis.
  - AV1 (`av01`) OBU + LEB128 Temporal Unit walker with exact `stss` keyframes.
  - Audio & multi-track: clean-room ISO/IEC 14496-3 AAC-LC `raw_data_block` exact length parser, PCM (`twos`/`sowt`/`lpcm`/`in24`/`in32`/`fl32`/`fl64`), Opus (RFC 6716 TOC), AC-3, MP3, OBS-style multi-track audio disambiguation, and automatic byte-fingerprinting for camera telemetry tracks (`rtmd`, `gpmd`, `tmcd`).
  - Blind zero-reference recovery for crashed fragmented MP4 (`moof`+`mdat`) recordings, including trimming surviving complete samples inside a truncated final fragment.
- **Auto-sibling reference matcher**: `dr_find_reference()` scans the sibling folder, scores brand/filename/session similarity, and runs a live bitstream verification probe against the broken `mdat` to rank healthy references automatically.

## Build

Supports Linux (GCC/Clang x86-64/ARM64), macOS (Apple Clang ARM64/x86-64), and Windows (MSVC x64).

```bash
# Linux / macOS
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

```powershell
# Windows (MSVC + Ninja)
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

### Verification Tests

```bash
# Cross-platform CI test suite (Linux / macOS, requires ffmpeg & python3)
bash tests/run_ci_tests.sh build
```

```powershell
# Full Windows real-footage test & benchmark suite
powershell -ExecutionPolicy Bypass -File tests/run_recovery_tests.ps1
```

## CLI Quick Reference

```powershell
# Inspect damage and blind-recovery eligibility
deckard-recover.exe probe broken.mp4

# Auto-discover best sibling reference file
deckard-recover.exe find-ref broken.mp4

# Recover using explicit or auto-discovered reference
deckard-recover.exe recover broken.mp4 --ref healthy.mp4 -o repaired.mp4
deckard-recover.exe recover broken.mp4 --auto-ref -o repaired.mp4

# Blind zero-reference recovery (ProRes .mov or fragmented MP4)
deckard-recover.exe recover broken.mov --blind -o repaired.mov

# Verify zero-copy virtual moov in RAM (or stream directly into ffmpeg)
deckard-recover.exe recover broken.mp4 --ref healthy.mp4 --virtual-moov-test
deckard-recover.exe recover broken.mp4 --ref healthy.mp4 --virtual-stream | ffmpeg -i pipe:0 -f null -

# Benchmark recovery speed (5-run median)
deckard-recover.exe recover broken.mp4 --ref healthy.mp4 --bench 5
```

## License

MIT License. See [LICENSE](LICENSE).
