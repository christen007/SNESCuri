#pragma once
#include "imgui.h"

namespace theme {

enum class Kind { SnesDark = 0, SnesConsole = 1 };

// Colors used for custom drawing (viewport, swatches, toolbar).
struct Palette {
    ImU32 viewportBg;
    ImU32 checkerA, checkerB;
    ImU32 grid;
    ImU32 cameraFrame;
    ImU32 selection;
    ImU32 accent;       // SNES purple
    ImU32 accentLight;  // lavender
    ImU32 textDim;
    ImU32 warn, error;
};

void Apply(Kind kind, float dpiScale);
const Palette& Colors();
Kind Current();

}  // namespace theme
