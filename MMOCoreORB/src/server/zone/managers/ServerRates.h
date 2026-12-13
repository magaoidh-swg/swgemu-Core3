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
	inline void runCustomManagerConfig(Lua* lua, const String& relative) {
		String path = "scripts/custom_scripts/managers/" + relative;
		File file(path);

		if (file.exists())
			lua->runFile(path);
	}
}

#endif /* SERVERRATES_H_ */
