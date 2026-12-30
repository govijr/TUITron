#pragma once
#include <string>

#include "tuitron/node.hpp"
#include "tuitron/theme.hpp"

namespace tuitron {

// Headings, lists, code blocks, bold and inline code. Text that is still arriving is
// shown as it would look if it ended there.
Node markdown(const std::string& source, const Look& look);

}  // namespace tuitron
