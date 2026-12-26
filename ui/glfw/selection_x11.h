#pragma once
#include <string>
#include <vector>

struct _XDisplay;

// what another program has to give, "CLIPBOARD" or what it drags. it's asked for on a connection of its own, so another thread can do
// it, and a program that hangs is only waited for as long as it says here
namespace celosia_glfw::x11 {
	class t_selection {
	public:
		explicit t_selection(const char* name, unsigned long time = 0); // time: of the message it's about, x11's
		~t_selection();
		t_selection(const t_selection&) = delete;
		std::vector<std::string> types(float patience);                 // what there is of it
		bool read(const char* type, std::string& to, float patience);   // false when there's none of that type. patience: the seconds without a sign of it
		void tell(unsigned long window, const char* what, const long (&data)[5]);           // a message to the other program's window
		void write(unsigned long window, const char* name, const char* type, const std::string& value); // a property of it
	private:
		bool next(void* event, float patience);
		bool hangs = false; // the other program does, it isn't asked again
		_XDisplay* display = nullptr;
		unsigned long window = 0, selection = 0, property = 0, time = 0;
	};

	bool copied_text(std::string& to); // false when that's to be left to glfw
	bool copied_it();                  // the clipboard has what this app put there
	void copies();                     // it just did
	std::string selected_text();       // what was selected last in any program, "PRIMARY". for the middle button
	void selects(const std::string& text);
}
