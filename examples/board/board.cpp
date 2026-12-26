#include "board.h"
#include <ui/ui.h>

// cards that go from one column to another, and to another place in the same one. a list that's given its rows does all of that by itself

using namespace celosia;

struct t_card {
	int id;
	std::string title, about;
	bool operator==(const t_card&) const = default; // so a card is found again when something else changed while it was dragged
};
struct t_column {
	const char* name;
	std::vector<t_card> cards;
};
struct t_board {
	t_column columns[3] = {
		{ "To do", { { 1, "Pick the colors", "Three of them are enough" }, { 2, "Write the words", "Short ones" }, { 3, "Ask Mia about the photos", "" }, { 4, "Find a name", "Without a number in it" } } },
		{ "Doing", { { 5, "Draw the icons", "In two sizes" }, { 6, "Try it with a screen reader", "" } } },
		{ "Done", { { 7, "Rent a room", "From the first on" } } },
	};
	int next = 8; // the id of the next new card
};
static t_board now;

static void show(t_card& card) {
	widgets::card([&] {
		widgets::paragraph(card.title.c_str());
		if (!card.about.empty()) {
			const style::scoped faint(style::opacity, style::opacity * 0.6f);
			widgets::paragraph(card.about.c_str());
		}
	});
}

void board() {
	window::begin("board", t_vec2(0.f, 0.f), ui::size);
	render::background();
	render::titlebar();
	const float top = style::titlebar::height, width = ui::size.x / count(now.columns), below = 60.f * style::scale;
	for (int i = 0; i < count(now.columns); i++) {
		t_column& column = now.columns[i];
		const int cards = (int)column.cards.size();
		render::groupbox::area(t_rect(t_vec2(width * i, top), t_vec2(width * (i + 1), ui::size.y - below)));
		render::groupbox::begin(column.name, (std::to_string(cards) + (cards == 1 ? " card" : " cards")).c_str(), render::groupbox::fullscreen);
		widgets::list(column.name, &column.cards, show, { .shares = true });
		render::groupbox::end();
	}

	// the lists take what's dragged from anywhere, when it's a t_card
	core::set_cursor(t_vec2(style::frame::size_padding.x, ui::size.y - below));
	widgets::button("New card");
	widgets::drags(t_card{ now.next, "Something new", "" });
	widgets::tooltip("Drag it to a column");
	for (const t_column& column : now.columns)
		for (const t_card& card : column.cards)
			now.next = larger(now.next, card.id + 1);

	core::same_line();
	widgets::button("Throw away");
	if (const auto card = widgets::takes<t_card>())
		for (t_column& column : now.columns)
			std::erase(column.cards, *card);
	window::end();
}
