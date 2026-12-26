#pragma once
#include <functional>
#include <string>
#include <vector>

// platform::runs_already(), the part that's another one on each system: the app that runs has a name that the next one finds it by
namespace celosia::starts {
	std::vector<std::string> arguments(); // what this program was started with, without its own name

	// says to the program by that name what's what(), true once it has it. false when there's none, this one goes by the name from then on:
	// heard() is called for each of the next ones, on another thread and until platform::destroy()
	bool tell(const std::string& name, const std::function<std::string()>& what);
	void heard(std::string what);

	// the user started this one, so the window of the one that runs may come to the front. window managers want to see that
	std::string from_the_user();
	void to_front(const std::string& from_the_user);
}
