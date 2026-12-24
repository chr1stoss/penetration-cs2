#pragma once
#include <cstdint>
extern "C" std::uintptr_t _beginthreadex(void*, unsigned, unsigned (__stdcall*)(void*), void*, unsigned, unsigned*);
