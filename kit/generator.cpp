#include "generator.hpp"

#include <array>
#include <cstdio>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace kit {
namespace {

using Lines = std::vector<std::string>;
using Place = std::pair<int, int>; // bank, CPU address

// Mnemonic and addressing mode of each official 6502 opcode.
constexpr std::array<const char*, 256> kOpcodes = {
    "BRK imp", "ORA izx", "", "", "", "ORA zp", "ASL zp", "",
    "PHP imp", "ORA imm", "ASL acc", "", "", "ORA abs", "ASL abs", "",
    "BPL rel", "ORA izy", "", "", "", "ORA zpx", "ASL zpx", "",
    "CLC imp", "ORA aby", "", "", "", "ORA abx", "ASL abx", "",
    "JSR abs", "AND izx", "", "", "BIT zp", "AND zp", "ROL zp", "",
    "PLP imp", "AND imm", "ROL acc", "", "BIT abs", "AND abs", "ROL abs", "",
    "BMI rel", "AND izy", "", "", "", "AND zpx", "ROL zpx", "",
    "SEC imp", "AND aby", "", "", "", "AND abx", "ROL abx", "",
    "RTI imp", "EOR izx", "", "", "", "EOR zp", "LSR zp", "",
    "PHA imp", "EOR imm", "LSR acc", "", "JMP abs", "EOR abs", "LSR abs", "",
    "BVC rel", "EOR izy", "", "", "", "EOR zpx", "LSR zpx", "",
    "CLI imp", "EOR aby", "", "", "", "EOR abx", "LSR abx", "",
    "RTS imp", "ADC izx", "", "", "", "ADC zp", "ROR zp", "",
    "PLA imp", "ADC imm", "ROR acc", "", "JMP ind", "ADC abs", "ROR abs", "",
    "BVS rel", "ADC izy", "", "", "", "ADC zpx", "ROR zpx", "",
    "SEI imp", "ADC aby", "", "", "", "ADC abx", "ROR abx", "",
    "", "STA izx", "", "", "STY zp", "STA zp", "STX zp", "",
    "DEY imp", "", "TXA imp", "", "STY abs", "STA abs", "STX abs", "",
    "BCC rel", "STA izy", "", "", "STY zpx", "STA zpx", "STX zpy", "",
    "TYA imp", "STA aby", "TXS imp", "", "", "STA abx", "", "",
    "LDY imm", "LDA izx", "LDX imm", "", "LDY zp", "LDA zp", "LDX zp", "",
    "TAY imp", "LDA imm", "TAX imp", "", "LDY abs", "LDA abs", "LDX abs", "",
    "BCS rel", "LDA izy", "", "", "LDY zpx", "LDA zpx", "LDX zpy", "",
    "CLV imp", "LDA aby", "TSX imp", "", "LDY abx", "LDA abx", "LDX aby", "",
    "CPY imm", "CMP izx", "", "", "CPY zp", "CMP zp", "DEC zp", "",
    "INY imp", "CMP imm", "DEX imp", "", "CPY abs", "CMP abs", "DEC abs", "",
    "BNE rel", "CMP izy", "", "", "", "CMP zpx", "DEC zpx", "",
    "CLD imp", "CMP aby", "", "", "", "CMP abx", "DEC abx", "",
    "CPX imm", "SBC izx", "", "", "CPX zp", "SBC zp", "INC zp", "",
    "INX imp", "SBC imm", "NOP imp", "", "CPX abs", "SBC abs", "INC abs", "",
    "BEQ rel", "SBC izy", "", "", "", "SBC zpx", "INC zpx", "",
    "SED imp", "SBC aby", "", "", "", "SBC abx", "INC abx", "",
};

constexpr int kBankSize = 0x2000;

struct Node {
    int bank = 0;
    int address = 0;
    int size = 0;
    std::string name; // LDA, JMP ...
    std::string mode; // imm, zp, abx ...
    int value = 0;    // operand, or the target of a branch
    std::vector<Place> targets;

    int next() const { return (address + size) & 0xFFFF; }
    bool is(const char* list) const { // "LDA LDX LDY"
        return std::string(list).find(name) != std::string::npos;
    }
    bool is_branch() const { return mode == "rel"; }
    bool is_control() const { return is_branch() || is("JMP JSR RTS RTI BRK"); }
};

using Nodes = std::map<Place, Node>;

struct Range {
    int bank;
    int first;
    int end;
};

struct Addresses {
    std::vector<Range> code;
    std::vector<Range> unused;
    std::map<Place, int> far_banks;
    std::map<Place, std::vector<Place>> jumps;
};

[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }

std::string hex(int value, int digits) {
    char text[16];
    std::snprintf(text, sizeof(text), "0x%0*X", digits, static_cast<unsigned>(value));
    return text;
}

std::string label(Place place) {
    char text[16];
    std::snprintf(text, sizeof(text), "b%02d_%04X", place.first,
                  static_cast<unsigned>(place.second));
    return text;
}

// Replace each % in pattern with the next argument.
std::string fill(const std::string& pattern, std::initializer_list<std::string> arguments) {
    std::string result;
    auto next = arguments.begin();
    for (const char c : pattern) {
        if (c == '%') {
            result += *next++;
        } else {
            result += c;
        }
    }
    return result;
}

std::string u8(int value) { return "static_cast<u8>(" + hex(value & 0xFF, 2) + "u)"; }
std::string u16(int value) { return "static_cast<u16>(" + hex(value & 0xFFFF, 4) + "u)"; }

Addresses parse(const std::string& text) {
    Addresses result;
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        std::istringstream words(line);
        std::string kind;
        int bank = 0;
        int address = 0;
        if (!(words >> kind) || kind[0] == '#' || kind == "rom" || kind == "info") {
            continue; // the last two are for main.cpp and the port
        }
        words >> std::dec >> bank >> std::hex >> address;
        if (kind == "code" || kind == "unused") {
            int end = 0;
            words >> end;
            (kind == "code" ? result.code : result.unused).push_back({bank, address, end});
        } else if (kind == "far") {
            words >> std::dec >> result.far_banks[{bank, address}];
        } else if (kind == "jump") {
            int target_bank = 0;
            int target = 0;
            char colon = 0;
            while (words >> std::dec >> target_bank >> colon >> std::hex >> target) {
                result.jumps[{bank, address}].push_back({target_bank, target});
            }
            words.clear();
        } else {
            fail("addresses.txt: unknown line: " + line);
        }
        if (words.fail() || bank < 0 || bank > 15) {
            fail("addresses.txt: cannot read: " + line);
        }
    }
    return result;
}

// 8 KiB banks: 14 and 15 are fixed at $C000 and $E000, the others are switched in at
// $8000 or $A000.
class Decoder {
public:
    Decoder(const std::vector<std::uint8_t>& prg, const Addresses& addresses)
        : prg_(prg), addresses_(addresses) {
        for (const Range& range : addresses.code) {
            window_[static_cast<std::size_t>(range.bank)] = range.first & 0xE000;
        }
    }

    Nodes decode(const std::vector<Range>& ranges) const {
        Nodes nodes;
        for (const Range& range : ranges) {
            int address = range.first;
            while (address < range.end) {
                Node node = instruction(range.bank, address);
                address += node.size;
                nodes[{range.bank, node.address}] = std::move(node);
            }
            if (address != range.end) {
                fail(label({range.bank, range.first}) + ": the range ends inside an instruction");
            }
        }
        return nodes;
    }

    int byte(int bank, int address) const {
        int offset = address - window_[static_cast<std::size_t>(bank)];
        if (offset >= kBankSize) { // an instruction that goes on in the next window
            bank = bank == 10 ? 11 : 15;
            offset -= kBankSize;
        }
        return prg_.at(static_cast<std::size_t>(bank * kBankSize + offset));
    }

private:
    const std::vector<std::uint8_t>& prg_;
    const Addresses& addresses_;
    std::array<int, 16> window_{};

    std::optional<int> bank_of(int target, int from) const {
        if (target >= 0xC000) {
            return target >= 0xE000 ? 15 : 14;
        }
        const int window = window_[static_cast<std::size_t>(from)];
        if (target >= window && target < window + kBankSize) {
            return from;
        }
        return std::nullopt;
    }

    Node instruction(int bank, int address) const {
        const std::string opcode = kOpcodes[static_cast<std::size_t>(byte(bank, address))];
        if (opcode.empty()) {
            fail(label({bank, address}) + ": not an instruction");
        }
        Node node;
        node.bank = bank;
        node.address = address;
        node.name = opcode.substr(0, 3);
        node.mode = opcode.substr(4);
        const std::string& mode = node.mode;
        node.size = mode == "imp" || mode == "acc" ? 1
            : mode == "abs" || mode == "abx" || mode == "aby" || mode == "ind" ? 3 : 2;
        if (node.size > 1) {
            node.value = byte(bank, address + 1);
        }
        if (node.size > 2) {
            node.value |= byte(bank, address + 2) << 8;
        }
        if (mode == "rel") {
            node.value = (node.next() + node.value - (node.value >= 0x80 ? 0x100 : 0)) & 0xFFFF;
        }
        if (mode == "ind") {
            const auto jump = addresses_.jumps.find({bank, address});
            if (jump == addresses_.jumps.end()) {
                fail(label({bank, address}) + ": indirect jump without targets");
            }
            node.targets = jump->second;
        } else if (mode == "rel" || node.name == "JSR" || node.name == "JMP") {
            const auto far = addresses_.far_banks.find({bank, address});
            const std::optional<int> target_bank = far != addresses_.far_banks.end()
                ? std::optional<int>(far->second) : bank_of(node.value, bank);
            if (target_bank) {
                node.targets.push_back({*target_bank, node.value});
            }
        }
        return node;
    }
};

const Node* fallthrough(const Nodes& nodes, const Node& node) {
    auto found = nodes.find({node.bank, node.next()});
    if (found == nodes.end() && node.bank == 14 && node.next() == 0xE000) {
        found = nodes.find({15, 0xE000});
    }
    return found == nodes.end() ? nullptr : &found->second;
}

std::string set_nz(const std::string& value) {
    return fill("m.p = static_cast<u8>((m.p & static_cast<u8>(~(kFlagNegative | kFlagZero))) | "
                "(% & kFlagNegative) | (% == 0 ? kFlagZero : 0));", {value, value});
}

std::string set_flags(const std::string& kept_out, const std::string& bits) {
    return "m.p = static_cast<u8>((m.p & static_cast<u8>(~(" + kept_out + "))) | " + bits + ");";
}

std::string trap(const Node& node, const std::string& target) {
    return fill("::recca::trap_unknown_target(%, %, %);",
                {u8(node.bank), u16(node.address), target});
}

// Writes the C++ for the instructions of one block.
class Writer {
public:
    explicit Writer(const Nodes& nodes) : nodes_(nodes) {}

    Lines instruction(const Node& node) {
        lines_.clear();
        extra_cycles_.clear();
        if (node.is_branch()) {
            branch(node);
        } else if (node.mode == "ind") {
            indirect_jump(node);
        } else if (node.is_control()) {
            control(node);
        } else if (node.is("ASL LSR ROL ROR")) {
            shift(node);
        } else if (node.mode == "imp") {
            implied(node);
        } else {
            memory(node);
        }
        return lines_;
    }

    // Only for the instruction written last.
    std::string cycles(const Node& node) const {
        if (node.is("PHA PHP")) {
            return "3u";
        }
        if (node.is("PLA PLP")) {
            return "4u";
        }
        static const std::map<std::string, const char*> kBase = {
            {"imp", "2u"}, {"acc", "2u"}, {"imm", "2u"}, {"zp", "3u"}, {"zpx", "4u"},
            {"zpy", "4u"}, {"abs", "4u"}, {"abx", "4u"}, {"aby", "4u"}, {"izx", "6u"},
            {"izy", "5u"}};
        std::string result = kBase.at(node.mode);
        if (changes_memory(node)) {
            result += " + 2u";
        }
        if (!extra_cycles_.empty()) {
            result += " + " + extra_cycles_;
        }
        return result;
    }

private:
    const Nodes& nodes_;
    Lines lines_;
    std::string extra_cycles_;
    int temporaries_ = 0;

    void line(std::string text) { lines_.push_back(std::move(text)); }
    std::string temporary() { return "t" + std::to_string(temporaries_++); }

    static bool changes_memory(const Node& node) {
        return node.is("ASL LSR ROL ROR INC DEC") && node.mode != "acc";
    }

    std::string address(const Node& node) {
        const std::string& mode = node.mode;
        if (mode == "zp" || mode == "abs") {
            return u16(node.value);
        }
        const std::string index = mode.back() == 'x' ? "m.x" : "m.y";
        const bool store = node.is("STA STX STY");
        const std::string first = temporary();
        if (mode == "zpx" || mode == "zpy") {
            line(fill("const u16 % = static_cast<u16>((%u + static_cast<unsigned>(%)) & 0xFFu);",
                      {first, hex(node.value, 2), index}));
            return first;
        }
        if (mode == "abx" || mode == "aby") {
            line(fill("const u16 % = static_cast<u16>((%u + static_cast<unsigned>(%)) & 0xFFFFu);",
                      {first, hex(node.value, 4), index}));
            extra_cycles_ = store || changes_memory(node) ? "1u"
                : fill("((((%u ^ static_cast<unsigned>(%)) & 0xFF00u) != 0u) ? 1u : 0u)",
                       {hex(node.value, 4), first});
            return first;
        }
        const std::string second = temporary();
        const int high = (node.value + 1) & 0xFF;
        if (mode == "izy") {
            line(fill("const u16 % = static_cast<u16>(m.read(%) | "
                      "(static_cast<u16>(m.read(%)) << 8));", {first, u16(node.value), u16(high)}));
            line(fill("const u16 % = static_cast<u16>((static_cast<unsigned>(%) + "
                      "static_cast<unsigned>(m.y)) & 0xFFFFu);", {second, first}));
            extra_cycles_ = store ? "1u"
                : fill("((((static_cast<unsigned>(%) ^ static_cast<unsigned>(%)) & 0xFF00u) "
                       "!= 0u) ? 1u : 0u)", {first, second});
        } else {
            const std::string part =
                "m.read(static_cast<u16>((%u + static_cast<unsigned>(m.x)) & 0xFFu))";
            line(fill("const u16 % = static_cast<u16>(" + part + " | (static_cast<u16>(" + part
                      + ") << 8));", {first, hex(node.value, 2), hex(high, 2)}));
            line(fill("const u16 % = %;", {second, first}));
        }
        return second;
    }

    std::string read_value(const Node& node) {
        std::string source;
        if (node.mode == "imm") {
            source = u8(node.value);
        } else if (node.mode == "acc") {
            source = "m.a";
        } else {
            source = "m.read(" + address(node) + ")";
        }
        const std::string result = temporary();
        line("const u8 " + result + " = " + source + ";");
        return result;
    }

    void finish(int cycles) {
        line("m.finish_instruction(" + std::to_string(cycles) + "u);");
        line("return;");
    }

    void control(const Node& node) {
        if (node.name == "JMP") {
            line("m.pc = " + u16(node.value) + ";");
            finish(4);
        } else if (node.name == "JSR") {
            const int back = node.next() - 1;
            line("m.push(" + u8(back >> 8) + ");");
            line("m.push(" + u8(back) + ");");
            line("m.pc = " + u16(node.value) + ";");
            finish(6);
        } else if (node.name == "BRK") {
            line("m.brk(" + u16(node.address + 2) + ");");
            finish(7);
        } else {
            const bool interrupt = node.name == "RTI";
            if (interrupt) {
                line("m.p = static_cast<u8>((m.pull() & static_cast<u8>(~kFlagBreak)) | "
                     "kFlagUnused);");
            }
            line("const u8 lo = m.pull();");
            line("const u8 hi = m.pull();");
            const std::string target = "static_cast<u16>(lo) | (static_cast<u16>(hi) << 8)";
            line("m.pc = static_cast<u16>("
                 + (interrupt ? target : "(" + target + ") + 1") + ");");
            if (interrupt) {
                line("m.leave_interrupt();");
            }
            finish(6);
        }
    }

    void branch(const Node& node) {
        static const std::map<std::string, const char*> kConditions = {
            {"BCC", "(m.p & kFlagCarry) == 0"},    {"BCS", "(m.p & kFlagCarry) != 0"},
            {"BEQ", "(m.p & kFlagZero) != 0"},     {"BNE", "(m.p & kFlagZero) == 0"},
            {"BMI", "(m.p & kFlagNegative) != 0"}, {"BPL", "(m.p & kFlagNegative) == 0"},
            {"BVC", "(m.p & kFlagOverflow) == 0"}, {"BVS", "(m.p & kFlagOverflow) != 0"}};
        const bool other_page = ((node.value ^ node.next()) & 0xFF00) != 0;
        line(std::string("if (") + kConditions.at(node.name) + ") {");
        line("    m.pc = " + u16(node.value) + ";");
        line(std::string("    m.finish_instruction(") + (other_page ? "4u" : "3u") + ");");
        if (fallthrough(nodes_, node) == nullptr) {
            line("    return;");
            line("}");
            line("m.finish_instruction(2u);");
            line(trap(node, u16(node.next())));
            return;
        }
        line("} else {");
        line("    m.pc = " + u16(node.next()) + ";");
        line("    m.finish_instruction(2u);");
        line("}");
        line("return;");
    }

    void indirect_jump(const Node& node) {
        // The 6502 takes the high byte from the same page.
        const int high = (node.value & 0xFF00) | ((node.value + 1) & 0xFF);
        line("const u16 lo = m.peek(" + u16(node.value) + ");");
        line("const u16 hi = m.peek(" + u16(high) + ");");
        line("const u16 target = static_cast<u16>(lo | (hi << 8));");
        line("switch (target) {");
        std::set<int> targets;
        for (const Place& target : node.targets) {
            targets.insert(target.second);
        }
        for (const int target : targets) {
            line("case " + hex(target, 4) + ":");
            line("    m.pc = " + u16(target) + ";");
            line("    m.finish_instruction(5u);");
            line("    return;");
        }
        line("default:");
        line("    " + trap(node, "target"));
        line("}");
    }

    void shift(const Node& node) {
        const bool memory = node.mode != "acc";
        const std::string place = memory ? std::string() : "m.a";
        std::string old;
        std::string target;
        if (memory) {
            // The original value gets the first name, before those of the address.
            old = temporary();
            target = address(node);
            line("const u8 " + old + " = m.read(" + target + ");");
        } else {
            old = temporary();
            line("const u8 " + old + " = m.a;");
        }
        const std::string result = temporary();
        const bool left = node.is("ASL ROL");
        const std::string moved = old + (left ? " << 1" : " >> 1");
        const std::string value = node.is("ASL LSR") ? moved
            : "(" + moved + ") | ((m.p & kFlagCarry) != 0 ? " + (left ? "1" : "0x80") + " : 0)";
        line("const u8 " + result + " = static_cast<u8>(" + value + ");");
        line(memory ? "m.write(" + target + ", " + result + ");" : "m.a = " + result + ";");
        line(set_flags("kFlagCarry | kFlagZero | kFlagNegative",
                       fill("((% & %) != 0 ? kFlagCarry : 0) | (% == 0 ? kFlagZero : 0) | "
                            "(% & kFlagNegative)", {old, left ? "0x80" : "0x01", result, result})));
    }

    void implied(const Node& node) {
        const std::string& name = node.name;
        const auto copy = [this](const char* to, const char* from) {
            line(std::string(to) + " = " + from + ";");
            line(set_nz(to));
        };
        const auto flag = [this](const char* flag_name, bool on) {
            line(std::string("m.p = static_cast<u8>(m.p ")
                 + (on ? std::string("| ") + flag_name
                       : std::string("& static_cast<u8>(~") + flag_name + ")") + ");");
        };
        if (node.is("INX DEX INY DEY")) {
            const std::string reg = name[2] == 'X' ? "m.x" : "m.y";
            line(fill("% = static_cast<u8>(% % 1);", {reg, reg, name[0] == 'I' ? "+" : "-"}));
            line(set_nz(reg));
        } else if (name == "TAX") { copy("m.x", "m.a");
        } else if (name == "TAY") { copy("m.y", "m.a");
        } else if (name == "TXA") { copy("m.a", "m.x");
        } else if (name == "TYA") { copy("m.a", "m.y");
        } else if (name == "TSX") { copy("m.x", "m.sp");
        } else if (name == "PLA") { copy("m.a", "m.pull()");
        } else if (name == "TXS") { line("m.sp = m.x;");
        } else if (name == "PHA") { line("m.push(m.a);");
        } else if (name == "PHP") {
            line("m.push(static_cast<u8>(m.p | kFlagBreak | kFlagUnused));");
        } else if (name == "PLP") {
            line("m.p = static_cast<u8>((m.pull() & static_cast<u8>(~kFlagBreak)) | kFlagUnused);");
        } else if (name == "CLC") { flag("kFlagCarry", false);
        } else if (name == "SEC") { flag("kFlagCarry", true);
        } else if (name == "CLI") { flag("kFlagIrqDisable", false);
        } else if (name == "SEI") { flag("kFlagIrqDisable", true);
        } else if (name == "CLD") { flag("kFlagDecimal", false);
        } else if (name == "SED") { flag("kFlagDecimal", true);
        } else if (name == "CLV") { flag("kFlagOverflow", false);
        } else if (name != "NOP") {
            fail(label({node.bank, node.address}) + ": unknown instruction " + name);
        }
    }

    void memory(const Node& node) {
        const std::string& name = node.name;
        const std::string reg = std::string("m.") + static_cast<char>(name[2] - 'A' + 'a');
        if (node.is("STA STX STY")) {
            line("m.write(" + address(node) + ", " + reg + ");");
            return;
        }
        if (node.is("INC DEC")) {
            const std::string target = address(node);
            const std::string old = temporary();
            const std::string result = temporary();
            line("const u8 " + old + " = m.read(" + target + ");");
            line(fill("const u8 % = static_cast<u8>(% % 1);",
                      {result, old, name == "INC" ? "+" : "-"}));
            line("m.write(" + target + ", " + result + ");");
            line(set_nz(result));
            return;
        }
        const std::string value = read_value(node);
        if (node.is("LDA LDX LDY")) {
            line(reg + " = " + value + ";");
            line(set_nz(reg));
        } else if (node.is("AND ORA EOR")) {
            const std::string result = temporary();
            const char* const sign = name == "AND" ? "&" : name == "ORA" ? "|" : "^";
            line(fill("const u8 % = static_cast<u8>(m.a % %);", {result, sign, value}));
            line("m.a = " + result + ";");
            line(set_nz(result));
        } else if (node.is("ADC SBC")) {
            add_or_subtract(value, name == "ADC");
        } else if (node.is("CMP CPX CPY")) {
            const std::string left = name == "CMP" ? "m.a" : name == "CPX" ? "m.x" : "m.y";
            const std::string result = temporary();
            line(fill("const u8 % = static_cast<u8>(% - %);", {result, left, value}));
            line(set_flags("kFlagCarry | kFlagZero | kFlagNegative",
                           fill("(% >= % ? kFlagCarry : 0) | (% == 0 ? kFlagZero : 0) | "
                                "(% & kFlagNegative)", {left, value, result, result})));
        } else if (name == "BIT") {
            line(set_flags("kFlagZero | kFlagOverflow | kFlagNegative",
                           fill("((m.a & %) == 0 ? kFlagZero : 0) | "
                                "(% & (kFlagOverflow | kFlagNegative))", {value, value})));
        } else {
            fail(label({node.bank, node.address}) + ": unknown instruction " + name);
        }
    }

    void add_or_subtract(const std::string& value, bool add) {
        const std::string sum = temporary();
        const std::string result = temporary();
        const std::string overflow = temporary();
        if (add) {
            line(fill("const u16 % = static_cast<u16>(static_cast<u16>(m.a) + "
                      "static_cast<u16>(%) + static_cast<u16>((m.p & kFlagCarry) != 0 ? 1 : 0));",
                      {sum, value}));
        } else {
            line(fill("const int % = static_cast<int>(m.a) - static_cast<int>(%) - "
                      "((m.p & kFlagCarry) != 0 ? 0 : 1);", {sum, value}));
        }
        line(fill("const u8 % = static_cast<u8>(%);", {result, sum}));
        line(fill(std::string("const u8 % = static_cast<u8>(((")
                      + (add ? "(~(m.a ^ %))" : "(m.a ^ %)")
                      + " & (m.a ^ %) & kFlagNegative) != 0) ? kFlagOverflow : 0);",
                  {overflow, value, result}));
        line("m.a = " + result + ";");
        line(set_flags("kFlagCarry | kFlagZero | kFlagOverflow | kFlagNegative",
                       fill("(% % ? kFlagCarry : 0) | (% == 0 ? kFlagZero : 0) | % | "
                            "(% & kFlagNegative)",
                            {sum, add ? "> 0xFF" : ">= 0", result, overflow, result})));
    }
};

using Block = std::vector<const Node*>;

std::vector<Block> split(const Nodes& nodes, const std::set<Place>& entries) {
    std::vector<Block> blocks;
    const Node* previous = nullptr;
    for (const auto& [place, node] : nodes) {
        if (previous == nullptr || previous->bank != node.bank || previous->next() != node.address
            || previous->is_control() || entries.count(place) != 0u) {
            blocks.emplace_back();
        }
        blocks.back().push_back(&node);
        previous = &node;
    }
    return blocks;
}

SourceFile write_file(const std::string& name, int bank, const Nodes& nodes,
                      const std::vector<Block>& blocks) {
    std::ostringstream out;
    out << "// Made from the player's own ROM by the Recca NX kit.  Do not share.\n"
           "#include \"runtime/machine.hpp\"\n"
           "#include \"runtime/trap.hpp\"\n"
           "#include <cstdint>\n\n"
           "namespace recca {\n"
           "namespace recomp {\n\n";
    int instructions = 0;
    std::ostringstream cases;
    for (const Block& block : blocks) {
        if (block.front()->bank != bank) {
            continue;
        }
        const std::string function = label({bank, block.front()->address});
        out << "void " << function << "(Machine& m, unsigned entry) {\n"
            << "    switch (entry) {\n";
        for (std::size_t i = 0; i < block.size(); ++i) {
            out << "    case " << i << "u: goto L" << i << ";\n";
        }
        out << "    default: return;\n    }\n";
        Writer writer(nodes);
        for (std::size_t i = 0; i < block.size(); ++i) {
            const Node& node = *block[i];
            ++instructions;
            out << "L" << i << ": {\n"
                << "    if (m.begin_instruction(" << u16(node.address) << ")) return;\n";
            for (const std::string& text : writer.instruction(node)) {
                out << "    " << text << '\n';
            }
            if (!node.is_control()) {
                out << "    m.pc = " << u16(node.next()) << ";\n"
                    << "    m.finish_instruction(" << writer.cycles(node) << ");\n";
                if (i + 1 == block.size()) {
                    out << "    "
                        << (fallthrough(nodes, node) == nullptr ? trap(node, u16(node.next()))
                                                                : "return;") << '\n';
                }
            }
            out << "}\n";
            cases << "    case " << hex(node.address, 4) << ":\n"
                  << "        " << function << "(m, " << i << "u);\n"
                  << "        return true;\n";
        }
        out << "}\n\n";
    }
    out << "bool invoke_" << name << "(Machine& m, std::uint16_t pc) {\n"
        << "    switch (pc) {\n" << cases.str() << "    default:\n        return false;\n    }\n}\n\n"
        << "} // namespace recomp\n} // namespace recca\n";
    return {name + ".cpp", out.str(), instructions};
}

SourceFile write_entry(const std::vector<std::pair<std::string, int>>& parts) {
    std::string declarations;
    std::string calls;
    for (const auto& [name, bank] : parts) {
        declarations += "bool invoke_" + name + "(Machine& m, std::uint16_t pc);\n";
        calls += "    if (bank == " + std::to_string(bank) + " && recca::recomp::invoke_" + name
            + "(*m, pc)) return true;\n";
    }
    return {"game.cpp",
            "#include \"runtime/machine.hpp\"\n"
            "#include <cstdint>\n\n"
            "namespace recca {\nnamespace recomp {\n" + declarations + "}\n}\n\n"
            "extern \"C\" __attribute__((section(\".text.entry\"))) bool recca_game_run(recca::Machine* m, unsigned bank, unsigned address) {\n"
            "    const std::uint16_t pc = static_cast<std::uint16_t>(address);\n"
            + calls + "    return false;\n}\n", 0};
}

} // namespace

std::vector<SourceFile> generate(const std::vector<std::uint8_t>& prg,
                                 const std::string& text) {
    if (prg.size() != kPrgSize) {
        fail("the program part of the ROM has the wrong size");
    }
    const Addresses addresses = parse(text);
    const Decoder decoder(prg, addresses);
    const Nodes nodes = decoder.decode(addresses.code);
    const Nodes unused = decoder.decode(addresses.unused);

    std::set<Place> entries;
    std::set<int> banks;
    std::set<int> unused_banks;
    for (const auto& [place, node] : nodes) {
        banks.insert(place.first);
        entries.insert(node.targets.begin(), node.targets.end());
    }
    for (const Place& entry : entries) {
        if (nodes.count(entry) == 0u) {
            fail(label(entry) + ": a jump leads to something that is not code");
        }
    }
    for (int vector = 0xFFFA; vector < 0x10000; vector += 2) {
        const int target = decoder.byte(15, vector) | (decoder.byte(15, vector + 1) << 8);
        entries.insert({target >= 0xE000 ? 15 : 14, target});
    }
    std::set<Place> unused_entries;
    for (const auto& [place, node] : unused) {
        unused_banks.insert(place.first);
        unused_entries.insert(node.targets.begin(), node.targets.end());
    }

    std::vector<SourceFile> files;
    std::vector<std::pair<std::string, int>> parts;
    const auto add = [&](const char* prefix, int bank, const Nodes& code,
                         const std::set<Place>& starts) {
        char name[16];
        std::snprintf(name, sizeof(name), "%s%02d", prefix, bank);
        files.push_back(write_file(name, bank, code, split(code, starts)));
        parts.emplace_back(name, bank);
    };
    for (const int bank : banks) {
        add("bank", bank, nodes, entries);
    }
    for (const int bank : unused_banks) {
        add("unused", bank, unused, unused_entries);
    }
    files.push_back(write_entry(parts));
    return files;
}

} // namespace kit
