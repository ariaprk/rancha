#pragma once
// SHA-1 of a piece of text, as 40 lower-case hex digits (like Node's createHash('sha1').digest('hex')).
// Only used to name cached automatic covers, never for security.
#include <string>
#include <string_view>

namespace rancha {

std::string sha1Hex(std::string_view data);

}  // namespace rancha
