#pragma once
#include<iostream>

// debug builds check for mistakes and log them. every compiler defines NDEBUG for release builds, only visual studio has _DEBUG
#ifndef NDEBUG
#define CELOSUI_DEBUG
#endif

namespace celosia::debug {
	void log(std::string str);
}
