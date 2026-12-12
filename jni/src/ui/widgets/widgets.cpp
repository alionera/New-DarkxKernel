#define IMGUI_DEFINE_MATH_OPERATORS
#include "widgets.hpp"
#include "Android_draw/draw.h"
#include <cmath>
#include <algorithm>
#include <cstdio>

namespace ui {

namespace style {
    static float dt = 0.016f;
    static bool clicked = false;

    static float lerp(float a, float b, float t) { return a + (b - a) * t; }
    static ImVec4 lerp_col(const ImVec4& a, const ImVec4& b, float t) {
        return ImVec4(lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t), lerp(a.w, b.w, t));
    }

    void tick() {
        clicked = false;
        static float lt = 0.f;
        float ct = (float)ImGui::GetTime();
        if (lt > 0.f) {
            dt = ImClamp(ct - lt, 0.001f, 0.1f);
        }
        lt = ct;
    }

    float anim(ImGuiID id, float tgt, float spd) {
        auto it = anims.find(id);
        if (it == anims.end()) {
            anims[id] = tgt;
            return tgt;
        }
        float t = ImClamp(spd * dt, 0.f, 1.f);
        it->second = lerp(it->second, tgt, t * (1.5f - t * 0.5f));
        if (fabsf(it->second - tgt) < 0.001f) it->second = tgt;
        return it->second;
    }

    ImVec4 anim_col(ImGuiID id, const ImVec4& tgt, float spd) {
        auto it = anim_colors.find(id);
        if (it == anim_colors.end()) {
            anim_colors[id] = tgt;
            return tgt;
        }
        float t = ImClamp(spd * dt, 0.f, 1.f);
        it->second = lerp_col(it->second, tgt, t);
        return it->second;
    }

    ImU32 col(const ImVec4& c, float a) {
        // NOTE: content_alpha is deliberately NOT applied here. It used to be,
        // which meant a tab switch (ta -> 0) faded the sidebar, logo, borders
        // and background too: the whole menu looked like it closed and came
        // back. Only the content widgets fade, and they apply content_alpha
        // themselves.
        return IM_COL32(
            (int)(c.x * 255.f),
            (int)(c.y * 255.f),
            (int)(c.z * 255.f),
            (int)(c.w * 255.f * ImClamp(a, 0.f, 1.f))
        );
    }

    bool popup() { return popup_open || active_popup_id != 0; }
    void close() { active_popup_id = 0; popup_open = false; }

    void popups() {
        if (active_popup_id == 0) return;
        float pa = anim(active_popup_id + 1001, 1.f, 18.f);
        if (pa < 0.01f) { active_popup_id = 0; popup_open = false; return; }
        if (pa > 0.15f && ImGui::IsMouseClicked(0) && !clicked) {
            active_popup_id = 0;
            popup_open = false;
        }
    }
}

namespace widgets {
    using namespace style;

    static ImGuiID g_pressed_row_id = 0;
    static ImGuiID g_active_slider_id = 0;

    // Lets the menu know a slider owns the current touch gesture, so a vertical
    // drag on a slider must not scroll the list underneath it at the same time.
    bool slider_dragging() { return g_active_slider_id != 0; }

    // ==================== CYBER TOGGLE CHECKBOX (Original Size & Proportions) ====================
    bool checkbox(const char* name, bool* v, float a) {
        if (a < 0.01f) return false;
        ImGuiWindow* w = ImGui::GetCurrentWindow();
        if (w->SkipItems) return false;

        float u = ui_scale();
        ImGuiID id = w->GetID(name);
        float ww = content_w > 0 ? content_w : ImGui::GetContentRegionAvail().x;
        float h = 92.f * u;
        float pad = 26.f * u;

        ImVec2 pos = w->DC.CursorPos;
        ImRect r(pos, ImVec2(pos.x + ww, pos.y + h));
        ImGui::ItemSize(r);
        if (!ImGui::ItemAdd(r, id)) return false;

        bool hov = ImGui::IsMouseHoveringRect(r.Min, r.Max) && !popup();
        if (hov && ImGui::IsMouseClicked(0) && !clicked && !is_scrolling) {
            g_pressed_row_id = id;
        }

        bool toggled = false;
        if (g_pressed_row_id == id && ImGui::IsMouseReleased(0)) {
            if (!is_scrolling && !popup() && !clicked && hov) {
                *v = !*v;
                toggled = true;
                clicked = true;
            }
            g_pressed_row_id = 0;
        } else if (!ImGui::IsMouseDown(0) && g_pressed_row_id == id) {
            g_pressed_row_id = 0;
        }

        float ha = anim(id + 1, hov ? 1.f : 0.f, 10.f);
        float va = anim(id + 2, *v ? 1.f : 0.f, 16.f);

        ImDrawList* dl = w->DrawList;
        if (ha > 0.01f) {
            dl->AddRectFilled(r.Min, r.Max, col(clr::widget, a * ha * 0.45f), 18.f * u);
        }

        // Toggle pill (Original 48x24 * 2.4 = 115x58 scaled)
        float sw_w = 114.f * u;
        float sw_h = 56.f * u;
        float sw_x = r.Max.x - sw_w - pad;
        float sw_y = r.GetCenter().y - sw_h * 0.5f;
        ImVec2 sw_min(sw_x, sw_y);
        ImVec2 sw_max(sw_x + sw_w, sw_y + sw_h);

        ImU32 bg_col_off = IM_COL32(40, 60, 80, (int)(210.f * a * content_alpha));
        ImU32 bg_col_on  = IM_COL32(0, 185, 255, (int)(255.f * a * content_alpha));
        ImU32 bg_col = va > 0.5f ? bg_col_on : bg_col_off;
        dl->AddRectFilled(sw_min, sw_max, bg_col, sw_h * 0.5f);
        if (va > 0.01f) {
            dl->AddRect(sw_min, sw_max, IM_COL32(150, 250, 255, (int)(220.f * va * a * content_alpha)), sw_h * 0.5f, 0, 3.5f * u);
        } else {
            dl->AddRect(sw_min, sw_max, IM_COL32(80, 110, 140, (int)(160.f * a * content_alpha)), sw_h * 0.5f, 0, 2.5f * u);
        }

        float t_r = (sw_h * 0.5f) - 7.5f * u;
        float t_x = sw_min.x + (sw_h * 0.5f) + va * (sw_w - sw_h);
        ImVec2 thumb_c(t_x, sw_min.y + sw_h * 0.5f);
        dl->AddCircleFilled(thumb_c, t_r, col(clr::text_light, a), 16);
        if (va > 0.3f) {
            dl->AddCircleFilled(thumb_c, t_r * 0.4f, IM_COL32(0, 220, 255, (int)(200.f * va * a * content_alpha)), 12);
        }

        ImGui::PushFont(fontMedium);
        float ty = r.GetCenter().y - fontMedium->FontSize * 0.5f;
        ImVec4 tc = anim_col(id + 3, *v ? ImVec4(0.90f, 0.98f, 1.00f, 1.0f) : clr::text_dim, 14.f);
        dl->AddText(ImVec2(r.Min.x + pad, ty), col(tc, a), name);
        ImGui::PopFont();

        return toggled;
    }

    // ==================== CYBER BLUE SLIDER (Original Size & Proportions) ====================
    bool slider(const char* name, float* v, float mn, float mx, float a, const char* fmt) {
        if (a < 0.01f) return false;
        ImGuiWindow* w = ImGui::GetCurrentWindow();
        if (w->SkipItems) return false;

        float u = ui_scale();
        ImGuiID id = w->GetID(name);
        float ww = content_w > 0 ? content_w : ImGui::GetContentRegionAvail().x;
        float h = 132.f * u;
        float pad = 26.f * u;

        ImVec2 pos = w->DC.CursorPos;
        ImRect r(pos, ImVec2(pos.x + ww, pos.y + h));
        ImGui::ItemSize(r);
        if (!ImGui::ItemAdd(r, id)) return false;

        float bh = 14.f * u;
        float by = r.Max.y - pad - bh - 6.f * u;
        ImRect bar(ImVec2(r.Min.x + pad, by), ImVec2(r.Max.x - pad, by + bh));
        ImRect bar_hit(ImVec2(bar.Min.x - 16.f * u, r.Min.y + 46.f * u), ImVec2(bar.Max.x + 16.f * u, r.Max.y));

        bool hov_bar = ImGui::IsMouseHoveringRect(bar_hit.Min, bar_hit.Max) && !popup();
        bool hov = ImGui::IsMouseHoveringRect(r.Min, r.Max) && !popup();

        if (hov_bar && ImGui::IsMouseClicked(0) && !clicked && !is_scrolling) {
            g_active_slider_id = id;
            clicked = true;
        }

        bool changed = false;
        if (g_active_slider_id == id) {
            if (ImGui::IsMouseDown(0) && !popup()) {
                float mx_pos = ImGui::GetIO().MousePos.x;
                float nn = ImClamp((mx_pos - bar.Min.x) / ImMax(bar.GetWidth(), 1.f), 0.f, 1.f);
                *v = mn + nn * (mx - mn);
                clicked = true;
                changed = true;
            } else {
                g_active_slider_id = 0;
            }
        }

        float norm = ImClamp((*v - mn) / ImMax(mx - mn, 0.001f), 0.f, 1.f);
        float na = anim(id + 10, norm, 30.f);
        ImDrawList* dl = w->DrawList;

        dl->AddRectFilled(r.Min, r.Max, col(clr::panel, a), 18.f * u);
        if (hov || g_active_slider_id == id) {
            dl->AddRect(r.Min, r.Max, col(clr::accent, a * 0.45f), 18.f * u, 0, 2.5f * u);
        }

        ImGui::PushFont(fontMedium);
        float ty = r.Min.y + 22.f * u;
        dl->AddText(ImVec2(r.Min.x + pad, ty), col(clr::text, a), name);

        char buf[32];
        snprintf(buf, sizeof(buf), fmt ? fmt : "%.1f", *v);
        ImVec2 vsz = ImGui::CalcTextSize(buf);
        dl->AddText(ImVec2(r.Max.x - pad - vsz.x, ty), col(clr::accent_light, a), buf);
        ImGui::PopFont();

        dl->AddRectFilled(bar.Min, bar.Max, col(clr::widget, a), bh * 0.5f);
        float fw = bar.GetWidth() * na;
        if (fw > 1.f) {
            dl->AddRectFilled(bar.Min, ImVec2(bar.Min.x + fw, bar.Max.y), col(clr::accent, a), bh * 0.5f);
        }

        float gx = bar.Min.x + fw;
        ImVec2 thumb_pos(gx, bar.GetCenter().y);
        float thumb_r = 20.f * u;
        dl->AddCircleFilled(thumb_pos, thumb_r, col(clr::accent, a), 16);
        dl->AddCircleFilled(thumb_pos, 7.f * u, col(clr::text_light, a), 12);
        dl->AddCircle(thumb_pos, thumb_r, col(clr::text_light, a * 0.6f), 16, 2.5f * u);

        return changed;
    }

    static ImVec2 g_cmb_pos;
    static float g_cmb_w = 0.f;
    static int* g_cmb_ptr = nullptr;

    // ==================== COMBO BOX ====================
    bool combo(const char* name, int* v, const std::vector<const char*>& items, float a) {
        if (a < 0.01f || items.empty()) return false;
        ImGuiWindow* w = ImGui::GetCurrentWindow();
        if (w->SkipItems) return false;

        float u = ui_scale();
        ImGuiID id = w->GetID(name);
        float ww = content_w > 0 ? content_w : ImGui::GetContentRegionAvail().x;
        float h = 132.f * u;
        float pad = 26.f * u;

        ImVec2 pos = w->DC.CursorPos;
        ImRect r(pos, ImVec2(pos.x + ww, pos.y + h));
        float bh = 62.f * u;
        ImRect btn(ImVec2(r.Min.x + pad, r.Max.y - pad - bh), ImVec2(r.Max.x - pad, r.Max.y - pad));

        ImGui::ItemSize(r);
        if (!ImGui::ItemAdd(r, id)) return false;

        bool hov = ImGui::IsMouseHoveringRect(btn.Min, btn.Max);
        bool open = (active_popup_id == id);
        bool other = (active_popup_id != 0 && active_popup_id != id);
        bool press = hov && ImGui::IsMouseClicked(0) && !other && !clicked && !is_scrolling;

        if (press) {
            if (open) {
                active_popup_id = 0;
                popup_open = false;
            } else {
                active_popup_id = id;
                popup_open = true;
                g_cmb_pos = ImVec2(btn.Min.x, btn.Max.y + 8.f * u);
                g_cmb_w = btn.GetWidth();
                g_cmb_ptr = v;
            }
            clicked = true;
        }

        float oa = anim(id + 200, open ? 1.f : 0.f, 16.f);
        ImDrawList* dl = w->DrawList;

        dl->AddRectFilled(r.Min, r.Max, col(clr::panel, a), 18.f * u);
        dl->AddRect(r.Min, r.Max, col(clr::border, a * 0.55f), 18.f * u);

        ImGui::PushFont(fontMedium);
        dl->AddText(ImVec2(r.Min.x + pad, r.Min.y + 18.f * u), col(clr::text, a), name);
        ImGui::PopFont();

        dl->AddRectFilled(btn.Min, btn.Max, col(clr::widget, a), 12.f * u);
        dl->AddRect(btn.Min, btn.Max, col(open ? clr::accent : clr::border, a), 12.f * u);

        ImGui::PushFont(fontMedium);
        int idx = ImClamp(*v, 0, (int)items.size() - 1);
        float py = btn.GetCenter().y - fontMedium->FontSize * 0.5f;
        dl->AddText(ImVec2(btn.Min.x + 18.f * u, py), col(clr::text, a), items[idx]);
        ImGui::PopFont();

        float ax = btn.Max.x - 28.f * u;
        float ay = btn.GetCenter().y;
        float asz = 10.f * u;
        if (open) {
            dl->AddTriangleFilled(ImVec2(ax - asz, ay + asz * 0.5f), ImVec2(ax + asz, ay + asz * 0.5f), ImVec2(ax, ay - asz * 0.6f), col(clr::accent, a));
        } else {
            dl->AddTriangleFilled(ImVec2(ax - asz, ay - asz * 0.5f), ImVec2(ax + asz, ay - asz * 0.5f), ImVec2(ax, ay + asz * 0.6f), col(clr::accent, a));
        }

        if (oa > 0.01f && g_cmb_ptr == v) {
            ImDrawList* fg = ImGui::GetForegroundDrawList();
            float ih = 68.f * u;
            float ph = items.size() * ih;
            float visible_h = ph * oa;

            ImVec2 pmin = g_cmb_pos;
            if (pmin.y + ph > g_sh - 12.f) pmin.y = ImMax(12.f, btn.Min.y - ph - 8.f * u);
            pmin.x = ImClamp(pmin.x, 12.f, ImMax(12.f, g_sw - g_cmb_w - 12.f));
            ImVec2 pmax(pmin.x + g_cmb_w, pmin.y + ph);

            fg->PushClipRect(pmin, ImVec2(pmax.x, pmin.y + visible_h), true);
            fg->AddRectFilled(pmin, pmax, col(clr::bg, oa), 14.f * u);
            fg->AddRect(pmin, pmax, col(clr::accent, oa * 0.7f), 14.f * u, 0, 2.f * u);

            float iy = pmin.y;
            for (int i = 0; i < (int)items.size(); i++) {
                ImRect ir(ImVec2(pmin.x, iy), ImVec2(pmax.x, iy + ih));
                bool ihov = ImGui::IsMouseHoveringRect(ir.Min, ir.Max, false) && oa > 0.7f;
                bool isel = (i == *v);

                if (ihov) fg->AddRectFilled(ir.Min, ir.Max, col(clr::widget, oa));
                if (isel) {
                    fg->AddRectFilled(ir.Min, ImVec2(ir.Min.x + 7.f * u, ir.Max.y), col(clr::accent, oa));
                    fg->AddRectFilled(ir.Min, ir.Max, col(clr::accent, oa * 0.16f));
                }

                ImGui::PushFont(fontMedium);
                float tty = ir.GetCenter().y - fontMedium->FontSize * 0.5f;
                fg->AddText(ImVec2(ir.Min.x + 20.f * u, tty), col(isel ? clr::accent_light : clr::text, oa), items[i]);
                ImGui::PopFont();

                if (ihov && ImGui::IsMouseClicked(0) && !clicked && open && oa > 0.7f) {
                    *v = i;
                    active_popup_id = 0;
                    popup_open = false;
                    clicked = true;
                }
                iy += ih;
            }
            fg->PopClipRect();
        }
        return false;
    }

    static ImVec4* g_cp_ptr = nullptr;
    static std::unordered_map<ImGuiID, ImVec4> g_hsv_cache;
    static ImGuiID g_picker_drag_id = 0;
    static int g_picker_part = 0;

    // ==================== COLOR PICKER ====================
    void colorpick(const char* name, ImVec4* v, float a) {
        if (a < 0.01f) return;
        ImGuiWindow* w = ImGui::GetCurrentWindow();
        if (w->SkipItems) return;

        float u = ui_scale();
        ImGuiID id = w->GetID(name);
        float ww = content_w > 0 ? content_w : ImGui::GetContentRegionAvail().x;
        float h = 86.f * u;
        float pad = 26.f * u;

        ImVec2 pos = w->DC.CursorPos;
        ImRect r(pos, ImVec2(pos.x + ww, pos.y + h));
        ImGui::ItemSize(r);
        if (!ImGui::ItemAdd(r, id)) return;

        bool hov = ImGui::IsMouseHoveringRect(r.Min, r.Max);
        bool open = (active_popup_id == id);
        bool other = (active_popup_id != 0 && active_popup_id != id);

        if (hov && ImGui::IsMouseClicked(0) && !other && !clicked && !is_scrolling) {
            g_pressed_row_id = id;
        }
        if (g_pressed_row_id == id && ImGui::IsMouseReleased(0)) {
            if (!is_scrolling && !other && !clicked && hov) {
                if (open) {
                    active_popup_id = 0;
                    popup_open = false;
                } else {
                    active_popup_id = id;
                    popup_open = true;
                    g_cp_ptr = v;
                    float hh, ss, vv;
                    ImGui::ColorConvertRGBtoHSV(v->x, v->y, v->z, hh, ss, vv);
                    g_hsv_cache[id] = ImVec4(hh, ss, vv, 1.f);
                }
                clicked = true;
            }
            g_pressed_row_id = 0;
        }

        float oa = anim(id + 300, open ? 1.f : 0.f, 18.f);
        ImDrawList* dl = w->DrawList;

        if ((hov || open) && !other) {
            dl->AddRectFilled(r.Min, r.Max, col(clr::widget, a * 0.4f), 16.f * u);
        }

        ImGui::PushFont(fontMedium);
        float ty = r.GetCenter().y - fontMedium->FontSize * 0.5f;
        dl->AddText(ImVec2(r.Min.x + pad, ty), col(clr::text, a), name);
        ImGui::PopFont();

        float bw = 76.f * u;
        float bh = 38.f * u;
        float bx = r.Max.x - bw - pad;
        float by = r.GetCenter().y - bh * 0.5f;

        dl->AddRectFilled(
            ImVec2(bx + 2, by + 2), ImVec2(bx + bw - 2, by + bh - 2),
            IM_COL32((int)(v->x * 255.f), (int)(v->y * 255.f), (int)(v->z * 255.f), (int)(255.f * a * content_alpha)),
            10.f * u
        );
        dl->AddRect(ImVec2(bx, by), ImVec2(bx + bw, by + bh), col(open ? clr::accent_light : clr::border_light, a), 10.f * u, 0, 2.5f * u);

        if (oa > 0.01f && g_cp_ptr == v) {
            ImDrawList* fg = ImGui::GetForegroundDrawList();

            if (g_hsv_cache.find(id) == g_hsv_cache.end()) {
                float hh, ss, vv;
                ImGui::ColorConvertRGBtoHSV(v->x, v->y, v->z, hh, ss, vv);
                g_hsv_cache[id] = ImVec4(hh, ss, vv, 1.f);
            }
            ImVec4& hsv = g_hsv_cache[id];

            float sv_sz = 250.f * u;
            float hue_w = 42.f * u;
            float p = 18.f * u;
            float gap = 16.f * u;
            float pw = p + sv_sz + gap + hue_w + p;
            float ph = p + sv_sz + p;

            ImVec2 pmin(r.Max.x - pw, r.Max.y + 8.f * u);
            if (pmin.y + ph > g_sh - 12.f) pmin.y = r.Min.y - ph - 8.f * u;
            pmin.x = ImClamp(pmin.x, 12.f, ImMax(12.f, g_sw - pw - 12.f));
            pmin.y = ImClamp(pmin.y, 12.f, ImMax(12.f, g_sh - ph - 12.f));
            ImVec2 pmax(pmin.x + pw, pmin.y + ph);

            fg->AddRectFilled(pmin, pmax, col(clr::bg, oa), 16.f * u);
            fg->AddRect(pmin, pmax, col(clr::accent, oa * 0.75f), 16.f * u, 0, 2.f * u);

            if (oa > 0.1f) {
                ImVec2 sv_min(pmin.x + p, pmin.y + p);
                ImVec2 sv_max(sv_min.x + sv_sz, sv_min.y + sv_sz);
                ImVec2 hue_min(sv_max.x + gap, sv_min.y);
                ImVec2 hue_max(hue_min.x + hue_w, sv_max.y);

                ImVec4 hc;
                ImGui::ColorConvertHSVtoRGB(hsv.x, 1.f, 1.f, hc.x, hc.y, hc.z);
                ImU32 hu32 = IM_COL32((int)(hc.x * 255), (int)(hc.y * 255), (int)(hc.z * 255), (int)(255 * oa));

                fg->AddRectFilledMultiColor(sv_min, sv_max, IM_COL32(255, 255, 255, (int)(255 * oa)), hu32, hu32, IM_COL32(255, 255, 255, (int)(255 * oa)));
                fg->AddRectFilledMultiColor(sv_min, sv_max, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, (int)(255 * oa)), IM_COL32(0, 0, 0, (int)(255 * oa)));
                fg->AddRect(sv_min, sv_max, col(clr::border_dark, oa), 0, 0, 1.5f);

                float seg = (hue_max.y - hue_min.y) / 6.f;
                for (int i = 0; i < 6; i++) {
                    ImVec4 c1, c2;
                    ImGui::ColorConvertHSVtoRGB(i / 6.f, 1.f, 1.f, c1.x, c1.y, c1.z);
                    ImGui::ColorConvertHSVtoRGB((i + 1) / 6.f, 1.f, 1.f, c2.x, c2.y, c2.z);
                    fg->AddRectFilledMultiColor(
                        ImVec2(hue_min.x, hue_min.y + seg * i),
                        ImVec2(hue_max.x, hue_min.y + seg * (i + 1)),
                        IM_COL32((int)(c1.x * 255), (int)(c1.y * 255), (int)(c1.z * 255), (int)(255 * oa)),
                        IM_COL32((int)(c1.x * 255), (int)(c1.y * 255), (int)(c1.z * 255), (int)(255 * oa)),
                        IM_COL32((int)(c2.x * 255), (int)(c2.y * 255), (int)(c2.z * 255), (int)(255 * oa)),
                        IM_COL32((int)(c2.x * 255), (int)(c2.y * 255), (int)(c2.z * 255), (int)(255 * oa))
                    );
                }
                fg->AddRect(hue_min, hue_max, col(clr::border_dark, oa), 0, 0, 1.5f);

                ImGuiIO& io = ImGui::GetIO();
                ImVec2 mp = io.MousePos;

                if (io.MouseDown[0]) {
                    if (mp.x >= pmin.x && mp.x <= pmax.x && mp.y >= pmin.y && mp.y <= pmax.y) {
                        clicked = true;
                    }
                    if (g_picker_drag_id == 0) {
                        if (mp.x >= sv_min.x && mp.x <= sv_max.x && mp.y >= sv_min.y && mp.y <= sv_max.y) {
                            g_picker_drag_id = id;
                            g_picker_part = 1;
                        } else if (mp.x >= hue_min.x - 8.f && mp.x <= hue_max.x + 8.f && mp.y >= hue_min.y && mp.y <= hue_max.y) {
                            g_picker_drag_id = id;
                            g_picker_part = 2;
                        }
                    }
                    if (g_picker_drag_id == id && g_picker_part == 1) {
                        hsv.y = ImClamp((mp.x - sv_min.x) / (sv_max.x - sv_min.x), 0.f, 1.f);
                        hsv.z = 1.f - ImClamp((mp.y - sv_min.y) / (sv_max.y - sv_min.y), 0.f, 1.f);
                        ImGui::ColorConvertHSVtoRGB(hsv.x, hsv.y, hsv.z, v->x, v->y, v->z);
                        clicked = true;
                    } else if (g_picker_drag_id == id && g_picker_part == 2) {
                        hsv.x = ImClamp((mp.y - hue_min.y) / (hue_max.y - hue_min.y), 0.f, 1.f);
                        ImGui::ColorConvertHSVtoRGB(hsv.x, hsv.y, hsv.z, v->x, v->y, v->z);
                        clicked = true;
                    }
                } else {
                    g_picker_drag_id = 0;
                    g_picker_part = 0;
                }

                float cx = sv_min.x + hsv.y * (sv_max.x - sv_min.x);
                float cy = sv_min.y + (1.f - hsv.z) * (sv_max.y - sv_min.y);
                fg->AddCircleFilled(ImVec2(cx, cy), 9.f * u, IM_COL32(255, 255, 255, (int)(255 * oa)), 12);
                fg->AddCircle(ImVec2(cx, cy), 9.f * u, IM_COL32(0, 0, 0, (int)(255 * oa)), 12, 2.f);

                float hy = hue_min.y + hsv.x * (hue_max.y - hue_min.y);
                fg->AddRectFilled(ImVec2(hue_min.x - 4.f, hy - 4.f * u), ImVec2(hue_max.x + 4.f, hy + 4.f * u), IM_COL32(255, 255, 255, (int)(255 * oa)), 2.f);
            }
        }
    }

    void separator(float a) {
        if (a < 0.01f) return;
        float u = ui_scale();
        ImGuiWindow* w = ImGui::GetCurrentWindow();
        ImVec2 pos = w->DC.CursorPos;
        float ww = content_w > 0 ? content_w : ImGui::GetContentRegionAvail().x;
        float y = pos.y + 10.f * u;
        ImDrawList* dl = w->DrawList;
        dl->AddRectFilledMultiColor(
            ImVec2(pos.x, y), ImVec2(pos.x + ww * 0.5f, y + 2.f),
            col(clr::border, 0.f), col(clr::border, a * 0.6f),
            col(clr::border, a * 0.6f), col(clr::border, 0.f)
        );
        dl->AddRectFilledMultiColor(
            ImVec2(pos.x + ww * 0.5f, y), ImVec2(pos.x + ww, y + 2.f),
            col(clr::border, a * 0.6f), col(clr::border, 0.f),
            col(clr::border, 0.f), col(clr::border, a * 0.6f)
        );
        ImGui::Dummy(ImVec2(0, 22.f * u));
    }

    bool button(const char* name, float a, std::function<void()> on_click) {
        if (a < 0.01f) return false;
        ImGuiWindow* w = ImGui::GetCurrentWindow();
        if (w->SkipItems) return false;

        float u = ui_scale();
        ImGuiID id = w->GetID(name);
        float ww = content_w > 0 ? content_w : ImGui::GetContentRegionAvail().x;
        float h = 104.f * u;
        ImVec2 pos = w->DC.CursorPos;
        ImRect r(pos, ImVec2(pos.x + ww, pos.y + h));
        ImGui::ItemSize(r);
        if (!ImGui::ItemAdd(r, id)) return false;

        bool hov = ImGui::IsMouseHoveringRect(r.Min, r.Max) && !popup();
        if (hov && ImGui::IsMouseClicked(0) && !clicked && !is_scrolling) {
            g_pressed_row_id = id;
        }

        bool press = false;
        if (g_pressed_row_id == id && ImGui::IsMouseReleased(0)) {
            if (!is_scrolling && !popup() && !clicked && hov) {
                press = true;
                clicked = true;
                if (on_click) on_click();
            }
            g_pressed_row_id = 0;
        } else if (!ImGui::IsMouseDown(0) && g_pressed_row_id == id) {
            g_pressed_row_id = 0;
        }

        bool held = (g_pressed_row_id == id && hov);
        ImDrawList* dl = w->DrawList;
        ImU32 bg_color = held ? IM_COL32(30, 80, 120, (int)(255 * a * content_alpha))
                              : (hov ? IM_COL32(60, 75, 95, (int)(255 * a * content_alpha))
                                     : IM_COL32(45, 55, 70, (int)(240 * a * content_alpha)));
        dl->AddRectFilled(r.Min, r.Max, bg_color, 18.f * u);
        dl->AddRect(r.Min, r.Max, col(held ? clr::accent_light : clr::border, a * 0.85f), 18.f * u, 0, 2.5f * u);

        ImGui::PushFont(fontBold);
        ImVec2 sz = ImGui::CalcTextSize(name);
        dl->AddText(ImVec2(r.Min.x + (ww - sz.x) * 0.5f, r.GetCenter().y - sz.y * 0.5f), col(clr::text_light, a), name);
        ImGui::PopFont();

        return press;
    }

    bool toggle_button(const char* name, bool* v, float a) {
        return checkbox(name, v, a);
    }
}
}
