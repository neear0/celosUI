#include "conversation.h"

using conversation::t_step;

static const std::string before = R"(#include "preview.h"

void t_preview::draw(t_size size) {
    texture = create_texture(size);
    render_to(texture, scene);
    show(texture);
}

void t_preview::close() {
    texture = {};
}
)";

static const std::string after = R"(#include "preview.h"

void t_preview::draw(t_size size) {
    if (!texture.holds(size)) // with some room for the next one
        texture = create_texture(size * 1.5f);
    render_to(texture, scene, size);
    show(texture, size);
}

void t_preview::close() {
    texture = {};
}
)";

// a step of what it's going to do, and for how long. what it says takes as long as it is
struct t_plan {
	t_step step;
	double seconds = 0.0;
};

static const std::vector<t_plan> preview = {
	{ { .text = "I'll look at how the preview is drawn first." } },
	{ { .kind = t_step::does, .text = "Searched", .about = "create_texture", .took = "0.1 s", .result = R"(src/preview.cpp:4:    texture = create_texture(size);
src/thumbnails.cpp:31:    small = create_texture({ 128, 128 });
src/render.h:12:t_texture create_texture(t_size size);
)" }, 0.8 },
	{ { .kind = t_step::does, .text = "Read", .about = "src/preview.cpp", .took = "13 lines", .result = before, .file = "preview.cpp" }, 0.5 },
	{ { .text = R"(Found it. `draw()` makes a **new texture every time**, also when it gets the same size again. While you pull the window's edge that's one for every frame, each as large as the window.

It can keep the one it has as long as the preview fits into it:)" } },
	{ { .kind = t_step::asks, .text = "Change src/preview.cpp?", .file = "src/preview.cpp", .before = before, .after = after } },
};

static const std::vector<t_plan> allowed = {
	{ { .kind = t_step::does, .text = "Ran the tests", .about = "cmake --build build && ctest --test-dir build", .took = "2.4 s", .result = R"([4/4] Linking CXX executable preview_test
    Start 1: preview
1/3 Test #1: preview ..........................   Passed    0.31 sec
    Start 2: thumbnails
2/3 Test #2: thumbnails .......................   Passed    0.12 sec
    Start 3: export
3/3 Test #3: export ...........................   Passed    0.84 sec

100% tests passed, 0 tests failed out of 3
)" }, 2.4 },
	{ { .text = R"(It only makes a new one now when the preview has outgrown the last. Pulled from 800 to 1,600 pixels:

| | Before | Now |
|:--|--:|--:|
| New textures | 214 | 2 |
| Slowest frame | 31 ms | 4 ms |

The thumbnails are fine, they make theirs once. *Is there anything else?*)" } },
};

static const std::vector<t_plan> denied = {
	{ { .text = R"(Alright, it stays the way it is. There are two other ways:

1. Wait with the new texture until the window keeps still. The preview is blurry until then.
2. Make one as large as the screen from the start. That's the simplest, and takes the most memory.)" } },
};

static const std::vector<t_plan> anything = {
	{ { .text = R"(I'm made up, so there's not much I know. But this is what you're looking at:

- what I say is a `widgets::markdown()`, and what I do a `widgets::fold()`
- what I'd like to change is a `widgets::ask()` with a `widgets::diff()` in it
- your message is in a `widgets::card()`, and the box you wrote it in is a `widgets::text_area()` with `widgets::suggestions()`
- what you drop into the window or paste goes along with it, `widgets::takes_files()` and `widgets::attachments()` do that

All of it is in a `widgets::list()`, so a long chat costs as much as a short one:

```cpp
widgets::list("Messages", (int)messages.size(), [](int i) {
    show(messages[i]);
}, { .follow = true });
```

`/again` shows all of it once more.)" } },
};

static std::vector<t_plan> about(const std::vector<celosia::widgets::t_file>& files) {
	std::string text = files.size() == 1 ? "Got it, that's " : "Got them:\n";
	for (const celosia::widgets::t_file& file : files) {
		const celosia::t_vec2 size = file.folder ? celosia::t_vec2() : celosia::resources::pictures::get(file).size; // 0 when it isn't a picture
		text += (files.size() == 1 ? "`" : "\n- `") + file.name + "`" + (file.folder ? ", a folder" : size.x > 0.f ? ", " + std::to_string((int)size.x) + " x " + std::to_string((int)size.y) + " pixels" : "");
	}
	return { { { .text = text + (files.size() == 1 ? ". " : "\n\n") + "I'm made up, so I can't look into " + (files.size() == 1 ? "it" : "them") + "." } } };
}

static std::vector<t_plan> coming; // the last one first, the one that shows is still in it
static double began = 0.0;         // when the one before it was done
static bool always = false;
static int next_id = 1;

static void plan(const std::vector<t_plan>& steps) {
	coming.assign(steps.rbegin(), steps.rend());
	began = celosia::ui::time;
}

bool conversation::busy() { return !coming.empty(); }

void conversation::say(const std::string& text, std::vector<celosia::widgets::t_file> files) {
	stop();
	plan(!files.empty() ? about(files) : text.find("preview") != text.npos ? preview : anything);
	messages.push_back({ .id = next_id++, .mine = true, .text = text, .files = std::move(files) });
	messages.push_back({ .id = next_id++ });
}

void conversation::answer(t_step& step, int which) {
	step.answer = which;
	step.done = true;
	always |= which == 1;
	plan(which == 2 ? denied : allowed);
}

void conversation::stop() {
	if (!busy())
		return;
	coming.clear();
	if (std::vector<t_step>& steps = messages.back().steps; !steps.empty() && !steps.back().done) {
		steps.back().done = true;
		steps.back().took = "stopped";
		steps.back().answer = 2;
	}
}

void conversation::clear() {
	coming.clear();
	messages.clear();
	always = false;
}

void conversation::update() {
	if (!busy())
		return;
	std::vector<t_step>& steps = messages.back().steps;
	const bool begins = steps.empty() || steps.back().done;
	if (!begins && steps.back().kind == t_step::asks)
		return; // until there's an answer the window can rest
	celosia::ui::animate();
	const double passed = celosia::ui::time - began - 0.4;
	if (passed < 0.0)
		return;
	const t_plan& now = coming.back();
	if (begins) {
		steps.push_back(now.step);
		steps.back().took.clear();
	}
	t_step& step = steps.back();
	if (step.kind == t_step::says) { // 400 letters a second
		step.text = now.step.text.substr(0, (size_t)(passed * 400.0));
		step.done = step.text.size() == now.step.text.size();
	}
	else if (step.kind == t_step::does) {
		step.done = passed >= now.seconds;
		if (step.done)
			step.took = now.step.took;
	}
	else if (always)
		answer(step, 1);
	else
		return;
	if (step.done && step.kind != t_step::asks) {
		coming.pop_back();
		began = celosia::ui::time;
	}
}
