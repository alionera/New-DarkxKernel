#define IMGUI_DEFINE_MATH_OPERATORS
#include "data.hpp"
#include "utils.hpp"
#include "math.hpp"
#include "../other/memory.hpp"
#include "../Unity/Quaternion.hpp"
#include "../ui/cfg.hpp"
#include "offsets.h"
#include "EntityFilter.hpp"
#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <mutex>
#include <thread>
#include <chrono>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cfloat>
#include <map>
#include <sys/prctl.h>
#include "Android_touch/Touch.hpp"

// ==================== CRASH PREVENTION SYSTEM ====================
inline bool IsValidPointer(uintptr_t ptr) {
#ifdef __LP64__
    return (ptr >= 0x10000ULL && ptr < 0x7FFFFFFFFFFFULL);
#else
    return (ptr >= 0x10000U && ptr <= 0xFFF00000U);
#endif
}

std::atomic<bool> g_MatchRunning{false};

struct Vec2 {
    float x, y;
    Vec2() : x(0), y(0) {}
    Vec2(float _x, float _y) : x(_x), y(_y) {}
};

static bool isOutsideScreen(const Vec2& pos, const Vec2& screen) {
    return (pos.y < 0 || pos.x > screen.x || pos.y > screen.y || pos.x < 0);
}

static Vec2 pushToScreenBorder(const Vec2& Pos, const Vec2& screen, float offset) {
    float x = Pos.x, y = Pos.y;
    if (Pos.y < 0) y = -offset;
    if (Pos.x > screen.x) x = screen.x + offset;
    if (Pos.y > screen.y) y = screen.y + offset;
    if (Pos.x < 0) x = -offset;
    return Vec2(x, y);
}

static void Draw360Alert(ImDrawList* draw, Vector3 headPos, float distance, float sw, float sh, bool isKnocked) {
    if (!cfg::esp::alert_360) return;
    if (headPos.X < 0 || headPos.Y < 0) return;

    Vec2 screen(sw, sh);
    Vec2 headPos2D(headPos.X, headPos.Y);

    if (isOutsideScreen(headPos2D, screen)) {
        Vec2 hintDotRenderPos = pushToScreenBorder(headPos2D, screen, -50.f);
        float radius = 32.0f;
        ImU32 circleColor = isKnocked ? IM_COL32(255, 60, 60, 200) : IM_COL32(255, 0, 0, 200);

        draw->AddCircleFilled(ImVec2(hintDotRenderPos.x, hintDotRenderPos.y), radius, circleColor, 16);
        draw->AddCircle(ImVec2(hintDotRenderPos.x, hintDotRenderPos.y), radius, IM_COL32(255, 255, 255, 255), 16, 2.0f);

        char distBuf[16];
        snprintf(distBuf, sizeof(distBuf), "[%dM]", (int)distance);
        ImVec2 textSize = ImGui::CalcTextSize(distBuf);
        draw->AddText(NULL, 18.0f, ImVec2(hintDotRenderPos.x - textSize.x * 0.5f, hintDotRenderPos.y - textSize.y * 0.5f), IM_COL32(255, 255, 255, 255), distBuf);

        float angle = atan2f(headPos2D.y - sh * 0.5f, headPos2D.x - sw * 0.5f);
        float arrowX = hintDotRenderPos.x + cosf(angle) * (radius + 10.f);
        float arrowY = hintDotRenderPos.y + sinf(angle) * (radius + 10.f);
        draw->AddTriangleFilled(ImVec2(arrowX, arrowY), ImVec2(arrowX - 8.f, arrowY - 5.f), ImVec2(arrowX - 8.f, arrowY + 5.f), IM_COL32(255, 255, 255, 255));
    }
}

namespace data {

    struct EntityCache {
        uintptr_t address;
        char name[64];
        bool isBot;
        std::chrono::steady_clock::time_point lastSeen;
    };
    static std::vector<EntityCache> g_activeEntities;
    static std::chrono::steady_clock::time_point g_lastListRefresh;
    static std::mutex g_cacheMutex;
    static std::atomic<bool> g_isScanning{false};

    struct CachedPlayerData {
        Vector3 Head;
        Vector3 Toe;
        float BoxX;
        float BoxY;
        float BoxWidth;
        float BoxHeight;
        float Distance;
        int Health;
        bool IsKnocked;
        bool IsBot;
        char PlayerName[64];
        Vector3 sHead, sChest, sHip, sLeftShoulder, sRightShoulder;
        Vector3 sLeftHand, sRightHand, sLeftAnkle, sRightAnkle;
        bool isValid;
    };

    static CachedPlayerData g_cachedPlayers[100];
    static int g_cachedPlayerCount = 0;
    static std::chrono::steady_clock::time_point g_lastUpdateTime;
    static bool g_hasValidCache = false;
    static const int CACHE_EXPIRY_MS = 150;

    static bool IsCacheExpiredLocked() {
        if (!g_hasValidCache) return true;
        auto now = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_lastUpdateTime).count();
        return elapsed > CACHE_EXPIRY_MS;
    }

    static void UpdatePlayerCacheLocked(const std::vector<PlayerData>& tempPlayers) {
        g_cachedPlayerCount = 0;
        int maxPlayers = std::min((int)tempPlayers.size(), 100);

        for (int i = 0; i < maxPlayers; i++) {
            const auto& p = tempPlayers[i];
            g_cachedPlayers[i].Head = p.Head;
            g_cachedPlayers[i].Toe = p.Toe;
            g_cachedPlayers[i].BoxX = p.BoxX;
            g_cachedPlayers[i].BoxY = p.BoxY;
            g_cachedPlayers[i].BoxWidth = p.BoxWidth;
            g_cachedPlayers[i].BoxHeight = p.BoxHeight;
            g_cachedPlayers[i].Distance = p.Distance;
            g_cachedPlayers[i].Health = p.Health;
            g_cachedPlayers[i].IsKnocked = p.IsKnocked;
            g_cachedPlayers[i].IsBot = p.IsBot;
            strncpy(g_cachedPlayers[i].PlayerName, p.PlayerName, 63);
            g_cachedPlayers[i].PlayerName[63] = '\0';
            g_cachedPlayers[i].sHead = p.sHead;
            g_cachedPlayers[i].sChest = p.sChest;
            g_cachedPlayers[i].sHip = p.sHip;
            g_cachedPlayers[i].sLeftShoulder = p.sLeftShoulder;
            g_cachedPlayers[i].sRightShoulder = p.sRightShoulder;
            g_cachedPlayers[i].sLeftHand = p.sLeftHand;
            g_cachedPlayers[i].sRightHand = p.sRightHand;
            g_cachedPlayers[i].sLeftAnkle = p.sLeftAnkle;
            g_cachedPlayers[i].sRightAnkle = p.sRightAnkle;
            g_cachedPlayers[i].isValid = true;
            g_cachedPlayerCount++;
        }

        g_hasValidCache = true;
        g_lastUpdateTime = std::chrono::steady_clock::now();
    }

    static void ClearPlayerCacheLocked() {
        for (int i = 0; i < 100; i++) {
            g_cachedPlayers[i].isValid = false;
        }
        g_cachedPlayerCount = 0;
        g_hasValidCache = false;
    }

    std::vector<PlayerData> players;
    std::mutex players_mutex;

    std::atomic<uintptr_t> g_LocalPlayer{0};
    std::atomic<uintptr_t> g_CurrentTargetObj{0};
    std::atomic<bool> g_HasData{false};
    std::atomic<bool> track{true};
    std::atomic<bool> g_InGame{false};
    static D3DMatrix SharedViewMatrix{};

    int realPlayerCount = 0;
    int botCount = 0;
    static std::atomic<uintptr_t> currentBestTarget{0};
    static Vector3 currentBestPos{};

    struct Matrix { Vector4 Position; Quaternion Rotation; Vector4 Scale; };

    static Vector3 GetPosition(uintptr_t Transform) {
        auto pos = Vector3::Zero();
        if (!IsValidPointer(Transform)) return pos;

        auto transformObjValue = rpm<uintptr_t>(Transform + Offsets::Transform::TransformToObj);
        if (!IsValidPointer(transformObjValue)) return pos;

        auto indexValue = rpm<uintptr_t>(transformObjValue + Offsets::Transform::ObjToIndex);
        auto matrixValue = rpm<uintptr_t>(transformObjValue + Offsets::Transform::ObjToMatrix);
        if (!IsValidPointer(matrixValue)) return pos;

        auto matrixListValue = rpm<uintptr_t>(matrixValue + Offsets::Transform::MatrixList);
        auto matrixIndicesValue = rpm<uintptr_t>(matrixValue + Offsets::Transform::MatrixIndices);
        if (!IsValidPointer(matrixListValue) || !IsValidPointer(matrixIndicesValue)) return pos;

        auto resultValue = rpm<Vector3>(matrixListValue + (indexValue * Offsets::Transform::MatrixSize));
        const int maxTries = 30;
        int tries = 0;
        int transformIndexValue = rpm<int>(matrixIndicesValue + (indexValue * Offsets::Transform::IndexSize));

        while (transformIndexValue >= 0 && tries < maxTries) {
            tries++;
            uintptr_t matrixItemPtr = matrixListValue + ((uintptr_t)transformIndexValue * Offsets::Transform::MatrixSize);
            if (!IsValidPointer(matrixItemPtr)) break;

            auto tMatrixValue = rpm<Matrix>(matrixItemPtr);
            auto rotX = tMatrixValue.Rotation.X; auto rotY = tMatrixValue.Rotation.Y;
            auto rotZ = tMatrixValue.Rotation.Z; auto rotW = tMatrixValue.Rotation.W;
            auto scaleX = resultValue.X * tMatrixValue.Scale.X;
            auto scaleY = resultValue.Y * tMatrixValue.Scale.Y;
            auto scaleZ = resultValue.Z * tMatrixValue.Scale.Z;

            resultValue.X = tMatrixValue.Position.X + scaleX + (scaleX * ((rotY * rotY * -2.0f) - (rotZ * rotZ * 2.0f))) + (scaleY * ((rotW * rotZ * -2.0f) - (rotY * rotX * -2.0f))) + (scaleZ * ((rotZ * rotX * 2.0f) - (rotW * rotY * -2.0f)));
            resultValue.Y = tMatrixValue.Position.Y + scaleY + (scaleX * ((rotX * rotY * 2.0f) - (rotW * rotZ * -2.0f))) + (scaleY * ((rotZ * rotZ * -2.0f) - (rotX * rotX * 2.0f))) + (scaleZ * ((rotW * rotX * -2.0f) - (rotZ * rotY * -2.0f)));
            resultValue.Z = tMatrixValue.Position.Z + scaleZ + (scaleX * ((rotW * rotY * -2.0f) - (rotX * rotZ * -2.0f))) + (scaleY * ((rotY * rotZ * 2.0f) - (rotW * rotX * -2.0f))) + (scaleZ * ((rotX * rotX * -2.0f) - (rotY * rotY * 2.0f)));

            uintptr_t indexItemPtr = matrixIndicesValue + ((uintptr_t)transformIndexValue * Offsets::Transform::IndexSize);
            if (!IsValidPointer(indexItemPtr)) break;
            transformIndexValue = rpm<int>(indexItemPtr);
        }
        if (tries < maxTries) pos = resultValue;
        return pos;
    }

    static Vector3 GetNodePosition(uintptr_t nodeTransform) {
        if (!IsValidPointer(nodeTransform)) return Vector3::Zero();
        auto transformValue = rpm<uintptr_t>(nodeTransform + Offsets::Transform::TransformToObj);
        return IsValidPointer(transformValue) ? GetPosition(transformValue) : Vector3::Zero();
    }

    Vector3 GetBonePosition(uintptr_t player, uintptr_t offset) {
        if (!IsValidPointer(player)) return Vector3::Zero();
        uintptr_t bone = rpm<uintptr_t>(player + offset);
        return IsValidPointer(bone) ? GetNodePosition(bone) : Vector3::Zero();
    }

    uintptr_t GetPlayerHeadTF(uintptr_t player) { return IsValidPointer(player) ? rpm<uintptr_t>(player + Offsets::Bones::Head) : 0; }
    uintptr_t GetPlayerPeTF(uintptr_t player) { return IsValidPointer(player) ? rpm<uintptr_t>(player + Offsets::Bones::Feet) : 0; }
    uintptr_t GetPlayerMainCamera(uintptr_t player) { return IsValidPointer(player) ? rpm<uintptr_t>(player + Offsets::Player::MainCamera) : 0; }

    Quaternion GetRotationToTheLocation(Vector3 Target, float Height, Vector3 MyEnemy) {
        return Quaternion::LookRotation((Target + Vector3(0, Height, 0)) - MyEnemy, Vector3(0, 1, 0));
    }

    static Vector3 HookW2S(D3DMatrix viewMatrix, Vector3 ScreenPos) {
        auto result = Vector3(-1, -1, -1);
        auto v9 = (ScreenPos.X * viewMatrix._11) + (ScreenPos.Y * viewMatrix._21) + (ScreenPos.Z * viewMatrix._31) + viewMatrix._41;
        auto v10 = (ScreenPos.X * viewMatrix._12) + (ScreenPos.Y * viewMatrix._22) + (ScreenPos.Z * viewMatrix._32) + viewMatrix._42;
        auto v12 = (ScreenPos.X * viewMatrix._14) + (ScreenPos.Y * viewMatrix._24) + (ScreenPos.Z * viewMatrix._34) + viewMatrix._44;

        if (v12 >= 0.001f) {
            auto v13 = (float)g_sw * 0.5f;
            auto v14 = (float)g_sh * 0.5f;

            result.X = v13 + (v13 * v9) / v12;
            result.Y = v14 - (v14 * v10) / v12;
            result.Z = v12;
        }
        return result;
    }

    // ========================================================================
    // SILENT AIM THREAD (Low-CPU sleep pacing + 32/64-bit safe pointers)
    // ========================================================================
    struct TargetHistory {
        Vector3 lastPos;
        std::chrono::steady_clock::time_point lastTime;
        Vector3 velocity;
    };
    static std::map<uintptr_t, TargetHistory> g_targetHistory;

    void SilentAimThread() {
        prctl(PR_SET_NAME, oxorany("rcu_preempt"), 0, 0, 0);

        static uintptr_t lockedEnemy = 0;
        static bool isHeadshot = true;
        static auto lastSwitchTime = std::chrono::steady_clock::now();

        while (track.load()) {
            if (!g_InGame.load()) {
                if (!g_targetHistory.empty()) g_targetHistory.clear();
                std::this_thread::sleep_for(std::chrono::milliseconds(30));
                continue;
            }

            uintptr_t lp = g_LocalPlayer.load();
            uintptr_t currentTarget = currentBestTarget.load();

            if (!cfg::other::activate_menu || !cfg::aim::silent || !IsValidPointer(lp) || !IsValidPointer(currentTarget)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
                continue;
            }

            if (g_targetHistory.size() > 64) {
                g_targetHistory.clear();
            }

            uintptr_t aimingInfo = rpm<uintptr_t>(lp + Offsets::Player::AimingInfo);
            if (IsValidPointer(aimingInfo)) {
                int hitRate = (int)cfg::aim::silent_headshot_rate;
                auto now = std::chrono::steady_clock::now();
                if (currentTarget != lockedEnemy || std::chrono::duration_cast<std::chrono::milliseconds>(now - lastSwitchTime).count() > 200) {
                    isHeadshot = (rand() % 100) < hitRate;
                    lockedEnemy = currentTarget;
                    lastSwitchTime = now;
                }

                uintptr_t targetNode = isHeadshot
                    ? rpm<uintptr_t>(currentTarget + Offsets::Bones::Head)
                    : rpm<uintptr_t>(currentTarget + Offsets::Bones::Chest);

                if (IsValidPointer(targetNode)) {
                    Vector3 currentPos = GetNodePosition(targetNode);
                    if (currentPos.X != 0.0f) {
                        Vector3 targetPos = currentPos;
                        auto& history = g_targetHistory[currentTarget];

                        if (history.lastTime.time_since_epoch().count() != 0) {
                            auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(now - history.lastTime).count();
                            if (duration > 0 && duration < 200) {
                                float dt = duration / 1000.0f;
                                Vector3 vel;
                                vel.X = (currentPos.X - history.lastPos.X) / dt;
                                vel.Y = (currentPos.Y - history.lastPos.Y) / dt;
                                vel.Z = (currentPos.Z - history.lastPos.Z) / dt;
                                history.velocity.X = history.velocity.X * 0.7f + vel.X * 0.3f;
                                history.velocity.Y = history.velocity.Y * 0.7f + vel.Y * 0.3f;
                                history.velocity.Z = history.velocity.Z * 0.7f + vel.Z * 0.3f;
                                const float leadTime = 0.12f;
                                targetPos.X += history.velocity.X * leadTime;
                                targetPos.Y += history.velocity.Y * leadTime;
                                targetPos.Z += history.velocity.Z * leadTime;
                            }
                        }
                        history.lastPos = currentPos;
                        history.lastTime = now;

                        float jX = ((rand() % 100) - 50) / 3000.0f;
                        float jY = ((rand() % 100) - 50) / 3000.0f;
                        float jZ = ((rand() % 100) - 50) / 3000.0f;

                        if (isHeadshot) targetPos.Y += (0.045f + jY); else targetPos.Y -= (0.085f + jY);
                        targetPos.X += jX;
                        targetPos.Z += jZ;

                        Vector3 startPos = rpm<Vector3>(aimingInfo + Offsets::Player::AimingInfoStartPos);
                        Vector3 dir;
                        dir.X = targetPos.X - startPos.X;
                        dir.Y = targetPos.Y - startPos.Y;
                        dir.Z = targetPos.Z - startPos.Z;

                        wpm<Vector3>(aimingInfo + Offsets::Player::AimingInfoDirection, dir);
                    }
                }
            }

            // 8ms (~125Hz) prevents 100% single-core CPU spin & thermal throttling
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
    }

    void ClearData() {
        {
            std::lock_guard<std::mutex> lock(players_mutex);
            players.clear();
            realPlayerCount = 0;
            botCount = 0;
        }
        currentBestTarget.store(0);
        g_HasData.store(false);
        g_InGame.store(false);
        if (!g_MatchRunning.load()) {
            std::lock_guard<std::mutex> lock(g_cacheMutex);
            g_activeEntities.clear();
        }
    }

    void update() {
        if (!proc::pid || !proc::lib) {
            ClearData();
            return;
        }

        static std::once_flag aim_thread_once;
        std::call_once(aim_thread_once, []() {
            std::thread(SilentAimThread).detach();
        });

        auto GameFacade_c = rpm<uintptr_t>(proc::lib + Offsets::GameFacade);
        if (!IsValidPointer(GameFacade_c)) { ClearData(); return; }

        auto P2 = rpm<uintptr_t>(GameFacade_c + Offsets::GameFacade_P2);
        if (!IsValidPointer(P2)) { ClearData(); return; }
        auto BaseGame = rpm<uintptr_t>(P2);
        if (!IsValidPointer(BaseGame)) { ClearData(); return; }

        auto m_Match = rpm<uintptr_t>(BaseGame + Offsets::Engine::Match);
        static int failCounter = 0;
        if (!IsValidPointer(m_Match)) {
            failCounter++;
            if (failCounter > 15) {
                g_MatchRunning.store(false);
                ClearData();
            }
            return;
        }

        int MatchIsRunning = rpm<int>(m_Match + Offsets::Match::MatchRunning);
        if (MatchIsRunning != 1) {
            failCounter++;
            if (failCounter > 15) {
                if (g_MatchRunning.load()) {
                    cfg::other::activate_menu = false;
                }
                g_MatchRunning.store(false);
                ClearData();
            }
            return;
        }
        failCounter = 0;
        if (!g_MatchRunning.load()) {
            cfg::other::activate_menu = true;
        }
        g_MatchRunning.store(true);

        auto localPlayer = rpm<uintptr_t>(m_Match + Offsets::Match::LocalPlayer);
        uintptr_t activeCamOwner = localPlayer;
        bool isLocalDead = (!IsValidPointer(localPlayer) || rpm<bool>(localPlayer + Offsets::Player::IsDead) != 0);

        if (isLocalDead) {
            auto CurrentObserve = rpm<uintptr_t>(m_Match + Offsets::CurrentObserve);
            if (IsValidPointer(CurrentObserve)) {
                auto obsPlayer = rpm<uintptr_t>(CurrentObserve + Offsets::ObserverPlayer);
                if (IsValidPointer(obsPlayer)) {
                    activeCamOwner = obsPlayer;
                }
            }
        }

        static float lastSpeedValue = -1.0f;
        auto TimeServiceRapid = rpm<uintptr_t>(BaseGame + Offsets::Engine::TimeService);
        if (IsValidPointer(TimeServiceRapid)) {
            float targetSpeed = 0.03299999982f;
            if (lastSpeedValue != targetSpeed) {
                wpm<float>(TimeServiceRapid + Offsets::Engine::TimeServiceSpeed, targetSpeed);
                lastSpeedValue = targetSpeed;
            }
        }

        auto dictionary = rpm<uintptr_t>(BaseGame + Offsets::Engine::Dictionary);
        if (!IsValidPointer(dictionary)) { ClearData(); return; }

        auto entitylist = rpm<uintptr_t>(dictionary + Offsets::Engine::EntityList);
        if (!IsValidPointer(entitylist)) { ClearData(); return; }

        bool cameraFound = false;
        if (IsValidPointer(activeCamOwner)) {
            auto FollowCamera = rpm<uintptr_t>(activeCamOwner + Offsets::Camera::FollowCamera);
            if (IsValidPointer(FollowCamera)) {
                auto Camera = rpm<uintptr_t>(FollowCamera + Offsets::Camera::CameraObject);
                if (IsValidPointer(Camera)) {
                    auto IntPtrCam = rpm<uintptr_t>(Camera + Offsets::Camera::RawCameraData);
                    if (IsValidPointer(IntPtrCam)) {
                        SharedViewMatrix = rpm<D3DMatrix>(IntPtrCam + Offsets::Camera::ViewMatrix);
                        cameraFound = true;
                    }
                }
            }
        }

        if (!cameraFound) {
            uintptr_t match = rpm<uintptr_t>(BaseGame + Offsets::BaseGame_Match);
            if (IsValidPointer(match)) {
                uintptr_t currentObserve = rpm<uintptr_t>(match + Offsets::CurrentObserve);
                if (IsValidPointer(currentObserve)) {
                    uintptr_t spectatedPlayer = rpm<uintptr_t>(currentObserve + Offsets::ObserverPlayer);
                    if (IsValidPointer(spectatedPlayer)) {
                        auto FollowCamera = rpm<uintptr_t>(spectatedPlayer + Offsets::Camera::FollowCamera);
                        if (IsValidPointer(FollowCamera)) {
                            auto Camera = rpm<uintptr_t>(FollowCamera + Offsets::Camera::CameraObject);
                            if (IsValidPointer(Camera)) {
                                auto IntPtrCam = rpm<uintptr_t>(Camera + Offsets::Camera::RawCameraData);
                                if (IsValidPointer(IntPtrCam)) {
                                    SharedViewMatrix = rpm<D3DMatrix>(IntPtrCam + Offsets::Camera::ViewMatrix);
                                    activeCamOwner = spectatedPlayer;
                                    cameraFound = true;
                                }
                            }
                        }
                    }
                }
            }
        }

        if (!cameraFound && IsValidPointer(entitylist)) {
            for (int i = 0; i < 300; i++) {
                auto ent = rpm<uintptr_t>(entitylist + ((uintptr_t)i * sizeof(uintptr_t)));
                if (!IsValidPointer(ent)) continue;
                auto _FCam = rpm<uintptr_t>(ent + Offsets::Camera::FollowCamera);
                if (IsValidPointer(_FCam)) {
                    auto _Cam = rpm<uintptr_t>(_FCam + Offsets::Camera::CameraObject);
                    if (IsValidPointer(_Cam)) {
                        auto _IntPtrCam = rpm<uintptr_t>(_Cam + Offsets::Camera::RawCameraData);
                        if (IsValidPointer(_IntPtrCam)) {
                            SharedViewMatrix = rpm<D3DMatrix>(_IntPtrCam + Offsets::Camera::ViewMatrix);
                            activeCamOwner = ent;
                            cameraFound = true;
                            break;
                        }
                    }
                }
            }
        }

        static D3DMatrix g_CachedViewMatrix{};
        if (cameraFound) {
            if (SharedViewMatrix._11 != 0.0f || SharedViewMatrix._22 != 0.0f || SharedViewMatrix._44 != 0.0f) {
                g_CachedViewMatrix = SharedViewMatrix;
            }
        } else {
            if (g_CachedViewMatrix._11 != 0.0f || g_CachedViewMatrix._44 != 0.0f) {
                SharedViewMatrix = g_CachedViewMatrix;
                cameraFound = true;
            }
        }

        if (!cameraFound) { ClearData(); return; }

        g_InGame.store(true);

        Vector3 LocalPosition = GetNodePosition(GetPlayerHeadTF(activeCamOwner));

        // Entity cache refresh every 2 seconds in background
        auto now = std::chrono::steady_clock::now();
        bool listEmpty = false;
        long long sinceRefreshMs = 0;
        {
            std::lock_guard<std::mutex> lock(g_cacheMutex);
            listEmpty = g_activeEntities.empty();
            sinceRefreshMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_lastListRefresh).count();
        }

        if ((listEmpty || sinceRefreshMs > 2000) && !g_isScanning.exchange(true)) {
            std::thread([entitylist, localPlayer]() {
                if (IsValidPointer(entitylist)) {
                    std::vector<EntityCache> newList;
                    newList.reserve(64);
                    for (int i = 0; i < 1000; i++) {
                        auto ent = rpm<uintptr_t>(entitylist + ((uintptr_t)i * sizeof(uintptr_t)));
                        if (IsValidPointer(ent) && ent != localPlayer) {
                            auto AvatarManager = rpm<uintptr_t>(ent + Offsets::Player::AvatarManager);
                            if (IsValidPointer(AvatarManager)) {
                                EntityCache ec{};
                                ec.address = ent;
                                ec.isBot = (rpm<int>(ent + Offsets::Player::ClientBotCheck) == 1);
                                if (ec.isBot) {
                                    strcpy(ec.name, oxorany("Enemy"));
                                } else {
                                    uintptr_t NamePtr = rpm<uintptr_t>(ent + Offsets::Player::NamePtr);
                                    if (IsValidPointer(NamePtr)) getUTF8(ec.name, NamePtr);
                                    if (ec.name[0] == '\0') strcpy(ec.name, oxorany("Enemy"));
                                }
                                newList.push_back(ec);
                            }
                        }
                    }
                    {
                        std::lock_guard<std::mutex> lock(g_cacheMutex);
                        g_activeEntities = std::move(newList);
                        g_lastListRefresh = std::chrono::steady_clock::now();
                    }
                }
                g_isScanning.store(false);
            }).detach();
        }

        std::vector<PlayerData> tempPlayers;
        int tReal = 0;
        int tBot = 0;

        uintptr_t bestTarget = 0;
        Vector3 bestPos = Vector3::Zero();
        float bestDist = FLT_MAX;
        float aimFovRadius = (cfg::aim::fov / 360.0f) * (g_sh * 0.5f);

        std::vector<EntityCache> localEntities;
        {
            std::lock_guard<std::mutex> lock(g_cacheMutex);
            localEntities = g_activeEntities;
        }
        tempPlayers.reserve(localEntities.size());

        const bool needAimTarget = (cfg::aim::silent || cfg::aim::show_aimline);

        for (const auto& cache : localEntities) {
            auto enemy = cache.address;

            EntityFilter::CacheData efCache;
            efCache.address = cache.address;
            efCache.isBot = cache.isBot;
            strncpy(efCache.name, cache.name, 63);
            efCache.name[63] = '\0';

            int Health = 100;
            uintptr_t UmaAvatarSimple = 0;
            if (!EntityFilter::IsLivingEnemyOrBot(enemy, localPlayer, activeCamOwner, efCache, &Health, &UmaAvatarSimple)) continue;
            if (Health <= 0) Health = 100;

            bool isKnocked = false;
            auto statusStruct = rpm<uintptr_t>(enemy + Offsets::Player::StatusStruct);
            if (IsValidPointer(statusStruct)) {
                auto maybeDead = rpm<uintptr_t>(statusStruct + Offsets::Status::StatusData);
                if (IsValidPointer(maybeDead) && rpm<int>(maybeDead + Offsets::Status::StateID) == 8) isKnocked = true;
            }

            // Read Head bone ONCE and reuse for Aimbot, ESP Box/Line, and Skeleton Head!
            auto HeadTF = GetPlayerHeadTF(enemy);
            if (!IsValidPointer(HeadTF)) continue;
            Vector3 EnemyPosition = GetNodePosition(HeadTF);
            if (EnemyPosition == Vector3::Zero() || (EnemyPosition.X == 0.0f && EnemyPosition.Z == 0.0f)) continue;

            auto LocationHeadBox = HookW2S(SharedViewMatrix, EnemyPosition);

            if (needAimTarget && LocationHeadBox.Z >= 0.001f) {
                bool canAim = true;
                if (cfg::aim::visibility_check && IsValidPointer(UmaAvatarSimple) && !rpm<bool>(UmaAvatarSimple + Offsets::Avatar::IsVisible)) canAim = false;
                if (cfg::aim::ignore_knock && isKnocked) canAim = false;

                if (canAim) {
                    float dx = LocationHeadBox.X - g_sw * 0.5f;
                    float dy = LocationHeadBox.Y - g_sh * 0.5f;
                    float screenDist = sqrtf(dx * dx + dy * dy);
                    if (screenDist < aimFovRadius && screenDist < bestDist) {
                        bestDist = screenDist;
                        bestTarget = enemy;
                        bestPos = EnemyPosition;
                    }
                }
            }

            if (!cfg::esp::enable) continue;

            float dist = Vector3::Distance(LocalPosition, EnemyPosition);
            if (dist < 0.5f || dist > 400.0f) continue;

            auto FeetTF = GetPlayerPeTF(enemy);
            if (!IsValidPointer(FeetTF)) continue;
            auto EnemyPositionPe = GetNodePosition(FeetTF);
            if (EnemyPositionPe == Vector3::Zero()) continue;

            auto LocationToeBox = HookW2S(SharedViewMatrix, EnemyPositionPe);
            if (LocationHeadBox.Z < 0.001f || LocationToeBox.Z < 0.001f) continue;

            float headToFeetHeight = fabsf(LocationToeBox.Y - LocationHeadBox.Y);
            if (headToFeetHeight < 5.0f || headToFeetHeight > 1500.0f) continue;

            PlayerData pdata;
            pdata.Head = LocationHeadBox;
            pdata.Toe = LocationToeBox;
            pdata.Distance = dist;
            pdata.IsKnocked = isKnocked;
            pdata.Health = Health;
            pdata.IsBot = cache.isBot;
            strncpy(pdata.PlayerName, cache.name, 63);
            pdata.PlayerName[63] = '\0';

            if (pdata.IsBot) tBot++; else tReal++;
            pdata.BoxHeight = headToFeetHeight * 1.15f;
            pdata.BoxWidth = pdata.BoxHeight * 0.48f;
            pdata.BoxX = pdata.Head.X - (pdata.BoxWidth * 0.5f);
            pdata.BoxY = pdata.Head.Y - (pdata.BoxHeight * 0.12f);

            if (cfg::esp::skeleton) {
                pdata.sHead = LocationHeadBox; // Reused without extra RPM!
                pdata.sChest = HookW2S(SharedViewMatrix, GetBonePosition(enemy, Offsets::Bones::Chest));
                pdata.sHip = HookW2S(SharedViewMatrix, GetBonePosition(enemy, Offsets::Bones::Hip));
                pdata.sLeftShoulder = HookW2S(SharedViewMatrix, GetBonePosition(enemy, Offsets::Bones::LeftShoulder));
                pdata.sRightShoulder = HookW2S(SharedViewMatrix, GetBonePosition(enemy, Offsets::Bones::RightShoulder));
                pdata.sLeftHand = HookW2S(SharedViewMatrix, GetBonePosition(enemy, Offsets::Bones::LeftHand));
                pdata.sRightHand = HookW2S(SharedViewMatrix, GetBonePosition(enemy, Offsets::Bones::RightHand));
                pdata.sLeftAnkle = HookW2S(SharedViewMatrix, GetBonePosition(enemy, Offsets::Bones::LeftAnkle));
                pdata.sRightAnkle = HookW2S(SharedViewMatrix, GetBonePosition(enemy, Offsets::Bones::RightAnkle));
            }
            tempPlayers.push_back(pdata);
        }

        if (bestTarget) {
            g_LocalPlayer.store(localPlayer);
            g_CurrentTargetObj.store(bestTarget);
            currentBestTarget.store(bestTarget);
            g_HasData.store(true);
        } else {
            g_CurrentTargetObj.store(0);
            currentBestTarget.store(0);
            g_HasData.store(false);
        }

        Vector3 bestScreenPos = bestTarget ? HookW2S(SharedViewMatrix, bestPos) : Vector3::Zero();

        {
            std::lock_guard<std::mutex> lock(players_mutex);
            if (!tempPlayers.empty()) {
                UpdatePlayerCacheLocked(tempPlayers);
            }
            players = std::move(tempPlayers);
            realPlayerCount = tReal;
            botCount = tBot;
            currentBestPos = bestScreenPos;
        }
    }

    // ========================================================================
    // ESP RENDERING (Clean, Crisp, Low-Draw-Call)
    // ========================================================================
    static ImU32 GetHealthColor(int health) {
        if (health >= 160) return IM_COL32(0, 255, 0, 255);
        if (health >= 100) return IM_COL32(255, 255, 0, 255);
        if (health >= 50) return IM_COL32(255, 165, 0, 255);
        return IM_COL32(255, 0, 0, 255);
    }

    static ImU32 GetBoxColor(bool isKnocked) {
        if (isKnocked) return IM_COL32(255, 0, 0, 255);
        return ImGui::ColorConvertFloat4ToU32(cfg::esp::box_color);
    }

    static ImU32 GetLineColor(bool isKnocked) {
        if (isKnocked) return IM_COL32(255, 0, 0, 255);
        return ImGui::ColorConvertFloat4ToU32(cfg::esp::line_color);
    }

    static void DrawCornerBox(ImDrawList* draw, float x, float y, float width, float height, ImU32 color, float thickness) {
        float cornerLen = width * 0.25f;
        draw->AddLine(ImVec2(x, y), ImVec2(x + cornerLen, y), color, thickness);
        draw->AddLine(ImVec2(x, y), ImVec2(x, y + cornerLen), color, thickness);
        draw->AddLine(ImVec2(x + width - cornerLen, y), ImVec2(x + width, y), color, thickness);
        draw->AddLine(ImVec2(x + width, y), ImVec2(x + width, y + cornerLen), color, thickness);
        draw->AddLine(ImVec2(x, y + height), ImVec2(x + cornerLen, y + height), color, thickness);
        draw->AddLine(ImVec2(x, y + height - cornerLen), ImVec2(x, y + height), color, thickness);
        draw->AddLine(ImVec2(x + width - cornerLen, y + height), ImVec2(x + width, y + height), color, thickness);
        draw->AddLine(ImVec2(x + width, y + height - cornerLen), ImVec2(x + width, y + height), color, thickness);
    }

    static void DrawAdvancedBox(ImDrawList* draw, float x, float y, float width, float height, bool isKnocked) {
        ImU32 finalColor = GetBoxColor(isKnocked);
        // Original glow layer: a wider rect in the same hue, alpha taken from
        // cfg::esp::box_glow_intensity. Restored for parity with DARKxKERNAL.
        ImU32 highlightCol = (finalColor & 0x00FFFFFF) | ((int)(cfg::esp::box_glow_intensity * 255) << 24);
        float th = cfg::esp::box_thickness;

        auto draw_rect_sharpened = [&](ImVec2 min, ImVec2 max, ImU32 col, float rounding, ImDrawFlags flags, float thick) {
            draw->AddRect(min, max, highlightCol, rounding, flags, thick + 1.0f);
            draw->AddRect(min, max, col, rounding, flags, thick);
        };

        switch (cfg::esp::box_style) {
            case 0:
                draw_rect_sharpened(ImVec2(x, y), ImVec2(x + width, y + height), finalColor, 0.0f, 0, th);
                break;
            case 1:
                draw->AddRectFilled(ImVec2(x, y), ImVec2(x + width, y + height), (finalColor & 0x00FFFFFF) | ((int)(cfg::esp::box_fill_alpha * 255) << 24));
                draw_rect_sharpened(ImVec2(x, y), ImVec2(x + width, y + height), finalColor, 0.0f, 0, th);
                break;
            case 2:
                draw->AddRect(ImVec2(x - 1, y - 1), ImVec2(x + width + 1, y + height + 1), highlightCol, 0.0f, 0, th + 0.5f);
                draw->AddRect(ImVec2(x, y), ImVec2(x + width, y + height), finalColor, 0.0f, 0, th);
                break;
            case 3:
                draw->AddRectFilled(ImVec2(x, y), ImVec2(x + width, y + height), (finalColor & 0x00FFFFFF) | ((int)(0.2f * 255) << 24));
                draw_rect_sharpened(ImVec2(x, y), ImVec2(x + width, y + height), finalColor, 0.0f, 0, th);
                break;
            case 4:
                DrawCornerBox(draw, x, y, width, height, highlightCol, th + 1.0f);
                DrawCornerBox(draw, x, y, width, height, finalColor, th);
                break;
            case 6:
                for (float tx = x; tx < x + width; tx += 16.f) {
                    draw->AddLine(ImVec2(tx, y), ImVec2(ImMin(tx + 8.f, x + width), y), highlightCol, th + 1.0f);
                    draw->AddLine(ImVec2(tx, y), ImVec2(ImMin(tx + 8.f, x + width), y), finalColor, th);
                    draw->AddLine(ImVec2(tx, y + height), ImVec2(ImMin(tx + 8.f, x + width), y + height), highlightCol, th + 1.0f);
                    draw->AddLine(ImVec2(tx, y + height), ImVec2(ImMin(tx + 8.f, x + width), y + height), finalColor, th);
                }
                for (float ty = y; ty < y + height; ty += 16.f) {
                    draw->AddLine(ImVec2(x, ty), ImVec2(x, ImMin(ty + 8.f, y + height)), highlightCol, th + 1.0f);
                    draw->AddLine(ImVec2(x, ty), ImVec2(x, ImMin(ty + 8.f, y + height)), finalColor, th);
                    draw->AddLine(ImVec2(x + width, ty), ImVec2(x + width, ImMin(ty + 8.f, y + height)), highlightCol, th + 1.0f);
                    draw->AddLine(ImVec2(x + width, ty), ImVec2(x + width, ImMin(ty + 8.f, y + height)), finalColor, th);
                }
                break;
            case 8:
                draw_rect_sharpened(ImVec2(x, y), ImVec2(x + width, y + height), finalColor, cfg::esp::box_corner_round, 0, th);
                break;
            default:
                draw_rect_sharpened(ImVec2(x, y), ImVec2(x + width, y + height), finalColor, 0.0f, 0, th);
                break;
        }
    }

    static void DrawAdvancedHealthBar(ImDrawList* draw, float x, float y, float width, float height, int health, bool isKnocked) {
        const float maxHealth = 200.0f;
        float healthPercent = ImClamp(health / maxHealth, 0.0f, 1.0f);
        float fillHeight = height * healthPercent;
        float fillY = y + (height - fillHeight);
        draw->AddRectFilled(ImVec2(x, y), ImVec2(x + width, y + height), IM_COL32(0, 0, 0, 150), cfg::esp::health_rounding);

        ImU32 hpColor = isKnocked ? IM_COL32(255, 0, 0, 255) : (cfg::esp::health_gradient ? GetHealthColor(health) : IM_COL32(0, 255, 0, 255));
        draw->AddRectFilled(ImVec2(x, fillY), ImVec2(x + width, y + height), hpColor, cfg::esp::health_rounding);
    }

    static void DrawAdvancedLine(ImDrawList* draw, ImVec2 from, ImVec2 to, bool isKnocked) {
        ImU32 col = GetLineColor(isKnocked);
        // Original glow layer (cfg::esp::line_glow_intensity) and the dotted
        // line_style == 1 mode, both restored for parity with DARKxKERNAL.
        ImU32 highlightCol = (col & 0x00FFFFFF) | ((int)(cfg::esp::line_glow_intensity * 255) << 24);
        float th = cfg::esp::line_thickness;

        if (cfg::esp::line_style == 1) {
            float len = sqrtf(powf(to.x - from.x, 2) + powf(to.y - from.y, 2));
            if (len > 0.f) {
                for (float t = 0; t < len; t += 8.0f) {
                    ImVec2 pos = ImVec2(from.x + (to.x - from.x) * (t / len), from.y + (to.y - from.y) * (t / len));
                    draw->AddCircleFilled(pos, 2.5f, highlightCol);
                    draw->AddCircleFilled(pos, 2.0f, col);
                }
            }
        } else {
            draw->AddLine(from, to, highlightCol, th + 1.0f);
            draw->AddLine(from, to, col, th);
        }
    }

    static void DrawSafeBoneLine(ImDrawList* draw, Vector3 p1, Vector3 p2, ImU32 color, float thick) {
        if (p1.X <= 0 || p1.Y <= 0 || p2.X <= 0 || p2.Y <= 0) return;
        ImU32 highlightCol = (color & 0x00FFFFFF) | ((int)(cfg::esp::line_glow_intensity * 255) << 24);
        draw->AddLine(ImVec2(p1.X, p1.Y), ImVec2(p2.X, p2.Y), highlightCol, thick + 1.0f);
        draw->AddLine(ImVec2(p1.X, p1.Y), ImVec2(p2.X, p2.Y), color, thick);
    }

    static void DrawOutlinedText(ImDrawList* draw, float fSize, ImVec2 pos, ImU32 color, const char* text) {
        draw->AddText(NULL, fSize, ImVec2(pos.x - 1.f, pos.y), IM_COL32(0, 0, 0, 230), text);
        draw->AddText(NULL, fSize, ImVec2(pos.x + 1.f, pos.y), IM_COL32(0, 0, 0, 230), text);
        draw->AddText(NULL, fSize, ImVec2(pos.x, pos.y - 1.f), IM_COL32(0, 0, 0, 230), text);
        draw->AddText(NULL, fSize, ImVec2(pos.x, pos.y + 1.f), IM_COL32(0, 0, 0, 230), text);
        draw->AddText(NULL, fSize, pos, color, text);
    }

    void RenderESP(ImDrawList* draw, float sw, float sh) {
        if (!cfg::other::activate_menu) return;

        std::vector<PlayerData> playersCopy;
        std::vector<CachedPlayerData> cachedCopy;
        int displayReal = 0;
        Vector3 bestPosCopy;
        bool hasFreshData = false;
        bool hasCache = false;
        bool inGame = g_InGame.load();
        bool matchRunning = g_MatchRunning.load();

        static auto lastGameTime = std::chrono::steady_clock::now();
        if (inGame) {
            lastGameTime = std::chrono::steady_clock::now();
        }

        {
            std::lock_guard<std::mutex> lock(players_mutex);
            if (!inGame) {
                if (std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - lastGameTime).count() > 5) {
                    if (g_hasValidCache) ClearPlayerCacheLocked();
                }
            }
            playersCopy = players;
            displayReal = realPlayerCount;
            bestPosCopy = currentBestPos;
            hasFreshData = !playersCopy.empty();
            hasCache = g_hasValidCache && !IsCacheExpiredLocked();
            if (!hasFreshData && hasCache) {
                cachedCopy.assign(g_cachedPlayers, g_cachedPlayers + g_cachedPlayerCount);
            }
        }

        static auto matchStartTime = std::chrono::steady_clock::now();
        static bool wasInMatch = false;
        if (matchRunning && !wasInMatch) {
            matchStartTime = std::chrono::steady_clock::now();
        }
        wasInMatch = matchRunning;

        if (cfg::esp::enable && cfg::esp::show_timer) {
            float timerY = sh - 120.0f;
            float timerX = sw * 0.5f;
            char timerText[48];
            ImU32 timerColor = IM_COL32(255, 255, 255, 255);

            if (!matchRunning) {
                snprintf(timerText, sizeof(timerText), "NOT IN GAME");
                timerColor = IM_COL32(180, 180, 180, 255);
            } else {
                int elapsedSecs = (int)std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - matchStartTime).count();
                int remainingSecs = 190 - elapsedSecs;
                if (remainingSecs > 0) {
                    snprintf(timerText, sizeof(timerText), "MATCH TIMER: %d:%02d", remainingSecs / 60, remainingSecs % 60);
                    timerColor = IM_COL32(0, 255, 255, 255);
                } else {
                    snprintf(timerText, sizeof(timerText), "FINISH THE GAME");
                    timerColor = IM_COL32(255, 50, 50, 255);
                }
            }

            float fontSize = 36.0f;
            ImVec2 tSize = ImGui::GetFont()->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, timerText);
            draw->AddRectFilled(ImVec2(timerX - tSize.x * 0.5f - 22.f, timerY), ImVec2(timerX + tSize.x * 0.5f + 22.f, timerY + 56.0f), IM_COL32(12, 8, 10, 225), 12.0f);
            draw->AddRect(ImVec2(timerX - tSize.x * 0.5f - 22.f, timerY), ImVec2(timerX + tSize.x * 0.5f + 22.f, timerY + 56.0f), timerColor, 12.0f, 0, 2.0f);
            draw->AddText(NULL, fontSize, ImVec2(timerX - tSize.x * 0.5f, timerY + 10.0f), timerColor, timerText);
        }

        if (!inGame) return;

        if (cfg::aim::show_fov) {
            float fovRad = (cfg::aim::fov / 360.0f) * (sh * 0.5f);
            draw->AddCircle(ImVec2(sw * 0.5f, sh * 0.5f), fovRad, ImGui::ColorConvertFloat4ToU32(cfg::aim::fov_color), 48, 2.0f);
        }

        if (cfg::aim::show_aimline && currentBestTarget.load() != 0) {
            if (bestPosCopy.X > 0 && bestPosCopy.Y > 0) {
                draw->AddLine(ImVec2(sw * 0.5f, sh * 0.5f), ImVec2(bestPosCopy.X, bestPosCopy.Y), IM_COL32(0, 255, 255, 255), 2.2f);
            }
        }

        if (!cfg::esp::enable) return;

        if (cfg::esp::count) {
            int cnt = (hasFreshData || hasCache) ? displayReal : 0;
            char eText[32];
            snprintf(eText, sizeof(eText), "ENEMIES: %d", cnt);

            float totalW = 240.0f;
            float boxX = (sw - totalW) * 0.5f;
            float boxY = 90.0f;
            ImVec2 pMin(boxX, boxY);
            ImVec2 pMax(boxX + totalW, boxY + 56.0f);

            draw->AddRectFilled(pMin, pMax, IM_COL32(12, 16, 22, 225), 16.0f);
            draw->AddRect(pMin, pMax, IM_COL32(0, 235, 255, 240), 16.0f, 0, 2.5f);

            ImVec2 tSize = ImGui::GetFont()->CalcTextSizeA(32.f, FLT_MAX, 0.0f, eText);
            draw->AddText(NULL, 32.f, ImVec2(boxX + (totalW - tSize.x) * 0.5f, boxY + 11.f), IM_COL32(0, 245, 255, 255), eText);
        }

        if (!hasFreshData && !hasCache) return;

        int playerCount = hasFreshData ? (int)playersCopy.size() : (int)cachedCopy.size();

        for (int i = 0; i < playerCount; i++) {
            Vector3 headPos;
            float boxX, boxY, boxWidth, boxHeight, distance;
            int health;
            bool isKnocked;
            const char* playerName;
            Vector3 sHead, sChest, sHip, sLeftShoulder, sRightShoulder;
            Vector3 sLeftHand, sRightHand, sLeftAnkle, sRightAnkle;

            if (hasFreshData) {
                const auto& p = playersCopy[i];
                headPos = p.Head;
                boxX = p.BoxX; boxY = p.BoxY; boxWidth = p.BoxWidth; boxHeight = p.BoxHeight;
                distance = p.Distance; health = p.Health; isKnocked = p.IsKnocked;
                playerName = p.PlayerName;
                sHead = p.sHead; sChest = p.sChest; sHip = p.sHip; sLeftShoulder = p.sLeftShoulder;
                sRightShoulder = p.sRightShoulder; sLeftHand = p.sLeftHand; sRightHand = p.sRightHand;
                sLeftAnkle = p.sLeftAnkle; sRightAnkle = p.sRightAnkle;
            } else {
                const auto& p = cachedCopy[i];
                if (!p.isValid) continue;
                headPos = p.Head;
                boxX = p.BoxX; boxY = p.BoxY; boxWidth = p.BoxWidth; boxHeight = p.BoxHeight;
                distance = p.Distance; health = p.Health; isKnocked = p.IsKnocked;
                playerName = p.PlayerName;
                sHead = p.sHead; sChest = p.sChest; sHip = p.sHip; sLeftShoulder = p.sLeftShoulder;
                sRightShoulder = p.sRightShoulder; sLeftHand = p.sLeftHand; sRightHand = p.sRightHand;
                sLeftAnkle = p.sLeftAnkle; sRightAnkle = p.sRightAnkle;
            }

            if (cfg::esp::skeleton) {
                ImU32 sCol = isKnocked ? IM_COL32(255, 0, 0, 255) : ImGui::ColorConvertFloat4ToU32(cfg::esp::skeleton_color);
                const float th = 1.8f;
                DrawSafeBoneLine(draw, sHead, sChest, sCol, th);
                DrawSafeBoneLine(draw, sChest, sHip, sCol, th);
                DrawSafeBoneLine(draw, sChest, sLeftShoulder, sCol, th);
                DrawSafeBoneLine(draw, sChest, sRightShoulder, sCol, th);
                DrawSafeBoneLine(draw, sLeftShoulder, sLeftHand, sCol, th);
                DrawSafeBoneLine(draw, sRightShoulder, sRightHand, sCol, th);
                DrawSafeBoneLine(draw, sHip, sLeftAnkle, sCol, th);
                DrawSafeBoneLine(draw, sHip, sRightAnkle, sCol, th);
            }

            if (cfg::esp::box) DrawAdvancedBox(draw, boxX, boxY, boxWidth, boxHeight, isKnocked);
            if (cfg::esp::health && health > 0) DrawAdvancedHealthBar(draw, boxX - 8.f, boxY, cfg::esp::health_width, boxHeight, health, isKnocked);
            if (cfg::esp::line) DrawAdvancedLine(draw, ImVec2(sw * 0.5f, 80.f), ImVec2(headPos.X, headPos.Y), isKnocked);
            if (cfg::esp::head_dot) draw->AddCircleFilled(ImVec2(headPos.X, headPos.Y), cfg::esp::head_dot_radius, IM_COL32(255, 0, 0, 255), 12);

            if (cfg::esp::health_text && health > 0) {
                float fSize = cfg::esp::hp_text_size;
                ImU32 textColor = ImGui::ColorConvertFloat4ToU32(cfg::esp::hp_text_color);
                char hText[16];
                snprintf(hText, sizeof(hText), "%d", health);
                ImVec2 textSize = ImGui::GetFont()->CalcTextSizeA(fSize, FLT_MAX, 0.0f, hText);
                ImVec2 pos(boxX + (boxWidth - textSize.x) * 0.5f, boxY - fSize - 6.0f);
                DrawOutlinedText(draw, fSize, pos, textColor, hText);
            }

            if (cfg::esp::name) {
                float fSize = cfg::esp::name_size;
                ImU32 textColor = ImGui::ColorConvertFloat4ToU32(cfg::esp::name_color);
                ImVec2 textSize = ImGui::GetFont()->CalcTextSizeA(fSize, FLT_MAX, 0.0f, playerName);
                float yOffset = (cfg::esp::health_text && health > 0) ? (cfg::esp::hp_text_size + fSize + 11.f) : (fSize + 6.0f);
                ImVec2 pos(boxX + (boxWidth - textSize.x) * 0.5f, boxY - yOffset);
                DrawOutlinedText(draw, fSize, pos, textColor, playerName);
            }

            if (cfg::esp::distance) {
                float fSize = cfg::esp::distance_size;
                ImU32 textColor = ImGui::ColorConvertFloat4ToU32(cfg::esp::distance_color);
                char dText[16];
                snprintf(dText, sizeof(dText), "%.0fm", distance);
                ImVec2 textSize = ImGui::GetFont()->CalcTextSizeA(fSize, FLT_MAX, 0.0f, dText);
                ImVec2 pos(boxX + (boxWidth - textSize.x) * 0.5f, boxY + boxHeight + 2.0f);
                DrawOutlinedText(draw, fSize, pos, textColor, dText);
            }

            if (cfg::esp::alert_360 && !isKnocked && headPos.X > 0 && headPos.Y > 0) {
                Draw360Alert(draw, Vector3(headPos.X, headPos.Y, distance), distance, sw, sh, isKnocked);
            }
        }
    }
}
