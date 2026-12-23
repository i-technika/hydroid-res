// The resources of a res/ folder linked into a package, as aapt2 link does.

#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "core/PackageData.h"
#include "core/Parsed.h"
#include "hydroid/res/ResourceTable.h"

namespace hydroid::res::detail {

// Merges `folder` into the package `name` with the id `id`: one value per configuration and
// product, the default product kept, ids given and every reference resolved, into this package
// or one of `deps`. nullopt if any of it fails, with the problems in `diag`, which may already
// hold those of reading `folder`, with their positions in it: they fail it too, after compile
// has given them among its own.
std::optional<PackageData> buildPackage(ParsedFolder folder, const std::string& name, uint8_t id,
                                        const LoadOptions& options, const ResourceTable& deps,
                                        Diagnostics& diag);

// Makes `s` what a pool of an APK has of it: STRING_TOO_LARGE for one too large for a pool (#385),
// and all after its first NUL NUL (#396).
void writeToPool(std::string& s);

}  // namespace hydroid::res::detail
