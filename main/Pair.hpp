// SPDX-License-Identifier: MIT
#pragma once
#include "qrcodegen.h"
#include <cstdint>

namespace blue {
// The AP, QR and manual display use the same case-sensitive value.
// The one-time LAN PIN and each browser token are generated independently.
inline constexpr char hotspotKey[]="fuguang1";
static_assert(sizeof(hotspotKey)==9);
class Pair {
  public:
    bool prepare(const char* ap);
    void paint(uint16_t* frame) const;
    bool prepareLan(const char* ip, const char* pin);
    void paintLan(uint16_t* frame) const;
  private:
    char ip_[16]{}, pin_[9]{};
    uint8_t lan_[qrcodegen_BUFFER_LEN_FOR_VERSION(3)]{};
    char name_[16]{};
    uint8_t code_[qrcodegen_BUFFER_LEN_FOR_VERSION(4)]{};
};
} // namespace blue
