#pragma once

#include <filesystem>
#include <vector>

#include "knit/retained/Retained.hpp"

namespace demo {

/// Loads the demo UI from `markup` (structure; it pulls in demo.css for the look) into the
/// document root and wires the behaviour in C++. Returns markup and style problems.
std::vector<knit::retained::Diagnostic> build(knit::retained::Document& doc, const std::filesystem::path& markup);

} // namespace demo
