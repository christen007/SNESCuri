// SNES-inspired editor themes: console greys + the purple/lavender of the
// North American SNES buttons.
#include "Theme.h"

namespace theme {

namespace {
Palette g_pal;
Kind g_kind = Kind::SnesDark;

ImVec4 Hex(unsigned rgb, float a = 1.0f) {
    return ImVec4(((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, a);
}
ImU32 Hex32(unsigned rgb, unsigned a = 255) {
    return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, a);
}

// Console plastic greys
constexpr unsigned kGrey50 = 0xE4E3EA, kGrey100 = 0xCFCED6, kGrey200 = 0xB9B8C4, kGrey300 = 0xA19FAE,
                   kGrey500 = 0x6E6C7A, kGrey700 = 0x3A3946, kGrey800 = 0x2D2C36, kGrey850 = 0x26252E,
                   kGrey900 = 0x1E1D24;
// Button purples
constexpr unsigned kPurple = 0x5B4BB7, kPurpleHi = 0x7564D4, kPurpleDeep = 0x43378F, kLavender = 0x9C8FE0,
                   kLilac = 0xC9C2F0;
}  // namespace

void Apply(Kind kind, float dpiScale) {
    g_kind = kind;
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle();
    s.FontSizeBase = 16.0f;
    s.WindowPadding = ImVec2(10, 8);
    s.FramePadding = ImVec2(8, 5);
    s.ItemSpacing = ImVec2(8, 6);
    s.ItemInnerSpacing = ImVec2(6, 4);
    s.IndentSpacing = 16;
    s.ScrollbarSize = 13;
    s.GrabMinSize = 10;
    s.WindowBorderSize = 1;
    s.FrameBorderSize = 0;
    s.TabBorderSize = 0;
    s.WindowRounding = 0;  // also needed for multi-viewport platform windows
    s.ChildRounding = 4;
    s.FrameRounding = 4;
    s.PopupRounding = 4;
    s.ScrollbarRounding = 6;
    s.GrabRounding = 4;
    s.TabRounding = 4;
    s.WindowTitleAlign = ImVec2(0.0f, 0.5f);
    s.SeparatorTextBorderSize = 2;
    s.DockingSeparatorSize = 3;

    ImVec4* c = s.Colors;
    if (kind == Kind::SnesDark) {
        c[ImGuiCol_Text] = Hex(0xE6E4EE);
        c[ImGuiCol_TextDisabled] = Hex(0x8D8B9C);
        c[ImGuiCol_WindowBg] = Hex(kGrey850);
        c[ImGuiCol_ChildBg] = Hex(kGrey850, 0.0f);
        c[ImGuiCol_PopupBg] = Hex(kGrey800, 0.98f);
        c[ImGuiCol_Border] = Hex(kGrey700);
        c[ImGuiCol_BorderShadow] = Hex(0, 0);
        c[ImGuiCol_FrameBg] = Hex(kGrey800);
        c[ImGuiCol_FrameBgHovered] = Hex(kGrey700);
        c[ImGuiCol_FrameBgActive] = Hex(kPurpleDeep);
        c[ImGuiCol_TitleBg] = Hex(kGrey900);
        c[ImGuiCol_TitleBgActive] = Hex(kGrey900);
        c[ImGuiCol_TitleBgCollapsed] = Hex(kGrey900);
        c[ImGuiCol_MenuBarBg] = Hex(kGrey900);
        c[ImGuiCol_ScrollbarBg] = Hex(kGrey850);
        c[ImGuiCol_ScrollbarGrab] = Hex(kGrey700);
        c[ImGuiCol_ScrollbarGrabHovered] = Hex(kGrey500);
        c[ImGuiCol_ScrollbarGrabActive] = Hex(kPurple);
        c[ImGuiCol_CheckMark] = Hex(kLilac);
        c[ImGuiCol_SliderGrab] = Hex(kPurpleHi);
        c[ImGuiCol_SliderGrabActive] = Hex(kLavender);
        c[ImGuiCol_Button] = Hex(kGrey700);
        c[ImGuiCol_ButtonHovered] = Hex(kPurple);
        c[ImGuiCol_ButtonActive] = Hex(kPurpleDeep);
        c[ImGuiCol_Header] = Hex(kPurpleDeep, 0.85f);
        c[ImGuiCol_HeaderHovered] = Hex(kPurple, 0.85f);
        c[ImGuiCol_HeaderActive] = Hex(kPurpleHi);
        c[ImGuiCol_Separator] = Hex(kGrey700);
        c[ImGuiCol_SeparatorHovered] = Hex(kPurple);
        c[ImGuiCol_SeparatorActive] = Hex(kLavender);
        c[ImGuiCol_ResizeGrip] = Hex(kPurple, 0.25f);
        c[ImGuiCol_ResizeGripHovered] = Hex(kPurple, 0.7f);
        c[ImGuiCol_ResizeGripActive] = Hex(kLavender);
        c[ImGuiCol_InputTextCursor] = Hex(kLilac);
        c[ImGuiCol_TabHovered] = Hex(kPurple);
        c[ImGuiCol_Tab] = Hex(kGrey900);
        c[ImGuiCol_TabSelected] = Hex(kGrey850);
        c[ImGuiCol_TabSelectedOverline] = Hex(kLavender);
        c[ImGuiCol_TabDimmed] = Hex(kGrey900);
        c[ImGuiCol_TabDimmedSelected] = Hex(kGrey800);
        c[ImGuiCol_TabDimmedSelectedOverline] = Hex(kGrey500);
        c[ImGuiCol_DockingPreview] = Hex(kLavender, 0.55f);
        c[ImGuiCol_DockingEmptyBg] = Hex(kGrey900);
        c[ImGuiCol_PlotLines] = Hex(kLavender);
        c[ImGuiCol_PlotHistogram] = Hex(kPurpleHi);
        c[ImGuiCol_TableHeaderBg] = Hex(kGrey800);
        c[ImGuiCol_TableBorderStrong] = Hex(kGrey700);
        c[ImGuiCol_TableBorderLight] = Hex(kGrey800);
        c[ImGuiCol_TableRowBgAlt] = Hex(0xFFFFFF, 0.03f);
        c[ImGuiCol_TextSelectedBg] = Hex(kPurple, 0.5f);
        c[ImGuiCol_DragDropTarget] = Hex(kLilac);
        c[ImGuiCol_NavCursor] = Hex(kLavender);
        c[ImGuiCol_ModalWindowDimBg] = Hex(0x000000, 0.55f);

        g_pal.viewportBg = Hex32(0x18171D);
        g_pal.checkerA = Hex32(0x2A2933);
        g_pal.checkerB = Hex32(0x24232C);
        g_pal.grid = Hex32(0xFFFFFF, 28);
        g_pal.textDim = Hex32(0x8D8B9C);
    } else {
        c[ImGuiCol_Text] = Hex(0x1E1D24);
        c[ImGuiCol_TextDisabled] = Hex(0x6E6C7A);
        c[ImGuiCol_WindowBg] = Hex(kGrey100);
        c[ImGuiCol_ChildBg] = Hex(kGrey100, 0.0f);
        c[ImGuiCol_PopupBg] = Hex(kGrey50, 0.98f);
        c[ImGuiCol_Border] = Hex(kGrey300);
        c[ImGuiCol_BorderShadow] = Hex(0, 0);
        c[ImGuiCol_FrameBg] = Hex(kGrey50);
        c[ImGuiCol_FrameBgHovered] = Hex(0xF1F0F5);
        c[ImGuiCol_FrameBgActive] = Hex(kLilac);
        c[ImGuiCol_TitleBg] = Hex(kGrey200);
        c[ImGuiCol_TitleBgActive] = Hex(kGrey200);
        c[ImGuiCol_TitleBgCollapsed] = Hex(kGrey200);
        c[ImGuiCol_MenuBarBg] = Hex(kGrey200);
        c[ImGuiCol_ScrollbarBg] = Hex(kGrey100);
        c[ImGuiCol_ScrollbarGrab] = Hex(kGrey300);
        c[ImGuiCol_ScrollbarGrabHovered] = Hex(kGrey500);
        c[ImGuiCol_ScrollbarGrabActive] = Hex(kPurple);
        c[ImGuiCol_CheckMark] = Hex(kPurple);
        c[ImGuiCol_SliderGrab] = Hex(kPurple);
        c[ImGuiCol_SliderGrabActive] = Hex(kPurpleDeep);
        c[ImGuiCol_Button] = Hex(kGrey200);
        c[ImGuiCol_ButtonHovered] = Hex(kLavender);
        c[ImGuiCol_ButtonActive] = Hex(kPurpleHi);
        c[ImGuiCol_Header] = Hex(kLilac);
        c[ImGuiCol_HeaderHovered] = Hex(kLavender);
        c[ImGuiCol_HeaderActive] = Hex(kPurpleHi);
        c[ImGuiCol_Separator] = Hex(kGrey300);
        c[ImGuiCol_SeparatorHovered] = Hex(kPurple);
        c[ImGuiCol_SeparatorActive] = Hex(kPurpleDeep);
        c[ImGuiCol_ResizeGrip] = Hex(kPurple, 0.25f);
        c[ImGuiCol_ResizeGripHovered] = Hex(kPurple, 0.6f);
        c[ImGuiCol_ResizeGripActive] = Hex(kPurpleDeep);
        c[ImGuiCol_InputTextCursor] = Hex(kPurpleDeep);
        c[ImGuiCol_TabHovered] = Hex(kLavender);
        c[ImGuiCol_Tab] = Hex(kGrey200);
        c[ImGuiCol_TabSelected] = Hex(kGrey100);
        c[ImGuiCol_TabSelectedOverline] = Hex(kPurple);
        c[ImGuiCol_TabDimmed] = Hex(kGrey200);
        c[ImGuiCol_TabDimmedSelected] = Hex(kGrey100);
        c[ImGuiCol_TabDimmedSelectedOverline] = Hex(kGrey300);
        c[ImGuiCol_DockingPreview] = Hex(kPurple, 0.45f);
        c[ImGuiCol_DockingEmptyBg] = Hex(kGrey200);
        c[ImGuiCol_PlotLines] = Hex(kPurple);
        c[ImGuiCol_PlotHistogram] = Hex(kPurple);
        c[ImGuiCol_TableHeaderBg] = Hex(kGrey200);
        c[ImGuiCol_TableBorderStrong] = Hex(kGrey300);
        c[ImGuiCol_TableBorderLight] = Hex(kGrey200);
        c[ImGuiCol_TableRowBgAlt] = Hex(0x000000, 0.04f);
        c[ImGuiCol_TextSelectedBg] = Hex(kLavender, 0.6f);
        c[ImGuiCol_DragDropTarget] = Hex(kPurple);
        c[ImGuiCol_NavCursor] = Hex(kPurple);
        c[ImGuiCol_ModalWindowDimBg] = Hex(0x000000, 0.35f);

        g_pal.viewportBg = Hex32(0x9E9DAA);
        g_pal.checkerA = Hex32(0xB4B3BF);
        g_pal.checkerB = Hex32(0xA9A8B5);
        g_pal.grid = Hex32(0x000000, 36);
        g_pal.textDim = Hex32(0x55535F);
    }
    c[ImGuiCol_WindowBg].w = 1.0f;

    g_pal.cameraFrame = Hex32(kLilac, 220);
    g_pal.selection = Hex32(0xF8D848, 255);
    g_pal.accent = Hex32(kPurple);
    g_pal.accentLight = Hex32(kLavender);
    g_pal.warn = Hex32(0xE8B04A);
    g_pal.error = Hex32(0xE8606A);

    s.ScaleAllSizes(dpiScale);
    s.FontScaleDpi = dpiScale;
}

const Palette& Colors() { return g_pal; }
Kind Current() { return g_kind; }

}  // namespace theme
