#pragma once
#include <string>
namespace kiki::native::protected_data {
bool protect(const std::string &plain, std::string *encoded, std::wstring *error);
bool unprotect(const std::string &encoded, std::string *plain, std::wstring *error);
}
