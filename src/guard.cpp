#include "src/clock.hpp"
#include "src/guard.hpp"

void Guard::stop_setup(){
    if (!latched_ && current_command_.press_id.has_value()){
        spent_press_ = current_command_.press_id;
    }
    latched_ = true;
    current_command_.x = 0.0;
    current_command_.y = 0.0;
    current_command_.is_stop = true;
    current_command_.press_id = std::nullopt;
}

void Guard::fault(){
    if (latched_) return;
    stop_setup();
    last_burst_time_stamp_ = std::nullopt;
}

void Guard::end_press(Time now){
    stop_setup();
    last_burst_time_stamp_ = now;
}

Verdict Guard::admit(Command command, Time now) const {
    // explicit stop
    // The sticks on the stop never reach the output. 
    // end_press zeroes them, so NaN in a stop’s x cannot leak into a frame
    if (command.is_stop){
        return Verdict::accepted;
    }
        
    // stick check: valid press_id, numbers in range?
    if (!command.press_id.has_value() || command.press_id->size() < min_press_id_length_ || !std::isfinite(command.x) || !std::isfinite(command.y)) {
        return Verdict::refused_range;
    }
    if (
        command.x > max_stick_value_ || 
        command.x < min_stick_value_ ||
        command.y > max_stick_value_ ||
        command.y < min_stick_value_ ||
        command.press_id->size() > max_press_id_length_
    ){
        return Verdict::refused_range;
    }

    // check ordering: refuse if start is lower or the start is equal and counter is not strictly higher
    if (
        command.sender_start < sender_start_ || 
        (command.sender_start == sender_start_ && 
        command.sender_counter <= sender_counter_)
    ) {
        return Verdict::refused_out_of_order;
    }

    // stale check
    bool repeat_id = command.press_id == current_command_.press_id;
    if (repeat_id && now - command_time_stamp_ >= lease_){
        return Verdict::refused_stale;
    // spent press id
    } else if (spent_press_ && (*spent_press_ == *command.press_id)){
        return Verdict::refused_spent_press;
    // latched and not centered
    // any press the guard ever accepted is caught before here, 
    // stale or spent after a lapse, spent after any stop, its own or another page's, 
    // so a command that reaches the latch is from a press the guard has never driven on
    } else if (!repeat_id && (std::abs(command.x) > center_band_ || std::abs(command.y) > center_band_)){
        return Verdict::refused_not_centered;
    // accept
    } else {
        return Verdict::accepted;
    }
}


TickOutput Guard::tick(std::optional<Command> command, Time now){
    TickOutput tick_output;

    if (command.has_value() && admit(*command, now) == Verdict::accepted){
        // apply: drive or stop
        command_time_stamp_ = now;
        if ((*command).is_stop){
            // an ended press sets spent_press_ to current command id
            end_press(now);
            tick_output.kind = TickOutputType::stop_command;
        } else {
            latched_ = false;
            sender_start_ = (*command).sender_start;
            sender_counter_ = (*command).sender_counter;
            current_command_ = *command;
            tick_output.kind = TickOutputType::regular_command;
        }
        tick_output.command = current_command_;
        return tick_output;
    }
    
    // 4 idle branches
    if (latched_){
        if (!last_burst_time_stamp_.has_value() || now - *last_burst_time_stamp_ >= lease_){
            // burst stop
            last_burst_time_stamp_ = now;
            tick_output.kind = TickOutputType::latched_burst;
        } else {
            // latched 
            tick_output.kind = TickOutputType::latched_stop;
        }
    } else if (now - command_time_stamp_ >= lease_){
        // lapse
        end_press(now);
        tick_output.kind = TickOutputType::lapse;
    } else {
        // repeat command
        tick_output.kind = TickOutputType::repeat_command;
    }
    tick_output.command = current_command_;
    return tick_output;
}
