#pragma once
#include <ui/ui.h>

// a conversation with somebody who's made up: what they say and do is written in conversation.cpp, so it needs no network. an app
// with a real one has another file in its place, chat.cpp only shows what's in here
namespace conversation {
	struct t_step { // an answer is made of these, one after the other
		enum e_kind { says, does, asks };
		e_kind kind = says;
		std::string text;                // says: in markdown. does, asks: what, in a few words
		std::string about, took, result; // does: with what, how long it took and what came out of it
		std::string file, before, after; // asks: what it would like to change
		bool done = false;
		int answer = -1;                 // asks: 0 yes, 1 always, 2 no
	};

	struct t_message {
		int id = 0; // stays the same, its place in the list doesn't
		bool mine = false;
		std::string text;          // mine
		std::vector<celosia::widgets::t_file> files; // that came with it
		std::vector<t_step> steps; // the other side's
	};
	inline std::vector<t_message> messages;

	void say(const std::string& text, std::vector<celosia::widgets::t_file> files = {}); // what the user wrote, an answer to it begins
	void answer(t_step& step, int which); // to what it asked
	void stop();
	void clear();
	bool busy();   // more is coming
	void update(); // in every frame, before they're shown
}
