// Has stat and readdir of a 32-bit build for glibc give inode numbers of 64 bits. Else they fail
// where a number needs more than 32, as on a large XFS (#448, #450). A file that calls them
// includes this before all else, as the first system header reads it. .clang-format leaves it
// there, and a static_assert beside the calls fails in such a build where it is not.
//
// It replaces what the flags or a parent project say. Android is left out: its numbers there have
// 64 bits anyway, and its <cstdio> would lack functions before API 24.

#pragma once

#if defined(__linux__) && !defined(__ANDROID__) && !defined(__LP64__)
#undef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
