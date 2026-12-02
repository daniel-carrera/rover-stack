#include "src/wire.hpp"

std::optional<BoardFeedback> parse_feedback(std::string_view bytes){
    const auto j = nlohmann::json::parse(bytes, nullptr, /*allow exceptions-*/false);
    if (j.is_discarded() || !j.is_object()){
        return std::nullopt;
    }

    if (!j.contains("L") || !j.contains("R")){
        return std::nullopt;
    }

    if (!j["L"].is_number() || !j["R"].is_number()){
        return std::nullopt;
    }

    return BoardFeedback{
        .L = j["L"].get<double>(),
        .R = j["R"].get<double>()
    };
}

std::optional<DriveCommand> parse_drive_frame(std::string_view bytes){
    // must contain a new line at the end
    if (!bytes.ends_with("\n")) return std::nullopt;
    
    // parse json
    const auto j = nlohmann::json::parse(bytes, nullptr, /*allow exceptions-*/false);
    if (j.is_discarded() || !j.is_object()) return std::nullopt;
    if (!j.contains("T") || !j.contains("L") || !j.contains("R")) return std::nullopt;
    if (!j["T"].is_number() || !j["L"].is_number() || !j["R"].is_number()) return std::nullopt;
    if (std::abs(j["T"].get<double>() - 1.0) >= 1e-9) return std::nullopt;

    return DriveCommand{
        .T = j["T"].get<int>(),
        .L = j["L"].get<double>(),
        .R = j["R"].get<double>()
    };
}