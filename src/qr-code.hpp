#pragma once

#include <string>
#include <vector>

/* A QR code (byte mode, low error correction, versions 1 to 10) for a short address.
 * Returns the modules row by row, true being dark; empty if the text is too long. */
std::vector<std::vector<bool>> neraQrModules(const std::string &text);
