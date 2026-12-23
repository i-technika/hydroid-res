#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "hydroid/res/Export.h"
#include "hydroid/res/ResId.h"
#include "hydroid/res/ResourceTable.h"
#include "hydroid/res/Resources.h"

// The fonts of a font resource, res/font/x.xml or res/font/x.ttf, as Resources.getFont reads them
// (android.content.res.FontResourcesParser). To make a typeface of them is left to what draws text.
//
//   <font-family xmlns:android="http://schemas.android.com/apk/res/android">
//     <font android:font="@font/sans" android:fontWeight="400" android:fontStyle="normal"/>
//     <font android:font="@font/sans_bold" android:fontWeight="700" android:fontStyle="normal"/>
//   </font-family>
//
// The attributes are those of the package android, which the table must have for them to have an id
// (ResourceTable::addFramework). Those of app:, which are of AndroidX and not of Android, are not
// read.

namespace hydroid::res {

// All of it is its own but Font::file, which is of the table.
struct FontFamily {
  // Typeface.RESOLVE_BY_FONT_TABLE: the weight or the slant the file itself says it has.
  static constexpr int32_t kByFontTable = -1;

  struct Font {
    std::string path;               // in the APK: "res/font/sans.ttf"
    const FileRef* file = nullptr;  // with its file in the res/ folder; nullptr for a path that is
                                    // written as a text. It goes when the table changes or goes, as
                                    // any pointer into it (ResourceTable::addPackage)
    // The resource `file` is of, the last that a reference led to: its package is the one whose
    // res/ folder has the file. 0 for a path that is written as a text, in a string too.
    ResId id = 0;
    int32_t weight = kByFontTable;  // 400, 700, ...
    int32_t italic = kByFontTable;  // 0 upright, 1 italic
    int32_t ttcIndex = 0;
    std::optional<std::string> variationSettings;  // "'wght' 700"
  };
  // Of a font that an app asks another for as it runs, which has no file here.
  struct Provider {
    std::string authority;
    std::string package;
    std::string query;
    std::optional<std::string> systemFontFamily;
    ResId certs = 0;  // the array of the certificates, or 0
  };

  // In the order written. A <font> with no android:font is left out. Empty with a provider, which
  // has its <font>s passed over.
  std::vector<Font> fonts;
  std::optional<Provider> provider;
};

// Resources.getFont: a file that is no XML is a family of itself alone. nullopt where Android has
// none: for a resource that is not there or is no file, or for an XML whose root is no
// <font-family>, or that has neither a font nor the authority, package and query of a provider.
// `generation`, if given, is set to the generation of `resources` before any was read.
HYDROID_RES_API std::optional<FontFamily> getFontFamily(const Resources& resources, ResId id,
                                                        uint32_t* generation = nullptr);

}  // namespace hydroid::res
