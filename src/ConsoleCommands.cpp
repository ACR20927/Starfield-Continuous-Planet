#include "SFSE/Impl/PCH.h"
#include "ConsoleCommands.h"
#include "LandingHook.h"
#include "Addresses.h"

#include "RE/S/Script.h"
#include "REL/Module.h"
#include "SFSE/Logger.h"

#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <cstdio>

namespace CustomLanding
{
	namespace {
		constexpr std::uintptr_t OFFSET_CONSOLE_LOG_PTR = 0x061DF7A0;
		constexpr std::uintptr_t OFFSET_CONSOLE_VPRINT  = 0x01EAA980;

		using VPrint_t = void(*)(void* thisptr, const char* fmt, va_list args);

		void ConsolePrint(const char* fmt, ...) {
			const auto base = REL::Module::get().base();
			auto* const logObj = *reinterpret_cast<void**>(base + OFFSET_CONSOLE_LOG_PTR);
			if (!logObj) return;
			auto* const vprint = reinterpret_cast<VPrint_t>(base + OFFSET_CONSOLE_VPRINT);
			if (!vprint) return;
			va_list args;
			va_start(args, fmt);
			vprint(logObj, fmt, args);
			va_end(args);
		}
	}

	static RE::SCRIPT_PARAMETER cpm_set_params[2] = {
		{ "lat", 2, false },
		{ "lon", 2, false },
	};

	bool CpmSet_Handler(
		const RE::SCRIPT_PARAMETER* a_paramInfo,
		const char* a_args,
		RE::TESObjectREFR* a_obj1,
		RE::TESObjectREFR* a_obj2,
		RE::Script* a_script,
		RE::ScriptLocals* a_locals,
		float* a_result,
		std::uint32_t* a_opcode)
	{
		if (!a_args) {
			ConsolePrint("[cpm] Error: no args");
			return true;
		}

		const auto* raw = reinterpret_cast<const uint8_t*>(a_args);

		// ScriptData 格式 (通过诊断 dump 验证):
		//   [0-1]  opcode (uint16): 0x103 (slot 3)
		//   [2-3]  length (uint16): 12
		//   [4-5]  numParams (uint16): 2
		//   [6]    type byte
		//   [7-10] first float (lat)
		//   [11]   padding/separator
		//   [12-15] second float (lon)
		float lat_deg = *reinterpret_cast<const float*>(raw + 7);
		float lon_deg = *reinterpret_cast<const float*>(raw + 12);

		if (lat_deg < -1000.0f || lat_deg > 1000.0f || lon_deg < -1000.0f || lon_deg > 1000.0f) {
			ConsolePrint("[cpm] Usage: cpm_set <dlat> <dlon>");
			return true;
		}

		SetTarget(static_cast<double>(lat_deg), static_cast<double>(lon_deg));
		Enable();

		ConsolePrint("[cpm] Target set: lat=%.4f lon=%.4f (enabled)", lat_deg, lon_deg);
		SFSE::log::info("[CustomLanding] cpm_set: lat={} lon={}", lat_deg, lon_deg);
		return true;
	}

	bool CpmOn_Handler(
		const RE::SCRIPT_PARAMETER*, const char*,
		RE::TESObjectREFR*, RE::TESObjectREFR*, RE::Script*, RE::ScriptLocals*,
		float*, std::uint32_t*)
	{
		Enable();
		ConsolePrint("[cpm] Override enabled");
		SFSE::log::info("[CustomLanding] Override enabled");
		return true;
	}

	bool CpmOff_Handler(
		const RE::SCRIPT_PARAMETER*, const char*,
		RE::TESObjectREFR*, RE::TESObjectREFR*, RE::Script*, RE::ScriptLocals*,
		float*, std::uint32_t*)
	{
		Disable();
		ConsolePrint("[cpm] Override disabled");
		SFSE::log::info("[CustomLanding] Override disabled");
		return true;
	}

	bool CpmStatus_Handler(
		const RE::SCRIPT_PARAMETER*, const char*,
		RE::TESObjectREFR*, RE::TESObjectREFR*, RE::Script*, RE::ScriptLocals*,
		float*, std::uint32_t*)
	{
		auto& s = GetState();
		const bool en = s.enabled.load();
		const double lat = s.lat.load();
		const double lon = s.lon.load();
		const uint64_t cnt = s.override_count.load();
		const uint64_t calls = s.call_count.load();

		ConsolePrint("[cpm] enabled=%d, lat=%.4f, lon=%.4f, overrides=%llu, hook_calls=%llu",
			en ? 1 : 0, lat, lon, cnt, calls);
		SFSE::log::info(
			"[CustomLanding] enabled={}, lat={:.6f}, lon={:.6f}, overrides={}, hook_calls={}",
			en, lat, lon, cnt, calls);
		return true;
	}

	void RegisterCommands()
	{
		struct CmdDef
		{
			const char* name;
			const char* help;
			RE::SCRIPT_FUNCTION::ExecuteFunction_t handler;
		};

		const CmdDef cmds[] = {
		{ "cpm_set",    "Set custom landing lat/lon. Usage: cpm_set <lat> <lon>", CpmSet_Handler    },
			{ "cpm_on",     "Enable custom landing override",                                    CpmOn_Handler     },
			{ "cpm_off",     "Disable custom landing override",                                   CpmOff_Handler    },
			{ "cpm_status",  "Show custom landing status",                                        CpmStatus_Handler },
		};

		auto* commands = reinterpret_cast<RE::SCRIPT_FUNCTION*>(
			REL::Module::get().base() + OFFSET_CONSOLE_COMMANDS);

		bool used[0x0247] = {};

		auto findSlot = [&](const char* exactName, const char* prefix) -> int {
			if (exactName) {
				for (std::uint32_t i = 0; i < NUM_CONSOLE_COMMANDS; ++i) {
					if (used[i] || !commands[i].functionName || !commands[i].executeFunction) continue;
					if (_stricmp(commands[i].functionName, exactName) == 0) return (int)i;
				}
			}
			if (prefix) {
				std::size_t plen = std::strlen(prefix);
				for (std::uint32_t i = 0; i < NUM_CONSOLE_COMMANDS; ++i) {
					if (used[i] || !commands[i].functionName || !commands[i].executeFunction) continue;
					if (_strnicmp(commands[i].functionName, prefix, plen) == 0) return (int)i;
				}
			}
			return -1;
		};

		{
			int slot = -1;

			for (std::uint32_t i = 0; i < NUM_CONSOLE_COMMANDS && slot < 0; ++i) {
				if (used[i] || !commands[i].functionName || !commands[i].executeFunction) continue;
				if (commands[i].compileFunction != nullptr) continue;
				if (commands[i].numParams != 2) continue;
				slot = (int)i;
			}

			if (slot >= 0) {
				auto& cmd = commands[slot];
				const auto& def = cmds[0];
				cmd.functionName = def.name;
				cmd.shortName = def.name;
				cmd.helpString = def.help;
				cmd.referenceFunction = 0;
				cmd.executeFunction = def.handler;
				cmd.editorFilter = 0;
				cmd.invalidatesCellList = 0;
				cmd.numParams = 2;
				cmd.params = cpm_set_params;
				used[slot] = true;
				SFSE::log::info("[CustomLanding] cpm_set -> slot {} (was '{}', np={})",
					slot, commands[slot].functionName ? commands[slot].functionName : "<null>",
					commands[slot].numParams);
			} else {
				SFSE::log::error("[CustomLanding] No host slot found for cpm_set!");
			}
		}

		const char* prefixes[] = { "Test", "Beta", "Debug", "Game", "Set", nullptr };
		for (std::size_t ci = 1; ci < std::size(cmds); ++ci) {
			int slot = -1;
			for (int p = 0; prefixes[p] && slot < 0; ++p) {
				slot = findSlot(nullptr, prefixes[p]);
			}

			if (slot >= 0) {
				const char* origName = commands[slot].functionName ? commands[slot].functionName : "<null>";
				auto& cmd = commands[slot];
				const auto& def = cmds[ci];
				cmd.functionName = def.name;
				cmd.shortName = def.name;
				cmd.helpString = def.help;
				cmd.referenceFunction = 0;
				cmd.numParams = 0;
				cmd.executeFunction = def.handler;
				cmd.editorFilter = 0;
				cmd.invalidatesCellList = 0;
				used[slot] = true;
				SFSE::log::info("[CustomLanding] {} -> slot {} (was '{}')", def.name, slot, origName);
			} else {
				SFSE::log::warn("[CustomLanding] No host slot found for {}!", cmds[ci].name);
			}
		}

		SFSE::log::info("[CustomLanding] Command registration pass complete");
	}
}
