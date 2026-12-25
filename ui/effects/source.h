#pragma once
#include "../ui.h"
#include <deque>

// what a shader's files say while the app runs, read in the same way as cmake/shader_parameters.cmake does for the build. debug
// builds only, see reload.cpp
#ifdef CELOSUI_SHADER_RELOAD
namespace celosia::effects {
	struct t_source {
		std::vector<std::string> files;      // the shader's own first, then what it includes
		std::vector<t_parameter> parameters; // one that's in the c++ struct is where the struct has it in t_fill::look, the others come after that
		std::vector<int> constants;          // where each of them is in the shader's, -1 for one that's only for c++
		std::deque<std::string> texts;       // the names and comments
		int uses = 0;                        // e_uses
		std::string main;                    // what gets compiled, the parameters, the shader and the entry point together
		t_fill usual;                        // with the defaults
	};
	bool read_source(const std::string& file, const t_source& built, t_source* out, t_mistake* mistake); // built is what the program was built with. false when there's a mistake in it
}
#endif
