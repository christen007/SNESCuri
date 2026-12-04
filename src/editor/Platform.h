// OS services the editor needs. Implemented for Windows in Platform_win32.cpp.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/Snes.h"
#include "imgui.h"

namespace platform {

// Called once by main_win32.cpp: HWND and ID3D11Device*.
void InitWin32(void* hwnd, void* d3dDevice);

ImTextureID CreateTexture(const snes::Image& img);
void DestroyTexture(ImTextureID tex);

// patterns: "*.png;*.bmp". Returns "" if cancelled. Paths are UTF-8.
std::string OpenFileDialog(const char* title, const char* filterName, const char* patterns);
std::string SaveFileDialog(const char* title, const char* filterName, const char* pattern, const char* defaultExt,
                           const std::string& suggestedPath);

bool OpenWithDefaultApp(const std::string& path, std::string& error);
bool RunProgram(const std::string& exe, const std::string& argument, std::string& error);
void RevealInExplorer(const std::string& path);

std::string AppDataDir();  // created if missing
std::string ExeDir();

// Audio preview (16-bit stereo PCM). Playing again replaces the current sound.
bool AudioPlay(const std::vector<int16_t>& stereo, int rate, size_t startFrame);
void AudioStop();
bool AudioIsPlaying();
double AudioPositionSeconds();  // position within the full buffer passed to AudioPlay

void SetWindowTitle(const std::string& title);
void SetDarkTitleBar(bool dark);

}  // namespace platform
