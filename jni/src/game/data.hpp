#pragma once
#include <vector>
#include <mutex>
#include <atomic>
#include "game/player.hpp"
#include "imgui.h"

namespace data {
    void update();
    void RenderESP(ImDrawList* draw, float sw, float sh);

    extern std::vector<PlayerData> players;
    extern std::mutex players_mutex;
    extern int realPlayerCount;
    extern int botCount;
    extern std::atomic<bool> g_InGame;
}

extern std::atomic<bool> g_MatchRunning;
