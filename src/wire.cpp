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