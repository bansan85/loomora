// The thumbnail of a recent project: a PNG kept beside settings.json, one file per project path. It is taken from the
// project when it is opened or saved (the last result, else the first picture) and never written into the project file.
using System;
using System.Collections.Generic;
using System.IO;
using System.Security.Cryptography;
using System.Text;

namespace Loomora.WinUI.Session;

internal static class RecentThumbnails
{
    private const string Folder = "recent-thumbnails";

    // The file of a project path (the path is compared without case on Windows, as the recent list does).
    internal static string PathOf(string projectPath)
    {
        string key = OperatingSystem.IsWindows() ? projectPath.ToUpperInvariant() : projectPath;
        string name = Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(key)), 0, 8).ToLowerInvariant();
        return Path.Combine(AppData.Root, Folder, name + ".png");
    }

    // The PNG kept for a project, or null.
    internal static byte[]? Read(string projectPath)
    {
        try
        {
            string file = PathOf(projectPath);
            return File.Exists(file) ? File.ReadAllBytes(file) : null;
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
        {
            return null;
        }
    }

    // Keeps `png` for a project (null removes the file). A folder that cannot be written is left alone: the row shows an icon.
    internal static void Write(string projectPath, byte[]? png)
    {
        try
        {
            string file = PathOf(projectPath);
            if (png == null)
            {
                if (File.Exists(file))
                    File.Delete(file);
                return;
            }
            Directory.CreateDirectory(Path.GetDirectoryName(file)!);
            string temp = file + "." + Guid.NewGuid().ToString("N") + ".tmp";
            File.WriteAllBytes(temp, png);
            File.Move(temp, file, overwrite: true);
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
        {
            // no thumbnail
        }
    }

    // The entries of the project that can be its thumbnail, best first: the thumbnails of the results from the last, then
    // those of the pictures from the first.
    internal static IEnumerable<string> Candidates(IReadOnlyList<uint> results, IReadOnlyList<uint> images)
    {
        for (int i = results.Count - 1; i >= 0; i--)
            yield return "results/" + results[i].ToString(System.Globalization.CultureInfo.InvariantCulture) + "/thumb.png";
        foreach (uint image in images)
            yield return "images/" + image.ToString(System.Globalization.CultureInfo.InvariantCulture) + "/thumb.png";
    }
}
