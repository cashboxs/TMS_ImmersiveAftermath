#include "IMShared.h"
#include "IMRedressHook.h"
#include "IMRedressCapture.h"
#include "IMOStimLocator.h"
#include "RE/I/IFunctionArguments.h"
#include "RE/I/IObjectHandlePolicy.h"
#include "RE/P/PackUnpack.h"
#include "RE/V/VirtualMachine.h"
#include "RE/T/TESEquipEvent.h"
#include "SKSE/Events.h"
#include <intrin.h>
#include <array>
#include <exception>
#include <vector>
#include <type_traits>

namespace TMS::IM::RedressHook {
    namespace {
        using VM = RE::BSScript::IVirtualMachine;
        using Args = RE::BSScript::IFunctionArguments;
        using Callback = RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor>;
        using Variables = RE::BSScrapArray<RE::BSScript::Variable>;
        using Dispatch = bool (*)(VM*, RE::VMHandle, const RE::BSFixedString&,
            const RE::BSFixedString&, Args*, Callback&);
        using Pack = bool (*)(const Args*, Variables&);
        using DispatchMember = bool (VM::*)(RE::VMHandle, const RE::BSFixedString&,
            const RE::BSFixedString&, Args*, Callback&);
        static_assert(std::is_same_v<decltype(&VM::DispatchMethodCall2), DispatchMember>);

        constexpr std::size_t kDispatchSlot = 0x28;
        constexpr std::size_t kPackSlot = 1;
        std::atomic<Dispatch> g_dispatch{ nullptr };
        std::atomic<Pack> g_pack{ nullptr };
        std::atomic<void**> g_packSlot{ nullptr };
        std::mutex g_packMutex;
        std::uintptr_t g_ostimBase = 0;
        std::size_t g_ostimSize = 0;
        std::atomic_bool g_verified{false};
        OStimLocator::Layout g_layout;
        bool g_modSinkRegistered = false;
        bool g_equipSinkRegistered = false;

        struct Context {
            const Args* args;
            const Variables* cached = nullptr;
        };
        thread_local Context* g_context = nullptr;

        bool InOStim(std::uintptr_t address) {
            return g_ostimBase && address >= g_ostimBase && address - g_ostimBase < g_ostimSize;
        }

        bool ReadBytes(std::uintptr_t address, void* value, std::size_t length) {
            SIZE_T read = 0;
            return address && ::ReadProcessMemory(::GetCurrentProcess(),
                reinterpret_cast<const void*>(address), value, length, &read) && read == length;
        }

        template<class T> bool ReadLocal(std::uintptr_t address, T& value) {
            return ReadBytes(address, &value, sizeof(value));
        }

        bool FindOStim() {
            const auto module = ::GetModuleHandleW(L"OStim.dll");
            const auto base = reinterpret_cast<std::uintptr_t>(module);
            IMAGE_DOS_HEADER dos{};
            IMAGE_NT_HEADERS64 nt{};
            if (!base || !ReadLocal(base, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE ||
                dos.e_lfanew <= 0 || dos.e_lfanew > 0x100000 || !ReadLocal(base + dos.e_lfanew, nt) ||
                nt.Signature != IMAGE_NT_SIGNATURE || nt.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
                nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return false;
            const auto size = nt.OptionalHeader.SizeOfImage;
            if (size < 0x1000 || size > 0x40000000) return false;
            g_ostimBase = base;
            g_ostimSize = size;
            spdlog::info("[Redress] OStim image base=0x{:X} size=0x{:X}", base, size);
            return true;
        }

        bool LocateOStim() {
            try {
                IMAGE_DOS_HEADER dos{};
                IMAGE_NT_HEADERS64 nt{};
                if (!ReadLocal(g_ostimBase, dos) || !ReadLocal(g_ostimBase + dos.e_lfanew, nt)) return false;
                const auto header = nt.OptionalHeader.SizeOfHeaders;
                const auto sections = static_cast<std::size_t>(dos.e_lfanew) + 24 + nt.FileHeader.SizeOfOptionalHeader;
                if (!header || header > g_ostimSize || !nt.FileHeader.NumberOfSections ||
                    nt.FileHeader.NumberOfSections > 96 || sections > header ||
                    nt.FileHeader.NumberOfSections * sizeof(IMAGE_SECTION_HEADER) > header-sections) return false;
                std::vector<std::uint8_t> mapped(g_ostimSize);
                if (!ReadBytes(g_ostimBase, mapped.data(), header)) return false;
                for (std::size_t i=0; i<nt.FileHeader.NumberOfSections; ++i) {
                    IMAGE_SECTION_HEADER section{};
                    std::memcpy(&section, mapped.data()+sections+i*sizeof(section),sizeof(section));
                    if (!(section.Characteristics & (IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_EXECUTE)) ||
                        (section.Characteristics & IMAGE_SCN_MEM_DISCARDABLE)) continue;
                    const auto rva=section.VirtualAddress;
                    const auto length=section.Misc.VirtualSize ? section.Misc.VirtualSize : section.SizeOfRawData;
                    if (!length) continue;
                    if (rva >= mapped.size() || length > mapped.size()-rva ||
                        !ReadBytes(g_ostimBase+rva,mapped.data()+rva,length)) {
                        spdlog::warn("[Redress] OStim locator: section read failed rva=0x{:X}",rva);
                        return false;
                    }
                }
                OStimLocator::Image image;
                std::string_view reason;
                if (!image.Parse(mapped,g_ostimBase)) {
                    spdlog::warn("[Redress] OStim locator: invalid PE or function ranges");
                    return false;
                }
                if (!OStimLocator::Locate(image,g_layout,reason)) {
                    spdlog::warn("[Redress] OStim locator rejected: {}",reason);
                    return false;
                }
                spdlog::info("[Redress] OStim locator ready: dispatch=0x{:X} redress=0x{:X} free=0x{:X} close=0x{:X} packSlot=0x{:X} pack=0x{:X}",
                    g_layout.dispatch.start,g_layout.redress.start,g_layout.freeActor.start,g_layout.closeThread.start,g_layout.packTable+8,g_layout.packFunction);
                return true;
            } catch (const std::exception& e) {
                spdlog::warn("[Redress] OStim locator failed: {}",e.what());
                return false;
            } catch (...) { return false; }
        }

        bool ExecutableIn(void* address, const void* module) {
            MEMORY_BASIC_INFORMATION info{};
            if (!address || !::VirtualQuery(address, &info, sizeof(info))) return false;
            const auto protect = info.Protect & 0xFF;
            return info.State == MEM_COMMIT && (!module || info.AllocationBase == module) &&
                !(info.Protect & PAGE_GUARD) && (protect == PAGE_EXECUTE || protect == PAGE_EXECUTE_READ ||
                protect == PAGE_EXECUTE_READWRITE || protect == PAGE_EXECUTE_WRITECOPY);
        }

        bool ReplaceSlot(void** slot, void* expected, void* replacement) {
            DWORD oldProtect = 0;
            if (!::VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProtect)) {
                spdlog::warn("[Redress] VirtualProtect failed error={}", ::GetLastError());
                return false;
            }
            auto* previous = ::InterlockedCompareExchangePointer(
                reinterpret_cast<PVOID volatile*>(slot), replacement, expected);
            DWORD ignored = 0;
            if (!::VirtualProtect(slot, sizeof(void*), oldProtect, &ignored)) {
                spdlog::warn("[Redress] page protection restore failed error={}", ::GetLastError());
            }
            return previous == expected;
        }

        std::uint32_t ArmorMask(RE::TESObjectARMO* armor) {
            auto* biped = armor ? armor->As<RE::BGSBipedObjectForm>() : nullptr;
            return biped ? biped->GetSlotMask().underlying() : 0;
        }

        bool PackThunk(const Args* args, Variables& dst) {
            auto* context = g_context;
            if (context && context->args == args && context->cached) {
                dst.resize(context->cached->size());
                for (std::uint32_t i = 0; i < dst.size(); ++i) dst[i] = (*context->cached)[i];
                return true;
            }
            return g_pack.load(std::memory_order_acquire)(args, dst);
        }

        bool EnsurePackHook(Args* args) {
            if (!args) return false;
            std::uintptr_t table{};
            if (!ReadLocal(reinterpret_cast<std::uintptr_t>(args),table) ||
                table != g_ostimBase+g_layout.packTable) {
                spdlog::debug("[Redress] ARG hook skipped: live argument type differs from located pack");
                return false;
            }
            auto** slot = reinterpret_cast<void**>(table+kPackSlot*sizeof(void*));
            std::lock_guard lock(g_packMutex);
            void* target{};
            if (!ReadLocal(reinterpret_cast<std::uintptr_t>(slot),target)) return false;
            if (const auto existing=g_packSlot.load(std::memory_order_acquire))
                return existing==slot && target==reinterpret_cast<void*>(&PackThunk);
            if (reinterpret_cast<std::uintptr_t>(target)!=g_ostimBase+g_layout.packFunction ||
                !ExecutableIn(target,reinterpret_cast<void*>(g_ostimBase))) {
                spdlog::warn("[Redress] ARG hook skipped: packing slot changed");
                return false;
            }
            g_pack.store(reinterpret_cast<Pack>(target),std::memory_order_release);
            if (!ReplaceSlot(slot,target,reinterpret_cast<void*>(&PackThunk))) {
                spdlog::warn("[Redress] ARG hook skipped: slot patch failed");
                return false;
            }
            g_packSlot.store(slot,std::memory_order_release);
            spdlog::info("[Redress] ARG hook installed slotRVA=0x{:X} functionRVA=0x{:X}",g_layout.packTable+8,g_layout.packFunction);
            return true;
        }

        bool IsLiveCallReturn(std::uintptr_t address, std::uint32_t directTarget=0, bool allowIndirect=true) {
            std::array<std::uint8_t,6> code{};
            if (!InOStim(address) || address-g_ostimBase<code.size() ||
                !ReadBytes(address-code.size(),code.data(),code.size())) return false;
            return OStimLocator::CallReturn(code,static_cast<std::uint32_t>(address-g_ostimBase),
                static_cast<std::uint32_t>(g_ostimSize),directTarget,allowIndirect);
        }

        bool MatchesEndStack(std::uintptr_t caller) {
            std::array<void*,32> frames{};
            const auto count=::CaptureStackBackTrace(0,static_cast<DWORD>(frames.size()),frames.data(),nullptr);
            std::array<std::uint32_t,4> rvas{};
            std::size_t size=0;
            for (USHORT i=0;i<count && size<rvas.size();++i) {
                const auto address=reinterpret_cast<std::uintptr_t>(frames[i]);
                if (InOStim(address)) rvas[size++]=static_cast<std::uint32_t>(address-g_ostimBase);
            }
            if (size!=rvas.size() || caller!=g_ostimBase+rvas[0] || !g_layout.Matches(rvas) ||
                !IsLiveCallReturn(caller) ||
                !IsLiveCallReturn(g_ostimBase+rvas[1],g_layout.dispatch.start,false) ||
                !IsLiveCallReturn(g_ostimBase+rvas[2],g_layout.redress.start) ||
                !IsLiveCallReturn(g_ostimBase+rvas[3],g_layout.freeActor.start,false)) {
                spdlog::debug("[Redress] OStim call passed through: end stack unmatched frames={} rvas={:X}/{:X}/{:X}/{:X}",
                    size,rvas[0],rvas[1],rvas[2],rvas[3]);
                return false;
            }
            return true;
        }

        bool DispatchThunk(VM*, RE::VMHandle, const RE::BSFixedString&, const RE::BSFixedString&, Args*, Callback&);

        bool VerifyVM(VM* vm, void**& slot, void*& original) {
            slot=nullptr; original=nullptr;
            std::uintptr_t table{};
            const REL::Relocation<std::uintptr_t> expected{RE::BSScript::Internal::VirtualMachine::VTABLE[0]};
            if (!vm || !ReadLocal(reinterpret_cast<std::uintptr_t>(vm),table) || table!=expected.address()) {
                spdlog::warn("[Redress] VM slot unavailable: live table differs from NG vtable; aftercare unavailable");
                return false;
            }
            const auto address=table+kDispatchSlot*sizeof(void*);
            if (!ReadLocal(address,original) || !ExecutableIn(original,nullptr) || original==reinterpret_cast<void*>(&DispatchThunk)) {
                spdlog::warn("[Redress] VM slot unavailable: original target invalid; aftercare unavailable");
                return false;
            }
            slot=reinterpret_cast<void**>(address);
            spdlog::info("[Redress] VM verified: mode=NG_VTABLE slot=0x{:X} table=0x{:X} original=0x{:X}",
                kDispatchSlot,table,reinterpret_cast<std::uintptr_t>(original));
            return true;
        }

        bool DispatchThunk(VM* vm, RE::VMHandle handle, const RE::BSFixedString& cls,
            const RE::BSFixedString& method, Args* args, Callback& callback) {
            const auto original = g_dispatch.load(std::memory_order_acquire);
            const auto caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
            if (!g_verified.load(std::memory_order_acquire) || !InOStim(caller) ||
                !g_layout.dispatch.Contains(static_cast<std::uint32_t>(caller-g_ostimBase)) || !args || callback ||
                std::string_view(cls.c_str()) != "Actor" || std::string_view(method.c_str()) != "EquipItemEx" ||
                !RedressCapture::Eligible()) {
                return original(vm, handle, cls, method, args, callback);
            }
            bool candidate = false;
            try {
                auto* policy = vm->GetObjectHandlePolicy();
                const auto type = static_cast<RE::VMTypeID>(RE::Actor::FORMTYPE);
                auto* actor = policy && policy->HandleIsType(type, handle) && policy->IsHandleObjectAvailable(handle) ?
                    static_cast<RE::Actor*>(policy->GetObjectForHandle(type, handle)) : nullptr;
                candidate = actor && actor->GetFormID() == 0x14 && MatchesEndStack(caller) && EnsurePackHook(args);
            } catch (...) {
                spdlog::warn("[Redress] request preflight failed; pass through");
            }
            if (!candidate) return original(vm, handle, cls, method, args, callback);
            Variables packed;
            Context context{args};
            bool blocked = false;
            RE::FormID id = 0;
            std::uint32_t mask = 0;
            try {
                const bool ok = g_pack.load(std::memory_order_acquire)(args, packed);
                if (ok) context.cached = &packed;
                if (ok && packed.size() == 4 && packed[0].IsObject() && packed[1].IsInt() &&
                    packed[2].IsBool() && packed[3].IsBool()) {
                    auto* form = packed[0].Unpack<RE::TESForm*>();
                    id = form ? form->GetFormID() : 0;
                    auto* armor = form ? form->As<RE::TESObjectARMO>() : nullptr;
                    mask = ArmorMask(armor);
                    if (armor && packed[1].GetSInt() == 0 &&
                        !packed[2].GetBool() && !packed[3].GetBool()) {
                        blocked = RedressCapture::Record(id, mask);
                    }
                }
            } catch (...) {
                spdlog::warn("[Redress] argument preflight failed; pass through");
            }
            if (blocked) {
                delete args;
                spdlog::debug("[Redress] BLOCK item={:08X} mask=0x{:08X}", id, mask);
                return true;
            }
            struct Scope {
                Context* previous;
                explicit Scope(Context* current) : previous(g_context) { g_context = current; }
                ~Scope() { g_context = previous; }
            } scope(&context);
            return original(vm, handle, cls, method, args, callback);
        }

        class ModSink final : public RE::BSTEventSink<SKSE::ModCallbackEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* event,
                RE::BSTEventSource<SKSE::ModCallbackEvent>*) override {
                if (!event) return RE::BSEventNotifyControl::kContinue;
                const std::string_view name(event->eventName.c_str());
                if (name == "ostim_start" || name == "ostim_end" || name == "ostim_thread_start" || name == "ostim_thread_end") {
                    if (name == "ostim_start" && event->numArg == 0.0f) RedressCapture::PlayerStart();
                    if (name == "ostim_end" && (event->numArg == -1.0f || event->numArg == 0.0f)) RedressCapture::PlayerEnd();
                    spdlog::debug("[Redress] EVENT name={} numArg={}", name, event->numArg);
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        } g_modSink;

        class EquipSink final : public RE::BSTEventSink<RE::TESEquipEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESEquipEvent* event,
                RE::BSTEventSource<RE::TESEquipEvent>*) override {
                if (!Settings::gDebugLogging.load() || !event || !event->actor || event->actor->GetFormID() != 0x14) return RE::BSEventNotifyControl::kContinue;
                auto* item = RE::TESForm::LookupByID(event->baseObject);
                if (auto* armor = item ? item->As<RE::TESObjectARMO>() : nullptr) {
                    spdlog::debug("[Redress] EQUIP_EVENT actor=00000014 item={:08X} equipped={} mask=0x{:08X} uniqueID={}",
                        event->baseObject, event->equipped, ArmorMask(armor), event->uniqueID);
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        } g_equipSink;
    }

    void Install() {
        if (g_verified.load(std::memory_order_acquire)) return;
        if (REL::Module::IsVR()) {
            spdlog::info("[Redress] hook inactive: VR VM dispatch uses a different slot; aftercare unavailable (no VM slot patch)");
            return;
        }
        if (!FindOStim()) {
            spdlog::warn("[Redress] hook inactive: OStim image unavailable");
            return;
        }
        if (auto* source = SKSE::GetModCallbackEventSource(); source && !g_modSinkRegistered) {
            source->AddEventSink(&g_modSink);
            g_modSinkRegistered = true;
        }
        if (auto* source = RE::ScriptEventSourceHolder::GetSingleton(); source && !g_equipSinkRegistered) {
            source->AddEventSink<RE::TESEquipEvent>(&g_equipSink);
            g_equipSinkRegistered = true;
        }
        if (!IM_REDRESS_CAPTURE) {
            spdlog::info("[Redress] capture disabled by build option; aftercare unavailable");
            return;
        }
        if (!g_modSinkRegistered || !g_equipSinkRegistered) {
            spdlog::warn("[Redress] event sources unavailable mod={} equip={}; aftercare unavailable", g_modSinkRegistered, g_equipSinkRegistered);
            return;
        }
        if (!LocateOStim()) {
            spdlog::warn("[Redress] OStim interface not located; aftercare unavailable (no VM slot patch)");
            return;
        }
        VM* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!vm) {
            spdlog::warn("[Redress] hook inactive: VM unavailable");
            return;
        }
        void** slot{};
        void* original{};
        if (!VerifyVM(vm, slot, original)) return;
        g_dispatch.store(reinterpret_cast<Dispatch>(original), std::memory_order_release);
        if (!ReplaceSlot(slot, original, reinterpret_cast<void*>(&DispatchThunk))) {
            spdlog::warn("[Redress] hook inactive: dispatch slot patch failed");
            return;
        }
        g_verified.store(true, std::memory_order_release);
        RedressCapture::SetVerified(true);
        spdlog::info("[Redress] hook installed; locator=auto capture=true wrapperRVA=0x{:X} packSlotRVA=0x{:X} packRVA=0x{:X}",
            g_layout.dispatch.start, g_layout.packTable+8, g_layout.packFunction);
    }

    void MarkTransition(const char* reason) {
        RedressCapture::Reset();
        if (g_modSinkRegistered) spdlog::debug("[Redress] TRANSITION reason={}", reason);
    }
}
