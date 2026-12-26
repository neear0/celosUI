#include "gallery.h"

int main() {
	gallery::images();
	celosia::variables::title = { "shader", "s" };
	celosia::platform::resizable = true;
	celosia::platform::min_size = celosia::t_vec2(600.f, 420.f);
	return celosia::ui::run("CelosUI shaders", gallery::window);
}
