#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

struct GLFWwindow;

// The tools for Violence District next to the effects: callouts, the map read from the game's banner, and the
// 1v1 timer. Windows only.
namespace vd
{
struct Hooks
{
    // Whether the effects window shows over the game while it is in front, which the callouts follow.
    std::function<bool()> visible;
    // The game's window while it is in front, or 0. The map's name is read from it.
    std::function<uint64_t()> gameWindow;
    // A map's banner was read at the start of a round. preset is the file name of its preset, or empty.
    std::function<void(const std::string& map, const std::string& preset)> mapFound;
};

void Init(GLFWwindow* overlay, Hooks hooks);
// Once per pass of the main loop.
void Update();
void Shutdown();

bool CalloutsOn();
void SetCalloutsOn(bool on);
bool DetectOn();
void SetDetectOn(bool on);
// Whether the 1v1 timer was installed, and whether it opens with the app.
bool TimerAvailable();
bool TimerOn();
void SetTimerOn(bool on);

// The next or previous callout picture, from a shortcut.
void StepMap(int step);

// For --read-map: the map an image's banner names, or empty, after the text that was read.
std::string ReadMapName(const std::filesystem::path& image, std::string& text);
} // namespace vd
