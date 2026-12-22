#include "video/image.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <fstream>

namespace recca {

namespace {

const std::uint8_t kPngSignature[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};

void set_error(std::string* error, const std::string& text) {
    if (error != nullptr) {
        *error = text;
    }
}

std::uint32_t crc32_update(std::uint32_t crc, const std::uint8_t* data, std::size_t size) {
    static std::array<std::uint32_t, 256> table{};
    static bool ready = false;
    if (!ready) {
        for (std::uint32_t i = 0; i < 256u; ++i) {
            std::uint32_t c = i;
            for (int bit = 0; bit < 8; ++bit) {
                c = (c & 1u) != 0u ? (0xEDB88320u ^ (c >> 1u)) : (c >> 1u);
            }
            table[i] = c;
        }
        ready = true;
    }
    for (std::size_t i = 0; i < size; ++i) {
        crc = table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8u);
    }
    return crc;
}

std::uint32_t adler32(const std::uint8_t* data, std::size_t size) {
    std::uint32_t a = 1;
    std::uint32_t b = 0;
    for (std::size_t i = 0; i < size; ++i) {
        a = (a + data[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16u) | a;
}

void put_be32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value >> 24u));
    out.push_back(static_cast<std::uint8_t>(value >> 16u));
    out.push_back(static_cast<std::uint8_t>(value >> 8u));
    out.push_back(static_cast<std::uint8_t>(value));
}

void put_chunk(std::vector<std::uint8_t>& out, const char type[4],
               const std::vector<std::uint8_t>& data) {
    put_be32(out, static_cast<std::uint32_t>(data.size()));
    const std::size_t type_start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    const std::uint32_t crc = crc32_update(0xFFFFFFFFu, out.data() + type_start,
                                         4u + data.size()) ^ 0xFFFFFFFFu;
    put_be32(out, crc);
}

bool read_be32(const std::uint8_t* data, std::size_t size, std::size_t& pos,
               std::uint32_t& value) {
    if (pos + 4u > size) {
        return false;
    }
    value = (static_cast<std::uint32_t>(data[pos]) << 24u)
        | (static_cast<std::uint32_t>(data[pos + 1u]) << 16u)
        | (static_cast<std::uint32_t>(data[pos + 2u]) << 8u)
        | static_cast<std::uint32_t>(data[pos + 3u]);
    pos += 4u;
    return true;
}

struct BitReader {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
    std::size_t bit = 0;

    bool read(unsigned count, unsigned& value) {
        if (bit + count > size * 8u) {
            return false;
        }
        value = 0;
        for (unsigned i = 0; i < count; ++i) {
            const std::size_t index = bit + i;
            const unsigned b = (data[index >> 3u] >> (index & 7u)) & 1u;
            value |= b << i;
        }
        bit += count;
        return true;
    }

    bool align_byte() {
        const std::size_t next = (bit + 7u) & ~static_cast<std::size_t>(7u);
        if (next > size * 8u) {
            return false;
        }
        bit = next;
        return true;
    }

    bool read_bytes(std::size_t count, const std::uint8_t*& ptr) {
        if ((bit & 7u) != 0u || bit / 8u + count > size) {
            return false;
        }
        ptr = data + bit / 8u;
        bit += count * 8u;
        return true;
    }
};

struct Huffman {
    std::array<unsigned, 16> counts{};
    std::vector<unsigned> symbols;

    bool build(const std::vector<unsigned>& lengths, unsigned max_symbols) {
        counts.fill(0);
        for (unsigned i = 0; i < max_symbols; ++i) {
            if (lengths[i] > 15u) {
                return false;
            }
            ++counts[lengths[i]];
        }
        if (counts[0] == max_symbols) {
            symbols.clear();
            return false;
        }
        std::array<unsigned, 16> offsets{};
        unsigned total = 0;
        for (unsigned len = 1; len <= 15u; ++len) {
            offsets[len] = total;
            total += counts[len];
        }
        symbols.assign(total, 0u);
        for (unsigned sym = 0; sym < max_symbols; ++sym) {
            const unsigned len = lengths[sym];
            if (len != 0u) {
                symbols[offsets[len]++] = sym;
            }
        }
        unsigned left = 1;
        for (unsigned len = 1; len <= 15u; ++len) {
            left <<= 1u;
            if (counts[len] > left) {
                return false;
            }
            left -= counts[len];
        }
        return true;
    }

    bool decode(BitReader& reader, unsigned& symbol) const {
        unsigned code = 0;
        unsigned first = 0;
        unsigned index = 0;
        for (unsigned len = 1; len <= 15u; ++len) {
            unsigned b = 0;
            if (!reader.read(1u, b)) {
                return false;
            }
            code |= b;
            const unsigned count = counts[len];
            if (code >= first && code - first < count) {
                symbol = symbols[index + (code - first)];
                return true;
            }
            index += count;
            first = (first + count) << 1u;
            code <<= 1u;
        }
        return false;
    }
};

bool inflate_zlib(const std::vector<std::uint8_t>& input, std::size_t expected_size,
                  std::vector<std::uint8_t>& output, std::string& error) {
    if (input.size() < 6u) {
        error = "PNG zlib stream is too short";
        return false;
    }
    const unsigned cmf = input[0];
    const unsigned flg = input[1];
    if ((cmf & 0x0Fu) != 8u || ((cmf << 8u) + flg) % 31u != 0u) {
        error = "PNG has an invalid zlib header";
        return false;
    }
    if ((flg & 0x20u) != 0u) {
        error = "PNG zlib preset dictionary is not supported";
        return false;
    }
    const std::size_t body_size = input.size() - 6u;
    BitReader reader{input.data() + 2u, body_size, 0u};
    output.clear();
    if (expected_size < 64u * 1024u * 1024u) {
        output.reserve(expected_size);
    }

    bool final_block = false;
    while (!final_block) {
        unsigned final_bit = 0;
        unsigned type = 0;
        if (!reader.read(1u, final_bit) || !reader.read(2u, type)) {
            error = "PNG zlib stream is truncated";
            return false;
        }
        final_block = final_bit != 0u;
        if (type == 0u) {
            if (!reader.align_byte()) {
                error = "PNG zlib stored block is truncated";
                return false;
            }
            const std::uint8_t* header = nullptr;
            if (!reader.read_bytes(4u, header)) {
                error = "PNG zlib stored block header is missing";
                return false;
            }
            const unsigned len = static_cast<unsigned>(header[0])
                | (static_cast<unsigned>(header[1]) << 8u);
            const unsigned nlen = static_cast<unsigned>(header[2])
                | (static_cast<unsigned>(header[3]) << 8u);
            if ((len ^ 0xFFFFu) != nlen) {
                error = "PNG zlib stored block length check failed";
                return false;
            }
            const std::uint8_t* block = nullptr;
            if (!reader.read_bytes(len, block)) {
                error = "PNG zlib stored block is truncated";
                return false;
            }
            output.insert(output.end(), block, block + len);
        } else if (type == 1u || type == 2u) {
            Huffman lit;
            Huffman dist;
            if (type == 1u) {
                std::vector<unsigned> lit_lengths(288u, 8u);
                for (unsigned i = 144u; i < 256u; ++i) {
                    lit_lengths[i] = 9u;
                }
                for (unsigned i = 256u; i < 280u; ++i) {
                    lit_lengths[i] = 7u;
                }
                std::vector<unsigned> dist_lengths(32u, 5u);
                if (!lit.build(lit_lengths, 288u) || !dist.build(dist_lengths, 32u)) {
                    error = "PNG zlib fixed Huffman table failed";
                    return false;
                }
            } else {
                unsigned hlit = 0;
                unsigned hdist = 0;
                unsigned hclen = 0;
                if (!reader.read(5u, hlit) || !reader.read(5u, hdist)
                    || !reader.read(4u, hclen)) {
                    error = "PNG zlib dynamic block header is truncated";
                    return false;
                }
                hlit += 257u;
                hdist += 1u;
                hclen += 4u;
                if (hlit > 286u || hdist > 30u) {
                    error = "PNG zlib dynamic block has invalid table sizes";
                    return false;
                }
                static const unsigned order[19] = {
                    16u, 17u, 18u, 0u, 8u, 7u, 9u, 6u, 10u, 5u, 11u, 4u, 12u, 3u, 13u, 2u, 14u, 1u, 15u
                };
                std::vector<unsigned> code_lengths(19u, 0u);
                for (unsigned i = 0; i < hclen; ++i) {
                    unsigned value = 0;
                    if (!reader.read(3u, value)) {
                        error = "PNG zlib code-length table is truncated";
                        return false;
                    }
                    code_lengths[order[i]] = value;
                }
                Huffman code_huff;
                if (!code_huff.build(code_lengths, 19u)) {
                    error = "PNG zlib code-length Huffman table is invalid";
                    return false;
                }
                std::vector<unsigned> lengths;
                lengths.reserve(hlit + hdist);
                while (lengths.size() < hlit + hdist) {
                    unsigned symbol = 0;
                    if (!code_huff.decode(reader, symbol)) {
                        error = "PNG zlib code-length symbol is invalid";
                        return false;
                    }
                    if (symbol < 16u) {
                        lengths.push_back(symbol);
                    } else if (symbol == 16u) {
                        if (lengths.empty()) {
                            error = "PNG zlib repeat has no previous length";
                            return false;
                        }
                        unsigned extra = 0;
                        if (!reader.read(2u, extra)) {
                            error = "PNG zlib repeat is truncated";
                            return false;
                        }
                        for (unsigned i = 0; i < 3u + extra; ++i) {
                            lengths.push_back(lengths.back());
                        }
                    } else if (symbol == 17u) {
                        unsigned extra = 0;
                        if (!reader.read(3u, extra)) {
                            error = "PNG zlib zero repeat is truncated";
                            return false;
                        }
                        for (unsigned i = 0; i < 3u + extra; ++i) {
                            lengths.push_back(0u);
                        }
                    } else if (symbol == 18u) {
                        unsigned extra = 0;
                        if (!reader.read(7u, extra)) {
                            error = "PNG zlib zero repeat is truncated";
                            return false;
                        }
                        for (unsigned i = 0; i < 11u + extra; ++i) {
                            lengths.push_back(0u);
                        }
                    } else {
                        error = "PNG zlib code-length symbol is out of range";
                        return false;
                    }
                }
                if (lengths.size() != hlit + hdist) {
                    error = "PNG zlib code-length table overflows";
                    return false;
                }
                std::vector<unsigned> lit_lengths(lengths.begin(), lengths.begin() + hlit);
                std::vector<unsigned> dist_lengths(lengths.begin() + hlit, lengths.end());
                if (!lit.build(lit_lengths, hlit)) {
                    error = "PNG zlib literal table is invalid";
                    return false;
                }
                if (!dist.build(dist_lengths, hdist)) {
                    error = "PNG zlib distance table is invalid";
                    return false;
                }
            }

            static const unsigned length_base[29] = {
                3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u, 13u, 15u, 17u, 19u, 23u, 27u,
                31u, 35u, 43u, 51u, 59u, 67u, 83u, 99u, 115u, 131u, 163u, 195u, 227u, 258u
            };
            static const unsigned length_extra[29] = {
                0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 1u, 1u, 1u, 1u, 2u, 2u, 2u,
                2u, 3u, 3u, 3u, 3u, 4u, 4u, 4u, 4u, 5u, 5u, 5u, 5u, 0u
            };
            static const unsigned dist_base[30] = {
                1u, 2u, 3u, 4u, 5u, 7u, 9u, 13u, 17u, 25u, 33u, 49u, 65u, 97u, 129u,
                193u, 257u, 385u, 513u, 769u, 1025u, 1537u, 2049u, 3073u, 4097u,
                6145u, 8193u, 12289u, 16385u, 24577u
            };
            static const unsigned dist_extra[30] = {
                0u, 0u, 0u, 0u, 1u, 1u, 2u, 2u, 3u, 3u, 4u, 4u, 5u, 5u, 6u,
                6u, 7u, 7u, 8u, 8u, 9u, 9u, 10u, 10u, 11u, 11u, 12u, 12u, 13u, 13u
            };
            for (;;) {
                unsigned symbol = 0;
                if (!lit.decode(reader, symbol)) {
                    error = "PNG zlib literal/length symbol is invalid";
                    return false;
                }
                if (symbol < 256u) {
                    output.push_back(static_cast<std::uint8_t>(symbol));
                    if (output.size() > 64u * 1024u * 1024u) {
                        error = "PNG image is too large";
                        return false;
                    }
                } else if (symbol == 256u) {
                    break;
                } else if (symbol <= 285u) {
                    const unsigned index = symbol - 257u;
                    unsigned extra = 0;
                    if (!reader.read(length_extra[index], extra)) {
                        error = "PNG zlib length code is truncated";
                        return false;
                    }
                    const unsigned length = length_base[index] + extra;
                    unsigned dist_symbol = 0;
                    if (!dist.decode(reader, dist_symbol) || dist_symbol >= 30u) {
                        error = "PNG zlib distance symbol is invalid";
                        return false;
                    }
                    unsigned dist_extra_value = 0;
                    if (!reader.read(dist_extra[dist_symbol], dist_extra_value)) {
                        error = "PNG zlib distance code is truncated";
                        return false;
                    }
                    const std::size_t distance = dist_base[dist_symbol] + dist_extra_value;
                    if (distance == 0u || distance > output.size()) {
                        error = "PNG zlib distance points before the output";
                        return false;
                    }
                    for (unsigned i = 0; i < length; ++i) {
                        output.push_back(output[output.size() - distance]);
                    }
                    if (output.size() > 64u * 1024u * 1024u) {
                        error = "PNG image is too large";
                        return false;
                    }
                } else {
                    error = "PNG zlib length symbol is out of range";
                    return false;
                }
            }
        } else {
            error = "PNG zlib block type is invalid";
            return false;
        }
    }

    const std::uint32_t expected_adler =
        (static_cast<std::uint32_t>(input[input.size() - 4u]) << 24u)
        | (static_cast<std::uint32_t>(input[input.size() - 3u]) << 16u)
        | (static_cast<std::uint32_t>(input[input.size() - 2u]) << 8u)
        | static_cast<std::uint32_t>(input[input.size() - 1u]);
    if (output.size() != expected_size) {
        error = "PNG decompressed size does not match the image dimensions";
        return false;
    }
    if (adler32(output.data(), output.size()) != expected_adler) {
        error = "PNG zlib checksum mismatch";
        return false;
    }
    return true;
}

std::uint8_t paeth(std::uint8_t a, std::uint8_t b, std::uint8_t c) {
    const int p = static_cast<int>(a) + static_cast<int>(b) - static_cast<int>(c);
    const int pa = std::abs(p - static_cast<int>(a));
    const int pb = std::abs(p - static_cast<int>(b));
    const int pc = std::abs(p - static_cast<int>(c));
    if (pa <= pb && pa <= pc) {
        return a;
    }
    if (pb <= pc) {
        return b;
    }
    return c;
}

} // namespace

bool encode_png(const Image& image, std::vector<std::uint8_t>& out, std::string* error) {
    if (image.width <= 0 || image.height <= 0
        || image.rgba.size() != image.pixel_count() * 4u) {
        set_error(error, "cannot encode an empty or malformed image");
        return false;
    }
    const std::size_t row_bytes = static_cast<std::size_t>(image.width) * 4u + 1u;
    std::vector<std::uint8_t> raw;
    raw.reserve(row_bytes * static_cast<std::size_t>(image.height));
    for (int y = 0; y < image.height; ++y) {
        raw.push_back(0u);
        const std::uint8_t* row = image.pixel(0, y);
        raw.insert(raw.end(), row, row + static_cast<std::size_t>(image.width) * 4u);
    }

    std::vector<std::uint8_t> zlib;
    zlib.reserve(raw.size() + raw.size() / 65535u * 5u + 16u);
    zlib.push_back(0x78u);
    zlib.push_back(0x01u);
    std::size_t pos = 0;
    do {
        const std::size_t remaining = raw.size() - pos;
        const std::size_t chunk = std::min<std::size_t>(remaining, 65535u);
        const bool last = pos + chunk == raw.size();
        zlib.push_back(last ? 0x01u : 0x00u);
        zlib.push_back(static_cast<std::uint8_t>(chunk & 0xFFu));
        zlib.push_back(static_cast<std::uint8_t>((chunk >> 8u) & 0xFFu));
        zlib.push_back(static_cast<std::uint8_t>((~chunk) & 0xFFu));
        zlib.push_back(static_cast<std::uint8_t>(((~chunk) >> 8u) & 0xFFu));
        if (chunk != 0u) {
            zlib.insert(zlib.end(), raw.begin() + static_cast<std::ptrdiff_t>(pos),
                        raw.begin() + static_cast<std::ptrdiff_t>(pos + chunk));
        }
        pos += chunk;
    } while (pos < raw.size());
    put_be32(zlib, adler32(raw.data(), raw.size()));

    out.clear();
    out.insert(out.end(), kPngSignature, kPngSignature + 8u);
    std::vector<std::uint8_t> ihdr;
    put_be32(ihdr, static_cast<std::uint32_t>(image.width));
    put_be32(ihdr, static_cast<std::uint32_t>(image.height));
    ihdr.push_back(8u);  // bit depth
    ihdr.push_back(6u);  // RGBA
    ihdr.push_back(0u);  // compression
    ihdr.push_back(0u);  // filter
    ihdr.push_back(0u);  // interlace
    put_chunk(out, "IHDR", ihdr);
    put_chunk(out, "IDAT", zlib);
    put_chunk(out, "IEND", {});
    return true;
}

bool decode_png(const std::uint8_t* data, std::size_t size, Image& out, std::string* error) {
    if (data == nullptr || size < 8u
        || std::memcmp(data, kPngSignature, 8u) != 0) {
        set_error(error, "not a PNG file");
        return false;
    }
    std::size_t pos = 8u;
    bool have_header = false;
    int width = 0;
    int height = 0;
    unsigned color_type = 0;
    unsigned bit_depth = 0;
    std::vector<std::uint8_t> palette;
    std::vector<std::uint8_t> transparency;
    std::vector<std::uint8_t> compressed;
    bool have_end = false;
    while (pos < size) {
        std::uint32_t chunk_length = 0;
        if (!read_be32(data, size, pos, chunk_length)) {
            set_error(error, "PNG chunk header is truncated");
            return false;
        }
        if (chunk_length > size - pos || size - pos - chunk_length < 8u) {
            set_error(error, "PNG chunk is truncated");
            return false;
        }
        const char* type = reinterpret_cast<const char*>(data + pos);
        const std::uint8_t* payload = data + pos + 4u;
        const std::uint32_t expected_crc =
            (static_cast<std::uint32_t>(data[pos + 4u + chunk_length]) << 24u)
            | (static_cast<std::uint32_t>(data[pos + 5u + chunk_length]) << 16u)
            | (static_cast<std::uint32_t>(data[pos + 6u + chunk_length]) << 8u)
            | static_cast<std::uint32_t>(data[pos + 7u + chunk_length]);
        const std::uint32_t actual_crc =
            crc32_update(0xFFFFFFFFu, data + pos, 4u + chunk_length) ^ 0xFFFFFFFFu;
        if (actual_crc != expected_crc) {
            set_error(error, "PNG chunk checksum mismatch");
            return false;
        }
        pos += 8u + chunk_length;
        if (std::memcmp(type, "IHDR", 4u) == 0) {
            if (have_header || chunk_length != 13u) {
                set_error(error, "PNG has an invalid IHDR chunk");
                return false;
            }
            width = static_cast<int>((static_cast<std::uint32_t>(payload[0]) << 24u)
                | (static_cast<std::uint32_t>(payload[1]) << 16u)
                | (static_cast<std::uint32_t>(payload[2]) << 8u)
                | static_cast<std::uint32_t>(payload[3]));
            height = static_cast<int>((static_cast<std::uint32_t>(payload[4]) << 24u)
                | (static_cast<std::uint32_t>(payload[5]) << 16u)
                | (static_cast<std::uint32_t>(payload[6]) << 8u)
                | static_cast<std::uint32_t>(payload[7]));
            bit_depth = payload[8];
            color_type = payload[9];
            if (width <= 0 || height <= 0 || width > 8192 || height > 8192) {
                set_error(error, "PNG dimensions are out of range");
                return false;
            }
            if (bit_depth != 8u) {
                set_error(error, "PNG bit depth other than 8 is not supported");
                return false;
            }
            if (color_type != 0u && color_type != 2u && color_type != 3u
                && color_type != 4u && color_type != 6u) {
                set_error(error, "PNG color type is not supported");
                return false;
            }
            if (payload[10] != 0u || payload[11] != 0u || payload[12] != 0u) {
                set_error(error, "PNG compression, filter or interlace is not supported");
                return false;
            }
            have_header = true;
        } else if (std::memcmp(type, "PLTE", 4u) == 0) {
            if (chunk_length == 0u || chunk_length % 3u != 0u || chunk_length > 768u) {
                set_error(error, "PNG palette is invalid");
                return false;
            }
            palette.assign(payload, payload + chunk_length);
        } else if (std::memcmp(type, "tRNS", 4u) == 0) {
            transparency.assign(payload, payload + chunk_length);
        } else if (std::memcmp(type, "IDAT", 4u) == 0) {
            compressed.insert(compressed.end(), payload, payload + chunk_length);
        } else if (std::memcmp(type, "IEND", 4u) == 0) {
            have_end = true;
            break;
        }
    }
    if (!have_header || !have_end || compressed.empty()) {
        set_error(error, "PNG is missing required chunks");
        return false;
    }
    if (color_type == 3u && palette.empty()) {
        set_error(error, "indexed PNG is missing a palette");
        return false;
    }
    unsigned bytes_per_pixel = 0;
    switch (color_type) {
    case 0u: bytes_per_pixel = 1u; break;
    case 2u: bytes_per_pixel = 3u; break;
    case 3u: bytes_per_pixel = 1u; break;
    case 4u: bytes_per_pixel = 2u; break;
    case 6u: bytes_per_pixel = 4u; break;
    default: break;
    }
    const std::size_t stride = static_cast<std::size_t>(width) * bytes_per_pixel;
    const std::size_t expected = (stride + 1u) * static_cast<std::size_t>(height);
    std::vector<std::uint8_t> raw;
    std::string inflate_error;
    if (!inflate_zlib(compressed, expected, raw, inflate_error)) {
        set_error(error, inflate_error);
        return false;
    }
    std::vector<std::uint8_t> unfiltered(stride * static_cast<std::size_t>(height), 0u);
    for (int y = 0; y < height; ++y) {
        const std::size_t row_start = static_cast<std::size_t>(y) * (stride + 1u);
        const std::uint8_t filter = raw[row_start];
        const std::uint8_t* source = raw.data() + row_start + 1u;
        std::uint8_t* dest = unfiltered.data() + static_cast<std::size_t>(y) * stride;
        const std::uint8_t* previous = y > 0
            ? unfiltered.data() + static_cast<std::size_t>(y - 1) * stride : nullptr;
        for (std::size_t x = 0; x < stride; ++x) {
            const std::uint8_t left = x >= bytes_per_pixel ? dest[x - bytes_per_pixel] : 0u;
            const std::uint8_t up = previous != nullptr ? previous[x] : 0u;
            const std::uint8_t up_left = previous != nullptr && x >= bytes_per_pixel
                ? previous[x - bytes_per_pixel] : 0u;
            std::uint8_t predicted = 0u;
            if (filter == 0u) {
                predicted = 0u;
            } else if (filter == 1u) {
                predicted = left;
            } else if (filter == 2u) {
                predicted = up;
            } else if (filter == 3u) {
                predicted = static_cast<std::uint8_t>((static_cast<unsigned>(left) + up) / 2u);
            } else if (filter == 4u) {
                predicted = paeth(left, up, up_left);
            } else {
                set_error(error, "PNG scanline filter is invalid");
                return false;
            }
            dest[x] = static_cast<std::uint8_t>(source[x] + predicted);
        }
    }
    out = Image(width, height);
    for (int y = 0; y < height; ++y) {
        const std::uint8_t* row = unfiltered.data() + static_cast<std::size_t>(y) * stride;
        for (int x = 0; x < width; ++x) {
            const std::uint8_t* src = row + static_cast<std::size_t>(x) * bytes_per_pixel;
            std::uint8_t* dst = out.pixel(x, y);
            if (color_type == 0u) {
                dst[0] = dst[1] = dst[2] = src[0];
                dst[3] = 255u;
            } else if (color_type == 2u) {
                dst[0] = src[0];
                dst[1] = src[1];
                dst[2] = src[2];
                dst[3] = 255u;
            } else if (color_type == 3u) {
                const unsigned index = src[0];
                if (static_cast<std::size_t>(index) * 3u + 2u >= palette.size()) {
                    set_error(error, "PNG palette index is out of range");
                    return false;
                }
                dst[0] = palette[index * 3u];
                dst[1] = palette[index * 3u + 1u];
                dst[2] = palette[index * 3u + 2u];
                dst[3] = index < transparency.size() ? transparency[index] : 255u;
            } else if (color_type == 4u) {
                dst[0] = dst[1] = dst[2] = src[0];
                dst[3] = src[1];
            } else {
                dst[0] = src[0];
                dst[1] = src[1];
                dst[2] = src[2];
                dst[3] = src[3];
            }
        }
    }
    return true;
}

bool load_png(const std::string& path, Image& out, std::string* error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        set_error(error, "cannot open " + path);
        return false;
    }
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)),
                                    std::istreambuf_iterator<char>());
    return decode_png(bytes.data(), bytes.size(), out, error);
}

bool save_png(const std::string& path, const Image& image, std::string* error) {
    std::vector<std::uint8_t> bytes;
    std::string encode_error;
    if (!encode_png(image, bytes, &encode_error)) {
        set_error(error, encode_error);
        return false;
    }
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        set_error(error, "cannot open " + path + " for writing");
        return false;
    }
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    if (!file) {
        set_error(error, "cannot write " + path);
        return false;
    }
    return true;
}

} // namespace recca
