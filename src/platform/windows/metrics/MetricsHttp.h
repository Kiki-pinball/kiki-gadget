#pragma once
#include <string>
#include <cstdint>
namespace kiki::performance {
class Service;
void serveMetricsRequest(std::uintptr_t socket, unsigned port, const std::string &token, Service &service);
}
