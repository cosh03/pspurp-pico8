// Lua allocator for the PSP: size-class free lists for small blocks.
//
// PICO-8 carts allocate a lot of small, short-lived objects (vector tables, closures, strings).
// newlib's malloc takes a lock (a kernel LwMutex call) and walks its bins on every call; on the PSP
// that was ~20% of the CPU time in Dank Tomb. Lua always tells the allocator the old size of a
// block, so small blocks need no header: they come from 64 KB chunks and go back to a free list per
// size class. Chunks are never returned to the system (PICO-8's own heap limit is 2 MB).
// Only the main thread uses Lua, so there is no locking.

#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>

namespace {

// classes: 8-byte steps up to 256 bytes (objects, strings), then 64-byte steps up to 2 KB
// (table arrays/hash parts, which Lua resizes often)
const size_t GRANULE = 8;
const size_t FINE_MAX = 256;
const size_t COARSE = 64;
const size_t MAX_SMALL = 2048;
const size_t NCLASSES = FINE_MAX / GRANULE + (MAX_SMALL - FINE_MAX) / COARSE;
const size_t CHUNK = 64 * 1024;

struct FreeBlock { FreeBlock* next; };

FreeBlock* free_list[NCLASSES + 1];
uint8_t* chunk_cur = nullptr;
size_t chunk_left = 0;

inline size_t class_of(size_t n) {
	if (n <= FINE_MAX) return (n + GRANULE - 1) / GRANULE;
	return FINE_MAX / GRANULE + (n - FINE_MAX + COARSE - 1) / COARSE;
}
inline size_t class_size(size_t c) {
	if (c <= FINE_MAX / GRANULE) return c * GRANULE;
	return FINE_MAX + (c - FINE_MAX / GRANULE) * COARSE;
}

void* small_alloc(size_t cls) {
	FreeBlock* b = free_list[cls];
	if (b) {
		free_list[cls] = b->next;
		return b;
	}
	size_t sz = class_size(cls);
	if (chunk_left < sz) {
		// the rest of the old chunk goes to the free lists
		while (chunk_left >= GRANULE) {
			size_t c = chunk_left <= FINE_MAX ? chunk_left / GRANULE : FINE_MAX / GRANULE;
			FreeBlock* f = (FreeBlock*)chunk_cur;
			f->next = free_list[c];
			free_list[c] = f;
			chunk_cur += class_size(c);
			chunk_left -= class_size(c);
		}
		chunk_cur = (uint8_t*)malloc(CHUNK);
		if (!chunk_cur) {
			chunk_left = 0;
			return nullptr;
		}
		chunk_left = CHUNK;
	}
	void* p = chunk_cur;
	chunk_cur += sz;
	chunk_left -= sz;
	return p;
}

inline void small_free(void* p, size_t cls) {
	FreeBlock* f = (FreeBlock*)p;
	f->next = free_list[cls];
	free_list[cls] = f;
}

} // namespace

extern "C" void psp_report_oom(const char* what);   // lastrun.log (pspmain.cpp)
static void* note_oom(void* p, size_t n) {
	static int logged;
	if (!p && logged++ < 3) {
		char m[64];
		snprintf(m, sizeof m, "lua allocation of %u bytes failed", (unsigned)n);
		psp_report_oom(m);
	}
	return p;
}
static void* psp_lua_alloc_inner(void* ud, void* ptr, size_t osize, size_t nsize);
void* psp_lua_alloc(void* ud, void* ptr, size_t osize, size_t nsize) {
	void* p = psp_lua_alloc_inner(ud, ptr, osize, nsize);
	return nsize ? note_oom(p, nsize) : p;
}

static void* psp_lua_alloc_inner(void* ud, void* ptr, size_t osize, size_t nsize) {
	(void)ud;
	// ptr == NULL: osize is a type tag, not a size
	size_t ocls = ptr ? class_of(osize) : 0;
	bool osmall = ptr && osize <= MAX_SMALL;

	if (nsize == 0) {
		if (ptr) {
			if (osmall) small_free(ptr, ocls);
			else free(ptr);
		}
		return nullptr;
	}

	bool nsmall = nsize <= MAX_SMALL;
	size_t ncls = class_of(nsize);

	if (!ptr) return nsmall ? small_alloc(ncls) : malloc(nsize);

	if (osmall && nsmall && ocls == ncls) return ptr;
	if (!osmall && !nsmall) return realloc(ptr, nsize);
	// Lua requires shrinking to succeed: keep the (larger) block. It is freed later into the free
	// list of the smaller size, which is safe, just not tight.
	if (nsize < osize) return ptr;

	void* np = nsmall ? small_alloc(ncls) : malloc(nsize);
	if (!np) return nullptr; // Lua keeps the old block and runs a full GC
	memcpy(np, ptr, osize < nsize ? osize : nsize);
	if (osmall) small_free(ptr, ocls);
	else free(ptr);
	return np;
}
