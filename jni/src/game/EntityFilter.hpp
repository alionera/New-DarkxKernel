#pragma once

#include <cstdint>
#include <cstring>
#include <cmath>
#include "offsets.h"
#include "math.hpp"
#include "../other/memory.hpp"
#include "../Unity/Vector3.hpp"

namespace EntityFilter {

    inline bool IsValidPointer(uintptr_t ptr) {
#ifdef __LP64__
        return (ptr >= 0x10000ULL && ptr < 0x7FFFFFFFFFFFULL);
#else
        return (ptr >= 0x10000U && ptr <= 0xFFF00000U);
#endif
    }

    struct CacheData {
        uintptr_t address;
        bool isBot;
        char name[64];
    };

    inline int GetPlayerHealth(uintptr_t enemy) {
        if (!IsValidPointer(enemy)) return 0;

        uintptr_t hpPtr = rpm<uintptr_t>(enemy + Offsets::Player_HP);
        if (IsValidPointer(hpPtr)) {
            uintptr_t cur = rpm<uintptr_t>(hpPtr + Offsets::HP_List);
            if (IsValidPointer(cur)) {
                uintptr_t entry = rpm<uintptr_t>(cur + Offsets::HP_Entry);
                if (IsValidPointer(entry)) {
                    int val = static_cast<int>(rpm<short>(entry + Offsets::HP_Value));
                    if (val > 0 && val <= 500) return val;
                }
            }
        }

        int directHp = rpm<int>(enemy + Offsets::Player_HP);
        if (directHp > 0 && directHp <= 500) return directHp;

        float fHp = rpm<float>(enemy + Offsets::Player_HP);
        if (fHp > 0.0f && fHp <= 500.0f) return static_cast<int>(fHp);

        return 0;
    }

    inline bool IsEnemyDeadWithHealth(uintptr_t enemy, int health) {
        if (!IsValidPointer(enemy) || health <= 0) return true;

        uintptr_t deathInfo = rpm<uintptr_t>(enemy + Offsets::Player_DeathInfo);
        if (IsValidPointer(deathInfo)) {
            uintptr_t maybeDead = rpm<uintptr_t>(deathInfo + 0x18);
            if (IsValidPointer(maybeDead)) {
                int deathState = rpm<int>(maybeDead + 0x10);
                if (deathState >= 3) return true;
            }
        }

        bool isDead = rpm<bool>(enemy + Offsets::Player_IsDead);
        if (isDead) return true;

        return false;
    }

    inline bool IsEnemyDead(uintptr_t enemy) {
        int health = GetPlayerHealth(enemy);
        return IsEnemyDeadWithHealth(enemy, health);
    }

    inline bool IsValidESPTarget(uintptr_t enemy, uintptr_t self, int* outHealth = nullptr, uintptr_t* outUma = nullptr) {
        if (!IsValidPointer(enemy) || enemy == self) return false;

        int health = GetPlayerHealth(enemy);
        if (health <= 0 || health > 250) return false;
        if (outHealth) *outHealth = health;

        if (IsEnemyDeadWithHealth(enemy, health)) return false;

        uintptr_t avatar = rpm<uintptr_t>(enemy + Offsets::Player_Avatar);
        if (!IsValidPointer(avatar)) return false;

        uintptr_t uma = rpm<uintptr_t>(avatar + Offsets::Avatar_Uma);
        if (!IsValidPointer(uma)) return false;
        if (outUma) *outUma = uma;

        bool umaVisible = rpm<bool>(uma + Offsets::Uma_Visible);
        if (!umaVisible) return false;

        uintptr_t umaData = rpm<uintptr_t>(uma + Offsets::Uma_Data);
        if (!IsValidPointer(umaData)) return false;

        bool umaSkip = rpm<bool>(umaData + Offsets::UmaData_Skip);
        if (umaSkip) return false;

        return true;
    }

    inline bool IsLivingEnemyOrBot(uintptr_t enemy, uintptr_t localPlayer, uintptr_t activeCamOwner, const CacheData& cache, int* outHealth = nullptr, uintptr_t* outUma = nullptr) {
        if (!IsValidPointer(enemy)) return false;
        if (enemy == localPlayer || enemy == activeCamOwner) return false;

        if (!IsValidESPTarget(enemy, localPlayer, outHealth, outUma)) return false;

        if (IsValidPointer(localPlayer)) {
            int localTeam = rpm<int>(localPlayer + 0x3d0);
            if (localTeam <= 0) localTeam = rpm<int>(localPlayer + 0x3c8);

            int enemyTeam = rpm<int>(enemy + 0x3d0);
            if (enemyTeam <= 0) enemyTeam = rpm<int>(enemy + 0x3c8);

            if (localTeam > 0 && enemyTeam > 0 && localTeam == enemyTeam && localTeam <= 100) {
                return false;
            }
        }

        if (!cache.isBot) {
            uintptr_t namePtr = rpm<uintptr_t>(enemy + Offsets::Player::NamePtr);
            if (!IsValidPointer(namePtr)) return false;
        }

        return true;
    }

} // namespace EntityFilter
