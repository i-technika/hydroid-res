// As main.cpp, in C#, with no library to call: the constants are the ids that `hydroid-rc dump`
// prints for the names. The arguments are files of what it prints: of res/ and of files/.

using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Text.RegularExpressions;
using Files = app.std.Int.UInt32.R;

internal static class Program
{
    private static int failures = 0;

    private static void Check(bool ok, string what)
    {
        if (ok) return;
        Console.Error.WriteLine("failed: " + what);
        failures++;
    }

    // The names of the constants of what has another there, which are written so in code.
    private static readonly (uint, string)[] Names =
    {
        (R.Raw._1st, "raw/1st"),
        (R.String.title, "string/title"),
        (R.String.with_dot, "string/with.dot"),
        (R.String._, "string/_"),
        (R.String.한글, "string/한글"),
        (R.String.col_leccio, "string/col·leccio"),
        (R.String.a_, "string/a፩"),
        (R.String._a, "string/℘a"),
        (R.String.@uint, "string/uint"),
        (R.String.@string, "string/string"),
        (R.String.@object, "string/object"),
        (R.String.delete, "string/delete"),
        (R.String.R, "string/R"),
        (R.String.String_, "string/String"),
        (R.String.Equals, "string/Equals"),
        (R.Style.Theme_App, "style/Theme.App"),
    };

    private static readonly (uint, string)[] FileNames =
    {
        (Files.Attr.own, "attr/own"),
        (Files.Drawable.a_b, "drawable/a–b"),
        (Files.Raw.a_b, "raw/a–b"),
        (Files.Raw.안내_1_, "raw/안내（1）"),
        (Files.Raw._١, "raw/١"),
        (Files.Raw._, "raw/😀"),
    };

    // The constants of `r` are the resources that `dump` has with an id that starts with `package`,
    // and no more. Each of `names` is one of them.
    private static void CheckResources(Type r, string dump, string package, (uint, string)[] names)
    {
        var resources = Regex.Matches(
            File.ReadAllText(dump), @"resource 0x(" + package + @"[0-9a-f]{6}) (\w+)/([^\s$]+)\s");
        foreach (Match resource in resources)
        {
            uint id = Convert.ToUInt32(resource.Groups[1].Value, 16);
            string type = resource.Groups[2].Value;
            string name = resource.Groups[3].Value;
            string of = type + "/" + name;
            string typeName = char.ToUpperInvariant(type[0]) + type.Substring(1);
            // What is no letter, mark or digit to .NET, a surrogate pair as the one it is.
            string field = Regex.Replace(name, @"[\ud800-\udbff][\udc00-\udfff]|\W", "_");
            if (char.IsDigit(field[0])) field = "_" + field;
            if (field == typeName) field += "_";
            object value = r.GetNestedType(typeName)?.GetField(field)?.GetRawConstantValue();
            Check(value is uint constant && constant == id, of);
            foreach ((uint written, string its) in names)
            {
                if (its == of) Check(written == id, of + " as written");
            }
        }
        foreach ((_, string its) in names)
        {
            Check(resources.Any(m => m.Groups[2].Value + "/" + m.Groups[3].Value == its),
                  its + " is there");
        }
        int count = r.GetNestedTypes().Where(t => t.Name != "Styleable")
            .Sum(t => t.GetFields().Length);
        Check(count == resources.Count, "there are no more");
    }

    private static int Main(string[] args)
    {
        CheckResources(typeof(R), args[0], "7f", Names);
        CheckResources(typeof(Files), args[1], "80", FileNames);

        Check(R.Styleable.MyView.SequenceEqual(new uint[] {
                  Android.R.Attr.textColor, Android.R.Attr.text, 0x01120088, R.Attr.a_dotted,
                  R.Attr.own }), "MyView");
        Check(R.Styleable.MyView_android_textColor == 0, "MyView_android_textColor");
        Check(R.Styleable.MyView_android_text == 1, "MyView_android_text");
        Check(R.Styleable.MyView_android_lockPatternStyle == 2, "MyView_android_lockPatternStyle");
        Check(R.Styleable.MyView_a_dotted == 3, "MyView_a_dotted");
        Check(R.Styleable.MyView_own == 4, "MyView_own");
        Check(R.Styleable.My_Dotted[R.Styleable.My_Dotted_own] == R.Attr.own, "My.Dotted");
        Check(R.Styleable.Styleable_[R.Styleable.Styleable_Styleable] == R.Attr.Styleable,
              "Styleable");
        Check(R.Styleable.R.Length == 0, "R");
        Check(Files.Styleable.Files[Files.Styleable.Files_own] == Files.Attr.own, "Files");
        Check(Android.R.Styleable.TextView.Length == 3, "TextView");
        Check(Android.R.Styleable.TextView[Android.R.Styleable.TextView_text]
                  == Android.R.Attr.text, "TextView_text");
        Check(typeof(Android.R.Styleable).GetField("TextView_private_attr") == null,
              "TextView_private_attr");
        Check(typeof(Android.R).IsPublic && !typeof(R).IsPublic, "--r-public");
        return failures == 0 ? 0 : 1;
    }
}
