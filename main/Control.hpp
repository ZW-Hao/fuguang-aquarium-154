// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <cstdint>

namespace blue {
struct Home {
    char ssid[33]{};
    char password[64]{};
    bool valid() const;
};
enum class Link { Off, Connecting, Connected, Failed };
enum class Issue : uint8_t {
    None, Missing, Auth, Weak, Security, Full, Dhcp, Timeout, Driver, Other
};
struct Settings {
    Issue issue=Issue::None;
    int hue=0;
    Home home;
    bool wlan=true;
    char ap[16]{},token[33]{},ip[16]{};
    Link link=Link::Off;
};
// The HTTP task holds the settings lock. Driver calls commit before publication.
struct Driver {
    virtual bool saveHue(int hue)=0;
    virtual bool saveHome(const Home& next)=0;
};
struct Reply { int status; const char* error; };
constexpr size_t maxBody=512;
Reply update(Settings& s, Driver& driver, const char* path, const char* auth,
             const char* json, size_t bytes);
bool encodeState(const Settings& s, char* out, int length, bool lan);
} // namespace blue
