// The only place in the UI that reads randomness: 16 bytes from the operating system.
using System.Security.Cryptography;

namespace Loomora.WinUI.Services;

internal static class RandomBytes
{
    public const int Length = 16;

    public static byte[] Get16()
    {
        var bytes = new byte[Length];
        RandomNumberGenerator.Fill(bytes);
        return bytes;
    }
}
