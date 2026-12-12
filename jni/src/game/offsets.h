#pragma once
#include "../external/json.hpp"
#include "../protect/oxorany.h"
#include "../protect/oxorany_include.h"
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <openssl/sha.h>
#include <string>
#include <unistd.h>

namespace Offsets {

// Dynamic session mask seed and static pepper for Anti-RAM Dump Protection
inline uintptr_t g_MaskSeed = 0;
#ifdef __LP64__
inline const uintptr_t g_StaticSalt = 0xA5C3F092E1B46D78ULL;
#else
inline const uintptr_t g_StaticSalt = 0xE1B46D78UL;
#endif

inline void InitMaskSeed() {
  if (g_MaskSeed == 0) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
#ifdef __LP64__
    uintptr_t s = ((uintptr_t)ts.tv_nsec << 16) ^ ((uintptr_t)ts.tv_sec << 32) ^
                  (uintptr_t)getpid();
    if (s == 0)
      s = 0x5D8E4B172C9F3A61ULL;
#else
    uintptr_t s = ((uintptr_t)ts.tv_nsec << 12) ^ ((uintptr_t)ts.tv_sec << 3) ^
                  (uintptr_t)getpid();
    if (s == 0)
      s = 0x2C9F3A61UL;
#endif
    g_MaskSeed = s;
  }
}

inline uintptr_t Obfuscate(uintptr_t realVal) {
  if (realVal == 0)
    return 0;
  InitMaskSeed();
  return realVal ^ g_MaskSeed ^ g_StaticSalt;
}

inline uintptr_t Deobfuscate(uintptr_t encVal) {
  if (encVal == 0 || g_MaskSeed == 0)
    return 0;
  return encVal ^ g_MaskSeed ^ g_StaticSalt;
}

// MaskedOffset wrapper: In RAM only the XOR-masked hash sits.
// Plain offset is only computed in CPU registers when accessed, then
// disappears.
struct MaskedOffset {
  uintptr_t enc_val = 0;

  MaskedOffset() : enc_val(0) {}
  MaskedOffset(uintptr_t realVal) { set(realVal); }

  inline void set(uintptr_t realVal) {
    if (realVal == 0) {
      enc_val = 0;
    } else {
      enc_val = Obfuscate(realVal);
    }
  }

  inline uintptr_t get() const { return Deobfuscate(enc_val); }

  inline operator uintptr_t() const { return get(); }

  inline MaskedOffset &operator=(uintptr_t realVal) {
    set(realVal);
    return *this;
  }

  inline MaskedOffset &operator=(const MaskedOffset &other) {
    enc_val = other.enc_val;
    return *this;
  }
};

// ZERO FALLBACK: All initialized to 0x0. Zero hardcoded offsets in the binary!
inline MaskedOffset GameFacade = 0;
inline MaskedOffset GameFacade_P2 = 0;

// Game Engine Hierarchy
inline MaskedOffset BaseGame_Match = 0;
inline MaskedOffset CurrentObserve = 0;
inline MaskedOffset ObserverPlayer = 0;
inline MaskedOffset BaseGame_Timer = 0;
inline MaskedOffset GhostHack = 0;
inline MaskedOffset Match_PlayerDict = 0;
inline MaskedOffset Match_PlayerDict2 = 0;
inline MaskedOffset Match_LocalPlayer = 0;

// Dictionary
inline MaskedOffset Dict_Entries = 0;
inline MaskedOffset Dict_Count = 0;
inline MaskedOffset Dict_ArrayHeader = 0;
inline MaskedOffset Dict_EntryStride = 0;
inline MaskedOffset Dict_EntryValue = 0;

// Player Offsets
inline MaskedOffset Player_Rotation = 0;
inline MaskedOffset Player_HeadTF = 0;
inline MaskedOffset Player_FootTF = 0;
inline MaskedOffset Player_Camera = 0;
inline MaskedOffset Player_IsFiring = 0;
inline MaskedOffset Player_HP = 0;
inline MaskedOffset Player_IsDead = 0;
inline MaskedOffset Player_ColWrite = 0;
inline MaskedOffset Player_Avatar = 0;
inline MaskedOffset Avatar_Uma = 0;
inline MaskedOffset Uma_Visible = 0;
inline MaskedOffset Uma_Data = 0;
inline MaskedOffset UmaData_Skip = 0;
inline MaskedOffset Player_HedColider = 0;
inline MaskedOffset Player_DeathInfo = 0;
inline MaskedOffset Player_IsBot = 0;
inline MaskedOffset Player_Name = 0;

// Camera
inline MaskedOffset Camera_Follow = 0;
inline MaskedOffset Camera_IntPtr = 0;
inline MaskedOffset Camera_Matrix = 0;

// HP Traversal
inline MaskedOffset HP_List = 0;
inline MaskedOffset HP_Entry = 0;
inline MaskedOffset HP_Value = 0;

// Silent Aim / Bullet Projectile
inline MaskedOffset Player_BulletInfo = 0;
inline MaskedOffset Bullet_SpawnPos = 0;
inline MaskedOffset Bullet_DirWrite = 0;

// Fallback / Misc
inline MaskedOffset MainCameraFallback = 0;
inline MaskedOffset WeaponInstance = 0;
inline MaskedOffset ReloadInstance = 0;
inline MaskedOffset InventoryManager = 0;
inline MaskedOffset StatusStruct = 0;

// Helper Engine Offsets
inline MaskedOffset TransformToObj = 0;
inline MaskedOffset ObjToIndex = 0;
inline MaskedOffset ObjToMatrix = 0;
inline MaskedOffset MatrixList = 0;
inline MaskedOffset MatrixIndices = 0;
inline MaskedOffset MatrixSize = 0;
inline MaskedOffset IndexSize = 0;
inline MaskedOffset TimeServiceSpeed = 0;
inline MaskedOffset MatchRunning = 0;
inline MaskedOffset WeaponData = 0;
inline MaskedOffset RecoilValue = 0;
inline MaskedOffset FastReloadTrigger = 0;
inline MaskedOffset StatusData = 0;
inline MaskedOffset StateID = 0;
inline MaskedOffset ActiveItem = 0;
inline MaskedOffset WeaponComponent = 0;
inline MaskedOffset NoRecoil = 0;
inline MaskedOffset ItemData = 0;
inline MaskedOffset WeaponId = 0;

// Bones
inline MaskedOffset Bone_Head = 0;
inline MaskedOffset Bone_Chest = 0;
inline MaskedOffset Bone_Hip = 0;
inline MaskedOffset Bone_Feet = 0;
inline MaskedOffset Bone_Neck = 0;
inline MaskedOffset Bone_Spine = 0;
inline MaskedOffset Bone_LeftShoulder = 0;
inline MaskedOffset Bone_RightShoulder = 0;
inline MaskedOffset Bone_LeftHand = 0;
inline MaskedOffset Bone_RightHand = 0;
inline MaskedOffset Bone_LeftAnkle = 0;
inline MaskedOffset Bone_RightAnkle = 0;

// Nested Namespaces with Direct Alias References
namespace Engine {
inline MaskedOffset &BaseGamePtr = GameFacade_P2;
inline MaskedOffset &Match = BaseGame_Match;
inline MaskedOffset &Dictionary = Match_PlayerDict2;
inline MaskedOffset &EntityList = Dict_Entries;
inline MaskedOffset &TimeService = BaseGame_Timer;
inline MaskedOffset &TimeServiceSpeed = Offsets::TimeServiceSpeed;
} // namespace Engine

namespace Match {
inline MaskedOffset &MatchRunning = Offsets::MatchRunning;
inline MaskedOffset &LocalPlayer = Match_LocalPlayer;
} // namespace Match

namespace Camera {
inline MaskedOffset &FollowCamera = Player_Camera;
inline MaskedOffset &CameraObject = Camera_Follow;
inline MaskedOffset &RawCameraData = Camera_IntPtr;
inline MaskedOffset &ViewMatrix = Camera_Matrix;
} // namespace Camera

namespace Transform {
inline MaskedOffset &TransformToObj = Offsets::TransformToObj;
inline MaskedOffset &ObjToIndex = Offsets::ObjToIndex;
inline MaskedOffset &ObjToMatrix = Offsets::ObjToMatrix;
inline MaskedOffset &MatrixList = Offsets::MatrixList;
inline MaskedOffset &MatrixIndices = Offsets::MatrixIndices;
inline MaskedOffset &MatrixSize = Offsets::MatrixSize;
inline MaskedOffset &IndexSize = Offsets::IndexSize;
} // namespace Transform

namespace Player {
inline MaskedOffset &MainCamera = MainCameraFallback;
inline MaskedOffset &WeaponInstance = Offsets::WeaponInstance;
inline MaskedOffset &ReloadInstance = Offsets::ReloadInstance;
inline MaskedOffset &AvatarManager = Player_Avatar;
inline MaskedOffset &StatusStruct = Offsets::StatusStruct;
inline MaskedOffset &IsSpectating = Player_IsDead;
inline MaskedOffset &HeadCollider = Player_HedColider;
inline MaskedOffset &AimTargetWrite = Player_ColWrite;
inline MaskedOffset &FiringState = Player_IsFiring;
inline MaskedOffset &ViewRotation = Player_Rotation;
inline MaskedOffset &ClientBotCheck = Player_IsBot;
inline MaskedOffset &NamePtr = Player_Name;
inline MaskedOffset &InventoryManager = Offsets::InventoryManager;
inline MaskedOffset &AimingInfo = Player_BulletInfo;
inline MaskedOffset &AimingInfoStartPos = Bullet_SpawnPos;
inline MaskedOffset &AimingInfoDirection = Bullet_DirWrite;
inline MaskedOffset &HealthChain1 = Player_HP;
inline MaskedOffset &HealthChain2 = HP_List;
inline MaskedOffset &HealthChain3 = HP_Entry;
inline MaskedOffset &HealthValue = HP_Value;
inline MaskedOffset &IsDead = Player_IsDead;
} // namespace Player

namespace Weapon {
inline MaskedOffset &WeaponData = Offsets::WeaponData;
inline MaskedOffset &RecoilValue = Offsets::RecoilValue;
inline MaskedOffset &FastReloadTrigger = Offsets::FastReloadTrigger;
} // namespace Weapon

namespace Status {
inline MaskedOffset &StatusData = Offsets::StatusData;
inline MaskedOffset &StateID = Offsets::StateID;
} // namespace Status

namespace Avatar {
inline MaskedOffset &UmaSimple = Avatar_Uma;
inline MaskedOffset &IsVisible = Uma_Visible;
inline MaskedOffset &UmaData = Uma_Data;
inline MaskedOffset &IsDead = UmaData_Skip;
} // namespace Avatar

namespace Inventory {
inline MaskedOffset &ActiveItem = Offsets::ActiveItem;
inline MaskedOffset &WeaponComponent = Offsets::WeaponComponent;
inline MaskedOffset &NoRecoil = Offsets::NoRecoil;
inline MaskedOffset &ItemData = Offsets::ItemData;
inline MaskedOffset &WeaponId = Offsets::WeaponId;
} // namespace Inventory

namespace Bones {
inline MaskedOffset &Head = Bone_Head;
inline MaskedOffset &Chest = Bone_Chest;
inline MaskedOffset &Hip = Bone_Hip;
inline MaskedOffset &Feet = Bone_Feet;
inline MaskedOffset &Neck = Bone_Neck;
inline MaskedOffset &Spine = Bone_Spine;
inline MaskedOffset &LeftShoulder = Bone_LeftShoulder;
inline MaskedOffset &RightShoulder = Bone_RightShoulder;
inline MaskedOffset &LeftHand = Bone_LeftHand;
inline MaskedOffset &RightHand = Bone_RightHand;
inline MaskedOffset &LeftAnkle = Bone_LeftAnkle;
inline MaskedOffset &RightAnkle = Bone_RightAnkle;
} // namespace Bones

inline uintptr_t DecryptVal(const std::string &hexStr,
                            const unsigned char *shaKey) {
  if (hexStr.length() < 16)
    return 0;
  uint64_t val = 0;
  for (size_t i = 0; i < 8; ++i) {
    char b[3] = {hexStr[i * 2], hexStr[i * 2 + 1], 0};
    unsigned char rawByte = (unsigned char)strtoul(b, nullptr, 16);
    unsigned char decByte = rawByte ^ shaKey[i % 32];
    val |= ((uint64_t)decByte << (i * 8));
  }
  return (uintptr_t)val;
}

inline void WipeOffsets() {
  g_MaskSeed = 0;
  GameFacade = 0;
  GameFacade_P2 = 0;
  BaseGame_Match = 0;
  CurrentObserve = 0;
  ObserverPlayer = 0;
  BaseGame_Timer = 0;
  GhostHack = 0;
  Match_PlayerDict = 0;
  Match_PlayerDict2 = 0;
  Match_LocalPlayer = 0;
  Dict_Entries = 0;
  Dict_Count = 0;
  Dict_ArrayHeader = 0;
  Dict_EntryStride = 0;
  Dict_EntryValue = 0;
  Player_Rotation = 0;
  Player_HeadTF = 0;
  Player_FootTF = 0;
  Player_Camera = 0;
  Player_IsFiring = 0;
  Player_HP = 0;
  Player_IsDead = 0;
  Player_ColWrite = 0;
  Player_Avatar = 0;
  Avatar_Uma = 0;
  Uma_Visible = 0;
  Uma_Data = 0;
  UmaData_Skip = 0;
  Player_HedColider = 0;
  Player_DeathInfo = 0;
  Player_IsBot = 0;
  Player_Name = 0;
  Camera_Follow = 0;
  Camera_IntPtr = 0;
  Camera_Matrix = 0;
  HP_List = 0;
  HP_Entry = 0;
  HP_Value = 0;
  Player_BulletInfo = 0;
  Bullet_SpawnPos = 0;
  Bullet_DirWrite = 0;
  MainCameraFallback = 0;
  WeaponInstance = 0;
  ReloadInstance = 0;
  InventoryManager = 0;
  StatusStruct = 0;
  Bone_Head = 0;
  Bone_Chest = 0;
  Bone_Hip = 0;
  Bone_Feet = 0;
  Bone_Neck = 0;
  Bone_Spine = 0;
  Bone_LeftShoulder = 0;
  Bone_RightShoulder = 0;
  Bone_LeftHand = 0;
  Bone_RightHand = 0;
  Bone_LeftAnkle = 0;
  Bone_RightAnkle = 0;
  TransformToObj = 0;
  ObjToIndex = 0;
  ObjToMatrix = 0;
  MatrixList = 0;
  MatrixIndices = 0;
  MatrixSize = 0;
  IndexSize = 0;
  TimeServiceSpeed = 0;
  MatchRunning = 0;
  WeaponData = 0;
  RecoilValue = 0;
  FastReloadTrigger = 0;
  StatusData = 0;
  StateID = 0;
  ActiveItem = 0;
  WeaponComponent = 0;
  NoRecoil = 0;
  ItemData = 0;
  WeaponId = 0;
}

inline bool ApplyDynamicOffsets(const nlohmann::json &jOffsets,
                                const std::string &keyStr) {
  if (!jOffsets.is_object() || jOffsets.empty()) {
    WipeOffsets();
    return false;
  }

  InitMaskSeed();

  std::string staticWords = oxorany(
      "8e9b1c4f6a2d0e7b5c3a8f1e9d2b4a7c0f6e8b1d3a5c7e9f2b4a6d8c0e1f3a5b");
  std::string fullKey = keyStr + staticWords;

  unsigned char shaKey[SHA256_DIGEST_LENGTH];
  SHA256((const unsigned char *)fullKey.c_str(), fullKey.length(), shaKey);

  auto get = [&](const char *name) -> uintptr_t {
    if (jOffsets.contains(name)) {
      std::string hexVal = jOffsets[name].get<std::string>();
      uintptr_t v = DecryptVal(hexVal, shaKey);
      return v;
    }
    return 0;
  };

  GameFacade = get("GameFacade");
  GameFacade_P2 = get("GameFacade_P2");
  BaseGame_Match = get("BaseGame_Match");
  CurrentObserve = get("CurrentObserve");
  ObserverPlayer = get("ObserverPlayer");
  BaseGame_Timer = get("BaseGame_Timer");
  GhostHack = get("GhostHack");
  Match_PlayerDict = get("Match_PlayerDict");
  Match_PlayerDict2 = get("Match_PlayerDict2");
  Match_LocalPlayer = get("Match_LocalPlayer");

  Dict_Entries = get("Dict_Entries");
  Dict_Count = get("Dict_Count");
  Dict_ArrayHeader = get("Dict_ArrayHeader");
  Dict_EntryStride = get("Dict_EntryStride");
  Dict_EntryValue = get("Dict_EntryValue");

  Player_Rotation = get("Player_Rotation");
  Player_HeadTF = get("Player_HeadTF");
  Player_FootTF = get("Player_FootTF");
  Player_Camera = get("Player_Camera");
  Player_IsFiring = get("Player_IsFiring");
  Player_HP = get("Player_HP");
  Player_IsDead = get("Player_IsDead");
  Player_ColWrite = get("Player_ColWrite");
  Player_Avatar = get("Player_Avatar");
  Avatar_Uma = get("Avatar_Uma");
  Uma_Visible = get("Uma_Visible");
  Uma_Data = get("Uma_Data");
  UmaData_Skip = get("UmaData_Skip");
  Player_HedColider = get("Player_HedColider");
  Player_DeathInfo = get("Player_DeathInfo");
  Player_IsBot = get("Player_IsBot");
  Player_Name = get("Player_Name");

  Camera_Follow = get("Camera_Follow");
  Camera_IntPtr = get("Camera_IntPtr");
  Camera_Matrix = get("Camera_Matrix");

  HP_List = get("HP_List");
  HP_Entry = get("HP_Entry");
  HP_Value = get("HP_Value");

  Player_BulletInfo = get("Player_BulletInfo");
  Bullet_SpawnPos = get("Bullet_SpawnPos");
  Bullet_DirWrite = get("Bullet_DirWrite");

  MainCameraFallback = get("MainCameraFallback");
  WeaponInstance = get("WeaponInstance");
  ReloadInstance = get("ReloadInstance");
  InventoryManager = get("InventoryManager");
  StatusStruct = get("StatusStruct");

  Bone_Head = get("Bones_Head");
  Bone_Chest = get("Bones_Chest");
  Bone_Hip = get("Bones_Hip");
  Bone_Feet = get("Bones_Feet");
  Bone_Neck = get("Bones_Neck");
  Bone_Spine = get("Bones_Spine");
  Bone_LeftShoulder = get("Bones_LeftShoulder");
  Bone_RightShoulder = get("Bones_RightShoulder");
  Bone_LeftHand = get("Bones_LeftHand");
  Bone_RightHand = get("Bones_RightHand");
  Bone_LeftAnkle = get("Bones_LeftAnkle");
  Bone_RightAnkle = get("Bones_RightAnkle");

  TransformToObj = get("TransformToObj");
  ObjToIndex = get("ObjToIndex");
  ObjToMatrix = get("ObjToMatrix");
  MatrixList = get("MatrixList");
  MatrixIndices = get("MatrixIndices");
  MatrixSize = get("MatrixSize");
  IndexSize = get("IndexSize");

  TimeServiceSpeed = get("TimeServiceSpeed");
  MatchRunning = get("MatchRunning");
  WeaponData = get("WeaponData");
  RecoilValue = get("RecoilValue");
  FastReloadTrigger = get("FastReloadTrigger");
  StatusData = get("StatusData");
  StateID = get("StateID");
  ActiveItem = get("ActiveItem");
  WeaponComponent = get("WeaponComponent");
  NoRecoil = get("NoRecoil");
  ItemData = get("ItemData");
  WeaponId = get("WeaponId");

  // Clean up sensitive shaKey from memory immediately
  memset(shaKey, 0, sizeof(shaKey));

  // ZERO-FALLBACK VALIDATION:
  // Core offsets MUST be non-zero and delivered by server.
  // If server failed, missed, or connection dropped, reject execution!
  bool isValid =
      ((uintptr_t)GameFacade != 0 && (uintptr_t)BaseGame_Match != 0 &&
       (uintptr_t)Player_Rotation != 0 && (uintptr_t)Camera_Matrix != 0 &&
       (uintptr_t)TransformToObj != 0 && (uintptr_t)Bone_Head != 0);

  if (!isValid) {
    WipeOffsets();
    return false;
  }

  return true;
}

} // namespace Offsets
