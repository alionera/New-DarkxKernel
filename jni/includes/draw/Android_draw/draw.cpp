#include "Android_draw/draw.h"
#include "ui/Font.h"
#include "ui/Icon.h"
#include "fonts/FontAwesome6_solid.h"
#include <chrono>

EGLDisplay display = EGL_NO_DISPLAY;
EGLConfig config;
EGLSurface surface = EGL_NO_SURFACE;
EGLContext context = EGL_NO_CONTEXT;

ANativeWindow *native_window;
ImFont* fontBold;
ImFont* fontMedium;
ImFont* fontDesc;
ImFont* espFont;

int native_window_screen_x = 0;
int native_window_screen_y = 0;
android::ANativeWindowCreator::DisplayInfo displayInfo{0};
uint32_t orientation = 0;
bool g_Initialized = false;
ImGuiWindow *g_window = nullptr;

static ImVector<ImWchar> mega_ranges;

// Display geometry is polled from SurfaceFlinger through a binder round-trip.
// Doing that on every frame stalls the overlay thread (and the binder failure
// path shells out to `wm size`, which is far worse). Cache the last good value
// and refresh at a low, fixed cadence so rotation is still picked up.
void screen_config() {
    static auto last_poll = std::chrono::steady_clock::time_point{};
    static bool have_good = false;

    const auto now = std::chrono::steady_clock::now();
    // 200ms keeps rotation responsive (the surface is recreated on rotate)
    // while cutting the binder round-trip from ~60/sec to 5/sec.
    if (have_good &&
        std::chrono::duration_cast<std::chrono::milliseconds>(now - last_poll).count() < 200) {
        return;
    }
    last_poll = now;

    const android::ANativeWindowCreator::DisplayInfo fresh =
        android::ANativeWindowCreator::GetDisplayInfo();

    if (fresh.width > 0 && fresh.height > 0) {
        displayInfo = fresh;
        have_good = true;
        return;
    }

    if (!have_good) {
        displayInfo.width = 2400;
        displayInfo.height = 1080;
        displayInfo.orientation = 0;
        have_good = true;
    }
}

bool initGUI_draw(uint32_t _screen_x, uint32_t _screen_y, bool log) {
    orientation = displayInfo.orientation;
    if (!init_egl(_screen_x, _screen_y, log)) return false;
    if (!ImGui_init()) return false;
    return true;
}

bool init_egl(uint32_t _screen_x, uint32_t _screen_y, bool log) {
    (void)log;
    // Generate a random name for the overlay
    char randomName[16];
    const char charset[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    srand((unsigned int)time(NULL));
    for (int i = 0; i < 12; i++) {
        randomName[i] = charset[rand() % (sizeof(charset) - 1)];
    }
    randomName[12] = '\0';

    ::native_window = android::ANativeWindowCreator::Create(randomName, _screen_x, _screen_y, true);
    if (::native_window == nullptr) {
        return false;
    }

    ANativeWindow_acquire(native_window);
    display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display == EGL_NO_DISPLAY) {
        ANativeWindow_release(native_window);
        android::ANativeWindowCreator::Destroy(native_window);
        native_window = nullptr;
        return false;
    }
    if (eglInitialize(display, 0, 0) != EGL_TRUE) {
        eglTerminate(display);
        display = EGL_NO_DISPLAY;
        ANativeWindow_release(native_window);
        android::ANativeWindowCreator::Destroy(native_window);
        native_window = nullptr;
        return false;
    }

    EGLint num_config = 0;
    const EGLint attribListRGBA[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 0, EGL_STENCIL_SIZE, 0, EGL_NONE
    };
    const EGLint attribListFallback[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    const EGLint attribListMinimal[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_NONE
    };
    const EGLint attrib_list[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };

    bool got_cfg = (eglChooseConfig(display, attribListRGBA, &config, 1, &num_config) == EGL_TRUE && num_config > 0);
    if (!got_cfg) {
        got_cfg = (eglChooseConfig(display, attribListFallback, &config, 1, &num_config) == EGL_TRUE && num_config > 0);
    }
    if (!got_cfg) {
        got_cfg = (eglChooseConfig(display, attribListMinimal, &config, 1, &num_config) == EGL_TRUE && num_config > 0);
    }
    if (!got_cfg) {
        eglTerminate(display);
        display = EGL_NO_DISPLAY;
        ANativeWindow_release(native_window);
        android::ANativeWindowCreator::Destroy(native_window);
        native_window = nullptr;
        return false;
    }

    EGLint egl_format = 0;
    if (eglGetConfigAttrib(display, config, EGL_NATIVE_VISUAL_ID, &egl_format) != EGL_TRUE || egl_format == 0) {
        egl_format = 1; // WINDOW_FORMAT_RGBA_8888
    }
    ANativeWindow_setBuffersGeometry(native_window, 0, 0, egl_format);
    context = eglCreateContext(display, config, EGL_NO_CONTEXT, attrib_list);
    if (context == EGL_NO_CONTEXT) {
        eglTerminate(display);
        display = EGL_NO_DISPLAY;
        ANativeWindow_release(native_window);
        android::ANativeWindowCreator::Destroy(native_window);
        native_window = nullptr;
        return false;
    }

    surface = eglCreateWindowSurface(display, config, (EGLNativeWindowType)native_window, nullptr);
    if (surface == EGL_NO_SURFACE) {
        eglDestroyContext(display, context);
        context = EGL_NO_CONTEXT;
        eglTerminate(display);
        display = EGL_NO_DISPLAY;
        ANativeWindow_release(native_window);
        android::ANativeWindowCreator::Destroy(native_window);
        native_window = nullptr;
        return false;
    }

    if (!eglMakeCurrent(display, surface, surface, context)) {
        eglDestroySurface(display, surface);
        surface = EGL_NO_SURFACE;
        eglDestroyContext(display, context);
        context = EGL_NO_CONTEXT;
        eglTerminate(display);
        display = EGL_NO_DISPLAY;
        ANativeWindow_release(native_window);
        android::ANativeWindowCreator::Destroy(native_window);
        native_window = nullptr;
        return false;
    }

    // Vsync-lock the overlay so frames are presented on refresh boundaries.
    // Without this the transparent surface is sampled mid-update, which reads
    // as tearing/micro-judder. The main loop still enforces a deadline, so
    // devices that ignore the hint stay capped instead of spinning.
    eglSwapInterval(display, 1);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    return true;
}

bool ImGui_init() {
    if (g_Initialized) return true;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGui_ImplAndroid_Init(native_window);
    ImGui_ImplOpenGL3_Init("#version 100");

    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    io.Fonts->Clear();
    io.Fonts->TexDesiredWidth = 1024;

    ImFontConfig font_cfg;
    font_cfg.FontDataOwnedByAtlas = false;

    mega_ranges.clear();
    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(io.Fonts->GetGlyphRangesDefault());
    builder.AddRanges(io.Fonts->GetGlyphRangesCyrillic());
    builder.AddRanges(io.Fonts->GetGlyphRangesVietnamese());

    static const ImWchar custom_symbols[] = {
        0x2000, 0x206F, 0x2100, 0x218F,
        0x2600, 0x26FF, 0
    };
    builder.AddRanges(custom_symbols);
    builder.BuildRanges(&mega_ranges);

    ImFontConfig icons_config;
    icons_config.MergeMode = true;
    icons_config.PixelSnapH = true;
    icons_config.FontDataOwnedByAtlas = false;
    static const ImWchar icons_ranges[] = { ICON_MIN_FA, ICON_MAX_FA, 0 };

    // Compact font atlas: Original font sizes (32/28/22) with bounded glyph ranges
    fontBold = io.Fonts->AddFontFromMemoryTTF((void*)OPPOSans_H, OPPOSans_H_size, 32.0f, &font_cfg, io.Fonts->GetGlyphRangesDefault());
    if (fontBold != nullptr) {
        io.Fonts->AddFontFromMemoryCompressedTTF((void*)fa_solid_compressed_data, fa_solid_compressed_size, 32.0f, &icons_config, icons_ranges);
    }

    fontMedium = io.Fonts->AddFontFromMemoryTTF((void*)OPPOSans_H, OPPOSans_H_size, 28.0f, &font_cfg, mega_ranges.Data);
    if (fontMedium != nullptr) {
        io.Fonts->AddFontFromMemoryCompressedTTF((void*)fa_solid_compressed_data, fa_solid_compressed_size, 28.0f, &icons_config, icons_ranges);
    }

    fontDesc = io.Fonts->AddFontFromMemoryTTF((void*)OPPOSans_H, OPPOSans_H_size, 22.0f, &font_cfg, io.Fonts->GetGlyphRangesDefault());

    if (fontMedium == nullptr) {
        fontMedium = io.Fonts->AddFontDefault();
        if (fontBold == nullptr) fontBold = fontMedium;
        if (fontDesc == nullptr) fontDesc = fontMedium;
    }
    if (fontBold == nullptr) fontBold = fontMedium;
    if (fontDesc == nullptr) fontDesc = fontMedium;
    if (espFont == nullptr) espFont = fontMedium;

    io.FontDefault = fontMedium;
    io.Fonts->Build();

    ImGuiStyle& st = ImGui::GetStyle();
    st.ScaleAllSizes(1.0f);
    st.CurveTessellationTol = 2.0f;
    st.CircleTessellationMaxError = 1.0f;

    ::g_Initialized = true;
    return true;
}

void drawBegin() {
    screen_config();
    if (::orientation != displayInfo.orientation) {
        ::orientation = displayInfo.orientation;
        touch::update(native_window_screen_x, native_window_screen_y, displayInfo.orientation);
        if (g_window) {
            g_window->Pos.x = 100;
            g_window->Pos.y = 125;
        }
    }
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplAndroid_NewFrame(native_window_screen_x, native_window_screen_y);
    touch::apply_to_imgui();
    ImGui::NewFrame();
}

void drawEnd() {
    ImGui::Render();
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    eglSwapBuffers(display, surface);
}

void shutdown() {
    if (!g_Initialized) return;
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplAndroid_Shutdown();
    ImGui::DestroyContext();
    if (display != EGL_NO_DISPLAY) {
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (context != EGL_NO_CONTEXT) eglDestroyContext(display, context);
        if (surface != EGL_NO_SURFACE) eglDestroySurface(display, surface);
        eglTerminate(display);
    }
    display = EGL_NO_DISPLAY;
    context = EGL_NO_CONTEXT;
    surface = EGL_NO_SURFACE;
    ANativeWindow_release(native_window);
    android::ANativeWindowCreator::Destroy(native_window);
    ::g_Initialized = false;
}