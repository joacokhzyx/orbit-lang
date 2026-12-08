#ifndef ORBIT_RT_SELFHOST_C
#define ORBIT_RT_SELFHOST_C

#include "module_prelude.h"
#include "selfhost.h"
#include "types.h"
#include "arena.h"
#include "collections.h"
#include "file.h"
#include "os.h"
#include "types.h"
#include "arena.h"
#include "os.h"
#include "file.h"
#include "crt_compat.h"
#include "collections.h"
#include "builtins.h"
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

// Create wrapper functions with original names (no arena parameter)
// These will be used when compiling the self-hosted compiler

// OS functions - wrappers that use global arena
orbit_int orbit_os_argc_selfhost(void) {
    return (orbit_os_argc)();
}

orbit_string orbit_os_argv_selfhost(orbit_int index) {
    return (orbit_os_argv)(orbit_arena_get_global(), index);
}

orbit_string orbit_float_to_string_selfhost(orbit_float value) {
    return (orbit_float_to_string)(orbit_arena_get_global(), value);
}

orbit_string orbit_os_exec_selfhost(orbit_string command) {
    return (orbit_os_exec)(orbit_arena_get_global(), command);
}

orbit_int orbit_os_spawn_selfhost(orbit_string command) {
    return (orbit_os_spawn)(command);
}

orbit_int orbit_os_run_timeout_selfhost(orbit_string command, orbit_int timeout_ms, orbit_string capture_path) {
    return (orbit_os_run_timeout)(command, timeout_ms, capture_path);
}

orbit_int orbit_os_spawn_bg_selfhost(orbit_string command, orbit_string logfile) {
    return (orbit_os_spawn_bg)(command, logfile);
}

orbit_int orbit_os_kill_selfhost(orbit_int pid, orbit_int mode) {
    return (orbit_os_kill)(pid, mode);
}

/* Block this thread. The compiler's stop paths used to sleep by spawning
 * `timeout /T 1`, which exits at once when its stdin is not a console -- so a
 * `orbit stop` escalation ran its whole "3 second" wait in under 200 ms and
 * terminated the service instead of letting it drain. A real sleep cannot be
 * bypassed by the state of a handle. */
void orbit_sleep_ms_selfhost(orbit_int ms) {
    (orbit_sleep_ms)(ms);
}

orbit_string orbit_os_env_selfhost(orbit_string var_name) {
    return (orbit_os_env)(orbit_arena_get_global(), var_name);
}

orbit_string orbit_os_cwd_selfhost(void) {
    return (orbit_os_cwd)(orbit_arena_get_global());
}

// Per-user scratch directory for compiler intermediates, or "" when the
// platform offers none. The compiler prefers $TEMP / $TMPDIR / $TMP and only
// falls back to this, so a build never drops a multi-megabyte C file into the
// user's working directory.
orbit_string orbit_os_temp_dir_selfhost(void) {
    static const char* vars[] = {"TEMP", "TMPDIR", "TMP", NULL};
    OrbitArena* a = orbit_arena_get_global();
    for (int i = 0; vars[i] != NULL; i++) {
        const char* v = orbit_env_get(vars[i]);
        if (v == NULL || v[0] == '\0') continue;
        size_t len = strlen(v);
        char* buf = (char*)orbit_alloc(a, len + 1);
        if (!buf) return "";
        memcpy(buf, v, len + 1);
        return buf;
    }
#if defined(_WIN32)
    /* No temp variable at all on Windows: report absence rather than guess a
     * path, so the caller keeps its documented working-directory behaviour. */
    return "";
#else
    return "/tmp";
#endif
}

void orbit_os_exit_selfhost(orbit_int code) {
    (orbit_os_exit)(code);
}

// Raw stderr writer: emits bytes verbatim (LF line endings, no CRLF translation)
// so self-host diagnostics are byte-identical to whatever the compiler wrote.
void orbit_os_write_stderr_selfhost(orbit_string content) {
    if (!content) return;
    size_t len = strlen(content);
    if (len == 0) return;
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    DWORD written = 0;
    WriteFile(h, content, (DWORD)len, &written, NULL);
#else
    fwrite(content, 1, len, stderr);
    fflush(stderr);
#endif
}

// File I/O functions
orbit_string orbit_file_read_selfhost(orbit_string path) {
    OrbitResult res = (orbit_file_read)(orbit_arena_get_global(), path);
    if (!res.ok) {
        return "";
    }
    return (orbit_string)res.value;
}

bool orbit_file_write_selfhost(orbit_string path, orbit_string content) {
    return (orbit_file_write)(path, content);
}

OrbitList* orbit_file_list_dir_selfhost(orbit_string path) {
    return (orbit_file_list_dir)(orbit_arena_get_global(), path);
}

bool orbit_os_mkdir_selfhost(orbit_string path) {
    return (orbit_os_mkdir_p)(path);
}

/**
 * FNV-1a over a string, as an 8-digit hex digest.
 *
 * The compiler needs a content fingerprint to key a cache on. The digest is a
 * STRING of fixed width: a number rendered in decimal is indistinguishable from
 * a much smaller one, and a cache key that loses its leading digits is a cache
 * key that collides.
 *
 * Zero-width is 2166136261u, the documented offset basis. Returns "" for an
 * empty string so a caller can treat "" as "no digest, do not cache this"
 * without a special case: caching the empty source would key every empty file
 * to one entry.
 */
/* Lexicographic order, as strcmp: negative, zero or positive. Sorting a file
 * list has to be byte order to be stable, and there was no way to ask. */
orbit_int orbit_string_cmp_selfhost(orbit_string a, orbit_string b) {
    const char* x = a ? a : "";
    const char* y = b ? b : "";
    int r = strcmp(x, y);
    if (r < 0) return -1;
    if (r > 0) return 1;
    return 0;
}

/* Hash the running executable, not argv[0] (which may be a PATH lookup).
 * An unavailable or unreadable image disables the doctor cache. */
orbit_string orbit_compiler_identity_selfhost(void) {
#if defined(_WIN32) || defined(__APPLE__)
    char path[4096];
#endif
#ifdef _WIN32
    DWORD n = GetModuleFileNameA(NULL, path, (DWORD)sizeof(path));
    if (n == 0 || n >= sizeof(path)) return "";
#elif defined(__APPLE__)
    uint32_t size = sizeof(path);
    if (_NSGetExecutablePath(path, &size) != 0) return "";
#elif defined(__linux__)
    const char* executable = "/proc/self/exe";
#else
    return "";
#endif
#if defined(_WIN32) || defined(__APPLE__)
    const char* executable = path;
#endif
#if defined(_WIN32) || defined(__APPLE__) || defined(__linux__)
    FILE* f = fopen(executable, "rb");
    if (!f) return "";
    uint64_t h = UINT64_C(14695981039346656037);
    unsigned char buf[16384];
    size_t count;
    while ((count = fread(buf, 1, sizeof(buf), f)) != 0) {
        for (size_t i = 0; i < count; i++) {
            h ^= buf[i];
            h *= UINT64_C(1099511628211);
        }
    }
    int failed = ferror(f);
    if (fclose(f) != 0 || failed) return "";
    char out[17];
    snprintf(out, sizeof(out), "%016llx", (unsigned long long)h);
    return (orbit_string)orbit_arena_strdup(orbit_arena_get_global(), out);
#endif
}

orbit_string orbit_string_hash_selfhost(orbit_string s) {
    orbit_int n = orbit_string_len(s);
    if (n <= 0) return "";
    uint32_t h = 2166136261u;
    for (orbit_int i = 0; i < n; i++) {
        h ^= (uint32_t)(unsigned char)orbit_string_char_at_selfhost(s, i);
        h *= 16777619u;
    }
    char out[9];
    static const char* digits = "0123456789abcdef";
    for (int i = 0; i < 8; i++) {
        out[i] = digits[(h >> ((7 - i) * 4)) & 0xF];
    }
    out[8] = '\0';
    return (orbit_string)orbit_arena_strdup(orbit_arena_get_global(), out);
}

// String/Int conversion helper
orbit_string orbit_int_to_string_selfhost(orbit_int value) {
    return (orbit_int_to_string)(orbit_arena_get_global(), value);
}

// O(1) character access: single indexed load, NO strlen, NO bounds check.
// Caller guarantees 0 <= index < len(s). Returns 0 when s is NULL.
orbit_int orbit_string_char_at_selfhost(orbit_string s, orbit_int index) {
    return s ? (unsigned char)s[index] : 0;
}

orbit_string orbit_string_from_char_selfhost(orbit_int code) {
    return orbit_string_from_char(orbit_arena_get_global(), code);
}

// Chunk buffer for the self-hosted code generator. Handles ride in
// `string`-typed Orbit locals (opaque pointers, never inspected as text)
// because the self-host `int` type is 32 bits.
orbit_string orbit_cbuf_create_selfhost(void) {
    OrbitCBuf* buf = orbit_cbuf_create(orbit_arena_get_global(), ORBIT_CBUF_INIT_CAP);
    if (!buf) return "";
    return (orbit_string)(void*)buf;
}

void orbit_cbuf_append_selfhost(orbit_string buf, orbit_string s) {
    if (!buf) return;
    orbit_cbuf_append((OrbitCBuf*)(void*)buf, s);
}

orbit_string orbit_cbuf_build_selfhost(orbit_string buf) {
    if (!buf) return "";
    return orbit_cbuf_build((OrbitCBuf*)(void*)buf);
}

// One-line memory snapshot of the global arena for the Phase-1 memory
// report (enabled by ORBIT_MEM_REPORT=1). Allocation-free on the opt-out
// path: a single getenv. Format: "used=12MB peak=34MB allocs=5678".
orbit_string orbit_mem_report_selfhost(void) {
    OrbitArena* a = orbit_arena_get_global();
    uint64_t allocs;
    char* out;
    if (!a) return "";
    allocs = orbit_arena_alloc_count(a);
    if (allocs > 2147483647ull) allocs = 2147483647ull;
    out = (char*)orbit_alloc(a, 96);
    if (!out) return "";
    snprintf(out, 96, "used=%uMB peak=%uMB allocs=%u",
             (unsigned)(orbit_arena_used(a) >> 20),
             (unsigned)(orbit_arena_peak_used(a) >> 20),
             (unsigned)allocs);
    return out;
}
#ifdef ORBIT_SELFHOST_BUILD
#endif

#endif
