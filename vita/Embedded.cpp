#include "core/Embedded.h"

// Nothing is built in: vitaGL's shaders are in RendererGl.cpp, and the Vita needs no window icon.
std::span<const uint8_t> Mdk::Embedded::Find(std::string_view) { return {}; }
