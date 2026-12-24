#pragma once
#include "Windows.h"
#pragma pack(push, 1)
struct IMAGE_DOS_HEADER { WORD e_magic; BYTE rest[58]; std::int32_t e_lfanew; };
struct IMAGE_FILE_HEADER { WORD Machine; WORD NumberOfSections; DWORD TimeDateStamp; DWORD PointerToSymbolTable; DWORD NumberOfSymbols; WORD SizeOfOptionalHeader; WORD Characteristics; };
struct IMAGE_DATA_DIRECTORY { DWORD VirtualAddress; DWORD Size; };
struct IMAGE_OPTIONAL_HEADER64 {
    WORD Magic; BYTE MajorLinkerVersion; BYTE MinorLinkerVersion; DWORD SizeOfCode; DWORD SizeOfInitializedData; DWORD SizeOfUninitializedData;
    DWORD AddressOfEntryPoint; DWORD BaseOfCode; std::uint64_t ImageBase; DWORD SectionAlignment; DWORD FileAlignment;
    WORD MajorOperatingSystemVersion; WORD MinorOperatingSystemVersion; WORD MajorImageVersion; WORD MinorImageVersion;
    WORD MajorSubsystemVersion; WORD MinorSubsystemVersion; DWORD Win32VersionValue; DWORD SizeOfImage; DWORD SizeOfHeaders;
    DWORD CheckSum; WORD Subsystem; WORD DllCharacteristics; std::uint64_t SizeOfStackReserve; std::uint64_t SizeOfStackCommit;
    std::uint64_t SizeOfHeapReserve; std::uint64_t SizeOfHeapCommit; DWORD LoaderFlags; DWORD NumberOfRvaAndSizes;
    IMAGE_DATA_DIRECTORY DataDirectory[16];
};
struct IMAGE_NT_HEADERS64 { DWORD Signature; IMAGE_FILE_HEADER FileHeader; IMAGE_OPTIONAL_HEADER64 OptionalHeader; };
struct IMAGE_SECTION_HEADER { BYTE Name[8]; union { DWORD VirtualSize; } Misc; DWORD VirtualAddress; DWORD SizeOfRawData; DWORD PointerToRawData; DWORD PointerToRelocations; DWORD PointerToLinenumbers; WORD NumberOfRelocations; WORD NumberOfLinenumbers; DWORD Characteristics; };
#pragma pack(pop)
#define IMAGE_DOS_SIGNATURE 0x5A4D
#define IMAGE_NT_SIGNATURE 0x00004550
#define IMAGE_FILE_MACHINE_AMD64 0x8664
#define IMAGE_NT_OPTIONAL_HDR64_MAGIC 0x20b
#define IMAGE_FIRST_SECTION(nt) reinterpret_cast<const IMAGE_SECTION_HEADER*>(reinterpret_cast<const std::uint8_t*>(&((nt)->OptionalHeader)) + (nt)->FileHeader.SizeOfOptionalHeader)
