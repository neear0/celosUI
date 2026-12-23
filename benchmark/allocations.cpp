#include "allocations.h"

#include <cstddef>
#include <cstdlib>
#include <new>

static thread_local bool counting = false;
static thread_local int count = 0;

void allocations::start() {
	count = 0;
	counting = true;
}

int allocations::stop() {
	counting = false;
	return count;
}

#if defined(__GLIBC__)
// every malloc in the process on linux, the window system's libraries too
const char* const allocations::counted = "malloc";

extern "C" {
	void* __libc_malloc(size_t);
	void* __libc_calloc(size_t, size_t);
	void* __libc_realloc(void*, size_t);

	void* malloc(size_t size) {
		count += counting;
		return __libc_malloc(size);
	}
	void* calloc(size_t n, size_t size) {
		count += counting;
		return __libc_calloc(n, size);
	}
	void* realloc(void* p, size_t size) {
		count += counting;
		return __libc_realloc(p, size);
	}
}
#else
// what c++ asks for elsewhere: the containers, but not ImGui's draw lists or what libraries do
const char* const allocations::counted = "operator new";

void* operator new(size_t size) {
	count += counting;
	if (void* p = malloc(size ? size : 1))
		return p;
	throw std::bad_alloc();
}
void operator delete(void* p) noexcept { free(p); }
void operator delete(void* p, size_t) noexcept { free(p); }
#endif
