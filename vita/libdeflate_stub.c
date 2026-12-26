#include <stddef.h>
/* Only PNG files are written with it (mod exports): not on the Vita. */
void* libdeflate_alloc_compressor(int level) { (void)level; return 0; }
void libdeflate_free_compressor(void* c) { (void)c; }
size_t libdeflate_zlib_compress_bound(void* c, size_t n) { (void)c; return n + n / 8 + 64; }
size_t libdeflate_zlib_compress(void* c, const void* in, size_t n, void* out, size_t room) { (void)c; (void)in; (void)n; (void)out; (void)room; return 0; }
