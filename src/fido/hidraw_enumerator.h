#pragma once

#include "types.h"

#include <string>
#include <vector>

namespace fido {

std::vector<HidDeviceInfo> enumerate_fido_hidraw_devices(bool include_mock_when_empty = true);

} // namespace fido
