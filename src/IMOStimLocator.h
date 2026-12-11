#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>
#include <utility>

namespace TMS::IM::RedressHook::OStimLocator {
    using Bytes = std::span<const std::uint8_t>;
    template<class T> T Read(Bytes b, std::size_t at) noexcept {
        T v{};
        if (at <= b.size() && sizeof(T) <= b.size() - at) std::memcpy(&v, b.data() + at, sizeof(T));
        return v;
    }
    struct Range {
        std::uint32_t start{}, end{};
        bool Contains(std::uint32_t rva) const noexcept { return start <= rva && rva < end; }
        bool operator==(const Range&) const = default;
    };
    struct Section { Range range; std::uint32_t flags{}; };
    struct Image {
        Bytes bytes;
        std::uint64_t base{};
        std::uint32_t size{};
        std::vector<Section> sections;
        std::vector<Range> functions;
        bool Parse(Bytes mapped, std::uint64_t loadedBase) {
            *this = {};
            bytes = mapped; base = loadedBase;
            if (!base || bytes.size() < 512 || Read<std::uint16_t>(bytes, 0) != 0x5A4D) return false;
            const auto pe = static_cast<std::size_t>(Read<std::uint32_t>(bytes, 0x3c));
            if (pe > bytes.size() || bytes.size() - pe < 24 || Read<std::uint32_t>(bytes, pe) != 0x4550 ||
                Read<std::uint16_t>(bytes, pe + 4) != 0x8664) return false;
            const auto n = Read<std::uint16_t>(bytes, pe + 6);
            const auto optSize = Read<std::uint16_t>(bytes, pe + 20);
            const auto opt = pe + 24;
            if (!n || n > 96 || optSize < 144 || optSize > bytes.size() - opt || Read<std::uint16_t>(bytes, opt) != 0x20B) return false;
            size = Read<std::uint32_t>(bytes, opt + 56);
            if (size != bytes.size() || Read<std::uint32_t>(bytes, opt + 108) < 4) return false;
            const auto sec = opt + optSize;
            if (n * std::size_t{40} > bytes.size() - sec) return false;
            for (std::size_t i = 0; i < n; ++i) {
                const auto s = sec + i * 40;
                const auto r = Read<std::uint32_t>(bytes, s + 12);
                auto len = Read<std::uint32_t>(bytes, s + 8);
                if (!len) len = Read<std::uint32_t>(bytes, s + 16);
                if (!len) continue;
                if (r >= size || len > size - r) return false;
                sections.push_back({{r, r + len}, Read<std::uint32_t>(bytes, s + 36)});
            }
            const auto p = Read<std::uint32_t>(bytes, opt + 136), length = Read<std::uint32_t>(bytes, opt + 140);
            if (!length || length % 12 || !InSection(p, length, 0x40000000u, 0x20000000u)) return false;
            struct Region { Range range; std::uint32_t unwind; };
            std::vector<Region> regions;
            regions.reserve(length / 12);
            for (std::size_t i = p; i < static_cast<std::size_t>(p) + length; i += 12) {
                const auto start = Read<std::uint32_t>(bytes, i), end = Read<std::uint32_t>(bytes, i+4);
                if (!start && !end) continue;
                if (start >= end || !InSection(start, end - start, 0x20000000u, 0)) return false;
                regions.push_back({{start,end},Read<std::uint32_t>(bytes,i+8)});
            }
            std::sort(regions.begin(), regions.end(), [](const auto& a, const auto& b) {return a.range.start < b.range.start;});
            functions.reserve(regions.size());
            std::size_t previousRoot = regions.size();
            for (std::size_t i=0; i<regions.size(); ++i) {
                auto index=i;
                for (unsigned depth=0;;++depth) {
                    if (depth>=64) return false;
                    const auto unwind=regions[index].unwind;
                    if (!Data(unwind,4)) return false;
                    const auto flags=bytes[unwind]>>3;
                    if (!(flags&4)) break;
                    if ((bytes[unwind]&7)!=1 || (flags&3)) return false;
                    const auto chainOffset=4u+2u*((static_cast<unsigned>(bytes[unwind+2])+1u)&~1u);
                    if (!Data(unwind,chainOffset+12)) return false;
                    const auto chain=unwind+chainOffset;
                    const auto start=Read<std::uint32_t>(bytes,chain), end=Read<std::uint32_t>(bytes,chain+4);
                    const auto parentUnwind=Read<std::uint32_t>(bytes,chain+8);
                    const auto parent=std::lower_bound(regions.begin(),regions.end(),start,
                        [](const auto& a, auto v){return a.range.start<v;});
                    if (parent==regions.end() || parent->range.start!=start || parent->range.end!=end ||
                        parent->unwind!=parentUnwind) return false;
                    const auto next=static_cast<std::size_t>(parent-regions.begin());
                    if (next==index) return false;
                    index=next;
                }
                if (i && regions[i-1].range.end>regions[i].range.start) return false;
                if (i && previousRoot==index && functions.back().end==regions[i].range.start)
                    functions.back().end=regions[i].range.end;
                else functions.push_back(regions[i].range);
                previousRoot = index;
            }
            return !functions.empty();
        }
        bool InSection(std::uint32_t r, std::size_t n, std::uint32_t required, std::uint32_t forbidden) const noexcept {
            for (const auto& s : sections)
                if (s.range.Contains(r) && n <= s.range.end-r && (s.flags & required)==required && !(s.flags & forbidden)) return true;
            return false;
        }
        bool Code(std::uint32_t r) const noexcept { return InSection(r, 1, 0x20000000u, 0); }
        bool Data(std::uint32_t r, std::size_t n) const noexcept { return InSection(r,n,0x40000000u,0x20000000u); }
        std::uint32_t Pointer(std::uint32_t r) const noexcept {
            if (!Data(r,8)) return 0;
            const auto v = Read<std::uint64_t>(bytes,r);
            return v >= base && v-base < size ? static_cast<std::uint32_t>(v-base) : 0;
        }
        bool Entry(std::uint32_t r) const noexcept {
            auto it = std::lower_bound(functions.begin(), functions.end(), r, [](auto a, auto v){return a.start < v;});
            return it != functions.end() && it->start == r;
        }
        std::uint32_t Rel(std::uint32_t at, std::uint32_t after) const noexcept {
            const auto v = static_cast<std::int64_t>(after) + Read<std::int32_t>(bytes,at);
            return v > 0 && v < size ? static_cast<std::uint32_t>(v) : 0;
        }
        std::string_view String(std::uint32_t r, std::size_t max=192) const noexcept {
            if (r >= bytes.size()) return {};
            max = std::min(max, bytes.size()-r);
            std::size_t limit = 0;
            for (const auto& s : sections) {
                if (s.range.Contains(r) && (s.flags & 0x40000000u) && !(s.flags & 0x20000000u))
                    limit = std::max(limit, std::min(max, static_cast<std::size_t>(s.range.end-r)));
            }
            std::size_t n=0;
            while (n < limit) {
                const auto c=bytes[r+n];
                if (!c) return {reinterpret_cast<const char*>(bytes.data()+r),n};
                if (c < 32 || c > 126) return {};
                ++n;
            }
            return {};
        }
        bool ArgsTable(std::uint32_t table, std::uint32_t& pack) const noexcept {
            if (table < 8 || !InSection(table-8,24,0x40000000u,0xA0000000u)) return false;
            const auto col=Pointer(table-8);
            if (!Data(col,24) || Read<std::uint32_t>(bytes,col)!=1 || Read<std::uint32_t>(bytes,col+4)!=0 ||
                Read<std::uint32_t>(bytes,col+8)!=0 || Read<std::uint32_t>(bytes,col+20)!=col) return false;
            const auto type=Read<std::uint32_t>(bytes,col+12);
            if (!Data(type,16)) return false;
            const auto name=String(type+16);
            if (name != ".?AV?$FunctionArguments@XPEAVTESForm@RE@@H_N_N@BSScript@RE@@") return false;
            const auto destructor=Pointer(table), target=Pointer(table+8);
            if (!Code(destructor) || !Code(target) || !Entry(target) || target==destructor) return false;
            pack=target; return true;
        }
        std::vector<std::uint32_t> DirectReturns(Range from, std::uint32_t target) const {
            std::vector<std::uint32_t> out;
            for (auto r=from.start; r+5<=from.end; ++r)
                if (bytes[r]==0xE8 && Rel(r+1,r+5)==target && r+5<from.end) out.push_back(r+5);
            return out;
        }
    };
    inline bool CallReturn(Bytes code, std::uint32_t returnRva, std::uint32_t imageSize,
        std::uint32_t directTarget=0, bool allowIndirect=true) noexcept {
        if (code.size()!=6) return false;
        if (code[1]==0xE8) {
            const auto target=static_cast<std::int64_t>(returnRva)+Read<std::int32_t>(code,2);
            if (target>0 && target<imageSize && (!directTarget || target==directTarget)) return true;
        }
        if (!allowIndirect) return false;
        if (code[4]==0xFF && ((code[5]&0xF8)==0xD0 || ((code[5]&0xF8)==0x10 && (code[5]&7)!=4 && (code[5]&7)!=5))) return true;
        if (code[3]==0xFF && (code[4]&0xF8)==0x50 && (code[4]&7)!=4) return true;
        return code[0]==0xFF && (((code[1]&0xF8)==0x90 && (code[1]&7)!=4) || code[1]==0x15);
    }
    struct Layout {
        Range dispatch, redress, freeActor, closeThread;
        std::uint32_t packTable{}, packFunction{};
        std::vector<std::uint32_t> redressReturns, closeReturns;
        bool Matches(std::span<const std::uint32_t> frames) const noexcept {
            if (frames.size()<4 || !dispatch.Contains(frames[0]) || !redress.Contains(frames[1]) ||
                !freeActor.Contains(frames[2]) || !closeThread.Contains(frames[3])) return false;
            return std::find(redressReturns.begin(),redressReturns.end(),frames[1])!=redressReturns.end() &&
                std::find(closeReturns.begin(),closeReturns.end(),frames[3])!=closeReturns.end();
        }
    };
    struct Anchors { Range range; bool actor{}, equip{}, redress{}, undress{}, freeActor{}, closeThread{}; };
    inline bool Locate(const Image& image, Layout& result, std::string_view& reason) {
        result={};
        std::vector<Range> wrappers, closes;
        std::vector<Anchors> redresses, frees;
        const auto b=image.bytes;
        for (const auto f : image.functions) {
            Anchors a{}; a.range=f;
            for (auto r=f.start; r+7<=f.end; ++r) {
                if ((b[r]&0xF8)!=0x48 || b[r+1]!=0x8D || (b[r+2]&0xC7)!=5) continue;
                const auto ref=image.Rel(r+3,r+7);
                if (!image.Data(ref,1)) continue;
                const auto c=b[ref];
                if (c!='A' && c!='E' && c!='R' && c!='O' && c!='v' && c!='f' && c!='c' && c!='T') continue;
                const auto text=image.String(ref);
                a.actor |= text=="Actor";
                a.equip |= text=="EquipItemEx";
                a.redress |= text=="Redress";
                a.undress |= text=="OUndress";
                a.freeActor |= text.find("ThreadActor::free(")!=std::string_view::npos || text.starts_with("freeing actor ");
                a.closeThread |= text.find("Thread::close(")!=std::string_view::npos || text.starts_with("closing thread ");
            }
            if (a.actor && a.equip) wrappers.push_back(f);
            if (a.redress && a.undress) redresses.push_back(a);
            if (a.freeActor) frees.push_back(a);
            if (a.closeThread) closes.push_back(f);
        }
        if (wrappers.size()!=1) { reason="EQUIP_WRAPPER_NOT_UNIQUE"; return false; }
        if (closes.size()!=1) { reason="CLOSE_FUNCTION_NOT_UNIQUE"; return false; }
        result.dispatch=wrappers.front();
        result.closeThread=closes.front();
        for (const auto& a:frees) {
            if (!a.redress || !a.undress) continue;
            auto returns=image.DirectReturns(result.closeThread,a.range.start);
            if (returns.empty()) continue;
            if (!result.closeReturns.empty()) { reason="FREE_FUNCTION_NOT_UNIQUE"; return false; }
            result.freeActor=a.range; result.closeReturns=std::move(returns);
        }
        if (result.closeReturns.empty()) { reason="CLOSE_FREE_EDGE_MISSING"; return false; }
        for (const auto& a:redresses) {
            if (a.range==result.freeActor) continue;
            auto returns=image.DirectReturns(a.range,result.dispatch.start);
            if (returns.empty()) continue;
            if (!result.redressReturns.empty()) { reason="REDRESS_CALLER_NOT_UNIQUE"; return false; }
            result.redress=a.range; result.redressReturns=std::move(returns);
        }
        if (result.redressReturns.empty()) { reason="REDRESS_CALLER_MISSING"; return false; }
        for (auto r=result.dispatch.start; r+7<=result.dispatch.end; ++r) {
            if ((b[r]&0xF8)!=0x48 || b[r+1]!=0x8D || (b[r+2]&0xC7)!=5) continue;
            const auto ref=image.Rel(r+3,r+7); std::uint32_t pack{};
            if (!image.ArgsTable(ref,pack)) continue;
            if (result.packTable && result.packTable!=ref) { reason="ARG_TABLE_NOT_UNIQUE"; return false; }
            result.packTable=ref; result.packFunction=pack;
        }
        if (!result.packTable) { reason="ARG_TABLE_MISSING"; return false; }
        reason="OK"; return true;
    }
}
