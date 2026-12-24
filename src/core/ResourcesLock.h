// What Theme.cpp reads of a Resources, all of it at one generation.

#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <vector>

#include "hydroid/res/Resources.h"

namespace hydroid::res {

// A style for the configuration, with the items of its parents, as AssetManager2's ResolvedBag.
struct StyleBag {
  struct Item {
    ResId attr = 0;
    ResId style = 0;  // the one of the chain it is written in
    Value value;
    const Package* package = nullptr;  // of `style`, whose pools `value` points into
  };
  // In the order of their attributes. An attribute is there twice only as Android has it twice: a
  // style that gives it twice (Style, ResourceTable.h), whose first item counts.
  std::vector<Item> items;
  // false for an array, plurals or an attribute, which Android takes for a style with no attribute
  // it knows, but does not apply to a theme.
  bool isStyle = true;

  // The item that counts for `attr`, or nullptr.
  const Item* find(ResId attr) const;
};

// Keeps other threads out of `resources`, with what its table has changed taken in, as long as it
// is there. The functions of Resources wait for it, so none is called under it.
class ResourcesLock {
 public:
  explicit ResourcesLock(const Resources& resources);

  // A number of what `resources` holds now, a table and its configuration, that no other
  // Resources has or had. It moves with that, so an assignment to `resources`, or a swap, changes
  // it, where the generation, which each counts from 0, may be the same.
  uint64_t serial() const;
  uint32_t generation() const;

  // AssetManager2::GetResource: the value of `id`, with a reference as it is. A bag is a reference
  // to itself, and `candidate` has what it is.
  std::optional<ResolvedValue> get(ResId id) const;

  // AssetManager2::GetBag: nullptr if there is no value of `id` for the configuration, if it is no
  // bag, or if a parent has none. It goes when the generation, or the serial, changes.
  // Of a style whose parent's parent has none, GetBag says so the first time only. That look leaves
  // behind the ids it went through (cached_bag_resid_stacks_), so the next takes the parent for one
  // of a circle, and gives the style's own items alone. What a style has would then hang on how
  // often it was asked for, so here it is nullptr every time.
  const StyleBag* bag(ResId id) const;

  // AssetManager2::ResolveReference: what `reference`, a Reference, leads to. If that is nothing,
  // `broken`, and `value` is as TypedArray::Item says of one that could not be followed, but that
  // its `package`, as its `candidate`, is nullptr if `reference` itself is the last that was read.
  struct Followed {
    ResolvedValue value;
    bool broken = false;
  };
  Followed follow(const Value& reference) const;

 private:
  Resources::Impl& impl_;
  std::lock_guard<std::mutex> lock_;
};

}  // namespace hydroid::res
