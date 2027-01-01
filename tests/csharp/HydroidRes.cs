using System;
using System.Runtime.InteropServices;

// The functions of hydroid_res.h that Program.cs calls. The C API keeps its ABI for all of 1.x, so
// these stay as they are with a later DLL.
internal static class HydroidRes
{
    private const string Library = "hydroid-res";

    public const int ValueString = 5; // HYDROID_RES_VALUE_STRING

    // What hydroid_res_table_add_hrt_data calls once it does not use the bytes any more.
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    public delegate void Release(IntPtr context);

    // In a static field, as the library calls it long after the call that it was given in, and the
    // garbage collector, which does not see that, would take a delegate that nothing else has.
    private static readonly Release Unpin = context =>
    {
        GCHandle.FromIntPtr(context).Free();
        Released++;
    };

    // How often that was called.
    public static int Released { get; private set; }

    // hydroid_res_value
    [StructLayout(LayoutKind.Sequential)]
    public struct Value
    {
        public int Kind;
        public uint Data;
        public byte Format;
        public IntPtr String;
        public nuint StringLength;
        public IntPtr Source;
        public nuint SourceLength;
        public IntPtr Inlined;
        public nuint InlinedCount;
    }

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr hydroid_res_version();

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    public static extern IntPtr hydroid_res_table_create();

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    public static extern void hydroid_res_table_destroy(IntPtr table);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    public static extern int hydroid_res_table_add_hrt(
        IntPtr table, [MarshalAs(UnmanagedType.LPUTF8Str)] string file);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    private static extern int hydroid_res_table_add_hrt_data(
        IntPtr table, IntPtr data, nuint size, int relink, Release? release, IntPtr context);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr hydroid_res_table_error(IntPtr table);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    public static extern uint hydroid_res_table_find(
        IntPtr table,
        [MarshalAs(UnmanagedType.LPUTF8Str)] string name,
        [MarshalAs(UnmanagedType.LPUTF8Str)] string? defaultPackage);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    public static extern IntPtr hydroid_res_resources_create(IntPtr table);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    public static extern void hydroid_res_resources_destroy(IntPtr resources);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    public static extern int hydroid_res_resources_value(
        IntPtr resources, uint id, out Value value, IntPtr generation);

    // Adds the .hrt file whose bytes are `bytes`, which stay where they are, and are not to be
    // changed, until no table uses them.
    public static bool AddHrt(IntPtr table, byte[] bytes, bool relink)
    {
        GCHandle pinned = GCHandle.Alloc(bytes, GCHandleType.Pinned);
        return hydroid_res_table_add_hrt_data(
            table, pinned.AddrOfPinnedObject(), (nuint)bytes.Length, relink ? 1 : 0, Unpin,
            GCHandle.ToIntPtr(pinned)) == 1;
    }

    // The library owns the text of a const char*, so it is copied, not freed.
    public static string? Version() => Marshal.PtrToStringUTF8(hydroid_res_version());

    public static string? Error(IntPtr table) =>
        Marshal.PtrToStringUTF8(hydroid_res_table_error(table));
}
