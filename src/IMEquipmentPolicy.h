#pragma once
#include <cstdint>

namespace TMS::IM {
    inline constexpr std::uint32_t kProtectedArmorSlots = (1u << (41 - 30)) | (1u << (50 - 30)) | (1u << (52 - 30));
}
