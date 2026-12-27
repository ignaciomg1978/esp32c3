#include <Arduino.h>
#include <unity.h>

#include "weather_view_model.h"
#include "timer_view_model.h"

void test_empty_hourly_forecast_returns_no_data_range() {
    const weather_view_model::TemperatureRange range =
        weather_view_model::calculate_temperature_range(nullptr, 0);

    TEST_ASSERT_FALSE(range.has_values);
    TEST_ASSERT_EQUAL_INT16(0, range.minimum_celsius);
    TEST_ASSERT_EQUAL_INT16(1, range.maximum_celsius);
}

void test_single_hour_forecast_gets_visible_padding() {
    const int8_t temperatures[] = {13};
    const weather_view_model::TemperatureRange range =
        weather_view_model::calculate_temperature_range(temperatures, 1);

    TEST_ASSERT_TRUE(range.has_values);
    TEST_ASSERT_EQUAL_INT16(10, range.minimum_celsius);
    TEST_ASSERT_EQUAL_INT16(16, range.maximum_celsius);
}

void test_narrow_forecast_gets_minimum_six_degree_range() {
    const int8_t temperatures[] = {10, 11, 12};
    const weather_view_model::TemperatureRange range =
        weather_view_model::calculate_temperature_range(temperatures, 3);

    TEST_ASSERT_TRUE(range.has_values);
    TEST_ASSERT_EQUAL_INT16(8, range.minimum_celsius);
    TEST_ASSERT_EQUAL_INT16(14, range.maximum_celsius);
}

void test_forecast_range_includes_negative_and_positive_values() {
    const int8_t temperatures[] = {-5, 7, 2};
    const weather_view_model::TemperatureRange range =
        weather_view_model::calculate_temperature_range(temperatures, 3);

    TEST_ASSERT_TRUE(range.has_values);
    TEST_ASSERT_EQUAL_INT16(-6, range.minimum_celsius);
    TEST_ASSERT_EQUAL_INT16(8, range.maximum_celsius);
}

void test_weather_condition_glyphs_cover_wmo_categories() {
    TEST_ASSERT_EQUAL_CHAR('*', weather_view_model::condition_glyph(0));
    TEST_ASSERT_EQUAL_CHAR('~', weather_view_model::condition_glyph(3));
    TEST_ASSERT_EQUAL_CHAR('=', weather_view_model::condition_glyph(45));
    TEST_ASSERT_EQUAL_CHAR('/', weather_view_model::condition_glyph(61));
    TEST_ASSERT_EQUAL_CHAR('+', weather_view_model::condition_glyph(71));
    TEST_ASSERT_EQUAL_CHAR('!', weather_view_model::condition_glyph(95));
    TEST_ASSERT_EQUAL_CHAR('?', weather_view_model::condition_glyph(255));
}

void test_sky_conditions_cover_wmo_categories() {
    using weather_view_model::SkyCondition;
    TEST_ASSERT_TRUE(weather_view_model::sky_condition(0) == SkyCondition::Clear);
    TEST_ASSERT_TRUE(weather_view_model::sky_condition(2) == SkyCondition::PartlyCloudy);
    TEST_ASSERT_TRUE(weather_view_model::sky_condition(3) == SkyCondition::Cloudy);
    TEST_ASSERT_TRUE(weather_view_model::sky_condition(45) == SkyCondition::Fog);
    TEST_ASSERT_TRUE(weather_view_model::sky_condition(61) == SkyCondition::Rain);
    TEST_ASSERT_TRUE(weather_view_model::sky_condition(71) == SkyCondition::Snow);
    TEST_ASSERT_TRUE(weather_view_model::sky_condition(95) == SkyCondition::Storm);
    TEST_ASSERT_TRUE(weather_view_model::sky_condition(255) == SkyCondition::Unknown);
}

void test_timer_tick_subtracts_elapsed_whole_seconds() {
    TEST_ASSERT_EQUAL_UINT32(149, timer_view_model::remaining_after_elapsed(150, 1));
}

void test_timer_tick_keeps_time_when_less_than_one_second_elapsed() {
    TEST_ASSERT_EQUAL_UINT32(150, timer_view_model::remaining_after_elapsed(150, 0));
}

void test_timer_tick_clamps_at_zero_when_deadline_is_reached() {
    TEST_ASSERT_EQUAL_UINT32(0, timer_view_model::remaining_after_elapsed(150, 150));
    TEST_ASSERT_EQUAL_UINT32(0, timer_view_model::remaining_after_elapsed(150, 151));
}

void setup() {
    delay(1000);
    UNITY_BEGIN();
    RUN_TEST(test_empty_hourly_forecast_returns_no_data_range);
    RUN_TEST(test_single_hour_forecast_gets_visible_padding);
    RUN_TEST(test_narrow_forecast_gets_minimum_six_degree_range);
    RUN_TEST(test_forecast_range_includes_negative_and_positive_values);
    RUN_TEST(test_weather_condition_glyphs_cover_wmo_categories);
    RUN_TEST(test_sky_conditions_cover_wmo_categories);
    RUN_TEST(test_timer_tick_subtracts_elapsed_whole_seconds);
    RUN_TEST(test_timer_tick_keeps_time_when_less_than_one_second_elapsed);
    RUN_TEST(test_timer_tick_clamps_at_zero_when_deadline_is_reached);
    UNITY_END();
}

void loop() {}
