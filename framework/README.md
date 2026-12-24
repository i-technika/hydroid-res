# The Android framework's resources

`res/` is `frameworks/base/core/res/res` of the
[Android Open Source Project](https://android.googlesource.com/platform/frameworks/base/), every
file of it and unchanged, at the commit of `android17-qpr2-release` (API 37.2) that
`scripts/gen_locale_data.py` pins, and two files more. `values/colors_dynamic.xml` and
`values-night/colors_dynamic.xml` are not in AOSP, whose build makes them: here
`scripts/get_framework.py` does, of the names in `values/colors.xml` and `values/symbols.xml`.
`hydroid::res::ResourceTable::addFramework` loads the folder as the package `android`, id `0x01`,
which gives its resources the ids they have in `android.jar` of the platform android-37.2, but for
one thing: AOSP has a private integer more, `integer/config_temporaryBrightnessTimeout`, which came
to it after that `android.jar` was made, so the ids of the 125 integers after it, all private too,
are one higher here. Eight resources more, none of them public, are in only one of the two:

- `string/hardware`, `string/input_method_language_settings`,
  `string/input_method_switcher_settings_button`, `string/select_input_method`, `string/show_ime`
  and `string/user_switched`, which `res/` has in `values-en-rXC/` alone, are not in `android.jar`.
- `raw/remote_views_color_resources` of `android.jar` is not in `res/`, and
  `string/media_route_chooser_share_cast_others`, of a feature flag that is off, has values for the
  pseudo-locales alone there and none here.

AOSP's translations are newer in places too: 48 of them, of 36 strings, all private, are not those
of `android.jar`. `scripts/golden/gen_aapt2_table.py` checks the names and the ids of all the
resources against `android.jar`, and the values, but for translations, of those a feature flag or
`get_framework.py` decides.

It is under the Apache License 2.0: `NOTICE` is AOSP's own notice for it, with the license.
What ships `res/`, or a part of it, ships `NOTICE` too.

Edit nothing here. `python scripts/get_framework.py` downloads it again.
