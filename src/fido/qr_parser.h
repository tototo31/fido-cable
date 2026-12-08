#pragma once

#include "types.h"

#include <string>

namespace fido {

bool parse_fido_qr_uri(const std::string& uri, QrPayload& out, std::string& error);

// Sample URI for desktop testing (synthetic, not a live browser session).
std::string sample_fido_qr_uri();

} // namespace fido
