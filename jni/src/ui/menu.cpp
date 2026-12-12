#include <stdlib.h>
#include <math.h>
#include <cmath>
#include <ctime>
#include <cstdlib>
#include <cstdio>
#include <string>
#include <vector>

#define IMGUI_DEFINE_MATH_OPERATORS
#include "menu.hpp"
#include "bar.hpp"
#include "cfg.hpp"
#include "Icon.h"
#include "Icon1.h"
#include "theme/theme.hpp"
#include "widgets/widgets.hpp"
#include "imgui.h"
#include "imgui_internal.h"
#include "Android_draw/draw.h"
#include "protect/oxorany.h"
#include "protect/oxorany_include.h"
#include "protect/SymbolHider.hpp"

extern std::string EXP;
extern std::string g_UserKey;
extern std::string g_Seller;

extern char g_auth_key[128];
extern char g_auth_expiry[128];
extern char g_auth_seller[128];
extern bool g_UpdateRequired;
extern bool g_KeyExpired;
extern time_t g_expiry_timestamp;

bool aim_show_fov = true;

namespace ui::menu {
    using namespace style;
    using namespace widgets;

    static float ma = 0.f;
    static int tab = 0;
    static bool drag = false;
    static ImVec2 doff = ImVec2(0, 0);
    static float scr_tgt = 0.f;
    static float scr_cur = 0.f;
    static float scr_max = 0.f;
    static float ta = 1.f;

    static bool sbd = false;
    static bool sb_follow = false;
    static float sbds = 0.f;
    static bool content_drag = false;
    static float content_drag_start_y = 0.f;
    static float content_drag_start_x = 0.f;
    static int tab_press = -1;
    static bool drag_moved = false;
    static ImVec2 press_pos = ImVec2(0, 0);

    static const char* tab_icons[] = { ICON_FA_CROSSHAIRS, ICON_FA_EYE, ICON_FA_MAGIC, ICON_FA_COG };
    static constexpr int tc = sizeof(tab_icons) / sizeof(tab_icons[0]);

    static float lrp(float a, float b, float t) { return a + (b - a) * t; }
    static float safe_dt(float dt) { return ImClamp(dt, 0.004f, 0.08f); }

    static void aim_tab(float a) {
        if (checkbox(oxorany("Silent Aim"), &cfg::aim::silent, a)) {
            if (cfg::aim::silent) {
                cfg::aim::aimflick = false;
            }
        }

        if (cfg::aim::silent) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.8f, 0.0f, a));
            ImGui::Text("%s", oxorany("  [!] Use < 70% for safety"));
            ImGui::PopStyleColor();
            slider(oxorany("Headshot Rate"), &cfg::aim::silent_headshot_rate, 0.f, 100.f, a, oxorany("%.0f%%"));
        }

        checkbox(oxorany("Ignore Knocked"), &cfg::aim::ignore_knock, a);
        checkbox(oxorany("Visibility Check"), &cfg::aim::visibility_check, a);
        slider(oxorany("FOV Radius"), &cfg::aim::fov, 0.f, 360.f, a, oxorany("%.0f"));
        checkbox(oxorany("Draw FOV"), &cfg::aim::show_fov, a);
        checkbox(oxorany("Draw Aim Line"), &cfg::aim::show_aimline, a);
    }

    static void esp_tab(float a) {
        checkbox(oxorany("Enable ESP"), &cfg::esp::enable, a);
        checkbox(oxorany("Enable Box"), &cfg::esp::box, a);
        checkbox(oxorany("Draw Line"), &cfg::esp::line, a);
        checkbox(oxorany("Player Count"), &cfg::esp::count, a);
        checkbox(oxorany("Draw Skeleton"), &cfg::esp::skeleton, a);
        checkbox(oxorany("Health Bar"), &cfg::esp::health, a);
        checkbox(oxorany("Health Text"), &cfg::esp::health_text, a);
        checkbox(oxorany("Show Name"), &cfg::esp::name, a);
        checkbox(oxorany("Distance"), &cfg::esp::distance, a);
    }

    static void config_tab(float a) {
        colorpick(oxorany("Box Color"), &cfg::esp::box_color, a);
        slider(oxorany("Box Thickness"), &cfg::esp::box_thickness, 1.f, 5.f, a, oxorany("%.1f"));

        separator(a);

        colorpick(oxorany("Line Color"), &cfg::esp::line_color, a);
        slider(oxorany("Line Thickness"), &cfg::esp::line_thickness, 1.f, 5.f, a, oxorany("%.1f"));

        // oxorany() points into a temporary buffer; copy into std::string
        // immediately or the label dangles by the time it is drawn.
        std::string style_name = oxorany("BOX: NORMAL");
        switch (cfg::esp::box_style) {
            case 0: style_name = oxorany("BOX: NORMAL"); break;
            case 1: style_name = oxorany("BOX: FILLED"); break;
            case 2: style_name = oxorany("BOX: OUTLINE"); break;
            case 3: style_name = oxorany("BOX: TRANSLUCENT"); break;
            case 4: style_name = oxorany("BOX: CORNER"); break;
            case 6: style_name = oxorany("BOX: DASHED"); break;
            case 8: style_name = oxorany("BOX: ROUNDED"); break;
        }

        if (button(style_name.c_str(), a)) {
            if (cfg::esp::box_style == 0) cfg::esp::box_style = 1;
            else if (cfg::esp::box_style == 1) cfg::esp::box_style = 2;
            else if (cfg::esp::box_style == 2) cfg::esp::box_style = 3;
            else if (cfg::esp::box_style == 3) cfg::esp::box_style = 4;
            else if (cfg::esp::box_style == 4) cfg::esp::box_style = 6;
            else if (cfg::esp::box_style == 6) cfg::esp::box_style = 8;
            else cfg::esp::box_style = 0;
        }

        separator(a);
        colorpick(oxorany("Skeleton Color"), &cfg::esp::skeleton_color, a);

        separator(a);
        colorpick(oxorany("Name Color"), &cfg::esp::name_color, a);
        slider(oxorany("Name Size"), &cfg::esp::name_size, 10.f, 40.f, a, oxorany("%.1f"));

        separator(a);
        colorpick(oxorany("Health Color"), &cfg::esp::hp_text_color, a);
        slider(oxorany("Health Size"), &cfg::esp::hp_text_size, 10.f, 40.f, a, oxorany("%.1f"));

        separator(a);
        colorpick(oxorany("Distance Color"), &cfg::esp::distance_color, a);
        slider(oxorany("Distance Size"), &cfg::esp::distance_size, 10.f, 40.f, a, oxorany("%.1f"));
    }

    static void info_tab(float a) {
        float u = ui_scale();
        float col2 = 290.f * u;
        ImGui::Dummy(ImVec2(0, 10.f * u));

        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.6f, 0.6f, 0.6f, a));
        ImGui::Text("%s", oxorany("   Developer:"));
        ImGui::SameLine(col2);
        ImGui::TextColored(ImVec4(1, 1, 1, a), "%s", oxorany("ALI"));

        ImGui::Text("%s", oxorany("   Version:"));
        ImGui::SameLine(col2);
        ImGui::TextColored(ImVec4(0.0f, 0.8f, 1.0f, a), "%s", oxorany("3.0"));

        ImGui::Text("%s", oxorany("   OB VER:"));
        ImGui::SameLine(col2);
        ImGui::TextColored(ImVec4(0.0f, 0.8f, 1.0f, a), "%s", oxorany("OB55"));

        ImGui::Text("%s", oxorany("   GAME:"));
        ImGui::SameLine(col2);
        ImGui::TextColored(ImVec4(0.0f, 0.8f, 1.0f, a), "%s", oxorany("FF MAX"));

        ImGui::Text("%s", oxorany("   Key Seller:"));
        ImGui::SameLine(col2);
        ImGui::TextColored(ImVec4(1, 1, 1, a), "%s", g_auth_seller);

        ImGui::Dummy(ImVec2(0, 5.f * u));

        ImGui::Text("%s", oxorany("   License Key:"));
        ImGui::SameLine(col2);
        ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.8f, a), "%s", g_auth_key);

        ImGui::Text("%s", oxorany("   Official Owner :"));
        ImGui::SameLine(col2);
        ImGui::TextColored(ImVec4(1, 1, 1, a), "%s", oxorany("@alionera"));
        ImGui::PopStyleColor();

        separator(a);
        checkbox(oxorany("ACTIVATE MENU"), &cfg::other::activate_menu, a);
        separator(a);
        ImGui::Dummy(ImVec2(0, 16.f * u));
        button(oxorany("Exit Menu"), a, []() { Hidden::Exit(0); });
    }

    void render() {
        static const char* tabs_text[] = { "Aimbot", "Visuals", "Config", "Info" };

        ImGuiIO& io = ImGui::GetIO();
        float dt = safe_dt(io.DeltaTime);

        // Opening must feel instant; closing only needs a short fade. The old
        // single 22/s rate took ~120ms each way and made a volume double-tap
        // feel like it lagged behind the button.
        const float ma_speed = bar::g_open ? 40.f : 26.f;
        ma = lrp(ma, bar::g_open ? 1.f : 0.f, ImClamp(ma_speed * dt, 0.f, 1.f));
        if (fabsf(ma - (bar::g_open ? 1.f : 0.f)) < 0.002f) ma = bar::g_open ? 1.f : 0.f;
        bar::g_alpha = ma;

        if (ma > 0.01f) {
            ImDrawList* bg = ImGui::GetBackgroundDrawList();
            int da = (int)(35.f * ma * bar::game_alpha());
            if (da > 0) bg->AddRectFilled(ImVec2(0, 0), ImVec2(g_sw, g_sh), IM_COL32(0, 0, 0, da));
        }

        if (ma < 0.01f) {
            // Drop any half-finished gesture so nothing leaks into the next
            // open (a stale tab press could otherwise switch on the first
            // release after reopening).
            tab_press = -1;
            drag = false;
            content_drag = false;
            is_scrolling = false;
            sbd = false;
            sb_follow = false;
            return;
        }
        tick();

        // Fade the content IN only. The old code faded it out to zero first,
        // and because col() used to multiply by content_alpha as well, the
        // whole menu (sidebar/logo/border) blinked away on every tab change.
        ta = lrp(ta, 1.f, ImClamp(30.f * dt, 0.f, 1.f));
        if (ta > 0.995f) ta = 1.f;

        float ca = ma * ta;
        // `ca` already carries the fade-in. Keeping content_alpha at 1 stops
        // the widgets from applying the same fade a second time (alpha was
        // being multiplied as ta*ta during every tab switch).
        content_alpha = 1.f;

        // Match Original 940x680 / 240 sidebar / 68 tab proportions, adapted cleanly to phone screen
        float u = ui_scale();
        float mw = ImClamp(940.f * u, 460.f, g_sw * 0.90f);
        float mh = ImClamp(680.f * u, 360.f, g_sh * 0.88f);
        float sw = ImClamp(240.f * u, 140.f, mw * 0.28f);
        float th = 68.f * u;

        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ma);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 22.f * u);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));

        ImVec2 wsz(mw, mh);
        ImGui::SetNextWindowSize(wsz, ImGuiCond_Always);
        // FirstUseEver (not Once): once the user drags the menu somewhere, it
        // stays there when the menu is closed and reopened instead of snapping
        // back to the centre every time.
        ImGui::SetNextWindowPos(ImVec2((g_sw - mw) * 0.5f, (g_sh - mh) * 0.5f), ImGuiCond_FirstUseEver);

        ImGuiWindowFlags wf = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoCollapse |
                              ImGuiWindowFlags_NoMove;

        if (ImGui::Begin(oxorany("##m"), nullptr, wf)) {
            ImVec2 wp = ImGui::GetWindowPos();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImVec2 mp = io.MousePos;

            if (g_expiry_timestamp > 0 && time(NULL) > g_expiry_timestamp) {
                g_KeyExpired = true;
            }

            if (g_UpdateRequired || g_KeyExpired) {
                dl->AddRectFilled(wp, ImVec2(wp.x + wsz.x, wp.y + wsz.y), IM_COL32(20, 10, 10, (int)(250 * ma)), 14.f * u);
                dl->AddRect(wp, ImVec2(wp.x + wsz.x, wp.y + wsz.y), IM_COL32(250, 25, 65, (int)(255 * ma)), 14.f * u, 0, 3.f);

                static const std::string t_outdated = oxorany("VERSION OUTDATED");
                static const std::string t_expired  = oxorany("LICENSE EXPIRED");
                static const std::string s_outdated = oxorany("PLEASE DOWNLOAD THE LATEST UPDATE");
                static const std::string s_expired  = oxorany("CONTACT SELLER TO RENEW KEY");
                const char* title = g_UpdateRequired ? t_outdated.c_str() : t_expired.c_str();
                const char* sub = g_UpdateRequired ? s_outdated.c_str() : s_expired.c_str();

                ImGui::PushFont(fontBold);
                ImVec2 tSize = ImGui::CalcTextSize(title);
                dl->AddText(ImVec2(wp.x + (wsz.x - tSize.x) * 0.5f, wp.y + wsz.y * 0.5f - 60.f * u), IM_COL32(255, 50, 50, (int)(255 * ma)), title);
                ImGui::PopFont();

                ImGui::PushFont(fontMedium);
                ImVec2 sSize = ImGui::CalcTextSize(sub);
                dl->AddText(ImVec2(wp.x + (wsz.x - sSize.x) * 0.5f, wp.y + wsz.y * 0.5f - 10.f * u), IM_COL32(200, 200, 200, (int)(255 * ma)), sub);
                ImGui::PopFont();

                ImGui::SetCursorPos(ImVec2((wsz.x - 200.f * u) * 0.5f, wsz.y * 0.5f + 40.f * u));
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.1f, 0.1f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 0.2f, 0.2f, 1.0f));
                if (ImGui::Button(oxorany("EXIT GAME"), ImVec2(200.f * u, 48.f * u))) Hidden::Exit(0);
                ImGui::PopStyleColor(2);
                ImGui::End();
                ImGui::PopStyleColor(1);
                ImGui::PopStyleVar(4);
                return;
            }

            // Original Cyber Dark Theme + crisp 2-layer neon cyan border (zero heavy particles)
            float rnd = 22.f * u;
            dl->AddRectFilled(wp, ImVec2(wp.x + wsz.x, wp.y + wsz.y), col(clr::bg_main(), ma), rnd);
            dl->AddRect(wp, ImVec2(wp.x + wsz.x, wp.y + wsz.y), IM_COL32(0, 175, 235, (int)(160 * ma)), rnd, 0, 4.5f * u);
            dl->AddRect(wp, ImVec2(wp.x + wsz.x, wp.y + wsz.y), IM_COL32(110, 245, 255, (int)(255 * ma)), rnd, 0, 1.8f * u);

            // Sidebar background & cyan divider
            dl->AddRectFilled(wp, ImVec2(wp.x + sw, wp.y + wsz.y), col(clr::sidebar, ma), rnd, ImDrawFlags_RoundCornersLeft);
            dl->AddLine(ImVec2(wp.x + sw, wp.y + 6.f * u), ImVec2(wp.x + sw, wp.y + wsz.y - 6.f * u), col(clr::border_light, ma * 0.7f), 1.5f);
            dl->AddRectFilled(ImVec2(wp.x + 20.f * u, wp.y + 5.f * u), ImVec2(wp.x + sw - 20.f * u, wp.y + 7.f * u), col(clr::accent, ma * 0.65f), 1.f);

            // Styled Two-Tone Cyber Logo Header: "D I V Y A x A L i"
            // Static so the decrypted bytes are copied once into std::string and
            // stay valid for every frame (oxorany's own buffer is temporary).
            float logo_y = wp.y + 30.f * u;
            static const std::string logoP1 = oxorany("D I V Y A ");
            static const std::string logoX  = oxorany("x");
            static const std::string logoP2 = oxorany(" A L i");

            ImGui::PushFont(fontMedium);
            ImVec2 sz1 = ImGui::CalcTextSize(logoP1.c_str());
            ImVec2 szX = ImGui::CalcTextSize(logoX.c_str());
            ImVec2 sz2 = ImGui::CalcTextSize(logoP2.c_str());
            float totalW = sz1.x + szX.x + sz2.x;
            bool useSmall = (totalW > sw - 34.f * u);
            ImGui::PopFont();

            ImFont* logoFont = useSmall ? fontDesc : fontMedium;
            ImGui::PushFont(logoFont);
            sz1 = ImGui::CalcTextSize(logoP1.c_str());
            szX = ImGui::CalcTextSize(logoX.c_str());
            sz2 = ImGui::CalcTextSize(logoP2.c_str());
            totalW = sz1.x + szX.x + sz2.x;

            float boxL = wp.x + 14.f * u;
            float boxR = wp.x + sw - 14.f * u;
            float boxT = logo_y - 8.f * u;
            float boxB = logo_y + sz1.y + 12.f * u;

            // Clean cyber badge background + corner accent ticks
            dl->AddRectFilled(ImVec2(boxL, boxT), ImVec2(boxR, boxB), col(clr::accent, ma * 0.12f), 10.f * u);
            dl->AddRect(ImVec2(boxL, boxT), ImVec2(boxR, boxB), col(clr::border, ma * 0.55f), 10.f * u, 0, 1.2f * u);
            dl->AddLine(ImVec2(boxL + 4.f * u, boxT), ImVec2(boxL + 20.f * u, boxT), col(clr::accent_light, ma), 2.2f * u);
            dl->AddLine(ImVec2(boxR - 20.f * u, boxB), ImVec2(boxR - 4.f * u, boxB), col(clr::accent_light, ma), 2.2f * u);

            float textX = wp.x + (sw - totalW) * 0.5f;
            float textY = logo_y + 1.f * u;
            dl->AddText(ImVec2(textX, textY), col(clr::text_light, ma), logoP1.c_str());
            dl->AddText(ImVec2(textX + sz1.x, textY), col(clr::accent, ma), logoX.c_str());
            dl->AddText(ImVec2(textX + sz1.x + szX.x, textY), col(clr::accent_light, ma), logoP2.c_str());

            float underlineW = totalW * 0.78f;
            float underlineX = wp.x + (sw - underlineW) * 0.5f;
            dl->AddRectFilled(ImVec2(underlineX, boxB - 3.f * u), ImVec2(underlineX + underlineW, boxB - 1.f * u), col(clr::accent, ma * 0.85f), 2.f);
            ImGui::PopFont();

            dl->AddLine(ImVec2(wp.x + 20.f * u, boxB + 12.f * u), ImVec2(wp.x + sw - 20.f * u, boxB + 12.f * u), col(clr::border, ma));

            // Sidebar tabs (integer ImGuiID keys, zero std::string allocations)
            float tsy = boxB + 26.f * u;
            float tg = 6.f * u;
            for (int i = 0; i < tc; i++) {
                float ty = tsy + i * (th + tg);
                ImVec2 tmin(wp.x, ty);
                ImVec2 tmax(wp.x + sw, ty + th);

                bool sel = (tab == i);
                bool hov = ImGui::IsMouseHoveringRect(tmin, tmax);
                float sa = anim(ImGui::GetID("##tab_s") + i, sel ? 1.f : 0.f, 16.f);
                float ha = anim(ImGui::GetID("##tab_h") + i, (hov && !sel) ? 0.5f : 0.f, 16.f);

                if (sa > 0.01f) {
                    dl->AddRectFilled(tmin, tmax, col(clr::accent, sa * ma * 0.14f));
                    dl->AddRectFilled(ImVec2(tmin.x, tmin.y + 10.f * u), ImVec2(tmin.x + 4.f * u, tmax.y - 10.f * u), col(clr::accent_light, sa * ma));
                    dl->AddRectFilled(ImVec2(tmax.x - 2.f * u, tmin.y + 10.f * u), ImVec2(tmax.x, tmax.y - 10.f * u), col(clr::accent, sa * ma * 0.6f));
                } else if (ha > 0.01f) {
                    dl->AddRectFilled(tmin, tmax, col(clr::panel, ha * ma));
                }

                ImVec4 ttc = anim_col(ImGui::GetID("##tab_tc") + i, sel ? clr::accent_light : clr::text_dim, 14.f);
                ImVec4 itc = anim_col(ImGui::GetID("##tab_ic") + i, sel ? clr::accent : clr::text_muted, 14.f);

                ImGui::PushFont(fontMedium);
                float ny = ty + (th - fontMedium->FontSize) * 0.5f;
                dl->AddText(ImVec2(wp.x + 28.f * u, ny), col(itc, ma), tab_icons[i]);
                ImVec2 isz = ImGui::CalcTextSize(tab_icons[i]);
                dl->AddText(ImVec2(wp.x + 28.f * u + isz.x + 16.f * u, ny), col(ttc, ma), tabs_text[i]);
                ImGui::PopFont();

                // Switch on RELEASE, and only if the finger did not drag the
                // window in between. Pressing a tab and swiping used to switch
                // tabs mid-swipe, which is what made the menu look like it
                // closed and reopened while moving it around.
                if (hov && ImGui::IsMouseClicked(0) && ma > 0.2f) {
                    tab_press = i;
                    close();
                }
                if (tab_press == i && ImGui::IsMouseReleased(0)) {
                    if (hov && !drag_moved && !popup() && tab != i) {
                        tab = i;
                        scr_tgt = 0.f;
                        scr_cur = 0.f;
                        ta = 0.f;
                    }
                    tab_press = -1;
                }
            }

            // Content Header
            float csx = wp.x + sw;
            float cp = 30.f * u;
            float scr_w = 10.f * u;
            float scr_pad = 18.f * u;
            content_w = wsz.x - sw - cp * 2.f - scr_w - scr_pad;
            float cw = content_w;

            ImGui::PushFont(fontMedium);
            ImVec2 header_icn_sz = ImGui::CalcTextSize(tab_icons[tab]);
            dl->AddText(ImVec2(csx + cp, wp.y + cp), col(clr::accent, ma), tab_icons[tab]);
            char headerTitle[32];
            snprintf(headerTitle, sizeof(headerTitle), "%s", tabs_text[tab]);
            for (int i = 0; headerTitle[i]; i++) {
                if (headerTitle[i] >= 'a' && headerTitle[i] <= 'z') headerTitle[i] -= 32;
            }
            dl->AddText(ImVec2(csx + cp + header_icn_sz.x + 14.f * u, wp.y + cp), col(clr::accent_light, ma), headerTitle);
            ImGui::PopFont();

            float div_y = wp.y + cp + header_icn_sz.y + 18.f * u;
            dl->AddLine(ImVec2(csx + cp, div_y), ImVec2(wp.x + wsz.x - cp, div_y), col(clr::border_light, ma), 1.5f);
            float mid_x = csx + cp + (wp.x + wsz.x - cp - csx - cp) * 0.5f;
            dl->AddRectFilled(ImVec2(mid_x - 20.f * u, div_y - 2.f * u), ImVec2(mid_x + 20.f * u, div_y + 2.f * u), col(clr::accent, ma * 0.6f), 4.f);

            float csy = div_y + 22.f * u;
            float ch = wsz.y - (csy - wp.y) - 25.f * u;

            ImVec2 cpos(csx + cp, csy);
            ImVec2 cmax(cpos.x + cw, cpos.y + ch);

            bool chov = ImGui::IsMouseHoveringRect(cpos, cmax);
            if (!popup()) {
                if (chov && ImGui::IsMouseClicked(0)) {
                    content_drag = true;
                    content_drag_start_y = mp.y;
                    content_drag_start_x = mp.x;
                    is_scrolling = false;
                }
                if (content_drag && ImGui::IsMouseDown(0)) {
                    if (slider_dragging()) {
                        // The slider owns this gesture: do not scroll the list
                        // underneath it (that used to fight the drag).
                        content_drag = false;
                        is_scrolling = false;
                    } else {
                        const float dy = mp.y - content_drag_start_y;
                        const float dx = mp.x - content_drag_start_x;
                        // Require a mostly-vertical move past a real dead zone.
                        // 8px used to turn a slightly shaky tap into a scroll
                        // and swallow the button press.
                        if (!is_scrolling && fabsf(dy) > 14.f * u &&
                            fabsf(dy) > fabsf(dx) * 1.2f) {
                            is_scrolling = true;
                            content_drag_start_y = mp.y; // drop the dead-zone jump
                        }
                        if (is_scrolling) {
                            scr_tgt -= io.MouseDelta.y;
                        }
                    }
                } else if (!ImGui::IsMouseDown(0) && !ImGui::IsMouseReleased(0)) {
                    content_drag = false;
                    is_scrolling = false;
                }
                if (chov && io.MouseWheel != 0.f) {
                    scr_tgt -= io.MouseWheel * 70.f * u;
                }
            } else {
                content_drag = false;
                is_scrolling = false;
            }

            ImGui::SetCursorScreenPos(cpos);
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ca);
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
            ImGui::PushClipRect(cpos, cmax, true);

            // Apply the scroll BEFORE BeginChild so ImGui lays the content out
            // with the new offset in THIS frame. SetScrollY() only stores a
            // ScrollTarget that Begin() consumes on the next frame, which made
            // every drag step land one frame late and feel rubber-banded.
            scr_tgt = ImClamp(scr_tgt, 0.f, ImMax(scr_max, 0.f));
            if (is_scrolling || sb_follow) {
                // While a finger is on the list, follow it 1:1. The old
                // always-lerp made the content trail the finger and read
                // as input lag.
                scr_cur = scr_tgt;
            } else {
                scr_cur = lrp(scr_cur, scr_tgt, ImClamp(20.f * dt, 0.f, 1.f));
                if (fabsf(scr_cur - scr_tgt) < 0.5f) scr_cur = scr_tgt;
            }
            ImGui::SetNextWindowScroll(ImVec2(0.f, scr_cur));

            if (ImGui::BeginChild(oxorany("##c"), ImVec2(cw, ch), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
                switch (tab) {
                    case 0: aim_tab(ca); break;
                    case 1: esp_tab(ca); break;
                    case 2: config_tab(ca); break;
                    case 3: info_tab(ca); break;
                }
            }
            float sm = ImGui::GetScrollMaxY();
            ImGui::EndChild();
            scr_max = sm;
            // Content may shrink (tab switch): keep both values in range.
            if (scr_tgt > sm) scr_tgt = sm;
            if (scr_cur > sm) scr_cur = sm;
            if (!ImGui::IsMouseDown(0)) {
                content_drag = false;
                is_scrolling = false;
            }
            ImGui::PopClipRect();
            ImGui::PopStyleColor(1);
            ImGui::PopStyleVar(2);

            // Scrollbar
            float sbx = cmax.x + scr_pad;
            float sby = cpos.y;
            float sbh = ch;
            if (sm > 1.f) {
                dl->AddRectFilled(ImVec2(sbx, sby), ImVec2(sbx + scr_w, sby + sbh), col(clr::panel, ma), scr_w * 0.5f);
                float sr = ch / (ch + sm);
                float gh = ImMax(sbh * sr, 45.f * u);
                float sn = scr_tgt / sm;
                float gy = sby + (sbh - gh) * sn;
                dl->AddRectFilled(ImVec2(sbx, gy), ImVec2(sbx + scr_w, gy + gh), col(clr::accent, ma), scr_w * 0.5f);

                ImRect sbr(ImVec2(sbx - 20.f * u, sby), ImVec2(sbx + scr_w + 20.f * u, sby + sbh));
                if (ImGui::IsMouseHoveringRect(sbr.Min, sbr.Max) && ImGui::IsMouseClicked(0) && !popup()) {
                    sbd = true;
                    sbds = mp.y - gy;
                }
                if (!ImGui::IsMouseDown(0)) sbd = false;
                if (sbd && sm > 0.f) {
                    float ngy = mp.y - sbds;
                    float nn = (ngy - sby) / ImMax(sbh - gh, 1.f);
                    scr_tgt = ImClamp(nn, 0.f, 1.f) * sm;
                }
                sb_follow = sbd;
            } else {
                sbd = false;
                sb_follow = false;
            }

            // Drag window from non-content area (sidebar or header)
            bool inm = (mp.x >= wp.x && mp.x <= wp.x + wsz.x && mp.y >= wp.y && mp.y <= wp.y + wsz.y);
            bool inca = (mp.x >= cpos.x && mp.x <= cmax.x && mp.y >= cpos.y && mp.y <= cmax.y);
            if (inm && !popup() && ImGui::IsMouseClicked(0)) {
                drag_moved = false;
                press_pos = mp;
                if (!inca && !sbd) {
                    drag = true;
                    doff = ImVec2(mp.x - wp.x, mp.y - wp.y);
                }
            }
            if (drag) {
                if (ImGui::IsMouseDown(0)) {
                    ImVec2 np(mp.x - doff.x, mp.y - doff.y);
                    np.x = ImClamp(np.x, 0.f, ImMax(0.f, g_sw - wsz.x));
                    np.y = ImClamp(np.y, 0.f, ImMax(0.f, g_sh - wsz.y));
                    if (fabsf(mp.x - press_pos.x) > 8.f * u ||
                        fabsf(mp.y - press_pos.y) > 8.f * u) {
                        drag_moved = true;
                    }
                    ImGui::SetWindowPos(oxorany("##m"), np);
                } else {
                    drag = false;
                }
            }
            if (popup()) drag = false;
        }
        ImGui::End();
        ImGui::PopStyleColor(1);
        ImGui::PopStyleVar(4);

        popups();
    }

    void render_speed_overlay() {
        if (!cfg::mods::show_speed_overlay) return;
        float u = ui_scale();
        ImGui::SetNextWindowBgAlpha(0.95f);
        ImVec4 bgColor = cfg::mods::speed_hack ? ImVec4(0.85f, 0.1f, 0.1f, 0.95f) : ImVec4(0.20f, 0.50f, 0.90f, 0.95f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, bgColor);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 12.f * u);
        if (ImGui::Begin(oxorany("##speed_overlay"), nullptr,
                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize |
                ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav)) {
            ImGui::PushFont(fontBold);
            ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(oxorany("SPEED")).x) * 0.5f);
            ImGui::TextColored(ImVec4(1, 1, 1, 1), "%s", oxorany("SPEED"));
            ImGui::PopFont();
            ImGui::Dummy(ImVec2(0, 6.f * u));
            ImGui::TextColored(ImVec4(1, 1, 1, 1), "%.1fx", cfg::mods::speed_hack ? cfg::mods::speed_multiplier : 1.0f);
            if (ImGui::InvisibleButton(oxorany("##speed_toggle"), ImVec2(136.f * u, 68.f * u))) {
                cfg::mods::speed_hack = !cfg::mods::speed_hack;
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(1);
        ImGui::PopStyleColor(1);
    }
}
