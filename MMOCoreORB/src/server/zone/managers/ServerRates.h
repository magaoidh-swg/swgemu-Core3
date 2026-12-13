/*
 * ServerRates.h
 *
 * Fork (#99): server rates and custom manager configs.
 * See docs/systems/server-rates.md.
 *
 * A rate is the config key Core3.Rates.<name>. Every call site passes the stock
 * value as the default, so a server that sets nothing behaves as upstream.
 */

#ifndef SERVERRATES_H_
#define SERVERRATES_H_

#include "engine/engine.h"
#include "conf/ConfigManager.h"

#include <cstdio>

namespace ServerRates {
	inline float get(const char* name, float stockDefault = 1.f) {
		return ConfigManager::instance()->getFloat(String("Core3.Rates.") + name, stockDefault);
	}

	inline int getInt(const char* name, int stockDefault) {
		return ConfigManager::instance()->getInt(String("Core3.Rates.") + name, stockDefault);
	}

	// Runs scripts/custom_scripts/managers/<relative> after a manager's stock
	// config, when the file exists, so a server profile can override the
	// manager's Lua globals without editing the stock file (as FactionManager
	// already does for faction_manager.lua).
	// engine3's File::exists() only says whether the File is open, so it is
	// false for a path that was never opened: probe with fopen.
	inline bool fileExists(const String& path) {
		FILE* fp = fopen(path.toCharArray(), "r");

		if (fp == nullptr)
			return false;

		fclose(fp);
		return true;
	}

	inline void runCustomManagerConfig(Lua* lua, const String& relative) {
		String path = "scripts/custom_scripts/managers/" + relative;

		if (fileExists(path))
			lua->runFile(path);

		// The game master's own overrides (openclaw-swg #23), on the agent's
		// volume, so they survive image rebuilds. They load last.
		String agentPath = "scripts/custom_scripts/agent/managers/" + relative;

		if (fileExists(agentPath))
			lua->runFile(agentPath);
	}
}

#endif /* SERVERRATES_H_ */
