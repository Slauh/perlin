#include "world/level/chunk/ChunkCodec.hpp"
#include "world/level/chunk/CellPaletteScratch.hpp"

#include "util/VarInt.hpp"

#include <algorithm>
#include <bit>
#include <cstring>
#include <map>
#include <span>
#include <limits>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif

namespace perlin {
    namespace {

        bool ValidBits(unsigned b) {
            return b == 0 || b == 1 || b == 2 || b == 3 || b == 4 || b == 5 || b == 6 || b == 8 || b == 16;
        }

        size_t WordCount(unsigned bpb) {
            if (bpb == 0)
                return 0;
            unsigned perWord = 32 / bpb;
            return (kCells + perWord - 1) / perWord;
        }

        // Block-storage words are padded independently; indices never straddle words.
        template <unsigned Bits>
        bool ExpandPackedIndices(const PaletteStorage& storage, ChunkCodec::CellIndices& out) {
            constexpr unsigned perWord = 32 / Bits;
            constexpr unsigned fullWords = kCells / perWord;
            constexpr unsigned remainder = kCells % perWord;
            constexpr uint32_t mask = (1u << Bits) - 1u;
            constexpr unsigned requiredWords = fullWords + (remainder != 0);
            if (storage.words.size() < requiredWords)
                return false;
            uint16_t* dst = out.data();
            const auto expand = [&dst](uint32_t packed, unsigned count) {
                for (unsigned slot = 0; slot < count; ++slot)
                    dst[slot] = static_cast<uint16_t>((packed >> (slot * Bits)) & mask);
                dst += count;
            };
            if constexpr (Bits == 16) {
                // Two 16-bit indices per word: the words already are the cell array.
                std::memcpy(dst, storage.words.data(), static_cast<size_t>(kCells) * sizeof(uint16_t));
#if defined(__SSE2__) || defined(_M_X64)
            } else if constexpr (Bits == 1 || Bits == 2) {
                // Align each index to the top of its own lane. Multiplication
                // shifts by a different constant in each SSE2 lane.
                const auto shifts = Bits == 1 ? _mm_setr_epi16(16384, 8192, 4096, 2048, 1024, 512, 256, 128)
                                              : _mm_setr_epi16(16384, 4096, 1024, 256, 64, 16, 4, 1);
                for (uint32_t word : std::span(storage.words).first(fullWords)) {
                    for (unsigned i = 0; i < perWord; i += 8) {
                        auto lanes = _mm_set1_epi16(static_cast<short>(word >> (i * Bits)));
                        if constexpr (Bits == 1)
                            lanes = _mm_slli_epi16(lanes, 1);
                        const auto ids = _mm_srli_epi16(_mm_mullo_epi16(lanes, shifts), 16 - Bits);
                        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst), ids);
                        dst += 8;
                    }
                }
            } else if constexpr (Bits == 3 || Bits == 5) {
                // Padded words split into two groups of up to four lanes.
                // The next word replaces unused lanes of the wide store.
                constexpr unsigned split = Bits == 3 ? 4 : 3;
                const auto shifts = Bits == 3 ? _mm_setr_epi16(8192, 1024, 128, 16, 8192, 1024, 128, 16)
                                              : _mm_setr_epi16(2048, 64, 2, 2048, 64, 2, 0, 0);
                unsigned i = 0;
                for (; i < fullWords && i * perWord + 8 <= kCells; ++i) {
                    const uint32_t word = storage.words[i];
                    const auto a = _mm_set1_epi16(static_cast<short>(word));
                    const auto b = _mm_set1_epi16(static_cast<short>(word >> (split * Bits)));
                    __m128i groups;
                    if constexpr (Bits == 3)
                        groups = _mm_unpacklo_epi64(a, b);
                    else
                        groups = _mm_or_si128(_mm_srli_si128(a, 10), _mm_slli_si128(b, 6));
                    const auto ids = _mm_srli_epi16(_mm_mullo_epi16(groups, shifts), 16 - Bits);
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst), ids);
                    if constexpr (Bits == 3) {
                        dst[8] = (word >> 24) & mask;
                        dst[9] = (word >> 27) & mask;
                    }
                    dst += perWord;
                }
                for (; i < fullWords; ++i)
                    expand(storage.words[i], perWord);
                if constexpr (remainder)
                    expand(storage.words[fullWords], remainder);
            } else if constexpr (Bits == 4) {
                const auto nibble = _mm_set1_epi8(15);
                for (unsigned i = 0; i < fullWords; i += 4) {
                    const auto words = _mm_loadu_si128(reinterpret_cast<const __m128i*>(&storage.words[i]));
                    const auto lo = _mm_and_si128(words, nibble);
                    const auto hi = _mm_and_si128(_mm_srli_epi16(words, 4), nibble);
                    const auto store = [&](const __m128i bytes) {
                        const auto zero = _mm_setzero_si128();
                        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst), _mm_unpacklo_epi8(bytes, zero));
                        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + 8), _mm_unpackhi_epi8(bytes, zero));
                        dst += 16;
                    };
                    store(_mm_unpacklo_epi8(lo, hi));
                    store(_mm_unpackhi_epi8(lo, hi));
                }
#endif
            } else if constexpr (Bits == 8) {
                unsigned word = 0;
#if defined(__SSE2__) || defined(_M_X64)
                const __m128i zero = _mm_setzero_si128();
                for (; word + 4 <= fullWords; word += 4) {
                    // Four words hold sixteen bytes: each byte is one index as a 16-bit lane.
                    const __m128i packed =
                        _mm_loadu_si128(reinterpret_cast<const __m128i*>(storage.words.data() + word));
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst), _mm_unpacklo_epi8(packed, zero));
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + 8), _mm_unpackhi_epi8(packed, zero));
                    dst += 16;
                }
#endif
                for (; word < fullWords; ++word)
                    expand(storage.words[word], perWord);
                if constexpr (remainder != 0)
                    expand(storage.words[fullWords], remainder);
            } else {
                for (unsigned word = 0; word < fullWords; ++word)
                    expand(storage.words[word], perWord);
                if constexpr (remainder != 0)
                    expand(storage.words[fullWords], remainder);
            }
            if (storage.palette.size() > mask)
                return true;
            uint16_t highest = 0;
            size_t at = 0;
#if defined(__SSE2__) || defined(_M_X64)
            {
                // Flipping the sign bit of 16-bit lanes makes the signed maximum order them as unsigned.
                const __m128i bias = _mm_set1_epi16(-32768);
                __m128i most = bias;
                for (; at + 8 <= kCells; at += 8)
                    most = _mm_max_epi16(
                        most, _mm_xor_si128(
                                  _mm_loadu_si128(reinterpret_cast<const __m128i*>(out.data() + at)), bias));
                alignas(16) int16_t lanes[8];
                _mm_store_si128(reinterpret_cast<__m128i*>(lanes), most);
                for (const int16_t lane : lanes)
                    highest = std::max(highest, static_cast<uint16_t>(static_cast<uint16_t>(lane) ^ 0x8000u));
            }
#endif
            for (; at < kCells; ++at)
                highest = std::max(highest, out[at]);
            return highest < storage.palette.size();
        }

        PersistentResolver gResolver = nullptr;

        bool NbtString(wire::Reader& r, std::string& out) {
            return r.ReadString(out);
        }

        bool SkipPayload(wire::Reader& r, uint8_t type, int depth);

        bool SkipCompound(wire::Reader& r, int depth) {
            for (;;) {
                uint8_t t = 0;
                if (!r.ReadByte(t))
                    return false;
                if (t == 0)
                    return true;
                std::string k;
                if (!NbtString(r, k) || !SkipPayload(r, t, depth + 1))
                    return false;
            }
        }

        bool SkipPayload(wire::Reader& r, uint8_t type, int depth) {
            if (depth > 32)
                return false;
            switch (type) {
            case 1: {
                uint8_t v;
                return r.ReadByte(v);
            }
            case 2: {
                uint16_t v;
                return r.ReadLE16(v);
            }
            case 3: {
                int32_t v;
                return r.ReadZigzag32(v);
            }
            case 4: {
                int64_t v;
                return r.ReadZigzag64(v);
            }
            case 5: {
                float v;
                return r.ReadLEFloat(v);
            }
            case 6: {
                for (int i = 0; i < 8; i++) {
                    uint8_t b;
                    if (!r.ReadByte(b))
                        return false;
                }
                return true;
            }
            case 7: {
                int32_t n;
                if (!r.ReadZigzag32(n) || n < 0)
                    return false;
                for (int32_t i = 0; i < n; i++) {
                    uint8_t b;
                    if (!r.ReadByte(b))
                        return false;
                }
                return true;
            }
            case 8: {
                std::string s;
                return NbtString(r, s);
            }
            case 9: {
                uint8_t e;
                int32_t n;
                if (!r.ReadByte(e) || !r.ReadZigzag32(n) || n < 0 || (n > 0 && e == 0))
                    return false;
                for (int32_t i = 0; i < n; i++)
                    if (!SkipPayload(r, e, depth + 1))
                        return false;
                return true;
            }
            case 10:
                return SkipCompound(r, depth);
            case 11: {
                int32_t n;
                if (!r.ReadZigzag32(n) || n < 0)
                    return false;
                for (int32_t i = 0; i < n; i++) {
                    int32_t v;
                    if (!r.ReadZigzag32(v))
                        return false;
                }
                return true;
            }
            case 12: {
                int32_t n;
                if (!r.ReadZigzag32(n) || n < 0)
                    return false;
                for (int32_t i = 0; i < n; i++) {
                    int64_t v;
                    if (!r.ReadZigzag64(v))
                        return false;
                }
                return true;
            }
            default:
                return false;
            }
        }

        bool ReadStates(wire::Reader& r, PersistentBlockState& out) {
            for (;;) {
                uint8_t t = 0;
                if (!r.ReadByte(t))
                    return false;
                if (t == 0)
                    return true;
                std::string key;
                if (!NbtString(r, key))
                    return false;
                if (t == 1) {
                    uint8_t v;
                    if (!r.ReadByte(v))
                        return false;
                    out.states.emplace_back(std::move(key), v != 0);
                } else if (t == 3) {
                    int32_t v;
                    if (!r.ReadZigzag32(v))
                        return false;
                    out.states.emplace_back(std::move(key), v);
                } else if (t == 8) {
                    std::string v;
                    if (!NbtString(r, v))
                        return false;
                    out.states.emplace_back(std::move(key), std::move(v));
                } else if (!SkipPayload(r, t, 1)) {
                    return false;
                }
            }
        }

        bool ReadPersistentEntry(wire::Reader& r, PersistentBlockState& out) {
            uint8_t root = 0;
            if (!r.ReadByte(root) || root != 10)
                return false;
            std::string rootName;
            if (!NbtString(r, rootName))
                return false;
            for (;;) {
                uint8_t t = 0;
                if (!r.ReadByte(t))
                    return false;
                if (t == 0)
                    return true;
                std::string k;
                if (!NbtString(r, k))
                    return false;
                if (k == "name" && t == 8) {
                    if (!NbtString(r, out.name))
                        return false;
                } else if (k == "states" && t == 10) {
                    if (!ReadStates(r, out))
                        return false;
                } else if (!SkipPayload(r, t, 1)) {
                    return false;
                }
            }
        }

        bool ParseStorage(wire::Reader& r, PaletteStorage& st, const char** err) {
            auto fail = [&](const char* m) {
                if (err)
                    *err = m;
                return false;
            };
            uint8_t hdr = 0;
            if (!r.ReadByte(hdr))
                return fail("storage header truncated");
            const bool runtimeFlag = (hdr & 1) != 0;
            unsigned bpb = hdr >> 1;
            if (!ValidBits(bpb))
                return fail("invalid bits-per-block");
            st.bitsPerBlock = static_cast<int>(bpb);
            const size_t nwords = WordCount(bpb);
            if (r.Remaining() / sizeof(uint32_t) < nwords)
                return fail("storage words truncated");
            st.words.resize(nwords);
            if constexpr (std::endian::native == std::endian::little) {
                if (nwords != 0)
                    std::memcpy(st.words.data(), r.Cursor(), nwords * sizeof(uint32_t));
                r.Skip(nwords * sizeof(uint32_t));
            } else {
                for (uint32_t& word : st.words)
                    r.ReadLE32(word);
            }
            const auto nbtAhead = [&]() {
                if (runtimeFlag)
                    return false;
                wire::Reader peek = r;
                int32_t n = 0;
                uint8_t first = 0;
                if (bpb != 0 && !peek.ReadZigzag32(n))
                    return false;
                return peek.ReadByte(first) && first == 10;
            };
            const bool persistent = nbtAhead();
            st.persistent = persistent;
            const auto readOne = [&](int32_t& value) {
                if (!persistent)
                    return r.ReadZigzag32(value);
                PersistentBlockState block;
                if (!ReadPersistentEntry(r, block) || !gResolver)
                    return false;
                value = gResolver(block);
                return true;
            };
            if (bpb == 0) {
                int32_t v = 0;
                if (!readOne(v))
                    return fail("uniform palette entry truncated");
                st.palette.assign(1, v);
                return true;
            }
            int32_t count = 0;
            if (!r.ReadZigzag32(count) || count <= 0 || count > 4096)
                return fail("bad palette size");
            st.palette.resize(static_cast<size_t>(count));
            for (int32_t i = 0; i < count; i++)
                if (!readOne(st.palette[static_cast<size_t>(i)]))
                    return fail("palette truncated");
            return true;
        }

    }

    void SetPersistentResolver(PersistentResolver resolver) {
        gResolver = resolver;
    }

    namespace {
        constexpr std::array<DimensionRange, 4> kDefaultDimensions{RangeOf(0), RangeOf(1), RangeOf(2),
                                                                   RangeOf(3)};
        auto gDimensions = kDefaultDimensions;
    }

    void ChunkCodec::ResetDimensions() {
        gDimensions = kDefaultDimensions;
    }

    void ChunkCodec::SetDimension(int id, int minY, int heightRange) {
        if (id < 0 || static_cast<size_t>(id) >= gDimensions.size() || heightRange <= 0)
            return;
        gDimensions[static_cast<size_t>(id)] = {minY, heightRange};
    }

    const DimensionRange& ChunkCodec::Dimension(int id) {
        return gDimensions[static_cast<size_t>(id) < gDimensions.size() ? static_cast<size_t>(id) : 0];
    }

    bool ChunkCodec::ParseSubChunk(const uint8_t* data, size_t size, SubChunkData& out, size_t& consumed,
                                   const char** err) {
        auto fail = [&](const char* m) {
            if (err)
                *err = m;
            return false;
        };
        wire::Reader r(data, size);
        uint8_t version = 0;
        if (!r.ReadByte(version))
            return fail("sub-chunk empty");
        out = SubChunkData{};
        out.version = version;
        if (version == 1) {
            PaletteStorage st;
            if (!ParseStorage(r, st, err))
                return false;
            out.storages.push_back(std::move(st));
        } else if (version == 8 || version == 9) {
            uint8_t n = 0;
            if (!r.ReadByte(n) || n > 8)
                return fail("bad storage count");
            if (version == 9) {
                int8_t y = 0;
                if (!r.ReadInt8(y))
                    return fail("y index truncated");
                out.hasYIndex = true;
                out.yIndex = y;
            }
            for (uint8_t i = 0; i < n; i++) {
                PaletteStorage st;
                if (!ParseStorage(r, st, err))
                    return false;
                out.storages.push_back(std::move(st));
            }
        } else {
            return fail("unknown sub-chunk version");
        }
        consumed = size - r.Remaining();
        return true;
    }

    bool ChunkCodec::ExpandIndices(const PaletteStorage& st, CellIndices& out) {
        if (st.palette.empty())
            return false;
        switch (st.bitsPerBlock) {
        case 0:
            out.fill(0);
            return true;
        case 1:
            return ExpandPackedIndices<1>(st, out);
        case 2:
            return ExpandPackedIndices<2>(st, out);
        case 3:
            return ExpandPackedIndices<3>(st, out);
        case 4:
            return ExpandPackedIndices<4>(st, out);
        case 5:
            return ExpandPackedIndices<5>(st, out);
        case 6:
            return ExpandPackedIndices<6>(st, out);
        case 8:
            return ExpandPackedIndices<8>(st, out);
        case 16:
            return ExpandPackedIndices<16>(st, out);
        default:
            return false;
        }
    }

    bool ChunkCodec::ParseBiomeStorage(const uint8_t* data, size_t size, size_t& consumed, BiomeCells& cells,
                                       bool havePrevious) {
        consumed = 0;
        if (!data || size == 0)
            return false;
        if (data[0] == 0xff) {
            if (!havePrevious)
                return false;
            consumed = 1;
            return true;
        }
        // Biome palette values are numeric IDs, not persistent block-state NBT.
        if (!(data[0] & 1))
            return false;
        const auto biomeId = [](int32_t biome) {
            return static_cast<uint8_t>(biome < 0 ? 0 : biome > 255 ? 1 : biome);
        };
        // A zero-bit runtime storage is just its header and one numeric ID.
        if (data[0] == 1) {
            wire::Reader value(data + 1, size - 1);
            int32_t biome = 0;
            if (!value.ReadZigzag32(biome))
                return false;
            cells.fill(biomeId(biome));
            consumed = size - value.Remaining();
            return true;
        }
        wire::Reader reader(data, size);
        PaletteStorage storage;
        if (!ParseStorage(reader, storage, nullptr))
            return false;
        CellIndices indices;
        if (!ExpandIndices(storage, indices))
            return false;
        std::ranges::transform(storage.palette, storage.palette.begin(), biomeId);
        for (size_t i = 0; i < cells.size(); ++i)
            cells[i] = static_cast<uint8_t>(storage.palette[indices[i]]);
        consumed = size - reader.Remaining();
        return true;
    }

    bool ChunkCodec::Expand(const PaletteStorage& st, CellIds& out) {
        CellIndices idx;
        if (!ExpandIndices(st, idx))
            return false;
        for (int i = 0; i < kCells; i++)
            out[static_cast<size_t>(i)] = st.palette[idx[static_cast<size_t>(i)]];
        return true;
    }

    unsigned ChunkCodec::BitsFor(size_t paletteSize) {
        for (const unsigned bits : {0u, 1u, 2u, 3u, 4u, 5u, 6u, 8u})
            if ((size_t{1} << bits) >= paletteSize)
                return bits;
        return 16;
    }

    namespace {
        template <unsigned Bits> void PackWords(uint8_t* dst, const uint16_t* indices) {
            if constexpr (Bits == 16 && std::endian::native == std::endian::little) {
                std::memcpy(dst, indices, kCells * sizeof(*indices));
                return;
            }
#if defined(__SSE2__) || defined(_M_X64)
            // These widths divide a word exactly. Combine adjacent indices
            // in wire order without crossing a padding boundary.
            if constexpr (Bits == 1 || Bits == 2 || Bits == 4 || Bits == 8) {
                const auto bytes = [](const uint16_t* p) {
                    return _mm_packus_epi16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(p)),
                                            _mm_loadu_si128(reinterpret_cast<const __m128i*>(p + 8)));
                };
                const auto pairs = [](__m128i v) {
                    return _mm_and_si128(_mm_or_si128(v, _mm_srli_epi16(v, 8 - Bits)),
                                         _mm_set1_epi16(Bits == 2 ? 15 : 255));
                };
                for (int i = 0; i < kCells; i += 32) {
                    const auto a = bytes(indices + i);
                    const auto b = bytes(indices + i + 16);
                    if constexpr (Bits == 1) {
                        const uint32_t word = uint32_t(_mm_movemask_epi8(_mm_slli_epi16(a, 7))) |
                                              (uint32_t(_mm_movemask_epi8(_mm_slli_epi16(b, 7))) << 16);
                        std::memcpy(dst, &word, 4);
                    } else if constexpr (Bits == 8) {
                        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst), a);
                        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + 16), b);
                    } else {
                        const auto joined = _mm_packus_epi16(pairs(a), pairs(b));
                        if constexpr (Bits == 4) {
                            _mm_storeu_si128(reinterpret_cast<__m128i*>(dst), joined);
                        } else {
                            const auto four = _mm_and_si128(_mm_or_si128(joined, _mm_srli_epi16(joined, 4)),
                                                            _mm_set1_epi16(255));
                            _mm_storel_epi64(reinterpret_cast<__m128i*>(dst), _mm_packus_epi16(four, four));
                        }
                    }
                    dst += 4 * Bits;
                }
                return;
            }
#endif
            constexpr unsigned perWord = 32 / Bits;
            const auto word = [&](unsigned count) {
                uint32_t packed = 0;
                for (unsigned k = 0; k < count; k++)
                    packed |= static_cast<uint32_t>(*indices++) << (k * Bits);
                for (int b = 0; b < 4; b++)
                    *dst++ = static_cast<uint8_t>(packed >> (8 * b));
            };
            unsigned w = 0;
#if defined(__SSE2__) || defined(_M_X64)
            if constexpr (Bits == 3 || Bits == 5 || Bits == 6) {
                // Four padded words in parallel. Each multiply-add joins two
                // indices. The intermediate pair needs at most 12 bits.
                const auto group = [](const uint16_t* p) {
                    const auto row = [&](unsigned i) {
                        return _mm_loadl_epi64(reinterpret_cast<const __m128i*>(p + i * perWord));
                    };
                    const auto weights = _mm_set1_epi32(1 | (1 << (16 + Bits)));
                    const auto lo = _mm_madd_epi16(_mm_unpacklo_epi64(row(0), row(1)), weights);
                    const auto hi = _mm_madd_epi16(_mm_unpacklo_epi64(row(2), row(3)), weights);
                    const auto pairs = _mm_packs_epi32(lo, hi);
                    return _mm_madd_epi16(pairs, _mm_set1_epi32(1 | (1 << (16 + 2 * Bits))));
                };
                for (; w + 4 <= kCells / perWord; w += 4) {
                    auto packed = group(indices);
                    if constexpr (Bits == 3)
                        packed = _mm_or_si128(packed, _mm_slli_epi32(group(indices + 4), 12));
                    const auto tail = [&](unsigned i) {
                        const auto* p = indices + i * perWord;
                        if constexpr (Bits == 6)
                            return int(p[4]);
                        else
                            return p[perWord - 2] | (p[perWord - 1] << Bits);
                    };
                    const auto last = _mm_set_epi32(tail(3), tail(2), tail(1), tail(0));
                    packed = _mm_or_si128(packed, _mm_slli_epi32(last, Bits == 5 ? 20 : 24));
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst), packed);
                    indices += 4 * perWord;
                    dst += 16;
                }
            }
#endif
            for (; w < kCells / perWord; ++w)
                word(perWord);
            if constexpr (kCells % perWord != 0)
                word(kCells % perWord);
        }
    }

    void ChunkCodec::PackIndices(std::vector<uint8_t>& out, const CellIndices& indices, unsigned bits) {
        const size_t at = out.size();
        out.resize(at + WordCount(bits) * 4);
        uint8_t* dst = out.data() + at;
        switch (bits) {
        case 1:
            return PackWords<1>(dst, indices.data());
        case 2:
            return PackWords<2>(dst, indices.data());
        case 3:
            return PackWords<3>(dst, indices.data());
        case 4:
            return PackWords<4>(dst, indices.data());
        case 5:
            return PackWords<5>(dst, indices.data());
        case 6:
            return PackWords<6>(dst, indices.data());
        case 8:
            return PackWords<8>(dst, indices.data());
        case 16:
            return PackWords<16>(dst, indices.data());
        default:
            return;
        }
    }

    namespace {
        ChunkCodec::WireCells OneValue(uint16_t value) {
            // Nobody reads the indices of a palette with one value.
            ChunkCodec::WireCells wire;
            wire.palette.push_back(value);
            return wire;
        }

        ChunkCodec::WireCells IndexPlain(const uint16_t* cells) {
            ChunkCodec::WireCells wire;
            auto* slotOf = detail::CellPaletteScratch();
            // No allocations while the shared lookup is populated.
            uint16_t values[kCells];
            int16_t used = 0;
            for (int i = 0; i < kCells; ++i) {
                const uint16_t value = cells[SwapOrder(i)];
                auto& slot = slotOf[value];
                if (slot < 0) {
                    slot = used;
                    values[used++] = value;
                }
                wire.indices[static_cast<size_t>(i)] = static_cast<uint16_t>(slot);
            }
            for (int i = 0; i < used; ++i)
                slotOf[values[i]] = -1;
            wire.palette.assign(values, values + used);
            return wire;
        }

        // Every byte stands for another value.
        template <class ValueOf> ChunkCodec::WireCells IndexBytes(const uint8_t* cells, ValueOf&& valueOf) {
            ChunkCodec::WireCells wire;
            std::array<int16_t, 256> slotOf;
            slotOf.fill(-1);
            // If each horizontal layer has a single index, the first
            // wire column defines the complete first-occurrence order.
            int layer = 0;
            for (; layer < 16; ++layer) {
                const auto* row = cells + layer * 256;
                if (row[0] != row[255] || std::memcmp(row, row + 1, 255))
                    break;
            }
            if (layer == 16) {
                for (int y = 0; y < 16; ++y) {
                    const auto id = cells[y * 256];
                    if (slotOf[id] < 0) {
                        slotOf[id] = static_cast<int16_t>(wire.palette.size());
                        wire.palette.push_back(valueOf(id));
                    }
                    wire.indices[y] = static_cast<uint16_t>(slotOf[id]);
                }
                for (size_t n = 16; n < kCells; n *= 2)
                    std::memcpy(wire.indices.data() + n, wire.indices.data(), n * sizeof(uint16_t));
                return wire;
            }
            uint16_t* out = wire.indices.data();
            for (int x = 0; x < 16; x++)
                for (int z = 0; z < 16; z++, out += 16) {
                    const uint8_t* column = cells + CellIndex(x, 0, z);
                    int known = 0;
                    for (int y = 0; y < 16; y++) {
                        const int slot = slotOf[column[y << 8]];
                        known |= slot;
                        out[y] = static_cast<uint16_t>(slot);
                    }
                    if (known >= 0)
                        continue;
                    for (int y = 0; y < 16; y++) {
                        const uint8_t cell = column[y << 8];
                        if (slotOf[cell] < 0) {
                            slotOf[cell] = static_cast<int16_t>(wire.palette.size());
                            wire.palette.push_back(valueOf(cell));
                        }
                        out[y] = static_cast<uint16_t>(slotOf[cell]);
                    }
                }
            return wire;
        }

        void WriteUniform(std::vector<uint8_t>& out, int32_t entry) {
            out.push_back(1);
            wire::WriteZigzag32(out, entry);
        }

        template <class Entry>
        void WritePalette(std::vector<uint8_t>& out, const ChunkCodec::CellIndices& indices, size_t size,
                          Entry&& entry) {
            const unsigned bits = ChunkCodec::BitsFor(size);
            out.push_back(static_cast<uint8_t>((bits << 1) | 1));
            ChunkCodec::PackIndices(out, indices, bits);
            if (bits != 0)
                wire::WriteZigzag32(out, static_cast<int32_t>(size));
            for (size_t i = 0; i < size; i++)
                wire::WriteZigzag32(out, entry(i));
        }

    }

    ChunkCodec::WireCells ChunkCodec::ToWire(const Cells16& cells, uint16_t uniform) {
        if (cells.Empty())
            return OneValue(uniform);
        if (const uint16_t* plain = cells.Plain())
            return IndexPlain(plain);
        return IndexBytes(cells.Indices(), [palette = cells.Palette().data()](uint8_t cell) {
            return palette[cell];
        });
    }

    ChunkCodec::WireCells ChunkCodec::BiomesToWire(const ChunkSection& section) {
        if (!section.biomes)
            return OneValue(section.uniformBiome);
        if (section.biomeSize == 256) {
            WireCells wire;
            std::array<int16_t, 256> slots;
            slots.fill(-1);
            for (int x = 0; x < 16; ++x)
                for (int z = 0; z < 16; ++z) {
                    const auto value = section.biomes[CellIndex(x, 0, z)];
                    auto& slot = slots[value];
                    if (slot < 0) {
                        slot = static_cast<int16_t>(wire.palette.size());
                        wire.palette.push_back(value);
                    }
                    std::fill_n(wire.indices.data() + WireIndex(x, 0, z), 16, static_cast<uint16_t>(slot));
                }
            return wire;
        }
        if (section.biomeSize == 64) {
            WireCells wire;
            std::array<int16_t, 256> slots;
            slots.fill(-1);
            // Visit samples in first-occurrence wire order. Replicate each
            // finished column and X slice without redoing palette lookups.
            for (int x = 0; x < 16; x += 4) {
                auto* slice = wire.indices.data() + x * 256;
                for (int z = 0; z < 16; z += 4) {
                    auto* column = slice + z * 16;
                    for (int y = 0; y < 16; y += 4) {
                        const auto value = section.Biome(CellIndex(x, y, z));
                        auto& slot = slots[value];
                        if (slot < 0) {
                            slot = static_cast<int16_t>(wire.palette.size());
                            wire.palette.push_back(value);
                        }
                        std::fill_n(column + y, 4, static_cast<uint16_t>(slot));
                    }
                    for (int i = 1; i < 4; ++i)
                        std::memcpy(column + i * 16, column, 16 * sizeof(*column));
                }
                for (int i = 1; i < 4; ++i)
                    std::memcpy(slice + i * 256, slice, 256 * sizeof(*slice));
            }
            return wire;
        }
        return IndexBytes(section.biomes.get(), [](uint8_t biome) -> uint16_t {
            return biome;
        });
    }

    void ChunkCodec::WriteSubChunk(std::vector<uint8_t>& out, int yIndex, const SectionBlocks& section,
                                   NetworkId networkId) {
        out.push_back(9);
        out.push_back(section.liquid.Empty() ? 1 : 2);
        out.push_back(static_cast<uint8_t>(static_cast<int8_t>(yIndex)));
        const auto layer = [&](const Cells16& cells, uint16_t uniform) {
            if (cells.Empty())
                return WriteUniform(out, networkId(uniform));
            const WireCells wire = ToWire(cells, uniform);
            WritePalette(out, wire.indices, wire.palette.size(), [&](size_t i) {
                return networkId(wire.palette[i]);
            });
        };
        layer(section.blocks, section.uniform);
        if (!section.liquid.Empty())
            layer(section.liquid, 0);
    }

    void ChunkCodec::WriteBiomes(std::vector<uint8_t>& out, const ChunkSection& section) {
        if (!section.biomes)
            return WriteUniform(out, section.uniformBiome);
        const WireCells wire = BiomesToWire(section);
        WritePalette(out, wire.indices, wire.palette.size(), [&](size_t i) {
            return static_cast<int32_t>(wire.palette[i]);
        });
    }

    void ChunkCodec::WriteStorage(std::vector<uint8_t>& out, const CellIds& cells) {
        std::vector<int32_t> palette;
        std::map<int32_t, uint16_t> lookup;
        CellIndices indices;
        for (size_t i = 0; i < cells.size(); i++) {
            const auto [it, added] = lookup.try_emplace(cells[i], static_cast<uint16_t>(palette.size()));
            if (added)
                palette.push_back(cells[i]);
            indices[i] = it->second;
        }
        WritePalette(out, indices, palette.size(), [&](size_t i) {
            return palette[i];
        });
    }

    bool ChunkCodec::ParseColumn(const uint8_t* data, size_t size, uint32_t count, int firstSubY, int slots,
                                 std::vector<std::pair<int, SubChunkData>>& out, size_t& consumed,
                                 const char** err) {
        out.clear();
        consumed = 0;

        if (slots < 0 || (count != 0 && (!data || size == 0))) {
            if (err)
                *err = "inline subchunk count exceeds dimension height";
            return false;
        }
        std::vector<std::pair<int, SubChunkData>> parsed;
        size_t offset = 0;
        int nextY = firstSubY;

        const int loY = std::min(firstSubY, -4);
        const int hiY = std::max(firstSubY + slots, 20);
        uint32_t read = 0;
        while (offset < size && static_cast<int>(parsed.size()) < (hiY - loY)) {

            const uint8_t version = data[offset];
            if (version != 1 && version != 8 && version != 9)
                break;

            const bool counted = read < count;
            if (!counted && version == 1)
                break;
            SubChunkData sc;
            size_t used = 0;
            if (!ParseSubChunk(data + offset, size - offset, sc, used, err)) {
                if (counted)
                    return false;
                break;
            }
            if (!counted && (sc.storages.empty() || (sc.hasYIndex && sc.yIndex != nextY)))
                break;
            ++read;
            int64_t y;
            if (sc.hasYIndex) {
                y = sc.yIndex;
                nextY = static_cast<int>(y) + 1;
            } else {
                y = nextY++;
            }
            offset += used;

            if (y > std::numeric_limits<int>::max() || y < loY || y >= static_cast<int64_t>(hiY))
                continue;
            if (std::ranges::any_of(parsed, [y](const auto& entry) {
                    return entry.first == y;
                }))
                continue;
            parsed.emplace_back(static_cast<int>(y), std::move(sc));
        }
        if (parsed.empty() && count > 0) {
            if (err)
                *err = "inline subchunk count exceeds dimension height";
            return false;
        }
        out = std::move(parsed);
        consumed = offset;
        return true;
    }

}
