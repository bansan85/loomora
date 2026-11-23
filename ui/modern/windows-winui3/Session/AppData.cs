// The per-user data folder and the JSON files kept in it. Files are written atomically
// (temporary file in the same folder, then replace) and read leniently: a missing or
// corrupt file gives the default value, never an exception.
using System;
using System.IO;
using System.Text.Json;

namespace Loomora.WinUI.Session;

internal static class AppData
{
    private static string? root;

    // Set by the UI test runner for every instance of a run: the folder to use as the data folder, and
    // the base of the single-instance key (Program.cs), so a test run never meets a real session.
    internal const string TestFolderVariable = "LOOMORA_UI_TEST_APPDATA";

    // The folder of the test run, or null when the variable is not set (normal behaviour).
    internal static string? TestFolder
    {
        get
        {
            string? folder = Environment.GetEnvironmentVariable(TestFolderVariable);
            return string.IsNullOrEmpty(folder) ? null : folder;
        }
    }

    // Default: %LOCALAPPDATA%\Loomora, or the folder of LOOMORA_UI_TEST_APPDATA when it is set.
    // Tests (--ui-test) may also set a private work directory.
    public static string Root
    {
        get => root ??= TestFolder ?? Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Loomora");
        set => root = value;
    }

    public static T ReadJsonOrDefault<T>(string relativePath, T fallback)
    {
        try
        {
            string path = Path.Combine(Root, relativePath);
            if (!File.Exists(path))
                return fallback;
            T? value = JsonSerializer.Deserialize<T>(File.ReadAllText(path));
            return value ?? fallback;
        }
        catch (Exception)
        {
            return fallback;
        }
    }

    public static void WriteJsonAtomic<T>(string relativePath, T value)
    {
        string path = Path.Combine(Root, relativePath);
        string folder = Path.GetDirectoryName(path)!;
        Directory.CreateDirectory(folder);
        string temp = Path.Combine(folder, Path.GetFileName(path) + "." + Guid.NewGuid().ToString("N") + ".tmp");
        try
        {
            File.WriteAllText(temp, JsonSerializer.Serialize(value));
            File.Move(temp, path, overwrite: true);
        }
        finally
        {
            if (File.Exists(temp))
                File.Delete(temp);
        }
    }
}
