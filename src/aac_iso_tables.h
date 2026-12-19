#pragma once
// Normative ISO/IEC 14496-3 (MPEG-4 Audio AAC) Annex 4.A Huffman codebook
// constants and Table 4.B.1 scalefactor band offset tables.
// Verified Kraft-complete (sum 2^-L == 1.0) and prefix-free.

#include <cstdint>

namespace dr::aac_iso {

struct HuffEntry {
    uint32_t code;
    uint8_t bits;
    uint8_t signBits;
    uint8_t escCount;
};

inline constexpr HuffEntry kHuff_sf[121] = {
    {0x3ffe8u, 18u, 0u, 0u},    {0x3ffe6u, 18u, 0u, 0u},    {0x3ffe7u, 18u, 0u, 0u},    {0x3ffe5u, 18u, 0u, 0u},    {0x7fff5u, 19u, 0u, 0u},    {0x7fff1u, 19u, 0u, 0u},
    {0x7ffedu, 19u, 0u, 0u},    {0x7fff6u, 19u, 0u, 0u},    {0x7ffeeu, 19u, 0u, 0u},    {0x7ffefu, 19u, 0u, 0u},    {0x7fff0u, 19u, 0u, 0u},    {0x7fffcu, 19u, 0u, 0u},
    {0x7fffdu, 19u, 0u, 0u},    {0x7ffffu, 19u, 0u, 0u},    {0x7fffeu, 19u, 0u, 0u},    {0x7fff7u, 19u, 0u, 0u},    {0x7fff8u, 19u, 0u, 0u},    {0x7fffbu, 19u, 0u, 0u},
    {0x7fff9u, 19u, 0u, 0u},    {0x3ffe4u, 18u, 0u, 0u},    {0x7fffau, 19u, 0u, 0u},    {0x3ffe3u, 18u, 0u, 0u},    {0x1ffefu, 17u, 0u, 0u},    {0x1fff0u, 17u, 0u, 0u},
    {0xfff5u, 16u, 0u, 0u},    {0x1ffeeu, 17u, 0u, 0u},    {0xfff2u, 16u, 0u, 0u},    {0xfff3u, 16u, 0u, 0u},    {0xfff4u, 16u, 0u, 0u},    {0xfff1u, 16u, 0u, 0u},
    {0x7ff6u, 15u, 0u, 0u},    {0x7ff7u, 15u, 0u, 0u},    {0x3ff9u, 14u, 0u, 0u},    {0x3ff5u, 14u, 0u, 0u},    {0x3ff7u, 14u, 0u, 0u},    {0x3ff3u, 14u, 0u, 0u},
    {0x3ff6u, 14u, 0u, 0u},    {0x3ff2u, 14u, 0u, 0u},    {0x1ff7u, 13u, 0u, 0u},    {0x1ff5u, 13u, 0u, 0u},    {0xff9u, 12u, 0u, 0u},    {0xff7u, 12u, 0u, 0u},
    {0xff6u, 12u, 0u, 0u},    {0x7f9u, 11u, 0u, 0u},    {0xff4u, 12u, 0u, 0u},    {0x7f8u, 11u, 0u, 0u},    {0x3f9u, 10u, 0u, 0u},    {0x3f7u, 10u, 0u, 0u},
    {0x3f5u, 10u, 0u, 0u},    {0x1f8u, 9u, 0u, 0u},    {0x1f7u, 9u, 0u, 0u},    {0xfau, 8u, 0u, 0u},    {0xf8u, 8u, 0u, 0u},    {0xf6u, 8u, 0u, 0u},
    {0x79u, 7u, 0u, 0u},    {0x3au, 6u, 0u, 0u},    {0x38u, 6u, 0u, 0u},    {0x1au, 5u, 0u, 0u},    {0xbu, 4u, 0u, 0u},    {0x4u, 3u, 0u, 0u},
    {0x0u, 1u, 0u, 0u},    {0xau, 4u, 0u, 0u},    {0xcu, 4u, 0u, 0u},    {0x1bu, 5u, 0u, 0u},    {0x39u, 6u, 0u, 0u},    {0x3bu, 6u, 0u, 0u},
    {0x78u, 7u, 0u, 0u},    {0x7au, 7u, 0u, 0u},    {0xf7u, 8u, 0u, 0u},    {0xf9u, 8u, 0u, 0u},    {0x1f6u, 9u, 0u, 0u},    {0x1f9u, 9u, 0u, 0u},
    {0x3f4u, 10u, 0u, 0u},    {0x3f6u, 10u, 0u, 0u},    {0x3f8u, 10u, 0u, 0u},    {0x7f5u, 11u, 0u, 0u},    {0x7f4u, 11u, 0u, 0u},    {0x7f6u, 11u, 0u, 0u},
    {0x7f7u, 11u, 0u, 0u},    {0xff5u, 12u, 0u, 0u},    {0xff8u, 12u, 0u, 0u},    {0x1ff4u, 13u, 0u, 0u},    {0x1ff6u, 13u, 0u, 0u},    {0x1ff8u, 13u, 0u, 0u},
    {0x3ff8u, 14u, 0u, 0u},    {0x3ff4u, 14u, 0u, 0u},    {0xfff0u, 16u, 0u, 0u},    {0x7ff4u, 15u, 0u, 0u},    {0xfff6u, 16u, 0u, 0u},    {0x7ff5u, 15u, 0u, 0u},
    {0x3ffe2u, 18u, 0u, 0u},    {0x7ffd9u, 19u, 0u, 0u},    {0x7ffdau, 19u, 0u, 0u},    {0x7ffdbu, 19u, 0u, 0u},    {0x7ffdcu, 19u, 0u, 0u},    {0x7ffddu, 19u, 0u, 0u},
    {0x7ffdeu, 19u, 0u, 0u},    {0x7ffd8u, 19u, 0u, 0u},    {0x7ffd2u, 19u, 0u, 0u},    {0x7ffd3u, 19u, 0u, 0u},    {0x7ffd4u, 19u, 0u, 0u},    {0x7ffd5u, 19u, 0u, 0u},
    {0x7ffd6u, 19u, 0u, 0u},    {0x7fff2u, 19u, 0u, 0u},    {0x7ffdfu, 19u, 0u, 0u},    {0x7ffe7u, 19u, 0u, 0u},    {0x7ffe8u, 19u, 0u, 0u},    {0x7ffe9u, 19u, 0u, 0u},
    {0x7ffeau, 19u, 0u, 0u},    {0x7ffebu, 19u, 0u, 0u},    {0x7ffe6u, 19u, 0u, 0u},    {0x7ffe0u, 19u, 0u, 0u},    {0x7ffe1u, 19u, 0u, 0u},    {0x7ffe2u, 19u, 0u, 0u},
    {0x7ffe3u, 19u, 0u, 0u},    {0x7ffe4u, 19u, 0u, 0u},    {0x7ffe5u, 19u, 0u, 0u},    {0x7ffd7u, 19u, 0u, 0u},    {0x7ffecu, 19u, 0u, 0u},    {0x7fff4u, 19u, 0u, 0u},
    {0x7fff3u, 19u, 0u, 0u},
};

inline constexpr HuffEntry kHuff_cb1[81] = {
    {0x7f8u, 11u, 0u, 0u},    {0x1f1u, 9u, 0u, 0u},    {0x7fdu, 11u, 0u, 0u},    {0x3f5u, 10u, 0u, 0u},    {0x68u, 7u, 0u, 0u},    {0x3f0u, 10u, 0u, 0u},
    {0x7f7u, 11u, 0u, 0u},    {0x1ecu, 9u, 0u, 0u},    {0x7f5u, 11u, 0u, 0u},    {0x3f1u, 10u, 0u, 0u},    {0x72u, 7u, 0u, 0u},    {0x3f4u, 10u, 0u, 0u},
    {0x74u, 7u, 0u, 0u},    {0x11u, 5u, 0u, 0u},    {0x76u, 7u, 0u, 0u},    {0x1ebu, 9u, 0u, 0u},    {0x6cu, 7u, 0u, 0u},    {0x3f6u, 10u, 0u, 0u},
    {0x7fcu, 11u, 0u, 0u},    {0x1e1u, 9u, 0u, 0u},    {0x7f1u, 11u, 0u, 0u},    {0x1f0u, 9u, 0u, 0u},    {0x61u, 7u, 0u, 0u},    {0x1f6u, 9u, 0u, 0u},
    {0x7f2u, 11u, 0u, 0u},    {0x1eau, 9u, 0u, 0u},    {0x7fbu, 11u, 0u, 0u},    {0x1f2u, 9u, 0u, 0u},    {0x69u, 7u, 0u, 0u},    {0x1edu, 9u, 0u, 0u},
    {0x77u, 7u, 0u, 0u},    {0x17u, 5u, 0u, 0u},    {0x6fu, 7u, 0u, 0u},    {0x1e6u, 9u, 0u, 0u},    {0x64u, 7u, 0u, 0u},    {0x1e5u, 9u, 0u, 0u},
    {0x67u, 7u, 0u, 0u},    {0x15u, 5u, 0u, 0u},    {0x62u, 7u, 0u, 0u},    {0x12u, 5u, 0u, 0u},    {0x0u, 1u, 0u, 0u},    {0x14u, 5u, 0u, 0u},
    {0x65u, 7u, 0u, 0u},    {0x16u, 5u, 0u, 0u},    {0x6du, 7u, 0u, 0u},    {0x1e9u, 9u, 0u, 0u},    {0x63u, 7u, 0u, 0u},    {0x1e4u, 9u, 0u, 0u},
    {0x6bu, 7u, 0u, 0u},    {0x13u, 5u, 0u, 0u},    {0x71u, 7u, 0u, 0u},    {0x1e3u, 9u, 0u, 0u},    {0x70u, 7u, 0u, 0u},    {0x1f3u, 9u, 0u, 0u},
    {0x7feu, 11u, 0u, 0u},    {0x1e7u, 9u, 0u, 0u},    {0x7f3u, 11u, 0u, 0u},    {0x1efu, 9u, 0u, 0u},    {0x60u, 7u, 0u, 0u},    {0x1eeu, 9u, 0u, 0u},
    {0x7f0u, 11u, 0u, 0u},    {0x1e2u, 9u, 0u, 0u},    {0x7fau, 11u, 0u, 0u},    {0x3f3u, 10u, 0u, 0u},    {0x6au, 7u, 0u, 0u},    {0x1e8u, 9u, 0u, 0u},
    {0x75u, 7u, 0u, 0u},    {0x10u, 5u, 0u, 0u},    {0x73u, 7u, 0u, 0u},    {0x1f4u, 9u, 0u, 0u},    {0x6eu, 7u, 0u, 0u},    {0x3f7u, 10u, 0u, 0u},
    {0x7f6u, 11u, 0u, 0u},    {0x1e0u, 9u, 0u, 0u},    {0x7f9u, 11u, 0u, 0u},    {0x3f2u, 10u, 0u, 0u},    {0x66u, 7u, 0u, 0u},    {0x1f5u, 9u, 0u, 0u},
    {0x7ffu, 11u, 0u, 0u},    {0x1f7u, 9u, 0u, 0u},    {0x7f4u, 11u, 0u, 0u},
};

inline constexpr HuffEntry kHuff_cb2[81] = {
    {0x1f3u, 9u, 0u, 0u},    {0x6fu, 7u, 0u, 0u},    {0x1fdu, 9u, 0u, 0u},    {0xebu, 8u, 0u, 0u},    {0x23u, 6u, 0u, 0u},    {0xeau, 8u, 0u, 0u},
    {0x1f7u, 9u, 0u, 0u},    {0xe8u, 8u, 0u, 0u},    {0x1fau, 9u, 0u, 0u},    {0xf2u, 8u, 0u, 0u},    {0x2du, 6u, 0u, 0u},    {0x70u, 7u, 0u, 0u},
    {0x20u, 6u, 0u, 0u},    {0x6u, 5u, 0u, 0u},    {0x2bu, 6u, 0u, 0u},    {0x6eu, 7u, 0u, 0u},    {0x28u, 6u, 0u, 0u},    {0xe9u, 8u, 0u, 0u},
    {0x1f9u, 9u, 0u, 0u},    {0x66u, 7u, 0u, 0u},    {0xf8u, 8u, 0u, 0u},    {0xe7u, 8u, 0u, 0u},    {0x1bu, 6u, 0u, 0u},    {0xf1u, 8u, 0u, 0u},
    {0x1f4u, 9u, 0u, 0u},    {0x6bu, 7u, 0u, 0u},    {0x1f5u, 9u, 0u, 0u},    {0xecu, 8u, 0u, 0u},    {0x2au, 6u, 0u, 0u},    {0x6cu, 7u, 0u, 0u},
    {0x2cu, 6u, 0u, 0u},    {0xau, 5u, 0u, 0u},    {0x27u, 6u, 0u, 0u},    {0x67u, 7u, 0u, 0u},    {0x1au, 6u, 0u, 0u},    {0xf5u, 8u, 0u, 0u},
    {0x24u, 6u, 0u, 0u},    {0x8u, 5u, 0u, 0u},    {0x1fu, 6u, 0u, 0u},    {0x9u, 5u, 0u, 0u},    {0x0u, 3u, 0u, 0u},    {0x7u, 5u, 0u, 0u},
    {0x1du, 6u, 0u, 0u},    {0xbu, 5u, 0u, 0u},    {0x30u, 6u, 0u, 0u},    {0xefu, 8u, 0u, 0u},    {0x1cu, 6u, 0u, 0u},    {0x64u, 7u, 0u, 0u},
    {0x1eu, 6u, 0u, 0u},    {0xcu, 5u, 0u, 0u},    {0x29u, 6u, 0u, 0u},    {0xf3u, 8u, 0u, 0u},    {0x2fu, 6u, 0u, 0u},    {0xf0u, 8u, 0u, 0u},
    {0x1fcu, 9u, 0u, 0u},    {0x71u, 7u, 0u, 0u},    {0x1f2u, 9u, 0u, 0u},    {0xf4u, 8u, 0u, 0u},    {0x21u, 6u, 0u, 0u},    {0xe6u, 8u, 0u, 0u},
    {0xf7u, 8u, 0u, 0u},    {0x68u, 7u, 0u, 0u},    {0x1f8u, 9u, 0u, 0u},    {0xeeu, 8u, 0u, 0u},    {0x22u, 6u, 0u, 0u},    {0x65u, 7u, 0u, 0u},
    {0x31u, 6u, 0u, 0u},    {0x2u, 4u, 0u, 0u},    {0x26u, 6u, 0u, 0u},    {0xedu, 8u, 0u, 0u},    {0x25u, 6u, 0u, 0u},    {0x6au, 7u, 0u, 0u},
    {0x1fbu, 9u, 0u, 0u},    {0x72u, 7u, 0u, 0u},    {0x1feu, 9u, 0u, 0u},    {0x69u, 7u, 0u, 0u},    {0x2eu, 6u, 0u, 0u},    {0xf6u, 8u, 0u, 0u},
    {0x1ffu, 9u, 0u, 0u},    {0x6du, 7u, 0u, 0u},    {0x1f6u, 9u, 0u, 0u},
};

inline constexpr HuffEntry kHuff_cb3[81] = {
    {0x0u, 1u, 0u, 0u},    {0x9u, 4u, 1u, 0u},    {0xefu, 8u, 1u, 0u},    {0xbu, 4u, 1u, 0u},    {0x19u, 5u, 2u, 0u},    {0xf0u, 8u, 2u, 0u},
    {0x1ebu, 9u, 1u, 0u},    {0x1e6u, 9u, 2u, 0u},    {0x3f2u, 10u, 2u, 0u},    {0xau, 4u, 1u, 0u},    {0x35u, 6u, 2u, 0u},    {0x1efu, 9u, 2u, 0u},
    {0x34u, 6u, 2u, 0u},    {0x37u, 6u, 3u, 0u},    {0x1e9u, 9u, 3u, 0u},    {0x1edu, 9u, 2u, 0u},    {0x1e7u, 9u, 3u, 0u},    {0x3f3u, 10u, 3u, 0u},
    {0x1eeu, 9u, 1u, 0u},    {0x3edu, 10u, 2u, 0u},    {0x1ffau, 13u, 2u, 0u},    {0x1ecu, 9u, 2u, 0u},    {0x1f2u, 9u, 3u, 0u},    {0x7f9u, 11u, 3u, 0u},
    {0x7f8u, 11u, 2u, 0u},    {0x3f8u, 10u, 3u, 0u},    {0xff8u, 12u, 3u, 0u},    {0x8u, 4u, 1u, 0u},    {0x38u, 6u, 2u, 0u},    {0x3f6u, 10u, 2u, 0u},
    {0x36u, 6u, 2u, 0u},    {0x75u, 7u, 3u, 0u},    {0x3f1u, 10u, 3u, 0u},    {0x3ebu, 10u, 2u, 0u},    {0x3ecu, 10u, 3u, 0u},    {0xff4u, 12u, 3u, 0u},
    {0x18u, 5u, 2u, 0u},    {0x76u, 7u, 3u, 0u},    {0x7f4u, 11u, 3u, 0u},    {0x39u, 6u, 3u, 0u},    {0x74u, 7u, 4u, 0u},    {0x3efu, 10u, 4u, 0u},
    {0x1f3u, 9u, 3u, 0u},    {0x1f4u, 9u, 4u, 0u},    {0x7f6u, 11u, 4u, 0u},    {0x1e8u, 9u, 2u, 0u},    {0x3eau, 10u, 3u, 0u},    {0x1ffcu, 13u, 3u, 0u},
    {0xf2u, 8u, 3u, 0u},    {0x1f1u, 9u, 4u, 0u},    {0xffbu, 12u, 4u, 0u},    {0x3f5u, 10u, 3u, 0u},    {0x7f3u, 11u, 4u, 0u},    {0xffcu, 12u, 4u, 0u},
    {0xeeu, 8u, 1u, 0u},    {0x3f7u, 10u, 2u, 0u},    {0x7ffeu, 15u, 2u, 0u},    {0x1f0u, 9u, 2u, 0u},    {0x7f5u, 11u, 3u, 0u},    {0x7ffdu, 15u, 3u, 0u},
    {0x1ffbu, 13u, 2u, 0u},    {0x3ffau, 14u, 3u, 0u},    {0xffffu, 16u, 3u, 0u},    {0xf1u, 8u, 2u, 0u},    {0x3f0u, 10u, 3u, 0u},    {0x3ffcu, 14u, 3u, 0u},
    {0x1eau, 9u, 3u, 0u},    {0x3eeu, 10u, 4u, 0u},    {0x3ffbu, 14u, 4u, 0u},    {0xff6u, 12u, 3u, 0u},    {0xffau, 12u, 4u, 0u},    {0x7ffcu, 15u, 4u, 0u},
    {0x7f2u, 11u, 2u, 0u},    {0xff5u, 12u, 3u, 0u},    {0xfffeu, 16u, 3u, 0u},    {0x3f4u, 10u, 3u, 0u},    {0x7f7u, 11u, 4u, 0u},    {0x7ffbu, 15u, 4u, 0u},
    {0xff7u, 12u, 3u, 0u},    {0xff9u, 12u, 4u, 0u},    {0x7ffau, 15u, 4u, 0u},
};

inline constexpr HuffEntry kHuff_cb4[81] = {
    {0x7u, 4u, 0u, 0u},    {0x16u, 5u, 1u, 0u},    {0xf6u, 8u, 1u, 0u},    {0x18u, 5u, 1u, 0u},    {0x8u, 4u, 2u, 0u},    {0xefu, 8u, 2u, 0u},
    {0x1efu, 9u, 1u, 0u},    {0xf3u, 8u, 2u, 0u},    {0x7f8u, 11u, 2u, 0u},    {0x19u, 5u, 1u, 0u},    {0x17u, 5u, 2u, 0u},    {0xedu, 8u, 2u, 0u},
    {0x15u, 5u, 2u, 0u},    {0x1u, 4u, 3u, 0u},    {0xe2u, 8u, 3u, 0u},    {0xf0u, 8u, 2u, 0u},    {0x70u, 7u, 3u, 0u},    {0x3f0u, 10u, 3u, 0u},
    {0x1eeu, 9u, 1u, 0u},    {0xf1u, 8u, 2u, 0u},    {0x7fau, 11u, 2u, 0u},    {0xeeu, 8u, 2u, 0u},    {0xe4u, 8u, 3u, 0u},    {0x3f2u, 10u, 3u, 0u},
    {0x7f6u, 11u, 2u, 0u},    {0x3efu, 10u, 3u, 0u},    {0x7fdu, 11u, 3u, 0u},    {0x5u, 4u, 1u, 0u},    {0x14u, 5u, 2u, 0u},    {0xf2u, 8u, 2u, 0u},
    {0x9u, 4u, 2u, 0u},    {0x4u, 4u, 3u, 0u},    {0xe5u, 8u, 3u, 0u},    {0xf4u, 8u, 2u, 0u},    {0xe8u, 8u, 3u, 0u},    {0x3f4u, 10u, 3u, 0u},
    {0x6u, 4u, 2u, 0u},    {0x2u, 4u, 3u, 0u},    {0xe7u, 8u, 3u, 0u},    {0x3u, 4u, 3u, 0u},    {0x0u, 4u, 4u, 0u},    {0x6bu, 7u, 4u, 0u},
    {0xe3u, 8u, 3u, 0u},    {0x69u, 7u, 4u, 0u},    {0x1f3u, 9u, 4u, 0u},    {0xebu, 8u, 2u, 0u},    {0xe6u, 8u, 3u, 0u},    {0x3f6u, 10u, 3u, 0u},
    {0x6eu, 7u, 3u, 0u},    {0x6au, 7u, 4u, 0u},    {0x1f4u, 9u, 4u, 0u},    {0x3ecu, 10u, 3u, 0u},    {0x1f0u, 9u, 4u, 0u},    {0x3f9u, 10u, 4u, 0u},
    {0xf5u, 8u, 1u, 0u},    {0xecu, 8u, 2u, 0u},    {0x7fbu, 11u, 2u, 0u},    {0xeau, 8u, 2u, 0u},    {0x6fu, 7u, 3u, 0u},    {0x3f7u, 10u, 3u, 0u},
    {0x7f9u, 11u, 2u, 0u},    {0x3f3u, 10u, 3u, 0u},    {0xfffu, 12u, 3u, 0u},    {0xe9u, 8u, 2u, 0u},    {0x6du, 7u, 3u, 0u},    {0x3f8u, 10u, 3u, 0u},
    {0x6cu, 7u, 3u, 0u},    {0x68u, 7u, 4u, 0u},    {0x1f5u, 9u, 4u, 0u},    {0x3eeu, 10u, 3u, 0u},    {0x1f2u, 9u, 4u, 0u},    {0x7f4u, 11u, 4u, 0u},
    {0x7f7u, 11u, 2u, 0u},    {0x3f1u, 10u, 3u, 0u},    {0xffeu, 12u, 3u, 0u},    {0x3edu, 10u, 3u, 0u},    {0x1f1u, 9u, 4u, 0u},    {0x7f5u, 11u, 4u, 0u},
    {0x7feu, 11u, 3u, 0u},    {0x3f5u, 10u, 4u, 0u},    {0x7fcu, 11u, 4u, 0u},
};

inline constexpr HuffEntry kHuff_cb5[81] = {
    {0x1fffu, 13u, 0u, 0u},    {0xff7u, 12u, 0u, 0u},    {0x7f4u, 11u, 0u, 0u},    {0x7e8u, 11u, 0u, 0u},    {0x3f1u, 10u, 0u, 0u},    {0x7eeu, 11u, 0u, 0u},
    {0x7f9u, 11u, 0u, 0u},    {0xff8u, 12u, 0u, 0u},    {0x1ffdu, 13u, 0u, 0u},    {0xffdu, 12u, 0u, 0u},    {0x7f1u, 11u, 0u, 0u},    {0x3e8u, 10u, 0u, 0u},
    {0x1e8u, 9u, 0u, 0u},    {0xf0u, 8u, 0u, 0u},    {0x1ecu, 9u, 0u, 0u},    {0x3eeu, 10u, 0u, 0u},    {0x7f2u, 11u, 0u, 0u},    {0xffau, 12u, 0u, 0u},
    {0xff4u, 12u, 0u, 0u},    {0x3efu, 10u, 0u, 0u},    {0x1f2u, 9u, 0u, 0u},    {0xe8u, 8u, 0u, 0u},    {0x70u, 7u, 0u, 0u},    {0xecu, 8u, 0u, 0u},
    {0x1f0u, 9u, 0u, 0u},    {0x3eau, 10u, 0u, 0u},    {0x7f3u, 11u, 0u, 0u},    {0x7ebu, 11u, 0u, 0u},    {0x1ebu, 9u, 0u, 0u},    {0xeau, 8u, 0u, 0u},
    {0x1au, 5u, 0u, 0u},    {0x8u, 4u, 0u, 0u},    {0x19u, 5u, 0u, 0u},    {0xeeu, 8u, 0u, 0u},    {0x1efu, 9u, 0u, 0u},    {0x7edu, 11u, 0u, 0u},
    {0x3f0u, 10u, 0u, 0u},    {0xf2u, 8u, 0u, 0u},    {0x73u, 7u, 0u, 0u},    {0xbu, 4u, 0u, 0u},    {0x0u, 1u, 0u, 0u},    {0xau, 4u, 0u, 0u},
    {0x71u, 7u, 0u, 0u},    {0xf3u, 8u, 0u, 0u},    {0x7e9u, 11u, 0u, 0u},    {0x7efu, 11u, 0u, 0u},    {0x1eeu, 9u, 0u, 0u},    {0xefu, 8u, 0u, 0u},
    {0x18u, 5u, 0u, 0u},    {0x9u, 4u, 0u, 0u},    {0x1bu, 5u, 0u, 0u},    {0xebu, 8u, 0u, 0u},    {0x1e9u, 9u, 0u, 0u},    {0x7ecu, 11u, 0u, 0u},
    {0x7f6u, 11u, 0u, 0u},    {0x3ebu, 10u, 0u, 0u},    {0x1f3u, 9u, 0u, 0u},    {0xedu, 8u, 0u, 0u},    {0x72u, 7u, 0u, 0u},    {0xe9u, 8u, 0u, 0u},
    {0x1f1u, 9u, 0u, 0u},    {0x3edu, 10u, 0u, 0u},    {0x7f7u, 11u, 0u, 0u},    {0xff6u, 12u, 0u, 0u},    {0x7f0u, 11u, 0u, 0u},    {0x3e9u, 10u, 0u, 0u},
    {0x1edu, 9u, 0u, 0u},    {0xf1u, 8u, 0u, 0u},    {0x1eau, 9u, 0u, 0u},    {0x3ecu, 10u, 0u, 0u},    {0x7f8u, 11u, 0u, 0u},    {0xff9u, 12u, 0u, 0u},
    {0x1ffcu, 13u, 0u, 0u},    {0xffcu, 12u, 0u, 0u},    {0xff5u, 12u, 0u, 0u},    {0x7eau, 11u, 0u, 0u},    {0x3f3u, 10u, 0u, 0u},    {0x3f2u, 10u, 0u, 0u},
    {0x7f5u, 11u, 0u, 0u},    {0xffbu, 12u, 0u, 0u},    {0x1ffeu, 13u, 0u, 0u},
};

inline constexpr HuffEntry kHuff_cb6[81] = {
    {0x7feu, 11u, 0u, 0u},    {0x3fdu, 10u, 0u, 0u},    {0x1f1u, 9u, 0u, 0u},    {0x1ebu, 9u, 0u, 0u},    {0x1f4u, 9u, 0u, 0u},    {0x1eau, 9u, 0u, 0u},
    {0x1f0u, 9u, 0u, 0u},    {0x3fcu, 10u, 0u, 0u},    {0x7fdu, 11u, 0u, 0u},    {0x3f6u, 10u, 0u, 0u},    {0x1e5u, 9u, 0u, 0u},    {0xeau, 8u, 0u, 0u},
    {0x6cu, 7u, 0u, 0u},    {0x71u, 7u, 0u, 0u},    {0x68u, 7u, 0u, 0u},    {0xf0u, 8u, 0u, 0u},    {0x1e6u, 9u, 0u, 0u},    {0x3f7u, 10u, 0u, 0u},
    {0x1f3u, 9u, 0u, 0u},    {0xefu, 8u, 0u, 0u},    {0x32u, 6u, 0u, 0u},    {0x27u, 6u, 0u, 0u},    {0x28u, 6u, 0u, 0u},    {0x26u, 6u, 0u, 0u},
    {0x31u, 6u, 0u, 0u},    {0xebu, 8u, 0u, 0u},    {0x1f7u, 9u, 0u, 0u},    {0x1e8u, 9u, 0u, 0u},    {0x6fu, 7u, 0u, 0u},    {0x2eu, 6u, 0u, 0u},
    {0x8u, 4u, 0u, 0u},    {0x4u, 4u, 0u, 0u},    {0x6u, 4u, 0u, 0u},    {0x29u, 6u, 0u, 0u},    {0x6bu, 7u, 0u, 0u},    {0x1eeu, 9u, 0u, 0u},
    {0x1efu, 9u, 0u, 0u},    {0x72u, 7u, 0u, 0u},    {0x2du, 6u, 0u, 0u},    {0x2u, 4u, 0u, 0u},    {0x0u, 4u, 0u, 0u},    {0x3u, 4u, 0u, 0u},
    {0x2fu, 6u, 0u, 0u},    {0x73u, 7u, 0u, 0u},    {0x1fau, 9u, 0u, 0u},    {0x1e7u, 9u, 0u, 0u},    {0x6eu, 7u, 0u, 0u},    {0x2bu, 6u, 0u, 0u},
    {0x7u, 4u, 0u, 0u},    {0x1u, 4u, 0u, 0u},    {0x5u, 4u, 0u, 0u},    {0x2cu, 6u, 0u, 0u},    {0x6du, 7u, 0u, 0u},    {0x1ecu, 9u, 0u, 0u},
    {0x1f9u, 9u, 0u, 0u},    {0xeeu, 8u, 0u, 0u},    {0x30u, 6u, 0u, 0u},    {0x24u, 6u, 0u, 0u},    {0x2au, 6u, 0u, 0u},    {0x25u, 6u, 0u, 0u},
    {0x33u, 6u, 0u, 0u},    {0xecu, 8u, 0u, 0u},    {0x1f2u, 9u, 0u, 0u},    {0x3f8u, 10u, 0u, 0u},    {0x1e4u, 9u, 0u, 0u},    {0xedu, 8u, 0u, 0u},
    {0x6au, 7u, 0u, 0u},    {0x70u, 7u, 0u, 0u},    {0x69u, 7u, 0u, 0u},    {0x74u, 7u, 0u, 0u},    {0xf1u, 8u, 0u, 0u},    {0x3fau, 10u, 0u, 0u},
    {0x7ffu, 11u, 0u, 0u},    {0x3f9u, 10u, 0u, 0u},    {0x1f6u, 9u, 0u, 0u},    {0x1edu, 9u, 0u, 0u},    {0x1f8u, 9u, 0u, 0u},    {0x1e9u, 9u, 0u, 0u},
    {0x1f5u, 9u, 0u, 0u},    {0x3fbu, 10u, 0u, 0u},    {0x7fcu, 11u, 0u, 0u},
};

inline constexpr HuffEntry kHuff_cb7[64] = {
    {0x0u, 1u, 0u, 0u},    {0x5u, 3u, 1u, 0u},    {0x37u, 6u, 1u, 0u},    {0x74u, 7u, 1u, 0u},    {0xf2u, 8u, 1u, 0u},    {0x1ebu, 9u, 1u, 0u},
    {0x3edu, 10u, 1u, 0u},    {0x7f7u, 11u, 1u, 0u},    {0x4u, 3u, 1u, 0u},    {0xcu, 4u, 2u, 0u},    {0x35u, 6u, 2u, 0u},    {0x71u, 7u, 2u, 0u},
    {0xecu, 8u, 2u, 0u},    {0xeeu, 8u, 2u, 0u},    {0x1eeu, 9u, 2u, 0u},    {0x1f5u, 9u, 2u, 0u},    {0x36u, 6u, 1u, 0u},    {0x34u, 6u, 2u, 0u},
    {0x72u, 7u, 2u, 0u},    {0xeau, 8u, 2u, 0u},    {0xf1u, 8u, 2u, 0u},    {0x1e9u, 9u, 2u, 0u},    {0x1f3u, 9u, 2u, 0u},    {0x3f5u, 10u, 2u, 0u},
    {0x73u, 7u, 1u, 0u},    {0x70u, 7u, 2u, 0u},    {0xebu, 8u, 2u, 0u},    {0xf0u, 8u, 2u, 0u},    {0x1f1u, 9u, 2u, 0u},    {0x1f0u, 9u, 2u, 0u},
    {0x3ecu, 10u, 2u, 0u},    {0x3fau, 10u, 2u, 0u},    {0xf3u, 8u, 1u, 0u},    {0xedu, 8u, 2u, 0u},    {0x1e8u, 9u, 2u, 0u},    {0x1efu, 9u, 2u, 0u},
    {0x3efu, 10u, 2u, 0u},    {0x3f1u, 10u, 2u, 0u},    {0x3f9u, 10u, 2u, 0u},    {0x7fbu, 11u, 2u, 0u},    {0x1edu, 9u, 1u, 0u},    {0xefu, 8u, 2u, 0u},
    {0x1eau, 9u, 2u, 0u},    {0x1f2u, 9u, 2u, 0u},    {0x3f3u, 10u, 2u, 0u},    {0x3f8u, 10u, 2u, 0u},    {0x7f9u, 11u, 2u, 0u},    {0x7fcu, 11u, 2u, 0u},
    {0x3eeu, 10u, 1u, 0u},    {0x1ecu, 9u, 2u, 0u},    {0x1f4u, 9u, 2u, 0u},    {0x3f4u, 10u, 2u, 0u},    {0x3f7u, 10u, 2u, 0u},    {0x7f8u, 11u, 2u, 0u},
    {0xffdu, 12u, 2u, 0u},    {0xffeu, 12u, 2u, 0u},    {0x7f6u, 11u, 1u, 0u},    {0x3f0u, 10u, 2u, 0u},    {0x3f2u, 10u, 2u, 0u},    {0x3f6u, 10u, 2u, 0u},
    {0x7fau, 11u, 2u, 0u},    {0x7fdu, 11u, 2u, 0u},    {0xffcu, 12u, 2u, 0u},    {0xfffu, 12u, 2u, 0u},
};

inline constexpr HuffEntry kHuff_cb8[64] = {
    {0xeu, 5u, 0u, 0u},    {0x5u, 4u, 1u, 0u},    {0x10u, 5u, 1u, 0u},    {0x30u, 6u, 1u, 0u},    {0x6fu, 7u, 1u, 0u},    {0xf1u, 8u, 1u, 0u},
    {0x1fau, 9u, 1u, 0u},    {0x3feu, 10u, 1u, 0u},    {0x3u, 4u, 1u, 0u},    {0x0u, 3u, 2u, 0u},    {0x4u, 4u, 2u, 0u},    {0x12u, 5u, 2u, 0u},
    {0x2cu, 6u, 2u, 0u},    {0x6au, 7u, 2u, 0u},    {0x75u, 7u, 2u, 0u},    {0xf8u, 8u, 2u, 0u},    {0xfu, 5u, 1u, 0u},    {0x2u, 4u, 2u, 0u},
    {0x6u, 4u, 2u, 0u},    {0x14u, 5u, 2u, 0u},    {0x2eu, 6u, 2u, 0u},    {0x69u, 7u, 2u, 0u},    {0x72u, 7u, 2u, 0u},    {0xf5u, 8u, 2u, 0u},
    {0x2fu, 6u, 1u, 0u},    {0x11u, 5u, 2u, 0u},    {0x13u, 5u, 2u, 0u},    {0x2au, 6u, 2u, 0u},    {0x32u, 6u, 2u, 0u},    {0x6cu, 7u, 2u, 0u},
    {0xecu, 8u, 2u, 0u},    {0xfau, 8u, 2u, 0u},    {0x71u, 7u, 1u, 0u},    {0x2bu, 6u, 2u, 0u},    {0x2du, 6u, 2u, 0u},    {0x31u, 6u, 2u, 0u},
    {0x6du, 7u, 2u, 0u},    {0x70u, 7u, 2u, 0u},    {0xf2u, 8u, 2u, 0u},    {0x1f9u, 9u, 2u, 0u},    {0xefu, 8u, 1u, 0u},    {0x68u, 7u, 2u, 0u},
    {0x33u, 6u, 2u, 0u},    {0x6bu, 7u, 2u, 0u},    {0x6eu, 7u, 2u, 0u},    {0xeeu, 8u, 2u, 0u},    {0xf9u, 8u, 2u, 0u},    {0x3fcu, 10u, 2u, 0u},
    {0x1f8u, 9u, 1u, 0u},    {0x74u, 7u, 2u, 0u},    {0x73u, 7u, 2u, 0u},    {0xedu, 8u, 2u, 0u},    {0xf0u, 8u, 2u, 0u},    {0xf6u, 8u, 2u, 0u},
    {0x1f6u, 9u, 2u, 0u},    {0x1fdu, 9u, 2u, 0u},    {0x3fdu, 10u, 1u, 0u},    {0xf3u, 8u, 2u, 0u},    {0xf4u, 8u, 2u, 0u},    {0xf7u, 8u, 2u, 0u},
    {0x1f7u, 9u, 2u, 0u},    {0x1fbu, 9u, 2u, 0u},    {0x1fcu, 9u, 2u, 0u},    {0x3ffu, 10u, 2u, 0u},
};

inline constexpr HuffEntry kHuff_cb9[169] = {
    {0x0u, 1u, 0u, 0u},    {0x5u, 3u, 1u, 0u},    {0x37u, 6u, 1u, 0u},    {0xe7u, 8u, 1u, 0u},    {0x1deu, 9u, 1u, 0u},    {0x3ceu, 10u, 1u, 0u},
    {0x3d9u, 10u, 1u, 0u},    {0x7c8u, 11u, 1u, 0u},    {0x7cdu, 11u, 1u, 0u},    {0xfc8u, 12u, 1u, 0u},    {0xfddu, 12u, 1u, 0u},    {0x1fe4u, 13u, 1u, 0u},
    {0x1fecu, 13u, 1u, 0u},    {0x4u, 3u, 1u, 0u},    {0xcu, 4u, 2u, 0u},    {0x35u, 6u, 2u, 0u},    {0x72u, 7u, 2u, 0u},    {0xeau, 8u, 2u, 0u},
    {0xedu, 8u, 2u, 0u},    {0x1e2u, 9u, 2u, 0u},    {0x3d1u, 10u, 2u, 0u},    {0x3d3u, 10u, 2u, 0u},    {0x3e0u, 10u, 2u, 0u},    {0x7d8u, 11u, 2u, 0u},
    {0xfcfu, 12u, 2u, 0u},    {0xfd5u, 12u, 2u, 0u},    {0x36u, 6u, 1u, 0u},    {0x34u, 6u, 2u, 0u},    {0x71u, 7u, 2u, 0u},    {0xe8u, 8u, 2u, 0u},
    {0xecu, 8u, 2u, 0u},    {0x1e1u, 9u, 2u, 0u},    {0x3cfu, 10u, 2u, 0u},    {0x3ddu, 10u, 2u, 0u},    {0x3dbu, 10u, 2u, 0u},    {0x7d0u, 11u, 2u, 0u},
    {0xfc7u, 12u, 2u, 0u},    {0xfd4u, 12u, 2u, 0u},    {0xfe4u, 12u, 2u, 0u},    {0xe6u, 8u, 1u, 0u},    {0x70u, 7u, 2u, 0u},    {0xe9u, 8u, 2u, 0u},
    {0x1ddu, 9u, 2u, 0u},    {0x1e3u, 9u, 2u, 0u},    {0x3d2u, 10u, 2u, 0u},    {0x3dcu, 10u, 2u, 0u},    {0x7ccu, 11u, 2u, 0u},    {0x7cau, 11u, 2u, 0u},
    {0x7deu, 11u, 2u, 0u},    {0xfd8u, 12u, 2u, 0u},    {0xfeau, 12u, 2u, 0u},    {0x1fdbu, 13u, 2u, 0u},    {0x1dfu, 9u, 1u, 0u},    {0xebu, 8u, 2u, 0u},
    {0x1dcu, 9u, 2u, 0u},    {0x1e6u, 9u, 2u, 0u},    {0x3d5u, 10u, 2u, 0u},    {0x3deu, 10u, 2u, 0u},    {0x7cbu, 11u, 2u, 0u},    {0x7ddu, 11u, 2u, 0u},
    {0x7dcu, 11u, 2u, 0u},    {0xfcdu, 12u, 2u, 0u},    {0xfe2u, 12u, 2u, 0u},    {0xfe7u, 12u, 2u, 0u},    {0x1fe1u, 13u, 2u, 0u},    {0x3d0u, 10u, 1u, 0u},
    {0x1e0u, 9u, 2u, 0u},    {0x1e4u, 9u, 2u, 0u},    {0x3d6u, 10u, 2u, 0u},    {0x7c5u, 11u, 2u, 0u},    {0x7d1u, 11u, 2u, 0u},    {0x7dbu, 11u, 2u, 0u},
    {0xfd2u, 12u, 2u, 0u},    {0x7e0u, 11u, 2u, 0u},    {0xfd9u, 12u, 2u, 0u},    {0xfebu, 12u, 2u, 0u},    {0x1fe3u, 13u, 2u, 0u},    {0x1fe9u, 13u, 2u, 0u},
    {0x7c4u, 11u, 1u, 0u},    {0x1e5u, 9u, 2u, 0u},    {0x3d7u, 10u, 2u, 0u},    {0x7c6u, 11u, 2u, 0u},    {0x7cfu, 11u, 2u, 0u},    {0x7dau, 11u, 2u, 0u},
    {0xfcbu, 12u, 2u, 0u},    {0xfdau, 12u, 2u, 0u},    {0xfe3u, 12u, 2u, 0u},    {0xfe9u, 12u, 2u, 0u},    {0x1fe6u, 13u, 2u, 0u},    {0x1ff3u, 13u, 2u, 0u},
    {0x1ff7u, 13u, 2u, 0u},    {0x7d3u, 11u, 1u, 0u},    {0x3d8u, 10u, 2u, 0u},    {0x3e1u, 10u, 2u, 0u},    {0x7d4u, 11u, 2u, 0u},    {0x7d9u, 11u, 2u, 0u},
    {0xfd3u, 12u, 2u, 0u},    {0xfdeu, 12u, 2u, 0u},    {0x1fddu, 13u, 2u, 0u},    {0x1fd9u, 13u, 2u, 0u},    {0x1fe2u, 13u, 2u, 0u},    {0x1feau, 13u, 2u, 0u},
    {0x1ff1u, 13u, 2u, 0u},    {0x1ff6u, 13u, 2u, 0u},    {0x7d2u, 11u, 1u, 0u},    {0x3d4u, 10u, 2u, 0u},    {0x3dau, 10u, 2u, 0u},    {0x7c7u, 11u, 2u, 0u},
    {0x7d7u, 11u, 2u, 0u},    {0x7e2u, 11u, 2u, 0u},    {0xfceu, 12u, 2u, 0u},    {0xfdbu, 12u, 2u, 0u},    {0x1fd8u, 13u, 2u, 0u},    {0x1feeu, 13u, 2u, 0u},
    {0x3ff0u, 14u, 2u, 0u},    {0x1ff4u, 13u, 2u, 0u},    {0x3ff2u, 14u, 2u, 0u},    {0x7e1u, 11u, 1u, 0u},    {0x3dfu, 10u, 2u, 0u},    {0x7c9u, 11u, 2u, 0u},
    {0x7d6u, 11u, 2u, 0u},    {0xfcau, 12u, 2u, 0u},    {0xfd0u, 12u, 2u, 0u},    {0xfe5u, 12u, 2u, 0u},    {0xfe6u, 12u, 2u, 0u},    {0x1febu, 13u, 2u, 0u},
    {0x1fefu, 13u, 2u, 0u},    {0x3ff3u, 14u, 2u, 0u},    {0x3ff4u, 14u, 2u, 0u},    {0x3ff5u, 14u, 2u, 0u},    {0xfe0u, 12u, 1u, 0u},    {0x7ceu, 11u, 2u, 0u},
    {0x7d5u, 11u, 2u, 0u},    {0xfc6u, 12u, 2u, 0u},    {0xfd1u, 12u, 2u, 0u},    {0xfe1u, 12u, 2u, 0u},    {0x1fe0u, 13u, 2u, 0u},    {0x1fe8u, 13u, 2u, 0u},
    {0x1ff0u, 13u, 2u, 0u},    {0x3ff1u, 14u, 2u, 0u},    {0x3ff8u, 14u, 2u, 0u},    {0x3ff6u, 14u, 2u, 0u},    {0x7ffcu, 15u, 2u, 0u},    {0xfe8u, 12u, 1u, 0u},
    {0x7dfu, 11u, 2u, 0u},    {0xfc9u, 12u, 2u, 0u},    {0xfd7u, 12u, 2u, 0u},    {0xfdcu, 12u, 2u, 0u},    {0x1fdcu, 13u, 2u, 0u},    {0x1fdfu, 13u, 2u, 0u},
    {0x1fedu, 13u, 2u, 0u},    {0x1ff5u, 13u, 2u, 0u},    {0x3ff9u, 14u, 2u, 0u},    {0x3ffbu, 14u, 2u, 0u},    {0x7ffdu, 15u, 2u, 0u},    {0x7ffeu, 15u, 2u, 0u},
    {0x1fe7u, 13u, 1u, 0u},    {0xfccu, 12u, 2u, 0u},    {0xfd6u, 12u, 2u, 0u},    {0xfdfu, 12u, 2u, 0u},    {0x1fdeu, 13u, 2u, 0u},    {0x1fdau, 13u, 2u, 0u},
    {0x1fe5u, 13u, 2u, 0u},    {0x1ff2u, 13u, 2u, 0u},    {0x3ffau, 14u, 2u, 0u},    {0x3ff7u, 14u, 2u, 0u},    {0x3ffcu, 14u, 2u, 0u},    {0x3ffdu, 14u, 2u, 0u},
    {0x7fffu, 15u, 2u, 0u},
};

inline constexpr HuffEntry kHuff_cb10[169] = {
    {0x22u, 6u, 0u, 0u},    {0x8u, 5u, 1u, 0u},    {0x1du, 6u, 1u, 0u},    {0x26u, 6u, 1u, 0u},    {0x5fu, 7u, 1u, 0u},    {0xd3u, 8u, 1u, 0u},
    {0x1cfu, 9u, 1u, 0u},    {0x3d0u, 10u, 1u, 0u},    {0x3d7u, 10u, 1u, 0u},    {0x3edu, 10u, 1u, 0u},    {0x7f0u, 11u, 1u, 0u},    {0x7f6u, 11u, 1u, 0u},
    {0xffdu, 12u, 1u, 0u},    {0x7u, 5u, 1u, 0u},    {0x0u, 4u, 2u, 0u},    {0x1u, 4u, 2u, 0u},    {0x9u, 5u, 2u, 0u},    {0x20u, 6u, 2u, 0u},
    {0x54u, 7u, 2u, 0u},    {0x60u, 7u, 2u, 0u},    {0xd5u, 8u, 2u, 0u},    {0xdcu, 8u, 2u, 0u},    {0x1d4u, 9u, 2u, 0u},    {0x3cdu, 10u, 2u, 0u},
    {0x3deu, 10u, 2u, 0u},    {0x7e7u, 11u, 2u, 0u},    {0x1cu, 6u, 1u, 0u},    {0x2u, 4u, 2u, 0u},    {0x6u, 5u, 2u, 0u},    {0xcu, 5u, 2u, 0u},
    {0x1eu, 6u, 2u, 0u},    {0x28u, 6u, 2u, 0u},    {0x5bu, 7u, 2u, 0u},    {0xcdu, 8u, 2u, 0u},    {0xd9u, 8u, 2u, 0u},    {0x1ceu, 9u, 2u, 0u},
    {0x1dcu, 9u, 2u, 0u},    {0x3d9u, 10u, 2u, 0u},    {0x3f1u, 10u, 2u, 0u},    {0x25u, 6u, 1u, 0u},    {0xbu, 5u, 2u, 0u},    {0xau, 5u, 2u, 0u},
    {0xdu, 5u, 2u, 0u},    {0x24u, 6u, 2u, 0u},    {0x57u, 7u, 2u, 0u},    {0x61u, 7u, 2u, 0u},    {0xccu, 8u, 2u, 0u},    {0xddu, 8u, 2u, 0u},
    {0x1ccu, 9u, 2u, 0u},    {0x1deu, 9u, 2u, 0u},    {0x3d3u, 10u, 2u, 0u},    {0x3e7u, 10u, 2u, 0u},    {0x5du, 7u, 1u, 0u},    {0x21u, 6u, 2u, 0u},
    {0x1fu, 6u, 2u, 0u},    {0x23u, 6u, 2u, 0u},    {0x27u, 6u, 2u, 0u},    {0x59u, 7u, 2u, 0u},    {0x64u, 7u, 2u, 0u},    {0xd8u, 8u, 2u, 0u},
    {0xdfu, 8u, 2u, 0u},    {0x1d2u, 9u, 2u, 0u},    {0x1e2u, 9u, 2u, 0u},    {0x3ddu, 10u, 2u, 0u},    {0x3eeu, 10u, 2u, 0u},    {0xd1u, 8u, 1u, 0u},
    {0x55u, 7u, 2u, 0u},    {0x29u, 6u, 2u, 0u},    {0x56u, 7u, 2u, 0u},    {0x58u, 7u, 2u, 0u},    {0x62u, 7u, 2u, 0u},    {0xceu, 8u, 2u, 0u},
    {0xe0u, 8u, 2u, 0u},    {0xe2u, 8u, 2u, 0u},    {0x1dau, 9u, 2u, 0u},    {0x3d4u, 10u, 2u, 0u},    {0x3e3u, 10u, 2u, 0u},    {0x7ebu, 11u, 2u, 0u},
    {0x1c9u, 9u, 1u, 0u},    {0x5eu, 7u, 2u, 0u},    {0x5au, 7u, 2u, 0u},    {0x5cu, 7u, 2u, 0u},    {0x63u, 7u, 2u, 0u},    {0xcau, 8u, 2u, 0u},
    {0xdau, 8u, 2u, 0u},    {0x1c7u, 9u, 2u, 0u},    {0x1cau, 9u, 2u, 0u},    {0x1e0u, 9u, 2u, 0u},    {0x3dbu, 10u, 2u, 0u},    {0x3e8u, 10u, 2u, 0u},
    {0x7ecu, 11u, 2u, 0u},    {0x1e3u, 9u, 1u, 0u},    {0xd2u, 8u, 2u, 0u},    {0xcbu, 8u, 2u, 0u},    {0xd0u, 8u, 2u, 0u},    {0xd7u, 8u, 2u, 0u},
    {0xdbu, 8u, 2u, 0u},    {0x1c6u, 9u, 2u, 0u},    {0x1d5u, 9u, 2u, 0u},    {0x1d8u, 9u, 2u, 0u},    {0x3cau, 10u, 2u, 0u},    {0x3dau, 10u, 2u, 0u},
    {0x7eau, 11u, 2u, 0u},    {0x7f1u, 11u, 2u, 0u},    {0x1e1u, 9u, 1u, 0u},    {0xd4u, 8u, 2u, 0u},    {0xcfu, 8u, 2u, 0u},    {0xd6u, 8u, 2u, 0u},
    {0xdeu, 8u, 2u, 0u},    {0xe1u, 8u, 2u, 0u},    {0x1d0u, 9u, 2u, 0u},    {0x1d6u, 9u, 2u, 0u},    {0x3d1u, 10u, 2u, 0u},    {0x3d5u, 10u, 2u, 0u},
    {0x3f2u, 10u, 2u, 0u},    {0x7eeu, 11u, 2u, 0u},    {0x7fbu, 11u, 2u, 0u},    {0x3e9u, 10u, 1u, 0u},    {0x1cdu, 9u, 2u, 0u},    {0x1c8u, 9u, 2u, 0u},
    {0x1cbu, 9u, 2u, 0u},    {0x1d1u, 9u, 2u, 0u},    {0x1d7u, 9u, 2u, 0u},    {0x1dfu, 9u, 2u, 0u},    {0x3cfu, 10u, 2u, 0u},    {0x3e0u, 10u, 2u, 0u},
    {0x3efu, 10u, 2u, 0u},    {0x7e6u, 11u, 2u, 0u},    {0x7f8u, 11u, 2u, 0u},    {0xffau, 12u, 2u, 0u},    {0x3ebu, 10u, 1u, 0u},    {0x1ddu, 9u, 2u, 0u},
    {0x1d3u, 9u, 2u, 0u},    {0x1d9u, 9u, 2u, 0u},    {0x1dbu, 9u, 2u, 0u},    {0x3d2u, 10u, 2u, 0u},    {0x3ccu, 10u, 2u, 0u},    {0x3dcu, 10u, 2u, 0u},
    {0x3eau, 10u, 2u, 0u},    {0x7edu, 11u, 2u, 0u},    {0x7f3u, 11u, 2u, 0u},    {0x7f9u, 11u, 2u, 0u},    {0xff9u, 12u, 2u, 0u},    {0x7f2u, 11u, 1u, 0u},
    {0x3ceu, 10u, 2u, 0u},    {0x1e4u, 9u, 2u, 0u},    {0x3cbu, 10u, 2u, 0u},    {0x3d8u, 10u, 2u, 0u},    {0x3d6u, 10u, 2u, 0u},    {0x3e2u, 10u, 2u, 0u},
    {0x3e5u, 10u, 2u, 0u},    {0x7e8u, 11u, 2u, 0u},    {0x7f4u, 11u, 2u, 0u},    {0x7f5u, 11u, 2u, 0u},    {0x7f7u, 11u, 2u, 0u},    {0xffbu, 12u, 2u, 0u},
    {0x7fau, 11u, 1u, 0u},    {0x3ecu, 10u, 2u, 0u},    {0x3dfu, 10u, 2u, 0u},    {0x3e1u, 10u, 2u, 0u},    {0x3e4u, 10u, 2u, 0u},    {0x3e6u, 10u, 2u, 0u},
    {0x3f0u, 10u, 2u, 0u},    {0x7e9u, 11u, 2u, 0u},    {0x7efu, 11u, 2u, 0u},    {0xff8u, 12u, 2u, 0u},    {0xffeu, 12u, 2u, 0u},    {0xffcu, 12u, 2u, 0u},
    {0xfffu, 12u, 2u, 0u},
};

inline constexpr HuffEntry kHuff_cb11[289] = {
    {0x0u, 4u, 0u, 0u},    {0x6u, 5u, 1u, 0u},    {0x19u, 6u, 1u, 0u},    {0x3du, 7u, 1u, 0u},    {0x9cu, 8u, 1u, 0u},    {0xc6u, 8u, 1u, 0u},
    {0x1a7u, 9u, 1u, 0u},    {0x390u, 10u, 1u, 0u},    {0x3c2u, 10u, 1u, 0u},    {0x3dfu, 10u, 1u, 0u},    {0x7e6u, 11u, 1u, 0u},    {0x7f3u, 11u, 1u, 0u},
    {0xffbu, 12u, 1u, 0u},    {0x7ecu, 11u, 1u, 0u},    {0xffau, 12u, 1u, 0u},    {0xffeu, 12u, 1u, 0u},    {0x38eu, 10u, 1u, 1u},    {0x5u, 5u, 1u, 0u},
    {0x1u, 4u, 2u, 0u},    {0x8u, 5u, 2u, 0u},    {0x14u, 6u, 2u, 0u},    {0x37u, 7u, 2u, 0u},    {0x42u, 7u, 2u, 0u},    {0x92u, 8u, 2u, 0u},
    {0xafu, 8u, 2u, 0u},    {0x191u, 9u, 2u, 0u},    {0x1a5u, 9u, 2u, 0u},    {0x1b5u, 9u, 2u, 0u},    {0x39eu, 10u, 2u, 0u},    {0x3c0u, 10u, 2u, 0u},
    {0x3a2u, 10u, 2u, 0u},    {0x3cdu, 10u, 2u, 0u},    {0x7d6u, 11u, 2u, 0u},    {0xaeu, 8u, 2u, 1u},    {0x17u, 6u, 1u, 0u},    {0x7u, 5u, 2u, 0u},
    {0x9u, 5u, 2u, 0u},    {0x18u, 6u, 2u, 0u},    {0x39u, 7u, 2u, 0u},    {0x40u, 7u, 2u, 0u},    {0x8eu, 8u, 2u, 0u},    {0xa3u, 8u, 2u, 0u},
    {0xb8u, 8u, 2u, 0u},    {0x199u, 9u, 2u, 0u},    {0x1acu, 9u, 2u, 0u},    {0x1c1u, 9u, 2u, 0u},    {0x3b1u, 10u, 2u, 0u},    {0x396u, 10u, 2u, 0u},
    {0x3beu, 10u, 2u, 0u},    {0x3cau, 10u, 2u, 0u},    {0x9du, 8u, 2u, 1u},    {0x3cu, 7u, 1u, 0u},    {0x15u, 6u, 2u, 0u},    {0x16u, 6u, 2u, 0u},
    {0x1au, 6u, 2u, 0u},    {0x3bu, 7u, 2u, 0u},    {0x44u, 7u, 2u, 0u},    {0x91u, 8u, 2u, 0u},    {0xa5u, 8u, 2u, 0u},    {0xbeu, 8u, 2u, 0u},
    {0x196u, 9u, 2u, 0u},    {0x1aeu, 9u, 2u, 0u},    {0x1b9u, 9u, 2u, 0u},    {0x3a1u, 10u, 2u, 0u},    {0x391u, 10u, 2u, 0u},    {0x3a5u, 10u, 2u, 0u},
    {0x3d5u, 10u, 2u, 0u},    {0x94u, 8u, 2u, 1u},    {0x9au, 8u, 1u, 0u},    {0x36u, 7u, 2u, 0u},    {0x38u, 7u, 2u, 0u},    {0x3au, 7u, 2u, 0u},
    {0x41u, 7u, 2u, 0u},    {0x8cu, 8u, 2u, 0u},    {0x9bu, 8u, 2u, 0u},    {0xb0u, 8u, 2u, 0u},    {0xc3u, 8u, 2u, 0u},    {0x19eu, 9u, 2u, 0u},
    {0x1abu, 9u, 2u, 0u},    {0x1bcu, 9u, 2u, 0u},    {0x39fu, 10u, 2u, 0u},    {0x38fu, 10u, 2u, 0u},    {0x3a9u, 10u, 2u, 0u},    {0x3cfu, 10u, 2u, 0u},
    {0x93u, 8u, 2u, 1u},    {0xbfu, 8u, 1u, 0u},    {0x3eu, 7u, 2u, 0u},    {0x3fu, 7u, 2u, 0u},    {0x43u, 7u, 2u, 0u},    {0x45u, 7u, 2u, 0u},
    {0x9eu, 8u, 2u, 0u},    {0xa7u, 8u, 2u, 0u},    {0xb9u, 8u, 2u, 0u},    {0x194u, 9u, 2u, 0u},    {0x1a2u, 9u, 2u, 0u},    {0x1bau, 9u, 2u, 0u},
    {0x1c3u, 9u, 2u, 0u},    {0x3a6u, 10u, 2u, 0u},    {0x3a7u, 10u, 2u, 0u},    {0x3bbu, 10u, 2u, 0u},    {0x3d4u, 10u, 2u, 0u},    {0x9fu, 8u, 2u, 1u},
    {0x1a0u, 9u, 1u, 0u},    {0x8fu, 8u, 2u, 0u},    {0x8du, 8u, 2u, 0u},    {0x90u, 8u, 2u, 0u},    {0x98u, 8u, 2u, 0u},    {0xa6u, 8u, 2u, 0u},
    {0xb6u, 8u, 2u, 0u},    {0xc4u, 8u, 2u, 0u},    {0x19fu, 9u, 2u, 0u},    {0x1afu, 9u, 2u, 0u},    {0x1bfu, 9u, 2u, 0u},    {0x399u, 10u, 2u, 0u},
    {0x3bfu, 10u, 2u, 0u},    {0x3b4u, 10u, 2u, 0u},    {0x3c9u, 10u, 2u, 0u},    {0x3e7u, 10u, 2u, 0u},    {0xa8u, 8u, 2u, 1u},    {0x1b6u, 9u, 1u, 0u},
    {0xabu, 8u, 2u, 0u},    {0xa4u, 8u, 2u, 0u},    {0xaau, 8u, 2u, 0u},    {0xb2u, 8u, 2u, 0u},    {0xc2u, 8u, 2u, 0u},    {0xc5u, 8u, 2u, 0u},
    {0x198u, 9u, 2u, 0u},    {0x1a4u, 9u, 2u, 0u},    {0x1b8u, 9u, 2u, 0u},    {0x38cu, 10u, 2u, 0u},    {0x3a4u, 10u, 2u, 0u},    {0x3c4u, 10u, 2u, 0u},
    {0x3c6u, 10u, 2u, 0u},    {0x3ddu, 10u, 2u, 0u},    {0x3e8u, 10u, 2u, 0u},    {0xadu, 8u, 2u, 1u},    {0x3afu, 10u, 1u, 0u},    {0x192u, 9u, 2u, 0u},
    {0xbdu, 8u, 2u, 0u},    {0xbcu, 8u, 2u, 0u},    {0x18eu, 9u, 2u, 0u},    {0x197u, 9u, 2u, 0u},    {0x19au, 9u, 2u, 0u},    {0x1a3u, 9u, 2u, 0u},
    {0x1b1u, 9u, 2u, 0u},    {0x38du, 10u, 2u, 0u},    {0x398u, 10u, 2u, 0u},    {0x3b7u, 10u, 2u, 0u},    {0x3d3u, 10u, 2u, 0u},    {0x3d1u, 10u, 2u, 0u},
    {0x3dbu, 10u, 2u, 0u},    {0x7ddu, 11u, 2u, 0u},    {0xb4u, 8u, 2u, 1u},    {0x3deu, 10u, 1u, 0u},    {0x1a9u, 9u, 2u, 0u},    {0x19bu, 9u, 2u, 0u},
    {0x19cu, 9u, 2u, 0u},    {0x1a1u, 9u, 2u, 0u},    {0x1aau, 9u, 2u, 0u},    {0x1adu, 9u, 2u, 0u},    {0x1b3u, 9u, 2u, 0u},    {0x38bu, 10u, 2u, 0u},
    {0x3b2u, 10u, 2u, 0u},    {0x3b8u, 10u, 2u, 0u},    {0x3ceu, 10u, 2u, 0u},    {0x3e1u, 10u, 2u, 0u},    {0x3e0u, 10u, 2u, 0u},    {0x7d2u, 11u, 2u, 0u},
    {0x7e5u, 11u, 2u, 0u},    {0xb7u, 8u, 2u, 1u},    {0x7e3u, 11u, 1u, 0u},    {0x1bbu, 9u, 2u, 0u},    {0x1a8u, 9u, 2u, 0u},    {0x1a6u, 9u, 2u, 0u},
    {0x1b0u, 9u, 2u, 0u},    {0x1b2u, 9u, 2u, 0u},    {0x1b7u, 9u, 2u, 0u},    {0x39bu, 10u, 2u, 0u},    {0x39au, 10u, 2u, 0u},    {0x3bau, 10u, 2u, 0u},
    {0x3b5u, 10u, 2u, 0u},    {0x3d6u, 10u, 2u, 0u},    {0x7d7u, 11u, 2u, 0u},    {0x3e4u, 10u, 2u, 0u},    {0x7d8u, 11u, 2u, 0u},    {0x7eau, 11u, 2u, 0u},
    {0xbau, 8u, 2u, 1u},    {0x7e8u, 11u, 1u, 0u},    {0x3a0u, 10u, 2u, 0u},    {0x1bdu, 9u, 2u, 0u},    {0x1b4u, 9u, 2u, 0u},    {0x38au, 10u, 2u, 0u},
    {0x1c4u, 9u, 2u, 0u},    {0x392u, 10u, 2u, 0u},    {0x3aau, 10u, 2u, 0u},    {0x3b0u, 10u, 2u, 0u},    {0x3bcu, 10u, 2u, 0u},    {0x3d7u, 10u, 2u, 0u},
    {0x7d4u, 11u, 2u, 0u},    {0x7dcu, 11u, 2u, 0u},    {0x7dbu, 11u, 2u, 0u},    {0x7d5u, 11u, 2u, 0u},    {0x7f0u, 11u, 2u, 0u},    {0xc1u, 8u, 2u, 1u},
    {0x7fbu, 11u, 1u, 0u},    {0x3c8u, 10u, 2u, 0u},    {0x3a3u, 10u, 2u, 0u},    {0x395u, 10u, 2u, 0u},    {0x39du, 10u, 2u, 0u},    {0x3acu, 10u, 2u, 0u},
    {0x3aeu, 10u, 2u, 0u},    {0x3c5u, 10u, 2u, 0u},    {0x3d8u, 10u, 2u, 0u},    {0x3e2u, 10u, 2u, 0u},    {0x3e6u, 10u, 2u, 0u},    {0x7e4u, 11u, 2u, 0u},
    {0x7e7u, 11u, 2u, 0u},    {0x7e0u, 11u, 2u, 0u},    {0x7e9u, 11u, 2u, 0u},    {0x7f7u, 11u, 2u, 0u},    {0x190u, 9u, 2u, 1u},    {0x7f2u, 11u, 1u, 0u},
    {0x393u, 10u, 2u, 0u},    {0x1beu, 9u, 2u, 0u},    {0x1c0u, 9u, 2u, 0u},    {0x394u, 10u, 2u, 0u},    {0x397u, 10u, 2u, 0u},    {0x3adu, 10u, 2u, 0u},
    {0x3c3u, 10u, 2u, 0u},    {0x3c1u, 10u, 2u, 0u},    {0x3d2u, 10u, 2u, 0u},    {0x7dau, 11u, 2u, 0u},    {0x7d9u, 11u, 2u, 0u},    {0x7dfu, 11u, 2u, 0u},
    {0x7ebu, 11u, 2u, 0u},    {0x7f4u, 11u, 2u, 0u},    {0x7fau, 11u, 2u, 0u},    {0x195u, 9u, 2u, 1u},    {0x7f8u, 11u, 1u, 0u},    {0x3bdu, 10u, 2u, 0u},
    {0x39cu, 10u, 2u, 0u},    {0x3abu, 10u, 2u, 0u},    {0x3a8u, 10u, 2u, 0u},    {0x3b3u, 10u, 2u, 0u},    {0x3b9u, 10u, 2u, 0u},    {0x3d0u, 10u, 2u, 0u},
    {0x3e3u, 10u, 2u, 0u},    {0x3e5u, 10u, 2u, 0u},    {0x7e2u, 11u, 2u, 0u},    {0x7deu, 11u, 2u, 0u},    {0x7edu, 11u, 2u, 0u},    {0x7f1u, 11u, 2u, 0u},
    {0x7f9u, 11u, 2u, 0u},    {0x7fcu, 11u, 2u, 0u},    {0x193u, 9u, 2u, 1u},    {0xffdu, 12u, 1u, 0u},    {0x3dcu, 10u, 2u, 0u},    {0x3b6u, 10u, 2u, 0u},
    {0x3c7u, 10u, 2u, 0u},    {0x3ccu, 10u, 2u, 0u},    {0x3cbu, 10u, 2u, 0u},    {0x3d9u, 10u, 2u, 0u},    {0x3dau, 10u, 2u, 0u},    {0x7d3u, 11u, 2u, 0u},
    {0x7e1u, 11u, 2u, 0u},    {0x7eeu, 11u, 2u, 0u},    {0x7efu, 11u, 2u, 0u},    {0x7f5u, 11u, 2u, 0u},    {0x7f6u, 11u, 2u, 0u},    {0xffcu, 12u, 2u, 0u},
    {0xfffu, 12u, 2u, 0u},    {0x19du, 9u, 2u, 1u},    {0x1c2u, 9u, 1u, 1u},    {0xb5u, 8u, 2u, 1u},    {0xa1u, 8u, 2u, 1u},    {0x96u, 8u, 2u, 1u},
    {0x97u, 8u, 2u, 1u},    {0x95u, 8u, 2u, 1u},    {0x99u, 8u, 2u, 1u},    {0xa0u, 8u, 2u, 1u},    {0xa2u, 8u, 2u, 1u},    {0xacu, 8u, 2u, 1u},
    {0xa9u, 8u, 2u, 1u},    {0xb1u, 8u, 2u, 1u},    {0xb3u, 8u, 2u, 1u},    {0xbbu, 8u, 2u, 1u},    {0xc0u, 8u, 2u, 1u},    {0x18fu, 9u, 2u, 1u},
    {0x4u, 5u, 2u, 2u},
};

inline constexpr uint32_t kSampleRates[12] = {
    96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000
};

inline constexpr uint16_t kSwbLongData[325] = {
    0,4,8,12,16,20,24,28,32,36,40,44,48,52,56,64,
    72,80,88,96,108,120,132,144,156,172,188,212,240,276,320,384,
    448,512,576,640,704,768,832,896,960,1024,0,4,8,12,16,20,
    24,28,32,36,40,44,48,52,56,64,72,80,88,100,112,124,
    140,156,172,192,216,240,268,304,344,384,424,464,504,544,584,624,
    664,704,744,784,824,864,904,944,984,1024,0,4,8,12,16,20,
    24,28,32,36,40,48,56,64,72,80,88,96,108,120,132,144,
    160,176,196,216,240,264,292,320,352,384,416,448,480,512,544,576,
    608,640,672,704,736,768,800,832,864,896,928,1024,0,4,8,12,
    16,20,24,28,32,36,40,48,56,64,72,80,88,96,108,120,
    132,144,160,176,196,216,240,264,292,320,352,384,416,448,480,512,
    544,576,608,640,672,704,736,768,800,832,864,896,928,960,992,1024,
    0,4,8,12,16,20,24,28,32,36,40,44,52,60,68,76,
    84,92,100,108,116,124,136,148,160,172,188,204,220,240,260,284,
    308,336,364,396,432,468,508,552,600,652,704,768,832,896,960,1024,
    0,8,16,24,32,40,48,56,64,72,80,88,100,112,124,136,
    148,160,172,184,196,212,228,244,260,280,300,320,344,368,396,424,
    456,492,532,572,616,664,716,772,832,896,960,1024,0,12,24,36,
    48,60,72,84,96,108,120,132,144,156,172,188,204,220,236,252,
    268,288,308,328,348,372,396,420,448,476,508,544,580,620,664,712,
    764,820,880,944,1024,
};
inline constexpr uint16_t kSwbLongOffset[12] = {0, 0, 42, 90, 90, 140, 192, 192, 240, 240, 240, 284};
inline constexpr uint8_t kSwbLongCount[12] = {41, 41, 47, 49, 49, 51, 47, 47, 43, 43, 43, 40};

inline constexpr uint16_t kSwbShortData[76] = {
    0,4,8,12,16,20,24,32,40,48,64,92,128,0,4,8,
    12,16,20,28,36,44,56,68,80,96,112,128,0,4,8,12,
    16,20,24,28,36,44,52,64,76,92,108,128,0,4,8,12,
    16,20,24,28,32,40,48,60,72,88,108,128,0,4,8,12,
    16,20,24,28,36,44,52,60,72,88,108,128,
};
inline constexpr uint16_t kSwbShortOffset[12] = {0, 0, 0, 13, 13, 13, 28, 28, 44, 44, 44, 60};
inline constexpr uint8_t kSwbShortCount[12] = {12, 12, 12, 14, 14, 14, 15, 15, 15, 15, 15, 15};

} // namespace dr::aac_iso
