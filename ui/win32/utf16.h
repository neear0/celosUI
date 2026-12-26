#pragma once
#include <windows.h>
#include <string>
#include <string_view>

// windows' own text is utf-16. this is on its own because glfw's backend can be built on windows too
namespace celosia_win32 {
	inline std::wstring wide(std::string_view text) {
		std::wstring out((size_t)MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0), L'\0');
		MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), out.data(), (int)out.size());
		return out;
	}
	inline std::string narrow(const wchar_t* text, int length = -1) { // -1: up to the zero
		if (length < 0)
			length = (int)wcslen(text);
		std::string out((size_t)WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr), '\0');
		WideCharToMultiByte(CP_UTF8, 0, text, length, out.data(), (int)out.size(), nullptr, nullptr);
		return out;
	}
}
