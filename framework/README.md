# The Android framework's resources

`res/` is `frameworks/base/core/res/res` of the
[Android Open Source Project](https://android.googlesource.com/platform/frameworks/base/), every
file of it and unchanged, at the commit of `android17-release` (API 37) that
`scripts/gen_locale_data.py` pins. `hydroid::res::ResourceTable::addFramework` loads it as the
package `android`, id `0x01`, which gives its resources the ids they have in `android.jar`.
Four resources, none of them public, are in only one of the two: `string/hardware`,
`string/show_ime` and `string/user_switched`, which `res/` has in `values-en-rXC/` alone, are not
in `android.jar`, and its `raw/remote_views_color_resources` is not in `res/`.

It is under the Apache License 2.0: `NOTICE` is AOSP's own notice for it, with the license.
What ships `res/`, or a part of it, ships `NOTICE` too.

Edit nothing here. `python scripts/get_framework.py` downloads it again.
