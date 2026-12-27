#pragma once

#include <stdint.h>

namespace timer_view_model {

inline uint32_t remaining_after_elapsed(uint32_t remaining_seconds,
                                        uint32_t elapsed_seconds) {
    return elapsed_seconds >= remaining_seconds ? 0 : remaining_seconds - elapsed_seconds;
}

}  // namespace timer_view_model
