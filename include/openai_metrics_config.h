#pragma once

// Referencia del último ingreso manual de créditos (normalmente 10 USD).
// LAST_DEPOSIT_UNIX debe configurarse como timestamp Unix UTC.
namespace openai_metrics_config {
constexpr float INITIAL_BALANCE_USD = 10.00f;
constexpr int64_t LAST_DEPOSIT_UNIX = 1795200360;  // 2026-11-20 19:46 CET
}  // namespace openai_metrics_config
