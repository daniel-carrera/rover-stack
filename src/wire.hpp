#pragma once

#include <string>
#include <optional>
#include <cmath>

#include "nlohmann/json.hpp"

// One parsed feedback line
// Fourteen fields in the spec. two here until the parser exists
struct BoardFeedback{
    double L;
    double R;
};

// One parsed drive command
struct DriveCommand{
    int T;
    double L;
    double R;
};

// One line goes in as a std::string_view, and a std::optional<BoardFeedback> comes out: 
//  the struct when the line is a feedback, nothing otherwise.
// It gets one whole line with the newline already removed. 
// Splitting is tick()'s job. The reader never sees half a line.
std::optional<BoardFeedback> parse_feedback(std::string_view bytes);


// One line goes in as a std::string_view, and a std::optional<DriveCommand> comes out: 
std::optional<DriveCommand> parse_drive_frame(std::string_view bytes);