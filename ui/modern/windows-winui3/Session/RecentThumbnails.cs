// The thumbnail of a recent project: the thumbnail of its first image, kept as a PNG in the data folder (never in
// settings.json nor in the project file), written when the project is opened or saved. A project with no image has no
// file. The file is named after the path of the project, compared without case as the recent list does.
using System;
using System.IO;
using System.Security.Cryptography;
using System.Text;

namespace Loomora.WinUI.Session;

internal static class RecentThumbnails
{
    private const string Folder = "recent-thumbnails";

    private static string FileOf(string projectPath)
    {
        byte[] hash = SHA256.HashData(Encoding.UTF8.GetBytes(projectPath.ToUpperInvariant()));
        return Path.Combine(AppData.Root, Folder, Convert.ToHexString(hash, 0, 8) + ".png");
    }

    // Keeps `png` as the thumbnail of the project; null removes it. A file that cannot be written is left out.
    public static void Write(string projectPath, byte[]? png)
    {
        try
        {
            if (png == null)
            {
                Delete(projectPath);
                return;
            }
            string file = FileOf(projectPath);
            Directory.CreateDirectory(Path.GetDirectoryName(file)!);
            File.WriteAllBytes(file, png);
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
        {
            // the row keeps its placeholder
        }
    }

    // The thumbnail of the project, or null when there is none or it cannot be read.
    public static byte[]? Read(string projectPath)
    {
        try
        {
            string file = FileOf(projectPath);
            return File.Exists(file) ? File.ReadAllBytes(file) : null;
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
        {
            return null;
        }
    }

    public static void Delete(string projectPath)
    {
        try
        {
            File.Delete(FileOf(projectPath));
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
        {
            // nothing to remove
        }
    }
}
