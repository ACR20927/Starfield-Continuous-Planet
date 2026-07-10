#include "SFSE/Impl/PCH.h"
#include "LandingHook.h"
#include "Addresses.h"

#include "REL/Relocation.h"
#include "REL/Module.h"
#include "SFSE/Trampoline.h"
#include "SFSE/API.h"
#include "SFSE/Logger.h"

namespace CustomLanding
{
    static LandingState g_state;

    LandingState& GetState() { return g_state; }

    void SetTarget(double lat, double lon)
    {
        g_state.lat.store(lat, std::memory_order_relaxed);
        g_state.lon.store(lon, std::memory_order_relaxed);
    }

    void Enable()  { g_state.enabled.store(true,  std::memory_order_relaxed); }
    void Disable() { g_state.enabled.store(false, std::memory_order_relaxed); }
    void Toggle()  { g_state.enabled.store(!g_state.enabled.load(std::memory_order_relaxed), std::memory_order_relaxed); }

    // =====================================================================
    // Hook 1: 主着陆流程 (0x016BBDE0) — 最高层级拦截
    // 在 context 对象级别修改位置数据 [rcx+0x12a8], 覆盖所有下游处理
    // =====================================================================
    using LandingFlowFn = void* (*)(void*);

    static LandingFlowFn g_orig_landing = nullptr;

    static void* HookLandingFlow(void* rcx)
    {
        g_state.call_count.fetch_add(1, std::memory_order_relaxed);

        if (g_state.enabled.load(std::memory_order_relaxed) && rcx)
        {
            auto* ctx = static_cast<uint8_t*>(rcx);
            auto* pos = reinterpret_cast<double*>(ctx + 0x12a8);

            constexpr double DEG_TO_RAD = 3.14159265358979323846 / 180.0;
            pos[0] = g_state.lon.load(std::memory_order_relaxed) * DEG_TO_RAD;
            pos[1] = g_state.lat.load(std::memory_order_relaxed) * DEG_TO_RAD;

            g_state.override_count.fetch_add(1, std::memory_order_relaxed);

            SFSE::log::info("[CustomLanding] MainFlowHook #{}: ctx[0x12a8] -> {:.6f},{:.6f}",
                g_state.call_count.load(),
                pos[0], pos[1]);
        }

        return g_orig_landing(rcx);
    }

    // =====================================================================
    // Hook 2: Orchestrator (0x017DEC70) — 下游兜底, 覆盖 r8 指向的缓冲
    // =====================================================================
    using OrchestratorFn = void* (*)(void*, uint32_t, void*, uint32_t);

    static OrchestratorFn g_orig_orch = nullptr;

    static void* HookOrchestrator(void* rcx, uint32_t edx, void* r8, uint32_t r9d)
    {
        // 注: 修改禁用，main flow hook 已在更高层级处理
        // 保留 hook 仅用于日志/调试
        return g_orig_orch(rcx, edx, r8, r9d);
    }

    // 构造两阶段 trampoline: 复制 5 字节序言 + FF 25 jmp [rip+0] (6B) + 8字节目标地址
    static void make_trampoline(uint8_t*& tramp, uintptr_t target_fn, uintptr_t& out_orig)
    {
        std::memcpy(tramp, reinterpret_cast<const void*>(target_fn), 5);
        tramp[5]  = 0xFF;
        tramp[6]  = 0x25;
        *reinterpret_cast<int32_t*>(tramp + 7)  = 0;
        *reinterpret_cast<uint64_t*>(tramp + 11) = target_fn + 5;
        out_orig = reinterpret_cast<uintptr_t>(tramp);
        tramp += 32;
    }

    void Install()
    {
        SFSE::AllocTrampoline(8192);
        auto& trampoline = SFSE::GetTrampoline();

        auto* tramp = static_cast<uint8_t*>(trampoline.allocate(64));
        uintptr_t orig_fn;

        const uintptr_t base = REL::Module::get().base();

        // Hook 1: Main landing flow (0x016BBDE0)
        {
            const uintptr_t fn_addr = base + OFFSET_MAIN_LANDING_FLOW;
            make_trampoline(tramp, fn_addr, orig_fn);
            g_orig_landing = reinterpret_cast<LandingFlowFn>(orig_fn);
            trampoline.write_branch<5>(fn_addr, reinterpret_cast<uintptr_t>(&HookLandingFlow));
            SFSE::log::info("[CustomLanding] Main landing flow hook installed at RVA 0x{:X} -> 0x{:X}",
                OFFSET_MAIN_LANDING_FLOW, fn_addr);
        }

        // Hook 2: Orchestrator (0x017DEC70) — 兜底
        {
            const uintptr_t fn_addr = base + OFFSET_ORCHESTRATOR;
            make_trampoline(tramp, fn_addr, orig_fn);
            g_orig_orch = reinterpret_cast<OrchestratorFn>(orig_fn);
            trampoline.write_branch<5>(fn_addr, reinterpret_cast<uintptr_t>(&HookOrchestrator));
            SFSE::log::info("[CustomLanding] Orchestrator hook installed at RVA 0x{:X}", OFFSET_ORCHESTRATOR);
        }
    }
}
