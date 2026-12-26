#include "board.h"
#include <ui/testing/testing.h>

using namespace celosia;
using testing::check;

int main() {
	if (!testing::start({ 900.f, 600.f }))
		return 1;
	testing::t_app app(board);
	const auto where = [&](const char* card) { return app.has(card) ? app.find(card)->rect.min : t_vec2(); };
	app.drag("Draw the icons", "Rent a room", { 0.5f, 3.f }); // under it
	check(where("Draw the icons").x == where("Rent a room").x && where("Draw the icons").y > where("Rent a room").y, "a card goes to another column");
	app.drag("New card", "Rent a room", { 0.5f, 0.1f });
	check(where("Something new").x == where("Rent a room").x && where("Something new").y < where("Rent a room").y, "and a new one comes from the button");
	app.drag("Something new", "Throw away");
	check(!app.has("Something new"), "it can be thrown away");
	return testing::finish();
}
