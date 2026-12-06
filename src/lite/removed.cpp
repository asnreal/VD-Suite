// VD Suite has no add-ons, downloads, updates or Discord status. Unishade's other code still asks for them in a few
// places, and gets these, which do nothing. So no code that opens a connection or loads another program's DLL is built.

#include "addons/addons.h"
#include "net/update.h"
#include "setup/setup.h"

struct Addons::Library
{
};
struct Addons::Exchange
{
};
struct Addons::Look
{
};

Addons::Addons() = default;
Addons::~Addons() = default;
void Addons::Init(fx::Runtime&, AddonHost&) {}
void Addons::Shutdown() {}
void Addons::Scan() {}
void Addons::Update() {}
bool Addons::ChangesPicture(const Addon&) const { return false; }
bool Addons::HasControls(const Addon&) const { return false; }
const std::vector<Addons::Control>& Addons::Controls(const std::string&)
{
    static const std::vector<Control> none;
    return none;
}
void Addons::UseControl(const std::string&, size_t, const float*) {}
void Addons::Draw(UnishadeDraw&) {}
bool Addons::ReadsKeys() const { return false; }
void Addons::Tell(UnishadeEventType, uint32_t, const std::string&) {}
void Addons::SetBypassed(const std::string&, bool) {}
void Addons::Approve(const std::string&, bool) {}
void Addons::SetEnabled(const std::string&, bool) {}
void Addons::Pause(const std::string&) {}
void Addons::Resume(const std::string&) {}
bool Addons::Loaded(const std::string&) const { return false; }
void Addons::SetSetting(const std::string&, size_t, const float*, bool) {}
std::vector<std::string> Addons::Missing() const { return {}; }
void Addons::LookForOfficial(const std::function<void()>&, const std::function<std::string(const std::string&)>&) {}
std::string Addons::FolderOf(const Official&) const { return {}; }
void Addons::Install(const Official&, const std::string&, const std::atomic<bool>&, const std::function<void(size_t, uint64_t, uint64_t)>&) {}
// False has the effects drawn the usual way.
bool Addons::Frame(Surface&, const fx::Runtime::Source&, uint64_t) { return false; }

EffectSetup::~EffectSetup() = default;
void EffectSetup::Start() {}
void EffectSetup::Cancel() {}
EffectSetup::State EffectSetup::Read() const { return {}; }
bool EffectSetup::TakeFinished() { return false; }

void CheckForUpdate() {}
Update AvailableUpdate() { return {}; }
void InstallUpdate() {}
void CancelUpdate() {}
UpdateInstall InstallingUpdate() { return {}; }
