#include "SFSE/Impl/PCH.h"
#include "SFSE/SFSE.h"
#include "SFSE/Interfaces.h"
#include "SFSE/Logger.h"
#include "LandingHook.h"
#include "ConsoleCommands.h"
#include "Addresses.h"
#include "REL/Module.h"
#include "RE/S/Script.h"

#include <thread>
#include <atomic>

SFSEPluginVersion{
    .pluginVersion = 1,
    .pluginName = "customlanding",
    .author = "customlanding",
    .addressIndependence = 1,
    .structureCompatibility = 8,
};

static std::atomic<bool> g_commands_registered{false};

static void CommandRegistrationThread()
{
    auto* commands = reinterpret_cast<RE::SCRIPT_FUNCTION*>(
        REL::Module::get().base() + OFFSET_CONSOLE_COMMANDS);

    for (int attempt = 0; attempt < 120; ++attempt) {
        if (g_commands_registered.load(std::memory_order_acquire)) return;

        bool populated = (commands[0].functionName != nullptr &&
                          commands[0].functionName[0] != '\0');
        if (populated) {
            CustomLanding::RegisterCommands();
            g_commands_registered.store(true, std::memory_order_release);
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    SFSE::log::error("[CustomLanding] Table not populated after 60s, command registration FAILED");
}

static void OnMessage(SFSE::MessagingInterface::Message* a_msg)
{
    if (g_commands_registered.load(std::memory_order_acquire)) return;

    auto* commands = reinterpret_cast<RE::SCRIPT_FUNCTION*>(
        REL::Module::get().base() + OFFSET_CONSOLE_COMMANDS);

    bool populated = (commands[0].functionName != nullptr && commands[0].functionName[0] != '\0');
    if (!populated) return;

    CustomLanding::RegisterCommands();
    g_commands_registered.store(true, std::memory_order_release);
}

void OnAPIInit()
{
    CustomLanding::Install();

    auto* messaging = SFSE::GetMessagingInterface();
    if (messaging && messaging->RegisterListener(OnMessage)) {
        SFSE::log::info("[CustomLanding] Messaging listener registered");
    }

    std::thread(CommandRegistrationThread).detach();
    SFSE::log::info("[CustomLanding] Plugin loaded, orchestrator hook installed at RVA 0x{:X}", OFFSET_ORCHESTRATOR);
}

extern "C" __declspec(dllexport) bool SFSEPlugin_Load(const SFSE::LoadInterface* a_state)
{
    SFSE::Init(a_state);
    SFSE::RegisterForAPIInitEvent(OnAPIInit);
    return true;
}
