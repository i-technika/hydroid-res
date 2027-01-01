// Reads string/hello of a .hrt file through the C API, as a WinUI app in C# does: from its path,
// and from its bytes.
using System;
using System.IO;
using System.Runtime.InteropServices;

if (args.Length != 2)
{
    Console.Error.WriteLine("usage: consumer <file.hrt> <version of the DLL>");
    return 2;
}
if (HydroidRes.Version() != args[1])
{
    Console.Error.WriteLine($"the library is {HydroidRes.Version()}, not {args[1]}");
    return 1;
}

IntPtr table = HydroidRes.hydroid_res_table_create();
if (HydroidRes.hydroid_res_table_add_hrt(table, args[0]) != 1)
{
    Console.Error.WriteLine(HydroidRes.Error(table));
    return 1;
}
string? hello = Hello(table);
HydroidRes.hydroid_res_table_destroy(table);

IntPtr ofBytes = HydroidRes.hydroid_res_table_create();
if (!HydroidRes.AddHrt(ofBytes, File.ReadAllBytes(args[0]), relink: false))
{
    Console.Error.WriteLine(HydroidRes.Error(ofBytes));
    return 1;
}
// Nothing here has the bytes any more, nor do they move, or go, as long as the table uses them.
GC.Collect();
GC.WaitForPendingFinalizers();
GC.Collect();
string? helloOfBytes = Hello(ofBytes);
int released = HydroidRes.Released;
// The package is there already, so these are released at once.
bool again = HydroidRes.AddHrt(ofBytes, File.ReadAllBytes(args[0]), relink: false);
int releasedAgain = HydroidRes.Released;
HydroidRes.hydroid_res_table_destroy(ofBytes);
if (again || released != 0 || releasedAgain != 1 || HydroidRes.Released != 2)
{
    Console.Error.WriteLine(
        $"added again: {again}; released {released}, {releasedAgain}, {HydroidRes.Released}");
    return 1;
}

Console.WriteLine($"string/hello is '{hello}', and of the bytes '{helloOfBytes}'");
return hello == "Hello" && helloOfBytes == hello ? 0 : 1;

static string? Hello(IntPtr table)
{
    uint id = HydroidRes.hydroid_res_table_find(table, "@string/hello", "com.example");
    IntPtr resources = HydroidRes.hydroid_res_resources_create(table);
    string? hello = null;
    if (HydroidRes.hydroid_res_resources_value(resources, id, out var value, IntPtr.Zero) == 1 &&
        value.Kind == HydroidRes.ValueString)
    {
        hello = Marshal.PtrToStringUTF8(value.String, (int)value.StringLength);
    }
    HydroidRes.hydroid_res_resources_destroy(resources);
    return hello;
}
