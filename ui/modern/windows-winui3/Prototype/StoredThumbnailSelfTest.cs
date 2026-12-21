// The checks of the thumbnail that is stored with an image (Images.MakeStoredThumbnailPngAsync): the PNG stays within
// the 64 KiB limit of the project format even for a detailed photograph (it is made smaller instead), and a plain image keeps
// the full 256 px thumbnail. Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using Loomora.WinUI.Services;

namespace Loomora.WinUI.Prototype;

internal static class StoredThumbnailSelfTest
{
    private const int LimitBytes = 64 * 1024;

    internal static void Run(List<string> failures)
    {
        CheckDetailedImageStaysWithinLimit(failures);
        CheckPlainImageKeepsFullSize(failures);
    }

    // Random pixels do not compress: the 256 px PNG is far above the limit, so the thumbnail must shrink.
    private static void CheckDetailedImageStaysWithinLimit(List<string> failures)
    {
        byte[] png = Images.MakeStoredThumbnailPngAsync(NoisyImage(300, 400)).GetAwaiter().GetResult();
        Expect(failures, png.Length <= LimitBytes,
               "the thumbnail of a detailed image must be at most 64 KiB, it is " + png.Length + " bytes");
        Expect(failures, LongestSide(png) < Images.ThumbnailMaxSide,
               "the thumbnail of a detailed image must be made smaller than " + Images.ThumbnailMaxSide + " px");
    }

    private static void CheckPlainImageKeepsFullSize(List<string> failures)
    {
        byte[] png = Images.MakeStoredThumbnailPngAsync(PlainImage(300, 400)).GetAwaiter().GetResult();
        Expect(failures, LongestSide(png) == Images.ThumbnailMaxSide,
               "the thumbnail of a plain image must keep " + Images.ThumbnailMaxSide + " px");
    }

    // The longest side of a PNG, from its IHDR chunk (width at byte 16, height at byte 20, big-endian).
    private static int LongestSide(byte[] png)
    {
        int width = ReadBigEndian(png, 16);
        int height = ReadBigEndian(png, 20);
        return Math.Max(width, height);
    }

    private static int ReadBigEndian(byte[] bytes, int at) =>
        (bytes[at] << 24) | (bytes[at + 1] << 16) | (bytes[at + 2] << 8) | bytes[at + 3];

    // A fixed pseudo-random image (linear congruential generator, so every run is the same), opaque.
    private static RgbaImage NoisyImage(int width, int height)
    {
        byte[] pixels = new byte[width * height * 4];
        uint state = 12345;
        for (int i = 0; i < pixels.Length; i += 4)
        {
            for (int channel = 0; channel < 3; channel++)
            {
                state = state * 1664525u + 1013904223u;
                pixels[i + channel] = (byte)(state >> 24);
            }
            pixels[i + 3] = 255;
        }
        return new RgbaImage(pixels, width, height);
    }

    private static RgbaImage PlainImage(int width, int height)
    {
        byte[] pixels = new byte[width * height * 4];
        Array.Fill(pixels, (byte)200);
        return new RgbaImage(pixels, width, height);
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("stored thumbnail, " + what);
    }
}
