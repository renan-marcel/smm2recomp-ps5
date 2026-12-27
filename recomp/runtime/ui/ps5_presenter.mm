// The PS5 title's overlay: the settings preview (ps5_menu.mm) alone, presented through menu.h's calls - the renderer's
// menu_render / menu_redraw (nvn/vulkan/device.c), the event loop's menu_handle_event, the input's menu_input_captured
// (hle/input.c). The title links this in place of runtime/ui/menu.mm and the PC settings window behind it (the
// template's ps5/CMakeLists.txt: its object list), so only one presenter takes the shortcut and draws. Elsewhere this
// file is empty: menu.mm is the menu there.
//
// Open / closed: the pad driver's shortcut, touchpad click + Options (ps5_menu.mm Smm2PS5_PadInput -> menu_toggle).
// While open the game gets no input (menu_input_captured; its sticks read centred there), the pad's samples go to the
// preview straight from the driver (ps5_menu_pad_route: focus, popup, pointer), and nothing is drawn or kept while
// closed but the ImGui context made at the first opening - and the HUD over the game when the preview turned it on.
#if defined(__PROSPERO__)

#include <stdint.h>
#include <string.h>

#include <atomic>

#include <SDL3/SDL.h>

#include "imgui.h"
#include "imgui_impl_vulkan.h"
#include "../guide.h"
#include "ps5_menu.h"

extern "C" {
void rt_log(const char *fmt, ...);
bool vk_imgui_backend_init(void);  // runtime/nvn/vulkan/imgui_glue.cpp
void vk_queue_lock(void);          // runtime/nvn/vulkan/device.c
void vk_queue_unlock(void);
void input_reset(void);  // runtime/hle/input.c
}

namespace {
std::atomic<bool> g_open{false};
bool g_drew;  // (render thread) the last menu_render drew: menu_redraw draws it again
ImGuiContext *g_ctx;

void init(uint32_t target_h) {
    IMGUI_CHECKVERSION();
    g_ctx = ImGui::CreateContext();
    ImGui::SetCurrentContext(g_ctx);
    ImGuiIO &io = ImGui::GetIO();
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;  // (else ImGui drops the shoulder keys)
    io.IniFilename = NULL;
    io.LogFilename = NULL;
    float k = target_h / 1080.0f;  // (the fonts' size for this output: 1 at 1080p and below, 2 at 2160p)
    ps5_menu_fonts(io.Fonts, k < 1 ? 1 : k > 2 ? 2 : k);
    if (!vk_imgui_backend_init()) return;
    vk_queue_lock();  // (it waits for the queue, then submits the upload: the present thread uses the queue too)
    bool uploaded = ImGui_ImplVulkan_CreateFontsTexture();
    vk_queue_unlock();
    rt_log("[ps5_menu] presenter ready: fonts %dx%d%s, %d characters without a glyph\n", io.Fonts->TexWidth,
           io.Fonts->TexHeight, uploaded ? "" : " (upload failed)", ps5_menu_missing_glyphs());
}
}  // namespace

extern "C" bool menu_is_open(void) { return g_open.load(); }
extern "C" bool menu_input_captured(void) { return g_open.load() || guide_is_open(); }

// (the event thread, from the pad driver's update: as menu_handle_event)
extern "C" void menu_toggle(void) {
    bool open = !g_open.load();
    g_open.store(open);
    input_reset();  // (the keyboard's held keys; the pad's held buttons the driver keeps until let go)
    rt_log("[ps5_menu] %s\n", open ? "opened" : "closed");
}

// While open the pad's buttons are the preview's (it reads them from the driver): none reaches the game. The sticks'
// motion goes on to the input, which reads them centred while the menu holds it and so has them fresh at the close.
extern "C" bool menu_handle_event(const SDL_Event *e) {
    if (!g_open.load()) return false;
    return e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e->type == SDL_EVENT_GAMEPAD_BUTTON_UP;
}

// (render thread) inside the window image's rendering, after the game's image: nothing while closed, unless the
// preview's HUD is on (Jogo > Gráfico de memória, Depuração > Contador de FPS: drawn over the game then).
extern "C" void menu_render(void *cmd, uint32_t target_w, uint32_t target_h) {
    static bool viewer;
    if (!viewer) guide_set_viewer(viewer = true);
    g_drew = false;
    if (!g_open.load() && !ps5_menu_hud_active()) return;  // (the HUD saved on: drawn from the first frame, review 2026-12-15)
    if (!g_ctx) init(target_h);
    ImGui::SetCurrentContext(g_ctx);
    ImGuiIO &io = ImGui::GetIO();
    if (!io.BackendRendererUserData) {  // (the backend did not start: logged by imgui_glue)
        guide_set_viewer(false), guide_close();  // (never open and unseen: the game waits for it)
        return;
    }
    io.DisplaySize = ImVec2((float)target_w, (float)target_h);
    io.DisplayFramebufferScale = ImVec2(1, 1);
    static uint64_t last;
    uint64_t now = SDL_GetTicksNS();
    io.DeltaTime = last && now > last ? (float)((now - last) / 1e9) : 1.0f / 60;
    last = now;
    ImGui_ImplVulkan_NewFrame();
    ImGui::NewFrame();
    ps5_menu_frame(io.DisplaySize.x, io.DisplaySize.y);
    ImGui::Render();
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), (VkCommandBuffer)cmd);
    g_drew = true;
}

// The same overlay onto frame generation's second image of the frame (no new ImGui frame, no input).
extern "C" void menu_redraw(void *cmd, uint32_t target_w, uint32_t target_h) {
    (void)target_w, (void)target_h;
    if (!g_drew) return;
    ImGui::SetCurrentContext(g_ctx);
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), (VkCommandBuffer)cmd);
}

#endif
