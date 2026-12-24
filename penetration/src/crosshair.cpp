#include "crosshair_api.h"

#include <Windows.h>
#include <winnt.h>
#include <process.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>

namespace {

constexpr unsigned int kApiVersion = 35U;
constexpr DWORD kExpectedTimeDateStamp = 0x6B208D87U; // supplied client.dll, 2026-12-15 00:44:55 UTC
constexpr DWORD kExpectedSizeOfImage = 0x02996000U;
// World/brush-only bullet mask. The forum implementation uses 0x1C300B with
// a target entity pointer and explicitly detects that target in each trace
// update. This DLL deliberately keeps player/hitbox contents out of the native
// trace because target candidates and their first-hit distances are handled in
// Lua; only world geometry is sent to HandleBulletPenetration.
constexpr std::uint64_t kWorldBulletMask = 0x0400400BULL;
static_assert(kWorldBulletMask == 0x0400400BULL, "World-only shot mask mismatch");
constexpr std::size_t kTraceArrayCount = 0x80;
// Disassembly of the supplied client.dll confirms TraceArrayElement stride 0x38.
// The 0x80-entry inline array ends at 0x1C18, immediately before the update vector.
constexpr std::size_t kTraceArrayStride = 0x38;
constexpr std::size_t kTraceArrayOffset = 0x18;
constexpr std::size_t kTraceDataSize = 0x1D60;
constexpr std::size_t kUpdateValueStride = 0x18;
constexpr std::size_t kTraceDataArrayPointerOffset = 0x08;
constexpr std::size_t kTraceDataArrayCapacityOffset = 0x10;
constexpr std::size_t kTraceDataArrayFlagsOffset = 0x14;
constexpr std::size_t kTraceDataUpdateCapacityOffset = 0x1C30;
constexpr std::size_t kTraceDataUpdateFlagsOffset = 0x1C34;
constexpr std::size_t kTraceDataInlineUpdatesOffset = 0x1C38;
constexpr std::size_t kTraceDataUpdateCountOffset = 0x1C20;
constexpr std::size_t kTraceDataUpdatePointerOffset = 0x1C28;
constexpr std::size_t kTraceDataStartOffset = 0x1CF8;
constexpr std::size_t kTraceDataEndOffset = 0x1D04;
// UpdateValue length modifiers are normalized against BulletStats::range.
// Keep the full weapon-range ray and use the Lua hitbox entry distance only
// as a semantic cutoff: world surfaces beyond a visible target must not
// override the On-enemy color. A small tolerance absorbs float rounding at
// a surface/hitbox boundary without admitting walls meaningfully behind it.
constexpr float kSurfaceLimitEpsilon = 0.25F;

struct Vec3 {
    float x;
    float y;
    float z;
};
static_assert(sizeof(Vec3) == 12, "Vec3 ABI must be 12 bytes");

struct WeaponProfile {
    int item_id;
    float damage;
    float penetration;
    float range_modifier;
};

// Values sourced from weapons.vdata build 1.42.0.1 (2026-12-07).
// Range itself is supplied by combat.context().range at runtime.
constexpr WeaponProfile kWeapons[] = {
    { 9, 115.0F, 2.5F, 0.99F}, // AWP
    {11,  80.0F, 2.5F, 0.98F}, // G3SG1
    {38,  80.0F, 2.5F, 0.98F}, // SCAR-20
    {40,  88.0F, 2.5F, 0.98F}, // SSG 08
    { 7,  36.0F, 2.0F, 0.98F}, // AK-47
    { 8,  28.0F, 2.0F, 0.98F}, // AUG
    { 1,  53.0F, 2.0F, 0.85F}, // Desert Eagle
    {10,  30.0F, 2.0F, 0.96F}, // FAMAS
    {13,  30.0F, 2.0F, 0.98F}, // Galil AR
    {14,  32.0F, 2.0F, 0.97F}, // M249
    {60,  38.0F, 2.0F, 0.94F}, // M4A1-S
    {16,  33.0F, 2.0F, 0.97F}, // M4A4
    {28,  35.0F, 2.0F, 0.97F}, // Negev
    {64,  86.0F, 2.0F, 0.94F}, // R8 Revolver
    {39,  30.0F, 2.0F, 0.98F}, // SG 553
    {63,  31.0F, 1.0F, 0.85F}, // CZ75-Auto
    { 2,  38.0F, 1.0F, 0.79F}, // Dual Berettas
    { 3,  32.0F, 1.0F, 0.81F}, // Five-SeveN
    { 4,  30.0F, 1.0F, 0.85F}, // Glock-18
    {17,  29.0F, 1.0F, 0.80F}, // MAC-10
    {27,  30.0F, 1.0F, 0.45F}, // MAG-7
    {23,  28.0F, 1.0F, 0.87F}, // MP5-SD
    {33,  30.0F, 1.0F, 0.87F}, // MP7
    {34,  26.0F, 1.0F, 0.87F}, // MP9
    {35,  26.0F, 1.0F, 0.70F}, // Nova
    {32,  35.0F, 1.0F, 0.91F}, // P2000
    {36,  38.0F, 1.0F, 0.90F}, // P250
    {19,  26.0F, 1.0F, 0.86F}, // P90
    {26,  27.0F, 1.0F, 0.80F}, // PP-Bizon
    {29,  32.0F, 1.0F, 0.45F}, // Sawed-Off
    {30,  33.0F, 1.0F, 0.79F}, // Tec-9
    {24,  35.0F, 1.0F, 0.75F}, // UMP-45
    {61,  35.0F, 1.0F, 0.91F}, // USP-S
    {25,  20.0F, 1.0F, 0.70F}, // XM1014
};

const WeaponProfile* find_weapon(int item_id) noexcept {
    for (const auto& weapon : kWeapons) {
        if (weapon.item_id == item_id) {
            return &weapon;
        }
    }
    return nullptr;
}

bool finite_vec(const float* value) noexcept {
    return value != nullptr
        && std::isfinite(value[0])
        && std::isfinite(value[1])
        && std::isfinite(value[2]);
}

bool readable_range(const void* address, std::size_t size) noexcept {
    if (address == nullptr || size == 0) {
        return false;
    }
    const auto begin = reinterpret_cast<std::uintptr_t>(address);
    if (begin > (std::numeric_limits<std::uintptr_t>::max)() - size) {
        return false;
    }
    const auto end = begin + size;
    auto cursor = begin;
    while (cursor < end) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<const void*>(cursor), &mbi, sizeof(mbi)) != sizeof(mbi)) {
            return false;
        }
        if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) {
            return false;
        }
        const auto region_begin = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
        const auto region_end = region_begin + mbi.RegionSize;
        if (region_end <= cursor) {
            return false;
        }
        cursor = region_end < end ? region_end : end;
    }
    return true;
}

template <std::size_t N>
std::size_t collect_matches(const std::uint8_t* begin, std::size_t length,
                            const std::array<std::uint8_t, N>& pattern,
                            const std::uint8_t** output, std::size_t output_capacity) noexcept {
    if (begin == nullptr || length < N) return 0;
    std::size_t count = 0;
    for (std::size_t i = 0; i <= length - N; ++i) {
        if (begin[i] == pattern[0] && std::memcmp(begin + i, pattern.data(), N) == 0) {
            if (output != nullptr && count < output_capacity) output[count] = begin + i;
            ++count;
        }
    }
    return count;
}

struct ParsedPattern {
    std::array<std::uint8_t, 64> bytes{};
    std::array<bool, 64> wildcard{};
    std::size_t length = 0;
};

int hex_digit_value(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool parse_pattern_text(const char* text, ParsedPattern& out) noexcept {
    out = {};
    if (text == nullptr) return false;
    const char* cursor = text;
    while (*cursor != '\0') {
        while (*cursor == ' ' || *cursor == '\t' || *cursor == '\r' || *cursor == '\n') ++cursor;
        if (*cursor == '\0') break;
        if (out.length >= out.bytes.size()) return false;
        if (*cursor == '?') {
            ++cursor;
            if (*cursor == '?') ++cursor;
            out.wildcard[out.length] = true;
            ++out.length;
            if (*cursor != '\0' && *cursor != ' ' && *cursor != '\t' && *cursor != '\r' && *cursor != '\n') return false;
            continue;
        }
        const int hi = hex_digit_value(cursor[0]);
        const int lo = cursor[1] == '\0' ? -1 : hex_digit_value(cursor[1]);
        if (hi < 0 || lo < 0) return false;
        if (cursor[2] != '\0' && cursor[2] != ' ' && cursor[2] != '\t' && cursor[2] != '\r' && cursor[2] != '\n') return false;
        out.bytes[out.length] = static_cast<std::uint8_t>((hi << 4) | lo);
        ++out.length;
        cursor += 2;
    }
    return out.length != 0;
}

std::size_t collect_masked_matches(const std::uint8_t* begin, std::size_t length,
                                   const ParsedPattern& pattern,
                                   const std::uint8_t** output, std::size_t output_capacity) noexcept {
    if (begin == nullptr || pattern.length == 0 || length < pattern.length) return 0;
    std::size_t count = 0;
    for (std::size_t offset = 0; offset <= length - pattern.length; ++offset) {
        bool match = true;
        for (std::size_t i = 0; i < pattern.length; ++i) {
            if (!pattern.wildcard[i] && begin[offset + i] != pattern.bytes[i]) {
                match = false;
                break;
            }
        }
        if (match) {
            if (output != nullptr && count < output_capacity) output[count] = begin + offset;
            ++count;
        }
    }
    return count;
}

bool pattern_parser_self_test() noexcept {
    ParsedPattern create{};
    ParsedPattern init_data{};
    ParsedPattern handle{};
    ParsedPattern filter{};
    ParsedPattern get_info{};
    ParsedPattern sample_pattern{};
    if (!parse_pattern_text("48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 41 56 41 57 48 83 EC ? ? ? ? ? 4D 8D 71", create)
        || !parse_pattern_text("48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8D 79 ? 33 F6 C7 47", init_data)
        || !parse_pattern_text("48 8B C4 44 89 48 ? 48 89 50 ? 48 89 48 ? 55 57", handle)
        || !parse_pattern_text("48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 0F B6 41 ? 33 FF 24", filter)
        || !parse_pattern_text("48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 48 81 EC ? ? ? ? 48 8B E9 0F 29 74 24 ? 48 8B CA 49 8B F9", get_info)
        || !parse_pattern_text("48 89 5C 24 ? 4D 8D 71", sample_pattern)) {
        return false;
    }
    if (create.length != 31 || init_data.length != 23 || handle.length != 17
        || filter.length != 22 || get_info.length != 37 || sample_pattern.length != 8) {
        return false;
    }
    const std::uint8_t sample[] = {0xCC, 0x48, 0x89, 0x5C, 0x24, 0x20, 0x4D, 0x8D, 0x71};
    const std::uint8_t* matches[2]{};
    return collect_masked_matches(sample, sizeof(sample), sample_pattern, matches, 2) == 1
        && matches[0] == sample + 1;
}

template <std::size_t N>
const void* find_unique(const std::uint8_t* begin, std::size_t length,
                        const std::array<std::uint8_t, N>& pattern,
                        std::size_t* match_count_out = nullptr) noexcept {
    if (begin == nullptr || length < N) {
        return nullptr;
    }
    const std::uint8_t* match = nullptr;
    std::size_t matches = 0;
    for (std::size_t i = 0; i <= length - N; ++i) {
        if (begin[i] == pattern[0] && std::memcmp(begin + i, pattern.data(), N) == 0) {
            match = begin + i;
            if (++matches > 1) {
                if (match_count_out != nullptr) *match_count_out = matches;
                return nullptr;
            }
        }
    }
    if (match_count_out != nullptr) *match_count_out = matches;
    return matches == 1 ? match : nullptr;
}

struct alignas(16) TraceFilter {
    // The exact initializer stores a byte at +0x40; keep a 0x50-byte aligned
    // backing object rather than the undersized 0x40-byte buffer used in v30.
    std::byte bytes[0x50]{};
};
static_assert(sizeof(TraceFilter) == 0x50, "TraceFilter ABI mismatch");
static_assert(alignof(TraceFilter) == 16, "TraceFilter alignment mismatch");

// ABI recovered from the exact supplied client.dll: TraceCreate receives
// TraceData*, start Vec3*, direction/delta Vec3*, TraceFilter*, penetration
// count, and a final bool. The vectors are pointers, not by-value arguments.
using TraceFilterInitFn = void* (__fastcall*)(void*, const void*, std::uintptr_t, int, int);
using TraceDataInitFn = void* (__fastcall*)(void*);
// This client.dll build uses the six-argument ABI visible in CreateTrace: the
// two Vec3 values are passed by pointer, followed by filter, penetration count
// and a bool. The longer nine-argument reference is not this build's ABI.
using TraceCreateFn = void (__fastcall*)(void*, const Vec3*, const Vec3*, void*, int, bool);
// Current client ABI: TraceData*, BulletStats*, UpdateValue*, context/team int,
// optional show-impacts storage pointer. The world-only filter excludes player entities.
using HandleBulletPenetrationFn = bool (__fastcall*)(void*, void*, void*, int, void*);

struct NativeApi {
    HMODULE client_module;
    TraceFilterInitFn filter_init;
    TraceDataInitFn trace_data_init;
    TraceCreateFn trace_create;
    HandleBulletPenetrationFn handle_penetration;
};

NativeApi g_api{};
SRWLOCK g_api_lock = SRWLOCK_INIT;
HMODULE g_resolver_module = nullptr;
volatile LONG g_resolver_state = 0; // 0 idle, 1 running, 2 ready, 3 failed
volatile LONG g_resolver_worker_count = 0;

// Exported Lua calls take a shared lifecycle lease. Shutdown takes the
// exclusive lease, preventing any new call from entering after shutdown starts.
SRWLOCK g_lifecycle_lock = SRWLOCK_INIT;
volatile LONG g_shutdown_started = 0;
volatile LONG g_shutdown_complete = 0;
volatile LONG g_active_export_calls = 0;

struct ResolverWorkerContext {
    HMODULE client_module{};
    HMODULE self_reference{};
};
ResolverWorkerContext g_resolver_context{};
HANDLE g_resolver_thread_handle = nullptr;

class ExportCallGuard {
public:
    ExportCallGuard() noexcept {
        AcquireSRWLockShared(&g_lifecycle_lock);
        if (InterlockedCompareExchange(&g_shutdown_started, 0, 0) == 0) {
            InterlockedIncrement(&g_active_export_calls);
            m_entered = true;
        } else {
            ReleaseSRWLockShared(&g_lifecycle_lock);
        }
    }

    ~ExportCallGuard() noexcept {
        if (m_entered) {
            InterlockedDecrement(&g_active_export_calls);
            ReleaseSRWLockShared(&g_lifecycle_lock);
        }
    }

    explicit operator bool() const noexcept { return m_entered; }

    ExportCallGuard(const ExportCallGuard&) = delete;
    ExportCallGuard& operator=(const ExportCallGuard&) = delete;

private:
    bool m_entered = false;
};

bool resolve_client(HMODULE module, NativeApi& out) noexcept {
    if (module == nullptr || GetModuleHandleW(L"client.dll") != module
        || !readable_range(module, sizeof(IMAGE_DOS_HEADER))) {

        return false;
    }

    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(module);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 0x100000) {

        return false;
    }
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
        reinterpret_cast<const std::uint8_t*>(module) + dos->e_lfanew);
    if (!readable_range(nt, sizeof(IMAGE_NT_HEADERS64))) {

        return false;
    }
    if (nt->Signature != IMAGE_NT_SIGNATURE
        || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64
        || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC
        || nt->FileHeader.TimeDateStamp != kExpectedTimeDateStamp
        || nt->OptionalHeader.SizeOfImage != kExpectedSizeOfImage
        || nt->FileHeader.SizeOfOptionalHeader != sizeof(IMAGE_OPTIONAL_HEADER64)
        || nt->FileHeader.NumberOfSections == 0
        || nt->FileHeader.NumberOfSections > 96) {

        return false;
    }

    const auto* section = IMAGE_FIRST_SECTION(nt);
    if (!readable_range(section,
            static_cast<std::size_t>(nt->FileHeader.NumberOfSections) * sizeof(IMAGE_SECTION_HEADER))) {
        return false;
    }
    const std::uint8_t* text_begin = nullptr;
    std::size_t text_size = 0;
    for (unsigned int i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        char section_name[9]{};
        std::memcpy(section_name, section[i].Name, 8);
        if (std::strcmp(section_name, ".text") == 0) {
            const std::size_t virtual_size = section[i].Misc.VirtualSize;
            const std::size_t raw_size = section[i].SizeOfRawData;
            text_size = virtual_size < raw_size ? virtual_size : raw_size;
            const std::size_t rva = section[i].VirtualAddress;
            if (rva >= nt->OptionalHeader.SizeOfImage
                || text_size == 0 || text_size > nt->OptionalHeader.SizeOfImage - rva) {
                return false;
            }
            text_begin = reinterpret_cast<const std::uint8_t*>(module) + rva;
            break;
        }
    }
    if (text_begin == nullptr || !readable_range(text_begin, text_size)) {
        return false;
    }

    ParsedPattern create_pattern{};
    ParsedPattern init_data_pattern{};
    ParsedPattern handle_pattern{};
    ParsedPattern filter_pattern{};
    const bool patterns_valid =
        parse_pattern_text("48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 41 56 41 57 48 83 EC ? ? ? ? ? 4D 8D 71", create_pattern)
        && parse_pattern_text("48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8D 79 ? 33 F6 C7 47", init_data_pattern)
        && parse_pattern_text("48 8B C4 44 89 48 ? 48 89 50 ? 48 89 48 ? 55 57", handle_pattern)
        && parse_pattern_text("48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 0F B6 41 ? 33 FF 24", filter_pattern);
    if (!patterns_valid) {

        return false;
    }

    const std::uint8_t* create_matches[2]{};
    const std::uint8_t* init_data_matches[2]{};
    const std::uint8_t* handle_matches[2]{};
    const std::uint8_t* filter_matches[2]{};
    const std::size_t create_count = collect_masked_matches(text_begin, text_size, create_pattern, create_matches, 2);
    const std::size_t init_data_count = collect_masked_matches(text_begin, text_size, init_data_pattern, init_data_matches, 2);
    const std::size_t handle_count = collect_masked_matches(text_begin, text_size, handle_pattern, handle_matches, 2);
    const std::size_t filter_count = collect_masked_matches(text_begin, text_size, filter_pattern, filter_matches, 2);

    const bool resolved = create_count == 1 && init_data_count == 1
        && handle_count == 1 && filter_count == 1;
    if (!resolved) {

        return false;
    }

    out = {};
    out.client_module = module;
    out.filter_init = reinterpret_cast<TraceFilterInitFn>(const_cast<std::uint8_t*>(filter_matches[0]));
    out.trace_data_init = reinterpret_cast<TraceDataInitFn>(const_cast<std::uint8_t*>(init_data_matches[0]));
    out.trace_create = reinterpret_cast<TraceCreateFn>(const_cast<std::uint8_t*>(create_matches[0]));
    out.handle_penetration = reinterpret_cast<HandleBulletPenetrationFn>(const_cast<std::uint8_t*>(handle_matches[0]));

    return true;
}

unsigned __stdcall resolver_worker_proc(void* parameter) noexcept {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    const auto* context = static_cast<const ResolverWorkerContext*>(parameter);
    const HMODULE target_module = context->client_module;
    NativeApi resolved{};
    bool success = false;
#if defined(_MSC_VER)
    __try {
        success = resolve_client(target_module, resolved);
    } __except (EXCEPTION_EXECUTE_HANDLER) {

        success = false;
    }
#else
    success = resolve_client(target_module, resolved);
#endif

    AcquireSRWLockExclusive(&g_api_lock);
    if (g_resolver_module == target_module && GetModuleHandleW(L"client.dll") == target_module) {
        if (success) {
            g_api = resolved;
            InterlockedExchange(&g_resolver_state, 2);
        } else {
            g_api = {};
            InterlockedExchange(&g_resolver_state, 3);
        }
    } else {
        g_api = {};
        InterlockedExchange(&g_resolver_state, 0);
    }
    ReleaseSRWLockExclusive(&g_api_lock);

    // The worker returns normally so the _beginthreadex CRT wrapper can run
    // its thread-local cleanup. Its ordinary module reference is retained in
    // g_resolver_context until shutdown waits on this thread and releases it.

    InterlockedDecrement(&g_resolver_worker_count);
    return 0;
}

bool request_resolution_async() noexcept {
    if (InterlockedCompareExchange(&g_shutdown_started, 0, 0) != 0) return false;
    const HMODULE client_module = GetModuleHandleW(L"client.dll");
    if (client_module == nullptr) return false;

    HANDLE previous_thread = nullptr;
    HMODULE previous_reference = nullptr;
    AcquireSRWLockExclusive(&g_api_lock);
    if (g_api.client_module == client_module && g_api.trace_data_init != nullptr
        && g_api.filter_init != nullptr && g_api.trace_create != nullptr
        && g_api.handle_penetration != nullptr) {
        InterlockedExchange(&g_resolver_state, 2);
        ReleaseSRWLockExclusive(&g_api_lock);
        return true;
    }

    // Never launch a second resolver while the first one is still running,
    // even if client.dll is replaced during a game transition.
    const LONG current_state = InterlockedCompareExchange(&g_resolver_state, 0, 0);
    if (current_state == 1) {
        ReleaseSRWLockExclusive(&g_api_lock);
        return true;
    }

    if (g_resolver_module != client_module) {
        g_api = {};
        g_resolver_module = client_module;
        InterlockedExchange(&g_resolver_state, 0);
    }
    const LONG state = InterlockedCompareExchange(&g_resolver_state, 0, 0);
    if (state != 0) {
        ReleaseSRWLockExclusive(&g_api_lock);
        return state == 2;
    }

    previous_thread = g_resolver_thread_handle;
    previous_reference = g_resolver_context.self_reference;
    g_resolver_thread_handle = nullptr;
    InterlockedExchange(&g_resolver_state, 1);
    ReleaseSRWLockExclusive(&g_api_lock);

    // A previous resolver may have just completed. Wait outside g_api_lock
    // because its completion path also uses that lock. Do not release its
    // module reference unless the thread is confirmed to have exited.
    if (previous_thread != nullptr) {
        const DWORD wait_result = WaitForSingleObject(previous_thread, INFINITE);
        if (wait_result != WAIT_OBJECT_0) {
            AcquireSRWLockExclusive(&g_api_lock);
            g_resolver_thread_handle = previous_thread;
            InterlockedExchange(&g_resolver_state, 3);
            ReleaseSRWLockExclusive(&g_api_lock);

            return false;
        }
        CloseHandle(previous_thread);
        if (previous_reference != nullptr) {
            FreeLibrary(previous_reference);
        }
    }

    AcquireSRWLockExclusive(&g_api_lock);
    g_resolver_context = {};
    ReleaseSRWLockExclusive(&g_api_lock);

    // Take an ordinary module reference for the worker. Unlike PIN, this
    // reference is released by shutdown after the worker has fully exited.
    HMODULE self_reference = nullptr;
    const DWORD reference_flags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS;
    if (!GetModuleHandleExW(reference_flags,
            reinterpret_cast<LPCWSTR>(&crosshair_api_version), &self_reference)) {
        AcquireSRWLockExclusive(&g_api_lock);
        InterlockedExchange(&g_resolver_state, 3);
        ReleaseSRWLockExclusive(&g_api_lock);

        return false;
    }

    AcquireSRWLockExclusive(&g_api_lock);
    g_resolver_context.client_module = client_module;
    g_resolver_context.self_reference = self_reference;
    ReleaseSRWLockExclusive(&g_api_lock);
    unsigned int thread_id = 0;
    InterlockedIncrement(&g_resolver_worker_count);
    const uintptr_t thread = _beginthreadex(nullptr, 0, resolver_worker_proc,
        &g_resolver_context, 0, &thread_id);
    if (thread == 0) {
        InterlockedDecrement(&g_resolver_worker_count);
        FreeLibrary(self_reference);
        AcquireSRWLockExclusive(&g_api_lock);
        g_resolver_context = {};
        InterlockedExchange(&g_resolver_state, 3);
        ReleaseSRWLockExclusive(&g_api_lock);

        return false;
    }

    AcquireSRWLockExclusive(&g_api_lock);
    g_resolver_thread_handle = reinterpret_cast<HANDLE>(thread);
    ReleaseSRWLockExclusive(&g_api_lock);

    return true;
}

bool get_native_api(NativeApi& out) noexcept {
    const HMODULE current = GetModuleHandleW(L"client.dll");
    if (current == nullptr) return false;

    AcquireSRWLockExclusive(&g_api_lock);
    const bool ready = g_api.client_module == current
        && g_api.trace_data_init != nullptr && g_api.filter_init != nullptr
        && g_api.trace_create != nullptr && g_api.handle_penetration != nullptr;
    if (ready) out = g_api;
    ReleaseSRWLockExclusive(&g_api_lock);
    if (ready) return true;

    // Never scan the client image from the game callback. The resolver is
    // started by the loader/API handshake and this fallback only queues work.
    request_resolution_async();
    return false;
}

#pragma pack(push, 1)
struct UpdateValue {
    // The first two floats are passed through to the engine unchanged.
    float previous_length_mod;
    float current_length_mod;
    std::byte pad0[8];
    std::int16_t handle_index;
    std::byte pad1[2];
    // HandleBulletPenetration checks bit 0 at offset 0x14 to distinguish
    // ordinary range updates from an actual surface update.
    std::uint8_t surface_flag;
    std::byte pad2[3];
};
#pragma pack(pop)
static_assert(sizeof(UpdateValue) == kUpdateValueStride, "UpdateValue layout mismatch");
static_assert(offsetof(UpdateValue, handle_index) == 0x10, "UpdateValue.handle_index mismatch");
static_assert(offsetof(UpdateValue, surface_flag) == 0x14, "UpdateValue.surface_flag offset mismatch");

struct BulletStats {
    float damage;
    float penetration;
    // Current client disassembly reads range_modifier at +0x08 and range at +0x0C.
    float range_modifier;
    float range;
    std::int32_t penetration_count;
    std::uint8_t failed;
    std::uint8_t padding[3];
};
static_assert(sizeof(BulletStats) == 0x18, "BulletStats layout mismatch");
static_assert(offsetof(BulletStats, range_modifier) == 0x08, "BulletStats.range_modifier offset mismatch");
static_assert(offsetof(BulletStats, range) == 0x0C, "BulletStats.range offset mismatch");

struct alignas(16) TraceData {
    std::int32_t unknown0{};
    float unknown4{52.0F};
    void* array_pointer{};
    std::int32_t array_capacity{};
    std::uint32_t array_flags{};
    std::byte array[kTraceArrayCount * kTraceArrayStride]{};
    std::uint8_t array_tail_flag{};
    std::byte pad0[7]{};
    std::int32_t update_count{};
    std::byte update_count_padding[4]{};
    UpdateValue* update_values{};
    std::int32_t update_capacity{};
    std::uint32_t update_flags{};
    UpdateValue inline_updates[8]{};
    Vec3 start{};
    Vec3 end{};
    float trace_range_factor{};
    std::uint8_t terminal_flag{};
    std::byte tail[0x4B]{};
};
static_assert(offsetof(TraceData, array_pointer) == kTraceDataArrayPointerOffset, "TraceData.array_pointer mismatch");
static_assert(offsetof(TraceData, array_capacity) == kTraceDataArrayCapacityOffset, "TraceData.array_capacity mismatch");
static_assert(offsetof(TraceData, array_flags) == kTraceDataArrayFlagsOffset, "TraceData.array_flags mismatch");
static_assert(offsetof(TraceData, array) == kTraceArrayOffset, "TraceData.array mismatch");
static_assert(offsetof(TraceData, array_tail_flag) == 0x1C18, "TraceData.array_tail_flag mismatch");
static_assert(sizeof(TraceData::update_count) == 4, "TraceData.update_count must be a dword");
static_assert(offsetof(TraceData, update_count) == kTraceDataUpdateCountOffset, "TraceData.update_count mismatch");
static_assert(offsetof(TraceData, update_values) == kTraceDataUpdatePointerOffset, "TraceData.update_values mismatch");
static_assert(offsetof(TraceData, update_capacity) == kTraceDataUpdateCapacityOffset, "TraceData.update_capacity mismatch");
static_assert(offsetof(TraceData, update_flags) == kTraceDataUpdateFlagsOffset, "TraceData.update_flags mismatch");
static_assert(offsetof(TraceData, inline_updates) == kTraceDataInlineUpdatesOffset, "TraceData.inline_updates mismatch");
static_assert(offsetof(TraceData, start) == kTraceDataStartOffset, "TraceData.start mismatch");
static_assert(offsetof(TraceData, end) == kTraceDataEndOffset, "TraceData.end mismatch");
static_assert(offsetof(TraceData, trace_range_factor) == 0x1D10, "TraceData.trace_range_factor mismatch");
static_assert(offsetof(TraceData, terminal_flag) == 0x1D14, "TraceData.terminal_flag mismatch");
static_assert(sizeof(TraceData) == kTraceDataSize, "TraceData size mismatch");

bool make_ray_delta(const float* forward, float distance, Vec3& delta) noexcept {
    if (!finite_vec(forward) || !std::isfinite(distance) || distance <= 0.0F) {
        return false;
    }
    const float length_squared = forward[0] * forward[0]
        + forward[1] * forward[1] + forward[2] * forward[2];
    if (!std::isfinite(length_squared) || length_squared <= 1.0e-8F) {
        return false;
    }
    const float inverse_length = 1.0F / std::sqrt(length_squared);
    delta = Vec3{
        forward[0] * inverse_length * distance,
        forward[1] * inverse_length * distance,
        forward[2] * inverse_length * distance
    };
    return std::isfinite(delta.x) && std::isfinite(delta.y) && std::isfinite(delta.z);
}

bool update_within_surface_limit(
    float current_length_mod, float weapon_range, float surface_limit, float& event_distance) noexcept {
    if (!std::isfinite(current_length_mod) || current_length_mod < 0.0F
        || !std::isfinite(weapon_range) || weapon_range <= 0.0F
        || !std::isfinite(surface_limit) || surface_limit < 0.0F) {
        return false;
    }
    event_distance = current_length_mod * weapon_range;
    return std::isfinite(event_distance)
        && event_distance <= surface_limit + kSurfaceLimitEpsilon;
}

int probe_first_surface_impl(
    const float* eye, const float* forward, int item_id,
    float probe_distance, float weapon_range) {
    if (!finite_vec(eye) || !finite_vec(forward)
        || !std::isfinite(probe_distance) || probe_distance <= 0.0F
        || !std::isfinite(weapon_range) || weapon_range <= 1.0F
        || weapon_range > 16384.0F || probe_distance > weapon_range) {
        return -1;
    }

    const auto* profile = find_weapon(item_id);
    if (profile == nullptr) return -2;

    const Vec3 start{eye[0], eye[1], eye[2]};
    Vec3 delta{};
    if (!make_ray_delta(forward, weapon_range, delta)) return -1;

    NativeApi api{};
    if (!get_native_api(api)) return -3;

    TraceData trace{};
    trace.array_pointer = nullptr;
    trace.array_capacity = 0;
    trace.array_flags = 0;
    trace.array_tail_flag = 0xFFU;
    trace.update_count = -1;
    trace.update_values = nullptr;
    trace.update_capacity = 0;
    trace.update_flags = 0;
    trace.trace_range_factor = 0.0F;
    trace.terminal_flag = 0xFFU;
    void* init_result = api.trace_data_init(&trace);

    const bool init_header_valid = init_result == &trace
        && trace.array_pointer == trace.array
        && trace.array_capacity == static_cast<std::int32_t>(kTraceArrayCount)
        && trace.array_flags == 0x80000000U
        && trace.array_tail_flag == 0U
        && trace.update_count == 0
        && trace.update_values == trace.inline_updates
        && trace.update_capacity == 8
        && trace.update_flags == 0x80000000U
        && trace.trace_range_factor == 1.0F
        && trace.terminal_flag == 0U
        && trace.unknown4 == 52.0F;
    if (!init_header_valid) return -1;

    TraceFilter filter{};
    void* filter_init_result = api.filter_init(filter.bytes, nullptr, kWorldBulletMask, 3, 7);
    if (filter_init_result != filter.bytes) return -1;

    trace.start = start;
    api.trace_create(&trace, &start, &delta, filter.bytes, 4, false);

    if (trace.update_count < 0 || trace.update_count > 128) return -1;
    if (trace.update_count == 0) return 0;
    if (trace.update_values == nullptr || trace.update_capacity < trace.update_count
        || trace.update_capacity > 128
        || !readable_range(trace.update_values,
            static_cast<std::size_t>(trace.update_count) * sizeof(UpdateValue))) {
        return -1;
    }
    if (trace.array_pointer != trace.array
        || trace.array_capacity != static_cast<std::int32_t>(kTraceArrayCount)
        || trace.array_flags != 0x80000000U
        || !readable_range(trace.array_pointer,
            static_cast<std::size_t>(trace.array_capacity) * kTraceArrayStride)) {
        return -1;
    }

    // First-surface penetrability is independent of distance falloff.
    BulletStats initial_surface_stats{};
    initial_surface_stats.damage = profile->damage;
    initial_surface_stats.penetration = profile->penetration;
    initial_surface_stats.range = weapon_range;
    initial_surface_stats.range_modifier = profile->range_modifier;
    initial_surface_stats.penetration_count = 4;
    initial_surface_stats.failed = 0;

    for (std::int64_t index = 0; index < trace.update_count; ++index) {
        UpdateValue* update = trace.update_values + index;
        if (!readable_range(update, sizeof(UpdateValue))
            || !std::isfinite(update->previous_length_mod)
            || !std::isfinite(update->current_length_mod)
            || update->current_length_mod < 0.0F) {
            return -1;
        }

        float update_end_distance = 0.0F;
        if (!update_within_surface_limit(
                update->current_length_mod, weapon_range, probe_distance, update_end_distance)) {
            if (!std::isfinite(update_end_distance)) return -1;
            return 0;
        }

        const bool is_surface_update = (update->surface_flag & 0x01U) != 0U;
        if (!is_surface_update) {
            // Range-only updates are intentionally excluded from the material check.
            continue;
        }

        const std::uint16_t raw_handle = static_cast<std::uint16_t>(update->handle_index) & 0x7FFFU;
        if (raw_handle >= kTraceArrayCount) return -1;
        const auto* record = static_cast<const std::byte*>(trace.array_pointer)
            + static_cast<std::size_t>(raw_handle) * kTraceArrayStride;
        if (!readable_range(record, kTraceArrayStride)) return -1;

        BulletStats surface_stats = initial_surface_stats;
        const bool stopped = api.handle_penetration(&trace, &surface_stats, update, 0, nullptr);
        const bool penetrable = !stopped && surface_stats.failed == 0U
            && std::isfinite(surface_stats.damage) && surface_stats.damage > 0.0F
            && surface_stats.penetration_count >= 0;
        return penetrable ? 1 : 2;
    }

    return 0;
}

int cxx_guarded_probe(
    const float* eye, const float* forward, int item_id,
    float probe_distance, float weapon_range) noexcept {
    try {
        return probe_first_surface_impl(eye, forward, item_id, probe_distance, weapon_range);
    } catch (const std::exception&) {
        return -1;
    } catch (...) {
        return -1;
    }
}

int guarded_probe(
    const float* eye, const float* forward, int item_id,
    float probe_distance, float weapon_range) noexcept {
#if defined(_MSC_VER)
    __try {
        return cxx_guarded_probe(eye, forward, item_id, probe_distance, weapon_range);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
#else
    return cxx_guarded_probe(eye, forward, item_id, probe_distance, weapon_range);
#endif
}
} // namespace

unsigned int CROSSHAIR_CALL crosshair_api_version(void) noexcept {
    ExportCallGuard call_guard;
    if (!call_guard) return kApiVersion;

    request_resolution_async();
    return kApiVersion;
}

int CROSSHAIR_CALL crosshair_weapon_supported(int weapon_item_id) noexcept {
    ExportCallGuard call_guard;
    if (!call_guard) return 0;
    const int supported = find_weapon(weapon_item_id) != nullptr ? 1 : 0;
    if (supported) request_resolution_async();
    return supported;
}

int CROSSHAIR_CALL crosshair_probe_first_surface(
    const float* eye,
    const float* forward,
    int weapon_item_id,
    float probe_distance,
    float weapon_range) noexcept {
    ExportCallGuard call_guard;
    if (!call_guard) return -3;
    if (find_weapon(weapon_item_id) == nullptr) {

        return -2;
    }
    return guarded_probe(eye, forward, weapon_item_id, probe_distance, weapon_range);
}

int CROSSHAIR_CALL crosshair_self_test(void) noexcept {

    if (!pattern_parser_self_test()) {

        return 0;
    }

    const auto* awp = find_weapon(9);
    const auto* ak = find_weapon(7);
    const auto* ssg08 = find_weapon(40);
    const auto* glock = find_weapon(4);
    if (awp == nullptr || ak == nullptr || ssg08 == nullptr || glock == nullptr
        || find_weapon(31) != nullptr) {
        return 0;
    }
    if (std::fabs(awp->damage - 115.0F) > 0.01F
        || std::fabs(awp->penetration - 2.5F) > 0.001F
        || std::fabs(awp->range_modifier - 0.99F) > 0.001F) {
        return 0;
    }
    if (std::fabs(ak->damage - 36.0F) > 0.01F || std::fabs(ak->penetration - 2.0F) > 0.001F) {
        return 0;
    }
    const float direction[3] = {2.0F, 0.0F, 0.0F};
    Vec3 delta{};
    if (!make_ray_delta(direction, 1000.0F, delta)
        || std::fabs(delta.x - 1000.0F) > 0.01F
        || std::fabs(delta.y) > 0.01F
        || std::fabs(delta.z) > 0.01F) {
        return 0;
    }
    // These profiles preserve the key weapon-relative distinction in the
    // user's test case: SSG 08 has higher penetration than Glock-18.
    if (std::fabs(ssg08->penetration - 2.5F) > 0.001F
        || std::fabs(glock->penetration - 1.0F) > 0.001F) {
        return 0;
    }
    float event_distance = 0.0F;
    if (!update_within_surface_limit(0.10F, 4096.0F, 500.0F, event_distance)
        || std::fabs(event_distance - 409.6F) > 0.01F) {
        return 0;
    }
    if (update_within_surface_limit(0.20F, 4096.0F, 500.0F, event_distance)) {
        return 0;
    }
    BulletStats awp_stats{};
    awp_stats.damage = awp->damage;
    awp_stats.penetration = awp->penetration;
    awp_stats.range = 8192.0F;
    awp_stats.range_modifier = awp->range_modifier;
    awp_stats.penetration_count = 4;
    awp_stats.failed = 0;
    if (std::fabs(awp_stats.range - 8192.0F) > 0.01F
        || std::fabs(awp_stats.range_modifier - 0.99F) > 0.001F
        || offsetof(BulletStats, range_modifier) != 0x08
        || offsetof(BulletStats, range) != 0x0C
        || offsetof(UpdateValue, handle_index) != 0x10) {
        return 0;
    }
    if (sizeof(TraceFilter) != 0x50 || alignof(TraceFilter) != 16
        || kWorldBulletMask != 0x0400400BULL || kTraceArrayStride != 0x38
        || sizeof(TraceData) != 0x1D60 || offsetof(TraceData, start) != 0x1CF8
        || offsetof(TraceData, update_count) != 0x1C20
        || sizeof(UpdateValue) != 0x18 || offsetof(UpdateValue, surface_flag) != 0x14) {
        return 0;
    }

    return 1;
}

void CROSSHAIR_CALL crosshair_shutdown(void) noexcept {
    // Exclusive acquisition waits until every in-flight exported call has
    // released its shared lease. After the flag is set, later calls fail fast.
    AcquireSRWLockExclusive(&g_lifecycle_lock);
    const LONG previous = InterlockedCompareExchange(&g_shutdown_started, 1, 0);
    ReleaseSRWLockExclusive(&g_lifecycle_lock);

    if (previous != 0) {
        while (InterlockedCompareExchange(&g_shutdown_complete, 0, 0) == 0) {
            Sleep(1);
        }
        return;
    }

    HANDLE resolver_thread = nullptr;
    AcquireSRWLockExclusive(&g_api_lock);
    resolver_thread = g_resolver_thread_handle;
    g_resolver_thread_handle = nullptr;
    ReleaseSRWLockExclusive(&g_api_lock);

    DWORD wait_result = WAIT_OBJECT_0;
    if (resolver_thread != nullptr) {
        wait_result = WaitForSingleObject(resolver_thread, INFINITE);
    }

    HMODULE worker_reference = nullptr;
    if (resolver_thread == nullptr || wait_result == WAIT_OBJECT_0) {
        if (resolver_thread != nullptr) CloseHandle(resolver_thread);
        AcquireSRWLockExclusive(&g_api_lock);
        worker_reference = g_resolver_context.self_reference;
        g_resolver_context = {};
        ReleaseSRWLockExclusive(&g_api_lock);
        if (worker_reference != nullptr) {
            // This call is made by the Lua shutdown thread, while the ffi.load
            // namespace is still referenced by native_lib. The worker has
            // already returned, so releasing its extra reference is safe.
            FreeLibrary(worker_reference);
        }
    } else {
        // Defensive fallback: retain both the thread handle and module ref if
        // Windows could not confirm worker exit. A delayed unload is safer
        // than unmapping code that might still be running.
        AcquireSRWLockExclusive(&g_api_lock);
        g_resolver_thread_handle = resolver_thread;
        ReleaseSRWLockExclusive(&g_api_lock);
    }
    InterlockedExchange(&g_shutdown_complete, 1);
}
