#include "chat.h"
#include "conversation.h"
#include <ui/ui.h>
#include <ui/system/paths.h>

using namespace celosia;
using conversation::t_step;

static const char* const first_question = "The preview stutters while I resize the window. Can you find out why?";
static const char* const about_it = "What is this made of?";

static bool typing = true; // the keyboard goes to the message box, from the start and after a button was clicked
static std::vector<widgets::t_file> files; // that go with the next message
static widgets::t_file large;              // the picture that was clicked

// everything is in the middle of a wide window, lines that long are hard to read
template<class T> static void in_the_middle(T&& content) {
	layout::row({ layout::grow(), layout::grow(1000.f, 0.f, 760.f), layout::grow() }, [] {}, content, [] {});
}

template<class T> static void on_the_right(T&& content) {
	layout::row({ layout::grow(), layout::fit(0.f, 520.f) }, [] {}, content);
}

static void more_room() { core::layout(t_vec2(0.f, 4.f * style::scale)); }

static void say(const std::string& text) {
	conversation::say(text, std::exchange(files, {}));
	typing = true;
}

static void open(const widgets::t_file& file) { // one that's in a message, or goes with the next
	if (file.folder || resources::pictures::get(file).size.x == 0.f) { // it isn't a picture
		platform::show_in_folder(file.path);
		return;
	}
	large = file;
	dialog::open(large.name.c_str());
}

static void show_large() {
	if (!dialog::begin(large.name.c_str(), 720.f))
		return;
	if (widgets::picture(large, t_vec2(-FLT_MIN, ui::size.y * 0.7f), { .how = widgets::picture_inside, .button = true }))
		dialog::close();
	dialog::end();
}

// what's in an answer

static void show_text(const t_step& step, bool growing) {
	widgets::markdown("##text", step.text, { .growing = growing });
	if (menu::context("text")) { // a right click
		const std::string selected = widgets::selected_text();
		if (menu::item("Copy", "Ctrl+C", false, !selected.empty()))
			platform::set_clipboard(selected);
		if (menu::item("Copy all of it"))
			platform::set_clipboard(step.text);
		menu::end();
	}
}

static void show_tool(const t_step& step) {
	if (!step.done) {
		widgets::fold(step.text.c_str(), { .state = widgets::fold_busy, .about = step.about.c_str() });
		return;
	}
	widgets::fold(step.text.c_str(), { .state = widgets::fold_done, .about = step.about.c_str(), .value = step.took.c_str() }, [&] {
		widgets::code((step.file + "##result").c_str(), step.result, { .max_lines = 12 });
	});
}

static void show_question(t_step& step) {
	const auto change = [&] { widgets::diff(step.file.c_str(), step.before, step.after, { .max_lines = 20 }); };
	if (step.answer >= 0) { // it can still be looked at
		const bool changed = step.answer != 2;
		widgets::fold(changed ? "Changed" : "Not changed", { .state = changed ? widgets::fold_done : widgets::fold_failed, .about = step.file.c_str() }, change);
	}
	else if (const int picked = widgets::ask(step.text.c_str(), { "Allow", "Always allow", "Deny" }, change); picked >= 0) {
		conversation::answer(step, picked);
		typing = true;
	}
}

static void show(conversation::t_message& message, bool last) {
	core::push_id(message.id); // its place in the list would be another one's after /clear, and what's open in it as well
	if (!message.files.empty())
		on_the_right([&] { if (const int i = widgets::attachments("Files", message.files); i >= 0) open(message.files[i]); });
	if (!message.text.empty())
		on_the_right([&] { widgets::card([&] { widgets::markdown("##text", message.text); }); });

	const bool busy = last && conversation::busy();
	for (size_t i = 0; i < message.steps.size(); i++) {
		t_step& step = message.steps[i];
		if (i == 0 || step.kind != t_step::does || message.steps[i - 1].kind == t_step::says) // rows are close to each other
			more_room();
		core::push_id((int)i);
		if (step.kind == t_step::says)
			show_text(step, busy && !step.done);
		else if (step.kind == t_step::does)
			show_tool(step);
		else
			show_question(step);
		core::pop_id();
	}
	if (busy && (message.steps.empty() || message.steps.back().done)) {
		if (message.steps.empty() || message.steps.back().kind == t_step::says)
			more_room();
		widgets::fold("Writing", { .state = widgets::fold_busy });
	}
	more_room();
	core::pop_id();
}

static void messages() {
	scroll_area::begin("messages", core::available());
	widgets::list("Messages", (int)conversation::messages.size(), [](int i) {
		in_the_middle([&] { show(conversation::messages[i], i + 1 == (int)conversation::messages.size()); });
	}, { .follow = true });
	scroll_area::end();
}

static void nothing_yet() {
	const auto centered = [](auto&& content) { layout::row({ layout::grow(), layout::fit(), layout::grow() }, [] {}, content, [] {}); };
	layout::column({ layout::grow(), layout::fit(), layout::grow() }, [] {}, [&] {
		centered([] { widgets::text("What should I look at?"); });
		more_room();
		centered([] {
			layout::row({ layout::fit(), layout::fit() },
				[] { if (widgets::button("The preview stutters")) say(first_question); },
				[] { if (widgets::button(about_it)) say(about_it); });
		});
	}, [] {});
}

// what's typed

static void send(std::string* message) {
	if (*message == "/clear")
		conversation::clear();
	else if (*message == "/again")
		say(first_question);
	else if (*message == "/help")
		say(about_it);
	else if (!files.empty() || message->find_first_not_of(" \n") != message->npos)
		say(*message);
	else
		return;
	message->clear();
}

static void message_box() {
	static std::string message;
	static const struct { const char* name, * about; } commands[] = {
		{ "/again", "Asks about the preview once more" }, { "/clear", "Forgets what was said" }, { "/help", "What all of this is made of" },
	};
	bool sends = false;
	if (const int i = widgets::attachments("Files", &files); i >= 0)
		open(files[i]);
	if (!files.empty())
		more_room();
	const style::scoped at_the_bottom(style::layout::align, 1.f);
	layout::row({ layout::fit(), layout::grow(), layout::fit() }, [] {
		if (widgets::icon_button("+##files", "Add files"))
			dialog::open_file("files", { .several = true });
	}, [&] {
		if (typing)
			core::edit(core::id("##message"));
		typing = false;
		const widgets::t_text_result typed = widgets::text_area("##message", &message, 1, { .hint = "Write a message, or type / for a list", .enter_submits = true, .max_lines = 8 });
		sends = typed.submitted;
		std::vector<widgets::t_file> more = widgets::takes_files({ .anywhere = true, .folders = true }); // dropped into the window, or pasted
		for (const std::string& path : dialog::picked("files"))
			more.push_back({ .path = path, .name = utf8_of(path_of(path).filename()) });
		typing |= !more.empty();
		files.insert(files.end(), more.begin(), more.end());

		std::vector<const char*> fitting, about;
		for (const auto& command : commands)
			if (message.starts_with('/') && typed.word == message && std::string_view(command.name).starts_with(message)) {
				fitting.push_back(command.name);
				about.push_back(command.about);
			}
		if (const int picked = widgets::suggestions("Commands", fitting.data(), (int)fitting.size(), 8, about.data()); picked >= 0) {
			message = fitting[picked];
			sends = true;
		}
	}, [&] {
		if (conversation::busy()) {
			if (widgets::button("Stop")) {
				conversation::stop();
				typing = true;
			}
			return;
		}
		const widgets::disabled off(message.empty() && files.empty());
		sends |= widgets::button("Send");
	});
	if (sends)
		send(&message);
}

void chat() {
	conversation::update();
	window::begin("chat", t_vec2(0.f, 0.f), ui::size);
	render::background();
	render::titlebar();
	render::groupbox::area(t_rect(t_vec2(0.f, style::titlebar::height), ui::size));
	render::groupbox::begin("Chat", "", render::groupbox::fullscreen);
	layout::column({ layout::grow(), layout::fit() },
		[] { conversation::messages.empty() ? nothing_yet() : messages(); },
		[] { in_the_middle(message_box); });
	render::groupbox::end();
	show_large();
	window::end();
}
