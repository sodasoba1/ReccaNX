// The Recca NX kit: makes recca.nro and a folder for the SD card from the player's own ROM.
//
//   1. checks the ROM,
//   2. translates its program to C++ (generator.cpp),
//   3. compiles that with the bundled compiler,
//   4. puts the result into the reserved area of files/recca_base.nro,
//   5. writes "Copy to SD card/switch/ReccaNX/".
#include "generator.hpp"
#include "platform/sha256.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace fs = std::filesystem;

namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kHeaderSize = 16;
constexpr std::size_t kPayloadSize = 0x40000; // 128 KiB program, 128 KiB graphics
// NES 2.0 header of the dump that the port looks for: mapper 4, 128 + 128 KiB.  Dumps
// with another header but the same contents get this one.
constexpr std::uint8_t kHeader[kHeaderSize] = {
    0x4E, 0x45, 0x53, 0x1A, 0x08, 0x10, 0x40, 0x08,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01};
constexpr std::size_t kIconSize = 256;

[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }

std::string shown(const fs::path& path) {
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
}

Bytes read_file(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        fail("Cannot open " + shown(path));
    }
    return Bytes(std::istreambuf_iterator<char>(file), {});
}

std::string read_text(const fs::path& path) {
    const Bytes data = read_file(path);
    return std::string(data.begin(), data.end());
}

void write_file(const fs::path& path, const void* data, std::size_t size) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    file.close();
    if (!file) {
        fail("Cannot write " + shown(path));
    }
}

void write_text(const fs::path& path, const std::string& text) {
    write_file(path, text.data(), text.size());
}

std::string hash(const Bytes& data) {
    return recca::platform::hex_digest(recca::platform::sha256(data));
}

// ---------------------------------------------------------------------------------- ROM

bool is_nes_file(const fs::path& path) {
    std::string extension = path.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return extension == ".nes";
}

// The game that a list of addresses is for, as the SHA-256 of its contents.
std::string supported_hash(const std::string& addresses) {
    std::istringstream words(addresses.substr(std::min(addresses.find("\nrom "), addresses.size())));
    std::string kind;
    std::string value;
    words >> kind >> value;
    if (kind != "rom" || value.size() != 64u) {
        fail("The list of addresses does not say which ROM it is for.");
    }
    return value;
}

// The contents without the header; empty if this is not the supported game.
Bytes payload_of(const Bytes& file, const std::string& supported) {
    if (file.size() != kHeaderSize + kPayloadSize || std::memcmp(file.data(), "NES\x1A", 4) != 0) {
        return {};
    }
    Bytes payload(file.begin() + kHeaderSize, file.end());
    return hash(payload) == supported ? payload : Bytes{};
}

Bytes load_rom(const fs::path& chosen, const fs::path& kit, const std::string& supported) {
    if (!chosen.empty()) {
        const Bytes payload = payload_of(read_file(chosen), supported);
        if (payload.empty()) {
            fail(shown(chosen.filename()) + " is not the supported version of the game.\n"
                 "The kit needs a clean dump of the Japanese Famicom cartridge, 262,160 bytes,\n"
                 "not zipped, not patched and not translated.  A changed game built from the\n"
                 "disassembly needs its own list of addresses: put it next to the ROM as\n"
                 + shown(chosen.stem()) + ".addresses.txt");
        }
        return payload;
    }
    for (const fs::directory_entry& entry : fs::directory_iterator(kit)) {
        if (entry.is_regular_file() && is_nes_file(entry.path())) {
            const Bytes payload = payload_of(read_file(entry.path()), supported);
            if (!payload.empty()) {
                std::printf("Found %s\n", shown(entry.path().filename()).c_str());
                return payload;
            }
        }
    }
    fail("No ROM.  Drag your Recca .nes file onto this program,\n"
         "or put it into the same folder and start the program again.");
}

// ----------------------------------------------------------------------------- compiler

struct Tools {
    fs::path program;          // zig, or clang++ for developers
    fs::path linker;           // only with clang++
};

#ifdef _WIN32
std::wstring wide(const std::string& text) {
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0);
    std::wstring result(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size);
    return result;
}

// arguments hold no spaces or quotes: all files are in folder and named by the kit.
bool run(const fs::path& program, const std::vector<std::string>& arguments,
         const fs::path& folder, const fs::path& log) {
    std::wstring command = L"\"" + program.wstring() + L"\"";
    for (const std::string& argument : arguments) {
        command += L" " + wide(argument);
    }
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    const HANDLE output = CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit,
                                      CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = output;
    startup.hStdError = output;
    PROCESS_INFORMATION process{};
    const BOOL started = CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, TRUE,
                                        CREATE_NO_WINDOW, nullptr, folder.c_str(), &startup,
                                        &process);
    DWORD code = 1;
    if (started != 0) {
        WaitForSingleObject(process.hProcess, INFINITE);
        GetExitCodeProcess(process.hProcess, &code);
        CloseHandle(process.hProcess);
        CloseHandle(process.hThread);
    }
    CloseHandle(output);
    return started != 0 && code == 0;
}

void set_variable(const char* name, const fs::path& value) {
    SetEnvironmentVariableW(wide(name).c_str(), value.c_str());
}
#else
std::string quoted(const std::string& text) {
    std::string result = "'";
    for (const char c : text) {
        result += c == '\'' ? std::string("'\\''") : std::string(1, c);
    }
    return result + "'";
}

bool run(const fs::path& program, const std::vector<std::string>& arguments,
         const fs::path& folder, const fs::path& log) {
    std::string command = "cd " + quoted(folder.string()) + " && " + quoted(program.string());
    for (const std::string& argument : arguments) {
        command += " " + quoted(argument);
    }
    return std::system((command + " > " + quoted(log.string()) + " 2>&1").c_str()) == 0;
}

void set_variable(const char* name, const fs::path& value) {
    setenv(name, value.c_str(), 1);
}
#endif

Tools find_tools(const fs::path& kit, const fs::path& clang, const fs::path& lld) {
    if (!clang.empty()) {
        return {clang, lld};
    }
#ifdef _WIN32
    const fs::path zig = kit / "zig" / "zig.exe";
#else
    const fs::path zig = kit / "zig" / "zig";
#endif
    if (!fs::exists(zig)) {
        fail("The compiler is missing: " + shown(zig) + "\nUnpack the whole kit and try again.");
    }
    return {zig, {}};
}

std::vector<std::string> compile_arguments(const Tools& tools, const std::string& file) {
    std::vector<std::string> arguments;
    if (tools.linker.empty()) {
        arguments = {"c++", "-target", "aarch64-freestanding-none", "-mcpu=cortex_a57",
                     "-fno-sanitize=all"};
    } else {
        arguments = {"--target=aarch64-none-elf", "-mcpu=cortex-a57"};
    }
    // Like the Switch's own programs: position independent.  No library, no exceptions.
    for (const char* argument :
         {"-std=c++17", "-O2", "-fPIE", "-ffreestanding", "-nostdinc", "-fno-exceptions",
          "-fno-rtti", "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
          "-fno-unwind-tables", "-mno-outline-atomics", "-ffixed-x18", "-g0", "-Iinclude",
          "-c"}) {
        arguments.emplace_back(argument);
    }
    arguments.push_back(file + ".cpp");
    arguments.emplace_back("-o");
    arguments.push_back(file + ".o");
    return arguments;
}

struct Base {
    std::string hash;
    unsigned long area = 0; // address, which is also the place in the file
    unsigned long area_size = 0;
    unsigned long text = 0; // the same for what the port has to know about the game
    unsigned long text_size = 0;
    std::string symbols;    // for the linker script
};

Base read_base_info(const fs::path& path) {
    Base base;
    std::istringstream lines(read_text(path));
    std::string name;
    while (lines >> name) {
        if (name == "nro") {
            lines >> base.hash;
        } else if (name == "area") {
            lines >> std::hex >> base.area >> base.area_size;
        } else if (name == "text") {
            lines >> std::hex >> base.text >> base.text_size;
        } else if (name == "symbol") {
            std::string address;
            lines >> name >> address;
            base.symbols += name + " = 0x" + address + ";\n";
        }
    }
    if (base.hash.empty() || base.area == 0 || base.area_size == 0
        || base.text == 0 || base.text_size == 0) {
        fail("files/recca_base.txt is damaged.  Unpack the kit again.");
    }
    return base;
}

std::string linker_script(const Base& base) {
    std::ostringstream script;
    script << base.symbols << "SECTIONS\n{\n    . = 0x" << std::hex << base.area << ";\n"
           << "    .game : {\n"
              "        game.o(.text.entry)\n"
              "        *(.text .text.*)\n"
              "        *(.rodata .rodata.*)\n"
              "    }\n"
              // The area can hold neither variables nor addresses that need relocation.
              "    .bad : { *(.data .data.* .bss .bss.* .got .got.* .init_array .init_array.*) }\n"
              "    ASSERT(SIZEOF(.bad) == 0, \"the game's code has data\")\n"
              "    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.ARM*) *(.llvm*) }\n"
              "}\n";
    return script.str();
}

Bytes compile(const std::vector<kit::SourceFile>& sources, const Tools& tools, const Base& base,
              const fs::path& files, const fs::path& work) {
    fs::copy(files / "include", work / "include", fs::copy_options::recursive);
    set_variable("ZIG_GLOBAL_CACHE_DIR", work / "cache");
    set_variable("ZIG_LOCAL_CACHE_DIR", work / "cache");

    // The longest first, so that no thread is left with one at the end.
    std::vector<kit::SourceFile> queue = sources;
    std::sort(queue.begin(), queue.end(), [](const auto& a, const auto& b) {
        return a.text.size() > b.text.size();
    });
    std::vector<std::string> names;
    for (const kit::SourceFile& source : queue) {
        write_text(work / source.name, source.text);
        names.push_back(fs::path(source.name).stem().string());
    }

    std::atomic<std::size_t> next{0};
    std::atomic<int> done{0};
    std::atomic<int> failed{-1};
    const auto worker = [&] {
        for (std::size_t i = next++; i < names.size() && failed < 0; i = next++) {
            if (!run(tools.program, compile_arguments(tools, names[i]), work,
                     work / (names[i] + ".log"))) {
                failed = static_cast<int>(i);
                return;
            }
            std::printf("  %d of %d\n", ++done, static_cast<int>(names.size()));
            std::fflush(stdout);
        }
    };
    std::vector<std::thread> threads;
    const unsigned count = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
    for (unsigned i = 0; i < count; ++i) {
        threads.emplace_back(worker);
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    if (failed >= 0) {
        fail("The compiler stopped at " + names[static_cast<std::size_t>(failed)] + ":\n"
             + read_text(work / (names[static_cast<std::size_t>(failed)] + ".log")));
    }

    write_text(work / "game.ld", linker_script(base));
    std::vector<std::string> arguments;
    if (tools.linker.empty()) {
        arguments.emplace_back("ld.lld");
    }
    for (const char* argument : {"-m", "aarch64elf", "--oformat=binary", "--no-undefined", "-T",
                                 "game.ld", "-o", "game.bin"}) {
        arguments.emplace_back(argument);
    }
    for (const std::string& name : names) {
        arguments.push_back(name + ".o");
    }
    if (!run(tools.linker.empty() ? tools.program : tools.linker, arguments, work,
             work / "link.log")) {
        fail("The linker stopped:\n" + read_text(work / "link.log"));
    }
    return read_file(work / "game.bin");
}

// ---------------------------------------------------------------------------------- NRO

std::uint32_t read32(const Bytes& data, std::size_t place) {
    std::uint32_t value = 0;
    std::memcpy(&value, data.data() + place, sizeof(value));
    return value;
}

std::uint64_t read64(const Bytes& data, std::size_t place) {
    std::uint64_t value = 0;
    std::memcpy(&value, data.data() + place, sizeof(value));
    return value;
}

void write64(Bytes& data, std::size_t place, std::uint64_t value) {
    std::memcpy(data.data() + place, &value, sizeof(value));
}

bool is_icon(const Bytes& jpeg) {
    if (jpeg.size() < 4 || jpeg[0] != 0xFF || jpeg[1] != 0xD8) {
        return false;
    }
    std::size_t place = 2;
    while (place + 9 < jpeg.size() && jpeg[place] == 0xFF) {
        const int marker = jpeg[place + 1];
        if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8
            && marker != 0xCC) { // the frame header has the size
            const std::size_t height = jpeg[place + 5] * 256u + jpeg[place + 6];
            const std::size_t width = jpeg[place + 7] * 256u + jpeg[place + 8];
            return width == kIconSize && height == kIconSize;
        }
        place += 2u + jpeg[place + 2] * 256u + jpeg[place + 3];
    }
    return false;
}

// After the program an NRO has "ASET", a version, and then place and size of the icon,
// the title data and the files, counted from "ASET".
void replace_icon(Bytes& nro, const Bytes& icon) {
    const std::size_t assets = read32(nro, 0x18);
    if (assets + 56 > nro.size() || std::memcmp(nro.data() + assets, "ASET", 4) != 0) {
        fail("files/recca_base.nro has no place for an icon");
    }
    const std::size_t old_place = assets + read64(nro, assets + 8);
    const std::size_t old_size = read64(nro, assets + 16);
    nro.erase(nro.begin() + static_cast<std::ptrdiff_t>(old_place),
              nro.begin() + static_cast<std::ptrdiff_t>(old_place + old_size));
    nro.insert(nro.begin() + static_cast<std::ptrdiff_t>(old_place), icon.begin(), icon.end());
    write64(nro, assets + 16, icon.size());
    for (const std::size_t entry : {assets + 24, assets + 40}) {
        const std::uint64_t place = read64(nro, entry);
        if (place > old_place - assets) {
            write64(nro, entry, place - old_size + icon.size());
        }
    }
}

// ------------------------------------------------------------------------------- folder

void write_folder(const fs::path& folder, const fs::path& files, const Bytes& nro,
                  const Bytes& payload) {
    // Only our own files are replaced: settings and scores from a card stay.
    fs::create_directories(folder / "music");
    fs::create_directories(folder / "background");
    fs::create_directories(folder / "palettes");
    write_file(folder / "recca.nro", nro.data(), nro.size());
    Bytes rom(std::begin(kHeader), std::end(kHeader));
    rom.insert(rom.end(), payload.begin(), payload.end());
    write_file(folder / "Recca.nes", rom.data(), rom.size());
    const auto options = fs::copy_options::recursive | fs::copy_options::overwrite_existing;
    fs::copy(files / "for the card", folder, options);
}

// Removed at the end, whatever happens.
struct WorkFolder {
    fs::path path;
    explicit WorkFolder(const fs::path& place) : path(place) {
        remove();
        fs::create_directories(path);
    }
    ~WorkFolder() { remove(); }
    void remove() const {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

struct Options {
    fs::path kit;
    fs::path rom;
    fs::path addresses; // instead of the kit's own
    fs::path output;
    fs::path source; // --source: only write the C++ files here
    fs::path clang;
    fs::path lld;
    bool wait = true;
};

// The kit's own list, or the one that belongs to a changed game.
fs::path address_list(const Options& options) {
    if (!options.addresses.empty()) {
        return options.addresses;
    }
    fs::path beside = options.rom;
    beside.replace_extension(".addresses.txt");
    if (!options.rom.empty() && fs::exists(beside)) {
        std::printf("Using %s\n", shown(beside.filename()).c_str());
        return beside;
    }
    return options.kit / "files" / "addresses.txt";
}

// The port reads the lines about the game itself, for example where the bosses are.
void put_text(Bytes& nro, const Base& base, const std::string& addresses) {
    std::istringstream lines(addresses);
    std::string line;
    std::string text;
    while (std::getline(lines, line)) {
        if (line.rfind("rom ", 0) == 0 || line.rfind("info ", 0) == 0) {
            text += line + "\n";
        }
    }
    if (text.size() >= base.text_size || base.text + base.text_size > nro.size()) {
        fail("The list of addresses is too long.");
    }
    const auto start = nro.begin() + static_cast<std::ptrdiff_t>(base.text);
    std::fill(start, start + static_cast<std::ptrdiff_t>(base.text_size), std::uint8_t{0});
    std::copy(text.begin(), text.end(), start);
}

void make(const Options& options) {
    const fs::path files = options.kit / "files";
    const std::string addresses = read_text(address_list(options));
    const Bytes payload = load_rom(options.rom, options.kit, supported_hash(addresses));
    std::printf("[1/4] The ROM is right.\n[2/4] Translating the game to C++ ...\n");
    const Bytes prg(payload.begin(), payload.begin() + kit::kPrgSize);
    const std::vector<kit::SourceFile> sources =
        kit::generate(prg, addresses);
    int instructions = 0;
    for (const kit::SourceFile& source : sources) {
        instructions += source.instructions;
    }
    std::printf("  %d instructions\n", instructions);
    if (!options.source.empty()) {
        fs::create_directories(options.source);
        for (const kit::SourceFile& source : sources) {
            write_text(options.source / source.name, source.text);
        }
        std::printf("Wrote the C++ files to %s\n", shown(options.source).c_str());
        return;
    }

    const Tools tools = find_tools(options.kit, options.clang, options.lld);
    const Base base = read_base_info(files / "recca_base.txt");
    Bytes nro = read_file(files / "recca_base.nro");
    if (hash(nro) != base.hash) {
        fail("files/recca_base.nro is damaged.  Unpack the kit again.");
    }
    std::printf("[3/4] Compiling.  This takes a minute or two ...\n");
    std::fflush(stdout);
    const WorkFolder work(options.kit / "work");
    const Bytes code = compile(sources, tools, base, files, work.path);
    if (code.empty() || code.size() > base.area_size) {
        fail("The compiled game does not fit: " + std::to_string(code.size()) + " bytes");
    }
    std::copy(code.begin(), code.end(), nro.begin() + static_cast<std::ptrdiff_t>(base.area));
    put_text(nro, base, addresses);
    const fs::path icon_path = options.kit / "icon.jpg";
    if (fs::exists(icon_path)) {
        const Bytes icon = read_file(icon_path);
        if (is_icon(icon)) {
            replace_icon(nro, icon);
            std::printf("  with your icon.jpg\n");
        } else {
            std::printf("  icon.jpg is not a JPEG of 256 x 256 pixels, so it is not used\n");
        }
    }

    std::printf("[4/4] Writing the folder for the SD card ...\n");
    const fs::path card =
        options.output.empty() ? options.kit / "Copy to SD card" : options.output;
    write_folder(card / "switch" / "ReccaNX", files, nro, payload);
    std::printf("\nDone.  Open the folder\n  %s\n"
                "and copy the folder \"switch\" in it to the top of your SD card.\n"
                "Then start Recca NX from the Homebrew Menu.\n\n"
                "The new recca.nro has the game in it.  It is for you: please do not share it.\n",
                shown(card).c_str());
}

int start(const fs::path& self, const std::vector<fs::path>& arguments) {
    Options options;
    options.kit = fs::absolute(self).parent_path();
    std::map<std::string, fs::path*> places = {{"--kit", &options.kit},
                                               {"--addresses", &options.addresses},
                                               {"--output", &options.output},
                                               {"--source", &options.source},
                                               {"--clang", &options.clang},
                                               {"--lld", &options.lld}};
    int result = 0;
    try {
        for (std::size_t i = 0; i < arguments.size(); ++i) {
            const std::string text = shown(arguments[i]);
            const auto place = places.find(text);
            if (text == "--no-wait") {
                options.wait = false;
            } else if (place != places.end() && i + 1 < arguments.size()) {
                *place->second = fs::absolute(arguments[++i]);
            } else if (text.rfind("--", 0) == 0) {
                fail("Unknown option " + text);
            } else {
                options.rom = fs::absolute(arguments[i]);
            }
        }
        std::printf("Recca NX kit\n\n");
        make(options);
    } catch (const std::exception& error) {
        std::fflush(stdout);
        std::fprintf(stderr, "\nThat did not work.\n%s\n", error.what());
        result = 1;
    }
    if (options.wait) {
        std::printf("\nPress Enter to close this window.");
        std::fflush(stdout);
        (void)std::getchar();
    }
    return result;
}

} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    wchar_t self[32768];
    GetModuleFileNameW(nullptr, self, 32768);
    return start(self, std::vector<fs::path>(argv + std::min(argc, 1), argv + argc));
}
#else
// Where this program is; argv[0] does not say it when it was found through PATH.
fs::path own_path(const char* called) {
    std::error_code error;
#ifdef __APPLE__
    char path[4096];
    std::uint32_t size = sizeof(path);
    const fs::path self = _NSGetExecutablePath(path, &size) == 0 ? path : called;
    const fs::path found = fs::canonical(self, error);
#else
    const fs::path found = fs::read_symlink("/proc/self/exe", error);
#endif
    return error ? fs::path(called) : found;
}

int main(int argc, char** argv) {
    return start(own_path(argv[0]), std::vector<fs::path>(argv + std::min(argc, 1), argv + argc));
}
#endif
