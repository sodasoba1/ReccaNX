// The game without a window: runs a button script and writes the state of every frame, to
// compare two builds with each other.  See usage() for the options.
#include "runtime/dispatch.hpp"
#include "runtime/machine.hpp"
#include "runtime/route.hpp"
#include "video/chr_sheet.hpp"
#include "video/enhanced.hpp"
#include "video/hd_pack.hpp"
#include "video/image.hpp"
#include "video/renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

using recca::Machine;
using recca::u16;
using recca::u8;

constexpr std::size_t kBankSize = 0x2000;
constexpr std::size_t kPrgSize = 16 * kBankSize;
constexpr std::size_t kChrSize = recca::kChrBytes;

std::string trim(const std::string& text) {
    const std::size_t begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        return std::string();
    }
    const std::size_t end = text.find_last_not_of(" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

std::vector<u8> read_file(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::fprintf(stderr, "recca_headless: cannot read %s\n", path.c_str());
        std::exit(2);
    }
    return std::vector<u8>(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

void append_hex(std::string& out, const u8* data, std::size_t size) {
    static const char digits[] = "0123456789abcdef";
    out.reserve(out.size() + size * 2);
    for (std::size_t i = 0; i < size; ++i) {
        out.push_back(digits[data[i] >> 4u]);
        out.push_back(digits[data[i] & 0x0Fu]);
    }
}

void append_u(std::string& out, unsigned value, unsigned width) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%0*x", static_cast<int>(width), value);
    out += buffer;
}

void append_s(std::string& out, int value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%d", value);
    out += buffer;
}

void append_u64(std::string& out, std::uint64_t value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%llu", static_cast<unsigned long long>(value));
    out += buffer;
}

void append_state(std::string& out, const Machine& m) {
    append_u(out, m.a, 2);
    out += ",x=";
    append_u(out, m.x, 2);
    out += ",y=";
    append_u(out, m.y, 2);
    out += ",sp=";
    append_u(out, m.sp, 2);
    out += ",p=";
    append_u(out, m.p, 2);
    out += ",pc=";
    append_u(out, m.pc, 4);
    out += ",insn_pc=";
    append_u(out, m.insn_pc, 4);
    out += ",ctx=";
    append_u(out, m.context_code, 0);
    out += ",istack=";
    for (u8 context : m.interrupt_stack) {
        out.push_back(static_cast<char>('0' + context));
    }
    out += ",bank_select=";
    append_u(out, m.bank_select, 2);
    out += ",regs=";
    for (u8 reg : m.bank_regs) {
        append_u(out, reg, 2);
    }
    out += ",irq_latch=";
    append_u(out, m.irq_latch, 2);
    out += ",irq_counter=";
    append_u(out, m.irq_counter, 2);
    out += ",irq_reload=";
    append_u(out, m.irq_reload ? 1u : 0u, 0);
    out += ",irq_enable=";
    append_u(out, m.irq_enable ? 1u : 0u, 0);
    out += ",irq_pending=";
    append_u(out, m.irq_pending ? 1u : 0u, 0);
    out += ",ppuctrl=";
    append_u(out, m.ppuctrl, 2);
    out += ",ppumask=";
    append_u(out, m.ppumask, 2);
    out += ",vblank=";
    append_u(out, m.vblank ? 1u : 0u, 0);
    out += ",sprite0=";
    append_u(out, m.sprite0 ? 1u : 0u, 0);
    out += ",nmi_pending=";
    append_u(out, m.nmi_pending ? 1u : 0u, 0);
    out += ",in_nmi=";
    append_u(out, m.in_nmi ? 1u : 0u, 0);
    out += ",oam_addr=";
    append_u(out, m.oam_addr, 2);
    out += ",pad=";
    append_u(out, m.controller_state, 2);
    out += ",strobe=";
    append_u(out, m.controller_strobe ? 1u : 0u, 0);
    out += ",pad_shift=";
    append_u(out, m.controller_shift, 2);
    out += ",frame_cycles=";
    append_u(out, m.frame_cycles, 0);
    out += ",last_sl=";
    append_s(out, m.last_sl);
    out += ",extra=";
    append_u(out, m.extra_cycles, 0);
    out += ",instructions=";
    append_u64(out, m.instructions);
}

void append_events(std::string& out, const std::vector<Machine::WriteEvent>& events) {
    bool first = true;
    for (const Machine::WriteEvent& event : events) {
        if (!first) {
            out.push_back(';');
        }
        first = false;
        append_u(out, event.addr, 4);
        out.push_back(':');
        append_u(out, event.value, 2);
        out.push_back(':');
        append_u(out, event.pc, 4);
        out.push_back(':');
        append_u(out, event.context, 0);
    }
}

void write_frame(FILE* output, Machine& m) {
    std::string line;
    line.reserve(24000);
    line += "F\t";
    append_u64(line, m.frame);
    line.push_back('\t');
    append_hex(line, m.ram.data(), m.ram.size());
    line.push_back('\t');
    append_hex(line, m.prg_ram.data(), m.prg_ram.size());
    line.push_back('\t');
    append_hex(line, m.oam.data(), m.oam.size());
    line.push_back('\t');
    line += "a=";
    append_state(line, m);
    line.push_back('\t');
    append_events(line, m.ppu_writes);
    line.push_back('\t');
    append_events(line, m.apu_writes);
    line.push_back('\t');
    append_events(line, m.mmc3_writes);
    line.push_back('\n');
    std::fwrite(line.data(), 1, line.size(), output);
    m.ppu_writes.clear();
    m.apu_writes.clear();
    m.mmc3_writes.clear();
}

bool write_image_ppm(const std::string& path, const recca::Image& image) {
    FILE* output = std::fopen(path.c_str(), "wb");
    if (output == nullptr) {
        return false;
    }
    std::fprintf(output, "P6\n%d %d\n255\n", image.width, image.height);
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            const std::uint8_t* pixel = image.pixel(x, y);
            std::fwrite(pixel, 1, 3u, output);
        }
    }
    return std::fclose(output) == 0;
}

bool write_ppm(const std::string& path, const recca::Framebuffer& framebuffer) {
    std::array<u8, recca::kScreenWidth * recca::kScreenHeight * 3> rgb{};
    recca::framebuffer_to_rgb(framebuffer, rgb);
    FILE* output = std::fopen(path.c_str(), "wb");
    if (output == nullptr) {
        return false;
    }
    std::fprintf(output, "P6\n%u %u\n255\n", recca::kScreenWidth, recca::kScreenHeight);
    std::fwrite(rgb.data(), 1, rgb.size(), output);
    return std::fclose(output) == 0;
}

void write_u16(FILE* output, unsigned value) {
    const u8 bytes[2] = {
        static_cast<u8>(value & 0xFFu), static_cast<u8>((value >> 8u) & 0xFFu)};
    std::fwrite(bytes, 1, sizeof(bytes), output);
}

void write_u32(FILE* output, std::uint32_t value) {
    const u8 bytes[4] = {
        static_cast<u8>(value & 0xFFu),
        static_cast<u8>((value >> 8u) & 0xFFu),
        static_cast<u8>((value >> 16u) & 0xFFu),
        static_cast<u8>((value >> 24u) & 0xFFu)};
    std::fwrite(bytes, 1, sizeof(bytes), output);
}

bool write_wav(const std::string& path, const std::vector<float>& samples) {
    FILE* output = std::fopen(path.c_str(), "wb");
    if (output == nullptr) {
        return false;
    }
    const unsigned sample_rate = recca::Apu::kSampleRate;
    const std::uint32_t data_bytes = static_cast<std::uint32_t>(samples.size() * 2u);
    std::fwrite("RIFF", 1, 4, output);
    write_u32(output, 36u + data_bytes);
    std::fwrite("WAVE", 1, 4, output);
    std::fwrite("fmt ", 1, 4, output);
    write_u32(output, 16u);
    write_u16(output, 1u);
    write_u16(output, 1u);
    write_u32(output, sample_rate);
    write_u32(output, sample_rate * 2u);
    write_u16(output, 2u);
    write_u16(output, 16u);
    std::fwrite("data", 1, 4, output);
    write_u32(output, data_bytes);
    for (float sample : samples) {
        long value = std::lround(static_cast<double>(sample) * 32767.0);
        if (value < -32768) {
            value = -32768;
        } else if (value > 32767) {
            value = 32767;
        }
        write_u16(output, static_cast<unsigned>(static_cast<std::int16_t>(value)) & 0xFFFFu);
    }
    return std::fclose(output) == 0;
}

void usage() {
    std::fprintf(stderr,
        "usage: recca_headless <rom.nes> [--frames N] [--route FILE] "
        "[--sprite0-line N] [--out FILE] [--audio FILE] "
        "[--video-dir DIR --video-frames N,N,...] [--no-trace] "
        "[--hd-pack DIR] [--no-flicker] [--output-scale N] "
        "[--filter nearest|linear] [--chr-override FILE] "
        "[--export-chr FILE]\n");
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        usage();
        return 2;
    }
    const std::string rom_path = argv[1];
    long long frames = 3600;
    int sprite0_line = 30;
    std::string route_path;
    std::string out_path;
    std::string video_dir;
    std::string video_frames_text;
    std::string audio_path;
    bool no_trace = false;
    bool no_flicker = false;
    int output_scale = 1;
    std::string filter = "nearest";
    std::string hd_pack_dir;
    std::string chr_override_path;
    std::string export_chr_path;
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--frames" && i + 1 < argc) {
            frames = std::strtoll(argv[++i], nullptr, 10);
        } else if (arg == "--route" && i + 1 < argc) {
            route_path = argv[++i];
        } else if (arg == "--sprite0-line" && i + 1 < argc) {
            sprite0_line = std::atoi(argv[++i]);
        } else if (arg == "--out" && i + 1 < argc) {
            out_path = argv[++i];
        } else if (arg == "--video-dir" && i + 1 < argc) {
            video_dir = argv[++i];
        } else if (arg == "--video-frames" && i + 1 < argc) {
            video_frames_text = argv[++i];
        } else if (arg == "--audio" && i + 1 < argc) {
            audio_path = argv[++i];
        } else if (arg == "--no-trace") {
            no_trace = true;
        } else if (arg == "--no-flicker") {
            no_flicker = true;
        } else if (arg == "--hd-pack" && i + 1 < argc) {
            hd_pack_dir = argv[++i];
        } else if (arg == "--chr-override" && i + 1 < argc) {
            chr_override_path = argv[++i];
        } else if (arg == "--export-chr" && i + 1 < argc) {
            export_chr_path = argv[++i];
        } else if (arg == "--output-scale" && i + 1 < argc) {
            const long long value = std::strtoll(argv[++i], nullptr, 10);
            if (value < 1 || value > 16) {
                usage();
                return 2;
            }
            output_scale = static_cast<int>(value);
        } else if (arg == "--filter" && i + 1 < argc) {
            filter = argv[++i];
            if (filter != "nearest" && filter != "linear") {
                usage();
                return 2;
            }
        } else {
            usage();
            return 2;
        }
    }
    if (frames < 0) {
        std::fprintf(stderr, "recca_headless: frames must be non-negative\n");
        return 2;
    }

    const std::vector<u8> raw = read_file(rom_path);
    if (raw.size() < 16 || std::memcmp(raw.data(), "NES\x1a", 4) != 0) {
        std::fprintf(stderr, "recca_headless: not an iNES file\n");
        return 2;
    }
    const std::size_t start = 16u + ((raw[6] & 0x04u) != 0u ? 512u : 0u);
    if (raw.size() < start + kPrgSize) {
        std::fprintf(stderr, "recca_headless: unexpected PRG size (expects 16 x 8 KiB)\n");
        return 2;
    }
    std::set<std::uint32_t> video_frames;
    {
        std::size_t pos = 0;
        while (pos <= video_frames_text.size()) {
            const std::size_t comma = video_frames_text.find(',', pos);
            const std::string token = trim(video_frames_text.substr(
                pos, comma == std::string::npos ? std::string::npos : comma - pos));
            if (!token.empty()) {
                const unsigned long value = std::strtoul(token.c_str(), nullptr, 10);
                video_frames.insert(static_cast<std::uint32_t>(value));
            }
            if (comma == std::string::npos) {
                break;
            }
            pos = comma + 1;
        }
    }
    if (!video_dir.empty() && video_frames.empty()) {
        std::fprintf(stderr, "recca_headless: --video-dir requires --video-frames\n");
        return 2;
    }
    if (!video_dir.empty()) {
        if (raw.size() < start + kPrgSize + kChrSize) {
            std::fprintf(stderr, "recca_headless: unexpected CHR size (expects 16 x 8 KiB)\n");
            return 2;
        }
        std::error_code error;
        std::filesystem::create_directories(video_dir, error);
        if (error) {
            std::fprintf(stderr, "recca_headless: cannot create %s\n", video_dir.c_str());
            return 2;
        }
    }

    Machine m;
    for (std::size_t i = 0; i < kPrgSize; ++i) {
        m.prg[i] = raw[start + i];
    }
    if (raw.size() >= start + kPrgSize + kChrSize) {
        for (std::size_t i = 0; i < kChrSize; ++i) {
            m.chr[i] = raw[start + kPrgSize + i];
        }
    }
    if (!export_chr_path.empty()) {
        if (raw.size() < start + kPrgSize + kChrSize) {
            std::fprintf(stderr, "recca_headless: CHR data is required for --export-chr\n");
            return 2;
        }
        std::string error;
        if (!recca::export_chr_sheet_file(export_chr_path, m.chr, &error)) {
            std::fprintf(stderr, "recca_headless: %s\n", error.c_str());
            return 2;
        }
        return 0;
    }
    if (!chr_override_path.empty()) {
        if (raw.size() < start + kPrgSize + kChrSize) {
            std::fprintf(stderr, "recca_headless: CHR data is required for --chr-override\n");
            return 2;
        }
        std::string error;
        if (!recca::import_chr_sheet_file(chr_override_path, m.chr, &error)) {
            std::fprintf(stderr, "recca_headless: %s\n", error.c_str());
            return 2;
        }
    }
    recca::HdPack hd_pack;
    const bool have_hd_pack = !hd_pack_dir.empty();
    if (have_hd_pack) {
        std::string error;
        if (!recca::load_hd_pack(hd_pack_dir, hd_pack, &error)) {
            std::fprintf(stderr, "recca_headless: %s\n", error.c_str());
            return 2;
        }
    }
    const bool enhanced = no_flicker || output_scale != 1 || filter == "linear" || have_hd_pack;
    m.sprite0_line = sprite0_line;
    m.power_on();
    m.frame_limit = static_cast<std::uint32_t>(frames);
    m.record_writes = !no_trace;
    if (!audio_path.empty()) {
        m.audio_enabled = true;
    }

    std::vector<recca::RouteEntry> route_entries;
    if (!route_path.empty()) {
        std::string route_error;
        if (!recca::load_route(route_path, route_entries, route_error)) {
            std::fprintf(stderr, "recca_headless: %s\n", route_error.c_str());
            return 2;
        }
    }
    recca::RouteInput route(std::move(route_entries));
    m.input_for_frame = [route](std::uint32_t frame) { return route(frame); };
    m.controller_state = m.input_for_frame(0);
    if (!video_dir.empty()) {
        m.record_video = true;
        m.on_video_frame = [&](Machine& machine, const recca::VideoFrame& frame) {
            if (video_frames.find(frame.frame) == video_frames.end()) {
                return;
            }
            const std::filesystem::path path = std::filesystem::path(video_dir)
                / ("frame_" + std::to_string(frame.frame) + ".ppm");
            if (enhanced) {
                recca::EnhanceOptions options;
                options.no_flicker = no_flicker;
                options.scale = output_scale;
                options.filter = filter == "linear" ? recca::ScaleFilter::kBilinear
                                                     : recca::ScaleFilter::kNearest;
                options.hd_pack = have_hd_pack ? &hd_pack : nullptr;
                recca::Image image;
                recca::render_frame_enhanced(frame, machine.chr, options, image);
                if (!write_image_ppm(path.string(), image)) {
                    std::fprintf(stderr, "recca_headless: cannot write %s\n",
                                 path.string().c_str());
                    std::exit(2);
                }
            } else {
                recca::Framebuffer framebuffer{};
                recca::render_frame(frame, machine.chr, framebuffer);
                if (!write_ppm(path.string(), framebuffer)) {
                    std::fprintf(stderr, "recca_headless: cannot write %s\n",
                                 path.string().c_str());
                    std::exit(2);
                }
            }
        };
    }

    FILE* output = stdout;
    if (!out_path.empty()) {
        output = std::fopen(out_path.c_str(), "wb");
        if (output == nullptr) {
            std::fprintf(stderr, "recca_headless: cannot open output %s\n", out_path.c_str());
            return 2;
        }
    }
    if (!no_trace) {
        m.on_frame_end = [output](Machine& machine) { write_frame(output, machine); };
    }

    while (m.frame < static_cast<std::uint32_t>(frames)) {
        recca::run_block(m);
    }
    std::fflush(output);
    if (output != stdout) {
        std::fclose(output);
    }
    if (!audio_path.empty() && !write_wav(audio_path, m.apu.take_samples())) {
        std::fprintf(stderr, "recca_headless: cannot write %s\n", audio_path.c_str());
        return 2;
    }
    return 0;
}
