// Cart file I/O for the PICO-8 API calls that touch files: cstore/save (ROM sidecar), printh to a file or
// "@clip", serial stdout channels, ls. Everything stays inside the running cart's folder.
// On the PSP every write goes through card_write_file (card lock, .new + rename, deferred while asleep);
// writes are coalesced in RAM and flushed at most once a second (cartio_flush from the main loop) and on
// cart change / exit, so a cart that calls cstore or printh every frame does not hammer the card.
#pragma once
#include <string>
#include <vector>
#include <stdint.h>

struct CartRomData;

// ROM sidecar: <cart file>.cstore = "F08ROM1\n" + u32 hash of the cart's own ROM + 0x4300 ROM bytes.
// Applied when the cart is loaded (also for reload() from another cart) if the hash still matches the cart
// file (a new version of the cart drops old cstore data, as overwriting the .p8 would in PICO-8).
void cartio_apply_sidecar(const std::string& cartPath, CartRomData* rom);
// cstore()/save(): the ROM image of cartPath changed; written (coalesced) to its sidecar
void cartio_rom_changed(const std::string& cartPath, const CartRomData* rom);

// printh(str, name, overwrite): appends str + "\n" to <dir>/<name> (".p8l" added without an extension)
void cartio_printh_file(const std::string& dir, const std::string& name, const std::string& str, bool overwrite);
void cartio_set_clip(const std::string& s);
const std::string& cartio_get_clip();
// raw bytes appended to <dir>/<name> (serial 0x806/0x807)
void cartio_append_raw(const std::string& dir, const std::string& name, const char* data, size_t len);

// ls(): entries of <dir>/<sub> (sub relative, no ".."), folders with a trailing "/", sorted; false = no folder
bool cartio_ls(const std::string& dir, const std::string& sub, std::vector<std::string>& out);

// a 128x128 screen as PNG (scale x scale) into <dir>/<name>
void cartio_write_png(const std::string& dir, const std::string& name, const uint8_t* rgba, int w, int h);

// writes pending data: force = now, else at most once a second
void cartio_flush(bool force);

// a file name from the cart, reduced to its last path component (no folders, no "..")
std::string cartio_safe_name(const std::string& name);
