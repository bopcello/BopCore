#include "arm_asm.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace {

static std::string toUpper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

static std::string trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

static std::string stripComment(const std::string& line) {
    bool inStr = false;
    char quote = 0;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (inStr) {
            if (c == quote) inStr = false;
            continue;
        }
        if (c == '"' || c == '\'') {
            inStr = true;
            quote = c;
            continue;
        }
        if (c == ';' || c == '@') return line.substr(0, i);
        if (c == '/' && i + 1 < line.size() && line[i + 1] == '/') return line.substr(0, i);
    }
    return line;
}

static std::vector<std::string> splitOperands(const std::string& s) {
    std::vector<std::string> res;
    std::string cur;
    int depthBrack = 0, depthBrace = 0;
    bool inStr = false;
    char quote = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (inStr) {
            cur.push_back(c);
            if (c == quote) inStr = false;
            continue;
        }
        if (c == '"' || c == '\'') { inStr = true; quote = c; cur.push_back(c); continue; }
        if (c == '[') depthBrack++;
        else if (c == ']') depthBrack--;
        else if (c == '{') depthBrace++;
        else if (c == '}') depthBrace--;

        if (c == ',' && depthBrack == 0 && depthBrace == 0) {
            res.push_back(trim(cur));
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    std::string tail = trim(cur);
    if (!tail.empty()) res.push_back(tail);
    return res;
}

struct SymTable {
    std::unordered_map<std::string, uint32_t> symbols;
    std::unordered_map<std::string, int> regAliases;

    void initLpc2148() {
        // Standard LPC2148 peripheral equates (optional convenience if not defined via EQU)
        const struct { const char* name; uint32_t addr; } defs[] = {
            {"PINSEL0", 0xE002C000}, {"PINSEL1", 0xE002C004}, {"PINSEL2", 0xE002C014},
            {"IOPIN0",  0xE0028000}, {"IOSET0",  0xE0028004}, {"IODIR0",  0xE0028008}, {"IOCLR0",  0xE002800C},
            {"IOPIN1",  0xE0028010}, {"IOSET1",  0xE0028014}, {"IODIR1",  0xE0028018}, {"IOCLR1",  0xE002801C},
            {"IO0PIN",  0xE0028000}, {"IO0SET",  0xE0028004}, {"IO0DIR",  0xE0028008}, {"IO0CLR",  0xE002800C},
            {"IO1PIN",  0xE0028010}, {"IO1SET",  0xE0028014}, {"IO1DIR",  0xE0028018}, {"IO1CLR",  0xE002801C},
            {"FIO0DIR", 0x3FFFC000}, {"FIO0MASK",0x3FFFC010}, {"FIO0PIN", 0x3FFFC014}, {"FIO0SET", 0x3FFFC018}, {"FIO0CLR", 0x3FFFC01C},
            {"FIO1DIR", 0x3FFFC020}, {"FIO1MASK",0x3FFFC030}, {"FIO1PIN", 0x3FFFC034}, {"FIO1SET", 0x3FFFC038}, {"FIO1CLR", 0x3FFFC03C},
            {"U0RBR",   0xE000C000}, {"U0THR",   0xE000C000}, {"U0DLL",   0xE000C000}, {"U0IER",   0xE000C004},
            {"U0DLM",   0xE000C004}, {"U0IIR",   0xE000C008}, {"U0FCR",   0xE000C008}, {"U0LCR",   0xE000C00C},
            {"U0LSR",   0xE000C014}, {"U0SCR",   0xE000C01C},
            {"T0IR",    0xE0004000}, {"T0TCR",   0xE0004004}, {"T0TC",    0xE0004008}, {"T0PR",    0xE000400C},
            {"T0PC",    0xE0004010}, {"T0MCR",   0xE0004014}, {"T0MR0",   0xE0004018},
            {"PLL0CON", 0xE01FC080}, {"PLL0CFG", 0xE01FC084}, {"PLL0STAT",0xE01FC088}, {"PLL0FEED",0xE01FC08C},
            {"VPBDIV",  0xE01FC100}, {"MAMCR",   0xE01FC000}, {"MAMTIM",  0xE01FC004}
        };
        for (const auto& d : defs) {
            symbols[d.name] = d.addr;
        }
    }
};

static int parseReg(const std::string& tok, const SymTable& syms) {
    std::string u = toUpper(trim(tok));
    if (u == "SP") return 13;
    if (u == "LR") return 14;
    if (u == "PC") return 15;
    if (u == "SL") return 10;
    if (u == "FP") return 11;
    if (u == "IP") return 12;
    if (u.size() >= 2 && u[0] == 'R' && std::isdigit(static_cast<unsigned char>(u[1]))) {
        char* endp = nullptr;
        long v = std::strtol(u.c_str() + 1, &endp, 10);
        if (endp && *endp == '\0' && v >= 0 && v <= 15) return static_cast<int>(v);
    }
    auto it = syms.regAliases.find(u);
    if (it != syms.regAliases.end()) return it->second;
    return -1;
}

static bool parseExpr(const std::string& raw, const SymTable& syms, uint32_t& outVal) {
    std::string s = trim(raw);
    if (!s.empty() && s[0] == '#') s = trim(s.substr(1));
    if (s.empty()) return false;

    // Simple +/- expression evaluator over terms
    int64_t total = 0;
    int sign = 1;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        if (i >= s.size()) break;
        if (s[i] == '+') { sign = 1; ++i; continue; }
        if (s[i] == '-') { sign = -1; ++i; continue; }

        size_t start = i;
        if (s[i] == '\'') {
            if (i + 2 < s.size() && s[i + 2] == '\'') {
                total += sign * static_cast<int64_t>(static_cast<unsigned char>(s[i + 1]));
                i += 3;
                continue;
            }
            return false;
        }
        while (i < s.size() && s[i] != '+' && s[i] != '-' && !std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        std::string term = s.substr(start, i - start);
        std::string ut = toUpper(term);
        int64_t val = 0;
        if (ut.size() > 2 && ut[0] == '0' && ut[1] == 'X') {
            char* ep = nullptr;
            val = static_cast<int64_t>(std::strtoull(ut.c_str() + 2, &ep, 16));
            if (*ep != '\0') return false;
        } else if (ut.size() > 1 && ut[0] == '&') {
            char* ep = nullptr;
            val = static_cast<int64_t>(std::strtoull(ut.c_str() + 1, &ep, 16));
            if (*ep != '\0') return false;
        } else if (ut.size() > 2 && ut[0] == '0' && ut[1] == 'B') {
            char* ep = nullptr;
            val = static_cast<int64_t>(std::strtoull(ut.c_str() + 2, &ep, 2));
            if (*ep != '\0') return false;
        } else if (std::isdigit(static_cast<unsigned char>(ut[0]))) {
            char* ep = nullptr;
            val = static_cast<int64_t>(std::strtoull(ut.c_str(), &ep, 10));
            if (*ep != '\0') return false;
        } else {
            auto it = syms.symbols.find(ut);
            if (it == syms.symbols.end()) return false;
            val = static_cast<int64_t>(it->second);
        }
        total += sign * val;
        sign = 1;
    }
    outVal = static_cast<uint32_t>(total);
    return true;
}

static bool encodeArmImm(uint32_t val, uint32_t& encOut) {
    for (uint32_t rot = 0; rot < 16; ++rot) {
        uint32_t r = rot * 2;
        uint32_t v = (r == 0) ? val : ((val << r) | (val >> (32 - r)));
        if ((v & ~0xFFu) == 0) {
            encOut = (rot << 8) | (v & 0xFFu);
            return true;
        }
    }
    return false;
}

static int parseCondCode(const std::string& s, size_t& pos) {
    if (pos + 2 > s.size()) return 0xE;
    std::string c = s.substr(pos, 2);
    static const struct { const char* name; uint32_t code; } conds[] = {
        {"EQ",0},{"NE",1},{"CS",2},{"HS",2},{"CC",3},{"LO",3},
        {"MI",4},{"PL",5},{"VS",6},{"VC",7},{"HI",8},{"LS",9},
        {"GE",10},{"LT",11},{"GT",12},{"LE",13},{"AL",14}
    };
    for (const auto& x : conds) {
        if (c == x.name) { pos += 2; return static_cast<int>(x.code); }
    }
    return 0xE;
}

static bool parseShift(const std::string& s, const SymTable& syms, uint32_t& outBits) {
    std::string u = toUpper(trim(s));
    if (u == "RRX") {
        outBits = (3u << 5);
        return true;
    }
    size_t sp = u.find_first_of(" \t#");
    std::string kind = (sp == std::string::npos) ? u : u.substr(0, sp);
    std::string arg = (sp == std::string::npos) ? "" : trim(u.substr(sp));
    uint32_t st = 0;
    if (kind == "LSL") st = 0;
    else if (kind == "LSR") st = 1;
    else if (kind == "ASR") st = 2;
    else if (kind == "ROR") st = 3;
    else return false;

    int rs = parseReg(arg, syms);
    if (rs >= 0) {
        outBits = (static_cast<uint32_t>(rs) << 8) | (st << 5) | (1u << 4);
        return true;
    }
    uint32_t amt = 0;
    if (!parseExpr(arg, syms, amt)) return false;
    if (amt > 32) return false;
    if (amt == 32 && (st == 1 || st == 2)) amt = 0;
    else if (amt == 32) return false;
    outBits = ((amt & 0x1Fu) << 7) | (st << 5);
    return true;
}

static bool parseRegList(const std::string& s, const SymTable& syms, uint32_t& maskOut) {
    std::string t = trim(s);
    if (t.size() < 2 || t.front() != '{' || t.back() != '}') return false;
    std::string inner = t.substr(1, t.size() - 2);
    auto parts = splitOperands(inner);
    maskOut = 0;
    for (const auto& p : parts) {
        size_t dash = p.find('-');
        if (dash != std::string::npos) {
            int r1 = parseReg(p.substr(0, dash), syms);
            int r2 = parseReg(p.substr(dash + 1), syms);
            if (r1 < 0 || r2 < 0 || r1 > r2) return false;
            for (int r = r1; r <= r2; ++r) maskOut |= (1u << r);
        } else {
            int r = parseReg(p, syms);
            if (r < 0) return false;
            maskOut |= (1u << r);
        }
    }
    return maskOut != 0;
}

struct ParsedLine {
    int lineNum = 0;
    std::string label;
    std::string op;
    std::string rest;
};

static ParsedLine parseSourceLine(const std::string& raw, int lineNum) {
    ParsedLine pl;
    pl.lineNum = lineNum;
    std::string s = stripComment(raw);
    if (trim(s).empty()) return pl;

    // Check if starts at column 0 (no leading whitespace) -> label or directive/colon
    bool startsAtCol0 = !s.empty() && !std::isspace(static_cast<unsigned char>(s[0]));
    std::string t = trim(s);

    // Check for `label:` anywhere at start
    size_t colon = t.find(':');
    if (colon != std::string::npos) {
        bool validLabel = true;
        for (size_t i = 0; i < colon; ++i) {
            char c = t[i];
            if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.')) {
                validLabel = false;
                break;
            }
        }
        if (validLabel && colon > 0) {
            pl.label = toUpper(t.substr(0, colon));
            t = trim(t.substr(colon + 1));
        }
    } else if (startsAtCol0) {
        // Keil column-0 label (unless it's a standalone directive like AREA, ENTRY, END, LTORG, ALIGN)
        size_t sp = t.find_first_of(" \t");
        std::string first = (sp == std::string::npos) ? t : t.substr(0, sp);
        std::string ufirst = toUpper(first);
        static const char* col0Directives[] = {
            "AREA","ENTRY","END","EXPORT","IMPORT","EXTERN","GLOBAL",".GLOBAL",
            ".TEXT",".DATA",".WORD",".HWORD",".BYTE",".ASCII",".ASCIZ",".SPACE",
            ".ALIGN",".END",".EQU","LTORG","ALIGN","DCD","DCW","DCB","SPACE","FILL"
        };
        bool isDir = false;
        for (const char* d : col0Directives) {
            if (ufirst == d) { isDir = true; break; }
        }
        if (!isDir) {
            pl.label = ufirst;
            t = (sp == std::string::npos) ? "" : trim(t.substr(sp));
        }
    }

    if (t.empty()) return pl;
    size_t sp = t.find_first_of(" \t");
    if (sp == std::string::npos) {
        pl.op = toUpper(t);
    } else {
        pl.op = toUpper(t.substr(0, sp));
        pl.rest = trim(t.substr(sp));
    }
    return pl;
}

struct LiteralEntry {
    uint32_t value;
    uint32_t addr;
};

} // namespace

AsmResult ArmAssembler::assemble(const std::string& source, Lpc2148Memory& mem) {
    AsmResult res;
    mem.resetAll();

    SymTable syms;
    syms.initLpc2148();

    std::vector<ParsedLine> lines;
    std::istringstream iss(source);
    std::string raw;
    int lineNo = 1;
    while (std::getline(iss, raw)) {
        if (!raw.empty() && raw.back() == '\r') raw.pop_back();
        lines.push_back(parseSourceLine(raw, lineNo++));
    }

    // Two-pass assembly
    std::vector<LiteralEntry> litPool;
    uint32_t maxFlashEnd = 0;

    for (int pass = 0; pass < 2; ++pass) {
        bool inDataArea = false;
        uint32_t codePc = 0x00000000;
        uint32_t dataPc = 0x40000000;
        size_t litCursor = 0;
        size_t litEmitCursor = 0;
        bool seenEnd = false;

        auto curPc = [&]() -> uint32_t& { return inDataArea ? dataPc : codePc; };

        auto emitByte = [&](uint8_t b, int lnum) {
            uint32_t addr = curPc();
            if (pass == 1) {
                if (inDataArea) mem.writeSramDirect(addr, b);
                else mem.writeFlashDirect(addr, b);
                (void)lnum;
            }
            curPc() += 1;
        };

        auto emitWord = [&](uint32_t w, int lnum, bool recordCode) {
            uint32_t addr = curPc();
            if (pass == 1) {
                for (int i = 0; i < 4; ++i) {
                    uint8_t b = static_cast<uint8_t>((w >> (i * 8)) & 0xFFu);
                    if (inDataArea) mem.writeSramDirect(addr + i, b);
                    else mem.writeFlashDirect(addr + i, b);
                }
                if (!inDataArea && recordCode) {
                    if (res.addrToLine.find(addr) == res.addrToLine.end()) res.addrToLine[addr] = lnum;
                    if (res.lineToAddr.find(lnum) == res.lineToAddr.end()) res.lineToAddr[lnum] = addr;
                    res.codeAddrs.push_back(addr);
                }
            }
            curPc() += 4;
            if (!inDataArea && curPc() > maxFlashEnd) maxFlashEnd = curPc();
        };

        for (const auto& pl : lines) {
            if (seenEnd) break;

            // Handle EQU / RN before recording label as address
            if (pl.op == "EQU" && !pl.label.empty()) {
                uint32_t v = 0;
                if (parseExpr(pl.rest, syms, v)) {
                    syms.symbols[pl.label] = v;
                } else if (pass == 1) {
                    res.messages.push_back({pl.lineNum, true, "Cannot evaluate EQU expression: " + pl.rest});
                }
                continue;
            }
            if (pl.op == "RN" && !pl.label.empty()) {
                int r = parseReg(pl.rest, syms);
                if (r >= 0) syms.regAliases[pl.label] = r;
                else if (pass == 1) res.messages.push_back({pl.lineNum, true, "Invalid register in RN: " + pl.rest});
                continue;
            }
            if (pl.op == ".EQU") {
                auto ops = splitOperands(pl.rest);
                if (ops.size() == 2) {
                    uint32_t v = 0;
                    if (parseExpr(ops[1], syms, v)) syms.symbols[toUpper(ops[0])] = v;
                }
                continue;
            }

            if (!pl.label.empty()) {
                syms.symbols[pl.label] = curPc();
                if (pass == 1) {
                    res.labelsByAddr[curPc()] = pl.label;
                }
            }

            if (pl.op.empty()) continue;

            // Directives
            if (pl.op == "AREA") {
                std::string u = toUpper(pl.rest);
                inDataArea = (u.find("DATA") != std::string::npos || u.find("READWRITE") != std::string::npos);
                continue;
            }
            if (pl.op == ".TEXT") { inDataArea = false; continue; }
            if (pl.op == ".DATA") { inDataArea = true; continue; }
            if (pl.op == "ENTRY") {
                if (pass == 1) res.entryPoint = curPc();
                continue;
            }
            if (pl.op == "EXPORT" || pl.op == "IMPORT" || pl.op == "EXTERN" || pl.op == "GLOBAL" || pl.op == ".GLOBAL") {
                continue;
            }
            if (pl.op == "ALIGN" || pl.op == ".ALIGN") {
                uint32_t align = 4;
                if (!pl.rest.empty()) parseExpr(pl.rest, syms, align);
                if (align == 0) align = 4;
                while (curPc() % align != 0) emitByte(0, pl.lineNum);
                continue;
            }
            if (pl.op == "LTORG") {
                while (curPc() % 4 != 0) emitByte(0, pl.lineNum);
                while (litEmitCursor < litPool.size()) {
                    if (pass == 0) litPool[litEmitCursor].addr = curPc();
                    emitWord(litPool[litEmitCursor].value, pl.lineNum, true);
                    litEmitCursor++;
                }
                continue;
            }
            if (pl.op == "END" || pl.op == ".END") {
                seenEnd = true;
                break;
            }
            if (pl.op == "SPACE" || pl.op == ".SPACE" || pl.op == "FILL") {
                uint32_t n = 0;
                if (parseExpr(pl.rest, syms, n)) {
                    for (uint32_t i = 0; i < n; ++i) emitByte(0, pl.lineNum);
                }
                continue;
            }
            if (pl.op == "DCD" || pl.op == ".WORD") {
                while (curPc() % 4 != 0) emitByte(0, pl.lineNum);
                for (const auto& op : splitOperands(pl.rest)) {
                    uint32_t v = 0;
                    if (!parseExpr(op, syms, v) && pass == 1) {
                        res.messages.push_back({pl.lineNum, true, "Invalid DCD operand: " + op});
                    }
                    emitWord(v, pl.lineNum, true);
                }
                continue;
            }
            if (pl.op == "DCW" || pl.op == ".HWORD") {
                while (curPc() % 2 != 0) emitByte(0, pl.lineNum);
                for (const auto& op : splitOperands(pl.rest)) {
                    uint32_t v = 0;
                    parseExpr(op, syms, v);
                    emitByte(static_cast<uint8_t>(v & 0xFF), pl.lineNum);
                    emitByte(static_cast<uint8_t>((v >> 8) & 0xFF), pl.lineNum);
                }
                continue;
            }
            if (pl.op == "DCB" || pl.op == ".BYTE" || pl.op == ".ASCII" || pl.op == ".ASCIZ") {
                for (const auto& op : splitOperands(pl.rest)) {
                    if (op.size() >= 2 && op.front() == '"' && op.back() == '"') {
                        for (size_t i = 1; i + 1 < op.size(); ++i) emitByte(static_cast<uint8_t>(op[i]), pl.lineNum);
                        if (pl.op == ".ASCIZ") emitByte(0, pl.lineNum);
                    } else {
                        uint32_t v = 0;
                        parseExpr(op, syms, v);
                        emitByte(static_cast<uint8_t>(v & 0xFF), pl.lineNum);
                    }
                }
                continue;
            }

            // Ensure 4-byte alignment for ARM instructions
            while (curPc() % 4 != 0) emitByte(0, pl.lineNum);

            uint32_t pc = curPc();
            uint32_t instr = 0;
            bool ok = false;
            auto ops = splitOperands(pl.rest);

            // Pseudo: NOP
            if (pl.op == "NOP") {
                emitWord(0xE1A00000u, pl.lineNum, true);
                continue;
            }

            // Pseudo: PUSH / POP
            if (pl.op == "PUSH" || pl.op == "POP") {
                uint32_t mask = 0;
                if (ops.size() == 1 && parseRegList(ops[0], syms, mask)) {
                    if (pl.op == "PUSH") instr = 0xE92D0000u | mask;
                    else                 instr = 0xE8BD0000u | mask;
                    ok = true;
                }
                if (!ok && pass == 1) res.messages.push_back({pl.lineNum, true, "Invalid PUSH/POP register list"});
                emitWord(instr, pl.lineNum, true);
                continue;
            }

            // Parse mnemonic + condition + suffix
            std::string mop = pl.op;
            uint32_t cond = 0xEu;

            // Check fixed mnemonics first: B / BL / BX
            auto matchCondSuffix = [&](const std::string& base, uint32_t& outCond, std::string& restSuf) -> bool {
                if (mop.rfind(base, 0) != 0) return false;
                size_t p = base.size();
                if (p == mop.size()) { outCond = 0xE; restSuf = ""; return true; }
                int c = parseCondCode(mop, p);
                outCond = static_cast<uint32_t>(c);
                restSuf = mop.substr(p);
                return true;
            };

            // SWI
            std::string suf;
            if (matchCondSuffix("SWI", cond, suf) && suf.empty()) {
                uint32_t imm = 0;
                if (ops.size() == 1 && parseExpr(ops[0], syms, imm)) {
                    instr = (cond << 28) | 0x0F000000u | (imm & 0x00FFFFFFu);
                    ok = true;
                }
                if (!ok && pass == 1) res.messages.push_back({pl.lineNum, true, "Invalid SWI operand"});
                emitWord(instr, pl.lineNum, true);
                continue;
            }

            // BX
            if (matchCondSuffix("BX", cond, suf) && suf.empty()) {
                int rm = (ops.size() == 1) ? parseReg(ops[0], syms) : -1;
                if (rm >= 0) {
                    instr = (cond << 28) | 0x012FFF10u | static_cast<uint32_t>(rm);
                    ok = true;
                }
                if (!ok && pass == 1) res.messages.push_back({pl.lineNum, true, "Invalid BX operand"});
                emitWord(instr, pl.lineNum, true);
                continue;
            }

            // BL / B (be careful not to match BIC, BFC, etc.)
            bool isBL = (mop.rfind("BL", 0) == 0 && (mop.size() == 2 || mop.size() == 4));
            bool isB  = (!isBL && mop[0] == 'B' && mop.rfind("BIC", 0) != 0 && (mop.size() == 1 || mop.size() == 3));
            if (isBL || isB) {
                size_t p = isBL ? 2 : 1;
                uint32_t bcond = 0xE;
                if (p < mop.size()) {
                    bcond = static_cast<uint32_t>(parseCondCode(mop, p));
                }
                if (p == mop.size() && ops.size() == 1) {
                    uint32_t target = 0;
                    if (parseExpr(ops[0], syms, target)) {
                        int32_t diff = static_cast<int32_t>(target) - static_cast<int32_t>(pc + 8);
                        instr = (bcond << 28) | (isBL ? 0x0B000000u : 0x0A000000u) | ((static_cast<uint32_t>(diff >> 2)) & 0x00FFFFFFu);
                        ok = true;
                    } else if (pass == 0) {
                        ok = true;
                    }
                    if (!ok && pass == 1) res.messages.push_back({pl.lineNum, true, "Unresolved branch target: " + ops[0]});
                    emitWord(instr, pl.lineNum, true);
                    continue;
                }
            }

            // ADR Rd, label
            if (matchCondSuffix("ADR", cond, suf) && suf.empty()) {
                int rd = (ops.size() == 2) ? parseReg(ops[0], syms) : -1;
                uint32_t target = 0;
                if (rd >= 0 && parseExpr(ops[1], syms, target)) {
                    int32_t diff = static_cast<int32_t>(target) - static_cast<int32_t>(pc + 8);
                    uint32_t enc = 0;
                    if (diff >= 0 && encodeArmImm(static_cast<uint32_t>(diff), enc)) {
                        instr = (cond << 28) | (1u << 25) | (0x4u << 21) | (15u << 16) | (static_cast<uint32_t>(rd) << 12) | enc;
                        ok = true;
                    } else if (diff < 0 && encodeArmImm(static_cast<uint32_t>(-diff), enc)) {
                        instr = (cond << 28) | (1u << 25) | (0x2u << 21) | (15u << 16) | (static_cast<uint32_t>(rd) << 12) | enc;
                        ok = true;
                    }
                } else if (pass == 0) {
                    ok = true;
                }
                if (!ok && pass == 1) res.messages.push_back({pl.lineNum, true, "Invalid ADR"});
                emitWord(instr, pl.lineNum, true);
                continue;
            }

            // MRS / MSR
            if (matchCondSuffix("MRS", cond, suf) && suf.empty()) {
                int rd = (ops.size() == 2) ? parseReg(ops[0], syms) : -1;
                std::string psr = (ops.size() == 2) ? toUpper(ops[1]) : "";
                if (rd >= 0 && (psr == "CPSR" || psr == "SPSR")) {
                    instr = (cond << 28) | 0x010F0000u | ((psr == "SPSR" ? 1u : 0u) << 22) | (static_cast<uint32_t>(rd) << 12);
                    ok = true;
                }
                if (!ok && pass == 1) res.messages.push_back({pl.lineNum, true, "Invalid MRS"});
                emitWord(instr, pl.lineNum, true);
                continue;
            }
            if (matchCondSuffix("MSR", cond, suf) && suf.empty() && ops.size() == 2) {
                std::string psr = toUpper(ops[0]);
                bool useSpsr = (psr.rfind("SPSR", 0) == 0);
                uint32_t fields = 0;
                size_t us = psr.find('_');
                if (us == std::string::npos) fields = 0xF;
                else {
                    for (size_t k = us + 1; k < psr.size(); ++k) {
                        if (psr[k] == 'C') fields |= 1;
                        if (psr[k] == 'X') fields |= 2;
                        if (psr[k] == 'S') fields |= 4;
                        if (psr[k] == 'F') fields |= 8;
                    }
                }
                int rm = parseReg(ops[1], syms);
                if (rm >= 0) {
                    instr = (cond << 28) | 0x0120F000u | (useSpsr ? (1u << 22) : 0u) | (fields << 16) | static_cast<uint32_t>(rm);
                    ok = true;
                } else {
                    uint32_t imm = 0, enc = 0;
                    if (parseExpr(ops[1], syms, imm) && encodeArmImm(imm, enc)) {
                        instr = (cond << 28) | 0x0320F000u | (useSpsr ? (1u << 22) : 0u) | (fields << 16) | enc;
                        ok = true;
                    }
                }
                if (!ok && pass == 1) res.messages.push_back({pl.lineNum, true, "Invalid MSR"});
                emitWord(instr, pl.lineNum, true);
                continue;
            }

            // MUL / MLA
            if (mop.rfind("MUL", 0) == 0 || mop.rfind("MLA", 0) == 0) {
                bool isMla = (mop.rfind("MLA", 0) == 0);
                size_t p = 3;
                cond = static_cast<uint32_t>(parseCondCode(mop, p));
                bool S = (p < mop.size() && mop[p] == 'S');
                if (S) p++;
                if (p == mop.size() && ops.size() == (isMla ? 4u : 3u)) {
                    int rd = parseReg(ops[0], syms);
                    int rm = parseReg(ops[1], syms);
                    int rs = parseReg(ops[2], syms);
                    int rn = isMla ? parseReg(ops[3], syms) : 0;
                    if (rd >= 0 && rm >= 0 && rs >= 0 && rn >= 0) {
                        instr = (cond << 28) | (isMla ? (1u << 21) : 0u) | (S ? (1u << 20) : 0u) |
                                (static_cast<uint32_t>(rd) << 16) | (static_cast<uint32_t>(rn) << 12) |
                                (static_cast<uint32_t>(rs) << 8) | 0x90u | static_cast<uint32_t>(rm);
                        ok = true;
                    }
                }
                if (!ok && pass == 1) res.messages.push_back({pl.lineNum, true, "Invalid MUL/MLA"});
                emitWord(instr, pl.lineNum, true);
                continue;
            }

            // LDM / STM
            if (mop.rfind("LDM", 0) == 0 || mop.rfind("STM", 0) == 0) {
                bool isLdm = (mop.rfind("LDM", 0) == 0);
                size_t p = 3;
                std::string rem = mop.substr(3);
                // Could be LDMFD or LDMEQFD
                std::string mode;
                if (rem.size() >= 2) {
                    std::string tail2 = rem.substr(rem.size() - 2);
                    if (tail2 == "IA" || tail2 == "IB" || tail2 == "DA" || tail2 == "DB" ||
                        tail2 == "FD" || tail2 == "ED" || tail2 == "FA" || tail2 == "EA") {
                        mode = tail2;
                        rem = rem.substr(0, rem.size() - 2);
                    }
                }
                size_t cp = 0;
                cond = rem.empty() ? 0xEu : static_cast<uint32_t>(parseCondCode(rem, cp));
                if (mode.empty()) mode = "IA";
                bool P = false, U = true;
                if (mode == "IA") { P = false; U = true; }
                else if (mode == "IB") { P = true; U = true; }
                else if (mode == "DA") { P = false; U = false; }
                else if (mode == "DB") { P = true; U = false; }
                else if (mode == "FD") { P = !isLdm; U = isLdm; }
                else if (mode == "ED") { P = isLdm; U = isLdm; }
                else if (mode == "FA") { P = !isLdm; U = !isLdm; }
                else if (mode == "EA") { P = isLdm; U = !isLdm; }

                if (ops.size() == 2) {
                    std::string rnStr = ops[0];
                    bool W = (!rnStr.empty() && rnStr.back() == '!');
                    if (W) rnStr.pop_back();
                    int rn = parseReg(rnStr, syms);
                    uint32_t mask = 0;
                    if (rn >= 0 && parseRegList(ops[1], syms, mask)) {
                        instr = (cond << 28) | (1u << 27) | (P ? (1u << 24) : 0u) | (U ? (1u << 23) : 0u) |
                                (W ? (1u << 21) : 0u) | (isLdm ? (1u << 20) : 0u) |
                                (static_cast<uint32_t>(rn) << 16) | mask;
                        ok = true;
                    }
                }
                (void)p;
                if (!ok && pass == 1) res.messages.push_back({pl.lineNum, true, "Invalid LDM/STM"});
                emitWord(instr, pl.lineNum, true);
                continue;
            }

            // Single Data Transfer: LDR / STR (+ B / H / SB / SH)
            if (mop.rfind("LDR", 0) == 0 || mop.rfind("STR", 0) == 0) {
                bool isLdr = (mop.rfind("LDR", 0) == 0);
                std::string rem = mop.substr(3);
                bool isB = false, isH = false, isSB = false, isSH = false;
                if (rem.size() >= 2 && rem.substr(rem.size() - 2) == "SB") { isSB = true; rem = rem.substr(0, rem.size() - 2); }
                else if (rem.size() >= 2 && rem.substr(rem.size() - 2) == "SH") { isSH = true; rem = rem.substr(0, rem.size() - 2); }
                else if (!rem.empty() && rem.back() == 'B') { isB = true; rem.pop_back(); }
                else if (!rem.empty() && rem.back() == 'H') { isH = true; rem.pop_back(); }

                size_t cp = 0;
                cond = rem.empty() ? 0xEu : static_cast<uint32_t>(parseCondCode(rem, cp));

                if (ops.size() >= 2) {
                    int rd = parseReg(ops[0], syms);
                    std::string rhs = ops[1];
                    for (size_t k = 2; k < ops.size(); ++k) rhs += "," + ops[k];
                    rhs = trim(rhs);

                    // Pseudo: LDR Rd, =expr
                    if (isLdr && !isB && !isH && !isSB && !isSH && rd >= 0 && !rhs.empty() && rhs[0] == '=') {
                        uint32_t val = 0;
                        bool hasVal = parseExpr(rhs.substr(1), syms, val);
                        uint32_t enc = 0;
                        if (hasVal && encodeArmImm(val, enc)) {
                            instr = (cond << 28) | (1u << 25) | (0xDu << 21) | (static_cast<uint32_t>(rd) << 12) | enc;
                            ok = true;
                        } else if (hasVal && encodeArmImm(~val, enc)) {
                            instr = (cond << 28) | (1u << 25) | (0xFu << 21) | (static_cast<uint32_t>(rd) << 12) | enc;
                            ok = true;
                        } else {
                            // Literal pool
                            if (pass == 0) {
                                litPool.push_back({val, 0});
                                ok = true;
                            } else {
                                uint32_t litAddr = litPool[litCursor].addr;
                                litCursor++;
                                int32_t diff = static_cast<int32_t>(litAddr) - static_cast<int32_t>(pc + 8);
                                bool U = diff >= 0;
                                uint32_t absd = static_cast<uint32_t>(U ? diff : -diff);
                                instr = (cond << 28) | (1u << 26) | (1u << 24) | (U ? (1u << 23) : 0u) |
                                        (1u << 20) | (15u << 16) | (static_cast<uint32_t>(rd) << 12) | (absd & 0xFFFu);
                                ok = true;
                            }
                        }
                        if (!ok && pass == 1) res.messages.push_back({pl.lineNum, true, "Unresolved literal: " + rhs});
                        emitWord(instr, pl.lineNum, true);
                        continue;
                    }

                    // PC-relative label: LDR Rd, label
                    if (rd >= 0 && !rhs.empty() && rhs[0] != '[') {
                        uint32_t target = 0;
                        if (parseExpr(rhs, syms, target)) {
                            int32_t diff = static_cast<int32_t>(target) - static_cast<int32_t>(pc + 8);
                            bool U = diff >= 0;
                            uint32_t absd = static_cast<uint32_t>(U ? diff : -diff);
                            instr = (cond << 28) | (1u << 26) | (1u << 24) | (U ? (1u << 23) : 0u) |
                                    (isB ? (1u << 22) : 0u) | (isLdr ? (1u << 20) : 0u) |
                                    (15u << 16) | (static_cast<uint32_t>(rd) << 12) | (absd & 0xFFFu);
                            ok = true;
                        } else if (pass == 0) {
                            ok = true;
                        }
                        if (!ok && pass == 1) res.messages.push_back({pl.lineNum, true, "Unresolved LDR/STR target: " + rhs});
                        emitWord(instr, pl.lineNum, true);
                        continue;
                    }

                    // Bracketed addressing: [Rn{, offset}]{!} or [Rn], offset
                    if (rd >= 0 && !rhs.empty() && rhs[0] == '[') {
                        size_t rbr = rhs.find(']');
                        if (rbr != std::string::npos) {
                            std::string inside = rhs.substr(1, rbr - 1);
                            std::string after = trim(rhs.substr(rbr + 1));
                            bool P = true, W = false;
                            std::string offStr;
                            if (after == "!") {
                                W = true;
                            } else if (!after.empty() && after[0] == ',') {
                                P = false;
                                offStr = trim(after.substr(1));
                            }
                            auto inParts = splitOperands(inside);
                            int rn = inParts.empty() ? -1 : parseReg(inParts[0], syms);
                            if (inParts.size() >= 2 && P) {
                                offStr = inParts[1];
                                if (inParts.size() >= 3) offStr += "," + inParts[2];
                            }
                            if (rn >= 0) {
                                bool U = true;
                                bool I = false;
                                uint32_t offEnc = 0;
                                if (!offStr.empty()) {
                                    std::string os = trim(offStr);
                                    if (os[0] == '-') { U = false; os = trim(os.substr(1)); }
                                    else if (os[0] == '+') { U = true; os = trim(os.substr(1)); }

                                    auto oparts = splitOperands(os);
                                    int rm = oparts.empty() ? -1 : parseReg(oparts[0], syms);
                                    if (rm >= 0) {
                                        I = true;
                                        uint32_t sh = 0;
                                        if (oparts.size() == 2) parseShift(oparts[1], syms, sh);
                                        offEnc = (sh & 0xFE0u) | static_cast<uint32_t>(rm);
                                    } else {
                                        uint32_t imm = 0;
                                        if (parseExpr(os, syms, imm)) {
                                            if (static_cast<int32_t>(imm) < 0) {
                                                U = !U;
                                                imm = static_cast<uint32_t>(-static_cast<int32_t>(imm));
                                            }
                                            offEnc = imm & 0xFFFu;
                                        }
                                    }
                                }

                                if (isH || isSB || isSH) {
                                    uint32_t shBits = isH ? 1u : (isSB ? 2u : 3u);
                                    uint32_t immH = (offEnc >> 4) & 0xFu;
                                    uint32_t immL = offEnc & 0xFu;
                                    instr = (cond << 28) | (P ? (1u << 24) : 0u) | (U ? (1u << 23) : 0u) |
                                            (!I ? (1u << 22) : 0u) | (W ? (1u << 21) : 0u) | (isLdr ? (1u << 20) : 0u) |
                                            (static_cast<uint32_t>(rn) << 16) | (static_cast<uint32_t>(rd) << 12) |
                                            (I ? (offEnc & 0xFu) : ((immH << 8) | immL)) | (shBits << 5) | 0x90u;
                                } else {
                                    instr = (cond << 28) | (1u << 26) | (I ? (1u << 25) : 0u) | (P ? (1u << 24) : 0u) |
                                            (U ? (1u << 23) : 0u) | (isB ? (1u << 22) : 0u) | (W ? (1u << 21) : 0u) |
                                            (isLdr ? (1u << 20) : 0u) | (static_cast<uint32_t>(rn) << 16) |
                                            (static_cast<uint32_t>(rd) << 12) | (offEnc & 0xFFFu);
                                }
                                ok = true;
                            }
                        }
                    }
                }
                if (!ok && pass == 1) res.messages.push_back({pl.lineNum, true, "Invalid LDR/STR syntax"});
                emitWord(instr, pl.lineNum, true);
                continue;
            }

            // Data Processing
            static const struct { const char* name; uint32_t op; } DP_TABLE[16] = {
                {"AND",0},{"EOR",1},{"SUB",2},{"RSB",3},{"ADD",4},{"ADC",5},{"SBC",6},{"RSC",7},
                {"TST",8},{"TEQ",9},{"CMP",10},{"CMN",11},{"ORR",12},{"MOV",13},{"BIC",14},{"MVN",15}
            };
            int dpIdx = -1;
            for (int i = 0; i < 16; ++i) {
                if (mop.rfind(DP_TABLE[i].name, 0) == 0) { dpIdx = i; break; }
            }
            if (dpIdx >= 0) {
                size_t p = 3;
                cond = static_cast<uint32_t>(parseCondCode(mop, p));
                bool S = (p < mop.size() && mop[p] == 'S');
                if (S) p++;
                uint32_t opCode = DP_TABLE[dpIdx].op;
                bool noRd = (opCode >= 8 && opCode <= 11);
                bool noRn = (opCode == 13 || opCode == 15);
                if (noRd) S = true;

                if (p == mop.size()) {
                    int rd = 0, rn = 0;
                    size_t op2Start = 0;
                    bool argsOk = true;
                    if (noRd) {
                        if (ops.size() < 2) argsOk = false;
                        else { rn = parseReg(ops[0], syms); op2Start = 1; }
                    } else if (noRn) {
                        if (ops.size() < 2) argsOk = false;
                        else { rd = parseReg(ops[0], syms); op2Start = 1; }
                    } else {
                        if (ops.size() < 3) argsOk = false;
                        else { rd = parseReg(ops[0], syms); rn = parseReg(ops[1], syms); op2Start = 2; }
                    }

                    if (argsOk && rd >= 0 && rn >= 0 && op2Start < ops.size()) {
                        int rm = parseReg(ops[op2Start], syms);
                        if (rm >= 0) {
                            uint32_t sh = 0;
                            bool shOk = true;
                            if (op2Start + 1 < ops.size()) shOk = parseShift(ops[op2Start + 1], syms, sh);
                            if (shOk) {
                                instr = (cond << 28) | (opCode << 21) | (S ? (1u << 20) : 0u) |
                                        (static_cast<uint32_t>(rn) << 16) | (static_cast<uint32_t>(rd) << 12) |
                                        sh | static_cast<uint32_t>(rm);
                                ok = true;
                            }
                        } else {
                            uint32_t imm = 0, enc = 0;
                            if (parseExpr(ops[op2Start], syms, imm)) {
                                if (encodeArmImm(imm, enc)) {
                                    instr = (cond << 28) | (1u << 25) | (opCode << 21) | (S ? (1u << 20) : 0u) |
                                            (static_cast<uint32_t>(rn) << 16) | (static_cast<uint32_t>(rd) << 12) | enc;
                                    ok = true;
                                } else if (opCode == 13 && encodeArmImm(~imm, enc)) {
                                    // MOV -> MVN auto-fallback
                                    instr = (cond << 28) | (1u << 25) | (15u << 21) | (S ? (1u << 20) : 0u) |
                                            (static_cast<uint32_t>(rd) << 12) | enc;
                                    ok = true;
                                }
                            } else if (pass == 0) {
                                ok = true;
                            }
                        }
                    }
                }
                if (!ok && pass == 1) res.messages.push_back({pl.lineNum, true, "Invalid instruction/operand: " + pl.op + " " + pl.rest});
                emitWord(instr, pl.lineNum, true);
                continue;
            }

            if (pass == 1) {
                res.messages.push_back({pl.lineNum, true, "Unknown instruction: " + pl.op});
            }
            emitWord(0, pl.lineNum, true);
        }

        // Flush remaining literal pool at end of code
        if (litEmitCursor < litPool.size()) {
            inDataArea = false;
            while (curPc() % 4 != 0) emitByte(0, 1);
            while (litEmitCursor < litPool.size()) {
                if (pass == 0) litPool[litEmitCursor].addr = curPc();
                emitWord(litPool[litEmitCursor].value, 1, true);
                litEmitCursor++;
            }
        }
        if (pass == 1) {
            res.codeSize = codePc;
            res.dataSize = (dataPc >= 0x40000000u) ? (dataPc - 0x40000000u) : 0;
        }
    }

    bool hasErr = false;
    for (const auto& m : res.messages) if (m.isError) { hasErr = true; break; }
    res.success = !hasErr;
    return res;
}

