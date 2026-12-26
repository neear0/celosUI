#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#undef interface // for windows.h that's another word for struct

// d-bus, the way programs on linux talk to each other: input methods and screen readers are reached over it. it's a socket to a
// program that passes on messages, each one a call, the answer to one, or a signal

namespace celosia_glfw::dbus {
	// the values in a message come one after the other, each at a multiple of its size. a signature says what they are: b is
	// true or false, y u i t d are numbers, s and o texts, as is an array of texts, (us) two values that belong together and
	// v is one that has its own signature in front
	class t_writer {
	public:
		std::string bytes;
		void align(size_t size) { bytes.resize((bytes.size() + size - 1) / size * size); }
		template<class T> void number(T value) { align(sizeof(T)); bytes.append((const char*)&value, sizeof(T)); } // b is an uint32_t
		void text(std::string_view value);      // s, o
		void signature(std::string_view value); // in front of a v's value
		struct t_array { size_t length, begin; };
		t_array begin_array(size_t alignment);  // of what's in it, 8 for (
		void end_array(t_array array);
	};

	class t_reader { // of what others sent, broken or not: past the end there are only zeros and empty texts
	public:
		std::string_view bytes;
		size_t at = 0;
		bool broken = false;
		void align(size_t size);
		template<class T> T number() {
			T value{};
			align(sizeof(T));
			if (broken || bytes.size() - at < sizeof(T))
				broken = true;
			else {
				memcpy(&value, bytes.data() + at, sizeof(T));
				at += sizeof(T);
			}
			return value;
		}
		std::string_view text();
		std::string_view signature();
		size_t array(size_t alignment);  // where it ends, "at" is where it begins
		void skip(std::string_view& signature, int depth = 0); // the first value in there, and its type in the signature
	private:
		std::string_view ended_by_zero(size_t length);
	};

	struct t_message {
		enum e_type : uint8_t { gone, call, answer, error, signal } type = call; // gone: the connection is, nothing comes after it
		uint32_t serial = 0, answers = 0; // the serial of the call it's the answer to
		bool wants_answer = true, starts = true; // starts: the program it's for, if it's one that isn't running
		std::string destination, path, interface, member, sender, error_name, signature, body;
	};
	size_t unpack(std::string_view bytes, t_message& message); // the first one in there. how long it is, 0 when it isn't all there yet and npos when it's none
	std::string pack(const t_message& message);
	t_message call_to(const std::string& destination, const std::string& path, const std::string& interface, const std::string& member, const std::string& signature = "", const t_writer& values = {});
	t_message answer_to(const t_message& call, const char* wrong = nullptr); // to fill in. wrong: what's wrong with it, one of d-bus' own errors

	class t_connection {
	public:
		~t_connection() { close(); }
		// false when nobody's there. take gets what comes in, on a thread of the connection's own. that also calls rest before it
		// waits for more, and once somebody pokes it. rest says how many milliseconds it may wait then, -1 until something comes
		bool open(const std::string& addresses, std::function<void(t_message&)> take, std::function<int()> rest = {});
		uint32_t send(t_message message); // from any thread, its serial. waits for nothing, it's sent once the other side said hello
		void watch(const std::string& signals);   // from now on they come in, a match rule of d-bus
		void watch_name(const std::string& name); // it comes to the bus, or goes
		void poke();  // from any thread
		void close(); // not from that thread
		std::string name; // on the bus, for take

	private:
		void run(const std::function<void(t_message&)>& take, const std::function<int()>& rest);
		bool greet();
		bool wait(short events, int milliseconds); // for the socket, false when that takes longer or it's closed
		void write_out(); // what goes without waiting, with the mutex

		std::thread thread;
		std::mutex mutex; // out, last_serial and connected
		std::string out;
		uint32_t last_serial = 0;
		bool connected = false;
		std::atomic<bool> closing = false;
		int socket = -1, wake[2] = { -1, -1 };
	};

	bool runs(const std::string& addresses); // somebody's there. there may be several, the first one that answers counts
	int bytes_of(std::string_view text, int letters); // the first ones in there. places in a text are counted in letters
	int letters_of(std::string_view text, int bytes);
	std::string session_address(); // of the bus that all programs of the user are on
}
