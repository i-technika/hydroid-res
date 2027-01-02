# hydroid-res

The Android resource system for Hydroid: a C++17 library that reads an Android `res/` folder and
resolves values exactly as Android does, for UIKit, GTK4 and WinUI 3. Design and roadmap:
[Hydroid resource system: design and development roadmap](docs/design-and-roadmap.md).

## Layout

| Path | What |
| --- | --- |
| `include/hydroid/res/` | Public C++ headers |
| `include/hydroid_res.h` | Stable C API, used by the Swift adapter ([Compatibility](#compatibility)) |
| `Package.swift`, `Plugins/` | The Swift package, of the files of a release: the C API ([Using a package](#using-a-package)), and the plugin that compiles `res/` in Xcode ([In Xcode](#in-xcode)) |
| `src/core/` | Shared core: parsers, ResourceTable, Config matching, Theme/Style |
| `src/capi/` | C API implementation |
| `framework/` | The resources of the Android framework, AOSP's `core/res/res`, which `ResourceTable::addFramework` loads as the package `android` ([The framework](#the-framework)) |
| `tools/hydroid-rc/` | `hydroid-rc compile <res-folder> -o <file.hrt>` makes a `res/` folder a `.hrt` file, which loads at once ([Compiled tables](#compiled-tables)); `constants` writes what code names its resources by, as Android's `R` ([Resource constants](#resource-constants)); `dump`, `pick` and `xmltree` print either; `needs` lists what a `.hrt` file names of other packages ([A screen that an app downloads](#a-screen-that-an-app-downloads)); `shrink` makes the framework's smaller ([A smaller framework](#a-smaller-framework)) |
| `tests/` | GoogleTest unit and golden tests; `consumer/`, `csharp/`, `swift/` and `xcode/`, projects that use a package; `consumer-web/`, one for the web ([In a web project](#in-a-web-project)); `constants/`, programs that use the constants of `hydroid-rc`; and `abi/` and `source/`, a C program of an earlier version, which must run with this one, and a C++ one, which must compile with it ([Compatibility](#compatibility)) |
| `scripts/package/` | Makes the packages of a release, and tries them ([Making a release](#making-a-release)) |
| `scripts/xcode/` | What compiles `res/` in a build of Xcode ([In Xcode](#in-xcode)) |
| `golden/` | Android test app + instrumentation test that dumps Android's answers |
| `golden/data/` | The dumped golden JSON the C++ tests compare against |
| `golden/styles/data/` | What Android's themes and `obtainStyledAttributes` gave views, dumped by the same app |
| `golden/fontscale/data/` | What Android made of sizes in sp under font scales, dumped by the same app |
| `golden/localeconfig/` | An app with a LocaleConfig and a default locale, and `data/`, what Android picked for it ([Golden data](#golden-data)) |
| `golden/nolocale/` | An app with no locales but the pseudo-locales, and `data/`, what Android picked for it |
| `golden/spans/` | An app of texts with tags in them, and `data/`, the spans Android made of them |
| `golden/trees/` | An app of `<selector>` colors, `<font-family>`s and `<plurals>`, and `data/`, what Android made of them |
| `golden/libraries/` | An app with AppCompat and Material Components: the list of the libraries whose `res/` it has, `table.tsv`, `trees.tsv` and `styleables.txt`, what its APK has, and `data/`, what Android gave their views ([AppCompat and Material Components](#appcompat-and-material-components)) |
| `golden/table/res/` | A `res/` folder with every kind of value and file, for the table tests |
| `golden/aapt2/` | What the SDK's aapt2 makes of literal values, resource folder names, strings and whole `res/` folders |
| `golden/aosp/` | The folder names of AOSP's framework `res/`, which must all parse |
| `scripts/golden/` | Runs the dump on a device and pulls the JSON; runs aapt2 for `golden/aapt2/` |
| `scripts/gen_locale_data.py` | Makes `src/core/LocaleDataTables.inc`, the locale tables matching goes by, from AOSP's `libs/androidfw/LocaleDataLookup.cpp` ([Locale tables](#locale-tables)) |
| `scripts/gen_plural_rules.py` | Makes `src/core/PluralRulesTables.inc`, the plural rules of each language, from ICU's `plurals.txt` ([Plural rules](#plural-rules)) |
| `scripts/gen_xid_tables.py` | Makes `src/core/XidTables.inc`, the characters a resource name can have, from aapt2's `text/Unicode_data.cpp` ([Characters of resource names](#characters-of-resource-names)) |
| `scripts/get_framework.py` | Downloads `framework/` from AOSP |
| `docs/` | The design and roadmap, [design-and-roadmap.md](docs/design-and-roadmap.md), and its diagram |

## Build and test

Needs CMake 3.24+, a C compiler and a C++17 compiler. pugixml 1.14 and expat 2.7.1, plus
GoogleTest 1.15.2 and nlohmann/json 3.11.3 for the tests, are fetched at configure time, even when
they are installed. To use installed packages instead, configure with `-DHYDROID_RES_USE_SYSTEM_DEPS=ON`: they must be
exactly those versions, built with their default options (pugixml's `PUGIXML_WCHAR_MODE`, for one,
changes its API), and found through their CMake package configs (point `CMAKE_PREFIX_PATH` at them
if needed). On MSVC they must also be built against the shared CRT, in the configuration you build
(Debug or Release).

For the tests, which are on unless hydroid-res is part of another project, configuring also
downloads the 18 `.aar` files of AppCompat, Material Components and what they use, from Google's
Maven repository ([AppCompat and Material Components](#appcompat-and-material-components)).
`-DHYDROID_RES_BUILD_TESTS=OFF` leaves out the tests and all that only they need.

hydroid-res is a static library unless `BUILD_SHARED_LIBS` is on. A shared build exports only the
public API, links the fetched pugixml and expat statically without exporting them, and, as the
top-level project, puts its DLL next to the executables in `build/<preset>/bin` (`bin/<config>` with
a multi-config generator such as Visual Studio). A project that uses the shared library without
CMake must define `HYDROID_RES_SHARED` when it includes the headers. With MSVC, `cmake --install`
writes the `.pdb` file of the DLL too, where the configuration makes one.

The version is `project()` in `CMakeLists.txt` and nowhere else. CMake generates
`hydroid/res/VersionNumber.h` from it into `build/<preset>/include`, which a project that uses
the headers without CMake must also put on its include path. Its `HYDROID_RES_VERSION` is the
version of the headers, and `hydroid_res_version()` that of the library. What a release may change
is in [Compatibility](#compatibility). The commits of `main` before a release already have its
version, and may differ in ABI, so build the library and what uses it from the same commit.

`cmake --install build/<preset> --prefix <folder>` writes the library, its headers, `hydroid-rc`, a
CMake package and the licenses, and nothing of pugixml or expat, which are inside the library. The
two that hydroid-res fetches are compiled with `hydroid_res_` before their names, so a program can
link a pugixml and an expat of its own too, in any order. In a project that adds the source of
hydroid-res, what links the targets fetched for it, `pugixml::pugixml` and `expat::expat`, is
compiled with those names as well. Code of the project that uses the fetched pugixml or expat must
link its target, also where it only declares a name (`namespace pugi { class xml_node; }`). A
pugixml or expat of the project's own keeps the usual names, and hydroid-res links it: a target of
these names that the project made before, or one it only declared, with `FetchContent_Declare`. One
only declared is static and has no tests, tools or install rules, as those that hydroid-res fetches,
unless the project sets options that say otherwise, such as `BUILD_SHARED_LIBS`,
`EXPAT_BUILD_TESTS`, `EXPAT_ENABLE_INSTALL` or `PUGIXML_INSTALL`.
[Using a package](#using-a-package) says how a project finds them. With
`HYDROID_RES_USE_SYSTEM_DEPS`, a static library does not have them, and the CMake package looks for
the installed ones. The test `Install.IsAllAConsumerNeeds` builds `tests/consumer/` with such a
folder.

On Windows, Visual Studio 2026 needs a CMake that knows its generator (CMake 4.3 does); with an
older CMake, configure with `-G Ninja` from a developer prompt.

```sh
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

With GCC or Clang, the `sanitize` preset does the same under AddressSanitizer and
UndefinedBehaviorSanitizer, and stops at the first error; CI runs it with Clang on Linux. The
`tsan` preset does it under ThreadSanitizer, which finds the data races of code that several
threads call, as `Resources` is (#236); CI runs it with Clang on Linux in its full scope. On a
kernel that randomizes mmap with more bits than 28, as CI's runners do, the ThreadSanitizer of
some compiler releases stops every test with "unexpected memory mapping"; CI first runs
`sudo sysctl vm.mmap_rnd_bits=28`, which does for a local run too. Neither preset is offered on
Windows, where MSVC would ignore their flags.

The `wasm` preset builds the library and its tests for WebAssembly with Emscripten, and `ctest` runs
them in Node ([WebAssembly](#webassembly)).

With an Android NDK and Python at hand, `ctest` also runs `AConfiguration.MatchesNdk`, which
checks the values of `Config.h` against the NDK's `android/configuration.h`. It finds the NDK in
`HYDROID_RES_ANDROID_NDK`, `ANDROID_NDK_HOME`, `ANDROID_NDK_ROOT` or the SDK's `ndk/`, and
configure says which it took; without one, the test is left out, or configure fails with
`-DHYDROID_RES_REQUIRE_NDK_TESTS=ON`, as in CI. So it is with `Constants.WorkInSwift`, which needs
`swiftc` on macOS and a library that it can link, with no sanitizer and no installed pugixml or
expat, and `Constants.WorkInCSharp`, which needs a .NET SDK, and
`-DHYDROID_RES_REQUIRE_LANGUAGE_TESTS=ON`: they compile the
[constants](#resource-constants) of `hydroid-rc` in those languages.

The C++ sources follow `.clang-format`, as clang-format 23.1.5 applies it (`pipx install
clang-format==23.1.5`); CI fails on any other formatting. To reformat:

```sh
git ls-files -z -- '*.h' '*.cpp' | xargs -0 clang-format -i
```

### WebAssembly

The library builds for WebAssembly, whose pointers have 32 bits, and reads there the `.hrt` files
that a 64-bit `hydroid-rc` makes. No package of a release is for it: add the source to the project.
CI builds it in its full scope with Emscripten 7.0.5. With an
[emsdk](https://emscripten.org/docs/getting_started/downloads.html) of that version, on Linux:

```sh
. <emsdk>/emsdk_env.sh
cmake --preset release && cmake --build --preset release --target hydroid-rc
cmake --preset wasm -DHYDROID_RES_HOST_RC="$PWD/build/release/bin/hydroid-rc"
cmake --build --preset wasm
ctest --preset wasm --parallel 4
```

`HYDROID_RES_HOST_RC` is for `Hrt.MadeByHydroidRcAloneIsTheSame`, which compiles the framework, a
library and an app with that `hydroid-rc`, opens the files, and compares them byte by byte with what
WebAssembly makes of the folders. Without it the test is left out. What the preset sets, and why:

- **`-fwasm-exceptions`**, for all that is compiled and linked. The library throws and catches
  exceptions inside, as for a damaged file, and Emscripten catches none unless it is told to: the
  program would end. An app that uses the library needs this too, or `-fexceptions`, which is slower,
  in all of its code and in the library.
- **No `-pthread`.** Threads need a `SharedArrayBuffer`, which a browser gives only to a page served
  with the headers of cross-origin isolation. The mutex of `Resources` is then nothing to wait for.
- **`-sNODERAWFS`**, for the tests alone: the files are those of the machine, as the tests read
  `golden/` and `framework/`. It works only in Node. In a browser files are in Emscripten's own file
  system, in memory.
- **`-sALLOW_MEMORY_GROWTH`**, as the 16 MB that a program starts with do not hold the framework.
- **No `-sSTACK_SIZE`.** The 64 KB that Emscripten gives a program are enough for all the tests.
- **`-O2` with `assert`** (`CMAKE_BUILD_TYPE` is `Debug`): the optimizer for the time that the
  framework takes to read, and the asserts of the library that the tests lean on. `-sASSERTIONS` and
  `-sSTACK_OVERFLOW_CHECK=2` stop a test that runs out of stack, `--profiling-funcs` names the
  functions where it stops, and `-sEXIT_RUNTIME` ends the program as elsewhere.

`hydroid-rc` and the installation are not built, nor tested there. The tests of several threads are
skipped, and so are those of a locale with a decimal comma, which Emscripten has none of. Those of an
`assert` that ends the program, which need a second process, of a pipe in `res/`, which Emscripten
makes a file, and of a file that opens but cannot be read, for which Linux has `/proc/self/mem`, are
left out.

WebAssembly maps no file into memory: `addHrt` gets a copy of it there. A file in Emscripten's file
system is thus in memory twice, until the app deletes it from there, which it may do as soon as
`addHrt` returns. The files of `--preload-file` are one block, so all of them have to be deleted. A
file that the app downloads itself need not be there at all: `addHrt` takes its bytes too, and uses
them where they are ([In a web project](#in-a-web-project)).

#### In a web project

A web project makes its `.hrt` files with the `hydroid-rc` of the machine that builds it, from the
package of a release for that machine ([Using a package](#using-a-package)), not with
`hydroid::rc`: Emscripten would make that WebAssembly too, which does not see the project's `res/`.
`framework.hrt` is in `hydroid-res-<version>-framework.zip`. Both are of the version of the source.

```cmake
cmake_minimum_required(VERSION 3.24)
project(app LANGUAGES C CXX)

# Before hydroid-res is added, as it is to be compiled with this too.
add_compile_options(-fwasm-exceptions)
add_link_options(-fwasm-exceptions)

include(FetchContent)
FetchContent_Declare(hydroid-res
  GIT_REPOSITORY https://github.com/i-technika/hydroid-res.git
  GIT_TAG v1.2.0)
FetchContent_MakeAvailable(hydroid-res)

set(HYDROID_RC "" CACHE FILEPATH "The hydroid-rc of this machine")
set(FRAMEWORK_HRT "" CACHE FILEPATH "The framework.hrt of the same version")

# What an app may name of the framework: 2 MB of its 22.
add_custom_command(OUTPUT framework.hrt
  COMMAND ${HYDROID_RC} shrink ${FRAMEWORK_HRT} -o framework.hrt
  DEPENDS ${HYDROID_RC} ${FRAMEWORK_HRT}
  VERBATIM)
file(GLOB_RECURSE res CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/res/*)
file(CONFIGURE OUTPUT res.txt CONTENT "${res}")
add_custom_command(OUTPUT app.hrt
  COMMAND ${HYDROID_RC} compile ${CMAKE_CURRENT_SOURCE_DIR}/res -o app.hrt
    --framework framework.hrt com.example
  DEPENDS ${res} ${CMAKE_CURRENT_BINARY_DIR}/res.txt ${HYDROID_RC}
    ${CMAKE_CURRENT_BINARY_DIR}/framework.hrt
  VERBATIM)
add_custom_target(app-hrt DEPENDS app.hrt)

add_executable(app main.cpp)
target_link_libraries(app PRIVATE hydroid::res)
target_link_options(app PRIVATE -sALLOW_MEMORY_GROWTH
  "SHELL:--preload-file \"${CMAKE_CURRENT_BINARY_DIR}/framework.hrt@/framework.hrt\""
  "SHELL:--preload-file \"${CMAKE_CURRENT_BINARY_DIR}/app.hrt@/app.hrt\"")
set_target_properties(app PROPERTIES
  LINK_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/framework.hrt;${CMAKE_CURRENT_BINARY_DIR}/app.hrt")
add_dependencies(app app-hrt)
```

```sh
emcmake cmake -B build -DCMAKE_BUILD_TYPE=Release \
  -DHYDROID_RC=<package>/bin/hydroid-rc -DFRAMEWORK_HRT=<folder>/framework.hrt
cmake --build build
```

This makes `app.js`, `app.wasm` and `app.data`, which has the two `.hrt` files, that of the framework
[made smaller](#a-smaller-framework). The app opens them by the paths after the `@`:

```cpp
hydroid::res::ResourceTable table;
if (table.addHrt("/framework.hrt") && table.addHrt("/app.hrt")) {
  std::remove("/framework.hrt");  // The table has a copy.
  std::remove("/app.hrt");
}
```

A `.hrt` file that the app downloads as it runs needs no file system. JavaScript writes it to memory
of the program as it comes, and the table uses it there, so there is one of it at any time:

```cpp
hydroid::res::ResourceTable table;

// The `size` bytes at `data`, which malloc gave, and which are freed once no table uses them.
extern "C" EMSCRIPTEN_KEEPALIVE int add_hrt(void* data, size_t size) {
  return table.addHrt(std::shared_ptr<const void>(data, std::free), size) ? 1 : 0;
}
```

```js
async function addHrt(app, url) {
  const response = await fetch(url);
  const size = Number(response.headers.get("Content-Length"));
  const data = app._malloc(size);
  if (data === 0) throw new Error(`no memory for ${url}`);
  let at = 0;
  try {
    for (const reader = response.body.getReader(); ; ) {
      const { done, value } = await reader.read();
      if (done) break;
      if (at + value.length > size) throw new Error(`${url} has more than its Content-Length`);
      app.HEAPU8.set(value, data + at);  // app.HEAPU8 is another one after the memory grows.
      at += value.length;
    }
  } catch (error) {
    app._free(data);
    throw error;
  }
  // From here on the library frees them, also where this fails.
  return app._add_hrt(data, at) === 1;
}
```

`app` is the `Module` of the program, or what the function of `-sMODULARIZE` gives. The linker needs
`-sEXPORTED_RUNTIME_METHODS=HEAPU8`, and the functions that JavaScript calls:

- With a `main()`, as the program above: `-sEXPORTED_FUNCTIONS=_main,_malloc,_free`. Without `_main`
  there, Emscripten takes the program for one that has none, and `main()` does not run.
- Without one: `--no-entry -sEXPORTED_FUNCTIONS=_malloc,_free`.

The `Content-Length` of a file that the server compresses is that of what it sends, which is less:
tell the app the size in another way then.

`tests/consumer-web/` has both, the files that are linked in and those that are downloaded, and CI
builds it and runs it in Node.

## Using a package

Each release has these, made and tried by CI (`.github/workflows/packages.yml`). None needs the
source of hydroid-res, or pugixml or expat, which are inside the library.

| File | For |
| --- | --- |
| `CHydroidRes.xcframework.zip` | iOS 13, watchOS 9 and Mac Catalyst 13.1 (macOS 10.15), or later, devices and simulators: the C API, a static framework |
| `hydroid-rc.artifactbundle.zip` | Xcode on macOS 11 or later: `hydroid-rc`, `framework.hrt` and AOSP's `NOTICE`, for the plugin of the Swift package ([In Xcode](#in-xcode)) |
| `hydroid-res-<version>-linux-x64.tar.gz`, `-linux-arm64.tar.gz` | Linux with glibc 2.35 and the libstdc++ of GCC 11, or later: a CMake package |
| `hydroid-res-<version>-windows-x64.zip` | Windows, MSVC 14.44 (Visual Studio 2022 17.14) or later, as an older one does not link it: a CMake package, with the library of Debug and of Release |
| `hydroid-res-<version>-linux-x64-shared.tar.gz`, `-linux-arm64-shared.tar.gz`, `-windows-x64-shared.zip` | The same with a shared library: `libhydroid-res.so`, and on Windows the DLL of Debug and of Release, their import libraries and their `.pdb` files |
| `hydroid-res-<version>-macos-universal.tar.gz` | macOS 11 and later: a CMake package |
| `hydroid-res-<version>-framework.zip` | The framework's resources: `framework.hrt`, the `files/` it names, and AOSP's `NOTICE` ([Compiled tables](#compiled-tables)) |

Take a shared one where more than one part of a program uses hydroid-res, as an app and a library of
views that is a DLL: there is then one hydroid-res in the program, and each part reads the tables of
the others. With the static one each has a copy of its own, and they may not share a table through
the C++ API if they are of different versions. An app in C# takes a shared one too.

**CMake.** Unpack the archive, and point `CMAKE_PREFIX_PATH` or `hydroid-res_ROOT` at its folder:

```cmake
cmake_minimum_required(VERSION 3.24)
project(app LANGUAGES C CXX)
find_package(hydroid-res 1.0 CONFIG REQUIRED COMPONENTS rc)

add_executable(app main.cpp)
target_link_libraries(app PRIVATE hydroid::res)

# res/ as app.hrt in the build folder, a file that loads at once. It is made again when res/ changes.
file(GLOB_RECURSE res CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/res/*)
file(CONFIGURE OUTPUT res.txt CONTENT "${res}")
add_custom_command(OUTPUT app.hrt
  COMMAND hydroid::rc compile ${CMAKE_CURRENT_SOURCE_DIR}/res -o app.hrt com.example
  DEPENDS ${res} ${CMAKE_CURRENT_BINARY_DIR}/res.txt hydroid::rc
  VERBATIM)
add_custom_target(app-hrt DEPENDS app.hrt)
add_dependencies(app app-hrt)
```

A `res/` folder that names resources of the framework (`@android:`, `?android:`) is compiled with
the `framework.hrt` of `hydroid-res-<version>-framework.zip`, unpacked: give the command
`--framework <folder>/framework.hrt`, and add that file to its `DEPENDS`. The app loads
`framework.hrt` before `app.hrt` when it runs, so it ships it too, and `files/` where it opens the
images, fonts or raw files of the framework. Both can be [made smaller](#a-smaller-framework) first.
The `res/` folders of AppCompat and other libraries are each given with `--library`
([Android libraries](#android-libraries)).

`hydroid::res` is the library with its headers, C++ and C, and `hydroid::rc` the `hydroid-rc` tool,
which `COMPONENTS rc` asks for. `find_package(hydroid-res 1.0)` takes any later 1.x too, and
`1.0...<1.1` those of 1.0 alone. A program of C alone needs `CXX` among its project's languages too,
as the library links the C++ runtime. `tests/consumer/` is such a project. It is the same with a
shared package, whose folder is given in place of that of the static one. On Windows its DLL has to
be beside the program then, which this does:

```cmake
add_custom_command(TARGET app POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:hydroid::res> $<TARGET_FILE_DIR:app>)
```

For another compiler, C++ library or C runtime, or a shared library on macOS, install a build of
your own ([Build and test](#build-and-test)), or add the source with `FetchContent`, which makes
`hydroid::res` too, and `hydroid::rc` with `HYDROID_RES_BUILD_TOOLS` on. With `BUILD_SHARED_LIBS` on
Windows, set `CMAKE_RUNTIME_OUTPUT_DIRECTORY` before adding it, so that the DLL is in the folder of
`hydroid-rc`, which does not run in the build otherwise. As the packages, one of your own links into
a shared library as well, and with MSVC its Debug library is `hydroid-resd`, so one folder can have
Debug and Release, unless `CMAKE_POSITION_INDEPENDENT_CODE` or `CMAKE_DEBUG_POSTFIX` says otherwise.

**Swift.** Add the package `https://github.com/i-technika/hydroid-res`, of a version from 1.0.0, and
`import CHydroidRes`, which is `hydroid_res.h`. Objective-C has it as `#import
<CHydroidRes/hydroid_res.h>`. From 1.2.0 it is for watchOS and Mac Catalyst too. A Mac app that is
not of Mac Catalyst takes the macOS package. Of the C++ API there is nothing in it. From 1.2.0 the
package needs Xcode 13.3, and its plugin, which makes the `.hrt` file of the app, Xcode 14
([In Xcode](#in-xcode)).
The library asks for the size of the files it reads with `stat` and `fstat`, which Apple counts
among the APIs of file timestamps. The framework's own privacy manifest gives the reason, `C617.1`,
for files in the app's container, so the app need not. It is static: the code is in the app's
executable, and what Xcode puts into the app's `Frameworks/` is the manifest, with an empty library
beside it. An app that takes the XCFramework without the package sets it to "Embed & Sign", as the
manifest is left out otherwise. It is left out too where only an app extension uses the package: add
the package to the app's target as well.

A watch gets the values of folders as `values-watch` where the app says that it is one, with the
numbers of Android's `AConfiguration`. The screen of an Apple Watch is a rectangle with round
corners, which is `notround` to Android: folders as `values-round` are for a screen that is a
circle, and are not picked:

```swift
var device = hydroid_res_config()
device.ui_mode_type = 6  // watch
device.screen_round = 1  // notround
hydroid_res_resources_set_configuration(resources, &device, nil, 0)
```

**Neither.** Put `include/` on the include path and link the library. On Linux that is
`libhydroid-res.a -lstdc++ -lm`, in this order, and on macOS `libhydroid-res.a -lc++`. On Windows it
is `hydroid-res.lib` for `/MD` and `hydroid-resd.lib` for `/MDd`. The C++ headers need C++17: with
MSVC, `/std:c++17` or later.

With a shared package, define `HYDROID_RES_SHARED` too:

```sh
c++ -std=c++17 -DHYDROID_RES_SHARED -I<folder>/include main.cpp -L<folder>/lib -lhydroid-res -Wl,-rpath,'$ORIGIN' -o app
cl /std:c++17 /EHsc /MD /DHYDROID_RES_SHARED /I<folder>\include main.cpp /Fe:app.exe /link /LIBPATH:<folder>\lib hydroid-res.lib
```

With MSVC a program links and runs without `HYDROID_RES_SHARED` too, and nothing warns of it, but
then no check stops it from running with the DLL of another version
([Compatibility](#compatibility)). The CMake package defines it by itself.

Beside the program goes, on Linux, `lib/libhydroid-res.so.<major>.<minor>`, the name it is looked
for by, and on Windows `bin\hydroid-res.dll`. A program of `/MDd` that uses the C++ API takes
`hydroid-resd.lib` and `hydroid-resd.dll` in their place, as the C++ API is only for a program with
the C runtime of the DLL. The C API is for any, so a program of the C API alone may take
`hydroid-res.dll` always. The DLL needs the Microsoft Visual C++ Redistributable, of version 14.44
or later, on the computer it runs on. `hydroid-resd.dll` needs the C runtime of Debug, which only
Visual Studio has: do not ship it. Nor the `.pdb` files, which are for debuggers: they show the
functions and the lines of hydroid-res with them, also in the crash dumps of an app that was shipped
with the DLL of the same package.

**C#.** Put `bin\hydroid-res.dll` of the Windows shared package beside the app, and declare what the
app calls of the C API, whose functions are `Cdecl` and take and give UTF-8:

```xml
<None Include="<folder>\bin\hydroid-res.dll" Link="hydroid-res.dll" CopyToOutputDirectory="PreserveNewest" />
```

```csharp
[DllImport("hydroid-res", CallingConvention = CallingConvention.Cdecl)]
static extern uint hydroid_res_table_find(
    IntPtr table,
    [MarshalAs(UnmanagedType.LPUTF8Str)] string name,
    [MarshalAs(UnmanagedType.LPUTF8Str)] string? defaultPackage);
```

A `size_t` is a `nuint`, an enum an `int`, and a struct is one with `LayoutKind.Sequential` and the
same fields. A `const char*` that a function returns is of the library, so it is an `IntPtr`, which
`Marshal.PtrToStringUTF8` copies: as a `string` it would be freed too. `tests/csharp/` is such a
program, which reads a string of a `.hrt` file. The app is of x64, as the DLL. There is no NuGet
package.

The garbage collector does not see what the library keeps. So the bytes that
`hydroid_res_table_add_hrt_data` uses are pinned until it calls `release`, and the delegate that it
calls is kept in a `static` field, not made in the call:

```csharp
[UnmanagedFunctionPointer(CallingConvention.Cdecl)]
delegate void Release(IntPtr context);

static readonly Release Unpin = context => GCHandle.FromIntPtr(context).Free();

static bool AddHrt(IntPtr table, byte[] bytes, bool relink)
{
    GCHandle pinned = GCHandle.Alloc(bytes, GCHandleType.Pinned);
    return hydroid_res_table_add_hrt_data(table, pinned.AddrOfPinnedObject(), (nuint)bytes.Length,
                                          relink ? 1 : 0, Unpin, GCHandle.ToIntPtr(pinned)) == 1;
}
```

An app that ships the library ships `LICENSE` and `THIRD_PARTY_NOTICES.txt` too, which every package
with the library has, and one that ships the framework's resources the `NOTICE` in
`hydroid-res-<version>-framework.zip`.

### In Xcode

The Swift package has a plugin, `HydroidResPlugin`, which compiles the `res/` folder of a target as
Xcode builds it: into a `.hrt` file in the app, and into [constants](#resource-constants) for the
code. The plugin needs Xcode 14, and has been tried with 16.4 and later. To make an app for iOS from
nothing:

1. In Xcode, File > New > Project, an iOS App, of Swift.
2. File > Add Package Dependencies, `https://github.com/i-technika/hydroid-res`, from 1.2.0, and add
   `CHydroidRes` to the app.
3. In the app's target, Build Phases > Run Build Tool Plug-ins, add `HydroidResPlugin`. Xcode asks
   once whether to trust it.
4. Beside the `.xcodeproj` make `hydroid-res.json`, with the
   name of the package, which Android calls the `applicationId`:

   ```json
   {
     "package": "com.example.app",
     "framework": true
   }
   ```

   and beside it `res/values/strings.xml`:

   ```xml
   <resources>
     <string name="hello">Hello</string>
     <string name="ok">@android:string/ok</string>
   </resources>
   ```
5. Add a Swift file with this to the app, and show
   `AppResources.shared.string(R.string.hello)`:

   ```swift
   import CHydroidRes
   import Foundation

   /// The resources that HydroidResPlugin put into the app, for its main thread. There is one of this
   /// for as long as the app runs, so nothing destroys the two that it makes.
   @MainActor
   final class AppResources {
     static let shared = AppResources()

     private let folder = Bundle.main.url(forResource: "hydroid-res", withExtension: nil)!
     private let table = hydroid_res_table_create()!
     private let resources: OpaquePointer

     private init() {
       // The framework first, as the resources of the app name its.
       for name in ["framework.hrt", "app.hrt"] {
         let file = folder.appendingPathComponent(name).path
         guard hydroid_res_table_add_hrt(table, file) == 1 else {
           fatalError(String(cString: hydroid_res_table_error(table)))
         }
       }
       resources = hydroid_res_resources_create(table)!
     }

     func string(_ id: UInt32) -> String? {
       value(id).string.map { String(cString: $0) }
     }

     /// 0xAARRGGBB.
     func color(_ id: UInt32) -> UInt32 {
       value(id).data
     }

     /// An image, a font or a raw file, whose value is its path, as res/raw/note.txt.
     func file(_ id: UInt32) -> URL? {
       string(id).map { folder.appendingPathComponent("files/" + $0) }
     }

     private func value(_ id: UInt32) -> hydroid_res_value {
       var value = hydroid_res_value()
       hydroid_res_resources_resolved_value(resources, id, 0, &value, nil, nil)
       return value
     }
   }
   ```

Build again after any change in `res/`, and the app has it. What is wrong in `res/` or in
`hydroid-res.json` is an error of the build. `tests/xcode/` is such an app, with a watch app and a
package that have a `res/` of their own.

`hydroid-res.json` is beside the project, or for a target of a Swift package in the folder of its
sources. `hydroid-res-<target>.json` comes before it, for a project whose targets have different
resources. It has these, and any other is an error:

| Setting | What |
| --- | --- |
| `package` | The name of the package. It has to be there |
| `res` | The `res/` folder, `res` without this |
| `framework` | `true` compiles with the framework of this version of hydroid-res, which `@android:` and `?android:` need, and puts that into the app as well, so that the two are always of one version. That is 22 MB, and some 7 MB of a download. `"public"` does so with what is public in it, and what that leads to, 2 MB ([A smaller framework](#a-smaller-framework)). It is `false` without this |
| `arguments` | More options of `hydroid-rc compile`, as `["--min-sdk", "24", "--r-namespace", "app"]`, and the `--library` of each of the [Android libraries](#android-libraries) of the app, but for those that the plugin gives: `-o`, `--files`, `--framework` and the files of constants |

Each path in it, in `arguments` that after `-I` and `--library` too, is from the folder that
`hydroid-res.json` is in. All of these folders are looked at for changes.

The app has a folder `hydroid-res`, which `Bundle.main.url(forResource: "hydroid-res",
withExtension: nil)` finds, and in a package `Bundle.module`:

| In the folder | What |
| --- | --- |
| `app.hrt` | The resources |
| `files/` | The images, fonts and raw files of `res/`, in folders named as in an APK. The value of such a resource, as `res/raw/note.txt`, is its path in `files/` |
| `framework.hrt`, `NOTICE` | The framework, with `"framework": true` or `"public"`. Load it before `app.hrt`. The images that the framework names are not there: take `files/` of `hydroid-res-<version>-framework.zip` where the app opens them |

- The target needs a Copy Bundle Resources phase, if an empty one, as every app of Xcode has.
  Without it the folder is left out, and nothing says so.
- Do not put `res/` into the folder of the app's sources. Xcode 16 and later copy every file there
  into the app as it is, and stop where two have one name, as the `strings.xml` of two languages.
- A Swift package that uses the plugin needs `// swift-tools-version:5.7` or later, and names
  `hydroid-res.json` and `res` in the target's `exclude`.
- An app and the watch app in it may each use the plugin. They cannot share a target of a package
  that uses it: Xcode then stops with "Multiple commands produce". Compile that `res/` in each of
  the two apps.
- `xcodebuild` on a machine where nobody can say that the plugin is to be trusted, as in CI, needs
  `-skipPackagePluginValidation`.
- A `res/` folder of very many files does not build in a target of an Xcode project ("Argument list
  too long"), as Xcode gives the command the path of each: 3,000 do, and 12,000 do not.
- In the targets of an Xcode project no path or option can have `$`, `` ` ``, `"` or `\` in it.
- Xcode downloads the plugin's file, of about 8 MB, with the package, also for an app that does not
  use the plugin. Nothing of it gets into that app.

**Without the plugin**, a Run Script phase does the same, for a project that has the XCFramework by
another way, or one that wants the files elsewhere:

1. Unpack `hydroid-rc.artifactbundle.zip` beside the project. macOS may refuse to run what a browser
   downloaded: `xattr -dr com.apple.quarantine hydroid-rc.artifactbundle` lets it. The plugin needs
   none of this.
2. In Build Phases add a Run Script phase, and put it before Compile Sources:

   ```sh
   "$SRCROOT/hydroid-rc.artifactbundle/bin/hydroid-res-build" \
     "$TARGET_BUILD_DIR/$UNLOCALIZED_RESOURCES_FOLDER_PATH/hydroid-res" --with-framework "$SRCROOT/res" \
     --r-swift "$SRCROOT/R.swift" com.example.app
   ```

   After the path of the folder to make, whose name is to be `hydroid-res`, come `--with-framework`
   if the app is to have that, or `--with-public-framework` for what is public in it alone, the
   `res/` folder, and what `hydroid-rc compile` takes.
3. Name that folder and `$(SRCROOT)/R.swift` among the output files of the phase. Turn off "Based on
   dependency analysis", as Xcode does not see a change in a folder within `res/` otherwise.
4. In Build Settings set "User Script Sandboxing" (`ENABLE_USER_SCRIPT_SANDBOXING`) to No, as the
   script reads and writes folders that Xcode does not know the files of.
5. Build once, which makes `R.swift` beside the project, even if the code that uses `R` does not
   compile yet. Add that file to the target with File > Add Files. Each build from then on, also of a
   new checkout without the file, makes it and compiles it.

Do not put `R.swift` into the folder of the app's sources, unless you commit it: from Xcode 16 on that
folder gives a build only the files that are there as it starts, so the first one does not find `R`.

The script, `scripts/xcode/hydroid-res-build`, makes the folder anew each time. It refuses one that
has anything else in it, or that the `res/` folder is in.

## Compatibility

From 1.0, and until 2.0:

- **The C API** (`hydroid_res.h`) keeps its ABI: a program that uses it alone need not be compiled
  again for a later 1.x. On Windows it runs with the DLL of one as it is, as an app in C# does. On
  Linux and macOS it is linked again, as the name it finds the shared library by has the minor
  version in it.
  - No function goes, or changes what it takes and gives, but as said of both APIs below.
  - No struct changes its size or its fields, but `hydroid_res_load_options`, which says its own
    size and may get more. Where another needs more, there is a new struct with new functions.
- **The C++ API** (`hydroid/res/`) keeps its source, not its ABI; a patch release keeps both.
  Build again for each minor release, with the settings of the library and a compiler and C++
  library that go with it: for a package, those of [the table](#using-a-package), or later. What
  builds with 1.0 builds with a later 1.x, but for what counts on this:
  - A struct may get fields, anywhere in it: set them by name, and use no structured binding. Those
    that a `.hrt` file holds keep their layout, which is that of the file: `Config` and `Package`
    may get fields at their end, and `Value` and the structs of `ResourceTable.h` that are in a
    `Package` none.
  - An enum may get values, but no value gets another number: a new `ResType` or `ValueKind` comes
    at the end.
  - `hydroid::res` may get names, and a function overloads and default arguments. Do not take in the
    whole namespace with `using namespace`, or the address of a function.
  - How source reads these parts of a package may change, as their names and types, though not how
    they lie in a `.hrt` file: the types of `Packed.h`, the number `Value::index()` gives,
    `FileRef::xmlTree`, `Package::xmlTrees`, the lists of `XmlTree` and `TypeTable::byName`. So may
    the type `toHrt` returns, and `Theme::Impl`. This stays:
    - A list has `size()`, `[]`, `at()` and range-based `for`.
    - An item that may be missing, as of a plurals, is tested with `if (item)` and read as `*item`.
    - A text is read as a `std::string_view`, and `Candidate::config` as a `const Config&`.
    - `package.strings[value.index()]` is the string of a value, and so for the other kinds. An XML
      file is read with `XmlNode`.
- **Both APIs** may get functions, types and enum values (a `switch` has a `default`), and change:
  - Texts for people: errors (`hydroid_res_table_error`, `Diagnostic::message`), `dump`, `describe`,
    `operator<<` and what `hydroid-rc` prints.
  - What did not match Android. From 1.2, `DisplayMetrics::forDensity` with a font scale of
    1.03 or more scales sp by the curve of Android 14 and later, and so do `getDimension` and the
    like with it: 30sp at 2.0 is 38dp, and was 60dp. Metrics that a program fills in itself scale
    every size alike, by `scaledDensity`, as they did ([Themes and views](#themes-and-views)).
    So do the C functions of 1.0, as `hydroid_res_display_metrics` has no font scale; those of 1.2
    whose names end in `_scaled` take one.
  - What Android itself changes. The answers are those of the release that hydroid-res follows
    (`kEmulatedSdkVersion` and `kEmulatedMinorVersion`), its rules and its tables of languages and
    plurals included, and a minor release may follow a later one: 1.0 follows Android 37.0, and 1.1
    and 1.2 follow 37.2. A device that gives no version (`sdk_version` and `minor_version` both 0)
    is of it too; one that gives 37 alone is of 37.0 in all of them. Read back
    (`hydroid_res_resources_configuration`, `Resources::configuration`), the configuration of a
    device that gave none has both numbers, 37 and 2 in 1.1 and 1.2: to give it another version, or
    none, set both.
- **`.hrt` files** that 1.2 or a later 1.x makes are read by every 1.x after it, so an app and what
  it downloads need not be updated together. From 1.2 on, an older 1.x reads a newer file too,
  unless that has something the older one must know to read it, or to link it again, and then says
  so. The files of 1.0 and 1.1 are of a format of their own: 1.2 does not read them, and says that
  they are to be compiled again. Nor do 1.0 and 1.1 read those of 1.2 or later. A file that names
  something of another one, as an app does of `framework.hrt`, still loads only with the one it was
  compiled with, or linked again by name ([Compiled tables](#compiled-tables)).

The version in the shared library's name on Linux and macOS is `major.minor`, as it has the C++ API
too, so a program does not start with that of another minor version. A DLL's name has none:
`hydroid-res.dll`, in all of 1.x. What may be put in place of the DLL that a program was made with:

| The program uses | A later patch release | A later minor release | An earlier minor release |
| --- | --- | --- | --- |
| The C API alone (`hydroid_res.h`), C# too | Runs | Runs | Runs if the DLL has all it calls |
| The C++ API (`hydroid/res/`, but for `ResId.h`) | Runs | Does not start | Does not start |

`ResId.h` only takes ids apart and puts them together, so a program of the C API may use it too. The
program runs, but a `.hrt` file that 1.0 or 1.1 made does not load with a DLL of 1.2 or later:
compile it again.

A program or DLL compiled with `HYDROID_RES_SHARED` and a header of the C++ API needs the function
`hydroid_res_cpp_abi_<major>_<minor>` of its own version, which only a DLL of that version has
(`hydroid/res/AbiGuard.h`). With another, Windows ends the program as it starts, with the error
`0xC0000139`, and names this function. So an app and the DLLs it has, a library of views for one,
are all made with the same minor version where they use the C++ API.

This is so from 1.2 on. A program that uses the C++ API and was made with a DLL of 1.0 or 1.1, which
no release had but a build of one's own may have made, has no such check: with a later DLL it may
start, and read wrong memory, so make it again. Nor is there a check in a program that was compiled
without `HYDROID_RES_SHARED`, that loads the DLL late (`/DELAYLOAD`), or that was made with MinGW.
Define `HYDROID_RES_SHARED` in the first; in the others compare `hydroid_res_version()` with
`HYDROID_RES_VERSION`: major and minor must be the same.

A program that includes X11's `Xlib.h`, which makes macros of `None`, `Bool` and `Status`, includes
the headers of hydroid-res before it. To use `ValueKind::Bool` or `ResType::Bool`, it has
`#undef Bool` after the last header of X11.

## Making a release

1. On a branch that has all of `main`, set the version in `project()` of `CMakeLists.txt`, in the
   URLs of `Package.swift` and in the `GIT_TAG` of [the web project](#in-a-web-project) above
   (`CMake.SwiftPackageVersion` fails where they differ).
2. Run CI in its full scope on that commit, and download the artifacts `package-*` of the run.
3. Put the SHA-256 of its `CHydroidRes.xcframework.zip` and `hydroid-rc.artifactbundle.zip` into
   `Package.swift`, with the folder that has the two, those of `package-apple`:

   ```sh
   python3 scripts/package/check_release.py --write <folder>
   ```

   That commit may change nothing else that they are made of. Another run gives files with another
   SHA-256, so keep these.
4. Merge, and check the merge before it has a tag:

   ```sh
   git diff --name-only <commit of step 2> HEAD
   python3 scripts/package/check_release.py <folder>
   ```

   The first names `Package.swift` alone. If it names more, `main` had moved, and the files are not
   of this source: go on from step 2 with the merge. The second fails unless the files are those in
   `Package.swift`, and of its version. CI does not see either.
5. Tag the merge `v<version>`, and give the release the files of step 2, those two among them. Swift
   packages of that version work from then on. Never move the tag: SwiftPM remembers what a version
   was, and refuses another. What is wrong with it is put right in the next patch version.
6. Before you announce it, get the release as an app does, by its tag:

   ```sh
   gh workflow run release-check.yml -f version=<version>
   ```

   This builds a Swift package with it in Xcode, on a runner. On a Mac,
   `scripts/package/test_release.sh <version>` does the same. Nothing before this step sees whether
   the URLs and checksums of `Package.swift` lead to the files.

## Golden data

All of it comes from one API level, `kEmulatedSdkVersion` and `kEmulatedMinorVersion` in
`include/hydroid/res/Version.h` (37.2): the emulator, the golden app's `compileSdk` and `targetSdk`
(37, as it has no minor version), the build-tools and platform the aapt2 scripts pin, the AOSP release and commit `golden/aosp` lists the framework folders of,
and the same release and commit `scripts/gen_locale_data.py` pins for the matching code, the
locale tables, the table of the characters of resource names (`scripts/gen_xid_tables.py`) and
`framework/`. `SdkBaseline` tests fail when one of them moves without the rest, or when the aapt2
files were not made with the build-tools, platform and OS (`GOLDEN_HOST`, Windows) that
`scripts/golden/gen_aapt2_values.py` pins, or when this README names others.

The dump needs an API 37.2 emulator or device, the Android SDK and JDK 17+ (Android Studio's
bundled JDK works).

Use an AVD of the Medium Phone profile with `hw.keyboard=no` in its `config.ini`. With `yes` the
emulator has a keyboard with a d-pad, and its configuration is `navexposed-dpad` instead of
`navhidden-nonav` (#289). The tests set the navigation of every configuration they make, but
`golden/localeconfig` dumps the app's own `Resources` too, which have the device's, so
`pull_golden.py --app localeconfig` first checks the device and stops if it has a d-pad. What
else a condition does not set is the emulator's: the keyboard, the touchscreen and the mcc in all
but the few that change them, and the display's 1080x2400 pixels in every one. The mcc
and mnc come from the SIM, which an emulator reads only some seconds after it has booted, so
`pull_golden.py` waits for them, up to a minute, before any dump (#322).

Open `golden/` in Android Studio, or build it with `golden/gradlew`. Then:

```sh
python scripts/golden/pull_golden.py
```

This runs `StyleDumpTest` ([Themes and styles](#themes-and-styles)), `FontScaleDumpTest`
([Font scales](#font-scales)) and `GoldenDumpTest`, which goes over 380 conditions and writes
`golden/data/*.json`: a matrix of 252
(7 densities × 3 languages × night × orientation × 3 smallest widths), 125 more that each
change one thing the matrix leaves alone, such as a locale of another region or script, a list
of languages, the screen's size or shape, the UI mode, the input devices or the mcc, and one for
each grammatical gender. The SDK sets that only for a whole app, with
`GrammaticalInflectionManager`, so the test sets it for the golden app, dumps, and sets it back
to none. aapt2 makes the gender folders `-v34`, so against `values/` the version alone would pick
them; `pick_gender` is in `values-ldltr/` too, of the qualifier that comes after the gender,
which only the gender beats. Each file
records the `Configuration` the resources were resolved for and the value of every resource.
`GoldenMatchTest` builds the same device from it and checks that hydroid picks the same values.
To see by hand what hydroid picks for one device,
`hydroid-rc pick <res> <qualifiers> [--locales <tag,...>] [<package>]` takes the device as the
qualifiers of a folder name and its languages as BCP 47 tags, and prints the locale it chose and
the value of each resource, with the configuration it comes from (an app's LocaleConfig and the
devices after the first it takes too, as below). `--framework framework/res` loads the framework
first, for a folder that names what is in it, `--feature-flags` gives the
[feature flags](#feature-flags) the folder names, and `--resolve` prints after each reference the
value it leads to on the device:

```sh
hydroid-rc pick golden/app/src/main/res ko-rKR-land-night-xhdpi --locales ko-KR com.itechnika.hydroid.golden --framework framework/res --resolve
```

A device whose qualifiers name no version is of 37.2, that of `Version.h`, not the one `parseConfig`
raises them to (night is night-v8), and one whose qualifiers name a version is of that one, even
below it (night-v4 is of API 4, where values-night/ is not picked).
`HydroidRc.PicksWhatAndroidPicked` checks it against three conditions of `golden/data`, two of
them of two languages.

The `pick_` strings of the app's `values*/match.xml` are there for that: each has a value in
`values/` and in some `values-<qualifiers>/`, which says the folder it is in, so the dump shows
which folder Android took it from. A folder added for one needs a condition that picks it, or a
line in `GoldenMatch.EveryFolderIsPickedSomewhere` saying why none does. One thing has no
folder there, because the app is built by the Android Gradle plugin: a locale with a variant
and no script. A variant with a script the plugin keeps, so `values-b+sr+Latn+RS+ekavsk/` and
`values-b+sr+Latn+RS/`, of the same region, are there for it: `sr-Latn-RS-ekavsk` takes the
first, only because its variant matches. `sr-Latn-RS` and `sr-Latn-RS-ijekavsk` take the
second, which they would take anyway as the first of two equal folders in the table, so that a
device with no variant prefers a folder with none only `ConfigMatchTest` checks.

The resources of its `values*/framework.xml` are references: `fw_` ones to the framework's
resources, directly, through an alias of an alias, to another one by night, or to one that is a
reference itself, and `attr_` ones to attributes. `GoldenMatchTest` loads `framework/` for them
and follows each as Android did; a drawable is compared by the path of its file. An attribute
takes a theme to follow: without one, both must leave the reference and name the same attribute,
and in each of three themes find the same color, or none (#41).

The emulator does not have all of the framework as AOSP's `res/` has it, so these are left out:

- The strings of the pseudo-locales en-XA and ar-XB, which the Android build makes and `res/` does
  not have. The app has an `fw_cancel` of its own for them. Those of `values-en/` and `values-ar/`,
  which lead to the framework as that of `values/` does, are not needed: AOSP's locale tables give
  en-XA and ar-XB scripts of their own, so no other device of en or ar takes their folders.
- What a runtime resource overlay of the emulator replaces, such as
  `bool/config_sendPackageName`, false in AOSP and true there. `adb shell cmd overlay lookup
  --verbose android android:<type>/<name>` says where a value comes from: that of a resource the
  app leads to, and of each one that leads to in turn, must be
  `/system/framework/framework-res.apk`.
- `system_accent1_500` and the other dynamic colors, which lead to colors overlaid with those of
  the wallpaper. No other public color has another value by night, so `fw_night` leads to a private
  one, with `@*android:`, whose id and values are the same on the emulator.

### Themes and styles

`StyleDumpTest` dumps, under six conditions into `golden/styles/data/*.json`, what a view gets from
`Theme.obtainStyledAttributes`: of each attribute the value, the resource it is of, its density and
the style or file it is written in. They are the attributes of the framework's `View` and
`TextView`, with the default styles of `TextView`, `Button`, `EditText` and `CheckBox`, under eight
of the framework's themes and those of the app's `values*/styles.xml`. Under the app's themes it
also dumps each element of `res/xml/golden_views.xml`, with what Android's `TypedArray` gives for
its values by each get function that hydroid's has, and `Theme.resolveAttribute` of each of the
app's attributes. `GoldenStyleTest` makes the same themes and elements and compares all of it, and
fails if a condition, a theme or a view is missing from the dump, or if a file is of another
condition or a theme of other styles than its name says.

`remade_<condition>.json` are of themes that were there before the device changed to that
condition, from the one in `from`, and that `Theme.rebase()` then made again, as Android does for
an activity it keeps: with a style forced over another, with one that has a value only after the
change, and with a style applied, another, and the first again. That one Android applies once,
where it was applied last, so the other comes to be before it and its values win
(`Resources.ThemeKey`). The test changes the configuration under one `Theme` in the same way.

- It reads `com.android.internal.R.styleable`, so `pull_golden.py` runs the tests with
  `--no-hidden-api-checks`.
- `xml/golden_land` and `style/Overlay.Land` have a value in landscape alone, so that a reference
  to one leads to nothing elsewhere. aapt2 takes a resource with no value in `values/` out of an
  app, so the golden app is built with `--no-resource-removal`.
- `overlaid.txt`, which `pull_golden.py` writes, lists the framework's resources in the dump that an
  overlay of the emulator gives another value: the look of a Pixel, and the colors of the
  wallpaper. Where Android gives the value of one, hydroid must give what AOSP has for it.
- One thing is not compared: the text `getString` makes of a value that is none, "16.0dip", which
  hydroid does not.

### Font scales

`FontScaleDumpTest` dumps into `golden/fontscale/data/*.json`, for three densities and 30 font
scales, what `TypedValue.applyDimension` makes of 54 sizes in sp, what `TypedValue.deriveDimension`
makes of as many pixels, and what `Resources` gives for two of the app's dimensions. Each scale is
taken as the first the app is given: Android keeps the curves it makes, and makes later ones of
those next to them, so the test sets them back before each. `GoldenFontScaleTest` wants every
number to be the same to the last bit.

### The other golden apps

An app whose LocaleConfig (`android:localeConfig`) has a default locale (`android:defaultLocale`,
Android 15) may have its resources read in more than one locale, each resource taking the first
that has a value, and which it is hangs on the calls a `Resources` has had before: Android gives
the app's LocaleConfig to a `Resources` only after it has chosen its locales, and compares each
update's locales with those it left. `golden/localeconfig` is an app of its own for that, its
`res/xml/locales_config.xml` supporting en-US, fr and es with en-US the default, and values of
fr, es, de and ja. Its `LocaleConfigDumpTest` dumps lifecycles, a `Resources` made for some
languages, then turned, then given others, and the app's own `Resources` given languages of its
own (`LocaleManager`), into `golden/localeconfig/data/`, which `GoldenLocaleConfigTest` replays
through `setConfiguration` and `setLocaleConfig`:

```sh
python scripts/golden/pull_golden.py --app localeconfig
```

`hydroid-rc pick` replays such a lifecycle by hand: `--locale-config <file>` gives the
`Resources` the app's LocaleConfig after the first device, as Android does, if that has more than
one language, and each `--then <qualifiers> [--locales <tag,...>]` sets the same `Resources` to
another device, of the languages of the one before, its `--locales` and the locale of its
qualifiers, unless it names others: `--locales`, or a language in its qualifiers, which drops the
`--locales` before too. It prints the
lines of each device in turn, each starting with its locale. A `Resources` made for fr and es,
then turned, reads `string/es` in es only at the turn:

```sh
hydroid-rc pick golden/localeconfig/src/main/res mcc310-port --locales fr-FR,es-ES --locale-config golden/localeconfig/src/main/res/xml/locales_config.xml --then mcc310-land
```

`HydroidRc.PicksWhatAndroidPickedWithLocaleConfig` checks it against every lifecycle of
`golden/localeconfig/data`.

Of a list of languages, Android reads an app's resources in the first that the app has, and
takes it to have English, which it keeps in `values/`; the golden app has `values-en*/`, so
neither is seen there. The first step of a `golden/localeconfig` lifecycle chooses so, without
the LocaleConfig, and that app has no English: `ko-KR,en-GB,ja-JP` reads in en-GB, and
`ko-KR,en-XA,ja-JP` in ja, as en-XA is a pseudo-locale and no English (#252). An app with no
locales but the pseudo-locales Android reads in the first the system's resources have.
`golden/nolocale` is an app of its own for that, with `values-en-rXA/` and `values-ar-rXB/`,
whose `NoLocaleDumpTest` dumps lifecycles as `LocaleConfigDumpTest` does into
`golden/nolocale/data/`, which `GoldenNoLocaleTest` replays: `cy-GB,ja-JP` reads in ja, as the
system has no Welsh. It dumps the locales of the emulator's system resources too, into
`golden/nolocale/data/system_locales.txt`, which has a few the AOSP folder list has not (en,
en-XA, ar-XB) and has not some it has; both tests have in the table a package android of a
folder for each, which hydroid must leave out of the app's locales. As the system has the
pseudo-locales, whether the app's count with the system's the dump does not tell, only
`ResourcesLocale.TheAppsPseudoLocalesCountWithTheSystems`:

```sh
python scripts/golden/pull_golden.py --app nolocale
```

### Colors, fonts and plurals

`golden/trees` is an app of what Android reads from XML files and plurals. Its `TreeDumpTest` dumps
into `golden/trees/data/`, which `GoldenTreeTest` compares hydroid with:

- `default.json` and `night.json`: the `ColorStateList` and the color of each of the app's colors,
  under two themes, one of no style and none at all, and of each of the framework's `<selector>`s
  under seven of its themes and none; what `TypedArray` gives of the elements of
  `xml/tree_views.xml`; the framework's plain colors; and the fonts of each `<font-family>`.
  `color/lightness.xml` has 24 colors at 22 values of `android:lStar` each.
- `plurals.json`: the text of 166 quantities in each of over 600 locales, and that of plurals which
  have not every quantity.
- `overlaid.txt`: the framework's resources that the emulator gives another value, as those of its
  wallpaper. Of a color that is of one, the test compares the states alone.

Android keeps a `ColorStateList` it has read, and applies the theme to it again whenever it is asked
for. For a few files that is not what it first gave:

- An item whose color is a resource that is itself `?attr/x` is magenta at first, even if the theme
  has `x`, and has the color of the theme from then on. An `android:alpha` or `android:lStar` that
  is such a resource is likewise not there at first.
- A color the theme has no value for has the alpha of its item twice from then on.

Where a color of the dump has two values, the dump has both, and hydroid always gives the first
(`ColorStateList.h`), so that nothing depends on what was asked before. To have the color of the
theme, name `?attr/x` in the item itself. Android keeps the list only until memory is collected, so
another dump can have the later value in other places.

```sh
python scripts/golden/pull_golden.py --app trees
```

### AppCompat and Material Components

`golden/libraries` is an app that uses the two, at exact versions, and has some resources of its own
in place of theirs. None of their files is in this repository: `libraries.txt` names each library
whose `res/` the app has, in the order they are merged, with its SHA-256, and CMake downloads them
from Google's Maven repository for the tests, unless `HYDROID_RES_USE_SYSTEM_DEPS` is on, which
downloads nothing and skips the tests below. hydroid merges them as the plugin does
([Android libraries](#android-libraries)), and

- `Aapt2Table.AppWithLibrariesDumpsLikeItsApk` compares all of the package with `table.tsv`, what
  `aapt2 dump resources` prints of the APK that the plugin (9.5.1) builds, with a hash for the values
  of each resource. hydroid keeps what the app's minSdk, 24, makes of no use, as `anim/` beside
  `anim-v21/`, and aapt2 link does not, so the test leaves that out first;
- `XmlTree.LibrariesLikeTheirApk` compares each XML file of that APK with `trees.tsv`, a hash of what
  `aapt2 dump xmltree` prints of it, but for the line numbers;
- `Constants.OfAnAppWithLibraries` compares the styleables with `styleables.txt`, those in the
  `R.txt` of that app, as no dump has them;
- `GoldenStyle.GivesWhatAndroidGaveWithLibraries` compares the attributes of buttons and texts under
  eight themes of the two, and all that four of these give, with `data/*.json`, which the app's own
  `StyleDumpTest` dumps under three conditions;
- `Hrt.GoldenTablesReadBackTheSame` and `Hrt.GoldenTablesLinkedAgainAreAsCompiledAgain` take this
  app too, as a [compiled table](#compiled-tables), and the second a screen made for it. Without
  the libraries they leave only this app out.

The app is built with the same aapt2 flags as `golden/aapt2` ([What aapt2 makes](#what-aapt2-makes)).
To raise a version, change `golden/libraries/build.gradle.kts`, and run

```sh
python scripts/golden/gen_libraries.py                # libraries.txt, table.tsv, trees.tsv, styleables.txt
python scripts/golden/pull_golden.py --app libraries  # data/
```

### Texts with tags

`golden/spans` is an app of texts with tags in them: of each that Android knows, with nothing in
them, in and next to one another, around emoji and collapsed whitespace, and past a `\u0000`. Its
`SpanDumpTest` dumps into `golden/spans/data/spans.json` the spans that `getText`,
`getQuantityText`, `getTextArray` and `TypedArray` give, each with its start, end, flags and what it
is made of. `GoldenSpanTest` makes the same spans of what the C API gives, as Android's
`StringBlock.applyStyles` does, and so holds the places and attributes of the tags to them.

```sh
python scripts/golden/pull_golden.py --app spans
```

### What aapt2 makes

The plugin (9.5.1) compiles values and most files (raw, layout, xml) with a compiler of its own,
not aapt2, and that writes the variant of a locale with no script as empty (#198). An app it
builds has `values-b+de+DE+1901` as `values-de`, `values-b+ca+ES+valencia` as `values-ca` and
`raw-b+de+DE+1901/x.txt` as `res/raw-de/x.txt`, and it fails on `values-b+de+1901`;
`values-b+sr+Latn+RS+ekavsk` keeps its variant. No option turns that compiler off. hydroid
follows aapt2, which keeps the variant, so from such a folder it can pick another value than
an app built by the plugin does. (aapt2 drops variants only after a region in a `b+` name of
four subtags, and hydroid with it: `values-b+de+DE+1901+1996` is `de-rDE`, #225.) The
`folder-locale-variant` case of `table_cases.json` checks what aapt2 makes of them, and
`ConfigMatchTest` the rules for variants, from AOSP's tests; the golden app checks only that a
matching variant wins, and only with a script.

The aapt2 files need only the SDK (build-tools 37.0.0 and platform android-37.2), no device, but
they must be made on Windows: aapt2 writes some rows otherwise on Linux and macOS (#62).

```sh
python scripts/golden/gen_aapt2_values.py    # golden/aapt2/values.tsv
python scripts/golden/gen_aapt2_configs.py   # golden/aapt2/configs.tsv
python scripts/golden/gen_aapt2_strings.py   # golden/aapt2/strings.json
python scripts/golden/gen_aapt2_table.py     # golden/aapt2/table*.txt, app_*.txt, table_cases.json, framework*.tsv
python scripts/golden/gen_aapt2_r.py         # golden/aapt2/r.txt
```

The table files are what `aapt2 dump resources` prints of `golden/table/res`, of the golden app's
`res/`, of the small folders of `table_cases.json` and of `framework/res`, linked with
`--no-auto-version`, `--no-version-vectors`,
`--no-version-transitions`, `--no-resource-removal` and `--no-resource-deduping`, which keep
aapt2 from adding or dropping values the folder does not say. The dump of `framework/res` is
20 MB, so `framework.tsv` has its packages, types and resources line by line, and of the values of
each resource only a hash. `hydroid-rc dump <res> [--framework <res>] [<package>]` prints a folder
the same way, from hydroid's `ResourceTable`, to compare by hand; the package `android` it loads as
the framework. `--feature-flags` is as for `pick`.

The trees are what `aapt2 dump xmltree` prints of the XML files of the same folders:
`table_trees.txt` and `app_trees.txt` whole, those of `table_cases.json` with each case, and in
`framework_trees.tsv` a hash of each file of the framework, which are of `android.jar`.
`hydroid-rc xmltree <res> [--file <path>] [--min-sdk <api>] [--framework <res>] [<package>]` prints
hydroid's the same way.

`r.txt` is the `R.txt` that aapt2 writes of `golden/table/res`, of the golden app's `res/` and of
`tests/constants/res`, which has names that are hard to make constants of. `ConstantsTest` compares
it with the [constants](#resource-constants) of `hydroid-rc`.

On another OS the scripts stop. With `--any-host` they run anyway and write
`build/aapt2-<os>-<cpu>/` instead of `golden/aapt2/`, to compare with the golden files.

A folder added to the golden app goes into `configs.tsv`, `app_table.txt` and `r.txt` too, so those
scripts run again after it.

## The framework

What an app names as `@android:color/white` or `?android:attr/textColor` is in the framework's own
resources. `framework/res` is all of them, AOSP's `frameworks/base/core/res/res` at the commit of
`android17-qpr2-release` that `scripts/gen_locale_data.py` pins, translations and images too:

```cpp
hydroid::res::ResourceTable table;
table.addFramework("framework/res");
table.addPackage("app/src/main/res", "com.example", hydroid::res::kAppPackageId);
```

The table gives them the ids they have in `android.jar`; `framework/README.md` names the few
private resources that differ. An app that names nothing of `android` outside its
XML files needs none of it. It is under the Apache License 2.0: an app that ships it,
or a part of it, ships `framework/NOTICE` too.

```sh
python scripts/get_framework.py
```

downloads it again, after the pinned commit has moved. The `locale tables` job of the full CI does
too, and fails when it is not what the repository has.

## Compiled tables

Reading a `res/` folder takes time, seconds for the framework's, and needs the folder. `hydroid-rc`
does it beforehand, and writes the package to a `.hrt` file:

```sh
hydroid-rc compile framework/res -o framework.hrt android
hydroid-rc compile app/src/main/res -o app.hrt --framework framework.hrt --files app-files com.example
```

```cpp
hydroid::res::ResourceTable table;
std::vector<hydroid::res::Diagnostic> errors;
if (!table.addHrt("framework.hrt", &errors) || !table.addHrt("app.hrt", &errors)) {
  for (const hydroid::res::Diagnostic& e : errors) std::cerr << e << '\n';
}
```

The table is then the one the folders give, with the same ids. The file is mapped into memory and
used from there, so nothing may write to it while a table has it; to replace it, a new one is
renamed to it, as `hydroid-rc` does. In C it is `hydroid_res_table_add_hrt`. A string too large for
an APK is `STRING_TOO_LARGE`, as from the folder, but only `compile` tells of it, not the load.

A `.hrt` file that is in memory already loads from there, without a copy:

```cpp
auto bytes = std::make_shared<const std::vector<char>>(download());
// Of the first byte, not of the vector.
table.addHrt(std::shared_ptr<const void>(bytes, bytes->data()), bytes->size(), &errors);
```

Nothing is written to the bytes, nor may the app write to them while a table has the package, which
keeps the `shared_ptr` for as long. Only bytes whose address is no multiple of 8 are copied, and
those of a package that is [linked again](#a-screen-that-an-app-downloads). In C it is
`hydroid_res_table_add_hrt_data`, which takes a function to call once the bytes are not used any
more, or copies them if it is given none.

- **A file for each package.** It has the package's name and id, what `--min-sdk` and
  `--feature-flags` made of it, and the [libraries](#android-libraries) of `--library`, so none of
  these is given again.
- **An app, a library or the framework.** The id of a package is `7f`, an app's, unless
  `--package-id` gives another, from `0x7f` to `0xff`; the framework, `android`, has its own. `-I`
  gives a package whose resources the folder may name, once for each. The two are named as in aapt2:

  ```sh
  hydroid-rc compile lib/src/main/res -o lib.hrt --package-id 0x80 -I framework.hrt com.example.lib
  hydroid-rc compile app/src/main/res -o app.hrt -I framework.hrt -I lib.hrt com.example
  ```

  They are loaded in the order given, so each goes after those it names something of; that of
  `--framework`, which is the framework too, goes before them all. A library is given as its `.hrt`
  file: `-I` takes no `res/` folder but the framework's, as a folder does not say its package's name
  and id. Two packages of one name or id are an error, as is one that is missing. `dump`, `pick` and
  `xmltree` take both options too.
- **The packages it names** something of, as the framework, are loaded before it, and are the ones
  it was compiled with: with another, or a changed one, it does not load, and is to be compiled
  again, or [linked again](#a-screen-that-an-app-downloads). From a folder or from a `.hrt` file is
  the same. Nor does one compiled without the framework, whose XML files name something in
  `android`, load into a table that has `android`: `compile` warns of that, and of a folder with no
  resources, but does not fail.
- **Images, fonts and raw files are not in it**, only where they are. `--files <folder>` copies them
  to the paths they have in an APK (`res/drawable-hdpi-v4/icon.png`), which is what
  `FileRef::path` says. Each copy has the bytes of the file in the folder, but not its permissions.
  An APK can have other bytes: outside `raw/`, aapt2 compresses a PNG again, and takes the border
  off a `.9.png` and writes what it says as chunks, `npTc` and others. XML files are in the `.hrt`
  file, as trees.
- **What it is made from stays as it is.** `compile` fails, before it writes anything, where `-o`, a
  file of [constants](#resource-constants) or `--files` would write into the `res/` folder or one
  that `--framework`, `-I` or `--library` gives, or replace a `.hrt` file that one of them gives, or
  where one of them is a file that `--files` copies. A path that starts with `-` is given as
  `./-name`.
- **Several runs may write the same file at once**: it is then that of one of them, whole. One that
  is killed can leave a file `hydroid-rc-*.tmp` beside what it was writing, in the folder of
  `--files` too. That file can be deleted.
- **Every later 1.x reads it**, from the files of 1.2 on ([Compatibility](#compatibility)). A file
  that this version cannot read, or one that is damaged, is an error that says so.

### A smaller framework

`framework.hrt` is 22 MB, and most of that no app can name, as the texts of the system's own screens
in each of its languages. `hydroid-rc shrink` writes another with what is `<public>` and what that
leads to, as the private styles, colors and images that the public themes are made of. That is 2 MB:

```sh
mkdir small
hydroid-rc shrink framework.hrt -o small/framework.hrt
hydroid-rc compile app/src/main/res -o app.hrt --framework small/framework.hrt com.example
```

The app has that one in place of the whole one. What is in it has the same ids, names and values, in
every language and for every device.

- **The app is compiled with the same one**, and so are its libraries, as a `.hrt` file loads with the
  packages it was compiled with alone. A [screen](#a-screen-that-an-app-downloads) that was compiled
  with the whole framework is linked again as it loads, if it names nothing that is left out.
- **What an app names that is private**, as `@*android:string/done_label`, is then not found as the
  app is compiled. `--keep <file>` keeps what a file names, and what that leads to: a name in each
  line, `android:string/done_label`. What `hydroid-rc needs` prints of the app, compiled with the
  whole framework, is such a file:

  ```sh
  hydroid-rc compile app/src/main/res -o app.hrt --framework framework.hrt com.example
  hydroid-rc needs app.hrt > needs.txt
  mkdir small
  hydroid-rc shrink framework.hrt -o small/framework.hrt --keep needs.txt
  hydroid-rc compile app/src/main/res -o app.hrt --framework small/framework.hrt com.example
  ```

  What the code of the app finds by its name alone goes into another one, as no `.hrt` file says
  that. Names of other packages, empty lines and lines that start with `#` or a space are passed
  over. The file is in UTF-8, which is not what `>` writes in Windows PowerShell.
- **The images, fonts and raw files** of the framework, `files/` of
  `hydroid-res-<version>-framework.zip`, are fewer too, for an app that opens them: 3 MB of 15.
  `--files-from files --files small/files` copies those that are still named.
- **Only the framework** is made smaller. What an app or a library has is named by its code too.
- **In Xcode**, `"framework": "public"` in `hydroid-res.json` does this ([In Xcode](#in-xcode)). It
  has no `--keep`: an app that names what is private takes `true`.

### A screen that an app downloads

A screen that names resources of the app is compiled with one version of the app, and may be loaded
into another. `HrtOptions::relink` then finds each resource it names by its name, and gives it the
id it has in the app that is there:

```cpp
hydroid::res::HrtOptions options;
options.relink = true;
if (!table.addHrt("home.hrt", options, &errors)) {
  for (const hydroid::res::Diagnostic& e : errors) std::cerr << e << '\n';
}
```

The package is then what compiling the screen again with that app would make. With the app it was
compiled with, it loads as without the option. In C it is `hydroid_res_table_add_hrt_relinked`, and
`hydroid_res_table_error` has each thing that does not fit, as `errors` does.

An app that checks the signature of what it downloads gives `addHrt` the very bytes that it checked,
with the same options ([Compiled tables](#compiled-tables)), and not the path of a file, which may
be another one by then. In C the `relink` of `hydroid_res_table_add_hrt_data` is for that.

- **What must still be there**: every resource of the app and of the framework that the screen
  names, of the same type. An `<attr>` must take the same formats, and an `<enum>` or `<flag>` that
  the screen uses must have the same value. If not, `errors` has each one, and the table stays as it
  was. What the app no longer makes `<public>` is still found, as on Android.
- **A text that has become a name**: where an `<attr>` takes any text beside its enums or flags, and
  the app has a new one named as a text that the screen gives it, compiling the screen again would
  make a number of that text. That is an error too. So is such a text in quotes, which would stay a
  text: the file does not say how it was written.
- **The minimum and maximum** of an `<attr>` are not looked at: a number that the app no longer
  allows is kept.
- **Its package id** may be that of another screen: it then gets another one, the lowest free from
  `0x80` on. So find its resources by name (`table.find("com.example.home:layout/main")`), and keep
  no id of them. Its package name must be its own.
- **Its languages count as the app's** from when it is loaded. A screen with a `values-ja/`, in an app
  that has none, may turn the texts of the whole app into those of its `values/`, for a user of
  Japanese and then Korean who read it in Korean. [The languages of an app](#the-languages-of-an-app)
  has why, and what to do.
- **Its images and fonts** are in the folder that `--files` made, which is downloaded with it. Keep
  one folder for each screen, as two may have a file of the same path. `ResolvedValue::package`
  says which package a file is of, also where the screen names an image of the app:

  ```cpp
  const auto v = resources.getValue(id);  // of the kind ValueKind::File
  const std::string file = folderOf[std::string(v->package->name)] + "/" +
                           v->package->files[v->value.index()].path;
  ```

A screen names what the app has made `<public>` as `@com.example:color/brand`. All else in the app
is private, which is everything in an app that has no `<public>`, and the themes and attributes of
its [libraries](#android-libraries) too. To name that, say that you mean to, as for aapt2. In
`values/`:

```xml
<resources xmlns:app="http://schemas.android.com/apk/prv/res/com.example">
  <color name="title">@*com.example:color/brand</color>
  <style name="Theme.Home" parent="*com.example:Theme.App">
    <item name="*com.example:colorPrimary">@color/title</item>
    <item name="android:textColorLink">?app:attr/colorPrimary</item>
  </style>
</resources>
```

And in a layout:

```xml
<com.google.android.material.button.MaterialButton
    xmlns:android="http://schemas.android.com/apk/res/android"
    xmlns:app="http://schemas.android.com/apk/prv/res/com.example"
    android:textColor="?app:attr/colorPrimary"
    app:cornerRadius="4dp" />
```

- `prv` in the namespace is what makes all that has its prefix private. With `apk/res/com.example`
  only what is `<public>` is found.
- An attribute of the theme has no form with `*`: `?*com.example:attr/colorPrimary` is not a
  private reference, in aapt2 neither. Use the prefix, as above.
- The app can instead make public what its screens use: `<public type="attr" name="colorPrimary"/>`
  in its `values/`.

`hydroid-rc needs` lists what a file names of other packages. It reads that file alone, without the
app or the framework, so the list can be checked against a version of the app before the screen is
given to it:

```sh
$ hydroid-rc needs home.hrt
android:attr/text PUBLIC type=string
com.example:attr/mode type=string|enum
  compact=1
  "large"
com.example:string/title
```

Each line is a resource, by the name that `table.find` takes. `PUBLIC` says that it was public as
the file was compiled; one without it is found too. `type=` has the formats that an `<attr>` took,
and under it are the enums and flags that the screen uses, with their values. A line in quotes is a
text that the screen gives an `<attr>` that has enums or flags too, written as a string of JSON: the
app must have no enum or flag of that name, nor, for flags, of every name in a text as `a|b`. Spaces
around a name do not count. A file whose XML files name something in `android`, and that was compiled
without it, does not say what: that is a warning. One of a later version that this one cannot link
again is an error, as there may be more that it names.

### Replacing a package while the app runs

`ResourceTable::replaceHrt` puts the package of a new `.hrt` file in the place of the one of the same
name, as when a screen is downloaded again, and `removePackage` takes one out:

```cpp
if (!table.replaceHrt("home-2.hrt", options, &errors)) { /* the table is as it was */ }
if (!table.removePackage("com.example.home", &errors)) { /* so is it here */ }
```

The table is then what it would be if it had been made so from the start, and the next call of each
`Resources` and `Theme` of it gives the new values. The memory of the old package, and its file, are
let go once no table has it. `replaceHrt` takes the bytes of a `.hrt` file too, as `addHrt` does.

- **Packages that name resources of the one that is replaced**, as screens do of the app, are linked
  again with the new one, by name, as with `HrtOptions::relink`, whether they came from a `.hrt` file
  or from a folder. Where a name is not there any more, or means another thing, nothing is replaced,
  and `errors` says which package names it. A package that others name resources of is not taken out:
  take those out first.
- **Ids may change**, also in the packages that are linked again, where the new package has another
  package id. Find them again by name. A `Theme` keeps the ids of its styles, so `clear()` it and
  apply the styles again. [Constants](#resource-constants) are good with the package they were made
  with alone.
- **What was read from the table before is not to be used any more**: strings, `XmlNode`,
  `TypedArray`, `FontFamily`, `Candidate`, `ResolvedValue`. It goes with the package, unless a copy of
  the table still has that. A `Config` and a color stay.
- **Read a `ColorStateList` and an `AttributeSet` again too.** They keep their memory, but have ids
  in them: the states of each color, and the attributes, the `style` and the `source` of an element.
  With the ids of now they give a wrong color or value, and no error.
- **An app with a `LocaleConfig`** calls `setConfiguration` again. As on Android, a table that
  changed is read in one language until then, without the `LocaleConfig` that the `Resources` was
  given. If the new file has another one, give it that first.
- **Save the new file under another name**, and delete the old one after. Windows may refuse to put
  one in the place of a file that is mapped, and nothing may write to that on any system.

A table may not change while another thread reads it. An app that reads on several threads changes a
copy, which shares the packages and so costs little, and puts it in the place of the old one at once:

```cpp
struct Loaded {
  explicit Loaded(hydroid::res::ResourceTable t)
      : table(std::move(t)), resources(table), theme(resources) {}
  const hydroid::res::ResourceTable table;
  hydroid::res::Resources resources;  // of `table`, so it goes before it
  hydroid::res::Theme theme;          // of `resources`, so it goes before that
};
std::shared_ptr<Loaded> current;  // read and replaced under a mutex

hydroid::res::ResourceTable next = current->table;
if (next.replaceHrt("home-2.hrt", options, &errors)) {
  auto loaded = std::make_shared<Loaded>(std::move(next));
  const hydroid::res::ResourceTable& table = loaded->table;
  hydroid::res::Resources& resources = loaded->resources;
  resources.setConfiguration(device, locales);
  // The LocaleConfig, if the app has one, which the next setConfiguration takes in.
  if (const auto id = table.find("com.example:xml/locales_config")) {
    if (const auto languages = hydroid::res::getLocaleConfig(resources, *id, &errors)) {
      resources.setLocaleConfig(*languages);
      resources.setConfiguration(device, locales);
    }
  }
  // The styles, by the ids they have now.
  if (const auto id = table.find("com.example:style/Theme.App")) {
    loaded->theme.applyStyle(*id, true);
  }
  // Under the mutex: current = loaded;
}
```

A thread takes a copy of `current` for as long as it reads, a frame for example, and all it read is
good until then. The old table goes with the last of those copies, and its `Resources` and each
`Theme` of that go with it: a `Theme` is of the `Resources` it was made with, so one that is kept
would go on with the old values, and then read memory that is gone. `generation()` tells the two
apart: no two `Resources` have the same. The ids of the new table are others here too, so what the
list above says of them, and of what has them in it, is so for the copy.

In C these are `hydroid_res_table_replace_hrt`, `hydroid_res_table_replace_hrt_relinked`, which is
as with `relink`, `hydroid_res_table_replace_hrt_data` for the bytes of a file, with `relink` or
without, `hydroid_res_table_remove_package` and `hydroid_res_table_copy`.

## Android libraries

The views of AppCompat and Material Components need the resources of those libraries: their themes,
styles and attributes. Android has no package for a library. The Android Gradle plugin merges the
`res/` of each into that of the app, and so does hydroid-res, as it reads them:

```cpp
hydroid::res::LoadOptions options;
options.libraries = {"material/res", "appcompat/res", "core/res"};
table.addPackage("app/src/main/res", "com.example", hydroid::res::kAppPackageId, options, &errors);
```

```sh
hydroid-rc compile app/src/main/res -o app.hrt --framework framework.hrt \
  --library material/res --library appcompat/res --library core/res com.example
```

All is then `com.example`, which finds `style/Theme.Material3.DayNight` and the styleable
`MaterialButton` as its own, and the one `.hrt` file has all of it, and so has the one `R` of its
[constants](#resource-constants): `R::style::Theme_Material3_DayNight`. `constants`, `dump`, `pick`
and `xmltree` take `--library` too.

- **Folders, not `.aar` files.** A library is given as its `res/` folder. An `.aar` file is a zip
  archive with that folder in it, which CMake unpacks:

  ```cmake
  file(DOWNLOAD
    https://dl.google.com/android/maven2/androidx/appcompat/appcompat/1.8.0/appcompat-1.8.0.aar
    ${CMAKE_CURRENT_BINARY_DIR}/appcompat.aar
    EXPECTED_HASH SHA256=773f79306eb0ca2447af8752e923ce6269e201e7fe6b275cc76e2998ee87e838)
  file(ARCHIVE_EXTRACT INPUT ${CMAKE_CURRENT_BINARY_DIR}/appcompat.aar
    DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/appcompat PATTERNS "res/*")
  ```

  The libraries a library uses are to be given too: `golden/libraries/libraries.txt` has all that
  Material Components 1.14.0 and AppCompat 1.8.0 need. hydroid-res ships none of them; the two are
  under Apache 2.0.
- **The first counts.** What the app has is taken over what any library has, and what a library has
  over that of those after it. To have what an app built by the plugin has, give them in the order of
  its runtime classpath, which the `printLibraries` task of `golden/libraries/build.gradle.kts`
  prints for that app.
- **A resource is taken whole**, for each configuration: a style is not merged with that of the same
  name. Only a `<declare-styleable>` in `values/` has the attributes of every folder.
  `LoadOptions::libraries` has the finer rules, which are those of the plugin 9.5.1.
- **An error names the file** by the folder it was given as, and so its library. A folder given
  twice is an error.
- **Their languages count as the app's.** A library has texts in many languages, and a user whose
  first language is one that only a library has may read the app in that of its `values/`:
  [The languages of an app](#the-languages-of-an-app) has why, and what to do.
- **The C API has no option for libraries.** An app that uses it, from C, Swift or C#, reads the
  `.hrt` file that `hydroid-rc compile --library` makes.

## Resource constants

Code names a resource by its id. `hydroid-rc` writes the ids of a package as constants, as Android's
`R`, so that the compiler finds a name that is wrong:

```sh
hydroid-rc compile app/src/main/res -o app.hrt --framework framework.hrt --r-cpp R.h --r-swift R.swift --r-csharp R.cs com.example
hydroid-rc constants framework.hrt --r-cpp android_R.h --r-namespace android
```

| | A resource | A styleable, and the place of an attribute in it |
| --- | --- | --- |
| Swift | `R.string.title` | `R.styleable.MyView`, `R.styleable.MyView_android_text` |
| C++ | `R::string::title` | `R::styleable::MyView`, `R::styleable::MyView_android_text` |
| C# | `R.String.title` | `R.Styleable.MyView`, `R.Styleable.MyView_android_text` |

`compile` writes the files with the `.hrt` file, and `constants` alone, of a `res/` folder or of a
`.hrt` file that is there already, as that of the framework or of a package the app names with `-I`.
An app with [Android libraries](#android-libraries) has one `R`, of its own resources and theirs:
`constants` of its folder takes the same `--library` options as `compile`. Both take:

- `--r-swift <file>`, `--r-cpp <file>` and `--r-csharp <file>`, the files to write. One that has the
  constants already is not written again and keeps its time, so that a build compiles no more than
  it must.
- `--r-namespace <name>`, as `app` or `app.views`, what `R` is put in: a namespace, and in Swift an
  `enum`. Two packages of one program need one, as here `android::R`. In Swift none of its parts is
  `Swift`, the module that the types are in.
- `--r-public`, for an `R` that other modules see too, in Swift and C#. It is `internal` without.

**The constants are good with the `.hrt` file that was made with them, and with no other.** The ids
change as resources come and go, so both are made again together. Nor are they good with that file
where it is [linked again](#a-screen-that-an-app-downloads) as it loads: its package may get another
id, and its styleables get the ids of the app that is there. What an app downloads as it runs, as a
screen or its JavaScript, was compiled apart from its code: such resources are found by their names,
with `hydroid_res_table_find` or `ResourceTable::find`, and never by a constant.

**A styleable** is the ids of its attributes in the order of the ids, as in Android and in aapt2's
`R.txt`. It goes into `obtainStyledAttributes` as it is, and the values are read by their places:

```cpp
const auto a = hydroid::res::obtainStyledAttributes(theme, &set, R::styleable::MyView);
const auto text = a.getString(R::styleable::MyView_android_text);
```

```swift
let a = hydroid_res_obtain_styled_attributes(
    theme, &set, R.styleable.MyView, R.styleable.MyView.count, 0, 0, nil)
hydroid_res_typed_array_value(a, R.styleable.MyView_android_text, &value, nil, nil)
```

The C API takes that of C++ with `data()` and `size()`. The places are those in this array, not in
the list of `hydroid_res_table_styleable`, which has the attributes in the order written. That of an
attribute of another package has the package in its name, `MyView_android_text`.

**The names** are those of the resources, but for these:

- A `.`, a `-` and any other character that an identifier of Swift, C++ or C# cannot have is `_`, in
  all three: `Theme.App` is `R.style.Theme_App`, and a file `raw/a (1).txt` is `a__1_`. Letters past
  ASCII stay, but for the few that C# does not take, as the `·` of `col·leccio`, and those past
  U+FFFF. They stay as they are written: a name that is not in NFC, as Hangul in its parts, is not
  the one that a keyboard types, though it looks the same, and GCC warns of it (`-Wnormalized`). A
  name that starts with what an identifier cannot start with has a `_` before it: a file
  `raw/1st.txt`, which aapt2 takes too, is `_1st`.
- A keyword is `` `default` `` in Swift, where `self`, `Self`, `Type`, `Protocol`, `init` and `_` are
  `self_` and so on, `default_` in C++ and `@default` in C#. The type `bool` is one in C++ too:
  `R::bool_::on`.
- In C++ a name that is a macro of `<windows.h>`, of the C headers or of X11's `Xlib.h` has an
  underscore too, on every platform: `ERROR_`, `TRUE_`, `NULL_`, `small_`, `errno_`, `None_`,
  `Status_`. `THIS` has two, as `THIS_` is a macro as well. `tools/hydroid-rc/Constants.cpp` has the
  list, which is not of every macro there is. For another one, `#undef` it after the header that
  makes it, and before the file of constants and the code that uses them.
- In C# a name that is that of its class has an underscore: `R.String.String_`.

Two resources that would have one name, as `a.b` and `a_b`, are an error that names both, and
nothing is written. aapt2 makes one constant of the two. There is none for the XML in an
`<aapt:attr>`, whose name has a `$`, nor, unlike in aapt2, for a resource whose every value is of a
[feature flag](#feature-flags) that is off, which the table has not. Of the package `android` there
are those that are public, as in `android.R`: the array of a styleable has the ids of all its
attributes, and only the public ones have a constant for their place.

In CMake the files are `BYPRODUCTS` of the command that makes the `.hrt` file, as they may be older
than what it is made from ([Using a package](#using-a-package) has the rest):

```cmake
add_custom_command(OUTPUT app.hrt
  BYPRODUCTS R.h
  COMMAND hydroid::rc compile ${CMAKE_CURRENT_SOURCE_DIR}/res -o app.hrt --r-cpp R.h com.example
  DEPENDS ${res} ${CMAKE_CURRENT_BINARY_DIR}/res.txt hydroid::rc
  VERBATIM)
target_include_directories(app PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
```

## Themes and views

`Theme` holds the styles applied to it, and `obtainStyledAttributes` gives a view its attributes as
Android's does: from the element of the layout, its `style=""`, the default style of the theme or
of the code, and the theme itself.

```cpp
hydroid::res::Resources resources(table);
hydroid::res::Theme theme(resources);
theme.applyStyle(*table.find("com.example:style/Theme.App"), true);

const hydroid::res::ResId minHeight = *table.find("android:attr/minHeight");
const hydroid::res::ResId buttonStyle = *table.find("android:attr/buttonStyle");
const hydroid::res::TypedArray a =
    hydroid::res::obtainStyledAttributes(theme, nullptr, {minHeight}, buttonStyle);
const auto metrics = hydroid::res::DisplayMetrics::forDensity(320);
const int height = a.getDimensionPixelSize(0, metrics).value_or(0);  // 96: 48dp in Material
```

`forDensity` also takes the user's font scale, `Configuration.fontScale`. From 1.03 up, sp follows
the curve of Android 14 and later, which makes large text less larger: at 2.0, 14sp is 26dp and
100sp is 100dp. It is in `DisplayMetrics::fontScaleConverter`, as in Android. Metrics filled in
field by field have none, and scale every size by `scaledDensity`; `FontScaleConverter::forScale`
makes one to set there. `deriveDimension` turns pixels back into sp, or another unit, for which
dividing by `scaledDensity` will not do where there is a curve.

The attributes of an element are given as an `AttributeSet`, a list of ids and values, which
`attributeSet` makes of an element of an XML file ([XML files](#xml-files)). A theme follows its `Resources`: after `setConfiguration` it has
the values of the new configuration, with the same styles.

`obtainTypedArray` gives the items of an `<array>`, a `<string-array>` or an `<integer-array>` as a
`TypedArray` too, as Android's does:

```cpp
const auto icons = hydroid::res::obtainTypedArray(resources, *table.find("com.example:array/icons"));
for (size_t i = 0; icons && i < icons->size(); i++) {
  const hydroid::res::ResId icon = icons->getResourceId(i).value_or(0);  // @drawable/...
}
```

The C API has the same, from `hydroid_res_theme_create` and
`hydroid_res_resources_obtain_typed_array` on. A dimension or a fraction that is read by itself is
turned into pixels by `hydroid_res_complex_to_dimension` and the like, as by those of `Complex.h`,
and `hydroid_res_table_name` has the name of an id. For sp by the curve of Android 14 and later, use
the functions that end in `_scaled`, as `hydroid_res_typed_array_dimension_pixel_size_scaled`. They
take a `hydroid_res_scaled_metrics`, which has the font scale of the user; the others scale every
size by `scaled_density`. `hydroid_res_apply_dimension_scaled` and
`hydroid_res_derive_dimension_scaled` turn a number of any unit into pixels, and back. Where a C
function can run out of memory it returns -1, which C takes for true, so compare with `== 1`;
`hydroid_res.h` has the few that differ.

## XML files

Every XML file of a table is a tree from when it is loaded, as aapt2 compiles it: an attribute has
its id and a value already, and comments and `tools:` are gone. What draws or inflates one goes
through it with `XmlNode`:

```cpp
const hydroid::res::ResId layout = *table.find("com.example:layout/main");
for (hydroid::res::XmlNode view = xmlRoot(resources, layout).firstElement(); view;
     view = view.nextElement()) {
  const hydroid::res::AttributeSet set = attributeSet(view, layout);
  const hydroid::res::TypedArray a =
      hydroid::res::obtainStyledAttributes(theme, &set, {minHeight}, buttonStyle);
}
```

The attributes of `android:` have an id only when the framework is in the table. Three kinds of
resource have what Android makes of them, too:

- **Colors**, `ColorStateList.h`: `getColorStateList(theme, id)` gives the colors of a `<selector>`
  for the states of a view, and `getColor(theme, id)` the default one, with `android:alpha`,
  `android:lStar` and the `?attr/` of the theme. `TypedArray` has the same two of an attribute. A
  `<gradient>` is left to what draws it, as a tree.
- **Fonts**, `FontFamily.h`: `getFontFamily(resources, id)` gives the files, weights and slants of a
  `<font-family>`, or the provider it asks for them. The `id` of a font says which package's `res/`
  folder has its file.
- **Plurals**: `Resources::getQuantityText(id, quantity)` gives the text the language has for a
  number, with the `%d` in it left to the caller.

The C API has them from `hydroid_res_resources_xml`, `hydroid_res_theme_color`,
`hydroid_res_resources_font_family` and `hydroid_res_resources_quantity_text` on.

A string with tags in it, as `<b>` or `<font color="#f00">`, is a `StyledString`, whose `spans` have
the name of each tag with its attributes, `font;color=#f00`, and the first and the last UTF-16 unit
of the text it is on. The C API gives them of any `hydroid_res_value` that is a
`HYDROID_RES_VALUE_STYLED_STRING`, wherever it is from, with the attributes apart and the places both
in UTF-16 units, as `NSAttributedString` takes them, and in bytes. The end is the place after the
last one, so that a tag with nothing in it ends where it starts:

```c
for (size_t i = 0; i < hydroid_res_value_span_count(&value); i++) {
  hydroid_res_span span;
  hydroid_res_value_span(&value, i, &span);
  printf("%.*s: %.*s\n", (int)span.name_length, span.name,
         (int)(span.utf8_end - span.utf8_start), value.string + span.utf8_start);
  for (size_t j = 0; j < span.attribute_count; j++) {
    hydroid_res_span_attribute attribute;
    hydroid_res_value_span_attribute(&value, i, j, &attribute);
    printf("  %.*s = %.*s\n", (int)attribute.name_length, attribute.name,
           (int)attribute.value_length, attribute.value);
  }
}
```

What each tag looks like is left to the caller, and so is to widen a `<li>`, or a `<font>` with a
`height`, to whole paragraphs, as Android does: `hydroid_res.h` says how.

An app whose `minSdkVersion` is 30 or higher gives it as `LoadOptions::minSdk`. For a lower one, or
none, aapt2 writes `android:angle="0"` into a `<gradient>` that has no angle, and so does hydroid.
The framework is loaded with one of its own, so `hydroid-rc xmltree` takes no `--min-sdk` for the
package `android`. In C it is an option of a struct that says its own size, as a program and the
library it runs with may not have the same options:

```c
hydroid_res_load_options options;
memset(&options, 0, sizeof options);
options.size = sizeof options;
options.min_sdk = 30;
if (!hydroid_res_table_add_package_with_options(table, "app/src/main/res", "com.example", 0x7f, &options)) {
  fprintf(stderr, "%s", hydroid_res_table_error(table));
}
```

Only the 1 or 0 of a `hydroid_res_table_add_` function says whether the folder or file loaded.
`hydroid_res_table_error` has why it did not, but also what there is to tell of a folder that did:
its strings too large for an APK, which are `STRING_TOO_LARGE` in the table, as aapt2 writes them.
`hydroid-rc` writes those to stderr too, and goes on. Of a `.hrt` file that loaded there is nothing.

## Feature flags

A folder that names a flag in `android:featureFlag` loads only with the value of that flag, as with
aapt2's `--feature-flags`. C++ takes the flags as `LoadOptions::featureFlags`, which
`parseFeatureFlags` reads from aapt2's text; the C API and `hydroid-rc` take that text:

```c
hydroid_res_table_add_package_with_flags(table, "app/src/main/res", "com.example", 0x7f, "a.b=true,c.d=false");
```

```sh
hydroid-rc dump app/src/main/res --feature-flags a.b=true,c.d=false
```

The text is read as aapt2 37.0.0 reads it, and what aapt2 refuses is an error, but for three things.
A flag without `:ro` is on or off as `a.b:ro=true` is, where aapt2 leaves it to the app as it runs,
and refuses it on an item of a style or an array. A flag with no value (`a.b`) is an error where the
folder names it, which in aapt2 one without `:ro` is not everywhere. And `@flags.txt`, which aapt2
reads the flags in a file for, is an error. `parseFeatureFlags` in
`include/hydroid/res/ResourceTable.h` has the details.
The framework is loaded with flags of its own.

## The languages of an app

An app says which languages it has in `res/xml/locales_config.xml`, its LocaleConfig, which its
manifest names by `android:localeConfig`. `getLocaleConfig(resources, id)` reads it from the table,
so from a `.hrt` file too, and `parseLocaleConfig(file)` from the file, which follows no reference in
it and knows no [feature flags](#feature-flags). The C API has both:

```c
hydroid_res_locale_config* app = hydroid_res_locale_config_create();
uint32_t id = hydroid_res_table_find(table, "@xml/locales_config", "com.example");
if (hydroid_res_locale_config_read_resource(app, resources, id) != 1) {
  fprintf(stderr, "%s", hydroid_res_locale_config_error(app));
}
/* For the user to choose one: "en-US", "ko". */
for (size_t i = 0; i < hydroid_res_locale_config_count(app); i++) {
  puts(hydroid_res_locale_config_locale(app, i));
}
/* As Android does it: the resources choose, are given it, and take it in the next time. */
hydroid_res_resources_set_configuration(resources, &device, languages, language_count);
hydroid_res_resources_set_locale_config(resources, app);
hydroid_res_resources_set_configuration(resources, &device, languages, language_count);
hydroid_res_locale_config_destroy(app);
```

`android:defaultLocale` in it, from Android 15, is the language of the values in `values/`. With it a
string that is not in the first language of the user is taken from the next that the app has, rather
than from `values/`. The languages are given as the resources are picked by them, which is not always
the tag that is written: `include/hydroid_res.h` has where they differ. `Resources::setLocaleConfig`
in `include/hydroid/res/Resources.h` has the rest.

Give it in an app that has [libraries](#android-libraries) or
[downloaded screens](#a-screen-that-an-app-downloads). Without a default locale, one language is
chosen for the whole table, as on Android: the first of the user's that any package but the framework
has a value in, or that is English. A text that is not in that language is then taken from `values/`.
So where the app has `values/` in English and `values-ko/`, and a library or a screen has a
`values-ja/`, a user of Japanese and then Korean reads the app in English, and not in Korean. With
`android:defaultLocale="en"`, and both languages in the file, the same user reads the app in Korean.

`setLocaleConfig` counts from the next `setConfiguration` on, so call that after it, as above, also
where neither the device nor the user's languages changed. And call it after each change of the
table, as when a screen is loaded: until then the table is read without the LocaleConfig.

## Locale tables

Android matches a locale by its script, and picks between regions by the parent of each locale
(es-MX under es-419 under es), from tables AOSP generates from ICU's CLDR data.
`src/core/LocaleDataTables.inc` holds the same tables, made from AOSP's
`libs/androidfw/LocaleDataLookup.cpp` at the commit of `android17-qpr2-release` the script pins:

```sh
python scripts/gen_locale_data.py
```

It downloads that file from android.googlesource.com, so no test makes the tables again;
`SdkBaseline` checks only that their header names the release and commit the script pins.
The `locale tables` job of the full CI makes them again and fails when they are not the file in
the repository (#228): tables edited by hand, or a header moved to another commit without
them.

## Plural rules

Which numbers are one, two, few or many in a language is by ICU's rules, which Android has of
CLDR. `src/core/PluralRulesTables.inc` holds those of cardinal numbers as functions, made from
AOSP's `external/icu/icu4c/source/data/misc/plurals.txt`, at the commit of
`android17-qpr2-release` the script pins, which is of another repository than the rest. With them
are the codes that `metadata.txt`, beside it, has another language for, as `tw`, which is `ak`:

```sh
python scripts/gen_plural_rules.py
```

It is checked as the locale tables are, and `GoldenTreeTest` checks the rules against Android's.

## Characters of resource names

aapt2 takes a resource name past ASCII by Unicode's XID_Start and XID_Continue: `é`, `가` and `a٣`,
but not `a€`, nor anything past U+FFFF, where its table ends. `src/core/XidTables.inc` holds the
same table, made from AOSP's `tools/aapt2/text/Unicode_data.cpp` at the commit
`scripts/gen_locale_data.py` pins:

```sh
python scripts/gen_xid_tables.py
```

It is checked as the locale tables are, by `SdkBaseline` and by the `locale tables` job.
