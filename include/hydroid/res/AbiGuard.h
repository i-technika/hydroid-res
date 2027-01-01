#pragma once

// A program that uses the C++ API runs only with a shared hydroid-res of the minor version it was
// compiled with (README.md, "Compatibility"). On Linux and macOS the name it finds the library by
// has that version, but that of a DLL has none. So the headers of the C++ API include this one, and
// a program or a DLL compiled with it needs a function of the DLL that has the version in its name.
// Windows does not start it with a DLL of another minor version, and names the function that is
// missing. Nothing calls it. Without HYDROID_RES_SHARED there is no such check, though MSVC links
// the program to the DLL all the same.
//
// hydroid_res.h does not include this: a program of the C API alone runs with the DLL of any later
// 1.x (#474). Nor does ResId.h, which uses nothing of the DLL and has no struct that may change.

#include "hydroid/res/Export.h"
#include "hydroid/res/VersionNumber.h"

#if defined(_WIN32) && defined(HYDROID_RES_SHARED)

// hydroid_res_cpp_abi_<major>_<minor>
#define HYDROID_RES_CPP_ABI_JOIN(major, minor) hydroid_res_cpp_abi_##major##_##minor
#define HYDROID_RES_CPP_ABI_NAME(major, minor) HYDROID_RES_CPP_ABI_JOIN(major, minor)
#define HYDROID_RES_CPP_ABI \
  HYDROID_RES_CPP_ABI_NAME(HYDROID_RES_VERSION_MAJOR, HYDROID_RES_VERSION_MINOR)

#if defined(_MSC_VER) && !defined(HYDROID_RES_BUILDING)
// By the linker, so that no optimization leaves it out, and also where nothing else is used of the
// DLL. The C names of 32-bit x86 have an underscore before them.
#define HYDROID_RES_CPP_ABI_TEXT(name) #name
#define HYDROID_RES_CPP_ABI_STRING(name) HYDROID_RES_CPP_ABI_TEXT(name)
#if defined(_M_IX86)
#pragma comment(linker, "/include:_" HYDROID_RES_CPP_ABI_STRING(HYDROID_RES_CPP_ABI))
#else
#pragma comment(linker, "/include:" HYDROID_RES_CPP_ABI_STRING(HYDROID_RES_CPP_ABI))
#endif
#endif

#endif
