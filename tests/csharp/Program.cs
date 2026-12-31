// Reads string/hello of a .hrt file through the C API, as a WinUI app in C# does.
using System;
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
uint id = HydroidRes.hydroid_res_table_find(table, "@string/hello", "com.example");
IntPtr resources = HydroidRes.hydroid_res_resources_create(table);
string? hello = null;
if (HydroidRes.hydroid_res_resources_value(resources, id, out var value, IntPtr.Zero) == 1 &&
    value.Kind == HydroidRes.ValueString)
{
    hello = Marshal.PtrToStringUTF8(value.String, (int)value.StringLength);
}
HydroidRes.hydroid_res_resources_destroy(resources);
HydroidRes.hydroid_res_table_destroy(table);

Console.WriteLine($"string/hello is '{hello}'");
return hello == "Hello" ? 0 : 1;
