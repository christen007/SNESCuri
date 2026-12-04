#include "Platform.h"

#include <windows.h>
#include <commdlg.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <mmsystem.h>
#include <shellapi.h>

#include <filesystem>
#include <vector>

namespace fs = std::filesystem;

namespace platform {

namespace {
HWND g_hwnd = nullptr;
ID3D11Device* g_device = nullptr;

std::wstring Widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string Narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

std::wstring BuildFilter(const char* name, const char* patterns) {
    std::wstring f = Widen(name);
    f.push_back(L'\0');
    f += Widen(patterns);
    f.push_back(L'\0');
    f += L"All files";
    f.push_back(L'\0');
    f += L"*.*";
    f.push_back(L'\0');
    f.push_back(L'\0');
    return f;
}
}  // namespace

void InitWin32(void* hwnd, void* d3dDevice) {
    g_hwnd = (HWND)hwnd;
    g_device = (ID3D11Device*)d3dDevice;
}

ImTextureID CreateTexture(const snes::Image& img) {
    if (!g_device || img.empty()) return (ImTextureID)0;
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = (UINT)img.w;
    desc.Height = (UINT)img.h;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sub = {};
    sub.pSysMem = img.px.data();
    sub.SysMemPitch = (UINT)img.w * 4;
    ID3D11Texture2D* tex = nullptr;
    if (FAILED(g_device->CreateTexture2D(&desc, &sub, &tex))) return (ImTextureID)0;
    D3D11_SHADER_RESOURCE_VIEW_DESC srvd = {};
    srvd.Format = desc.Format;
    srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvd.Texture2D.MipLevels = 1;
    ID3D11ShaderResourceView* srv = nullptr;
    HRESULT hr = g_device->CreateShaderResourceView(tex, &srvd, &srv);
    tex->Release();
    if (FAILED(hr)) return (ImTextureID)0;
    return (ImTextureID)(intptr_t)srv;
}

void DestroyTexture(ImTextureID tex) {
    if (tex) ((ID3D11ShaderResourceView*)(intptr_t)tex)->Release();
}

std::string OpenFileDialog(const char* title, const char* filterName, const char* patterns) {
    std::wstring filter = BuildFilter(filterName, patterns);
    std::wstring wtitle = Widen(title);
    std::vector<wchar_t> buf(4096, L'\0');
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = buf.data();
    ofn.nMaxFile = (DWORD)buf.size();
    ofn.lpstrTitle = wtitle.c_str();
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (!GetOpenFileNameW(&ofn)) return {};
    return Narrow(buf.data());
}

std::string SaveFileDialog(const char* title, const char* filterName, const char* pattern, const char* defaultExt,
                           const std::string& suggestedPath) {
    std::wstring filter = BuildFilter(filterName, pattern);
    std::wstring wtitle = Widen(title);
    std::wstring ext = Widen(defaultExt);
    std::vector<wchar_t> buf(4096, L'\0');
    std::wstring dir;
    if (!suggestedPath.empty()) {
        fs::path p = fs::u8path(suggestedPath);
        std::wstring name = p.filename().wstring();
        if (name.size() < buf.size()) std::copy(name.begin(), name.end(), buf.begin());
        dir = p.parent_path().wstring();
    }
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = buf.data();
    ofn.nMaxFile = (DWORD)buf.size();
    ofn.lpstrTitle = wtitle.c_str();
    ofn.lpstrDefExt = ext.empty() ? nullptr : ext.c_str();
    ofn.lpstrInitialDir = dir.empty() ? nullptr : dir.c_str();
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (!GetSaveFileNameW(&ofn)) return {};
    return Narrow(buf.data());
}

bool OpenWithDefaultApp(const std::string& path, std::string& error) {
    std::wstring w = Widen(path);
    std::wstring dir = fs::u8path(path).parent_path().wstring();
    INT_PTR r = (INT_PTR)ShellExecuteW(g_hwnd, L"open", w.c_str(), nullptr, dir.c_str(), SW_SHOWNORMAL);
    if (r > 32) return true;
    if (r == SE_ERR_NOASSOC)
        error = "Windows has no program set to open " + fs::u8path(path).extension().u8string() +
                " files. Choose your emulator in Edit > Preferences.";
    else
        error = "Could not open " + path + " (error " + std::to_string((long long)r) + ").";
    return false;
}

bool RunProgram(const std::string& exe, const std::string& argument, std::string& error) {
    std::wstring wexe = Widen(exe);
    std::wstring warg = L"\"" + Widen(argument) + L"\"";
    std::wstring dir = fs::u8path(exe).parent_path().wstring();
    INT_PTR r = (INT_PTR)ShellExecuteW(g_hwnd, L"open", wexe.c_str(), warg.c_str(), dir.c_str(), SW_SHOWNORMAL);
    if (r > 32) return true;
    error = "Could not start " + exe + " (error " + std::to_string((long long)r) + ").";
    return false;
}

void RevealInExplorer(const std::string& path) {
    std::wstring args = L"/select,\"" + Widen(path) + L"\"";
    ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
}

std::string AppDataDir() {
    wchar_t buf[MAX_PATH] = L"";
    DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
    fs::path base = (n > 0 && n < MAX_PATH) ? fs::path(buf) : fs::temp_directory_path();
    fs::path dir = base / L"SNESCuri";
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir.u8string();
}

std::string ExeDir() {
    std::vector<wchar_t> buf(4096, L'\0');
    DWORD n = GetModuleFileNameW(nullptr, buf.data(), (DWORD)buf.size());
    return fs::path(std::wstring(buf.data(), n)).parent_path().u8string();
}

namespace {
HWAVEOUT g_wave = nullptr;
WAVEHDR g_hdr = {};
std::vector<int16_t> g_audio;
size_t g_audioStart = 0;
int g_audioRate = 32000;
}  // namespace

bool AudioPlay(const std::vector<int16_t>& stereo, int rate, size_t startFrame) {
    AudioStop();
    if (startFrame * 2 >= stereo.size()) return false;
    g_audio.assign(stereo.begin() + (ptrdiff_t)(startFrame * 2), stereo.end());
    g_audioStart = startFrame;
    g_audioRate = rate;
    WAVEFORMATEX wf = {};
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = 2;
    wf.nSamplesPerSec = (DWORD)rate;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = 4;
    wf.nAvgBytesPerSec = (DWORD)rate * 4;
    if (waveOutOpen(&g_wave, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        g_wave = nullptr;
        return false;
    }
    g_hdr = {};
    g_hdr.lpData = (LPSTR)g_audio.data();
    g_hdr.dwBufferLength = (DWORD)(g_audio.size() * sizeof(int16_t));
    waveOutPrepareHeader(g_wave, &g_hdr, sizeof(g_hdr));
    waveOutWrite(g_wave, &g_hdr, sizeof(g_hdr));
    return true;
}

void AudioStop() {
    if (!g_wave) return;
    waveOutReset(g_wave);
    waveOutUnprepareHeader(g_wave, &g_hdr, sizeof(g_hdr));
    waveOutClose(g_wave);
    g_wave = nullptr;
}

bool AudioIsPlaying() { return g_wave && !(g_hdr.dwFlags & WHDR_DONE); }

double AudioPositionSeconds() {
    if (!g_wave) return 0.0;
    MMTIME t = {};
    t.wType = TIME_SAMPLES;
    waveOutGetPosition(g_wave, &t, sizeof(t));
    size_t frames = t.wType == TIME_SAMPLES ? (size_t)t.u.sample : (size_t)t.u.cb / 4;
    return (double)(g_audioStart + frames) / g_audioRate;
}

void SetWindowTitle(const std::string& title) {
    if (g_hwnd) SetWindowTextW(g_hwnd, Widen(title).c_str());
}

void SetDarkTitleBar(bool dark) {
    if (!g_hwnd) return;
    BOOL v = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(g_hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &v, sizeof(v));
}

}  // namespace platform
