// As main.cpp, in C#, with no library to call: the constants are the ids that `hydroid-rc dump`
// prints for the names. The argument is a file of what it prints.

using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Text.RegularExpressions;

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
        (R.String.@uint, "string/uint"),
        (R.String.@string, "string/string"),
        (R.String.@object, "string/object"),
        (R.String.delete, "string/delete"),
        (R.String.R, "string/R"),
        (R.String.String_, "string/String"),
        (R.String.Equals, "string/Equals"),
        (R.Style.Theme_App, "style/Theme.App"),
    };

    private static int Main(string[] args)
    {
        var resources = Regex.Matches(File.ReadAllText(args[0]),
                                      @"resource 0x(7f[0-9a-f]{6}) (\w+)/([^\s$]+)\s");
        Check(resources.Count > 40, "there are resources");
        foreach (Match resource in resources)
        {
            uint id = Convert.ToUInt32(resource.Groups[1].Value, 16);
            string type = resource.Groups[2].Value;
            string name = resource.Groups[3].Value;
            string of = type + "/" + name;
            string typeName = char.ToUpperInvariant(type[0]) + type.Substring(1);
            string field = Regex.Replace(name, "[.-]", "_");
            if (char.IsDigit(field[0])) field = "_" + field;
            if (field == typeName) field += "_";
            object value = typeof(R).GetNestedType(typeName)?.GetField(field)?.GetRawConstantValue();
            Check(value is uint constant && constant == id, of);
            foreach ((uint written, string its) in Names)
            {
                if (its == of) Check(written == id, of + " as written");
            }
        }
        foreach ((_, string its) in Names)
        {
            Check(resources.Any(r => r.Groups[2].Value + "/" + r.Groups[3].Value == its),
                  its + " is there");
        }
        int count = typeof(R).GetNestedTypes().Where(t => t.Name != "Styleable")
            .Sum(t => t.GetFields().Length);
        Check(count == resources.Count, "there are no more");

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
        Check(typeof(Android.R).IsPublic && !typeof(R).IsPublic, "--r-public");
        return failures == 0 ? 0 : 1;
    }
}
