#pragma once
#include "imgui.h"
#include "imgui_internal.h"
#include <unordered_map>

inline float g_sw = 0.f;
inline float g_sh = 0.f;

namespace ui {

namespace clr {
    // Original Cyber Dark + Electric Cyan tokens (flat/clean, zero particle overhead)
    inline ImVec4 bg           = ImVec4(0.02f, 0.05f, 0.09f, 0.98f);
    inline ImVec4 bg_two       = ImVec4(0.03f, 0.08f, 0.14f, 0.98f);
    inline ImVec4 sidebar      = ImVec4(0.01f, 0.04f, 0.08f, 0.98f);
    inline ImVec4 panel        = ImVec4(0.03f, 0.08f, 0.14f, 0.98f);
    inline ImVec4 widget       = ImVec4(0.07f, 0.14f, 0.22f, 1.00f);

    inline ImVec4 accent       = ImVec4(0.00f, 0.85f, 1.00f, 1.0f);
    inline ImVec4 accent_light = ImVec4(0.40f, 0.95f, 1.00f, 1.0f);
    inline ImVec4 accent_dark  = ImVec4(0.00f, 0.40f, 0.70f, 1.0f);

    inline ImVec4 text         = ImVec4(0.95f, 0.98f, 1.00f, 1.0f);
    inline ImVec4 text_light   = ImVec4(1.00f, 1.00f, 1.00f, 1.0f);
    inline ImVec4 text_dim     = ImVec4(0.70f, 0.85f, 0.95f, 1.0f);
    inline ImVec4 text_muted   = ImVec4(0.45f, 0.65f, 0.80f, 1.0f);

    inline ImVec4 border       = ImVec4(0.00f, 0.70f, 1.00f, 0.60f);
    inline ImVec4 border_light = ImVec4(0.00f, 0.92f, 1.00f, 0.85f);
    inline ImVec4 border_dark  = ImVec4(0.00f, 0.00f, 0.00f, 0.60f);
    inline ImVec4 subtab_bg    = ImVec4(0.02f, 0.06f, 0.11f, 1.0f);

    inline constexpr ImVec4 bg_main() { return bg; }
    inline constexpr ImVec4 bg_two_val() { return bg_two; }
}

namespace style {
    inline std::unordered_map<ImGuiID, float> anims;
    inline std::unordered_map<ImGuiID, ImVec4> anim_colors;
    inline float content_w = 0.f;
    inline float content_alpha = 1.f;
    inline bool popup_open = false;
    inline ImGuiID active_popup_id = 0;
    inline bool is_scrolling = false;
    inline constexpr float S = 1.0f;

    inline float ui_scale() {
        if (g_sh <= 0.f) return 1.0f;
        return ImClamp(g_sh / 1080.0f, 0.70f, 1.38f);
    }

    void tick();
    float anim(ImGuiID id, float tgt, float spd = 12.f);
    ImVec4 anim_col(ImGuiID id, const ImVec4& tgt, float spd = 12.f);
    ImU32 col(const ImVec4& c, float a = 1.f);
    bool popup();
    void close();
    void popups();
}

}
