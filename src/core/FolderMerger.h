// The res/ folders of an app and of the libraries it uses made one, as the Android Gradle plugin
// makes them one before aapt2 links them.

#pragma once

#include <string>
#include <vector>

#include "core/Parsed.h"

namespace hydroid::res::detail {

// What `folders` of the package `name` hold as one, those of the libraries first, each over the
// ones before it, and the app's last (LoadOptions::libraries says how). The files come first, in
// the order of the folders, and then the values, those of each configuration together, as they are
// one file to the plugin: ParsedFolder::mergedValues says where they start. The first of two that
// define a file still has it here, which the table builder takes the later one over. So do two
// values of one folder that conflict, on which it fails.
ParsedFolder mergeFolders(std::vector<ParsedFolder> folders, const std::string& name);

}  // namespace hydroid::res::detail
