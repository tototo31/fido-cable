#pragma once

#include <string>

namespace fido {

// CTAP authenticatorClientPIN via the python-fido2 helper.
// The PIN is written to the helper stdin and wiped here. It is not put on argv.
bool key_pin_retries(const std::string& hidraw_path, int& retries, std::string& error);
bool key_set_pin(const std::string& hidraw_path, const std::string& pin, std::string& error);
bool key_change_pin(const std::string& hidraw_path,
                    const std::string& current_pin,
                    const std::string& new_pin,
                    std::string& error);

} // namespace fido
