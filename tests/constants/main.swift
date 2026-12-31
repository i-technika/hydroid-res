// As main.cpp, in Swift: the constants are the ids that the library finds for the names, and the
// array of a styleable goes into the C API as it is. The arguments are the .hrt files of framework/
// and of res/.

import Darwin

var failures = 0

func check(_ ok: Bool, _ what: String) {
    if ok { return }
    print("failed: \(what)")
    failures += 1
}

let names: [(UInt32, String)] = [
    (R.attr.Styleable, "attr/Styleable"),
    (R.attr.a_dotted, "attr/a.dotted"),
    (R.attr.own, "attr/own"),
    (R.bool.on, "bool/on"),
    (R.drawable.shape, "drawable/shape"),
    (R.layout.main, "layout/main"),
    (R.raw._1st, "raw/1st"),
    (R.string.title, "string/title"),
    (R.string.with_dot, "string/with.dot"),
    (R.string.with_dash, "string/with-dash"),
    (R.string.__, "string/_"),
    (R.string.한글, "string/한글"),
    (R.string.func, "string/func"),
    (R.string.`nil`, "string/nil"),
    (R.string.`Any`, "string/Any"),
    (R.string.template, "string/template"),
    (R.string.delete, "string/delete"),
    (R.string.and, "string/and"),
    (R.string.uint, "string/uint"),
    (R.string.string, "string/string"),
    (R.string.object, "string/object"),
    (R.string.self_, "string/self"),
    (R.string.Self_, "string/Self"),
    (R.string.Type_, "string/Type"),
    (R.string.Protocol_, "string/Protocol"),
    (R.string.init_, "string/init"),
    (R.string.R, "string/R"),
    (R.string.std, "string/std"),
    (R.string.uint32_t, "string/uint32_t"),
    (R.string.Swift, "string/Swift"),
    (R.string.Int, "string/Int"),
    (R.string.UInt32, "string/UInt32"),
    (R.string.String, "string/String"),
    (R.string.Equals, "string/Equals"),
    (R.string.ERROR, "string/ERROR"),
    (R.string.TRUE, "string/TRUE"),
    (R.string.NULL, "string/NULL"),
    (R.string.small, "string/small"),
    (R.string.errno, "string/errno"),
    (R.string.max, "string/max"),
    (R.style.Theme_App, "style/Theme.App"),
    (android.R.attr.text, "android:attr/text"),
    (android.R.attr.textColor, "android:attr/textColor"),
]

guard CommandLine.arguments.count == 3, let table = hydroid_res_table_create() else {
    fatalError("usage: constants <framework.hrt> <constants.hrt>")
}
for file in CommandLine.arguments.dropFirst() {
    check(hydroid_res_table_add_hrt(table, file) == 1, "\(file) loads")
}
for (id, name) in names {
    check(hydroid_res_table_find(table, name, "com.example") == id, name)
}

check(R.styleable.MyView.count == 5, "the size of MyView")
check(R.styleable.MyView[R.styleable.MyView_android_textColor] == android.R.attr.textColor,
      "MyView_android_textColor")
check(R.styleable.MyView[R.styleable.MyView_a_dotted] == R.attr.a_dotted, "MyView_a_dotted")
check(R.styleable.Styleable[R.styleable.Styleable_Styleable] == R.attr.Styleable, "Styleable")
check(R.styleable.R.isEmpty, "R")

guard let resources = hydroid_res_resources_create(table),
      let theme = hydroid_res_theme_create(resources) else {
    fatalError("no memory")
}
check(hydroid_res_theme_apply_style(theme, R.style.Theme_App, 0) == 1, "applyStyle")
guard let values = hydroid_res_obtain_styled_attributes(
    theme, nil, R.styleable.MyView, R.styleable.MyView.count, 0, 0, nil) else {
    fatalError("no memory")
}
for (index, text) in [(R.styleable.MyView_own, "one"),
                      (R.styleable.MyView_android_text, "of the theme")] {
    var value = hydroid_res_value()
    check(hydroid_res_typed_array_value(values, index, &value, nil, nil) == 1
              && value.string.map { String(cString: $0) } == text, text)
}
hydroid_res_typed_array_destroy(values)
hydroid_res_theme_destroy(theme)
hydroid_res_resources_destroy(resources)
hydroid_res_table_destroy(table)
exit(failures == 0 ? 0 : 1)
