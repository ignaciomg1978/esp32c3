#pragma once

#include <stdint.h>

namespace weather_view_model {

struct TemperatureRange {
    int16_t minimum_celsius;
    int16_t maximum_celsius;
    bool has_values;
};

inline TemperatureRange calculate_temperature_range(const int8_t *temperatures,
                                                    uint8_t count) {
    if (temperatures == nullptr || count == 0) {
        return {0, 1, false};
    }

    int16_t minimum = temperatures[0];
    int16_t maximum = temperatures[0];
    for (uint8_t i = 1; i < count; ++i) {
        if (temperatures[i] < minimum) minimum = temperatures[i];
        if (temperatures[i] > maximum) maximum = temperatures[i];
    }

    // Rango mínimo de 6 °C: sin él, una variación de 2-3 °C en 6 horas
    // dibuja una línea de esquina a esquina que exagera el cambio.
    int16_t range_minimum = static_cast<int16_t>(minimum - 1);
    int16_t range_maximum = static_cast<int16_t>(maximum + 1);
    constexpr int16_t MINIMUM_RANGE_CELSIUS = 6;
    while (range_maximum - range_minimum < MINIMUM_RANGE_CELSIUS) {
        --range_minimum;
        if (range_maximum - range_minimum < MINIMUM_RANGE_CELSIUS) {
            ++range_maximum;
        }
    }
    return {range_minimum, range_maximum, true};
}

enum class SkyCondition {
    Clear,
    PartlyCloudy,
    Cloudy,
    Fog,
    Rain,
    Snow,
    Storm,
    Unknown,
};

inline SkyCondition sky_condition(uint16_t code) {
    switch (code) {
        case 0: return SkyCondition::Clear;
        case 1:
        case 2: return SkyCondition::PartlyCloudy;
        case 3: return SkyCondition::Cloudy;
        case 45:
        case 48: return SkyCondition::Fog;
        case 51:
        case 53:
        case 55:
        case 56:
        case 57:
        case 61:
        case 63:
        case 65:
        case 66:
        case 67:
        case 80:
        case 81:
        case 82: return SkyCondition::Rain;
        case 71:
        case 73:
        case 75:
        case 77:
        case 85:
        case 86: return SkyCondition::Snow;
        case 95:
        case 96:
        case 99: return SkyCondition::Storm;
        default: return SkyCondition::Unknown;
    }
}

inline char condition_glyph(uint16_t code) {
    switch (code) {
        case 0:
        case 1: return '*';
        case 2:
        case 3: return '~';
        case 45:
        case 48: return '=';
        case 51:
        case 53:
        case 55:
        case 56:
        case 57:
        case 61:
        case 63:
        case 65:
        case 66:
        case 67:
        case 80:
        case 81:
        case 82: return '/';
        case 71:
        case 73:
        case 75:
        case 77:
        case 85:
        case 86: return '+';
        case 95:
        case 96:
        case 99: return '!';
        default: return '?';
    }
}

}  // namespace weather_view_model
