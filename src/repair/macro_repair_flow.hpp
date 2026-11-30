#pragma once

#include "../core/bot.hpp"

#include <filesystem>

namespace macro_repair_flow {

void offer(std::filesystem::path const& path, BotReplay const& replay);

bool isTesting();

bool interceptDeath();

void onStep(PlayLayer* pl, int frame);

void tick(PlayLayer* pl);

void cancelTest();

}
