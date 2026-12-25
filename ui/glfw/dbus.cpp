#include "dbus.h"
#include "../basics.h"
#include <algorithm>
#include <cstdlib>
#include <utility>

using namespace celosia_glfw::dbus;

static size_t alignment_of(char type) {
    switch (type) {
    case 'y': case 'g': case 'v': return 1;
    case 'n': case 'q': return 2;
    case 'x': case 't': case 'd': case '(': case '{': return 8;
    }
    return 4;
}

static void skip_type(std::string_view& signature) { // the first one in there, with what belongs to it
    int open = 0;
    for (bool more = true; more && !signature.empty(); signature.remove_prefix(1)) {
        const char type = signature.front();
        open += type == '(' || type == '{' ? 1 : type == ')' || type == '}' ? -1 : 0;
        more = type == 'a' || open > 0;
    }
}

void t_writer::text(std::string_view value) { // what isn't valid utf-8 is replaced: who sends that is thrown off the bus, and a file's name can be anything
    number((uint32_t)value.size());
    const size_t begin = bytes.size();
    size_t taken = 0;
    for (size_t at = 0; at < value.size(); ) {
        unsigned int c = (unsigned char)value[at];
        const int length = c > 0 && c < 0x80 ? 1 : celosia::read_character(&c, value.data() + at, value.data() + value.size());
        if (c == 0 || c == celosia::no_character) {
            bytes.append(value.substr(taken, at - taken)) += "\xEF\xBF\xBD";
            taken = at + length;
        }
        at += length;
    }
    bytes.append(value.substr(taken));
    const uint32_t length = (uint32_t)(bytes.size() - begin);
    memcpy(bytes.data() + begin - sizeof(length), &length, sizeof(length));
    bytes += '\0';
}

void t_writer::signature(std::string_view value) {
    bytes += (char)value.size();
    bytes.append(value);
    bytes += '\0';
}

t_writer::t_array t_writer::begin_array(size_t alignment) {
    number(0u);
    const size_t length = bytes.size() - 4;
    align(alignment); // that doesn't count
    return { length, bytes.size() };
}

void t_writer::end_array(t_array array) {
    const uint32_t length = (uint32_t)(bytes.size() - array.begin);
    memcpy(bytes.data() + array.length, &length, 4);
}

void t_reader::align(size_t size) {
    const size_t to = (at + size - 1) / size * size;
    if (to > bytes.size())
        broken = true;
    if (!broken)
        at = to;
}

std::string_view t_reader::ended_by_zero(size_t length) {
    if (broken || bytes.size() - at <= length || bytes[at + length] != '\0') {
        broken = true;
        return {};
    }
    const std::string_view out = bytes.substr(at, length);
    at += length + 1;
    return out;
}

std::string_view t_reader::text() { return ended_by_zero(number<uint32_t>()); }
std::string_view t_reader::signature() { return ended_by_zero(number<uint8_t>()); }

size_t t_reader::array(size_t alignment) {
    const uint32_t length = number<uint32_t>();
    align(alignment);
    broken |= !broken && bytes.size() - at < length;
    return broken ? at : at + length;
}

void t_reader::skip(std::string_view& signature_left, int depth) {
    if (signature_left.empty() || depth > 64)
        broken = true;
    if (broken)
        return;
    const char type = signature_left.front();
    signature_left.remove_prefix(1);
    switch (type) {
    case 'y': number<uint8_t>(); break;
    case 'n': case 'q': number<uint16_t>(); break;
    case 'b': case 'i': case 'u': case 'h': number<uint32_t>(); break;
    case 'x': case 't': case 'd': number<uint64_t>(); break;
    case 's': case 'o': text(); break;
    case 'g': signature(); break;
    case 'v': {
        std::string_view own = signature();
        skip(own, depth + 1);
        break;
    }
    case 'a':
        at = array(signature_left.empty() ? 1 : alignment_of(signature_left.front()));
        skip_type(signature_left);
        break;
    case '(': case '{':
        align(8);
        while (!broken && !signature_left.empty() && signature_left.front() != ')' && signature_left.front() != '}')
            skip(signature_left, depth + 1);
        broken |= signature_left.empty();
        if (!broken)
            signature_left.remove_prefix(1);
        break;
    default: broken = true;
    }
}

// in front of a message's values: what kind it is, how long, and an array of what else there is to say about it
enum e_field : uint8_t { field_path = 1, field_interface, field_member, field_error_name, field_answers, field_destination, field_sender, field_signature };
static const uint16_t endianness = 1;
static const char byte_order = *(const char*)&endianness ? 'l' : 'B';

std::string celosia_glfw::dbus::pack(const t_message& message) {
    t_writer out;
    const bool wants_answer = message.type == t_message::call && message.wants_answer;
    out.bytes = { byte_order, (char)message.type, (char)((wants_answer ? 0 : 1) | (message.starts ? 0 : 2)), 1 };
    out.number((uint32_t)message.body.size());
    out.number(message.serial);
    const t_writer::t_array fields = out.begin_array(8);
    const auto field = [&](e_field which, const char* type, const std::string& value) {
        if (value.empty())
            return;
        out.align(8);
        out.number(which);
        out.signature(type);
        if (*type == 'g')
            out.signature(value);
        else
            out.text(value);
    };
    field(field_path, "o", message.path);
    field(field_interface, "s", message.interface);
    field(field_member, "s", message.member);
    field(field_error_name, "s", message.error_name);
    if (message.answers) {
        out.align(8);
        out.number(field_answers);
        out.signature("u");
        out.number(message.answers);
    }
    field(field_destination, "s", message.destination);
    field(field_sender, "s", message.sender);
    field(field_signature, "g", message.signature);
    out.end_array(fields);
    out.align(8);
    return out.bytes + message.body;
}

size_t celosia_glfw::dbus::unpack(std::string_view bytes, t_message& message) {
    constexpr uint32_t longest = 1 << 26; // of d-bus' own
    if (bytes.size() < 16)
        return 0;
    t_reader in = { .bytes = bytes, .at = 4 };
    const uint32_t body = in.number<uint32_t>(), serial = in.number<uint32_t>(), fields = in.number<uint32_t>();
    if (bytes[0] != byte_order || bytes[1] == 0 || bytes[3] != 1 || body > longest || fields > longest)
        return std::string_view::npos;
    const size_t header = (16 + (size_t)fields + 7) / 8 * 8;
    if (bytes.size() < header + body)
        return 0;
    message = {};
    message.type = (t_message::e_type)bytes[1];
    message.wants_answer = !(bytes[2] & 1);
    message.serial = serial;
    in.bytes = bytes.substr(0, header);
    while (!in.broken && in.at < 16 + (size_t)fields) {
        in.align(8);
        const uint8_t which = in.number<uint8_t>();
        std::string_view type = in.signature();
        if (which == field_answers && type == "u")
            message.answers = in.number<uint32_t>();
        else if (which == field_signature && type == "g")
            message.signature = in.signature();
        else if (type == "s" || type == "o") {
            const std::string_view value = in.text();
            switch (which) {
            case field_path: message.path = value; break;
            case field_interface: message.interface = value; break;
            case field_member: message.member = value; break;
            case field_error_name: message.error_name = value; break;
            case field_destination: message.destination = value; break;
            case field_sender: message.sender = value; break;
            }
        }
        else
            in.skip(type);
    }
    if (in.broken)
        return std::string_view::npos;
    message.body = bytes.substr(header, body);
    return header + body;
}

t_message celosia_glfw::dbus::call_to(const std::string& destination, const std::string& path, const std::string& interface, const std::string& member, const std::string& signature, const t_writer& values) {
    t_message out;
    out.destination = destination;
    out.path = path;
    out.interface = interface;
    out.member = member;
    out.signature = signature;
    out.body = values.bytes;
    return out;
}

t_message celosia_glfw::dbus::answer_to(const t_message& call, const char* wrong) {
    t_message out;
    out.type = wrong ? t_message::error : t_message::answer;
    out.answers = call.serial;
    out.destination = call.sender;
    if (wrong) {
        t_writer why;
        why.text(call.path + " can't answer " + call.member);
        out.error_name = std::string("org.freedesktop.DBus.Error.") + wrong;
        out.signature = "s";
        out.body = std::move(why.bytes);
    }
    return out;
}

int celosia_glfw::dbus::bytes_of(std::string_view text, int letters) {
    int at = 0;
    for (; letters > 0 && at < (int)text.size(); letters--)
        for (at++; at < (int)text.size() && (text[at] & 0xC0) == 0x80; at++);
    return at;
}

int celosia_glfw::dbus::letters_of(std::string_view text, int bytes) {
    return (int)std::count_if(text.begin(), text.begin() + std::clamp(bytes, 0, (int)text.size()), [](char c) { return (c & 0xC0) != 0x80; });
}

static const char* const itself = "org.freedesktop.DBus", * const its_path = "/org/freedesktop/DBus"; // the bus

void t_connection::watch(const std::string& signals) {
    t_writer rule;
    rule.text("type='signal'," + signals);
    send(call_to(itself, its_path, itself, "AddMatch", "s", rule));
}
void t_connection::watch_name(const std::string& name) { watch(std::string("sender='") + itself + "',member='NameOwnerChanged',arg0='" + name + "'"); }

#ifdef _WIN32 // nobody's there
bool t_connection::open(const std::string&, std::function<void(t_message&)>, std::function<int()>) { return false; }
uint32_t t_connection::send(t_message) { return 0; }
void t_connection::poke() {}
void t_connection::close() {}
bool celosia_glfw::dbus::runs(const std::string&) { return false; }
std::string celosia_glfw::dbus::session_address() { return ""; }
#else
#include <cerrno>
#include <cstddef>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

std::string celosia_glfw::dbus::session_address() {
    if (const char* const address = getenv("DBUS_SESSION_BUS_ADDRESS"); address && *address)
        return address;
    const char* const folder = getenv("XDG_RUNTIME_DIR");
    return folder && *folder ? std::string("unix:path=") + folder + "/bus" : "";
}

static int connected_to(const std::string& addresses) { // unix:path=/run/user/1000/bus,guid=...;... a socket, -1 when nobody's there
    for (size_t at = 0; at < addresses.size(); ) {
        const size_t end = std::min(addresses.find(';', at), addresses.size());
        std::string_view address(addresses.data() + at, end - at);
        at = end + 1;
        if (!address.starts_with("unix:"))
            continue;
        address.remove_prefix(5);
        sockaddr_un to = {};
        to.sun_family = AF_UNIX;
        socklen_t length = 0;
        while (!address.empty()) {
            const std::string_view pair = address.substr(0, address.find(','));
            address.remove_prefix(std::min(pair.size() + 1, address.size()));
            const bool abstract = pair.starts_with("abstract=");
            if (!abstract && !pair.starts_with("path="))
                continue;
            std::string path(abstract ? 1 : 0, '\0');
            for (size_t i = pair.find('=') + 1; i < pair.size(); i++)
                if (pair[i] == '%' && i + 2 < pair.size()) {
                    path += (char)strtol(std::string(pair.substr(i + 1, 2)).c_str(), nullptr, 16);
                    i += 2;
                }
                else
                    path += pair[i];
            if (path.size() >= sizeof(to.sun_path))
                continue;
            memcpy(to.sun_path, path.data(), path.size());
            length = (socklen_t)(offsetof(sockaddr_un, sun_path) + path.size() + (abstract ? 0 : 1));
        }
        if (!length)
            continue;
        const int made = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        if (made >= 0 && ::connect(made, (const sockaddr*)&to, length) == 0)
            return made;
        if (made >= 0)
            ::close(made);
    }
    return -1;
}

bool celosia_glfw::dbus::runs(const std::string& addresses) {
    const int socket = connected_to(addresses);
    if (socket >= 0)
        ::close(socket);
    return socket >= 0;
}

bool t_connection::open(const std::string& addresses, std::function<void(t_message&)> take, std::function<int()> rest) {
    close();
    socket = connected_to(addresses);
    if (socket < 0)
        return false;
    if (pipe2(wake, O_CLOEXEC | O_NONBLOCK) != 0) {
        ::close(socket);
        return false;
    }
    closing = false;
    thread = std::thread([this, take = std::move(take), rest = std::move(rest)] { run(take, rest); });
    return true;
}

void t_connection::close() {
    if (!thread.joinable())
        return;
    closing = true;
    poke();
    thread.join();
    for (int* const file : { &socket, &wake[0], &wake[1] })
        ::close(std::exchange(*file, -1));
    name.clear();
    out.clear();
    last_serial = 0;
}

uint32_t t_connection::send(t_message message) {
    const std::lock_guard lock(mutex);
    if (last_serial == 0) // the first one is hello's, see greet()
        last_serial = 1;
    message.serial = ++last_serial;
    out += pack(message);
    if (connected)
        write_out();
    if (!out.empty())
        poke(); // the thread waits until it takes more
    return message.serial;
}

void t_connection::poke() { (void)!::write(wake[1], "", 1); }

void t_connection::write_out() {
    ssize_t written;
    while (!out.empty() && (written = ::send(socket, out.data(), out.size(), MSG_NOSIGNAL)) > 0)
        out.erase(0, (size_t)written);
}

bool t_connection::wait(short events, int milliseconds) {
    pollfd both[] = { { socket, events, 0 }, { wake[0], POLLIN, 0 } };
    if (const int ready = poll(both, 2, milliseconds); ready <= 0)
        return ready < 0 && errno == EINTR;
    if (both[1].revents) {
        char bytes[16];
        while (::read(wake[0], bytes, sizeof(bytes)) > 0);
    }
    return !closing;
}

bool t_connection::greet() { // says who it is, the bus only lets in the user's own programs
    std::string id;
    for (const char digit : std::to_string(getuid()))
        id += { '3', digit }; // in hexadecimal
    const std::string who = std::string(1, '\0') + "AUTH EXTERNAL " + id + "\r\n";
    if (::send(socket, who.data(), who.size(), MSG_NOSIGNAL) != (ssize_t)who.size())
        return false;
    std::string line;
    while (!line.ends_with("\r\n")) {
        char c;
        const ssize_t got = ::recv(socket, &c, 1, 0);
        if (got == 0 || (got < 0 && errno != EAGAIN && errno != EINTR) || line.size() > 1000)
            return false;
        if (got > 0)
            line += c;
        else if (!wait(POLLIN, 5000))
            return false;
    }
    if (!line.starts_with("OK"))
        return false;
    t_message hello = call_to(itself, its_path, itself, "Hello");
    hello.serial = 1;
    const std::lock_guard lock(mutex);
    out = "BEGIN\r\n" + pack(hello) + out;
    last_serial = std::max(last_serial, 1u);
    connected = true;
    write_out();
    return true;
}

void t_connection::run(const std::function<void(t_message&)>& take, const std::function<int()>& rest) {
    std::string in;
    char bytes[16384];
    for (bool works = greet(); works; ) {
        const ssize_t got = ::recv(socket, bytes, sizeof(bytes), 0);
        if (got > 0) {
            in.append(bytes, (size_t)got);
            t_message message;
            size_t from = 0, length;
            while ((length = unpack(std::string_view(in).substr(from), message)) != 0 && length != std::string::npos) {
                from += length;
                if (message.answers == 1)
                    name = message.type == t_message::answer ? t_reader{ .bytes = message.body }.text() : std::string_view();
                else if (message.type == t_message::call && message.interface == "org.freedesktop.DBus.Peer") // whether anybody's there. at-spi forgets a program that doesn't say so
                    send(answer_to(message, message.member == "Ping" ? nullptr : "UnknownMethod"));
                else
                    take(message);
            }
            in.erase(0, from);
            works = length != std::string::npos;
            continue;
        }
        if (got == 0 || (errno != EAGAIN && errno != EINTR))
            break;
        const int longest = rest ? rest() : -1;
        mutex.lock();
        write_out();
        const short events = out.empty() ? POLLIN : POLLIN | POLLOUT;
        mutex.unlock();
        works = wait(events, longest) || (longest >= 0 && !closing);
    }
    mutex.lock();
    connected = false;
    mutex.unlock();
    if (!closing) {
        t_message message;
        message.type = t_message::gone;
        take(message);
    }
}
#endif
