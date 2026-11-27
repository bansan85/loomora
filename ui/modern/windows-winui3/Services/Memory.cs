// The memory the path computation may use (spec 006, T074, FR-013): the physical memory the system reports as available,
// from GlobalMemoryStatusEx (declared in Native.cs). GC.GetGCMemoryInfo is the fallback when the call fails.
using System;
using System.Runtime.InteropServices;

namespace Loomora.WinUI.Services;

internal static class Memory
{
    // The available physical memory in bytes.
    public static ulong AvailablePhysicalBytes()
    {
        var status = new MemoryStatusEx { dwLength = (uint)Marshal.SizeOf(typeof(MemoryStatusEx)) };
        if (Native.GlobalMemoryStatusEx(ref status) != 0)
            return status.ullAvailPhys;
        return (ulong)Math.Max(0L, GC.GetGCMemoryInfo().TotalAvailableMemoryBytes);
    }
}
