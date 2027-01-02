#pragma once

#include "SettingsService.h"

namespace cyborg {

// Sets of settings for how much the watch gives away. Custom stands for any other combination.
enum class PrivacyLevel : uint8_t { Open, Balanced, Strict, Custom };

void applyPrivacy(SystemSettings& settings, PrivacyLevel level);
PrivacyLevel privacyOf(const SystemSettings& settings);

}  // namespace cyborg
