#pragma once

#include <string>
#include <optional>

#include "src/driver.hpp"
#include "nlohmann/json.hpp"

// One line goes in as a std::string_view, and a std::optional<BoardFeedback> comes out: 
//  the struct when the line is a feedback, nothing otherwise.
// It gets one whole line with the newline already removed. 
// Splitting is tick()'s job. The reader never sees half a line.
std::optional<BoardFeedback> parse_feedback(std::string_view bytes);