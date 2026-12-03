#pragma once
#include <string>

namespace wsm::runtime {
bool read_runtime_password(const std::string& root, std::string& password, std::string& error);
bool change_runtime_password(const std::string& root, const std::string& password, std::string& error);
}
