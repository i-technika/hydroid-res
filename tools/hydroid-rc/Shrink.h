// The framework without what no app can name, for an app to have in place of all of it (#489).

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "hydroid/res/ResId.h"
#include "hydroid/res/ResourceTable.h"

namespace hydroid::rc {

// Why `package` cannot be made smaller: its file has something of a later version, which would be
// lost without a word. "" if it can.
std::string whyNotShrunk(const res::Package& package);

// `package` with what is public in it, what `keep` has the ids of, and all that any of these leads
// to: the styles that a style is of, the resources that a value, a style or an XML file names, the
// ids of the <enum>s and <flag>s of an <attr>. What is there has the id, the name and the values it
// has in `package`, for every configuration, so that code and .hrt files with the ids of the one
// may be given the other. nullptr if it takes 2 GB or more.
std::shared_ptr<const res::Package> shrunk(const res::Package& package,
                                           const std::vector<res::ResId>& keep);

// The resources of `package` of `table` that `text`, the content of a file of --keep, names, one
// in each line: android:string/ok, also with @ or @* before it. What follows a space in a line is
// passed over, as is a line that starts with one, so that it may be what `hydroid-rc needs` prints,
// and so is an empty line, one that starts with # and the name of a resource of another package.
// Each line that is none of these, or names nothing, goes to `wrong`, with why.
std::vector<res::ResId> namedIn(std::string_view text, const res::ResourceTable& table,
                                const res::Package& package,
                                const std::function<void(int line, const std::string& why)>& wrong);

}  // namespace hydroid::rc
