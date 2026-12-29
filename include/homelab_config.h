#pragma once

#if __has_include("homelab_secrets.h")
#include "homelab_secrets.h"
#else
#include "homelab_secrets.example.h"
#endif

// La URL y el token viven en la cabecera local ignorada por git.
namespace homelab_config {
constexpr const char *STATUS_URL = homelab_secrets::STATUS_URL;
constexpr const char *TOKEN = homelab_secrets::TOKEN;
}  // namespace homelab_config
