#include <unknwn.h>

#include "vd/suite.h"

#include "app/config.h"
#include "app/log.h"
#include "base/ini_text.h"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#include <stb_image.h>
#include <stb_image_resize2.h>
#include <commdlg.h>
#include <windowsx.h>

#include <algorithm>
#include <fstream>
#include <atomic>
#include <climits>
#include <cmath>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
namespace ocr = winrt::Windows::Media::Ocr;
namespace imaging = winrt::Windows::Graphics::Imaging;

namespace vd
{
namespace
{
struct Variant
{
    std::string label; // what its button in the picker says
    std::string file;  // in the callouts folder
    bool added = false; // added by the user, who can remove it again
};

struct Map
{
    std::string name; // as the game's banner and its map list write it
    std::string preset;
    std::vector<Variant> variants; // the first is the one a round shows unless another is picked
};

std::vector<Map> BuiltInMaps()
{
    return {
        { "Ashwood Farm", "DbD-AshwoodFarm", { { "1", "Ashwood Farm 1.png" }, { "3", "Ashwood Farm 3.png" } } },
        { "BLOODBATH! Club", "", { { "", "Bloodbath Club.png" } } },
        { "Firelink Shrine", "DbD-Firelink", { { "", "Firelink Shrine.png" } } },
        { "Mercy Hospital Rooftop", "", { { "1", "Mercy Hospital Rooftop.png" }, { "2", "Mercy Hospital Rooftop 2.png" } } },
        { "Mount Massive Asylum", "DbD-Asylum", { { "", "Mount Massive Asylum.png" } } },
        { "Site 68", "", { { "", "Site 68.png" } } },
        { "The Bay Harbor", "DbD-BayHarbor", { { "", "The Bay Harbor.png" } } },
        { "Valdelobos Village", "DbD-Village", { { "", "Valdelobos Village.png" } } },
        { "Woodview Cabin", "", { { "", "Woodview Cabin.png" } } },
    };
}

// Changed only on the main thread. The thread that reads the banner takes the names under the lock.
std::mutex mapsMutex;
std::vector<Map> maps = BuiltInMaps();

std::vector<Map>& Maps()
{
    return maps;
}

std::vector<std::string> MapNames()
{
    std::lock_guard lock(mapsMutex);
    std::vector<std::string> names;
    for (const Map& map : maps)
        names.push_back(map.name);
    return names;
}

// A version's button: its own label, or its place in the list for a map that had one picture before.
std::string Label(const Map& map, size_t variant)
{
    const std::string& label = map.variants[variant].label;
    return label.empty() && map.variants.size() > 1 ? std::to_string(variant + 1) : label;
}

int FindMap(const std::string& name)
{
    for (size_t i = 0; i < maps.size(); ++i)
        if (_stricmp(maps[i].name.c_str(), name.c_str()) == 0)
            return static_cast<int>(i);
    return -1;
}

// How long the picker for a map's versions waits before the map keeps its usual one.
constexpr double kAskSeconds = 15;
// A banner read again within this long is the same round's.
constexpr double kSameRound = 20;

Hooks hooks;
HWND overlay = nullptr;

double Seconds()
{
    return static_cast<double>(GetTickCount64()) / 1000.0;
}

// Settings

struct Config
{
    bool callouts = true;
    bool detect = true;
    bool timer = false;
    int x = INT_MIN; // until the window is moved
    int y = 0;
    int width = 340; // at 100% scaling
    int opacity = 90;
    int map = 0;
    int variant = 0;
} config;

fs::path ConfigPath()
{
    return DataDirectory() / "VD tools.ini";
}

void LoadConfig()
{
    const IniText ini(ReadFile(ConfigPath()));
    const auto number = [&](const char* section, const char* key, int& value) {
        std::string text;
        if (ini.Get(section, key, text))
            value = atoi(text.c_str());
    };
    const auto flag = [&](const char* section, const char* key, bool& value) {
        std::string text;
        if (ini.Get(section, key, text))
            value = text == "1";
    };
    flag("Callouts", "On", config.callouts);
    flag("Callouts", "DetectMap", config.detect);
    number("Callouts", "X", config.x);
    number("Callouts", "Y", config.y);
    number("Callouts", "Width", config.width);
    number("Callouts", "Opacity", config.opacity);
    number("Callouts", "Map", config.map);
    number("Callouts", "Variant", config.variant);
    flag("Timer", "On", config.timer);
    config.width = std::clamp(config.width, 200, 900);
    config.opacity = std::clamp(config.opacity, 30, 100);
    if (config.map < 0 || config.map >= static_cast<int>(Maps().size()))
        config.map = 0;
    if (config.variant < 0 || config.variant >= static_cast<int>(Maps()[config.map].variants.size()))
        config.variant = 0;
}

void SaveConfig()
{
    IniText ini(ReadFile(ConfigPath()));
    ini.Set("Callouts", "On", config.callouts ? "1" : "0");
    ini.Set("Callouts", "DetectMap", config.detect ? "1" : "0");
    ini.Set("Callouts", "X", std::to_string(config.x));
    ini.Set("Callouts", "Y", std::to_string(config.y));
    ini.Set("Callouts", "Width", std::to_string(config.width));
    ini.Set("Callouts", "Opacity", std::to_string(config.opacity));
    ini.Set("Callouts", "Map", std::to_string(config.map));
    ini.Set("Callouts", "Variant", std::to_string(config.variant));
    ini.Set("Timer", "On", config.timer ? "1" : "0");
    if (ini.Changed() && !WriteFile(ConfigPath(), ini.Text()))
        Log(LogLevel::Warning, "Could not save %s.", ConfigPath().string().c_str());
}

// Reading the map's name

std::string Plain(const std::string& text)
{
    std::string plain;
    for (const char c : text)
        if (isalnum(static_cast<unsigned char>(c)))
            plain += static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return plain;
}

size_t Distance(const std::string& a, const std::string& b)
{
    std::vector<size_t> row(b.size() + 1);
    for (size_t j = 0; j <= b.size(); ++j)
        row[j] = j;
    for (size_t i = 1; i <= a.size(); ++i)
    {
        size_t diagonal = row[0];
        row[0] = i;
        for (size_t j = 1; j <= b.size(); ++j)
        {
            const size_t above = row[j];
            row[j] = std::min({ row[j] + 1, row[j - 1] + 1, diagonal + (a[i - 1] == b[j - 1] ? 0 : 1) });
            diagonal = above;
        }
    }
    return row[b.size()];
}

// The map a line of text names, or -1. Text recognition can misread a letter or two, so a close name counts.
int MatchLine(const std::string& line, const std::vector<std::string>& names)
{
    const std::string read = Plain(line);
    if (read.size() < 4)
        return -1;
    int best = -1;
    size_t bestDistance = SIZE_MAX;
    for (size_t i = 0; i < names.size(); ++i)
    {
        const std::string name = Plain(names[i]);
        if (read == name)
            return static_cast<int>(i);
        const size_t distance = Distance(read, name);
        if (distance <= std::max<size_t>(2, name.size() / 5) && distance < bestDistance)
        {
            best = static_cast<int>(i);
            bestDistance = distance;
        }
    }
    return best;
}

ocr::OcrEngine MakeEngine()
{
    ocr::OcrEngine engine = ocr::OcrEngine::TryCreateFromLanguage(winrt::Windows::Globalization::Language(L"en-US"));
    if (!engine)
        engine = ocr::OcrEngine::TryCreateFromUserProfileLanguages();
    return engine;
}

// The map in a picture of the banner's corner, in BGRA. Several maps in one picture, as in the game's list of maps,
// are none.
std::string Recognize(const ocr::OcrEngine& engine, std::vector<uint8_t> bgra, int width, int height, std::string& text)
{
    // Small text reads better larger.
    if (height < 240)
    {
        std::vector<uint8_t> larger(static_cast<size_t>(width) * height * 16);
        stbir_resize_uint8_srgb(bgra.data(), width, height, 0, larger.data(), width * 2, height * 2, 0, STBIR_BGRA);
        bgra.swap(larger);
        width *= 2;
        height *= 2;
    }
    const uint32_t most = ocr::OcrEngine::MaxImageDimension();
    if (static_cast<uint32_t>(width) > most || static_cast<uint32_t>(height) > most)
        return {};
    for (size_t i = 3; i < bgra.size(); i += 4)
        bgra[i] = 255;
    winrt::Windows::Storage::Streams::Buffer buffer(static_cast<uint32_t>(bgra.size()));
    memcpy(buffer.data(), bgra.data(), bgra.size());
    buffer.Length(static_cast<uint32_t>(bgra.size()));
    const imaging::SoftwareBitmap bitmap =
        imaging::SoftwareBitmap::CreateCopyFromBuffer(buffer, imaging::BitmapPixelFormat::Bgra8, width, height, imaging::BitmapAlphaMode::Premultiplied);
    const ocr::OcrResult result = engine.RecognizeAsync(bitmap).get();
    const std::vector<std::string> names = MapNames();
    std::set<int> found;
    for (const ocr::OcrLine& line : result.Lines())
    {
        const std::string read = winrt::to_string(line.Text());
        text += read + "\n";
        if (const int map = MatchLine(read, names); map >= 0)
            found.insert(map);
    }
    return found.size() == 1 ? names[static_cast<size_t>(*found.begin())] : std::string();
}

// The banner is in the bottom left of the game, above the bottom edge.
RECT BannerArea(int width, int height)
{
    return { 0, height * 78 / 100, width * 45 / 100, height * 97 / 100 };
}

// The banner's corner of the game's window as the screen shows it.
bool GrabBanner(HWND window, std::vector<uint8_t>& bgra, int& width, int& height)
{
    RECT client;
    if (!IsWindow(window) || IsIconic(window) || !GetClientRect(window, &client) || client.right < 320 || client.bottom < 240)
        return false;
    POINT origin{ 0, 0 };
    ClientToScreen(window, &origin);
    const RECT area = BannerArea(client.right, client.bottom);
    width = area.right - area.left;
    height = area.bottom - area.top;
    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    BITMAPINFO info{};
    info.bmiHeader = { sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB };
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (bitmap)
    {
        HGDIOBJ old = SelectObject(memory, bitmap);
        ok = BitBlt(memory, 0, 0, width, height, screen, origin.x + area.left, origin.y + area.top, SRCCOPY | CAPTUREBLT);
        GdiFlush();
        if (ok)
            bgra.assign(static_cast<uint8_t*>(bits), static_cast<uint8_t*>(bits) + static_cast<size_t>(width) * height * 4);
        SelectObject(memory, old);
        DeleteObject(bitmap);
    }
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return ok;
}

struct Reader
{
    std::thread thread;
    std::atomic<bool> stop = false;
    std::atomic<bool> on = false;
    std::atomic<uint64_t> window = 0;
    std::mutex mutex;
    std::vector<std::string> found; // maps whose banner appeared, for the main thread
} reader;

// About once a second while the game is in front. Each banner is told once, when it first shows in a round.
void ReadLoop()
{
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    ocr::OcrEngine engine{ nullptr };
    try
    {
        engine = MakeEngine();
    }
    catch (const winrt::hresult_error&)
    {
    }
    if (!engine)
        Log(LogLevel::Warning, "Windows has no text recognition for English or your language, so the map isn't detected.");
    std::string last;
    double lastSeen = -1e9;
    while (engine && !reader.stop)
    {
        for (int i = 0; i < 10 && !reader.stop; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        const HWND window = reinterpret_cast<HWND>(reader.window.load());
        if (reader.stop || !reader.on || !window)
            continue;
        std::vector<uint8_t> bgra;
        int width = 0, height = 0;
        if (!GrabBanner(window, bgra, width, height))
            continue;
        std::string text, map;
        try
        {
            map = Recognize(engine, std::move(bgra), width, height, text);
        }
        catch (const winrt::hresult_error& e)
        {
            Log(LogLevel::Warning, "Text recognition failed: %s", winrt::to_string(e.message()).c_str());
        }
        const double now = Seconds();
        if (map.empty())
            continue;
        if (map != last || now - lastSeen > kSameRound)
        {
            std::lock_guard lock(reader.mutex);
            reader.found.push_back(map);
        }
        last = map;
        lastSeen = now;
    }
    winrt::uninit_apartment();
}

// The callouts window

enum Action
{
    kPrevious = 1,
    kNext,
    kSmaller,
    kBigger,
    kClose,
    kMenu,
    kVariant = 100, // and the version's index after it
};

struct Button
{
    RECT box;
    int action;
    std::wstring label;
};

struct Window
{
    HWND hwnd = nullptr;
    HFONT title = nullptr;
    HFONT text = nullptr;
    HFONT glyphs = nullptr;
    int dpi = 96;
    // The picture at the size it is drawn.
    std::vector<uint8_t> picture;
    int pictureWidth = 0;
    int pictureHeight = 0;
    std::string pictureKey;
    bool asking = false;
    double askUntil = 0;
    int shownSecond = -1;
    std::vector<Button> buttons;
    int hover = -1;
    bool dragging = false;
    POINT dragFrom{};
    RECT dragStart{};
    bool shown = false;
    double checked = 0;
    double redrawn = 0;
} window;

int S(int value)
{
    return MulDiv(value, window.dpi, 96);
}

std::wstring Wide(const std::string& text)
{
    std::wstring wide(MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, wide.data(), static_cast<int>(wide.size()));
    if (!wide.empty())
        wide.pop_back();
    return wide;
}

const Map& CurrentMap()
{
    return Maps()[config.map];
}

std::string CurrentName()
{
    const Map& map = CurrentMap();
    const std::string label = Label(map, static_cast<size_t>(config.variant));
    return label.empty() ? map.name : map.name + " " + label;
}

constexpr int kHeader = 30;
constexpr int kPicker = 66;

// Reads the picture again when the map or the size changed. A missing file leaves it empty.
void LoadPicture()
{
    const int width = S(config.width);
    const std::string key = CurrentMap().variants[config.variant].file + "@" + std::to_string(width);
    if (key == window.pictureKey)
        return;
    window.pictureKey = key;
    window.picture.clear();
    window.pictureWidth = width;
    window.pictureHeight = width * 3 / 4;
    const fs::path path = DataDirectory() / "callouts" / CurrentMap().variants[config.variant].file;
    int w = 0, h = 0, channels = 0;
    stbi_uc* pixels = stbi_load(path.string().c_str(), &w, &h, &channels, 4);
    if (!pixels)
    {
        Log(LogLevel::Warning, "Could not read the callout picture %s.", path.string().c_str());
        return;
    }
    window.pictureHeight = std::max(1, width * h / w);
    window.picture.resize(static_cast<size_t>(width) * window.pictureHeight * 4);
    stbir_resize_uint8_srgb(pixels, w, h, 0, window.picture.data(), width, window.pictureHeight, 0, STBIR_RGBA);
    stbi_image_free(pixels);
    for (size_t i = 0; i < window.picture.size(); i += 4)
        std::swap(window.picture[i], window.picture[i + 2]);
}

void Layout()
{
    if (!window.hwnd)
        return;
    window.dpi = static_cast<int>(GetDpiForWindow(window.hwnd));
    LoadPicture();
    const int width = window.pictureWidth;
    const int height = S(kHeader) + window.pictureHeight + (window.asking ? S(kPicker) : 0);
    window.buttons.clear();
    const int size = S(26), gap = S(2), top = (S(kHeader) - size) / 2;
    int x = width - S(4) - size;
    for (const auto& [action, label] : { std::pair{ kClose, L"\u00D7" }, std::pair{ kBigger, L"+" }, std::pair{ kSmaller, L"\u2212" },
                                         std::pair{ kNext, L"\u203A" }, std::pair{ kPrevious, L"\u2039" }, std::pair{ kMenu, L"\u22EF" } })
    {
        window.buttons.push_back({ { x, top, x + size, top + size }, action, label });
        x -= size + gap;
    }
    if (window.asking)
    {
        const Map& map = CurrentMap();
        const int y = S(kHeader) + window.pictureHeight + S(30);
        int bx = S(10);
        for (size_t i = 0; i < map.variants.size(); ++i)
        {
            window.buttons.push_back({ { bx, y, bx + S(40), y + S(28) }, kVariant + static_cast<int>(i), Wide(Label(map, i)) });
            bx += S(46);
        }
    }

    if (config.x == INT_MIN)
    {
        MONITORINFO monitor{ sizeof(monitor) };
        GetMonitorInfoW(MonitorFromWindow(overlay, MONITOR_DEFAULTTOPRIMARY), &monitor);
        config.x = monitor.rcWork.right - width - S(24);
        config.y = monitor.rcWork.top + S(80);
    }
    // Back onto a screen, such as after one was unplugged.
    RECT box{ config.x, config.y, config.x + width, config.y + S(kHeader) };
    MONITORINFO monitor{ sizeof(monitor) };
    GetMonitorInfoW(MonitorFromRect(&box, MONITOR_DEFAULTTONEAREST), &monitor);
    config.x = std::clamp<int>(config.x, monitor.rcWork.left, std::max<int>(monitor.rcWork.left, monitor.rcWork.right - width));
    config.y = std::clamp<int>(config.y, monitor.rcWork.top, std::max<int>(monitor.rcWork.top, monitor.rcWork.bottom - S(kHeader)));
    SetWindowPos(window.hwnd, nullptr, config.x, config.y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(window.hwnd, nullptr, FALSE);
}

void Fill(HDC dc, const RECT& box, COLORREF color)
{
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &box, brush);
    DeleteObject(brush);
}

void RoundBox(HDC dc, const RECT& box, COLORREF fill, COLORREF edge)
{
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, edge);
    HGDIOBJ oldBrush = SelectObject(dc, brush), oldPen = SelectObject(dc, pen);
    RoundRect(dc, box.left, box.top, box.right, box.bottom, S(8), S(8));
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
}

void Text(HDC dc, const std::wstring& text, RECT box, HFONT font, COLORREF color, UINT format)
{
    SelectObject(dc, font);
    SetTextColor(dc, color);
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &box, format | DT_SINGLELINE | DT_NOPREFIX);
}

void Paint(HWND hwnd)
{
    PAINTSTRUCT paint;
    HDC target = BeginPaint(hwnd, &paint);
    RECT client;
    GetClientRect(hwnd, &client);
    HDC dc = CreateCompatibleDC(target);
    HBITMAP canvas = CreateCompatibleBitmap(target, client.right, client.bottom);
    HGDIOBJ old = SelectObject(dc, canvas);
    SetBkMode(dc, TRANSPARENT);

    const COLORREF background = RGB(18, 20, 24), muted = RGB(160, 165, 175), white = RGB(240, 240, 240), red = RGB(170, 24, 36);
    Fill(dc, client, background);
    const int header = S(kHeader);
    Text(dc, Wide(CurrentName()), { S(10), 0, window.buttons.size() < 6 ? client.right : window.buttons[5].box.left - S(4), header }, window.title,
         white, DT_VCENTER | DT_END_ELLIPSIS);

    const RECT pictureBox{ 0, header, window.pictureWidth, header + window.pictureHeight };
    if (!window.picture.empty())
    {
        BITMAPINFO info{};
        info.bmiHeader = { sizeof(BITMAPINFOHEADER), window.pictureWidth, -window.pictureHeight, 1, 32, BI_RGB };
        SetDIBitsToDevice(dc, 0, header, window.pictureWidth, window.pictureHeight, 0, 0, 0, window.pictureHeight, window.picture.data(), &info,
                          DIB_RGB_COLORS);
    }
    else
        Text(dc, L"Picture missing from the callouts folder", pictureBox, window.text, muted, DT_CENTER | DT_VCENTER);

    if (window.asking)
    {
        const RECT box{ 0, pictureBox.bottom, client.right, client.bottom };
        Fill(dc, box, RGB(32, 18, 22));
        const int left = std::max(0, static_cast<int>(std::ceil(window.askUntil - Seconds())));
        const std::wstring usual = Wide(Label(CurrentMap(), 0));
        Text(dc, L"Which version is it?", { S(10), box.top + S(6), client.right - S(10), box.top + S(26) }, window.title, white, DT_LEFT);
        Text(dc, L"Stays on " + usual + L" in " + std::to_wstring(left) + L"s", { S(10), box.top + S(30), client.right - S(10), box.top + S(58) }, window.text,
             muted, DT_RIGHT | DT_VCENTER);
    }

    for (size_t i = 0; i < window.buttons.size(); ++i)
    {
        const Button& button = window.buttons[i];
        const bool variant = button.action >= kVariant;
        const bool current = variant && button.action - kVariant == config.variant;
        const bool hot = static_cast<int>(i) == window.hover;
        if (variant)
            RoundBox(dc, button.box, current ? red : hot ? RGB(60, 64, 72) : RGB(40, 43, 50), current ? RGB(220, 60, 70) : RGB(70, 74, 82));
        else if (hot)
            RoundBox(dc, button.box, RGB(48, 52, 60), RGB(48, 52, 60));
        Text(dc, button.label, button.box, variant ? window.title : window.glyphs, hot || current ? white : muted, DT_CENTER | DT_VCENTER);
    }
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(50, 54, 62));
    HGDIOBJ oldPen = SelectObject(dc, pen);
    SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, 0, 0, client.right, client.bottom);
    SelectObject(dc, oldPen);
    DeleteObject(pen);

    BitBlt(target, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(canvas);
    DeleteDC(dc);
    EndPaint(hwnd, &paint);
}

bool Above(HWND upper, HWND lower);

// Several times a second: back above the effects window and any other window on top that covers it, and drawn again
// once a second, as moving it or turning it off and on did when it went missing.
void KeepOnTop()
{
    const double now = Seconds();
    if (now - window.checked < 0.25)
        return;
    window.checked = now;
    const bool covered = (overlay && Above(overlay, window.hwnd)) || !(GetWindowLongPtrW(window.hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST);
    if (covered)
        SetWindowPos(window.hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (covered || now - window.redrawn >= 1)
    {
        window.redrawn = now;
        RedrawWindow(window.hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_FRAME);
    }
}

void ShowMap(int map, int variant, bool ask)
{
    config.map = map;
    config.variant = variant;
    window.asking = ask && Maps()[map].variants.size() > 1;
    window.askUntil = Seconds() + kAskSeconds;
    SaveConfig();
    Layout();
}

// Pictures people added, one line each: the map's name, the version's label and the file, between bars.
fs::path AddedList()
{
    return DataDirectory() / "callouts" / "custom" / "maps.txt";
}

void SaveAdded()
{
    std::string text;
    for (const Map& map : maps)
        for (const Variant& variant : map.variants)
            if (variant.added)
                text += map.name + "|" + variant.label + "|" + variant.file + "\n";
    std::error_code error;
    fs::create_directories(AddedList().parent_path(), error);
    if (!WriteFile(AddedList(), text))
        Report(LogLevel::Warning, "Could not save the list of added callout pictures.");
}

// Adds a picture as a version of a map, or as a new map when none has that name.
void AddVariant(const std::string& name, std::string label, const std::string& file, bool added)
{
    std::lock_guard lock(mapsMutex);
    const int found = FindMap(name);
    if (found < 0)
    {
        maps.push_back({ name, "", { { label, file, added } } });
        return;
    }
    maps[static_cast<size_t>(found)].variants.push_back({ std::move(label), file, added });
}

void LoadAdded()
{
    std::ifstream list(AddedList());
    for (std::string line; std::getline(list, line);)
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const size_t a = line.find('|'), b = a == std::string::npos ? a : line.find('|', a + 1);
        if (b != std::string::npos && a > 0)
            AddVariant(line.substr(0, a), line.substr(a + 1, b - a - 1), line.substr(b + 1), true);
    }
}

std::string SafeName(std::string name)
{
    for (char& c : name)
        if (strchr("<>:\"/\\|?*", c) || static_cast<unsigned char>(c) < 32)
            c = '_';
    return name.empty() ? "Map" : name;
}

// The next free number for a version, after the map's own: 2 for a map with one picture, 4 after 1 and 3.
std::string NextLabel(const Map& map)
{
    int most = 0;
    for (size_t i = 0; i < map.variants.size(); ++i)
        most = std::max(most, atoi(Label(map, i).c_str()));
    return std::to_string(std::max<int>(most, static_cast<int>(map.variants.size())) + 1);
}

// Copies a picture into the callouts folder and adds it. toMap is empty for a new map named after the file.
void AddPicture(const std::string& toMap, const fs::path& source)
{
    int width = 0, height = 0, channels = 0;
    if (!stbi_info(source.string().c_str(), &width, &height, &channels))
    {
        Report(LogLevel::Warning, "%s isn't a picture VD Suite can show. Use a PNG or JPG.", source.filename().string().c_str());
        return;
    }
    const std::string name = toMap.empty() ? source.stem().string() : toMap;
    const int existing = FindMap(name);
    const std::string label = existing < 0 ? std::string() : NextLabel(maps[static_cast<size_t>(existing)]);
    const fs::path folder = DataDirectory() / "callouts" / "custom";
    std::error_code error;
    fs::create_directories(folder, error);
    const std::string base = SafeName(label.empty() ? name : name + " " + label);
    fs::path target = folder / (base + source.extension().string());
    for (int n = 2; fs::exists(target, error); ++n)
        target = folder / (base + " (" + std::to_string(n) + ")" + source.extension().string());
    if (!fs::copy_file(source, target, error))
    {
        Report(LogLevel::Warning, "Could not copy %s: %s", source.filename().string().c_str(), error.message().c_str());
        return;
    }
    AddVariant(name, label, "custom/" + target.filename().string(), true);
    SaveAdded();
    const int map = FindMap(name);
    Log(LogLevel::Info, "Added the callout picture %s to %s.", target.filename().string().c_str(), name.c_str());
    ShowMap(map, static_cast<int>(maps[static_cast<size_t>(map)].variants.size()) - 1, false);
}

void RemoveCurrent()
{
    Map& map = maps[static_cast<size_t>(config.map)];
    const Variant gone = map.variants[static_cast<size_t>(config.variant)];
    if (!gone.added)
        return;
    {
        std::lock_guard lock(mapsMutex);
        map.variants.erase(map.variants.begin() + config.variant);
        if (map.variants.empty())
            maps.erase(maps.begin() + config.map);
    }
    std::error_code error;
    fs::remove(DataDirectory() / "callouts" / gone.file, error);
    SaveAdded();
    ShowMap(std::min<int>(config.map, static_cast<int>(maps.size()) - 1), 0, false);
}

// The file pickers run on threads of their own, so the effects keep drawing while one is open.
struct Pick
{
    std::string toMap;
    fs::path file;
};
std::mutex picksMutex;
std::vector<Pick> picks;
std::atomic<bool> picking = false;

void PickPicture(std::string toMap)
{
    if (picking.exchange(true))
        return;
    std::thread([toMap = std::move(toMap), owner = window.hwnd] {
        wchar_t file[MAX_PATH] = L"";
        OPENFILENAMEW dialog{ sizeof(dialog) };
        dialog.hwndOwner = owner;
        dialog.lpstrFilter = L"Pictures (PNG, JPG, BMP)\0*.png;*.jpg;*.jpeg;*.bmp\0";
        dialog.lpstrFile = file;
        dialog.nMaxFile = MAX_PATH;
        const std::wstring title = toMap.empty() ? L"Add a map: its picture's file name becomes the map's name" : L"Add a version of " + Wide(toMap);
        dialog.lpstrTitle = title.c_str();
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (GetOpenFileNameW(&dialog))
        {
            std::lock_guard lock(picksMutex);
            picks.push_back({ toMap, fs::path(file) });
        }
        picking = false;
    }).detach();
}

void ShowMenu()
{
    enum
    {
        kAddMap = 1,
        kAddVersion,
        kRemove,
    };
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, kAddMap, L"Add a map...");
    AppendMenuW(menu, MF_STRING, kAddVersion, (L"Add a version of " + Wide(CurrentMap().name) + L"...").c_str());
    if (CurrentMap().variants[static_cast<size_t>(config.variant)].added)
    {
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, kRemove, (L"Remove " + Wide(CurrentName())).c_str());
    }
    const Button& button = window.buttons[5];
    POINT at{ button.box.left, button.box.bottom };
    ClientToScreen(window.hwnd, &at);
    // Without this the menu stays open after a click elsewhere.
    SetForegroundWindow(window.hwnd);
    const int chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY, at.x, at.y, 0, window.hwnd, nullptr);
    PostMessageW(window.hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
    if (chosen == kAddMap)
        PickPicture({});
    else if (chosen == kAddVersion)
        PickPicture(CurrentMap().name);
    else if (chosen == kRemove)
        RemoveCurrent();
}

void Act(int action)
{
    switch (action)
    {
    case kPrevious: StepMap(-1); break;
    case kNext: StepMap(1); break;
    case kSmaller:
    case kBigger:
        config.width = std::clamp(config.width + (action == kBigger ? 40 : -40), 200, 900);
        SaveConfig();
        Layout();
        break;
    case kClose: SetCalloutsOn(false); break;
    case kMenu: ShowMenu(); break;
    default:
        if (action >= kVariant)
            ShowMap(config.map, action - kVariant, false);
        break;
    }
}

int ButtonAt(POINT point)
{
    for (size_t i = 0; i < window.buttons.size(); ++i)
        if (PtInRect(&window.buttons[i].box, point))
            return static_cast<int>(i);
    return -1;
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    // Clicks never take focus from the game, which would turn its effects off.
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_PAINT: Paint(hwnd); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_DPICHANGED: Layout(); return 0;
    case WM_LBUTTONDOWN:
    {
        const POINT point{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (const int button = ButtonAt(point); button >= 0)
        {
            Act(window.buttons[static_cast<size_t>(button)].action);
            return 0;
        }
        window.dragging = true;
        GetCursorPos(&window.dragFrom);
        GetWindowRect(hwnd, &window.dragStart);
        SetCapture(hwnd);
        return 0;
    }
    case WM_MOUSEMOVE:
    {
        if (window.dragging)
        {
            POINT now;
            GetCursorPos(&now);
            SetWindowPos(hwnd, nullptr, window.dragStart.left + now.x - window.dragFrom.x, window.dragStart.top + now.y - window.dragFrom.y, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        TRACKMOUSEEVENT track{ sizeof(track), TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&track);
        const int hover = ButtonAt({ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) });
        if (hover != window.hover)
        {
            window.hover = hover;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        window.hover = -1;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_LBUTTONUP:
        if (window.dragging)
        {
            window.dragging = false;
            ReleaseCapture();
            RECT box;
            GetWindowRect(hwnd, &box);
            config.x = box.left;
            config.y = box.top;
            SaveConfig();
        }
        return 0;
    // The wheel changes how see-through it is.
    case WM_MOUSEWHEEL:
        config.opacity = std::clamp(config.opacity + (GET_WHEEL_DELTA_WPARAM(wParam) > 0 ? 5 : -5), 30, 100);
        SetLayeredWindowAttributes(hwnd, 0, static_cast<BYTE>(config.opacity * 255 / 100), LWA_ALPHA);
        SaveConfig();
        return 0;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

void CreateCalloutsWindow()
{
    WNDCLASSEXW windowClass{ sizeof(windowClass) };
    windowClass.lpfnWndProc = WindowProc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    windowClass.lpszClassName = L"VDCallouts";
    RegisterClassExW(&windowClass);
    // A window of its own, like the timer's. Owned by the effects window it sometimes stopped being drawn while it still
    // took clicks. KeepOnTop keeps it above the effects window instead.
    window.hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, L"VDCallouts", L"Callouts", WS_POPUP, 0, 0, 100,
                                  100, nullptr, nullptr, windowClass.hInstance, nullptr);
    if (!window.hwnd)
    {
        Log(LogLevel::Warning, "Could not open the callouts window (error %lu).", GetLastError());
        return;
    }
    SetLayeredWindowAttributes(window.hwnd, 0, static_cast<BYTE>(config.opacity * 255 / 100), LWA_ALPHA);
    window.dpi = static_cast<int>(GetDpiForWindow(window.hwnd));
    const auto font = [](int size, int weight, const wchar_t* face) {
        return CreateFontW(-S(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH, face);
    };
    window.title = font(14, FW_SEMIBOLD, L"Segoe UI");
    window.text = font(12, FW_NORMAL, L"Segoe UI");
    window.glyphs = font(18, FW_SEMIBOLD, L"Segoe UI");
    Layout();
}

// The 1v1 timer, a program of its own beside this one

struct Timer
{
    PROCESS_INFORMATION process{};
    double raised = 0;
} timer;

fs::path TimerExe()
{
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    return fs::path(self).parent_path() / "VD 1v1s" / "VD 1v1s.exe";
}

bool TimerRunning()
{
    return timer.process.hProcess && WaitForSingleObject(timer.process.hProcess, 0) == WAIT_TIMEOUT;
}

void ForTimerWindows(const std::function<void(HWND)>& each)
{
    struct Search
    {
        DWORD pid;
        const std::function<void(HWND)>* each;
    } search{ timer.process.dwProcessId, &each };
    EnumWindows(
        [](HWND hwnd, LPARAM data) -> BOOL {
            const Search& search = *reinterpret_cast<Search*>(data);
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            if (pid == search.pid && IsWindowVisible(hwnd))
                (*search.each)(hwnd);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
}

void StartTimer()
{
    if (TimerRunning() || !TimerAvailable())
        return;
    if (timer.process.hProcess)
        CloseHandle(timer.process.hProcess);
    timer.process = {};
    const fs::path exe = TimerExe();
    std::wstring command = L"\"" + exe.wstring() + L"\"";
    STARTUPINFOW startup{ sizeof(startup) };
    if (CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, exe.parent_path().c_str(), &startup, &timer.process))
    {
        CloseHandle(timer.process.hThread);
        timer.process.hThread = nullptr;
        Log(LogLevel::Info, "Started the 1v1 timer.");
    }
    else
    {
        timer.process = {};
        Report(LogLevel::Warning, "Could not start the 1v1 timer (error %lu).", GetLastError());
    }
}

void StopTimer()
{
    if (TimerRunning())
    {
        // As its own close does, so it saves first.
        ForTimerWindows([](HWND hwnd) { PostMessageW(hwnd, WM_CLOSE, 0, 0); });
        if (WaitForSingleObject(timer.process.hProcess, 3000) == WAIT_TIMEOUT)
            TerminateProcess(timer.process.hProcess, 0);
    }
    if (timer.process.hProcess)
        CloseHandle(timer.process.hProcess);
    timer.process = {};
}

bool Above(HWND upper, HWND lower)
{
    for (HWND hwnd = GetWindow(lower, GW_HWNDPREV); hwnd; hwnd = GetWindow(hwnd, GW_HWNDPREV))
        if (hwnd == upper)
            return true;
    return false;
}

// The effects window comes back on top whenever the game is in front, so the timer is put above it again.
void RaiseTimer()
{
    if (!TimerRunning() || Seconds() - timer.raised < 0.25)
        return;
    timer.raised = Seconds();
    ForTimerWindows([](HWND hwnd) {
        if (overlay && Above(overlay, hwnd))
            SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    });
}
} // namespace

void Init(GLFWwindow* overlayWindow, Hooks given)
{
    hooks = std::move(given);
    overlay = glfwGetWin32Window(overlayWindow);
    LoadAdded();
    LoadConfig();
    CreateCalloutsWindow();
    reader.on = config.detect;
    reader.thread = std::thread(ReadLoop);
    if (config.timer)
        StartTimer();
}

void Update()
{
    reader.window = hooks.gameWindow ? hooks.gameWindow() : 0;
    std::vector<Pick> picked;
    {
        std::lock_guard lock(picksMutex);
        picked.swap(picks);
    }
    for (const Pick& pick : picked)
        AddPicture(pick.toMap, pick.file);
    std::vector<std::string> found;
    {
        std::lock_guard lock(reader.mutex);
        found.swap(reader.found);
    }
    for (const std::string& name : found)
    {
        const int map = FindMap(name);
        if (map < 0)
            continue;
        Log(LogLevel::Info, "Map detected: %s.", Maps()[static_cast<size_t>(map)].name.c_str());
        ShowMap(map, 0, true);
        if (hooks.mapFound)
            hooks.mapFound(Maps()[static_cast<size_t>(map)].name, Maps()[static_cast<size_t>(map)].preset);
    }
    if (window.hwnd)
    {
        // Kept up while its own file picker is open, which takes the game's focus.
        const bool want = config.callouts && ((hooks.visible && hooks.visible()) || picking);
        // Windows can hide it without telling, so what it says counts, not what was last asked.
        if (want != window.shown || (want && !IsWindowVisible(window.hwnd)))
        {
            if (want)
                SetWindowPos(window.hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            else
                ShowWindow(window.hwnd, SW_HIDE);
            window.shown = want;
        }
        if (want)
            KeepOnTop();
        if (window.asking)
        {
            const double left = window.askUntil - Seconds();
            if (left <= 0)
            {
                window.asking = false;
                Layout();
            }
            else if (static_cast<int>(left) != window.shownSecond)
            {
                window.shownSecond = static_cast<int>(left);
                InvalidateRect(window.hwnd, nullptr, FALSE);
            }
        }
    }
    // Closed from its own window: its switch and the menu's button turn off too.
    if (config.timer && timer.process.hProcess && !TimerRunning())
    {
        CloseHandle(timer.process.hProcess);
        timer.process = {};
        config.timer = false;
        SaveConfig();
    }
    RaiseTimer();
}

void Shutdown()
{
    reader.stop = true;
    if (reader.thread.joinable())
        reader.thread.join();
    StopTimer();
    if (window.hwnd)
        DestroyWindow(window.hwnd);
    for (HFONT font : { window.title, window.text, window.glyphs })
        if (font)
            DeleteObject(font);
    window = {};
}

bool CalloutsOn()
{
    return config.callouts;
}

void SetCalloutsOn(bool on)
{
    config.callouts = on;
    SaveConfig();
}

bool DetectOn()
{
    return config.detect;
}

void SetDetectOn(bool on)
{
    config.detect = on;
    reader.on = on;
    SaveConfig();
}

bool TimerAvailable()
{
    std::error_code error;
    return fs::exists(TimerExe(), error);
}

bool TimerOn()
{
    return config.timer;
}

void SetTimerOn(bool on)
{
    config.timer = on;
    SaveConfig();
    on ? StartTimer() : StopTimer();
}

void StepMap(int step)
{
    std::vector<std::pair<int, int>> all;
    for (size_t m = 0; m < Maps().size(); ++m)
        for (size_t v = 0; v < Maps()[m].variants.size(); ++v)
            all.emplace_back(static_cast<int>(m), static_cast<int>(v));
    const auto at = std::find(all.begin(), all.end(), std::pair{ config.map, config.variant });
    const int index = at == all.end() ? 0 : static_cast<int>(at - all.begin());
    const auto& [map, variant] = all[static_cast<size_t>((index + step + static_cast<int>(all.size())) % static_cast<int>(all.size()))];
    ShowMap(map, variant, false);
}

std::string ReadMapName(const fs::path& image, std::string& text)
{
    std::string name;
    std::thread([&] {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        int width = 0, height = 0, channels = 0;
        if (stbi_uc* pixels = stbi_load(image.string().c_str(), &width, &height, &channels, 4))
        {
            const RECT area = BannerArea(width, height);
            const int w = area.right - area.left, h = area.bottom - area.top;
            std::vector<uint8_t> bgra(static_cast<size_t>(w) * h * 4);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const stbi_uc* from = pixels + (static_cast<size_t>(area.top + y) * width + area.left + x) * 4;
                    uint8_t* to = bgra.data() + (static_cast<size_t>(y) * w + x) * 4;
                    to[0] = from[2], to[1] = from[1], to[2] = from[0], to[3] = 255;
                }
            stbi_image_free(pixels);
            if (const ocr::OcrEngine engine = MakeEngine())
                name = Recognize(engine, std::move(bgra), w, h, text);
        }
        winrt::uninit_apartment();
    }).join();
    return name;
}
} // namespace vd
