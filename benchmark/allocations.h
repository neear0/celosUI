#pragma once

// counts what the thread that asks allocates, see allocations.cpp
namespace allocations {
	void start();
	int stop(); // since start()
	extern const char* const counted; // what's counted on this system
}
